// The tuner's bands, how it seeks, the stations you keep, and what is known of a DAB block. Needs dsp.h. No drawing.
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { BAND_FM, BAND_AM, BAND_DAB, BANDS };
typedef struct { const char *name; int low, high, step, near, mode; } band; // Hz; `near` is what is measured to each side
static const band BAND[BANDS] = {
    {"FM", 87500000, 108000000, 100000, 40000, WFM},
    {"AM", 531000, 1602000, 9000, 3600, AM}, // medium wave as in Europe, Africa and Asia. The Americas have steps of 10
    {"DAB+", 0, 0, 0, 0, DAB}};

#define BLOCKS 38
static const struct { const char *name; int khz; } BLOCK[BLOCKS] = {
    {"5A", 174928}, {"5B", 176640}, {"5C", 178352}, {"5D", 180064}, {"6A", 181936}, {"6B", 183648}, {"6C", 185360}, {"6D", 187072},
    {"7A", 188928}, {"7B", 190640}, {"7C", 192352}, {"7D", 194064}, {"8A", 195936}, {"8B", 197648}, {"8C", 199360}, {"8D", 201072},
    {"9A", 202928}, {"9B", 204640}, {"9C", 206352}, {"9D", 208064}, {"10A", 209936}, {"10B", 211648}, {"10C", 213360}, {"10D", 215072},
    {"11A", 216928}, {"11B", 218640}, {"11C", 220352}, {"11D", 222064}, {"12A", 223936}, {"12B", 225648}, {"12C", 227360}, {"12D", 229072},
    {"13A", 230784}, {"13B", 232496}, {"13C", 234208}, {"13D", 235776}, {"13E", 237488}, {"13F", 239200}};

// ---- seeking: the spectrum shows many channels at once, so the dongle moves only when those are all looked at

#define STATION_DB 10 // over the noise

typedef struct {
    int by;   // -1 or 1, 0 when not seeking
    int look; // the channel to look at next, or the station it found
    int left; // channels until it has been everywhere
} seek;

static int channel_step(const band *b, int hz, int by) {
    hz += by * b->step;
    return hz > b->high ? b->low : hz < b->low ? b->high : hz;
}

static void seek_start(seek *s, const band *b, int hz, int by) {
    hz = b->low + (hz - b->low + b->step / 2) / b->step * b->step; // onto a channel
    *s = (seek){by, channel_step(b, hz, by), (b->high - b->low) / b->step + 1};
}

// What to tune to meanwhile, so that the next channel shows with room behind it. See receiver_centre.
static int seek_tuned(const seek *s) { return s->look - (s->by > 0 ? 100000 : 400000); }

// The strength around a channel, in dB.
static float channel_db(const float *db, uint32_t centre, uint32_t rate, int hz, int near) {
    double bin = (double)rate / BINS, middle = BINS / 2 + ((double)hz - centre) / bin;
    int from = (int)(middle - near / bin), to = (int)(middle + near / bin);
    float sum = 0;
    for (int i = from; i <= to; i++) sum += db[i];
    return sum / (float)(to - from + 1);
}

// Looks at the channels this spectrum shows. Returns 1 with a station in s->look, 0 when the dongle has to
// move on to seek_tuned, and -1 when there is no station.
static int seek_look(seek *s, const band *b, const float *db, float noise, uint32_t centre, uint32_t rate) {
    for (; s->left; s->left--, s->look = channel_step(b, s->look, s->by)) {
        if (llabs((long long)s->look - centre) + b->step + b->near > rate * 0.45) return 0;
        float here = channel_db(db, centre, rate, s->look, b->near);
        if (here > noise + STATION_DB && here >= channel_db(db, centre, rate, s->look - b->step, b->near) &&
            here > channel_db(db, centre, rate, s->look + b->step, b->near)) return 1;
    }
    return -1;
}

// ---- the stations you keep, lowest first, 0 for a free place

#define KEPT 12

// Keeps a station, or forgets it when it was kept. Returns 1, 0, or -1 when all places are taken.
static int keep(int *kept, int hz) {
    int n = 0, at = 0;
    while (n < KEPT && kept[n]) n++;
    while (at < n && kept[at] < hz) at++;
    if (at < n && kept[at] == hz) {
        memmove(kept + at, kept + at + 1, (size_t)(KEPT - 1 - at) * sizeof *kept);
        kept[KEPT - 1] = 0;
        return 0;
    }
    if (n == KEPT) return -1;
    memmove(kept + at + 1, kept + at, (size_t)(n - at) * sizeof *kept);
    kept[at] = hz;
    return 1;
}

// The kept station before or after `hz`, around the ends. 0 when there is none.
static int kept_next(const int *kept, int hz, int by) {
    int n = 0, at = 0;
    while (n < KEPT && kept[n]) n++;
    if (!n) return 0;
    if (by > 0) {
        while (at < n && kept[at] <= hz) at++;
        return kept[at % n];
    }
    while (at < n && kept[at] < hz) at++;
    return kept[(at + n - 1) % n];
}

// ---- a DAB block, from what radio-dab says: see dab.cpp

#define DAB_MAX 64 // stations in a block

typedef struct {
    char block[68], text[260]; // its name, and what the station that plays says
    int sync;                  // it is received
    float snr;                 // dB
    int n;
    struct { int id; char name[68]; } station[DAB_MAX]; // by name
} dab_info;

static int dab_at(const dab_info *d, int id) {
    for (int i = 0; i < d->n; i++)
        if (d->station[i].id == id) return i;
    return -1;
}

// Copies text off the air: no control characters, no spaces at the end, not cut inside a letter.
static void dab_text(char *out, int size, const char *s, int n) {
    if (n > size - 1)
        for (n = size - 1; n && (s[n] & 0xc0) == 0x80; n--) {}
    for (int i = 0; i < n; i++) out[i] = (unsigned char)s[i] < 32 || s[i] == 127 ? ' ' : s[i];
    while (n && out[n - 1] == ' ') n--;
    out[n] = 0;
}

static void dab_take(dab_info *d, char kind, const char *data, int n) {
    char s[300], name[sizeof d->station->name];
    int id, skip = 0;
    if (kind == 'E') dab_text(d->block, sizeof d->block, data, n);
    if (kind == 'T') dab_text(d->text, sizeof d->text, data, n);
    dab_text(s, sizeof s, data, n);
    if (kind == 'Q') sscanf(s, "%d %f", &d->sync, &d->snr);
    if (kind != 'S' || sscanf(s, "%x %n", (unsigned *)&id, &skip) != 1 || !skip || !s[skip]) return;
    dab_text(name, sizeof name, s + skip, (int)strlen(s + skip));
    int at = dab_at(d, id);
    if (at >= 0) memmove(d->station + at, d->station + at + 1, (size_t)(--d->n - at) * sizeof *d->station);
    if (d->n == DAB_MAX) return;
    for (at = d->n; at && strcmp(d->station[at - 1].name, name) > 0; at--) d->station[at] = d->station[at - 1];
    d->station[at].id = id;
    strcpy(d->station[at].name, name);
    d->n++;
}
