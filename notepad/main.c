// Notepad for the TrimUI Brick: a list of notes, and a typing screen that saves by itself.
// Typing is D9 (../d9): d9.h has the rules, screen.h draws the keypad and reads the controller.
#define D9_MAX 8192 // longest note
#include "../d9/sdl/screen.h"
#include "notes.h"

#define SAVE_MS 1000 // save this long after the last change
#define ROWS 12      // notes on screen

static note *list;
static int count, at; // `at` is the row picked: 0 is "New note", then list[at - 1]

static void draw_list(int asking, const char *problem) {
    box(0, 0, 512, 384, BACK);
    text(big, WHITE, 0, 16, 10, "Notepad");
    int top = at - ROWS / 2;
    if (top > count + 1 - ROWS) top = count + 1 - ROWS;
    if (top < 0) top = 0;
    for (int i = top; i <= count && i < top + ROWS; i++) {
        int y = 36 + 27 * (i - top);
        box(16, y, 480, 25, i == at ? PICKED : PANEL);
        text(big, WHITE, 0, 24, y + 2, i ? list[i - 1].title : "+ New note");
    }
    const char *help = at ? "A: open  B: delete  Menu: quit" : "A: open  Menu: quit";
    text(small, problem || asking ? WHITE : GREY, 0, 16, 364, problem ? problem : asking ? "Delete this note?  A: delete  B: keep" : help);
}

static void draw_note(const d9 *s, const char *problem) {
    char line[80];
    box(0, 0, 512, 384, BACK);
    if (problem) {
        snprintf(line, sizeof line, "Not saved: %.30s. Menu: leave anyway", problem);
        text(small, WHITE, 0, 16, 12, line);
    } else {
        snprintf(line, sizeof line, "%s%s", s->multi ? "multi-tap" : "chorded", s->caps ? "  caps" : s->shift ? "  shift" : "");
        text(big, WHITE, 0, 16, 10, line);
        text(small, GREY, 0, 300, 12, "Select: mode  Menu: notes");
    }
    text_box(s, 36, 8);
    keypad(s, 214, 32);
}

// Rereads the folder and picks the note `file`, or "New note" when it is not there.
static void reload(const char *file) {
    int n = notes_list(&list);
    count = n < 0 ? 0 : n;
    at = 0;
    for (int i = 0; i < count; i++)
        if (!strcmp(list[i].file, file)) at = i + 1;
}

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : "Notes";
    if (!screen_open("Notepad")) return 1;
    mkdir(dir, 0777);
    if (chdir(dir)) {
        printf("%s: %s\n", dir, strerror(errno));
        return 1;
    }
    reload("");

    static d9 s, drawn;               // the note being typed, and the state on screen
    static char saved[D9_MAX + 1];    // what its file holds
    char file[NOTE_NAME] = "";        // empty until a new note is first saved
    const char *problem = NULL;       // shown until the next press, or until saving works
    int typing = 0, asking = 0, redraw = 1, go = GO_ON;
    unsigned held = 0, before = ~0u;  // buttons still down from launching the app are not presses
    unsigned changed = 0;             // when the text last changed, or saving last failed
    unsigned moved = 0, wait = 0;     // list: last step, and how long until a held D-pad steps again
    s.multi = 1;

    while (go != QUIT) {
        go = read_buttons(&held, typing ? &s : NULL);
        unsigned now = SDL_GetTicks(), pressed = held & ~before;
        before = held;
        if (typing) {
            d9_step(&s, held, now);
            if (strcmp(s.text, drawn.text)) changed = now;
            int failed = problem != NULL;
            if (strcmp(s.text, saved) && (go || now - changed >= SAVE_MS)) {
                if (!*file) note_name(file, time(NULL));
                if (note_save(file, s.text)) {
                    strcpy(saved, s.text);
                    problem = NULL;
                } else {
                    problem = strerror(errno);
                    printf("%s: %s\n", file, problem);
                    changed = now;
                }
                redraw |= failed != (problem != NULL);
            }
            // a note that cannot be saved stays open once, so that the problem is seen
            if (go == MENU && (!problem || failed)) {
                typing = 0;
                problem = NULL;
                redraw = 1;
                reload(file);
            }
        } else {
            int move = !!(held & D9_D) - !!(held & D9_U);
            if (pressed) {
                redraw = 1;
                problem = NULL;
            }
            if (asking && pressed) {
                asking = 0;
                if (pressed & D9_A) {
                    int row = at;
                    if (remove(list[at - 1].file)) problem = strerror(errno);
                    reload("");
                    at = row > count ? count : row;
                }
            } else if (move && (pressed & (D9_U | D9_D) || now - moved >= wait)) {
                wait = pressed ? D9_HOLD_MS : 2 * D9_REPEAT_MS;
                moved = now;
                at += move;
                at = at < 0 ? 0 : at > count ? count : at;
                redraw = 1;
            } else if (pressed & D9_B) {
                asking = at > 0;
            } else if (pressed & D9_A) {
                int multi = s.multi;
                d9_init(&s);
                s.multi = multi;
                snprintf(file, sizeof file, "%s", at ? list[at - 1].file : "");
                if (at && (s.len = note_load(file, s.text, D9_MAX)) < 0) {
                    problem = "Can't open: too long, or has characters D9 can't type";
                    s.len = 0;
                } else {
                    s.cursor = s.len;
                    strcpy(saved, s.text);
                    typing = redraw = 1;
                }
            }
            if (go == MENU) go = QUIT;
        }

        if (redraw || (typing && memcmp(&s, &drawn, sizeof s))) {
            if (typing) draw_note(&s, problem);
            else draw_list(asking, problem);
            SDL_RenderPresent(ren);
            memcpy(&drawn, &s, sizeof s);
            redraw = 0;
        }
        SDL_Delay(16);
    }
    printf("quit\n");
    SDL_Quit();
    return 0;
}
