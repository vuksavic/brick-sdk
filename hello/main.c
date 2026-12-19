// SDL2 hello-world for the TrimUI Brick.
// Logs SDL version, video driver, display mode, renderer and every input device/event
// to stdout (launch.sh redirects it to log.txt), so one run on the device tells us
// what the platform actually exposes. Background colour changes on each button press;
// the white bar at the bottom shows time left. Exits after N seconds (argv[1], default 30)
// because we don't know the button mapping yet.
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IOLBF, 0); // keep the log even if we crash
    Uint32 secs = argc > 1 ? (Uint32)atoi(argv[1]) : 30;
    if (secs < 1) secs = 1;

    // Controllers before video, so `SDL_VIDEODRIVER=none ./hello` over adb prints them headless.
    if (SDL_Init(SDL_INIT_GAMECONTROLLER) != 0) {
        printf("SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_version v;
    SDL_GetVersion(&v);
    printf("SDL %d.%d.%d\n", v.major, v.minor, v.patch);
    for (int i = 0; i < SDL_NumJoysticks(); i++) { // ponytail: no hotplug, handheld pad is always there
        SDL_Joystick *j = SDL_JoystickOpen(i);
        if (!j) continue;
        char guid[33];
        SDL_JoystickGetGUIDString(SDL_JoystickGetGUID(j), guid, sizeof guid);
        printf("joystick %d: \"%s\" guid=%s buttons=%d axes=%d hats=%d\n", i, SDL_JoystickName(j), guid,
               SDL_JoystickNumButtons(j), SDL_JoystickNumAxes(j), SDL_JoystickNumHats(j));
        SDL_GameController *gc = SDL_IsGameController(i) ? SDL_GameControllerOpen(i) : NULL;
        char *map = gc ? SDL_GameControllerMapping(gc) : NULL;
        printf("gamecontroller mapping: %s\n", map ? map : "(none)");
        SDL_free(map);
    }

    if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
        printf("video init failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    printf("video driver: %s\n", SDL_GetCurrentVideoDriver());

    SDL_DisplayMode m = {0};
    if (SDL_GetCurrentDisplayMode(0, &m) == 0)
        printf("display 0: %dx%d @ %dHz\n", m.w, m.h, m.refresh_rate);
    else
        printf("no display mode: %s\n", SDL_GetError());

    SDL_Window *win = SDL_CreateWindow("hello", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED,
                                       m.w ? m.w : 1024, m.h ? m.h : 768, SDL_WINDOW_FULLSCREEN);
    SDL_Renderer *r = win ? SDL_CreateRenderer(win, -1, 0) : NULL;
    if (!r) {
        printf("window/renderer failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_RendererInfo ri;
    SDL_GetRendererInfo(r, &ri);
    printf("renderer: %s (flags 0x%x)\n", ri.name, ri.flags);

    static const SDL_Color bg[] = {{200, 40, 40, 255}, {40, 160, 60, 255}, {40, 80, 200, 255}, {200, 160, 30, 255}};
    int presses = 0, running = 1;
    Uint32 start = SDL_GetTicks();
    while (running) {
        Uint32 elapsed = SDL_GetTicks() - start;
        if (elapsed >= secs * 1000) break;

        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            switch (e.type) {
            case SDL_QUIT:
                running = 0;
                break;
            case SDL_CONTROLLERBUTTONDOWN: // SDL's documented names: A/B/X/Y by Xbox position
                printf("controller button %s\n", SDL_GameControllerGetStringForButton(e.cbutton.button));
                break;
            case SDL_JOYBUTTONDOWN:
                printf("joy %d button %d down\n", e.jbutton.which, e.jbutton.button);
                presses++;
                break;
            case SDL_JOYHATMOTION:
                printf("joy %d hat %d = %d\n", e.jhat.which, e.jhat.hat, e.jhat.value);
                if (e.jhat.value) presses++; // D-pad on the Brick
                break;
            case SDL_JOYAXISMOTION:
                if (abs(e.jaxis.value) > 16000) // ponytail: crude deadzone, just to cut log spam
                    printf("joy %d axis %d = %d\n", e.jaxis.which, e.jaxis.axis, e.jaxis.value);
                if (e.jaxis.value > 16000) presses++; // L2/R2 are digital axes: -32768 rest, 32767 held
                break;
            case SDL_KEYDOWN:
                printf("key %s (scancode %d)\n", SDL_GetKeyName(e.key.keysym.sym), e.key.keysym.scancode);
                presses++;
                if (e.key.keysym.sym == SDLK_ESCAPE) running = 0;
                break;
            }
        }

        int w, h;
        SDL_GetRendererOutputSize(r, &w, &h);
        SDL_Color c = bg[presses % 4];
        SDL_SetRenderDrawColor(r, c.r, c.g, c.b, 255);
        SDL_RenderClear(r);
        SDL_SetRenderDrawColor(r, 255, 255, 255, 255);
        SDL_Rect bar = {0, h - 24, (int)((Sint64)w * (secs * 1000 - elapsed) / (secs * 1000)), 24};
        SDL_Rect box = {w / 2 - 50, h / 2 - 50, 100, 100};
        SDL_RenderFillRect(r, &bar);
        SDL_RenderFillRect(r, &box);
        SDL_RenderPresent(r);
        SDL_Delay(16);
    }
    printf("exit after %u ms, %d presses\n", SDL_GetTicks() - start, presses);
    SDL_Quit();
    return 0;
}
