// fbcast: stream the Brick's screen as H.264 from the A133's hardware encoder (Cedar VE) to one
// TCP client on 127.0.0.1:<port> (reach it with `adb forward`; loopback only, not on Wi-Fi).
//
// Protocol: header <u16 w><u16 h>, then per frame <u32 len><len bytes of Annex-B H.264>.
// The first frame after a viewer connects carries SPS/PPS and is a forced keyframe.
// Flow control: the viewer sends 1 byte back per frame it has shown. With MAX_INFLIGHT (4) frames
// unacknowledged, captures are skipped, so a slow link drops frames instead of queueing them
// (adb forward tops out at ~6 MiB/s; queued frames once played back in slow motion).
// Usage: fbcast [port=5005] [fps=60] [kbps=8000]. Prints per-second stats on stderr.
//
// History (see NOTES.md): v1-v4 compressed raw BGR with zlib on the CPU (8 threads, ~1.8 cores,
// 80-450 kB/frame). The hardware encoder does a frame in ~5 ms at ~15 kB.
#include <linux/fb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include "vencoder.h"
#include "memoryAdapter.h"
#include "sc_interface.h"

#define MAX_INFLIGHT 4 // frames sent, not yet acked. Acks take ~60 ms round trip through adbd: 2 capped it at ~30 fps

static double now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static int write_all(int fd, const void *p, size_t n) {
    const unsigned char *b = p;
    while (n) {
        ssize_t w = write(fd, b, n);
        if (w <= 0) return -1;
        b += w, n -= (size_t)w;
    }
    return 0;
}

int main(int argc, char **argv) {
    int port = argc > 1 ? atoi(argv[1]) : 5005;
    int fps = argc > 2 ? atoi(argv[2]) : 60;
    int kbps = argc > 3 ? atoi(argv[3]) : 8000;
    if (fps < 1) fps = 1;
    signal(SIGPIPE, SIG_IGN); // a closed viewer shows up as a failed write, not a dead process

    int fb = open("/dev/fb0", O_RDONLY);
    struct fb_var_screeninfo v;
    struct fb_fix_screeninfo f;
    if (fb < 0 || ioctl(fb, FBIOGET_VSCREENINFO, &v) || ioctl(fb, FBIOGET_FSCREENINFO, &f)) {
        perror("fb0");
        return 1;
    }
    // ponytail: assumes packed 32 bpp, bytes B,G,R,X in memory (true on the Brick).
    // That is VENC_PIXEL_ARGB to the encoder; VENC_PIXEL_BGRA swaps red and blue (measured).
    if (v.bits_per_pixel != 32 || f.line_length != v.xres * 4 || v.blue.offset != 0 || v.red.offset != 16) {
        fprintf(stderr, "unsupported framebuffer layout\n");
        return 1;
    }
    unsigned w = v.xres, h = v.yres;
    size_t frame = (size_t)f.line_length * h;

    VencBaseConfig base;
    memset(&base, 0, sizeof base);
    base.memops = MemAdapterGetOpsS();
    if (!base.memops) {
        fprintf(stderr, "MemAdapterGetOpsS failed\n");
        return 1;
    }
    CdcMemOpen(base.memops);
    base.nInputWidth = base.nDstWidth = w;
    base.nInputHeight = base.nDstHeight = h;
    base.nStride = w;
    base.eInputFormat = VENC_PIXEL_ARGB;

    VideoEncoder *enc = VideoEncCreate(VENC_CODEC_H264);
    VencH264Param p;
    memset(&p, 0, sizeof p);
    p.sProfileLevel.nProfile = VENC_H264ProfileMain;
    p.sProfileLevel.nLevel = VENC_H264Level41;
    p.bEntropyCodingCABAC = 1;
    p.sQPRange.nMinqp = 10;
    p.sQPRange.nMaxqp = 45;
    p.nFramerate = p.nSrcFramerate = fps;
    p.nBitrate = kbps * 1000;
    p.nMaxKeyInterval = fps; // a keyframe every second: a glitch heals within 1 s
    p.nCodingMode = VENC_FRAME_CODING;
    int zero = 0, one = 1;
    VencHeaderData hdr;
    VencAllocateBufferParam bp = {.nBufferNum = 2, .nSizeY = (unsigned)frame, .nSizeC = 0};
    if (!enc || VideoEncSetParameter(enc, VENC_IndexParamH264Param, &p) ||
        VideoEncSetParameter(enc, VENC_IndexParamIfilter, &zero) ||
        VideoEncSetParameter(enc, VENC_IndexParamRotation, &zero) || VideoEncInit(enc, &base) ||
        VideoEncGetParameter(enc, VENC_IndexParamH264SPSPPS, &hdr) || AllocInputBuffer(enc, &bp)) {
        fprintf(stderr, "encoder setup failed\n");
        return 1;
    }
    fprintf(stderr, "H.264 %ux%u @ %d fps, %d kbps, SPS/PPS %u bytes\n", w, h, fps, kbps, hdr.nLength);

    int s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(port), .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    if (bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, 1)) {
        perror("listen");
        return 1;
    }
    fprintf(stderr, "listening on 127.0.0.1:%d\n", port);

    long long pts = 0;
    for (;;) {
        int c = accept(s, NULL, NULL);
        if (c < 0) continue;
        setsockopt(c, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
        uint16_t geo[2] = {(uint16_t)w, (uint16_t)h};
        if (write_all(c, geo, sizeof geo)) goto drop;
        VideoEncSetParameter(enc, VENC_IndexParamForceKeyFrame, &one); // new viewer: start on a keyframe
        int need_hdr = 1;

        double t_read = 0, t_enc = 0, t_write = 0, t_stat = now_ms(), next = now_ms();
        unsigned sent = 0, skipped = 0, inflight = 0;
        size_t bytes = 0;
        for (;;) {
            unsigned char acks[64];
            ssize_t r;
            while ((r = recv(c, acks, sizeof acks, MSG_DONTWAIT)) > 0)
                inflight -= (unsigned)r > inflight ? inflight : (unsigned)r;
            if (r == 0) goto drop; // viewer closed
            if (inflight >= MAX_INFLIGHT) {
                skipped++; // link busy: don't even capture; the encoder just references the last frame it saw
            } else {
                VencInputBuffer in;
                memset(&in, 0, sizeof in);
                if (GetOneAllocInputBuffer(enc, &in)) {
                    fprintf(stderr, "no free input buffer\n");
                    goto drop;
                }
                double t0 = now_ms();
                // pread, not mmap+memcpy: 4.9-12 ms vs 40 ms per frame (userspace mapping of fb0 is uncached).
                // Apps page-flip by panning, so follow the visible page.
                ioctl(fb, FBIOGET_VSCREENINFO, &v);
                off_t off = (off_t)v.yoffset * f.line_length;
                int ok = (size_t)off + frame <= f.smem_len && pread(fb, in.pAddrVirY, frame, off) == (ssize_t)frame;
                double t1 = now_ms();
                in.nPts = pts, pts += 1000000 / fps;
                FlushCacheAllocInputBuffer(enc, &in); // CPU wrote it; the VE reads physical memory
                AddOneInputBuffer(enc, &in);
                int er = ok ? VideoEncodeOneFrame(enc) : -1;
                AlreadyUsedInputBuffer(enc, &in);
                ReturnOneAllocInputBuffer(enc, &in);
                double t2 = now_ms();
                VencOutputBuffer o;
                memset(&o, 0, sizeof o);
                if (er == 0 && GetOneBitstreamFrame(enc, &o) == 0) {
                    uint32_t len = o.nSize0 + o.nSize1 + (need_hdr ? hdr.nLength : 0);
                    int bad = write_all(c, &len, 4) || (need_hdr && write_all(c, hdr.pBuffer, hdr.nLength)) ||
                              write_all(c, o.pData0, o.nSize0) || (o.nSize1 && write_all(c, o.pData1, o.nSize1));
                    FreeOneBitStreamFrame(enc, &o);
                    if (bad) goto drop;
                    need_hdr = 0, sent++, inflight++, bytes += len;
                }
                t_read += t1 - t0, t_enc += t2 - t1, t_write += now_ms() - t2;
            }
            double t3 = now_ms();
            if (t3 - t_stat >= 1000) {
                fprintf(stderr, "%.1f fps sent (%u skipped: link busy), %.1f kB/frame | per frame: read %.1f encode %.1f write %.1f ms\n",
                        sent * 1000 / (t3 - t_stat), skipped, sent ? bytes / 1024.0 / sent : 0,
                        sent ? t_read / sent : 0, sent ? t_enc / sent : 0, sent ? t_write / sent : 0);
                t_read = t_enc = t_write = 0, sent = skipped = 0, bytes = 0, t_stat = t3;
            }
            // sleep only what's left of this frame's slot; if we're behind, don't build up debt
            next += 1000.0 / fps;
            double wait = next - now_ms();
            if (wait > 0) usleep((useconds_t)(wait * 1000));
            else next = now_ms();
        }
    drop:
        close(c);
        fprintf(stderr, "viewer disconnected\n");
    }
}
