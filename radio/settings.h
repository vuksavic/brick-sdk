// What the Radio app remembers, as "name value" lines in settings.txt. Needs dsp.h and tuner.h.
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LOWEST 500000 // Hz
#define HIGHEST 1766000000
static const int STEPS[] = {10, 100, 1000, 5000, 10000, 12500, 25000, 100000, 1000000}; // Hz

typedef struct {
    int gain;    // tenths of dB, -1 automatic
    int squelch; // dB of full size, 0 off
    int over;    // dB over the noise where a burst starts
    int rate433; // samples per second in the 433 view
    int ppm;     // frequency correction
    int hz, mode, step; // of the receiver; step is an index into STEPS
    int band, fm, am, block, station; // of the tuner; block is an index into BLOCK, station its id
    int kept[2][KEPT];  // FM and AM
} settings;

#define DEFAULTS {-1, 0, 10, 250000, 0, 100000000, WFM, 7, BAND_FM, 98000000, 999000, 0, 0, {{0}}}
#define SETTINGS 13 // and then the kept stations
static const struct { const char *name; int low, high; } SETTING[SETTINGS] = {
    {"gain", -1, 500}, {"squelch", -90, 0}, {"threshold", 4, 30}, {"rate433", 250000, 960000}, {"ppm", -200, 200},
    {"hz", LOWEST, HIGHEST}, {"mode", 0, MODES - 1}, {"step", 0, (int)(sizeof STEPS / sizeof *STEPS) - 1},
    {"band", 0, BANDS - 1}, {"fm", 87500000, 108000000}, {"am", 531000, 1602000}, {"block", 0, BLOCKS - 1}, {"station", 0, 0x7fffffff}};

static int *setting(settings *s, int i) {
    int *at[SETTINGS] = {&s->gain, &s->squelch, &s->over, &s->rate433, &s->ppm, &s->hz, &s->mode, &s->step,
                         &s->band, &s->fm, &s->am, &s->block, &s->station};
    return at[i];
}

// A line it can't use is left out, so a damaged file costs only what is damaged.
static void settings_load(settings *s, const char *path) {
    char line[80], name[20];
    int value;
    FILE *f = fopen(path, "r");
    while (f && fgets(line, sizeof line, f)) {
        int which = !strncmp(line, "kept_am", 7);
        const band *b = &BAND[which];
        if (sscanf(line, which ? "kept_am %d" : "kept_fm %d", &value) == 1 && value >= b->low && value <= b->high &&
            (value - b->low) % b->step == 0 && kept_next(s->kept[which], value - 1, 1) != value) keep(s->kept[which], value);
        for (int i = 0; i < SETTINGS && sscanf(line, "%19s %d", name, &value) == 2; i++)
            if (!strcmp(name, SETTING[i].name) && value >= SETTING[i].low && value <= SETTING[i].high &&
                (setting(s, i) != &s->rate433 || value == 250000 || value == 960000))
                *setting(s, i) = value;
    }
    if (f) fclose(f);
}

static int settings_save(settings *s, const char *path) {
    char partial[200];
    snprintf(partial, sizeof partial, "%s.partial", path);
    FILE *f = fopen(partial, "w");
    if (!f) return 0;
    for (int i = 0; i < SETTINGS; i++) fprintf(f, "%s %d\n", SETTING[i].name, *setting(s, i));
    for (int i = 0; i < 2 * KEPT; i++)
        if (s->kept[i / KEPT][i % KEPT]) fprintf(f, "kept_%s %d\n", i / KEPT ? "am" : "fm", s->kept[i / KEPT][i % KEPT]);
    return !fclose(f) && !rename(partial, path);
}

// Reads what was typed as MHz. Returns 0, and leaves *hz alone, when it is no frequency the dongle can reach.
static int parse_mhz(const char *text, uint32_t *hz) {
    char *end;
    if (text[strspn(text, "0123456789. ")]) return 0; // strtod also takes 1e2, 0x10 and nan
    errno = 0;
    double mhz = strtod(text, &end);
    if (end == text || errno || end[strspn(end, " ")] || mhz * 1e6 < LOWEST || mhz * 1e6 > HIGHEST) return 0;
    *hz = (uint32_t)(mhz * 1e6 + 0.5);
    return 1;
}
