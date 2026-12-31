// What the SDL apps on the Brick share: the window, the controller, the text box and the keypad.
// The typing rules live in d9.h.
#include <SDL.h>
#include <SDL_ttf.h>
#include <stdio.h>
#include "d9.h"

#define COUNT(a) (int)(sizeof(a) / sizeof *(a))

static SDL_Renderer *ren;
static TTF_Font *big, *small;
static SDL_Joystick *joy; // Vol has no controller name, only raw buttons
static const SDL_Color WHITE = {255, 255, 255, 255}, GREY = {163, 163, 163, 255};
// Every app is gray: the screen, a panel on it, a key, and what is picked.
enum { BACK = 0x0a0a0a, PANEL = 0x171717, KEY = 0x262626, PICKED = 0x737373 };

// Positions are in the PocketJS app's 512x384 units, so the two screens match; the panel is twice that.
static void box(int x, int y, int w, int h, unsigned rgb) {
    SDL_Rect b = {x * 2, y * 2, w * 2, h * 2};
    SDL_SetRenderDrawColor(ren, (Uint8)(rgb >> 16), (Uint8)(rgb >> 8), (Uint8)rgb, 255);
    SDL_RenderFillRect(ren, &b);
}

// (x, y) is the top left corner, or the middle when `centred`.
static void text(TTF_Font *f, SDL_Color c, int centred, int x, int y, const char *str) {
    SDL_Surface *s = TTF_RenderUTF8_Blended(f, str, c);
    if (!s) return;
    SDL_Texture *t = SDL_CreateTextureFromSurface(ren, s); // no glyph cache, about 30 short strings a draw
    SDL_Rect to = {x * 2, y * 2, s->w, s->h};
    if (centred) {
        to.x -= s->w / 2;
        to.y -= s->h / 2;
    }
    SDL_RenderCopy(ren, t, NULL, &to);
    SDL_DestroyTexture(t);
    SDL_FreeSurface(s);
}

static void text_right(TTF_Font *f, SDL_Color c, int right, int y, const char *str) {
    int w = 0;
    TTF_SizeUTF8(f, str, &w, NULL);
    text(f, c, 0, right - w / 2, y, str);
}

// One character as shown on a button.
static const char *glyph(char c, int upper) {
    static char out[2];
    if (c == ' ') return "sp";
    if (c == '\n') return "↩";
    out[0] = upper ? d9_upper(c) : c;
    return out;
}

#define BOX_H(rows) (12 + 20 * (rows))

// The text around the cursor, from `top` down.
static void text_box(const d9 *s, int top, int rows) {
    char lines[16][D9_COLS + 1];
    int row, col, w = 0;
    box(16, top, 480, BOX_H(rows), PANEL);
    for (int i = 0, n = d9_view(s, rows, lines, &row, &col); i < n; i++) text(big, WHITE, 0, 24, top + 8 + 20 * i, lines[i]);
    lines[row][col] = 0;
    TTF_SizeUTF8(big, lines[row], &w, NULL);
    box(24 + w / 2, top + 9 + 20 * row, 1, 18, 0xffffff); // the cursor, between two characters
}

// The twelve keys and the four face buttons, in rows `h` high from `top` down, and what the buttons do now.
// The keys and what the buttons type now, without the line of help under them.
static void keypad_keys(const d9 *s, int top, int h) {
    char line[64];
    int pitch = h + 6;
    for (int d = 0; d < COUNT(D9_KEYS); d++) {
        int at = d == D9_STAR ? 9 : d == 0 ? 10 : d == D9_HASH ? 11 : d - 1; // * 0 # under 7 8 9
        int x = 16 + 106 * (at % 3), y = top + pitch * (at / 3);
        box(x, y, 100, h, d == s->key ? PICKED : KEY);
        // the key's name, then its characters without the digit at their end, or its first four symbols
        snprintf(line, sizeof line, "%c %.*s", "0123456789*#"[d], d < D9_STAR ? (int)strlen(D9_KEYS[d]) - 1 : 4, D9_KEYS[d]);
        for (char *c = line; s->shift && *c; c++) *c = d9_upper(*c);
        if (!d) strcpy(line, "0 sp ↩");
        text(big, WHITE, 1, x + 50, y + h / 2, line);
    }

    // order = character order: left, top, right, bottom
    static const struct { const char *name, *edit; int x, row; } FACE[4] = {
        {"Y", "←", 348, 1}, {"X", "→", 398, 0}, {"A", "type", 448, 1}, {"B", "del", 398, 2}};
    // a symbol key shows four characters at a time
    const char *k = D9_KEYS[s->key] + 4 * s->page;
    int n = s->key < D9_STAR ? (int)strlen(k) : 4, pending = s->pending;
    if (s->key >= D9_STAR && pending >= 0) {
        k = D9_KEYS[s->key] + pending / 4 * 4;
        pending %= 4;
    }
    for (int i = 0; i < 4; i++) {
        int y = top + pitch * FACE[i].row;
        box(FACE[i].x, y, 44, h, KEY);
        text(small, GREY, 1, FACE[i].x + 22, y + h / 4, FACE[i].name);
        if (s->multi || i < n)
            text(big, WHITE, 1, FACE[i].x + 22, y + h * 2 / 3, s->multi ? FACE[i].edit : glyph(k[i], s->shift));
    }

    if (s->multi) {
        int upper = pending >= 0 ? s->pending_upper : s->shift, at = 0;
        for (int i = 0; i < n; i++)
            at += snprintf(line + at, sizeof line - (size_t)at, i == pending ? "[%s] " : "%s ", glyph(k[i], upper));
        text(big, WHITE, 0, 340, top + 3 * pitch + h / 4, line);
    }
}

static void keypad(const d9 *s, int top, int h) {
    keypad_keys(s, top, h);
    text(small, GREY, 0, 16, top + 4 * (h + 6), s->key < D9_STAR ? "L1 delete  R1 digit  L2 shift  R2 space  Start+D-pad cursor"
                                                               : "L1 delete  R1 more   L2 shift  R2 space  Start+D-pad cursor");
}

// The D9 button a controller event is about, or 0. Sets *down.
static unsigned button_of(const SDL_Event *e, int *down) {
    // SDL names are positional: x is the left button, printed Y on the Brick
    static const struct { int sdl; unsigned bit; } MAP[] = {
        {SDL_CONTROLLER_BUTTON_DPAD_UP, D9_U}, {SDL_CONTROLLER_BUTTON_DPAD_DOWN, D9_D},
        {SDL_CONTROLLER_BUTTON_DPAD_LEFT, D9_L}, {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, D9_R},
        {SDL_CONTROLLER_BUTTON_X, D9_Y}, {SDL_CONTROLLER_BUTTON_Y, D9_X},
        {SDL_CONTROLLER_BUTTON_B, D9_A}, {SDL_CONTROLLER_BUTTON_A, D9_B},
        {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, D9_L1}, {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, D9_R1},
        {SDL_CONTROLLER_BUTTON_BACK, D9_SEL}, {SDL_CONTROLLER_BUTTON_START, D9_ST}};
    if (e->type == SDL_CONTROLLERAXISMOTION) { // L2 and R2 are axes that jump between their ends
        *down = e->caxis.value > 16000;
        return e->caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT    ? D9_L2
               : e->caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT ? D9_R2
                                                                   : 0;
    }
    if (e->type != SDL_CONTROLLERBUTTONDOWN && e->type != SDL_CONTROLLERBUTTONUP) return 0;
    *down = e->type == SDL_CONTROLLERBUTTONDOWN;
    for (int i = 0; i < COUNT(MAP); i++)
        if (MAP[i].sdl == e->cbutton.button) return MAP[i].bit;
    return 0;
}

static int fail(const char *what) {
    printf("%s: %s\n", what, SDL_GetError());
    return 0;
}

// Opens the window, the controller and font.ttf. Returns 0 when something is missing, and logs it.
static int screen_open(const char *title) {
    setvbuf(stdout, NULL, _IOLBF, 0); // keep the log even if we crash
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) return fail("SDL_Init");
    SDL_GameController *pad = NULL; // no hotplug, the handheld's pad is always there
    for (int i = 0; i < SDL_NumJoysticks() && !pad; i++) pad = SDL_GameControllerOpen(i);
    if (!pad) return fail("no controller");
    if (TTF_Init() != 0 || !(big = TTF_OpenFont("font.ttf", 32)) || !(small = TTF_OpenFont("font.ttf", 24)))
        return fail("font.ttf");
    SDL_Window *win = SDL_CreateWindow(title, SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, 1024, 768,
                                       SDL_WINDOW_FULLSCREEN);
    ren = win ? SDL_CreateRenderer(win, -1, 0) : NULL;
    if (!ren) return fail("window");
    printf("controller: %s\n", SDL_GameControllerName(pad));
    joy = SDL_GameControllerGetJoystick(pad);
    return 1;
}

enum { GO_ON, MENU, QUIT };
static int start_tapped; // Start went down and soon up again, with no other button pressed; the app clears this

// Reads this frame's events into *held, the buttons held now. `s` is the text being typed, or NULL.
// The caller steps `s` once after this, so the aim counts before a button pressed with it.
// A button that changes twice in a frame gets a step in between, so no tap is lost.
// SDL reports buttons still held from launching the app in the first batch of events, so do not step
// before it: d9.h does not type on its first step.
static int read_buttons(unsigned *held, d9 *s) {
    static int menu; // held, and not used with Vol, NextUI's brightness shortcut
    static unsigned start; // when Start went down, 0 once another button was pressed
    unsigned changed = 0; // buttons that changed since the last step
    int result = GO_ON;
    static SDL_Event later; // without `s`, a button that changed twice waits for the next call
    SDL_Event e = later;
    int waiting = !!later.type;
    later.type = 0;
    while (waiting || SDL_PollEvent(&e)) {
        waiting = 0;
        if (e.type == SDL_QUIT) result = QUIT;
        if (e.type == SDL_JOYBUTTONDOWN && (e.jbutton.button == 13 || e.jbutton.button == 14)) menu = 0; // Vol-, Vol+
        if (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == SDL_CONTROLLER_BUTTON_GUIDE)
            menu = !SDL_JoystickGetButton(joy, 13) && !SDL_JoystickGetButton(joy, 14); // Vol may go down first
        if (e.type == SDL_CONTROLLERBUTTONUP && e.cbutton.button == SDL_CONTROLLER_BUTTON_GUIDE && menu && !result) result = MENU;

        int down;
        unsigned bit = button_of(&e, &down);
        if (!bit || down == !!(*held & bit)) continue;
        if (!s && (changed & bit)) {
            later = e;
            return result;
        }
        if (changed & bit) {
            d9_step(s, *held, SDL_GetTicks());
            changed = 0;
        }
        *held ^= bit;
        changed |= bit;
        if (down) start = bit == D9_ST ? e.common.timestamp | 1 : 0;
        else if (bit == D9_ST && start && e.common.timestamp - start < D9_HOLD_MS) start_tapped = 1;
    }
    return result;
}
