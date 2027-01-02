// D9 typing core: held buttons and the time go in, text comes out. No drawing, no SDL.
// The method is described in ../README.md and pinned by ../cases.txt.
#include <string.h>

#ifndef D9_MAX
#define D9_MAX 512      // longest text
#endif
#define D9_COLS 46      // longest line on screen
#define D9_TAP_MS 250   // longest tap of DOWN, and longest gap after it, for the bottom row * 0 #
#define D9_MULTI_MS 800 // a multi-tap letter is final after this long without a press
#define D9_CAPS_MS 400  // two presses of L2 within this long lock the capitals
#define D9_HOLD_MS 400  // hold delete or a cursor button this long and it repeats
#define D9_REPEAT_MS 45 // then this often

enum { D9_U=1, D9_D=2, D9_L=4, D9_R=8, D9_Y=16, D9_X=32, D9_A=64, D9_B=128,
       D9_L1=256, D9_R1=512, D9_L2=1024, D9_R2=2048, D9_SEL=4096, D9_ST=8192 };

enum { D9_STAR = 10, D9_HASH }; // the two symbol keys; keys 0-9 are the digits
static const char *const D9_KEYS[12] = { // a digit key ends in its digit, a symbol key is pages of four
    " \n0", ".,?!1", "abc2", "def3", "ghi4", "jkl5", "mno6", "pqrs7", "tuv8", "wxyz9",
    "'-\":/;\\*~_`|", "(@)#+&=%<$>^[{]}"};

typedef struct {
    int multi;   // 0 chorded, 1 multi-tap
    int key;     // aimed key, index into D9_KEYS; 5 at rest
    int page;    // symbol keys: which four are on the buttons
    int shift;   // next letter is a capital
    int caps;    // shift stays on until the next L2
    unsigned shift_ms; // last press of L2
    enum { D9_UP, D9_DOWN, D9_SPENT } hold; // L2: all letters are capitals while it is down. When it is spent, shift ends with it
    int pending; // multi-tap: index into D9_KEYS[key], -1 when none
    int len;
    int cursor;  // typing and deleting happen before text[cursor]
    char text[D9_MAX + 1]; // always NUL-terminated

    unsigned held;       // buttons of the previous step
    int pad;             // D-pad as a keypad digit: 8 is exactly DOWN, 5 is rest
    int low;             // D-pad is on the bottom row, until it is released
    enum { D9_NO_TAP, D9_TAP_HELD, D9_TAP_DONE, D9_TAP2_HELD, D9_TAP2_DONE } tap; // quick DOWN taps so far
    unsigned tap_ms;     // when `tap` last changed
    unsigned pending_ms; // last press of the pending letter
    int pending_upper;
    unsigned repeat;     // the held button that repeats, 0 when none
    unsigned repeat_ms;  // when it last acted
    unsigned repeat_wait; // ms until it acts again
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
        if (!s->hold && !s->caps) s->shift = 0; // only a letter uses shift up
    }
    if (s->hold) s->hold = D9_SPENT;
    char *at = s->text + s->cursor++;
    memmove(at + 1, at, strlen(at) + 1);
    *at = c;
    s->len++;
    return 1;
}

// Where the line after the one starting at `from` starts, or -1 after the last.
// A line ends at a new line, after the last space that fits, or where it is full.
static int d9_next(const d9 *s, int from) {
    int cut = from + D9_COLS;
    for (int i = from; i < s->len; i++) {
        if (s->text[i] == '\n') return i + 1;
        if (i == from + D9_COLS) return cut;
        if (s->text[i] == ' ') cut = i + 1;
    }
    return -1;
}

// Moves the cursor one line up or down, or to the start or end of the text when there is none.
static void d9_line(d9 *s, int down) {
    int prev = -1, from = 0, next;
    while ((next = d9_next(s, from)) >= 0 && next <= s->cursor) {
        prev = from;
        from = next;
    }
    int to = down ? next : prev, col = s->cursor - from;
    if (to < 0) {
        s->cursor = down ? s->len : 0;
        return;
    }
    int after = d9_next(s, to), end = after < 0 ? s->len : after - 1;
    s->cursor = to + col < end ? to + col : end;
}

// Moves the cursor or deletes. Repeats after `wait` if the button stays held.
static void d9_edit(d9 *s, unsigned button, unsigned now, unsigned wait) {
    s->pending = -1;
    switch (button) {
    case D9_Y: case D9_L: s->cursor -= s->cursor > 0; break;
    case D9_X: case D9_R: s->cursor += s->cursor < s->len; break;
    case D9_U: case D9_D: d9_line(s, button == D9_D); break;
    default: // B and L1
        if (!s->cursor) break;
        char *at = s->text + s->cursor--;
        memmove(at - 1, at, strlen(at) + 1);
        s->len--;
    }
    s->repeat = button;
    s->repeat_ms = now;
    s->repeat_wait = wait;
}

static void d9_aim(d9 *s, unsigned b, unsigned now) {
    int x = !!(b & D9_R) - !!(b & D9_L), y = !!(b & D9_D) - !!(b & D9_U);
    int pad = 5 + x + 3 * y, key = pad, tap = D9_NO_TAP;
    if (pad == s->pad) return;
    int quick = now - s->tap_ms <= D9_TAP_MS;
    if (pad == 5) {
        if (quick && (s->tap == D9_TAP_HELD || s->tap == D9_TAP2_HELD)) tap = s->tap + 1;
        s->low = 0;
    } else if (quick && s->tap == D9_TAP_DONE && y >= 0) {
        if (y) s->low = 1;
        tap = pad == 8 ? D9_TAP2_HELD : y ? D9_NO_TAP : D9_TAP_DONE; // LEFT or RIGHT may land before DOWN
    } else if (quick && s->tap == D9_TAP2_DONE && x) {
        s->low = 1;
    } else if (s->pad == 5 && pad == 8) {
        tap = D9_TAP_HELD;
    }
    if (tap != (int)s->tap) s->tap_ms = now;
    s->tap = tap;
    s->pad = pad;
    if (s->low && y >= 0) key = x < 0 ? D9_STAR : x ? D9_HASH : 0;
    if (key != s->key) {
        s->pending = -1;
        s->page = 0;
    }
    s->key = key;
}

static void d9_press(d9 *s, unsigned button, unsigned now) {
    const char *k = D9_KEYS[s->key];
    int n = (int)strlen(k);
    s->tap = D9_NO_TAP;
    s->repeat = 0;
    if (button == D9_A && s->multi) {
        if (s->pending >= 0) {
            s->pending = (s->pending + 1) % n;
            s->text[s->cursor - 1] = s->pending_upper ? d9_upper(k[s->pending]) : k[s->pending];
        } else if (d9_add(s, k[4 * s->page])) {
            s->pending = 4 * s->page;
            s->pending_upper = s->text[s->cursor - 1] != k[s->pending];
        }
        s->pending_ms = now;
        return;
    }
    s->pending = -1;
    if (button & (s->multi ? D9_Y | D9_X | D9_B | D9_L1 : D9_L1)) {
        d9_edit(s, button, now, D9_HOLD_MS);
        return;
    }
    int i = 4 * s->page + (button == D9_Y ? 0 : button == D9_X ? 1 : button == D9_A ? 2 : 3);
    switch (button) {
    case D9_Y: case D9_X: case D9_A: case D9_B:
        if (i < n) d9_add(s, k[i]);
        break;
    case D9_R1:
        if (s->key >= D9_STAR) s->page = (s->page + 1) % (n / 4);
        else d9_add(s, k[n - 1]);
        break;
    case D9_L2:
        s->caps = s->shift && !s->caps && now - s->shift_ms <= D9_CAPS_MS;
        s->hold = s->caps ? D9_UP : s->shift ? D9_SPENT : D9_DOWN; // a slow second tap takes shift back
        s->shift = 1;
        s->shift_ms = now;
        break;
    case D9_R2: d9_add(s, ' '); break;
    case D9_SEL: s->multi = !s->multi; break;
    }
}

// Call once per frame with the buttons held now, and in between only if one changed twice. `now_ms` may wrap.
static void d9_step(d9 *s, unsigned buttons, unsigned now_ms) {
    unsigned pressed = buttons & ~s->held;
    int keys = !!(buttons & D9_ST); // Start turns the D-pad into cursor keys
    s->held = buttons;
    if (s->hold && !(buttons & D9_L2)) {
        if (s->hold == D9_SPENT) s->shift = 0;
        s->hold = D9_UP;
    }
    d9_aim(s, keys ? 0 : buttons, now_ms);
    if (s->pending >= 0 && now_ms - s->pending_ms >= D9_MULTI_MS) s->pending = -1;
    if (!(buttons & s->repeat) || (!keys && s->repeat < D9_Y)) s->repeat = 0;
    else if (now_ms - s->repeat_ms >= s->repeat_wait) d9_edit(s, s->repeat, now_ms, D9_REPEAT_MS);
    for (unsigned b = D9_U; b <= D9_SEL; b <<= 1) {
        if (!(pressed & b)) continue;
        if (b >= D9_Y) d9_press(s, b, now_ms);
        else if (keys) d9_edit(s, b, now_ms, D9_HOLD_MS);
    }
}

// Copies up to `rows` lines with the cursor near the middle. Returns how many, and where in them the cursor is.
static int d9_view(const d9 *s, int rows, char out[][D9_COLS + 1], int *row, int *col) {
    int lines = 0, at = 0, n = 0;
    *col = 0;
    for (int from = 0; from >= 0; from = d9_next(s, from)) {
        if (from <= s->cursor) {
            at = lines;
            *col = s->cursor - from;
        }
        lines++;
    }
    int top = at - rows / 2;
    if (top > lines - rows) top = lines - rows;
    if (top < 0) top = 0;
    for (int from = 0, i = 0; from >= 0 && n < rows; i++) {
        int next = d9_next(s, from), end = next < 0 ? s->len : next;
        if (i >= top) {
            if (next > 0 && s->text[next - 1] == '\n') end--;
            memcpy(out[n], s->text + from, (size_t)(end - from));
            out[n++][end - from] = 0;
        }
        from = next;
    }
    *row = at - top;
    return n;
}
