// Writes samples or sound to the card from its own thread, so a slow card holds up nothing else. No drawing.
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

#define RECORD_BUFFER (1u << 23)  // 4 s at 960 kS/s, for the pauses SD cards take
#define RECORD_SPLIT 2000000000LL // FAT32 stops at 4 GB
#define RECORD_SPARE 200000000LL  // stop with this much left on the card
#define RECORD_PIECE (1 << 18)

typedef struct {
    long long split, spare;        // 0 for the usual ones
    const char *_Atomic problem;   // why it stopped by itself
    atomic_llong bytes;            // taken so far, over all files
    char name[80];                 // of the newest file

    pthread_t thread;
    pthread_mutex_t writing;       // held while the thread writes
    int running;                   // there is a thread to wait for
    atomic_int stop;
    uint8_t buffer[RECORD_BUFFER];
    atomic_uint in, out;           // bytes so far

    char dir[200];
    uint32_t hz, rate;
    int wav, fd;
    long long here, checked;       // bytes in this file, and at the last look at the free space and the header
} recorder;

// 433.92M_250k_20261231-104912.cu8, which rtl_433 -r understands, or 100.300M_20261231-104912.wav
static void record_name(char *out, size_t size, uint32_t hz, uint32_t rate, int wav, const struct tm *t) {
    char mhz[20], when[20];
    int n = snprintf(mhz, sizeof mhz, wav ? "%.3f" : "%.6f", hz / 1e6);
    while (!wav && mhz[n - 1] == '0' && mhz[n - 3] != '.') mhz[--n] = 0;
    strftime(when, sizeof when, "%Y%m%d-%H%M%S", t);
    if (wav) snprintf(out, size, "%sM_%s.wav", mhz, when);
    else snprintf(out, size, "%sM_%gk_%s.cu8", mhz, rate / 1e3, when);
}

static int record_room(const recorder *r) {
    struct statvfs card;
    return statvfs(r->dir, &card) || (long long)card.f_bavail * (long long)card.f_frsize >= (r->spare ? r->spare : RECORD_SPARE);
}

static void record_header(const recorder *r) {
    uint32_t data = (uint32_t)(r->here - 44), riff = data + 36, rate = r->rate, per_s = rate * 2;
    uint8_t h[44] = "RIFF....WAVEfmt \20\0\0\0\1\0\1\0........\2\0\20\0data"; // PCM, mono, 16 bits
    memcpy(h + 4, &riff, 4);
    memcpy(h + 24, &rate, 4);
    memcpy(h + 28, &per_s, 4);
    memcpy(h + 40, &data, 4);
    if (pwrite(r->fd, h, 44, 0) != 44) printf("%s: %s\n", r->name, strerror(errno)); // the next write tells the user
}

// Opens the next file, and never one that is there: the clock may be wrong.
static int record_open(recorder *r) {
    char base[sizeof r->name], path[sizeof r->dir + sizeof r->name + 8];
    time_t now = time(NULL);
    struct tm t;
    record_name(base, sizeof base, r->hz, r->rate, r->wav, localtime_r(&now, &t));
    int stem = (int)(strrchr(base, '.') - base);
    r->fd = -1;
    for (int i = 1; i < 1000 && r->fd < 0; i++) {
        if (i == 1) snprintf(r->name, sizeof r->name, "%s", base);
        else snprintf(r->name, sizeof r->name, "%.*s-%d%s", stem, base, i, base + stem);
        snprintf(path, sizeof path, "%s/%s", r->dir, r->name);
        r->fd = open(path, O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0666);
        if (r->fd < 0 && errno != EEXIST) break;
    }
    if (r->fd < 0) {
        printf("%s: %s\n", r->name, strerror(errno));
        return 0;
    }
    r->here = r->checked = 0;
    if (r->wav) {
        r->here = 44;
        record_header(r);
        lseek(r->fd, 44, SEEK_SET);
    }
    return 1;
}

static void record_close(recorder *r) {
    if (r->fd < 0) return;
    if (r->wav) record_header(r);
    close(r->fd);
    r->fd = -1;
}

// Writes the next piece of the buffer. Returns 0 when that is no longer possible.
static int record_piece(recorder *r, unsigned have) {
    long long split = r->split ? r->split : RECORD_SPLIT;
    if (r->here >= split) {
        record_close(r);
        if (!record_open(r)) {
            r->problem = "Can't write to the card";
            return 0;
        }
    }
    unsigned at = r->out % RECORD_BUFFER, n = have;
    if (n > RECORD_PIECE) n = RECORD_PIECE;
    if (n > RECORD_BUFFER - at) n = RECORD_BUFFER - at;
    if (n > split - r->here) n = (unsigned)(split - r->here);
    ssize_t w = write(r->fd, r->buffer + at, n);
    if (w < 0 && errno == EINTR) return 1;
    if (w <= 0) {
        printf("%s: %s\n", r->name, strerror(errno));
        r->problem = errno == ENOSPC ? "Recording stopped, the card is full" : "Can't write to the card";
        return 0;
    }
    r->out += (unsigned)w;
    r->here += w;
    if (r->here - r->checked < 2LL * r->rate) return 1; // once a second
    r->checked = r->here;
    if (r->wav) record_header(r);
    fdatasync(r->fd); // or the card gets it all at once much later, and then pauses for long
    if (record_room(r)) return 1;
    r->problem = "Recording stopped, the card is full";
    return 0;
}

static void *record_thread(void *ctx) {
    recorder *r = ctx;
    for (int ok = 1; ok;) {
        int stop = r->stop;
        unsigned have = r->in - r->out;
        if (have) {
            pthread_mutex_lock(&r->writing);
            ok = record_piece(r, have);
            pthread_mutex_unlock(&r->writing);
        } else if (stop) break;
        else usleep(20000);
    }
    record_close(r);
    return NULL;
}

// Writes out what is left and closes the file. Fine to call when nothing runs.
static void record_stop(recorder *r) {
    if (!r->running) return;
    r->stop = 1;
    pthread_join(r->thread, NULL);
    r->running = 0;
}

// Starts a file in `dir`. A recording that runs goes on in the new file. Returns 0, and sets r->problem, on failure.
static int record_start(recorder *r, const char *dir, uint32_t hz, uint32_t rate, int wav) {
    if (!r->running || r->wav != wav) r->bytes = 0;
    record_stop(r);
    snprintf(r->dir, sizeof r->dir, "%s", dir);
    r->hz = hz, r->rate = rate, r->wav = wav;
    r->in = r->out = 0;
    r->stop = 0;
    r->problem = NULL;
    if (!record_room(r)) r->problem = "Recording stopped, the card is full";
    else if (!record_open(r)) r->problem = "Can't write to the card";
    if (r->problem) return 0;
    pthread_mutex_init(&r->writing, NULL);
    r->running = !pthread_create(&r->thread, NULL, record_thread, r);
    if (!r->running) record_close(r), r->problem = "Can't write to the card";
    return r->running;
}

// Never waits. With the buffer full it stops: a gap would put everything after it at the wrong time.
static void record_add(recorder *r, const void *data, int n) {
    if (!r->running || r->stop || r->problem) return;
    unsigned at = r->in % RECORD_BUFFER, len = (unsigned)n, first = RECORD_BUFFER - at < len ? RECORD_BUFFER - at : len;
    if (RECORD_BUFFER - (r->in - r->out) < len) {
        r->problem = "Recording stopped, the card is too slow";
        r->stop = 1;
        return;
    }
    memcpy(r->buffer + at, data, first);
    memcpy(r->buffer, (const uint8_t *)data + first, len - first);
    r->in += len;
    r->bytes += len;
}
