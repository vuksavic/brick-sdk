// D9 typing core: held buttons and the time go in, text comes out. No drawing, no SDL.
// The method is described in ../README.md and pinned by ../cases.txt.
#include <string.h>

#define D9_MAX 512
#define D9_ZERO_MS 250  // longest first tap of DOWN, and longest gap after it, for key 0
#define D9_MULTI_MS 800 // a multi-tap letter is final after this long without a press

enum { D9_U=1, D9_D=2, D9_L=4, D9_R=8, D9_Y=16, D9_X=32, D9_A=64, D9_B=128,
       D9_L1=256, D9_R1=512, D9_L2=1024, D9_R2=2048, D9_SEL=4096 };

static const char *const D9_KEYS[10] = { // index = digit
    " 0", ".,?!1", "abc2", "def3", "ghi4", "jkl5", "mno6", "pqrs7", "tuv8", "wxyz9"};

typedef struct {
    int multi;   // 0 chorded, 1 multi-tap
    int key;     // aimed key, 0-9; 5 at rest
    int shift;   // next letter is a capital
    int pending; // multi-tap: index into D9_KEYS[key], -1 when none
    int len;
    char text[D9_MAX + 1]; // always NUL-terminated

    unsigned held;       // buttons of the previous step
    int pad;             // D-pad as a keypad digit: 8 is exactly DOWN, 5 is rest
    enum { D9_NO_TAP, D9_TAP_HELD, D9_TAP_DONE } tap; // progress of the first DOWN tap for key 0
    unsigned tap_ms;     // when `tap` last changed
    unsigned pending_ms; // last press of the pending letter
    int pending_upper;
} d9;

static void d9_init(d9 *s) {
    memset(s, 0, sizeof *s);
    s->key = s->pad = 5;
    s->pending = -1;
    s->held = ~0u; // buttons already down on the first step are not new presses
}

static char d9_upper(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }

// Returns 0 when the text is full.
static int d9_add(d9 *s, char c) {
    if (s->len == D9_MAX) return 0;
    if (s->shift && d9_upper(c) != c) {
        c = d9_upper(c);
        s->shift = 0; // only a letter uses shift up
    }
    s->text[s->len++] = c;
    s->text[s->len] = 0;
    return 1;
}

static void d9_aim(d9 *s, unsigned b, unsigned now) {
    int x = !!(b & D9_R) - !!(b & D9_L), y = !!(b & D9_D) - !!(b & D9_U);
    int pad = 5 + x + 3 * y, key = pad;
    if (pad == s->pad) return;
    int quick = now - s->tap_ms <= D9_ZERO_MS;
    if (s->pad == 5 && pad == 8 && s->tap == D9_TAP_DONE && quick) {
        key = 0;
        s->tap = D9_NO_TAP;
    } else if (s->pad == 5 && pad == 8) {
        s->tap = D9_TAP_HELD;
    } else if (s->pad == 8 && pad == 5 && s->tap == D9_TAP_HELD && quick) {
        s->tap = D9_TAP_DONE;
    } else {
        s->tap = D9_NO_TAP;
    }
    s->tap_ms = now;
    s->pad = pad;
    if (key != s->key) s->pending = -1;
    s->key = key;
}

static void d9_press(d9 *s, unsigned button, unsigned now) {
    const char *k = D9_KEYS[s->key];
    int n = (int)strlen(k);
    s->tap = D9_NO_TAP;
    if (button == D9_A && s->multi) {
        if (s->pending >= 0) {
            s->pending = (s->pending + 1) % n;
            s->text[s->len - 1] = s->pending_upper ? d9_upper(k[s->pending]) : k[s->pending];
        } else if (d9_add(s, k[0])) {
            s->pending = 0;
            s->pending_upper = s->text[s->len - 1] != k[0];
        }
        s->pending_ms = now;
        return;
    }
    s->pending = -1;
    int i = button == D9_Y ? 0 : button == D9_X ? 1 : button == D9_A ? 2 : 3;
    switch (button) {
    case D9_Y: case D9_X: case D9_A: case D9_B:
        if (!s->multi && i < n) d9_add(s, k[i]);
        break;
    case D9_L1:
        if (s->len) s->text[--s->len] = 0;
        break;
    case D9_R1: d9_add(s, k[n - 1]); break;
    case D9_L2: s->shift = !s->shift; break;
    case D9_R2: d9_add(s, ' '); break;
    case D9_SEL: s->multi = !s->multi; break;
    }
}

// Call once per frame with the buttons held now, and in between only if one changed twice. `now_ms` may wrap.
static void d9_step(d9 *s, unsigned buttons, unsigned now_ms) {
    unsigned pressed = buttons & ~s->held;
    s->held = buttons;
    d9_aim(s, buttons, now_ms);
    if (s->pending >= 0 && now_ms - s->pending_ms >= D9_MULTI_MS) s->pending = -1;
    for (unsigned b = D9_Y; b <= D9_SEL; b <<= 1)
        if (pressed & b) d9_press(s, b, now_ms);
}

// Splits text + "_" every `cols` characters; copies the last `rows` lines, returns how many.
static int d9_tail(const d9 *s, int cols, int rows, char out[][64]) {
    int lines = s->len / cols + 1, n = lines < rows ? lines : rows;
    for (int i = 0; i < n; i++) {
        int at = (lines - n + i) * cols, left = s->len - at, take = left < cols ? left : cols;
        memcpy(out[i], s->text + at, (size_t)take);
        if (take < cols) out[i][take++] = '_';
        out[i][take] = 0;
    }
    return n;
}
