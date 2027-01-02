// D9 typing screen for the TrimUI Brick: shows the aimed key and the text it types.
#include "screen.h"

static void draw(const d9 *s) {
    char line[64];
    box(0, 0, 512, 384, BACK);
    snprintf(line, sizeof line, "D9  %s%s", s->multi ? "multi-tap" : "chorded", s->caps ? "  caps" : s->shift ? "  shift" : "");
    text(big, WHITE, 0, 16, 10, line);
    text(small, GREY, 0, 300, 12, "Select: mode  Menu: quit");
    text_box(s, 36, 4);
    keypad(s, 140, 44);
}

int main(int argc, char **argv) {
    (void)argc, (void)argv;
    if (!screen_open("D9")) return 1;
    d9 s, drawn; // drawn: the state on screen
    d9_init(&s);
    memset(&drawn, 0, sizeof drawn); // differs from s, so the first frame draws
    unsigned held = 0;
    while (read_buttons(&held, &s) == GO_ON) {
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
