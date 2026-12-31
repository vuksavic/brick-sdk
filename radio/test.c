// Checks the radio code on this machine, without a dongle: make test
#include <assert.h>
#include <sys/stat.h>
#include "dongle.h"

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

int main(void) {
    v3("RTLSDRBlog", "Blog V3");
    v3("Realtek", "RTL2838UHIDIR"); // what older ones say
    v4("Blog V4");
    v4("Blog V4L");
    reading();
    printf("radio ok\n");
    return 0;
}
