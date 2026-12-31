// What the samples of a radio dongle say: the spectrum, and the bursts of remotes and sensors. No drawing.
// Samples are pairs of bytes, I and Q, 127.5 is zero. A piece of them always has whole pairs.
#include <math.h>
#include <stdint.h>
#include <string.h>

#define BINS 1024

typedef struct { float re, im; } iq;

// ---- the spectrum

static iq turn[BINS / 2];     // steps around the circle
static float window[BINS];    // Hann, so a strong signal does not spill over the whole width
static uint16_t swapped[BINS]; // where each input goes: its number with the bits in reverse

static void fft_start(void) {
    if (swapped[1]) return;
    for (int i = 0; i < BINS; i++) {
        if (i < BINS / 2) turn[i] = (iq){cosf(2 * (float)M_PI * i / BINS), -sinf(2 * (float)M_PI * i / BINS)};
        window[i] = 0.5f - 0.5f * cosf(2 * (float)M_PI * i / BINS);
        for (int bit = 1, to = BINS / 2; bit < BINS; bit *= 2, to /= 2)
            if (i & bit) swapped[i] = (uint16_t)(swapped[i] | to);
    }
}

// The power in each bin, lowest frequency first. A carrier of full size gives 1.
static void fft(const iq *in, float *power) {
    static iq x[BINS]; // used by the signal thread only
    for (int i = 0; i < BINS; i++) x[swapped[i]] = (iq){in[i].re * window[i], in[i].im * window[i]};
    for (int half = 1; half < BINS; half *= 2)
        for (int from = 0; from < BINS; from += 2 * half)
            for (int i = 0; i < half; i++) {
                iq w = turn[i * (BINS / 2 / half)], *a = &x[from + i], *b = a + half;
                iq t = {b->re * w.re - b->im * w.im, b->re * w.im + b->im * w.re};
                *b = (iq){a->re - t.re, a->im - t.im};
                *a = (iq){a->re + t.re, a->im + t.im};
            }
    const float full = 4.0f / BINS / BINS; // the window halves the size
    for (int i = 0; i < BINS; i++) {
        const iq *b = &x[(i + BINS / 2) % BINS];
        power[i] = (b->re * b->re + b->im * b->im) * full;
    }
}

// Samples in blocks of BINS, without the false signal the dongle has at its centre.
typedef struct {
    iq block[BINS], centre;
    int n, begun;
} blocks;

// Takes samples until a block is full. Returns how many bytes it took; the block is full when b->n is BINS.
static int blocks_fill(blocks *b, const uint8_t *data, int n) {
    int i = 0;
    if (b->n == BINS) b->n = 0;
    for (; i + 1 < n && b->n < BINS; i += 2)
        b->block[b->n++] = (iq){(data[i] - 127.5f) / 127.5f, (data[i + 1] - 127.5f) / 127.5f};
    if (b->n < BINS) return i;
    iq mean = {0, 0};
    for (int j = 0; j < BINS; j++) mean.re += b->block[j].re / BINS, mean.im += b->block[j].im / BINS;
    float speed = b->begun ? 1 / 64.f : 1; // slow, so a short signal at the centre is still seen
    b->begun = 1;
    b->centre.re += (mean.re - b->centre.re) * speed;
    b->centre.im += (mean.im - b->centre.im) * speed;
    for (int j = 0; j < BINS; j++) b->block[j].re -= b->centre.re, b->block[j].im -= b->centre.im;
    return i;
}

static float to_db(float power) { return 10 * log10f(power + 1e-12f); }

typedef struct {
    blocks in;
    float peak[BINS]; // the highest power since the last spectrum_take
} spectrum;

static void spectrum_add(spectrum *s, const uint8_t *data, int n) {
    float power[BINS];
    fft_start();
    for (int used; n > 1; data += used, n -= used) {
        used = blocks_fill(&s->in, data, n);
        if (s->in.n < BINS) return;
        fft(s->in.block, power);
        for (int i = 0; i < BINS; i++)
            if (power[i] > s->peak[i]) s->peak[i] = power[i];
    }
}

// The peaks since the last call, in dB of full size, so a burst of a few ms is not averaged away.
static void spectrum_take(spectrum *s, float out[BINS]) {
    for (int i = 0; i < BINS; i++) out[i] = to_db(s->peak[i]);
    memset(s->peak, 0, sizeof s->peak);
}

// ---- bursts

#define STEPS_MS 50      // the power is kept in steps of 20 us
#define QUIET_MS 100     // a burst ends after this long: the repeats of one press are one burst
#define LONGEST_MS 5000  // longer than this is not a burst but the new noise floor
#define BEFORE 100       // steps kept from before a burst

typedef struct {
    double at;       // seconds since the first sample
    float ms, db;
    int32_t offset;  // Hz from the centre
    int n;
    uint32_t us[64]; // on, off, on ... of its first pulses and gaps
} burst;

typedef struct {
    float over;                        // how many dB over the floor a burst starts
    uint32_t rate;
    blocks in;
    float last[BINS], sum[BINS];       // spectrum of the last block, and of the whole burst
    float step, ms, floor;             // power so far in this step and in this ms, and the noise floor
    int step_n, ms_n, quiet, active;   // samples in this step, steps in this ms, ms since the burst was heard
    int samples;                       // in a step
    int n;
    float env[(LONGEST_MS + QUIET_MS + 8) * STEPS_MS];
    double first;                      // number of the step in env[0]
} finder;

static void finder_start(finder *f, uint32_t rate) {
    float over = f->over ? f->over : 10;
    memset(f, 0, sizeof *f);
    f->over = over;
    f->rate = rate;
    f->samples = (int)(rate / (1000 * STEPS_MS));
    fft_start();
}

// Measures the burst in f->env.
static void finder_measure(const finder *f, burst *b) {
    float peak = 0, step_us = f->samples * 1e6f / f->rate, power = 0;
    int from = -1, to = 0, on = 0, since = 0, ons = 0, bin = 0;
    memset(b, 0, sizeof *b);
    for (int i = 0; i < f->n; i++)
        if (f->env[i] > peak) peak = f->env[i];
    float half = peak / 4 > f->floor * 4 ? peak / 4 : f->floor * 4; // half its size
    for (int i = 0; i < f->n; i++) {
        int now = f->env[i] > half;
        if (now) power += f->env[i], ons++, to = i + 1;
        if (now && from < 0) from = since = i;
        if (now != on && i > since && b->n < 64) b->us[b->n++] = (uint32_t)((i - since) * step_us + 0.5f);
        if (now != on) since = i;
        on = now;
    }
    if (b->n % 2 == 0 && b->n && b->n < 64) b->n--; // no gap after the last pulse
    for (int i = 1; i < BINS; i++)
        if (f->sum[i] > f->sum[bin]) bin = i;
    b->at = (f->first + (from < 0 ? 0 : from)) * f->samples / f->rate;
    b->ms = (float)(to - (from < 0 ? 0 : from)) * step_us / 1000;
    b->db = to_db(ons ? power / (float)ons : peak);
    b->offset = (int32_t)((bin - BINS / 2) * (double)f->rate / BINS);
}

// A step of 20 us is over. Returns 1 when a burst ended with it.
static int finder_step(finder *f, float power, burst *out) {
    int ended = 0;
    f->env[f->n++] = power;
    f->ms += power / STEPS_MS;
    if (++f->ms_n < STEPS_MS) return 0;
    float ms = f->ms;
    f->ms = 0, f->ms_n = 0;
    if (!f->floor) f->floor = ms;
    int loud = ms > f->floor * powf(10, f->over / 10);
    if (loud && !f->active) {
        f->active = 1;
        memcpy(f->sum, f->last, sizeof f->sum); // it may have begun in that block
    }
    if (f->active) {
        f->quiet = loud ? 0 : f->quiet + 1;
        ended = f->quiet == QUIET_MS;
        if (ended) finder_measure(f, out);
        if (ended || f->n >= LONGEST_MS * STEPS_MS) f->active = f->quiet = 0;
        if (!f->active && !ended) f->floor = ms;
    } else f->floor += (ms - f->floor) * (ms < f->floor ? 0.1f : 0.01f);
    if (f->floor < 1e-5f) f->floor = 1e-5f; // the rounding of the samples
    if (!f->active && f->n >= 2 * BEFORE) {
        memmove(f->env, f->env + f->n - BEFORE, BEFORE * sizeof *f->env);
        f->first += f->n - BEFORE;
        f->n = BEFORE;
    }
    return ended;
}

// Returns how many bursts ended in these samples, at most `max`.
static int finder_add(finder *f, const uint8_t *data, int n, burst *out, int max) {
    int found = 0;
    burst b;
    for (int used; n > 1; data += used, n -= used) {
        used = blocks_fill(&f->in, data, n);
        if (f->in.n < BINS) break;
        fft(f->in.block, f->last);
        for (int i = 0; f->active && i < BINS; i++) f->sum[i] += f->last[i];
        for (int i = 0; i < BINS; i++) {
            f->step += f->in.block[i].re * f->in.block[i].re + f->in.block[i].im * f->in.block[i].im;
            if (++f->step_n < f->samples) continue;
            if (finder_step(f, f->step / (float)f->samples, &b) && found < max) out[found++] = b;
            f->step = 0, f->step_n = 0;
        }
    }
    return found;
}

// ---- the receiver

enum { WFM, NFM, AM, USB, LSB, PAGER, MODES, DAB = MODES };

// Where to tune the dongle to hear `hz`: off to the side, away from the false signal at its centre. It stays where it
// is while that is good enough, so small steps only move the mark on the waterfall.
static uint32_t receiver_centre(uint32_t hz, uint32_t centre) {
    int64_t below = (int64_t)centre - hz;
    return below >= 120000 && below <= 380000 ? centre : hz + 240000;
}

// What is heard around the frequency, in Hz.
static const int WIDTH[MODES][2] = {{-100000, 100000}, {-8000, 8000}, {-5000, 5000}, {300, 2700}, {-2700, -300}, {-8000, 8000}};

#define TAPS 401
#define FIR_ROOM 4096

typedef struct {
    int taps, every, have; // one sample out for `every` in
    iq tap[TAPS], in[TAPS + FIR_ROOM];
} fir;

// Lets through `low` to `high`, both as parts of the sample rate. Blackman, so the rest is 70 dB down.
static void fir_start(fir *f, int taps, int every, double low, double high) {
    double half = (high - low) / 2, centre = (high + low) / 2, sum = 0;
    memset(f, 0, sizeof *f);
    f->taps = taps, f->every = every;
    f->have = taps - every; // of silence, so the first sample out comes after `every` in
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < taps; i++) {
            double x = i - (taps - 1) / 2.0, turn = 2 * M_PI * i / (taps - 1);
            double h = (x ? sin(2 * M_PI * half * x) / (M_PI * x) : 2 * half) * (0.42 - 0.5 * cos(turn) + 0.08 * cos(2 * turn));
            if (!pass) sum += h;
            else f->tap[i] = (iq){ // newest sample last, so turning backwards
                (float)(h / sum * cos(2 * M_PI * centre * x)), (float)(-h / sum * sin(2 * M_PI * centre * x))};
        }
}

static int fir_run(fir *f, const iq *in, int n, iq *out) {
    int made = 0, at = 0;
    while (n) {
        int take = TAPS + FIR_ROOM - f->have < n ? TAPS + FIR_ROOM - f->have : n;
        memcpy(f->in + f->have, in, (size_t)take * sizeof *in);
        f->have += take, in += take, n -= take;
        for (at = 0; at + f->taps <= f->have; at += f->every) {
            const float *x = &f->in[at].re, *h = &f->tap[0].re;
            float rr = 0, ii = 0, ri = 0, ir = 0;
            for (int i = 0; i < 2 * f->taps; i += 2) {
                rr += x[i] * h[i], ii += x[i + 1] * h[i + 1];
                ri += x[i] * h[i + 1], ir += x[i + 1] * h[i];
            }
            out[made++] = (iq){rr - ii, ri + ir};
        }
        f->have -= at;
        memmove(f->in, f->in + at, (size_t)f->have * sizeof *in);
    }
    return made;
}

typedef struct {
    int mode;
    float squelch;         // silence below this many dB, 0 for none
    float level;           // dB of what is around the frequency
    uint32_t rate;
    int working;           // there is sound at this rate
    iq at, step;           // turns the frequency to 0
    int turned;
    fir first, channel, last;
    iq before;             // the last sample, for FM
    float smooth, mean, volume, power;
    int open;
} demod;

// `shift` is the wanted frequency, in Hz from the dongle's centre. Fine to call while it plays.
static void demod_tune(demod *d, int32_t shift) {
    double turn = -2 * M_PI * shift / d->rate;
    d->step = (iq){(float)cos(turn), (float)sin(turn)};
}

static void demod_start(demod *d, int mode, uint32_t rate, int32_t shift) {
    int out = mode == PAGER ? 22050 : 48000, wide = mode == WFM ? 240000 : out, every = (int)rate / wide;
    memset(d, 0, sizeof *d);
    d->mode = mode;
    d->rate = rate;
    d->at.re = 1;
    if (mode == DAB) return; // has its own decoder, see dab.cpp
    int taps = (mode == WFM ? 33 : 8) * every + 1;
    d->working = rate % (uint32_t)wide == 0 && every > 0 && taps <= TAPS;
    if (!d->working) return;
    fir_start(&d->first, taps, every, -0.5 / every, 0.5 / every);
    if (mode == WFM) fir_start(&d->last, 199, 5, -16500 / 240000.0, 16500 / 240000.0);
    else fir_start(&d->channel, 257, 1, (double)WIDTH[mode][0] / out, (double)WIDTH[mode][1] / out);
    demod_tune(d, shift);
}

// The change of angle since the sample before: FM.
static float demod_angle(demod *d, iq x) {
    iq b = d->before;
    d->before = x;
    return atan2f(x.im * b.re - x.re * b.im, x.re * b.re + x.im * b.im);
}

static float demod_one(demod *d, iq x) {
    float v;
    switch (d->mode) {
    case NFM:
        v = demod_angle(d, x) / 0.654f; // 5 kHz is full size
        d->mean += (v - d->mean) * 0.026f;                  // below 200 Hz: tones for other radios, and being off
        d->smooth += (v - d->mean - d->smooth) * 0.0385f;   // 530 us, what senders do to voices the other way
        return d->smooth * 2.5f;
    case PAGER: return demod_angle(d, x) / 1.425f * 0.8f;
    case AM:
        v = sqrtf(x.re * x.re + x.im * x.im);
        d->mean += (v - d->mean) * 0.002f;
        return (v - d->mean) / (d->mean + 1e-6f) * 0.6f;
    default: // sideband
        v = fabsf(x.re);
        d->volume += (v - d->volume) * (v > d->volume ? 0.02f : 0.00004f); // up at once, down in half a second
        return x.re / (d->volume + 1e-6f) * 0.4f;
    }
}

// Turns samples into sound: 48000 per second, or 22050 for PAGER. Returns how many.
static int demod_add(demod *d, const uint8_t *data, int n, int16_t *out) {
    static iq x[FIR_ROOM], y[FIR_ROOM], z[FIR_ROOM]; // used by the signal thread only
    int made = 0;
    if (!d->working) return 0;
    for (int took; n > 1; data += took, n -= took) {
        took = n < 2 * FIR_ROOM ? n & ~1 : 2 * FIR_ROOM;
        for (int i = 0; i < took / 2; i++) {
            iq a = d->at, s = d->step, v = {(data[2 * i] - 127.5f) / 127.5f, (data[2 * i + 1] - 127.5f) / 127.5f};
            x[i] = (iq){v.re * a.re - v.im * a.im, v.re * a.im + v.im * a.re};
            a = (iq){a.re * s.re - a.im * s.im, a.re * s.im + a.im * s.re};
            if (++d->turned == 1024) { // rounding makes it grow or shrink
                float size = 1 / sqrtf(a.re * a.re + a.im * a.im);
                a.re *= size, a.im *= size;
                d->turned = 0;
            }
            d->at = a;
        }
        int m = fir_run(&d->first, x, took / 2, y);
        iq *now = y;
        if (d->mode != WFM) m = fir_run(&d->channel, y, m, z), now = z;
        float slow = d->mode == WFM ? 1 / 4800.f : 1 / 960.f; // 20 ms
        for (int i = 0; i < m; i++) d->power += (now[i].re * now[i].re + now[i].im * now[i].im - d->power) * slow;
        if (d->mode == WFM) {
            for (int i = 0; i < m; i++) {
                d->smooth += (demod_angle(d, y[i]) / 1.963f - d->smooth) * 0.08f; // 75 kHz is full size; 50 us
                x[i] = (iq){d->smooth * 0.8f, 0};
            }
            m = fir_run(&d->last, x, m, z);
        }
        d->level = to_db(d->power);
        d->open = d->mode == PAGER || !d->squelch || d->level > d->squelch - (d->open ? 2 : 0);
        for (int i = 0; i < m; i++) {
            float v = d->mode == WFM ? z[i].re : demod_one(d, z[i]);
            v = !d->open ? 0 : v < -1 ? -1 : v > 1 ? 1 : v;
            out[made++] = (int16_t)(v * 32767);
        }
    }
    return made;
}

// ---- between the dongle and the sound card, whose clocks differ a little

#define QUEUE 48000

typedef struct {
    int16_t s[QUEUE];
    int from, n;
    int playing; // enough was there to start
} queue;

static void queue_add(queue *q, const int16_t *s, int n) {
    for (int i = 0; i < n && q->n < QUEUE; i++, q->n++) q->s[(q->from + q->n) % QUEUE] = s[i];
}

// Takes n samples and keeps about `keep` waiting: one is left out or repeated now and then. Returns 0 for silence.
static int queue_take(queue *q, int16_t *out, int n, int keep) {
    if (q->n >= keep) q->playing = 1;
    if (q->n < n + 1) q->playing = 0;
    if (!q->playing) {
        memset(out, 0, (size_t)n * sizeof *out);
        return 0;
    }
    int skip = q->n > 3 * keep ? q->n - keep : q->n > keep + keep / 5; // far too much: jump
    if (q->n < keep - keep / 5) skip = -1;
    for (int i = 0; i < n; i++) out[i] = q->s[(q->from + i) % QUEUE];
    q->from = (q->from + n + skip) % QUEUE;
    q->n -= n + skip;
    return 1;
}
