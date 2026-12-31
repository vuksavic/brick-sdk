// Checks the radio code on this machine, without a dongle: make test
#include <assert.h>
#include <sys/stat.h>
#include "dongle.h"
#include "dsp.h"
#include "settings.h"

// ---- a stand-in for the driver, which notes what it is told

static char calls[2000], maker[256], product[256];
static int present, opens, direct_works;

static int note(const char *what, long value) {
    size_t at = strlen(calls);
    snprintf(calls + at, sizeof calls - at, "%s %ld, ", what, value);
    return 0;
}
uint32_t rtlsdr_get_device_count(void) { return (uint32_t)present; }
int rtlsdr_open(rtlsdr_dev_t **dev, uint32_t i) {
    assert(i == 0);
    *dev = opens ? (rtlsdr_dev_t *)calls : NULL;
    return opens ? 0 : -3;
}
int rtlsdr_close(rtlsdr_dev_t *dev) { return !dev; }
int rtlsdr_get_usb_strings(rtlsdr_dev_t *dev, char *m, char *p, char *s) {
    (void)dev;
    memcpy(m, maker, 256); // the driver fills 256 bytes of each
    memcpy(p, product, 256);
    memset(s, 0, 256);
    return 0;
}
int rtlsdr_get_tuner_gains(rtlsdr_dev_t *dev, int *gains) {
    (void)dev;
    static const int HAS[] = {0, 9, 402, 496};
    if (gains) memcpy(gains, HAS, sizeof HAS);
    return 4;
}
int rtlsdr_set_center_freq(rtlsdr_dev_t *dev, uint32_t hz) { return (void)dev, note("centre", hz); }
int rtlsdr_set_sample_rate(rtlsdr_dev_t *dev, uint32_t rate) { return (void)dev, note("rate", rate); }
int rtlsdr_set_direct_sampling(rtlsdr_dev_t *dev, int on) { return (void)dev, note("direct", on), direct_works ? 0 : -1; }
int rtlsdr_set_tuner_gain_mode(rtlsdr_dev_t *dev, int manual) { return (void)dev, note("manual", manual); }
int rtlsdr_set_tuner_gain(rtlsdr_dev_t *dev, int gain) { return (void)dev, note("gain", gain); }
int rtlsdr_set_freq_correction(rtlsdr_dev_t *dev, int ppm) { return (void)dev, note("ppm", ppm); }
int rtlsdr_reset_buffer(rtlsdr_dev_t *dev) { return !dev; }
int rtlsdr_cancel_async(rtlsdr_dev_t *dev) { return (void)dev, note("cancel", 0); }
int rtlsdr_read_async(rtlsdr_dev_t *dev, rtlsdr_read_async_cb_t cb, void *ctx, uint32_t count, uint32_t size) {
    (void)dev, (void)count;
    static uint8_t buffer[1 << 18];
    for (*calls = 0; !strstr(calls, "cancel"); ) cb(buffer, size, ctx); // like the driver: until it is cancelled
    return 0;
}

// ---- the dongle

static dongle d;

static void plug(const char *m, const char *p) {
    snprintf(maker, sizeof maker, "%s", m);
    snprintf(product, sizeof product, "%s", p);
    present = opens = direct_works = 1;
    *calls = 0;
}

static void v3(const char *m, const char *p) {
    plug(m, p);
    assert(dongle_open(&d, NULL) == 1 && !d.v4);
    assert(dongle_gain(&d, 400) && d.gain == 402);
    assert(dongle_tune(&d, 100540000, 960000) && !d.direct);
    *calls = 0;
    assert(dongle_tune(&d, 7340000, 960000) && d.direct);
    assert(!strcmp(calls, "direct 2, rate 960000, centre 7340000, "));
    *calls = 0;
    assert(dongle_tune(&d, 7350000, 960000));
    assert(!strcmp(calls, "centre 7350000, "));
    *calls = 0; // the frequency goes first on the way up: turning direct sampling off retunes to the last one set
    assert(dongle_tune(&d, 100540000, 960000) && !d.direct);
    assert(!strcmp(calls, "centre 100540000, direct 0, rate 960000, manual 1, gain 402, "));

    assert(dongle_tune(&d, 23999999, 960000) && d.direct);
    *calls = 0;
    assert(dongle_gain(&d, 5) && d.gain == 9 && !*calls); // there is no tuner to tell now
    assert(dongle_tune(&d, 24000000, 250000) && !d.direct && d.rate == 250000);
    assert(strstr(calls, "rate 250000, manual 1, gain 9, "));

    dongle_tune(&d, 7340000, 250000);
    direct_works = 0;
    assert(!dongle_tune(&d, 100540000, 250000));
    direct_works = 1; // and it is tried again
    assert(dongle_tune(&d, 100540000, 250000) && !d.direct);
    direct_works = 0;
    assert(!dongle_tune(&d, 7340000, 250000));
    direct_works = 1, *calls = 0;
    assert(dongle_tune(&d, 7340000, 250000) && !strcmp(calls, "direct 2, rate 250000, centre 7340000, "));
    dongle_close(&d);
    assert(!d.dev);
}

static void v4(const char *p) {
    plug("RTLSDRBlog", p);
    assert(dongle_open(&d, NULL) == 1 && d.v4);
    assert(dongle_tune(&d, 7340000, 960000) && dongle_tune(&d, 100540000, 960000));
    assert(!d.direct && !strstr(calls, "direct"));
    *calls = 0;
    assert(dongle_gain(&d, -1) && !strcmp(calls, "manual 0, "));
    assert(dongle_ppm(&d, -3) && strstr(calls, "ppm -3, "));
    dongle_close(&d);
}

static int got_bytes, stop_after;
static void got(const uint8_t *iq, int n, void *ctx) {
    assert(iq && ctx == &got_bytes);
    got_bytes += n;
    if (got_bytes >= stop_after) dongle_stop(&d);
}

static void reading(void) {
    plug("RTLSDRBlog", "Blog V3");
    present = 0;
    assert(dongle_open(&d, NULL) == 0);
    present = 1, opens = 0;
    assert(dongle_open(&d, NULL) == -1);
    opens = 1;
    assert(dongle_open(&d, NULL) == 1);
    got_bytes = 0, stop_after = 100000;
    dongle_read(&d, got, &got_bytes);
    assert(got_bytes >= stop_after);
    dongle_close(&d);

    // a file in place of a dongle: its name says how it was made, and it starts over at its end
    char path[] = "/tmp/433.92M_250k_radio-test.cu8";
    FILE *f = fopen(path, "wb");
    for (int i = 0; i < 20000; i++) fputc(i & 255, f);
    fclose(f);
    assert(dongle_open(&d, path) == 1 && d.centre == 433920000 && d.rate == 250000);
    assert(dongle_tune(&d, 100000000, 960000) && d.centre == 433920000 && d.rate == 250000);
    got_bytes = 0, stop_after = 50000; // 0.1 s
    dongle_read(&d, got, &got_bytes);
    assert(got_bytes >= stop_after && got_bytes < 150000);
    dongle_close(&d);
    remove(path);
    assert(dongle_open(&d, path) == -1);
}

// ---- made-up signals

typedef struct { uint8_t *iq; int n; double phase; uint32_t rate; } tape; // n samples so far

static unsigned dice = 1;
static double noise(void) { // -1 to 1, the same on every run
    dice = dice * 1103515245 + 12345;
    return (dice >> 16 & 32767) / 16383.5 - 1;
}

// Adds `us` microseconds of a carrier `hz` from the centre, `size` 0 to 1, in a little noise.
static void carrier(tape *t, double us, double hz, double size) {
    int n = (int)(us * t->rate / 1e6 + 0.5);
    t->iq = realloc(t->iq, (size_t)(t->n + n) * 2);
    for (int i = 0; i < n; i++, t->n++) {
        t->phase += 2 * M_PI * hz / t->rate;
        t->iq[2 * t->n] = (uint8_t)(127.5 + 127 * size * cos(t->phase) + 1.5 * noise() + 0.5);
        t->iq[2 * t->n + 1] = (uint8_t)(127.5 + 127 * size * sin(t->phase) + 1.5 * noise() + 0.5);
    }
}

static const char BITS[] = "101100101111000010101010"; // 1 is 500 us on, 0 is 1000, with 500 off after each
static double press(tape *t, double hz) {              // returns how long it is in ms, up to the end of its last pulse
    double us = 0;
    for (const char *b = BITS; *b; b++) {
        carrier(t, *b == '1' ? 500 : 1000, hz, 0.5);
        carrier(t, 500, 0, 0);
        us += *b == '1' ? 1000 : 1500;
    }
    return (us - 500) / 1000;
}

// ---- the spectrum

static int highest(const float *db) {
    int at = 0;
    for (int i = 1; i < BINS; i++)
        if (db[i] > db[at]) at = i;
    return at;
}

static void waterfall(void) {
    static spectrum s;
    float db[BINS];
    tape t = {.rate = 960000};
    carrier(&t, 20000, 100000, 0.5);
    spectrum_add(&s, t.iq, t.n * 2);
    spectrum_take(&s, db);
    assert(abs(highest(db) - (512 + 107)) <= 1 && fabsf(db[highest(db)] + 6) < 2); // half of full size is -6 dB

    memset(&s, 0, sizeof s);
    t.n = 0; // 2 ms somewhere in a row of 50 ms
    carrier(&t, 30000, 0, 0);
    carrier(&t, 2000, -200000, 0.1);
    carrier(&t, 18000, 0, 0);
    spectrum_add(&s, t.iq, t.n * 2);
    spectrum_take(&s, db);
    int at = highest(db);
    float rest = -200;
    for (int i = 0; i < BINS; i++)
        if (abs(i - at) > 3 && db[i] > rest) rest = db[i];
    assert(abs(at - (512 - 213)) <= 1 && db[at] > rest + 20);

    // the false signal at the centre is not shown
    memset(&s, 0, sizeof s);
    for (int i = 0; i < t.n; i++) t.iq[2 * i] = (uint8_t)(t.iq[2 * i] + 20);
    spectrum_add(&s, t.iq, t.n * 2);
    spectrum_take(&s, db);
    assert(db[512] < db[at] - 20);
    free(t.iq);
}

// ---- bursts

static burst found[8];

static int find(const tape *t, int piece) {
    static finder f;
    int n = 0;
    finder_start(&f, t->rate);
    for (int i = 0; i < t->n * 2; i += piece)
        n += finder_add(&f, t->iq + i, t->n * 2 - i < piece ? t->n * 2 - i : piece, found + n, (int)(sizeof found / sizeof *found) - n);
    return n;
}

static void bursts(uint32_t rate) {
    tape t = {.rate = rate};
    carrier(&t, 1000000, 0, 0);
    double ms = press(&t, 80000);
    carrier(&t, 300000, 0, 0);
    burst first = {0};
    const int PIECE[] = {262144, 1000, 2};
    for (int i = 0; i < 3; i++) {
        assert(find(&t, PIECE[i]) == 1);
        const burst *b = found;
        assert(fabs(b->at - 1) < 0.002 && fabs(b->ms - ms) < 3 && abs(b->offset - 80000) < 1000);
        assert(fabsf(b->db + 6) < 2);
        assert(b->n == 47); // 24 pulses and the 23 gaps between them
        for (int j = 0; j < b->n; j++) assert(abs((int)b->us[j] - (j % 2 || BITS[j / 2] == '1' ? 500 : 1000)) <= 40);
        if (i) assert(!memcmp(&first, b, sizeof first));
        first = *b;
    }

    t.n = 0;
    carrier(&t, 200000, 0, 0);
    press(&t, 30000);
    carrier(&t, 60000, 0, 0); // the same press goes on
    press(&t, 30000);
    carrier(&t, 150000, 0, 0); // another one
    press(&t, -50000);
    carrier(&t, 150000, 0, 0);
    assert(find(&t, 65536) == 2 && abs(found[0].offset - 30000) < 1000 && abs(found[1].offset + 50000) < 1000);

    t.n = 0;
    carrier(&t, 5e6, 0, 0);
    assert(find(&t, 262144) == 0);

    t.n = 0; // a carrier that stays is not a burst for ever: what comes after it is still found
    carrier(&t, 200000, 0, 0);
    carrier(&t, 7e6, 10000, 0.1);
    carrier(&t, 1e6, 0, 0);
    press(&t, 80000);
    carrier(&t, 150000, 0, 0);
    int n = find(&t, 262144);
    assert(n >= 1 && abs(found[n - 1].offset - 80000) < 1000);
    free(t.iq);
}

// ---- tuning and settings

static void tuning(void) {
    static const struct { const char *text; uint32_t hz; } GOOD[] = {
        {"433.92", 433920000}, {"7.1", 7100000}, {"0.5", 500000}, {"1766", 1766000000}, {"100.", 100000000},
        {" 14.23456 ", 14234560}};
    static const char *const BAD[] = {"", ".", " ", "abc", "1.2.3", "-5", "0.4", "1767", "9999", "1e2", "0x10", "nan", "7 1"};
    uint32_t hz;
    for (int i = 0; i < 6; i++) assert(parse_mhz(GOOD[i].text, &hz) && hz == GOOD[i].hz);
    hz = 5;
    for (int i = 0; i < 13; i++) assert(!parse_mhz(BAD[i], &hz) && hz == 5);

    // the dongle moves only when the wanted frequency gets close to its centre or its edge
    assert(receiver_centre(100000000, 0) == 100240000);
    assert(receiver_centre(100100000, 100240000) == 100240000); // 140 kHz below
    assert(receiver_centre(100130000, 100240000) == 100370000);
    assert(receiver_centre(99870000, 100240000) == 100240000);  // 370 kHz below
    assert(receiver_centre(99850000, 100240000) == 100090000);
}

static void kept(void) {
    settings a = DEFAULTS, b = DEFAULTS;
    char path[] = "/tmp/radio-settings-XXXXXX";
    int fd = mkstemp(path);
    assert(fd >= 0);
    a.gain = 402, a.squelch = -50, a.over = 14, a.rate433 = 960000, a.ppm = -3, a.hz = 7100000, a.mode = LSB, a.step = 0;
    assert(settings_save(&a, path));
    settings_load(&b, path);
    assert(!memcmp(&a, &b, sizeof a));

    FILE *f = fopen(path, "w"); // out of range, unknown, broken and empty lines change nothing
    fputs("gain 9999\nppm x\nmode 77\nstep -1\nhz 5\nrate433 300000\nwhat 5\n\nsquelch -40\ngain", f);
    fclose(f);
    b = a;
    settings_load(&b, path);
    a.squelch = -40;
    assert(!memcmp(&a, &b, sizeof a));
    remove(path);
    settings_load(&b, path); // no file: as it was
    assert(!memcmp(&a, &b, sizeof a));
    assert(!settings_save(&a, "/nowhere/settings.txt"));
    close(fd);
}

int main(void) {
    v3("RTLSDRBlog", "Blog V3");
    v3("Realtek", "RTL2838UHIDIR"); // what older ones say
    v4("Blog V4");
    v4("Blog V4L");
    reading();
    waterfall();
    bursts(250000);
    bursts(960000);
    tuning();
    kept();
    printf("radio ok\n");
    return 0;
}
