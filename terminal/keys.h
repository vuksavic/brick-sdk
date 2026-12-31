// Buttons to terminal keys, for d9.h, which comes first. D9 makes the characters, this sends them on as soon as they are final, and adds the keys
// D9 lacks: while Start is held, or while the keypad is hidden, the buttons are arrows, Enter, Esc, Tab, Ctrl and so on.

enum { KEY_CHAR, KEY_ENTER, KEY_ESC, KEY_TAB, KEY_BACKSPACE, KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_PGUP, KEY_PGDN,
       KEY_HOME, KEY_END };
enum { KEYS_MAX = 16 }; // most one step can send

typedef struct {
    int key; // KEY_…
    char c;  // for KEY_CHAR, with Ctrl already in it
    int alt;
} key_event;

typedef struct {
    d9 pad;        // its text holds only a letter that is not final yet
    int shown;     // the keypad is on screen
    int ctrl, alt; // for the next character
    unsigned held;
    unsigned swallow; // buttons that did something else when they went down, until they go up
    int layer;        // Start is held or the keypad is hidden
    unsigned repeat, repeat_ms, repeat_wait; // the held button that repeats
    int repeat_key;
} keys;

static void keys_init(keys *k, int multi) {
    memset(k, 0, sizeof *k);
    d9_init(&k->pad);
    k->pad.multi = multi;
    k->shown = 1;
    k->held = k->swallow = ~0u;
}

static char keys_ctrl(char c) {
    if (c == '?') return 127;
    if (c == ' ') return 0;
    return d9_upper(c) >= '@' && d9_upper(c) <= '_' ? d9_upper(c) & 31 : c;
}

// Sends the characters that are final.
static int keys_flush(keys *k, key_event *out) {
    d9 *s = &k->pad;
    int ready = s->len - (s->pending >= 0);
    for (int i = 0; i < ready; i++) {
        char c = s->text[i];
        if (c == '\n') out[i] = (key_event){KEY_ENTER, 0, k->alt};
        else out[i] = (key_event){KEY_CHAR, k->ctrl ? keys_ctrl(c) : c, k->alt};
        k->ctrl = k->alt = 0;
    }
    memmove(s->text, s->text + ready, (size_t)(s->len - ready) + 1);
    s->len = s->cursor = s->len - ready;
    return ready;
}

// Call once per frame with the buttons held now. `start_tapped`: Start went down and up with nothing else pressed.
static int keys_step(keys *k, unsigned b, int start_tapped, unsigned now, key_event *out) {
    static const struct { unsigned button; int key; } LAYER[] = {
        {D9_U, KEY_UP}, {D9_D, KEY_DOWN}, {D9_L, KEY_LEFT}, {D9_R, KEY_RIGHT}, {D9_L1, KEY_PGUP}, {D9_R1, KEY_PGDN},
        {D9_L2, KEY_HOME}, {D9_R2, KEY_END}, {D9_B, KEY_ESC}, {D9_X, KEY_TAB}};
    const unsigned REPEATS = D9_U | D9_D | D9_L | D9_R | D9_L1 | D9_R1;
    unsigned pressed = b & ~k->held;
    int n = 0, start = !!(b & D9_ST), layer = start || !k->shown;
    k->held = b;
    k->swallow &= b;
    if (pressed || !(b & k->repeat) || layer != k->layer) k->repeat = 0;
    k->layer = layer;
    if (k->repeat && now - k->repeat_ms >= k->repeat_wait) {
        out[n++] = (key_event){k->repeat_key, 0, 0};
        k->repeat_ms = now;
        k->repeat_wait = D9_REPEAT_MS;
    }

    if (layer) {
        if (k->pad.pending >= 0) {
            k->pad.pending = -1;
            n += keys_flush(k, out + n);
        }
        d9_step(&k->pad, 0, now); // the aim goes back to 5
        k->swallow |= b & ~(unsigned)(D9_U | D9_D | D9_L | D9_R);
        for (size_t i = 0; i < sizeof LAYER / sizeof *LAYER; i++) {
            if (!(pressed & LAYER[i].button)) continue;
            out[n++] = (key_event){LAYER[i].key, 0, k->alt};
            k->alt = 0;
            if (!(LAYER[i].button & REPEATS)) continue;
            k->repeat = LAYER[i].button;
            k->repeat_key = LAYER[i].key;
            k->repeat_ms = now;
            k->repeat_wait = D9_HOLD_MS;
        }
        if (pressed & D9_A) {
            if (start) k->ctrl = !k->ctrl;
            else out[n++] = (key_event){KEY_ENTER, 0, 0};
        }
        if (start && (pressed & D9_Y)) k->alt = !k->alt;
        if (start ? pressed & D9_SEL : pressed & (D9_SEL | D9_Y)) k->shown = !k->shown;
    } else {
        // D9's edit buttons have no text to work on here, only a letter that was not sent yet
        unsigned edit = pressed & ~k->swallow & (k->pad.multi ? D9_Y | D9_X | D9_B | D9_L1 : D9_L1);
        int unsent = k->pad.pending >= 0;
        d9_step(&k->pad, b & ~k->swallow, now);
        n += keys_flush(k, out + n);
        if (edit) {
            k->repeat = edit & -edit;
            k->repeat_key = k->repeat == D9_Y ? KEY_LEFT : k->repeat == D9_X ? KEY_RIGHT : KEY_BACKSPACE;
            k->repeat_ms = now;
            k->repeat_wait = D9_HOLD_MS;
            if (!unsent || k->repeat == D9_Y) out[n++] = (key_event){k->repeat_key, 0, 0};
        }
    }
    if (start_tapped) out[n++] = (key_event){KEY_ENTER, 0, 0};
    return n;
}
