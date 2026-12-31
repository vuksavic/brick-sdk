// Checks the radio code on this machine, without a dongle: make test
#define _GNU_SOURCE
#include <assert.h>
#include <sys/stat.h>
#include "dongle.h"
#include "dsp.h"
#include "settings.h"
#include "decode.h"
#include "record.h"
#include <dirent.h>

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

    // names that ask for what no dongle does
    static const char *const ODD[] = {"433.92M_19200k_x.cu8", "433.92M_0k_x.cu8", "433.92M_-250k_x.cu8", "433.92M_nank_x.cu8",
                                      "-5M_250k_x.cu8", "9999M_250k_x.cu8", "infM_250k_x.cu8"};
    for (int i = 0; i < 7; i++) {
        snprintf(path, sizeof path, "/tmp/%s", ODD[i]);
        fclose(fopen(path, "wb"));
        assert(dongle_open(&d, path) == -1 && !d.file);
        remove(path);
    }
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

// ---- what the decoders print

static field f[24];

static const char *get(const char *key, int n) {
    for (int i = 0; i < n; i++)
        if (!strcmp(f[i].key, key)) return f[i].val;
    return "missing";
}

static void json(void) {
    // printed by the real program
    const char *line = "{\"time\" : \"@1.000000s\", \"model\" : \"probe\", \"count\" : 1, \"rows\" : [{\"len\" : 24, "
                       "\"data\" : \"b2f0aa\"}], \"freq\" : 433.955}";
    char cut[200];
    int n = json_fields(line, f, 24);
    assert(n == 5 && !strcmp(get("time", n), "@1.000000s") && !strcmp(get("model", n), "probe"));
    assert(!strcmp(get("count", n), "1") && !strcmp(get("freq", n), "433.955"));
    assert(!strcmp(get("rows", n), "[{\"len\" : 24, \"data\" : \"b2f0aa\"}]"));
    for (size_t i = 0; i < strlen(line); i++) { // cut anywhere it is broken, and reads nothing past its end
        memcpy(cut, line, i);
        cut[i] = 0;
        char *exact = strdup(cut);
        assert(!json_fields(exact, f, 24));
        free(exact);
    }
    n = json_fields("{\"a\":\"q\\\"b\\\\ 5\\u00b0\\n\",\"b\":\"]}\",\"c\":{\"d\":\"}\"},\"e\":-1.5e3,\"g\":null}", f, 24);
    assert(n == 5 && !strcmp(get("a", n), "q\"b\\ 5° ") && !strcmp(get("b", n), "]}") && !strcmp(get("c", n), "{\"d\":\"}\"}"));
    assert(!strcmp(get("e", n), "-1.5e3") && !strcmp(get("g", n), "null"));
    assert(json_fields("{}", f, 24) == 0 && json_fields("", f, 24) == 0 && json_fields("rtl_433 version 1", f, 24) == 0);
    assert(json_fields("{\"a\":1,\"b\":2,\"c\":3}", f, 2) == 2);
    char lengthy[400] = "{\"k\":\"";
    memset(lengthy + 6, 'x', 300);
    strcpy(lengthy + 306, "\"}");
    assert(json_fields(lengthy, f, 24) == 1 && strlen(f[0].val) == sizeof f[0].val - 1);
}

static void decoded(const char *line, double started) { rows_decode(f, json_fields(line, f, 24), started); }

static void list(void) {
#define TOWER "\"model\":\"Acurite-Tower\",\"id\":1234,\"channel\":\"A\",\"temperature_C\":21.4,\"humidity\":48,\"freq\":433.955,\"rssi\":-3.1"
    const uint32_t MHZ = 433920000;
    char say[40];
    burst b = {.at = 1001, .ms = 48, .db = -8, .offset = 30000, .n = 1, .us = {500}};
    rows_n = 0;
    rows_burst(&b, MHZ);
    decoded("{\"time\":\"@1.000000s\"," TOWER "}", 1000);
    assert(rows_n == 1 && rows[0].known && rows[0].count == 1 && rows[0].hz == 433950000); // ours, not the decoder's
    assert(!strcmp(rows[0].name, "Acurite-Tower 1234") && rows[0].at == 1001 && rows[0].db == -8);
    row_text(&rows[0], say, sizeof say);
    assert(!strcmp(say, "21.4 °C  48%"));
    rows_tick(1010);
    assert(rows_n == 1);

    decoded("{\"time\":\"@1.150000s\"," TOWER "}", 1000); // a repeat of the same message
    assert(rows[0].count == 1);
    decoded("{\"time\":\"@16.000000s\"," TOWER "}", 1000); // the burst is reported after it
    assert(rows_n == 1 && rows[0].count == 2);
    b.at = 1016.001, b.offset = 31000;
    rows_burst(&b, MHZ);
    rows_tick(1020);
    assert(rows_n == 1 && rows[0].hz == 433951000);

    b = (burst){.at = 1030, .ms = 48, .db = -15, .offset = -40000}; // nobody decodes this one
    rows_burst(&b, MHZ);
    rows_tick(1030.9);
    assert(rows_n == 1);
    rows_tick(1031.1);
    assert(rows_n == 2 && !rows[0].known && rows[0].count == 1 && !strcmp(rows[0].name, "unknown 433.88 MHz"));
    row_text(&rows[0], say, sizeof say);
    assert(!strcmp(say, "48 ms"));
    unsigned key = rows[0].key;
    static const struct { int hz; float ms; int rows; } NEXT[] = {{-20000, 48, 2}, {-20000, 53, 2}, {10000, 53, 3}, {-20000, 70, 4}};
    for (int i = 0; i < 4; i++) {
        b.at += 10, b.offset = NEXT[i].hz, b.ms = NEXT[i].ms;
        rows_burst(&b, MHZ);
        rows_tick(b.at + 5);
        assert(rows_n == NEXT[i].rows);
    }
    assert(rows[2].key == key && rows[2].count == 3 && rows[3].known); // newest on top

    // a decode that comes after its burst was listed as unknown takes it from there
    decoded("{\"time\":\"@70.000000s\",\"model\":\"Late\",\"freq\":433.9}", 1000);
    assert(rows_n == 4 && !strcmp(rows[0].name, "Late") && rows[0].hz == 433900000 && rows[1].hz == 433930000);
    // and one without a burst is listed with the decoder's frequency
    decoded("{\"time\":\"@90.000000s\",\"model\":\"Weak\",\"channel\":3,\"freq1\":433.91,\"rssi\":-31.5,\"button\":\"up\"}", 1000);
    assert(rows_n == 5 && !strcmp(rows[0].name, "Weak 3") && rows[0].hz == 433910000 && rows[0].db == -31.5f);
    row_text(&rows[0], say, sizeof say);
    assert(!strcmp(say, "button up"));
    decoded("{\"time\":\"@91.0s\"}", 1000); // no model: not a device
    assert(rows_n == 5);

    for (int i = 0; i < 300; i++) { // a noisy place: the oldest go
        b.at += 10, b.offset = i * 30000, b.ms = 5;
        rows_burst(&b, MHZ);
        rows_tick(b.at + 5);
    }
    assert(rows_n == ROWS_MAX && rows[0].hz == MHZ + 299 * 30000);
}

static void pagers(void) {
    static const struct { const char *line, *text; } SAY[] = {
        {"{\"demod_name\":\"POCSAG1200\",\"address\":273040,\"function\":3,\"alpha\":\"+++TIME=0008300324<NUL>\"}", "273040  +++TIME=0008300324"},
        {"{\"demod_name\":\"POCSAG512\",\"address\":8,\"function\":0,\"numeric\":\"0123 456\"}", "8  0123 456"},
        {"{\"demod_name\":\"POCSAG512\",\"address\":9,\"function\":0,\"skyper\":\"Wetter<CR><LF>heute: <5 Grad\"}", "9  Wetter  heute: <5 Grad"},
        {"{\"capcode\":1234567,\"demod_name\":\"flex_alphanumeric\",\"message\":\"Call the desk\"}", "1234567  Call the desk"}};
    char out[220];
    for (int i = 0; i < 4; i++) {
        assert(pager_text(f, json_fields(SAY[i].line, f, 24), out, sizeof out));
        assert(!strcmp(out, SAY[i].text));
    }
    strcpy(out, "as it was");
    assert(!pager_text(f, json_fields("{\"demod_name\":\"POCSAG1200\",\"address\":671968,\"function\":1}", f, 24), out, sizeof out));
    assert(!pager_text(f, json_fields("{\"address\":5,\"alpha\":\"<NUL><NUL>\"}", f, 24), out, sizeof out)); // nothing to read
    assert(!pager_text(f, json_fields("{\"alpha\":\"nobody\"}", f, 24), out, sizeof out) && !strcmp(out, "as it was"));
}

static void children(void) {
    static uint8_t much[1 << 20];
    char line[200];
    static child c;
    char *cat[] = {"cat", NULL}, *sleeper[] = {"sleep", "9", NULL}, *gone[] = {"false", NULL}, *none[] = {"/nowhere", NULL};
    assert(child_start(&c, cat));
    assert(child_feed(&c, "one\ntw", 6, 0) && child_feed(&c, "o\n", 2, 0));
    int got = 0;
    for (int i = 0; i < 200 && got < 2; i++, usleep(5000))
        while (child_line(&c, line, sizeof line)) assert(!strcmp(line, got++ ? "two" : "one"));
    assert(got == 2);
    // more than the pipe takes at once arrives whole and in order
    size_t sent = 0, back = 0;
    for (int i = 0; i < 100000; i++) much[i] = (uint8_t)(i % 50 == 49 ? '\n' : 'a' + i / 50 % 26);
    for (int i = 0; i < 2000 && back < 2000 * 10; i++) {
        if (sent < 10) assert(child_feed(&c, much, 100000, 0)), sent++;
        else child_feed(&c, "", 0, 0), usleep(1000);
        while (child_line(&c, line, sizeof line)) assert(strlen(line) == 49 && line[0] == 'a' + (int)(back++ % 2000 % 26));
    }
    assert(back == 2000 * 10);
    child_stop(&c);
    assert(!c.pid);

    assert(child_start(&c, sleeper)); // never reads
    assert(child_feed(&c, much, sizeof much, 1000) && child_feed(&c, much, 2, 2900) && !child_feed(&c, much, 2, 3100));
    child_stop(&c);
    assert(child_start(&c, sleeper)); // a quiet child with nothing to read is fine
    assert(child_feed(&c, "", 0, 1000) && child_feed(&c, "", 0, 9000));
    child_stop(&c);
    char **dead[] = {gone, none};
    for (int i = 0; i < 2; i++) {
        assert(child_start(&c, dead[i]));
        usleep(100000);
        assert(!child_feed(&c, much, 2, 0)); // and no SIGPIPE
        child_stop(&c);
    }
}

// ---- recordings

static char folder[] = "/tmp/radio-test-XXXXXX";
static recorder rec;

// Reads the files of the folder in the order they were made into `all`, and removes them. Returns how many bytes.
static int collect(uint8_t *all, int max, int *files, const char *name) {
    char path[300], base[100];
    int n = 0;
    *files = 0;
    snprintf(base, sizeof base, "%.*s", (int)(strrchr(name, '.') - name), name);
    for (int i = 1; i < 100; i++) {
        if (i == 1) snprintf(path, sizeof path, "%s/%s", folder, name);
        else snprintf(path, sizeof path, "%s/%s-%d%s", folder, base, i, strrchr(name, '.'));
        FILE *file = fopen(path, "rb");
        if (!file) break;
        n += (int)fread(all + n, 1, (size_t)(max - n), file);
        fclose(file);
        remove(path);
        ++*files;
    }
    return n;
}

static void left_nothing(void) {
    DIR *d = opendir(folder);
    int n = 0;
    for (struct dirent *e; (e = readdir(d)); ) n += *e->d_name != '.';
    closedir(d);
    assert(!n);
}

static void begin(uint32_t hz, uint32_t rate, int wav) { // not across two seconds, the names have the time
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    if (t.tv_nsec > 500000000) usleep(520000);
    assert(record_start(&rec, folder, hz, rate, wav));
}

static void recording(void) {
    static uint8_t data[400000], back[800000];
    char name[80];
    int files, n;
    struct tm t = {.tm_year = 126, .tm_mon = 11, .tm_mday = 31, .tm_hour = 10, .tm_min = 49, .tm_sec = 12};
    record_name(name, sizeof name, 433920000, 250000, 0, &t);
    assert(!strcmp(name, "433.92M_250k_20261231-104912.cu8"));
    record_name(name, sizeof name, 7340125, 970200, 0, &t);
    assert(!strcmp(name, "7.340125M_970.2k_20261231-104912.cu8"));
    record_name(name, sizeof name, 100300000, 48000, 1, &t);
    assert(!strcmp(name, "100.300M_20261231-104912.wav"));

    assert(mkdtemp(folder));
    for (int i = 0; i < (int)sizeof data; i++) data[i] = (uint8_t)(i * 7 + i / 256);
    rec.split = 1000;
    begin(433920000, 250000, 0);
    snprintf(name, sizeof name, "%s", rec.name);
    for (int i = 0; i < 3500; i += 500) record_add(&rec, data + i, 500);
    record_stop(&rec);
    assert(!rec.problem && rec.bytes == 3500);
    n = collect(back, sizeof back, &files, name);
    assert(files == 4 && n == 3500 && !memcmp(back, data, 3500));

    rec.split = 0; // the usual 2 GB
    begin(433920000, 250000, 0); // two in the same second: the first one is not touched
    snprintf(name, sizeof name, "%s", rec.name);
    record_add(&rec, data, 100);
    record_stop(&rec);
    assert(record_start(&rec, folder, 433920000, 250000, 0));
    record_add(&rec, data + 100, 200);
    record_stop(&rec);
    n = collect(back, sizeof back, &files, name);
    assert(files == 2 && n == 300 && !memcmp(back, data, 300));

    begin(433920000, 250000, 0); // tuned somewhere else while it runs
    snprintf(name, sizeof name, "%s", rec.name);
    record_add(&rec, data, 100);
    assert(record_start(&rec, folder, 100240000, 960000, 0));
    record_add(&rec, data + 100, 60);
    record_stop(&rec);
    n = collect(back, sizeof back, &files, name);
    assert(files == 1 && n == 100);
    n = collect(back, sizeof back, &files, rec.name);
    assert(files == 1 && n == 60 && strstr(rec.name, "100.24M_960k_") == rec.name && !memcmp(back, data + 100, 60));

    begin(433920000, 250000, 0); // the card can't keep up: it stops, and what is there has no gap
    snprintf(name, sizeof name, "%s", rec.name);
    pthread_mutex_lock(&rec.writing); // the card pauses
    for (int i = 0; i < 100 && !rec.problem; i++) record_add(&rec, data, sizeof data);
    pthread_mutex_unlock(&rec.writing);
    assert(rec.problem && !strcmp(rec.problem, "Recording stopped, the card is too slow"));
    record_stop(&rec);
    n = collect(back, sizeof back, &files, name);
    assert(files == 1 && n == (int)sizeof back && !memcmp(back, data, sizeof data) && !memcmp(back + sizeof data, data, sizeof data));

    rec.spare = 1LL << 60;
    assert(!record_start(&rec, folder, 433920000, 250000, 0));
    assert(!strcmp(rec.problem, "Recording stopped, the card is full"));
    rec.spare = 0;
    assert(!record_start(&rec, "/nowhere", 433920000, 250000, 0) && !strcmp(rec.problem, "Can't write to the card"));
    record_stop(&rec); // nothing runs: nothing happens
    left_nothing();

    // sound: readable even if the Brick is switched off while recording
    begin(100300000, 48000, 1);
    snprintf(name, sizeof name, "%s", rec.name);
    record_add(&rec, data, 300000); // 3.1 s
    char path[200];
    snprintf(path, sizeof path, "%s/%s", folder, name);
    uint32_t head[11] = {0};
    for (int i = 0; i < 200 && head[10] < 300000 - 96000; i++) {
        usleep(10000);
        FILE *file = fopen(path, "rb");
        assert(fread(head, 1, 44, file) == 44);
        fclose(file);
    }
    assert(head[10] >= 300000 - 96000 && head[1] == head[10] + 36);
    record_stop(&rec);
    n = collect(back, sizeof back, &files, name);
    assert(files == 1 && n == 300044 && !memcmp(back + 44, data, 300000));
    memcpy(head, back, 44);
    assert(!memcmp(back, "RIFF", 4) && !memcmp(back + 8, "WAVEfmt ", 8) && !memcmp(back + 36, "data", 4));
    assert(head[10] == 300000 && head[6] == 48000 && head[7] == 96000);
    left_nothing();
    rmdir(folder);
}

// ---- sound

// The size of `hz` in the sound, and of everything else. Leaves out the first 0.2 s, while filters and volume settle.
static void tone_in(const int16_t *s, int n, int rate, double hz, double *tone, double *rest) {
    double re = 0, im = 0, all = 0;
    int from = rate / 5, count = (n - from) / rate * rate; // whole seconds, so other whole tones do not leak in
    if (!count) count = n - from;
    for (int i = from; i < from + count; i++) {
        re += s[i] * cos(2 * M_PI * hz * i / rate);
        im += s[i] * sin(2 * M_PI * hz * i / rate);
        all += (double)s[i] * s[i];
    }
    *tone = 2 * (re * re + im * im) / count / count;
    *rest = all / count - *tone;
}

// `hz` in the sound of `mode`, made the way a sender makes it, 240 kHz below the centre.
static void sender(tape *t, int mode, double hz, double seconds) {
    int n = (int)(seconds * t->rate);
    t->n = n;
    t->iq = realloc(t->iq, (size_t)n * 2);
    double phase = 0, swing = mode == WFM ? 50000 : 3000;
    for (int i = 0; i < n; i++) {
        double sound = sin(2 * M_PI * hz * i / t->rate), size = 0.3, off = -240000;
        if (mode == WFM || mode == NFM || mode == PAGER) off += swing * sound;
        if (mode == AM) size *= 1 + 0.5 * sound;
        if (mode == USB || mode == LSB) off += hz; // a lone tone is a carrier beside the frequency
        phase = fmod(phase + 2 * M_PI * off / t->rate, 2 * M_PI);
        t->iq[2 * i] = (uint8_t)(127.5 + 127 * size * cos(phase) + 1.5 * noise() + 0.5);
        t->iq[2 * i + 1] = (uint8_t)(127.5 + 127 * size * sin(phase) + 1.5 * noise() + 0.5);
    }
}

static int hear(const tape *t, int mode, int piece, int16_t *out, float squelch) {
    static demod m;
    int n = 0;
    demod_start(&m, mode, t->rate, -240000);
    m.squelch = squelch;
    for (int i = 0; i < t->n * 2; i += piece) n += demod_add(&m, t->iq + i, t->n * 2 - i < piece ? t->n * 2 - i : piece, out + n);
    return n;
}

static void sound(void) {
    static int16_t out[60000], again[60000];
    double tone, rest, other;
    tape t = {.rate = 960000};
    const int LISTEN[] = {WFM, NFM, AM, USB, LSB, PAGER};
    for (int i = 0; i < 6; i++) {
        int mode = LISTEN[i], rate = mode == PAGER ? 22050 : 48000;
        double hz = mode == LSB ? -1000 : 1000;
        t.rate = mode == PAGER ? 970200 : 960000;
        sender(&t, mode, hz, 1.2);
        int n = hear(&t, mode, 65536, out, 0);
        assert(n == rate * 12 / 10);
        tone_in(out, n, rate, 1000, &tone, &rest);
        assert(tone > 100 * rest && tone > 2000.0 * 2000); // 20 dB over the rest, and loud enough to hear
        assert(hear(&t, mode, mode == AM ? 2 : 1022, again, 0) == n && !memcmp(out, again, (size_t)n * 2));
    }
    // each sideband leaves out the other. Beside a tone that sets the volume, 40 dB down
    t.rate = 960000;
    for (int mode = USB; mode <= LSB; mode++) {
        double own = mode == USB ? 1 : -1;
        tape both = {.rate = 960000};
        sender(&t, mode, own * 1000, 1.2);
        sender(&both, mode, own * -1500, 1.2);
        for (int i = 0; i < t.n * 2; i++) t.iq[i] = (uint8_t)(t.iq[i] + both.iq[i] - 128);
        free(both.iq);
        int n = hear(&t, mode, 65536, out, 0);
        tone_in(out, n, 48000, 1000, &tone, &rest);
        tone_in(out, n, 48000, 1500, &other, &rest);
        assert(tone > 1e4 * other);
    }
    // 10 Hz off is heard as 10 Hz off
    sender(&t, USB, 1010, 1.2);
    int n = hear(&t, USB, 65536, out, 0);
    tone_in(out, n, 48000, 1010, &tone, &rest);
    assert(tone > 100 * rest);

    // the squelch lets the sender through and keeps the hiss out. The sender's -10 dB is what it says it is
    static demod m;
    demod_start(&m, NFM, 960000, -240000);
    sender(&t, NFM, 1000, 0.5);
    demod_add(&m, t.iq, t.n * 2, out);
    assert(fabsf(m.level + 10.5f) < 1);
    n = hear(&t, NFM, 65536, out, -20);
    tone_in(out, n, 48000, 1000, &tone, &rest);
    assert(tone > 100 * rest);
    t.n = 0;
    carrier(&t, 500000, 0, 0);
    n = hear(&t, NFM, 65536, out, -20);
    for (int i = 4800; i < n; i++) assert(!out[i]);

    t.rate = 250000; // a recording at a rate that has no sound: silence, and no harm
    assert(hear(&t, NFM, 65536, out, 0) == 0);
    for (uint32_t rate = 240000; rate <= 48000000; rate += 240000) { // nor at one whose filters would not fit
        demod_start(&m, WFM, rate, 0);
        assert(m.working == (rate <= 2880000));
        demod_start(&m, NFM, rate, 0);
        assert(m.working == (rate <= 2400000));
    }
    free(t.iq);
}

// The dongle's clock and the sound card's differ. Neither may run dry or fall behind.
static void clocks(void) {
    static queue q;
    int16_t in[1024], out[512];
    for (int ppm = -300; ppm <= 300; ppm += 100) {
        memset(&q, 0, sizeof q);
        double owed = 0;
        int dry = 0, longest = 0;
        for (int i = 0; i < 48000 * 60 / 512; i++) { // a minute
            owed += 512 * (1 + ppm / 1e6);
            if (i % 2 == 0) { // the dongle comes in larger pieces
                int n = (int)owed;
                for (int j = 0; j < n; j++) in[j % 1024] = 1000;
                queue_add(&q, in, n > 1024 ? 1024 : n);
                owed -= n > 1024 ? 1024 : n;
            }
            dry += !queue_take(&q, out, 512, 4800) && i > 20;
            if (q.n > longest) longest = q.n;
        }
        assert(!dry && longest < 4800 + 2400);
    }
    memset(&q, 0, sizeof q);
    assert(!queue_take(&q, out, 512, 4800) && !out[0] && !out[511]); // nothing there: silence
    for (int i = 0; i < 100; i++) queue_add(&q, in, 1024);           // a jam: what is too old is dropped
    assert(queue_take(&q, out, 512, 4800) && q.n <= 4800);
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
    json();
    list();
    pagers();
    children();
    recording();
    sound();
    clocks();
    printf("radio ok\n");
    return 0;
}
