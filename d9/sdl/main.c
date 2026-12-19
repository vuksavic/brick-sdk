// D9 typing screen for the TrimUI Brick: shows the aimed key and the text it types.
// The rules live in d9.h; this file reads the controller and draws.
#include <SDL.h>
#include <SDL_ttf.h>
#include <stdio.h>
#include "d9.h"

#define COUNT(a) (int)(sizeof(a) / sizeof *(a))

static SDL_Renderer *ren;
static TTF_Font *big, *small;
static const SDL_Color WHITE = {255, 255, 255, 255}, GREY = {148, 163, 184, 255};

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
    SDL_Texture *t = SDL_CreateTextureFromSurface(ren, s); // ponytail: no glyph cache, about 30 short strings a draw
    SDL_Rect to = {x * 2, y * 2, s->w, s->h};
    if (centred) {
        to.x -= s->w / 2;
        to.y -= s->h / 2;
    }
    SDL_RenderCopy(ren, t, NULL, &to);
    SDL_DestroyTexture(t);
    SDL_FreeSurface(s);
}

// One character as shown on a button.
static const char *glyph(char c, int upper) {
    static char out[2];
    if (c == ' ') return "sp";
    out[0] = upper ? d9_upper(c) : c;
    return out;
}

static void draw(const d9 *s) {
    static const unsigned KEY = 0x1e293b, AIMED = 0x2563eb;
    char line[64];
    box(0, 0, 512, 384, 0x020617);

    snprintf(line, sizeof line, "D9  %s%s", s->multi ? "multi-tap" : "chorded", s->shift ? "  SHIFT" : "");
    text(big, WHITE, 0, 16, 10, line);
    text(small, GREY, 0, 300, 12, "Select: mode  Menu: quit");

    char rows[4][64];
    int row, col, w = 0;
    box(16, 36, 480, 92, 0x0f172a);
    for (int i = 0, n = d9_view(s, 46, 4, rows, &row, &col); i < n; i++) text(big, WHITE, 0, 24, 44 + 20 * i, rows[i]);
    rows[row][col] = 0;
    TTF_SizeUTF8(big, rows[row], &w, NULL);
    box(24 + w / 2, 45 + 20 * row, 1, 18, 0xffffff); // the cursor, between two characters

    for (int d = 0; d < COUNT(D9_KEYS); d++) {
        int at = d == D9_STAR ? 9 : d == 0 ? 10 : d == D9_HASH ? 11 : d - 1; // * 0 # under 7 8 9
        int x = 16 + 106 * (at % 3), y = 140 + 50 * (at / 3);
        box(x, y, 100, 44, d == s->key ? AIMED : KEY);
        // the key's name, then its characters without the digit at their end, or its first four symbols
        snprintf(line, sizeof line, "%c %.*s", "0123456789*#"[d], d < D9_STAR ? (int)strlen(D9_KEYS[d]) - 1 : 4, D9_KEYS[d]);
        for (char *c = line; s->shift && *c; c++) *c = d9_upper(*c);
        if (!d) strcpy(line, "0 space");
        text(big, WHITE, 1, x + 50, y + 22, line);
    }

    static const struct { const char *name; int x, y; } FACE[4] = {
        {"Y", 348, 190}, {"X", 398, 140}, {"A", 448, 190}, {"B", 398, 240}}; // order = character order
    // a symbol key shows four characters at a time
    const char *k = D9_KEYS[s->key] + 4 * s->page;
    int n = s->key < D9_STAR ? (int)strlen(k) : 4, pending = s->pending;
    if (s->key >= D9_STAR && pending >= 0) {
        k = D9_KEYS[s->key] + pending / 4 * 4;
        pending %= 4;
    }
    for (int i = 0; i < 4; i++) {
        box(FACE[i].x, FACE[i].y, 44, 44, KEY);
        text(small, GREY, 1, FACE[i].x + 22, FACE[i].y + 11, FACE[i].name);
        static const char *const EDIT[4] = {"←", "→", "type", "del"}; // multi-tap
        if (s->multi) text(big, WHITE, 1, FACE[i].x + 22, FACE[i].y + 29, EDIT[i]);
        else if (i < n) text(big, WHITE, 1, FACE[i].x + 22, FACE[i].y + 29, glyph(k[i], s->shift));
    }

    if (s->multi) {
        int upper = pending >= 0 ? s->pending_upper : s->shift, at = 0;
        for (int i = 0; i < n; i++)
            at += snprintf(line + at, sizeof line - (size_t)at, i == pending ? "[%s] " : "%s ", glyph(k[i], upper));
        text(big, WHITE, 0, 340, 300, line);
    }
    text(small, GREY, 0, 16, 352, s->key < D9_STAR ? "L1 delete  R1 digit  L2 shift  R2 space"
                                                   : "L1 delete  R1 more   L2 shift  R2 space");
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
        {SDL_CONTROLLER_BUTTON_BACK, D9_SEL}};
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
    return 1;
}

int main(int argc, char **argv) {
    (void)argc, (void)argv;
    setvbuf(stdout, NULL, _IOLBF, 0); // keep the log even if we crash
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) return fail("SDL_Init");
    SDL_GameController *pad = NULL; // ponytail: no hotplug, the handheld's pad is always there
    for (int i = 0; i < SDL_NumJoysticks() && !pad; i++) pad = SDL_GameControllerOpen(i);
    if (!pad) return fail("no controller");
    if (TTF_Init() != 0 || !(big = TTF_OpenFont("font.ttf", 32)) || !(small = TTF_OpenFont("font.ttf", 24)))
        return fail("font.ttf");
    SDL_Window *win = SDL_CreateWindow("D9", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, 1024, 768,
                                       SDL_WINDOW_FULLSCREEN);
    ren = win ? SDL_CreateRenderer(win, -1, 0) : NULL;
    if (!ren) return fail("window");
    printf("controller: %s\n", SDL_GameControllerName(pad));
    SDL_Joystick *joy = SDL_GameControllerGetJoystick(pad); // Vol has no controller name, only raw buttons

    d9 s, drawn; // drawn: the state on screen
    d9_init(&s);
    memset(&drawn, 0, sizeof drawn); // differs from s, so the first frame draws
    // SDL reports buttons still held from launching the app in the first batch of events, so there
    // is no step before it: d9.h does not type on its first step.
    unsigned held = 0;
    int running = 1, menu = 0; // menu: held, and not used with Vol, NextUI's brightness shortcut
    while (running) {
        unsigned changed = 0; // buttons that changed since the last step
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) running = 0;
            if (e.type == SDL_JOYBUTTONDOWN && (e.jbutton.button == 13 || e.jbutton.button == 14)) menu = 0; // Vol-, Vol+
            if (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == SDL_CONTROLLER_BUTTON_GUIDE)
                menu = !SDL_JoystickGetButton(joy, 13) && !SDL_JoystickGetButton(joy, 14); // Vol may go down first
            if (e.type == SDL_CONTROLLERBUTTONUP && e.cbutton.button == SDL_CONTROLLER_BUTTON_GUIDE && menu) running = 0;

            // One step per frame, so the aim counts before a button pressed with it.
            // A button that changes twice in a frame gets a step in between, so no tap is lost.
            int down;
            unsigned bit = button_of(&e, &down);
            if (!bit || down == !!(held & bit)) continue;
            if (changed & bit) {
                d9_step(&s, held, SDL_GetTicks());
                changed = 0;
            }
            held ^= bit;
            changed |= bit;
        }
        d9_step(&s, held, SDL_GetTicks());
        if (memcmp(&s, &drawn, sizeof s)) { // drawing text costs half a core if done every frame
            draw(&s);
            SDL_RenderPresent(ren);
            memcpy(&drawn, &s, sizeof s);
        }
        SDL_Delay(16);
    }
    printf("quit\n");
    SDL_Quit();
    return 0;
}
