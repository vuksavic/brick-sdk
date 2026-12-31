// Flashes LEDs of the Brick when an app has something to tell, then puts back how they were.
// The folder is LED, but for tests. The LED on top is "m" there, those under Select and Start are "f1" and "f2".
// The driver does the blink and ends it by itself.
#include <stdio.h>

#ifndef LED
#define LED "/sys/class/led_anim"
#endif

enum { BELL_TOP = 1, BELL_BUTTONS = 2, BELL_ALL = 3, BELL_MS = 300, BELL_FILES = 14 };
static const struct { int light; const char *name, *flash; } BELL[BELL_FILES] = {
    {BELL_TOP, "max_scale", NULL}, {BELL_BUTTONS, "max_scale_f1f2", NULL}, // the brightness
    {BELL_TOP, "effect_rgb_hex_m", "FFFFFF \n"}, {BELL_BUTTONS, "effect_rgb_hex_f1", "FFFFFF \n"}, {BELL_BUTTONS, "effect_rgb_hex_f2", "FFFFFF \n"},
    {BELL_TOP, "effect_cycles_m", "1\n"}, {BELL_BUTTONS, "effect_cycles_f1", "1\n"}, {BELL_BUTTONS, "effect_cycles_f2", "1\n"},
    {BELL_TOP, "effect_duration_m", "300\n"}, {BELL_BUTTONS, "effect_duration_f1", "300\n"}, {BELL_BUTTONS, "effect_duration_f2", "300\n"},
    {BELL_TOP, "effect_m", "5\n"}, {BELL_BUTTONS, "effect_f1", "5\n"}, {BELL_BUTTONS, "effect_f2", "5\n"}}; // 5 is one blink, and starts it

// What to offer in an app: which lights, and how bright. 60 is the driver's limit.
static const char *const BELLS[] = {"Off", "Top LED", "Select and Start", "Top LED, Select and Start"};
static const struct { const char *name; int value; } BRIGHTNESS[] = {{"Low", 10}, {"Medium", 30}, {"High", 60}};

typedef struct {
    int on; // the lights that are flashing
    unsigned since;
    char before[BELL_FILES][24];
} bell;

static FILE *bell_file(const char *folder, int i, const char *mode) {
    char path[300];
    snprintf(path, sizeof path, "%s/%s", folder, BELL[i].name);
    return fopen(path, mode);
}

static void bell_write(const char *folder, int i, const char *value) {
    FILE *f = bell_file(folder, i, "w");
    if (f) fputs(value, f), fclose(f);
}

static void bell_end(bell *b, const char *folder) {
    for (int i = 0; i < BELL_FILES; i++)
        if (b->on & BELL[i].light) bell_write(folder, i, b->before[i]);
    b->on = 0;
}

// Each frame. A bell during a flash adds nothing, so a program that rings without end blinks about three times a second.
static void bell_step(bell *b, const char *folder, int lights, int brightness, int rang, unsigned now) {
    char scale[16];
    if (b->on && now - b->since >= BELL_MS) bell_end(b, folder);
    if (!rang || b->on) return;
    for (int i = 0; i < BELL_FILES; i++) {
        if (!(lights & BELL[i].light)) continue;
        FILE *f = bell_file(folder, i, "r");
        int ok = f && fgets(b->before[i], sizeof b->before[i], f);
        if (f) fclose(f);
        if (!ok) return; // no such LED
    }
    snprintf(scale, sizeof scale, "%d\n", brightness);
    for (int i = 0; i < BELL_FILES; i++)
        if (lights & BELL[i].light) bell_write(folder, i, BELL[i].flash ? BELL[i].flash : scale);
    b->on = lights, b->since = now;
}
