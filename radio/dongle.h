// The RTL-SDR dongle: a Blog V3, a Blog V4, or a raw recording in its place. No drawing.
#include <rtl-sdr.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define TUNER_FROM 24000000u // a V3's tuner starts here

typedef struct {
    rtlsdr_dev_t *dev;         // NULL when closed or reading a file
    FILE *file;                // a .cu8 in place of a dongle
    char name[64];             // "RTLSDRBlog Blog V4", for the log
    int v4, direct, gain, ppm; // gain in tenths of dB, -1 automatic
    uint32_t centre, rate;
    atomic_int stop;
    void (*got)(const uint8_t *iq, int n, void *ctx);
    void *ctx;
} dongle;

// Opens the first dongle, or `file`, whose name says how it was made: 433.92M_250k_....cu8
// Returns 1 when it is open, 0 when there is no dongle, -1 when it can't be opened.
static int dongle_open(dongle *d, const char *file) {
    memset(d, 0, sizeof *d);
    d->gain = -1;
    if (file) {
        const char *name = strrchr(file, '/');
        double mhz, khz;
        name = name ? name + 1 : file;
        if (sscanf(name, "%lfM_%lfk", &mhz, &khz) != 2) return -1;
        if (!(mhz >= 0 && mhz <= 2000 && khz >= 225 && khz <= 3200)) return -1; // what a dongle can do; also not nan
        if (!(d->file = fopen(file, "rb"))) return -1;
        d->centre = (uint32_t)(mhz * 1e6 + 0.5);
        d->rate = (uint32_t)(khz * 1e3 + 0.5);
        snprintf(d->name, sizeof d->name, "%s", name);
        return 1;
    }
    if (!rtlsdr_get_device_count()) return 0;
    if (rtlsdr_open(&d->dev, 0)) {
        d->dev = NULL;
        return -1;
    }
    char maker[256] = "", product[256] = "", serial[256] = "";
    rtlsdr_get_usb_strings(d->dev, maker, product, serial);
    snprintf(d->name, sizeof d->name, "%.30s %.30s", maker, product);
    d->v4 = !strcmp(maker, "RTLSDRBlog") && !strncmp(product, "Blog V4", 7); // V4 and V4L
    return 1;
}

// Picks the nearest gain the tuner has. -1 is automatic.
static int dongle_gain(dongle *d, int gain) {
    d->gain = gain;
    if (!d->dev) return 1;
    int n = rtlsdr_get_tuner_gains(d->dev, NULL), *has = n > 0 ? malloc((size_t)n * sizeof *has) : NULL;
    if (gain >= 0 && has) {
        n = rtlsdr_get_tuner_gains(d->dev, has);
        d->gain = has[0];
        for (int i = 1; i < n; i++)
            if (abs(has[i] - gain) < abs(d->gain - gain)) d->gain = has[i];
    }
    free(has);
    if (d->direct) return 1; // no tuner in use, dongle_tune sets it later
    if (gain < 0) return !rtlsdr_set_tuner_gain_mode(d->dev, 0);
    return !rtlsdr_set_tuner_gain_mode(d->dev, 1) && !rtlsdr_set_tuner_gain(d->dev, d->gain);
}

static int dongle_ppm(dongle *d, int ppm) {
    int same = d->ppm == ppm;
    d->ppm = ppm;
    return !d->dev || same || !rtlsdr_set_freq_correction(d->dev, ppm);
}

// Below 24 MHz a V3 has to take the antenna past its tuner, and coming back resets the tuner. The driver does
// what a V4 needs by itself. A file stays as it was recorded: look at d->centre and d->rate afterwards.
static int dongle_tune(dongle *d, uint32_t centre, uint32_t rate) {
    if (!d->dev) return 1;
    int direct = !d->v4 && centre < TUNER_FROM, ok;
    if (d->direct && !direct) {
        // the frequency goes first: turning direct sampling off retunes to the last one set
        ok = !rtlsdr_set_center_freq(d->dev, centre) && !rtlsdr_set_direct_sampling(d->dev, 0);
        if (ok) {
            d->direct = 0;
            ok = !rtlsdr_set_sample_rate(d->dev, rate) && dongle_gain(d, d->gain);
        }
    } else {
        int change = d->direct != direct;
        ok = !change || !rtlsdr_set_direct_sampling(d->dev, 2);
        if (ok) d->direct = direct;
        if (ok && (change || rate != d->rate)) ok = !rtlsdr_set_sample_rate(d->dev, rate);
        ok = ok && !rtlsdr_set_center_freq(d->dev, centre);
    }
    d->centre = ok ? centre : 0;
    d->rate = ok ? rate : 0; // set again next time
    return ok;
}

static void dongle_stop(dongle *d) {
    d->stop = 1; // dongle_got looks at it, in case reading has not started yet
    if (d->dev) rtlsdr_cancel_async(d->dev);
}

static void dongle_got(unsigned char *iq, uint32_t n, void *ctx) {
    dongle *d = ctx;
    if (d->stop) rtlsdr_cancel_async(d->dev);
    else d->got(iq, (int)n, d->ctx);
}

// Hands every sample to `got`, until dongle_stop or until the dongle is gone.
static void dongle_read(dongle *d, void (*got)(const uint8_t *iq, int n, void *ctx), void *ctx) {
    d->got = got;
    d->ctx = ctx;
    if (d->dev) {
        rtlsdr_reset_buffer(d->dev);
        rtlsdr_read_async(d->dev, dongle_got, d, 32, 16384); // 33 ms at 250 kS/s; the driver's own size is half a second
        return;
    }
    static uint8_t iq[2 * 64000];
    int n = (int)(d->rate / 50) * 2; // 20 ms
    if (n > (int)sizeof iq) n = sizeof iq;
    while (!d->stop) {
        int have = (int)fread(iq, 1, (size_t)n, d->file) & ~1;
        if (have) got(iq, have, ctx);
        else if (fseek(d->file, 0, SEEK_END) || ftell(d->file) < 2) return; // empty
        if (have < n) rewind(d->file);
        usleep((unsigned)(have / 2 * 1e6 / d->rate));
    }
}

static void dongle_close(dongle *d) {
    if (d->dev) rtlsdr_close(d->dev);
    if (d->file) fclose(d->file);
    d->dev = NULL;
    d->file = NULL;
}
