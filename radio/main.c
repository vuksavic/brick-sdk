// A radio for the TrimUI Brick: an RTL-SDR dongle on the USB port, seen and heard. Typing is D9 (../d9).
// dongle.h talks to the dongle, dsp.h makes sense of its samples, decode.h runs rtl_433 and
// keeps the list, tuner.h has the bands and how to seek, dab.cpp is a program of its own, record.h writes to the card, settings.h remembers. Four threads: one reads the
// dongle, one works on the samples and is the only one that tunes, one feeds the sound card, and the main one draws.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE // pipe2
#endif
#include <alsa/asoundlib.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <sys/stat.h>
#include "dongle.h"
#include "dsp.h"
#include "tuner.h"
#include "settings.h"
#include "decode.h"
#include "record.h"
#define D9_MAX 20
#include "../d9/sdl/screen.h"

#define ROWS_PER_S 20    // of the waterfall
#define RETRY_MS 1000    // look for a dongle this often
#define RING (1u << 23)  // bytes, 4 s at 960 kS/s, 2 s at DAB's 2048

#define CENTRE_433 433920000

static enum { LIST, DETAILS, RECEIVER, TUNER, TYPE, OPTIONS } view = LIST;
static settings set = DEFAULTS;
enum { NOTHING, RAW, SOUND }; // what is recorded

// ---- between the threads

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER; // for `shared`, and for `rows` in decode.h
static struct {
    settings want;            // what the main thread asks for
    int want_433;             // the 433 view and not the receiver
    int want_rec;             // NOTHING, RAW or SOUND; the signal thread takes it back when that ends by itself
    long long rec_bytes;      // of the recording that runs
    double rec_from;          // when it started, 0 when none runs
    const char *notice;       // for the main thread to show
    int mute, seeking;        // both silent
    dab_info dab;             // what the tuned block has
    float level;              // dB around the tuned frequency
    double clock;             // time of the newest sample, in seconds since 1970
    int state;                // of the dongle: 0 none, -1 can't be opened, 1 works, 2 works but can't tune there
    int direct;               // its tuner is not in use
    uint32_t centre, rate;    // what the rows show
    int tuned;                // counts the times that changed
    float rows[8][BINS];      // new rows of the waterfall
    int rows_n;
} shared;

static dongle radio;
static pthread_mutex_t radio_lock = PTHREAD_MUTEX_INITIALIZER; // held while tuning, and to open or close
static int radio_up;
static const char *file; // a recording in place of the dongle
static atomic_int quitting;

static uint8_t ring[RING];
static atomic_uint ring_in, ring_out; // bytes so far
static atomic_uint lost;              // bytes that did not fit

static void radio_got(const uint8_t *iq, int n, void *ctx) {
    (void)ctx;
    if (quitting) return dongle_stop(&radio); // main may have asked before there was a dongle to stop
    unsigned in = ring_in, at = in % RING, len = (unsigned)n, first = RING - at < len ? RING - at : len;
    if (RING - (in - ring_out) < len) {
        lost += len;
        return;
    }
    memcpy(ring + at, iq, first);
    memcpy(ring, iq + first, len - first);
    ring_in = in + len;
}

static void set_state(int state) {
    pthread_mutex_lock(&lock);
    if (shared.state != state) printf("dongle: %s\n", state == 1 ? radio.name : state == 2 ? "can't tune there" : state ? "can't open it" : "none");
    shared.state = state;
    pthread_mutex_unlock(&lock);
}

static void *radio_thread(void *ctx) {
    (void)ctx;
    while (!quitting) {
        pthread_mutex_lock(&radio_lock);
        int open = dongle_open(&radio, file);
        radio_up = open == 1;
        set_state(open); // before the signal thread can say that it can't tune
        pthread_mutex_unlock(&radio_lock);
        if (open == 1) {
            dongle_read(&radio, radio_got, NULL);
            pthread_mutex_lock(&radio_lock);
            radio_up = 0;
            dongle_close(&radio);
            pthread_mutex_unlock(&radio_lock);
            if (!quitting) set_state(0);
        }
        for (int i = 0; i < RETRY_MS / 50 && !quitting; i++) usleep(50000);
    }
    return NULL;
}

// ---- the samples

static spectrum spec;
static finder bursts;
static child rtl_433;
static double started;     // time of the first sample since tuning, by the clock on the wall
static long long since;    // samples since then
static double fed_from;    // time of the first sample rtl_433 got

static double wall(void) {
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static unsigned ticks(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned)(t.tv_sec * 1000 + t.tv_nsec / 1000000);
}

static void notice(const char *what) {
    printf("%s\n", what);
    pthread_mutex_lock(&lock);
    shared.notice = what;
    pthread_mutex_unlock(&lock);
}

// A decoder is gone or fell behind. Returns 1 to start it again.
static int decoder_gone(child *c, const char *again, const char *never) {
    int what = child_again(c, ticks());
    if (what != WAIT) notice(what == AGAIN ? again : never);
    return what == AGAIN;
}

// autolevel: by itself rtl_433 leaves out everything below -12 dB, also what is well over the noise.
static void start_433(uint32_t centre, uint32_t rate, double from) {
    char input[48];
    snprintf(input, sizeof input, "cu8:%.3fM:%uk:-", centre / 1e6, rate / 1000);
    child_stop(&rtl_433);
    fed_from = from;
    if (!child_start(&rtl_433, (char *[]){"rtl_433", "-r", input, "-F", "json", "-M", "level", "-Y", "autolevel", NULL})) printf("rtl_433: %s\n", strerror(errno));
}

// The 433 view's share of the work: who is sending in these samples.
static void work_433(const uint8_t *iq, int n, uint32_t centre, uint32_t rate) {
    static char line[4096];
    field f[24];
    burst b[8];
    double now = started + (double)since / rate;
    if (!child_feed(&rtl_433, iq, n, ticks()) &&
        decoder_gone(&rtl_433, "Decoder restarted, some signals were missed", "rtl_433 does not run, so all signals stay unknown"))
        start_433(centre, rate, now);
    int found = finder_add(&bursts, iq, n, b, COUNT(b));
    pthread_mutex_lock(&lock);
    for (int i = 0; i < found; i++) {
        b[i].at += started;
        rows_burst(&b[i], centre);
    }
    while (child_line(&rtl_433, line, sizeof line)) rows_decode(f, json_fields(line, f, COUNT(f)), fed_from);
    rows_tick(now);
    shared.clock = now;
    pthread_mutex_unlock(&lock);
}

// ---- sound

#define PIECE 512         // samples, 11 ms
#define KEEP 4800         // waiting for the sound card, 100 ms
#define KEEP_DAB 14400    // 300 ms, because DAB+ sound comes 120 ms at a time
#define CARD_US 100000    // and as much inside it

static queue heard_queue;
static pthread_mutex_t queue_lock = PTHREAD_MUTEX_INITIALIZER;
static atomic_int sounding; // there is something to play
static atomic_int keeping = KEEP;

static snd_pcm_t *sound_open(void) {
    snd_pcm_t *pcm;
    int e = snd_pcm_open(&pcm, "default", SND_PCM_STREAM_PLAYBACK, 0);
    if (!e && (e = snd_pcm_set_params(pcm, SND_PCM_FORMAT_S16, SND_PCM_ACCESS_RW_INTERLEAVED, 1, 48000, 1, CARD_US))) snd_pcm_close(pcm);
    if (e) printf("sound: %s\n", snd_strerror(e));
    return e ? NULL : pcm;
}

// Our own thread and not SDL's sound, which ran dry on the Brick now and then: see NOTES.md.
static void *sound_thread(void *ctx) {
    (void)ctx;
    int16_t block[PIECE];
    snd_pcm_t *pcm = NULL;
    int dry = 0;
    pthread_setschedparam(pthread_self(), SCHED_RR, &(struct sched_param){.sched_priority = 5}); // needs root, as on the Brick
    while (!quitting) {
        if (!sounding || (!pcm && !(pcm = sound_open()))) {
            if (pcm) snd_pcm_close(pcm), pcm = NULL;
            usleep(sounding ? 1000000 : 50000);
            continue;
        }
        pthread_mutex_lock(&queue_lock);
        queue_take(&heard_queue, block, PIECE, keeping);
        pthread_mutex_unlock(&queue_lock);
        snd_pcm_sframes_t n = snd_pcm_writei(pcm, block, PIECE);
        if (n >= 0) continue;
        dry++;
        if (snd_pcm_recover(pcm, (int)n, 1) < 0) snd_pcm_close(pcm), pcm = NULL; // opened again
    }
    if (pcm) snd_pcm_close(pcm);
    printf("sound: ran dry %d times\n", dry);
    return NULL;
}

#define PAGES 7 // messages on screen, and no more are kept
static struct { double at; char text[220]; } pages[PAGES]; // newest first, under `lock`
static child multimon;
static demod ear;
static recorder rec;

static void start_pager(void) {
    child_stop(&multimon);
    if (!child_start(&multimon, (char *[]){"multimon-ng", "-q", "--json", "-t", "raw", "-a", "POCSAG512", "-a", "POCSAG1200",
                                           "-a", "POCSAG2400", "-a", "FLEX", "-", NULL})) printf("multimon-ng: %s\n", strerror(errno));
}

static void work_pager(const int16_t *sound, int n) {
    static char line[4096];
    char text[sizeof pages->text];
    field f[24];
    if (!child_feed(&multimon, sound, n * 2, ticks()) &&
        decoder_gone(&multimon, "Decoder restarted, some messages were missed", "multimon-ng does not run, so there are no messages"))
        start_pager();
    while (child_line(&multimon, line, sizeof line)) {
        if (!pager_text(f, json_fields(line, f, COUNT(f)), text, sizeof text)) continue;
        pthread_mutex_lock(&lock);
        memmove(pages + 1, pages, sizeof pages - sizeof *pages);
        pages->at = wall();
        strcpy(pages->text, text);
        pthread_mutex_unlock(&lock);
    }
}

static void play(const int16_t *sound, int n) {
    if (rec.running && rec.wav) record_add(&rec, sound, n * 2);
    if (ear.mode == PAGER) return work_pager(sound, n);
    pthread_mutex_lock(&queue_lock);
    queue_add(&heard_queue, sound, n);
    pthread_mutex_unlock(&queue_lock);
}

static child radio_dab;

static void start_dab(int station) {
    char id[12];
    snprintf(id, sizeof id, "%x", station);
    child_stop(&radio_dab);
    if (!child_start(&radio_dab, (char *[]){"radio-dab", id, NULL})) printf("radio-dab: %s\n", strerror(errno));
}

static void work_dab(const uint8_t *iq, int n, int station) {
    static int16_t data[CHILD_LINE / 2];
    char kind;
    if (!child_feed(&radio_dab, iq, n, ticks()) && decoder_gone(&radio_dab, "Decoder restarted, some sound was missed", "radio-dab does not run"))
        start_dab(station);
    for (int got; (got = child_record(&radio_dab, &kind, (uint8_t *)data)) >= 0; ) {
        if (kind == 'A') play(data, got / 2);
        else {
            pthread_mutex_lock(&lock);
            dab_take(&shared.dab, kind, (char *)data, got);
            pthread_mutex_unlock(&lock);
        }
    }
}

// The share of the receiver and the tuner: what is heard at the tuned frequency.
static void work_receiver(const uint8_t *iq, int n, int station) {
    static int16_t out[1 << 13];
    if (ear.mode == DAB) work_dab(iq, n, station);
    else play(out, demod_add(&ear, iq, n, out));
}

// Follows what the main thread wants to hear. `moved`: the dongle is somewhere else now.
static void set_ear(const settings *w, int on, int moved, uint32_t centre, uint32_t rate) {
    static int32_t shift;
    static int was_on, station;
    int32_t to = (int32_t)((int64_t)w->hz - centre);
    int fresh = moved || !was_on || w->mode != ear.mode, other = w->mode == DAB && w->station != station;
    if (on && (fresh || other)) {
        demod_start(&ear, w->mode, rate, to);
        if (w->mode == PAGER) multimon.quick = 0, start_pager();
        if (w->mode == DAB) radio_dab.quick = 0, start_dab(station = w->station);
        keeping = w->mode == DAB ? KEEP_DAB : KEEP;
        pthread_mutex_lock(&lock);
        if (fresh) memset(&shared.dab, 0, sizeof shared.dab);
        *shared.dab.text = 0;
        pthread_mutex_unlock(&lock);
        pthread_mutex_lock(&queue_lock);
        heard_queue.n = heard_queue.playing = 0;
        pthread_mutex_unlock(&queue_lock);
    } else if (on && to != shift) demod_tune(&ear, to);
    if (!on || w->mode != PAGER) child_stop(&multimon);
    if (!on || w->mode != DAB) child_stop(&radio_dab);
    shift = to;
    was_on = on;
    ear.squelch = (float)w->squelch;
    pthread_mutex_lock(&lock);
    sounding = on && (ear.mode == DAB || (ear.working && ear.mode != PAGER)) && !shared.mute && !shared.seeking;
    shared.level = ear.level;
    pthread_mutex_unlock(&lock);
}

// Starts and stops recording. `moved`: the samples from now on are of something else, and belong in a new file.
static void work_record(int up, int moved, uint32_t centre, uint32_t rate, uint32_t hz, int on_433) {
    static double from;
    pthread_mutex_lock(&lock);
    int want = shared.want_rec;
    pthread_mutex_unlock(&lock);
    const char *over = rec.problem;
    if (!up && want) over = "Recording stopped, the dongle is gone";
    else if (!rate && want) over = "Recording stopped, the dongle can't tune there";
    if (!over && want == RAW && (!rec.running || rec.wav || moved)) {
        if (!rec.running || rec.wav) from = wall();
        if (record_start(&rec, ".", centre, rate, 0)) printf("recording %s\n", rec.name);
        over = rec.problem;
    }
    if (!over && want == SOUND && (on_433 || (!ear.working && ear.mode != DAB))) over = "Recording stopped, there is no sound here";
    uint32_t sound_rate = ear.mode == PAGER ? 22050 : 48000;
    if (!over && want == SOUND && (!rec.running || !rec.wav || rec.rate != sound_rate)) {
        if (!rec.running || !rec.wav) from = wall();
        if (record_start(&rec, ".", hz, sound_rate, 1)) printf("recording %s\n", rec.name);
        over = rec.problem;
    }
    if (over || !want) record_stop(&rec); // up to 4 s of samples are still written, and the ring waits as long
    if (over) notice(over), rec.problem = NULL;
    pthread_mutex_lock(&lock);
    if (over) shared.want_rec = NOTHING;
    shared.rec_bytes = rec.bytes;
    shared.rec_from = rec.running ? from : 0;
    pthread_mutex_unlock(&lock);
}

// Gives the dongle what it does not have yet. Returns 1 when the samples from now on are of something else.
static int radio_set(const settings *w, int want_433, int new_dongle) {
    uint32_t rate = want_433 ? (uint32_t)w->rate433 : w->mode == DAB ? 2048000 : w->mode == PAGER ? 970200 : 960000, centre = CENTRE_433;
    if (!want_433 && w->mode == DAB) centre = (uint32_t)w->hz; // DAB leaves the middle of a block empty itself
    else if (!want_433) centre = receiver_centre((uint32_t)w->hz, radio.rate == rate ? radio.centre : 0);
    if (new_dongle || w->ppm != radio.ppm) dongle_ppm(&radio, w->ppm);
    static int gain;
    if (new_dongle || w->gain != gain) dongle_gain(&radio, gain = w->gain);
    if (!new_dongle && centre == radio.centre && rate == radio.rate) return 0;
    uint32_t had = radio.centre, had_rate = radio.rate;
    int ok = dongle_tune(&radio, centre, rate);
    set_state(ok ? 1 : 2);
    return new_dongle || radio.centre != had || radio.rate != had_rate;
}

static void *signal_thread(void *ctx) {
    (void)ctx;
    static float row[BINS];
    settings want;
    int was_up = 0, samples = 0, was_433 = -1;
    unsigned told = 0;
    memset(&want, 0, sizeof want);
    while (!quitting) {
        pthread_mutex_lock(&lock);
        settings now = shared.want;
        int want_433 = shared.want_433;
        pthread_mutex_unlock(&lock);

        pthread_mutex_lock(&radio_lock);
        int up = radio_up, changed = 0;
        if (up && (!was_up || want_433 != was_433 || memcmp(&now, &want, sizeof want))) {
            want = now;
            changed = radio_set(&want, want_433, !was_up) || want_433 != was_433;
            was_433 = want_433;
        }
        was_up = up;
        uint32_t centre = radio.centre, rate = radio.rate;
        int direct = radio.direct;
        pthread_mutex_unlock(&radio_lock);

        if (changed) {
            ring_out = ring_in; // what is left is from before
            memset(&spec, 0, sizeof spec);
            samples = 0;
            started = wall();
            since = 0;
            child_stop(&rtl_433);
            if (want_433 && rate) {
                finder_start(&bursts, rate);
                rtl_433.quick = 0;
                start_433(centre, rate, started);
            }
            pthread_mutex_lock(&lock);
            shared.centre = centre, shared.rate = rate, shared.direct = direct;
            shared.rows_n = 0;
            shared.tuned++;
            pthread_mutex_unlock(&lock);
        }
        set_ear(&want, up && !was_433, changed, centre, rate);
        work_record(up, changed, centre, rate, (uint32_t)want.hz, was_433);
        if (lost != told) {
            printf("lost %u bytes of samples\n", lost - told);
            told = lost;
            if (rec.running && !rec.wav && !rec.problem) rec.problem = "Recording stopped, the Brick was too slow"; // no gaps
        }

        unsigned out = ring_out, have = ring_in - out, at = out % RING;
        if (!up || !rate || have < 2) {
            usleep(5000);
            continue;
        }
        unsigned per_row = rate / ROWS_PER_S, most = 2 * (per_row - (unsigned)samples);
        if (have > most) have = most;
        if (have > RING - at) have = RING - at;
        if (have > 1 << 16) have = 1 << 16;
        have &= ~1u;
        bursts.over = (float)want.over;
        spectrum_add(&spec, ring + at, (int)have);
        if (rec.running && !rec.wav) record_add(&rec, ring + at, (int)have);
        if (was_433) work_433(ring + at, (int)have, centre, rate);
        else work_receiver(ring + at, (int)have, want.station);
        since += have / 2;
        ring_out = out + have;
        samples += (int)have / 2;
        if (samples < (int)per_row) continue;
        samples = 0;
        spectrum_take(&spec, row);
        pthread_mutex_lock(&lock);
        if (shared.rows_n == COUNT(shared.rows)) // nobody draws
            memmove(shared.rows, shared.rows + 1, sizeof shared.rows - sizeof *shared.rows), shared.rows_n--;
        memcpy(shared.rows[shared.rows_n++], row, sizeof row);
        pthread_mutex_unlock(&lock);
    }
    child_stop(&rtl_433);
    child_stop(&multimon);
    child_stop(&radio_dab);
    record_stop(&rec);
    return NULL;
}

// ---- the waterfall

static struct {
    SDL_Texture *t;
    int h, next;          // its height, and the line the next row goes to
    float db[BINS];       // the newest row, a little smoothed
    float floor;          // the noise in it
    uint32_t centre, rate;
    int tuned, up, direct, state;
    int n;                // rows since tuning
    unsigned moved;       // when that was, in ms
} fall;

static void fall_clear(void) {
    static Uint32 blank[BINS * 768];
    for (int i = 0; i < BINS * fall.h; i++) blank[i] = 0xff000000 | BACK;
    SDL_UpdateTexture(fall.t, NULL, blank, BINS * 4);
    fall.next = fall.floor = 0;
}

static void fall_open(void) {
    fall.h = 768;
    fall.t = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, BINS, fall.h);
    fall_clear();
}

static int by_size(const void *a, const void *b) { return (*(const float *)a > *(const float *)b) - (*(const float *)a < *(const float *)b); }

// The gray of a signal `over` dB above the noise. Only 40 dB of them fit, and that is enough to tell signals apart.
static Uint32 shade(float over) {
    float part = over / 40;
    int v = (BACK & 255) + (int)((255 - (BACK & 255)) * (part < 0 ? 0 : part > 1 ? 1 : part));
    return 0xff000000 | (Uint32)(v << 16 | v << 8 | v);
}

// Takes the new rows. Returns 1 when there is something new to draw.
static int fall_take(void) {
    static float rows[COUNT(shared.rows)][BINS], sorted[BINS];
    Uint32 line[BINS];
    pthread_mutex_lock(&lock);
    int n = shared.rows_n, changed = fall.state != shared.state || fall.direct != shared.direct, moved = fall.tuned != shared.tuned;
    memcpy(rows, shared.rows, sizeof *rows * (size_t)n);
    shared.rows_n = 0;
    fall.centre = shared.centre, fall.rate = shared.rate, fall.tuned = shared.tuned;
    fall.state = shared.state, fall.direct = shared.direct;
    pthread_mutex_unlock(&lock);
    if (moved) fall_clear(), fall.n = 0, fall.moved = SDL_GetTicks();
    fall.n += n;
    for (int r = 0; r < n; r++) {
        memcpy(sorted, rows[r], sizeof sorted);
        qsort(sorted, BINS, sizeof *sorted, by_size);
        float noise = sorted[BINS * 4 / 10]; // most of the width is noise, most of the time
        for (int i = 0; i < BINS; i++) fall.db[i] = fall.floor ? fall.db[i] + (rows[r][i] - fall.db[i]) * 0.4f : rows[r][i];
        fall.floor = fall.floor ? fall.floor + (noise - fall.floor) * 0.1f : noise;
        for (int i = 0; i < BINS; i++) line[i] = shade(rows[r][i] - fall.floor - 3);
        SDL_Rect at = {0, fall.next, BINS, 1};
        SDL_UpdateTexture(fall.t, &at, line, sizeof line);
        fall.next = (fall.next + 1) % fall.h;
    }
    return n || changed || moved;
}

// The newest rows, newest on top. The texture is a ring that is drawn upside down, in two parts.
static void fall_draw(int top, int h) {
    h *= 2;
    int first = fall.next < h ? fall.next : h; // rows up to fall.next, then those from the end
    SDL_Rect from = {0, fall.next - first, BINS, first}, to = {0, top * 2, 1024, first};
    if (first) SDL_RenderCopyEx(ren, fall.t, &from, &to, 0, NULL, SDL_FLIP_VERTICAL);
    if (first == h) return;
    SDL_Rect from2 = {0, fall.h - (h - first), BINS, h - first}, to2 = {0, top * 2 + first, 1024, h - first};
    SDL_RenderCopyEx(ren, fall.t, &from2, &to2, 0, NULL, SDL_FLIP_VERTICAL);
}

static int x_of(double hz) { return fall.rate ? (int)((hz - fall.centre) / fall.rate * 1024 + 512) : -1; }

// ---- the receiver

static TTF_Font *huge;
static char problem[80]; // shown in place of the buttons until the next press
static d9 typed;
static const char *const MODE[MODES] = {"broadcast FM", "narrow FM", "AM", "upper sideband", "lower sideband", "pagers"};

static void hz_text(char *out, size_t size, int hz) {
    if (hz >= 1000000) snprintf(out, size, "%g MHz", hz / 1e6);
    else if (hz >= 1000) snprintf(out, size, "%g kHz", hz / 1e3);
    else snprintf(out, size, "%d Hz", hz);
}

static void buttons(const char *what) { text(small, *problem ? WHITE : GREY, 0, 16, 364, *problem ? problem : what); }

// What to do about a dongle that is not there, in the middle of `top` to `bottom`. Returns 0 when all is well.
static int missing(int top, int bottom) {
    static const char *const SAY[] = {"Can't open the dongle. Unplug it and plug it in again",
                                      "Plug the dongle into the free USB port", NULL, "The dongle can't tune there"};
    const char *say = SAY[fall.state + 1];
    if (say) text(small, WHITE, 1, 256, (top + bottom) / 2, say);
    return !!say;
}

// "recording 0:42, 81 MB", or nothing. Returns what is recorded.
static int recording_text(char *out, size_t size) {
    pthread_mutex_lock(&lock);
    int what = shared.rec_from ? shared.want_rec : NOTHING, s = (int)(wall() - shared.rec_from);
    long long bytes = shared.rec_bytes;
    pthread_mutex_unlock(&lock);
    *out = 0;
    if (what) snprintf(out, size, bytes < 9950000 ? "recording %d:%02d, %.1f MB" : "recording %d:%02d, %.0f MB", s / 60, s % 60, (double)bytes / 1e6);
    return what;
}

static void draw_spectrum(int top, int h) {
    SDL_Point line[BINS];
    char edge[24];
    int from = x_of(set.hz + WIDTH[set.mode][0]), to = x_of(set.hz + WIDTH[set.mode][1]);
    SDL_Rect band = {from, top * 2, to - from < 2 ? 2 : to - from, h * 2};
    SDL_SetRenderDrawColor(ren, KEY >> 16, KEY >> 8 & 255, KEY & 255, 255);
    SDL_RenderFillRect(ren, &band); // what is heard
    for (int i = 0; i < BINS; i++) {
        float part = (fall.db[i] - fall.floor + 6) / 60;
        line[i] = (SDL_Point){i, (int)((float)(top + h) * 2 - 2 - (part < 0 ? 0 : part > 1 ? 1 : part) * (float)(h * 2 - 30))};
    }
    SDL_SetRenderDrawColor(ren, GREY.r, GREY.g, GREY.b, 255);
    SDL_RenderDrawLines(ren, line, BINS);
    snprintf(edge, sizeof edge, "%.2f", (fall.centre - fall.rate / 2) / 1e6);
    text(small, GREY, 0, 16, top, edge);
    snprintf(edge, sizeof edge, "%.2f", (fall.centre + fall.rate / 2) / 1e6);
    text_right(small, GREY, 496, top, edge);
}

static void clock_text(char *out, size_t size, double at) {
    time_t t = (time_t)at;
    strftime(out, size, "%H:%M:%S", localtime(&t));
}

// How much of `s` fits in `max` letters, up to a space when there is one, and never half a letter.
static int fits(const char *s, int max) {
    int len = (int)strlen(s), cut;
    if (len <= max) return len;
    for (cut = max; cut && s[cut] != ' '; cut--) {}
    if (cut < max / 2)
        for (cut = max; cut && (s[cut] & 0xc0) == 0x80; cut--) {}
    return cut;
}

static void draw_pages(int top) {
    static typeof(*pages) show[PAGES];
    char line[64];
    pthread_mutex_lock(&lock);
    memcpy(show, pages, sizeof show);
    pthread_mutex_unlock(&lock);
    if (!show[0].at) text(small, GREY, 1, 256, top + 100, "No messages yet. Tune to a pager channel");
    for (int i = 0; i < PAGES && show[i].at; i++) {
        int y = top + 29 * i, address = (int)strcspn(show[i].text, " ");
        const char *p = show[i].text + address + 2;
        box(16, y, 480, 27, PANEL);
        clock_text(line, sizeof line, show[i].at);
        text(small, GREY, 0, 24, y - 1, line);
        snprintf(line, sizeof line, "%.*s", address, show[i].text);
        text(small, GREY, 0, 24, y + 11, line);
        for (int row = 0; row < 2 && *p; row++) {
            int n = fits(p, 52), more = row && p[n];
            snprintf(line, sizeof line, more ? "%.*s…" : "%.*s", n, p);
            text(small, WHITE, 0, 112, y - 1 + 12 * row, line);
            p += n;
            p += *p == ' ';
        }
    }
}

static void draw_receiver(void) {
    char line[64], step[20];
    snprintf(line, sizeof line, STEPS[set.step] < 1000 || set.hz % 1000 ? "%.5f MHz" : "%.3f MHz", set.hz / 1e6);
    text(huge, WHITE, 0, 16, 4, line);
    text_right(big, WHITE, 496, 8, MODE[set.mode]);
    hz_text(step, sizeof step, STEPS[set.step]);
    pthread_mutex_lock(&lock);
    snprintf(line, sizeof line, shared.mute && set.mode != PAGER ? "muted  step %s" : "step %s", step);
    int mute = shared.mute;
    pthread_mutex_unlock(&lock);
    text_right(small, GREY, 496, 28, line);
    if (!missing(52, 356)) {
        draw_spectrum(52, 100);
        if (recording_text(line, sizeof line)) text(small, WHITE, 1, 256, 58, line); // level with the ends of the band
        if (set.mode == PAGER) draw_pages(156);
        else fall_draw(156, 200);
        int x = x_of(set.hz);
        SDL_SetRenderDrawColor(ren, 255, 255, 255, 255);
        SDL_RenderDrawLine(ren, x, 152 * 2, x, 156 * 2 - 1); // the tuned frequency, between the two pictures
        SDL_RenderDrawLine(ren, x + 1, 152 * 2, x + 1, 156 * 2 - 1);
    }
    if (set.mode == PAGER) buttons("A: type  X: mode  Y: tuner  Start: options  Menu: quit");
    else buttons(mute ? "A: type  B: unmute  X: mode  Y: tuner  Start: options  Menu: quit"
                 : "A: type  B: mute  X: mode  Y: tuner  Start: options  Menu: quit");
}

// ---- the 433 view

#define LINES 7 // rows on screen

static unsigned picked;     // the key of a row, 0 for whichever is newest
static row list[ROWS_MAX];  // a copy to draw from
static int list_n;
static double list_clock;

static int list_take(void) {
    pthread_mutex_lock(&lock);
    memcpy(list, rows, sizeof *rows * (size_t)rows_n);
    list_n = rows_n;
    list_clock = shared.clock;
    pthread_mutex_unlock(&lock);
    for (int i = 0; i < list_n; i++)
        if (list[i].key == picked) return i;
    picked = 0;
    return 0;
}

// A mark over the waterfall, as long as the signal is still in it.
static void draw_mark(uint32_t hz, int bright, int y) {
    int x = x_of(hz);
    if (x < 0 || x > 1022) return;
    SDL_Rect r = {x, y * 2, 2, 8};
    SDL_SetRenderDrawColor(ren, bright ? 255 : GREY.r, bright ? 255 : GREY.g, bright ? 255 : GREY.b, 255);
    SDL_RenderFillRect(ren, &r);
}

static void draw_list(void) {
    char line[64], rec_line[64];
    int at = list_take(), top = at - LINES / 2;
    if (top > list_n - LINES) top = list_n - LINES;
    if (top < 0) top = 0;
    text(big, WHITE, 0, 16, 10, "433 MHz");
    snprintf(line, sizeof line, "%.3f MHz  %u kS/s", fall.centre / 1e6, fall.rate / 1000);
    if (recording_text(rec_line, sizeof rec_line)) text_right(small, WHITE, 496, 12, rec_line);
    else if (fall.state > 0) text_right(small, GREY, 496, 12, line);
    if (!missing(40, 156)) {
        fall_draw(40, 116);
        for (int i = list_n - 1; i >= 0; i--)
            if (list_clock - list[i].at < 116 * 2.0 / ROWS_PER_S) draw_mark(list[i].hz, i == at, 36);
    }
    for (int i = top; i < list_n && i < top + LINES; i++) {
        const row *r = &list[i];
        int y = 164 + 27 * (i - top);
        SDL_Color c = i == at ? WHITE : GREY;
        box(16, y, 480, 25, i == at ? PICKED : PANEL);
        snprintf(line, sizeof line, strlen(r->name) > 20 ? "%.19s…" : "%s", r->name);
        text(big, WHITE, 0, 24, y + 2, line);
        row_text(r, line, 16);
        text_right(small, c, 328, y + 5, line);
        snprintf(line, sizeof line, "%.0f dB", (double)r->db);
        text_right(small, c, 386, y + 5, line);
        snprintf(line, sizeof line, "x%d", r->count);
        text_right(small, c, 422, y + 5, line);
        clock_text(line, sizeof line, r->at);
        text_right(small, c, 488, y + 5, line);
    }
    if (!list_n && fall.state == 1) text(small, GREY, 1, 256, 256, "Listening. Press a remote near the antenna to test");
    buttons(list_n ? "A: details  X: listen  Y: receiver  Start: options  Menu: quit" : "Y: receiver  Start: options  Menu: quit");
}

// Everything the decoder said, or the pulses of a burst it could not read.
static void draw_details(void) {
    char line[100];
    int at = list_take();
    if (!list_n) return;
    const row *r = &list[at];
    text(big, WHITE, 0, 16, 10, r->name);
    clock_text(line, sizeof line, r->at);
    text_right(small, GREY, 496, 12, line);
    snprintf(line, sizeof line, "%.3f MHz  %.0f dB  %.1f ms  heard %d time%s", r->hz / 1e6, (double)r->db, (double)r->ms, r->count, r->count == 1 ? "" : "s");
    text(small, GREY, 0, 16, 32, line);
    int y = 56;
    if (r->n) { // the pulses, on and off as they came
        uint32_t all = 0, from = 0;
        for (int i = 0; i < r->n; i++) all += r->us[i];
        box(16, y, 480, 30, PANEL);
        for (int i = 0; i < r->n; from += r->us[i++]) {
            SDL_Rect on = {48 + (int)(928.0 * from / all), y * 2 + 14, (int)(928.0 * r->us[i] / all), 32};
            if (on.w < 1) on.w = 1;
            SDL_SetRenderDrawColor(ren, 255, 255, 255, 255);
            if (i % 2 == 0) SDL_RenderFillRect(ren, &on);
        }
        y += 38;
    }
    if (r->known) {
        int shown = 0;
        for (int i = 0; i < r->nf; i++) {
            if (!strcmp(r->f[i].key, "time")) continue; // seconds since the decoder was started
            int x = shown % 2 ? 268 : 16, line_y = y + 20 * (shown / 2);
            char value[24];
            snprintf(value, sizeof value, strlen(r->f[i].val) > 15 ? "%.14s…" : "%s", r->f[i].val);
            text(small, GREY, 0, x, line_y, r->f[i].key);
            text_right(small, WHITE, x + 228, line_y, value);
            shown++;
        }
    } else {
        text(small, GREY, 0, 16, y, "Not a device rtl_433 knows. Its pulses and gaps in µs:");
        y += 20;
        for (int i = 0, x = 16; i < r->n; i++, x += 60) {
            if (x > 440) x = 16, y += 20;
            snprintf(line, sizeof line, "%u", r->us[i]);
            text_right(small, i % 2 ? GREY : WHITE, x + 44, y, line);
        }
    }
    buttons("X: listen  B: back  Menu: quit");
}

static void draw_type(void) {
    text(big, WHITE, 0, 16, 10, "Frequency in MHz");
    text_right(small, GREY, 496, 12, "Start: tune  Menu: back");
    text_box(&typed, 40, 1);
    text(small, *problem ? WHITE : GREY, 0, 16, 78, *problem ? problem : "The point is on key 1, and R1 types the digit of a key");
    keypad(&typed, 106, 44);
}

// The view under the options, the keypad and the details.
static int base(void) {
    static int last = LIST;
    if (view == LIST || view == RECEIVER || view == TUNER) last = view;
    return last;
}
static int on_433(void) { return base() == LIST; }

// ---- the tuner

static seek seeking;           // FM and AM: from station to station
static int searching, blocks_left;  // DAB: from block to block in this direction, and how many are left
static unsigned seek_since;    // when it last got anywhere

static int *band_hz(void) { return set.band == BAND_AM ? &set.am : &set.fm; }

// What the threads are asked for: the settings, with the tuner's station in place of the receiver's.
static settings wanted(void) {
    settings w = set;
    if (base() != TUNER) return w;
    w.mode = BAND[set.band].mode;
    w.squelch = 0;
    w.hz = set.band == BAND_DAB ? BLOCK[set.block].khz * 1000 : seeking.by ? seek_tuned(&seeking) : *band_hz();
    return w;
}

static void seek_stop(void) { seeking.by = searching = 0; }

static void seek_go(int by) {
    seek_since = SDL_GetTicks();
    if (set.band != BAND_DAB) seek_start(&seeking, &BAND[set.band], *band_hz(), by);
    else searching = by, blocks_left = BLOCKS, set.block = (set.block + by + BLOCKS) % BLOCKS;
}

// Goes on seeking when there is enough to see, and plays something in a new block. Returns 1 when it changed something.
static int tuner_run(void) {
    static dab_info d;
    unsigned now = SDL_GetTicks();
    const band *b = &BAND[set.band];
    if (base() != TUNER || fall.state != 1) return seeking.by || searching ? seek_stop(), 1 : 0;
    if (seeking.by) {
        if (now - seek_since > 5000) return seek_stop(), snprintf(problem, sizeof problem, "No station found"), 1;
        *band_hz() = seeking.look; // the needle shows where it is
        if (fall.n < 6 || !fall.rate) return 0;
        int found = seek_look(&seeking, b, fall.db, fall.floor, fall.centre, fall.rate);
        if (!found && *band_hz() == seeking.look) return 0; // the dongle is not there yet
        *band_hz() = seeking.look;
        seek_since = now;
        if (found) seeking.by = 0;
        if (found < 0) snprintf(problem, sizeof problem, "No station found");
        return 1;
    }
    if (set.band != BAND_DAB || fall.centre != (uint32_t)BLOCK[set.block].khz * 1000 || now - fall.moved < 300) return 0; // a moment, or these are the old block's stations
    pthread_mutex_lock(&lock);
    d = shared.dab;
    pthread_mutex_unlock(&lock);
    if (searching && (d.n || (!d.sync && now - fall.moved > 2000) || now - fall.moved > 8000)) {
        if (d.n) searching = 0;
        else if (!--blocks_left) searching = 0, snprintf(problem, sizeof problem, "No DAB+ found");
        else set.block = (set.block + searching + BLOCKS) % BLOCKS;
        return 1;
    }
    if (d.n && dab_at(&d, set.station) < 0 && now - fall.moved > 4000) return set.station = d.station[0].id, 1; // time for its name to come
    return 0;
}

#define DIAL_X 30 // where the scale starts
#define DIAL_W 452

static void dial_line(double part, int top, int h, SDL_Color c, int w) {
    SDL_Rect at = {(int)((DIAL_X + part * DIAL_W) * 2) - w / 2, top * 2, w, h * 2};
    SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, 255);
    SDL_RenderFillRect(ren, &at);
}

static void draw_dial(int top, int h) {
    const SDL_Color dim = {92, 92, 92, 255};
    const band *b = &BAND[set.band];
    char n[12];
    box(16, top, 480, h, PANEL);
    if (set.band == BAND_DAB) {
        for (int i = 0; i < BLOCKS; i++) {
            int first = strchr(BLOCK[i].name, 'A') != NULL;
            dial_line(i / (BLOCKS - 1.0), top + 26, first ? 14 : 8, first ? GREY : dim, 2);
            snprintf(n, sizeof n, "%d", 5 + i / 4);
            if (first) text(small, GREY, 1, (int)(DIAL_X + i * DIAL_W / (BLOCKS - 1.0)), top + 14, n);
        }
        dial_line(set.block / (BLOCKS - 1.0), top + 26, h - 30, WHITE, 4);
        return;
    }
    int fine = set.band == BAND_FM ? 500000 : 50000, name = set.band == BAND_FM ? 2000000 : 200000;
    for (int hz = (b->low + fine - 1) / fine * fine; hz <= b->high; hz += fine) {
        double part = (double)(hz - b->low) / (b->high - b->low);
        int mark = hz % name ? hz % (2 * fine) ? 0 : 1 : 2;
        dial_line(part, top + 26, 8 + 3 * mark, mark ? GREY : dim, 2);
        snprintf(n, sizeof n, "%d", set.band == BAND_FM ? hz / 1000000 : hz / 1000);
        if (mark == 2) text(small, GREY, 1, (int)(DIAL_X + part * DIAL_W), top + 14, n);
    }
    for (int i = 0; i < KEPT && set.kept[set.band][i]; i++)
        dial_line((double)(set.kept[set.band][i] - b->low) / (b->high - b->low), top + h - 12, 6, GREY, 8);
    dial_line((double)(*band_hz() - b->low) / (b->high - b->low), top + 26, h - 30, WHITE, 4);
}

static void station_text(char *out, size_t size, int band, int hz) {
    if (band == BAND_AM) snprintf(out, size, "%d", hz / 1000);
    else snprintf(out, size, "%.1f", hz / 1e6);
}

static void draw_kept(int top) {
    char line[16];
    for (int i = 0; i < KEPT; i++) {
        int x = 16 + i % 4 * 121, y = top + i / 4 * 40, hz = set.kept[set.band][i], here = hz && hz == *band_hz();
        box(x, y, 117, 36, here ? PICKED : PANEL);
        if (!hz) continue;
        station_text(line, sizeof line, set.band, hz);
        text(big, here ? WHITE : GREY, 1, x + 58, y + 18, line);
    }
    text(small, GREY, 0, 16, top + 122, set.kept[set.band][0] ? "L1, R1: the stations you keep" : "A keeps the station you hear. L1 and R1 go through them");
}

static void draw_block(const dab_info *d, int top) {
    char line[80];
    const char *p = d->text;
    for (int row = 0; row < 2 && *p; row++) {
        int n = fits(p, 66);
        snprintf(line, sizeof line, row && p[n] ? "%.*s…" : "%.*s", n, p);
        text(small, WHITE, 0, 16, top + 12 * row, line);
        p += n;
        p += *p == ' ';
    }
    if (!d->n) {
        const char *say = searching ? "Searching" : d->sync ? "Found a block, waiting for its stations"
                        : SDL_GetTicks() - fall.moved < 2500 ? "Listening" : "Nothing in this block. R1 searches for the next one";
        text(small, WHITE, 1, 256, top + 110, say);
        return;
    }
    int at = dab_at(d, set.station), page = at < 0 ? 0 : at / 16 * 16;
    for (int i = page; i < d->n && i < page + 16; i++) {
        int x = 16 + (i - page) / 8 * 242, y = top + 30 + (i - page) % 8 * 22;
        box(x, y, 238, 20, i == at ? PICKED : PANEL);
        snprintf(line, sizeof line, "%.*s", fits(d->station[i].name, 24), d->station[i].name);
        text(small, i == at ? WHITE : GREY, 0, x + 8, y + 2, line);
    }
}

static void draw_tuner(void) {
    static dab_info d;
    char line[96];
    int digital = set.band == BAND_DAB, at;
    pthread_mutex_lock(&lock);
    d = shared.dab;
    int mute = shared.mute;
    pthread_mutex_unlock(&lock);
    if (!digital) station_text(line, sizeof line, set.band, *band_hz()), strcat(line, set.band == BAND_AM ? " kHz" : " MHz");
    else if ((at = dab_at(&d, set.station)) >= 0) snprintf(line, sizeof line, "%.*s", fits(d.station[at].name, 16), d.station[at].name);
    else snprintf(line, sizeof line, "%s", BLOCK[set.block].name);
    text(huge, WHITE, 0, 16, 4, line);
    text_right(big, WHITE, 496, 8, BAND[set.band].name);
    if (mute) snprintf(line, sizeof line, "muted");
    else if (seeking.by || searching) snprintf(line, sizeof line, "seeking");
    else if (digital) snprintf(line, sizeof line, d.sync ? "%s  %.0f dB" : "%s", BLOCK[set.block].name, (double)d.snr);
    else {
        double part = fall.rate ? ((double)*band_hz() - fall.centre) / fall.rate : 1;
        float over = fabs(part) < 0.45 ? channel_db(fall.db, fall.centre, fall.rate, *band_hz(), BAND[set.band].near) - fall.floor : 0;
        snprintf(line, sizeof line, "signal %.0f dB", over > 0 ? (double)over : 0.);
    }
    text_right(small, GREY, 496, 28, line);
    if (!missing(52, 330)) {
        draw_dial(digital ? 48 : 52, digital ? 52 : 100);
        if (digital) draw_block(&d, 106);
        else draw_kept(168);
        if (recording_text(line, sizeof line)) text(small, WHITE, 1, 256, digital ? 330 : 156, line);
    }
    text(small, GREY, 0, 16, 348, digital ? "Up, Down: station  Left, Right: block  L1, R1: search" : "Up, Down: seek  Left, Right: tune");
    snprintf(line, sizeof line, "%sB: %s  X: %s  Y: 433 MHz  Start: options  Menu: quit", digital ? "" : "A: keep  ", mute ? "unmute" : "mute", BAND[(set.band + 1) % BANDS].name);
    buttons(line);
}

// ---- the options

enum { O_RAW, O_SOUND, O_GAIN, O_SQUELCH, O_OVER, O_RATE, O_PPM, OPTIONS_N };
static int option;

static void draw_options(void) {
    static const char *const NAME[OPTIONS_N] = {"Record raw samples", "Record sound", "Gain", "Squelch", "Burst threshold", "433 MHz sample rate", "Frequency correction"};
    static const char *const HELP[OPTIONS_N] = {
        "Everything the dongle hears, to open with rtl_433 or an SDR program",
        "What you hear, as a .wav file",
        "Lower it when strong stations show up where they are not", "In the receiver, mutes what is weaker: no hiss between calls",
        "Raise it when the list fills with noise", "960 shows more of the band and needs more battery",
        "Tune to a station you know and change it until the mark is on it"};
    char value[OPTIONS_N][64];
    int recorded = recording_text(value[O_RAW], 64);
    if (recorded == SOUND) strcpy(value[O_SOUND], value[O_RAW]);
    else strcpy(value[O_SOUND], fall.state <= 0 ? "no dongle" : on_433() ? "not in the 433 MHz view" : "off");
    if (recorded != RAW) strcpy(value[O_RAW], fall.state > 0 ? "off" : "no dongle");
    int quiet_gain = fall.state > 0 && fall.direct;
    snprintf(value[O_GAIN], 48, quiet_gain ? "not used below 24 MHz on this dongle" : set.gain < 0 ? "automatic" : "%.1f dB", set.gain / 10.0);
    pthread_mutex_lock(&lock);
    if (base() != RECEIVER || fall.state <= 0) snprintf(value[O_SQUELCH], 48, set.squelch ? "%d dB" : "off", set.squelch);
    else if (set.squelch) snprintf(value[O_SQUELCH], 48, "%d dB, now %.0f", set.squelch, (double)shared.level);
    else snprintf(value[O_SQUELCH], 48, "off, now %.0f dB", (double)shared.level);
    pthread_mutex_unlock(&lock);
    snprintf(value[O_OVER], 48, "%d dB over the noise", set.over);
    snprintf(value[O_RATE], 48, "%d kS/s", set.rate433 / 1000);
    snprintf(value[O_PPM], 48, set.ppm ? "%+d ppm" : "0 ppm", set.ppm);
    text(big, WHITE, 0, 16, 10, "Options");
    for (int i = 0; i < OPTIONS_N; i++) {
        int y = 36 + 27 * i;
        box(16, y, 480, 25, i == option ? PICKED : PANEL);
        text(big, WHITE, 0, 24, y + 2, NAME[i]);
        text_right(strlen(value[i]) > 22 ? small : big, i == option ? WHITE : GREY, 488, strlen(value[i]) > 22 ? y + 5 : y + 2, value[i]);
    }
    text(small, GREY, 0, 16, 36 + 27 * OPTIONS_N + 6, HELP[option]);
    buttons(option > O_SOUND ? "Left, Right: change  B: back  Menu: quit" : recorded == (option == O_RAW ? RAW : SOUND) ? "A: stop  B: back  Menu: quit" : "A: start  B: back  Menu: quit");
}

static int within(int v, int low, int high) { return v < low ? low : v > high ? high : v; }

static void change_option(int by) {
    static const int GAIN[] = {-1, 0, 9, 14, 27, 37, 77, 87, 125, 144, 157, 166, 197, 207, 229, 254, 280, 297, 328, 338,
                               364, 372, 386, 402, 421, 434, 439, 445, 480, 496}; // what the tuners of both dongles have
    int at = 0;
    switch (option) {
    case O_GAIN:
        while (at < COUNT(GAIN) - 1 && GAIN[at] < set.gain) at++;
        set.gain = GAIN[within(at + by, 0, COUNT(GAIN) - 1)];
        break;
    case O_SQUELCH: set.squelch = !set.squelch ? (by > 0 ? -90 : -2) : within(set.squelch + 2 * by, -92, 0) % 92; break;
    case O_OVER: set.over = within(set.over + by, 4, 30); break;
    case O_RATE: set.rate433 = by > 0 ? 960000 : 250000; break;
    case O_PPM: set.ppm = within(set.ppm + by, -200, 200); break;
    }
}

// ---- the main thread

static void toggle_recording(int what) {
    pthread_mutex_lock(&lock);
    shared.want_rec = shared.want_rec == what ? NOTHING : what;
    pthread_mutex_unlock(&lock);
}

static void draw(void) {
    box(0, 0, 512, 384, BACK);
    if (view == TYPE) draw_type();
    else if (view == OPTIONS) draw_options();
    else if (view == LIST) draw_list();
    else if (view == DETAILS) draw_details();
    else if (view == TUNER) draw_tuner();
    else draw_receiver();
}

static void toggle_mute(void) {
    pthread_mutex_lock(&lock);
    shared.mute = !shared.mute;
    pthread_mutex_unlock(&lock);
}

static void press_tuner(unsigned pressed, int x, int y) {
    const band *b = &BAND[set.band];
    int jump = !!(pressed & D9_R1) - !!(pressed & D9_L1), went = seeking.by || searching;
    if (pressed) seek_stop();
    if (pressed & D9_B) toggle_mute();
    if (pressed & D9_X) set.band = (set.band + 1) % BANDS;
    if (pressed & D9_Y) view = LIST;
    if ((pressed & ~(D9_B | D9_X | D9_Y)) == 0 && pressed) return;
    if (set.band == BAND_DAB) {
        if (jump) return seek_go(jump);
        if (x && pressed) set.block = (set.block + x + BLOCKS) % BLOCKS;
        pthread_mutex_lock(&lock);
        int at = dab_at(&shared.dab, set.station), n = shared.dab.n;
        if (y && pressed && n) set.station = shared.dab.station[at < 0 ? 0 : (at + y + n) % n].id;
        pthread_mutex_unlock(&lock);
        return;
    }
    if (y && pressed) return seek_go(-y); // up is up the band
    if (x && !went) *band_hz() = channel_step(b, *band_hz(), x);
    int next = jump ? kept_next(set.kept[set.band], *band_hz(), jump) : 0;
    if (next) *band_hz() = next;
    if (pressed & D9_A && !went && keep(set.kept[set.band], *band_hz()) < 0) snprintf(problem, sizeof problem, "All 12 places are taken. A on a kept station forgets it");
}

// What a press does. `x` and `y` are the D-pad, repeated while it is held.
static void press(unsigned pressed, int x, int y) {
    static int from; // the view under the options
    if (view == OPTIONS) {
        option = within(option + y, 0, OPTIONS_N - 1);
        if (x) change_option(x);
        if (pressed & D9_A && fall.state > 0 && (option == O_RAW || (option == O_SOUND && !on_433()))) toggle_recording(option == O_RAW ? RAW : SOUND);
        if (pressed & (D9_B | D9_ST)) view = from;
        return;
    }
    if (view == TYPE) return;
    if (view == LIST || view == DETAILS) {
        int at = list_take(), to = within(at + y, 0, list_n ? list_n - 1 : 0);
        if (y && list_n) picked = !at && y < 0 ? 0 : list[to].key; // up from the top: the newest again
        if (view == DETAILS && pressed & D9_B) view = LIST;
        else if (view == LIST && list_n && pressed & D9_A) view = DETAILS, picked = list[at].key;
        if (list_n && pressed & D9_X) set.hz = within((int)list[at].hz, LOWEST, HIGHEST), set.mode = AM, view = RECEIVER;
        if (view == LIST && pressed & D9_Y) view = RECEIVER;
        if (view == LIST && pressed & D9_ST) from = view, view = OPTIONS;
        return;
    }
    if (pressed & D9_ST) {
        from = view, view = OPTIONS;
        return seek_stop();
    }
    if (view == TUNER) return press_tuner(pressed, x, y);
    if (pressed & D9_Y) view = TUNER;
    set.step = within(set.step - y, 0, COUNT(STEPS) - 1);
    if (x) set.hz = within(set.hz + x * STEPS[set.step], LOWEST, HIGHEST);
    if (pressed & D9_B && set.mode != PAGER) toggle_mute();
    if (pressed & D9_X) set.mode = (set.mode + 1) % MODES;
    if (pressed & D9_A) {
        int multi = typed.multi;
        d9_init(&typed);
        typed.multi = multi;
        typed.held = ~0u; // this press does not type
        view = TYPE;
    }
}

// Returns 1 when that is news to them.
static int tell_threads(void) {
    settings w = wanted();
    pthread_mutex_lock(&lock);
    int news = memcmp(&w, &shared.want, sizeof w) || shared.want_433 != on_433();
    shared.want = w;
    shared.want_433 = on_433();
    shared.seeking = seeking.by || searching;
    pthread_mutex_unlock(&lock);
    return news;
}

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : "Radio";
    char recording[4096];
    if (argc > 2) file = realpath(argv[2], recording);
    if (argc > 2 && !file) return printf("%s: %s\n", argv[2], strerror(errno)), 1;
    if (!screen_open("Radio")) return 1;
    if (!(huge = TTF_OpenFont("font.ttf", 64))) return fail("font.ttf"), 1;
    mkdir(dir, 0777);
    if (chdir(dir)) return printf("%s: %s\n", dir, strerror(errno)), 1;
    signal(SIGPIPE, SIG_IGN);
    settings_load(&set, "settings.txt");
    settings saved = set, last = set;
    tell_threads();
    fall_open();
    d9_init(&typed);
    typed.multi = 1;

    pthread_t reads, works, plays;
    pthread_create(&reads, NULL, radio_thread, NULL);
    pthread_create(&works, NULL, signal_thread, NULL);
    pthread_create(&plays, NULL, sound_thread, NULL);

    static d9 drawn;
    int redraw = 1, go = GO_ON;
    unsigned held = 0, before = ~0u; // buttons still down from launching the app are not presses
    unsigned moved = 0, wait = 0, changed = 0;
    while (go != QUIT) {
        start_tapped = 0;
        go = read_buttons(&held, view == TYPE ? &typed : NULL);
        unsigned now = SDL_GetTicks(), pressed = held & ~before, pad = D9_U | D9_D | D9_L | D9_R;
        before = held;
        if ((pressed || go) && *problem) *problem = 0, redraw = 1;
        int again = held & pad && (pressed & pad || now - moved >= wait);
        if (again) wait = pressed & pad ? D9_HOLD_MS : (view == RECEIVER || view == TUNER) && held & (D9_L | D9_R) ? D9_REPEAT_MS : 3 * D9_REPEAT_MS, moved = now;
        if (view == TYPE) {
            d9_step(&typed, held, now);
            uint32_t hz;
            if (start_tapped && parse_mhz(typed.text, &hz)) set.hz = (int)hz, view = RECEIVER, redraw = 1;
            else if (start_tapped) snprintf(problem, sizeof problem, "Type a number from 0.5 to 1766"), redraw = 1;
            if (go == MENU) go = GO_ON, view = RECEIVER, redraw = 1;
        } else if (pressed || again) {
            press(pressed, again ? !!(held & D9_R) - !!(held & D9_L) : 0, again ? !!(held & D9_D) - !!(held & D9_U) : 0);
            redraw = 1;
        }
        if (go == MENU) go = QUIT;

        redraw |= tuner_run();
        tell_threads();
        if (memcmp(&set, &last, sizeof set)) last = set, changed = now ? now : 1; // 0 is for no change
        if (changed && (now - changed > 1000 || go == QUIT)) { // not on every step while tuning
            if (memcmp(&set, &saved, sizeof set) && !settings_save(&set, "settings.txt")) printf("settings.txt: %s\n", strerror(errno));
            saved = set;
            changed = 0;
        }
        redraw |= fall_take() && view != TYPE;
        pthread_mutex_lock(&lock);
        if (shared.notice) snprintf(problem, sizeof problem, "%s", shared.notice), shared.notice = NULL, redraw = 1;
        pthread_mutex_unlock(&lock);
        if (redraw || (view == TYPE && memcmp(&typed, &drawn, sizeof typed))) {
            draw();
            SDL_RenderPresent(ren);
            memcpy(&drawn, &typed, sizeof typed);
            redraw = 0;
        }
        SDL_Delay(16);
    }
    quitting = 1;
    pthread_mutex_lock(&radio_lock);
    if (radio_up) dongle_stop(&radio);
    pthread_mutex_unlock(&radio_lock);
    pthread_join(reads, NULL);
    pthread_join(works, NULL);
    pthread_join(plays, NULL);
    printf("quit\n");
    SDL_Quit();
    return 0;
}
