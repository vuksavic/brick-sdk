// Terminal: a shell on the Brick, typed with D9. The logic is in the headers, this draws and handles the menu.
// Usage: ./terminal SETTINGS-FOLDER KEY-FOLDER CARD-FOLDER
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "../d9/sdl/screen.h"
#include "bell.h"
#include "glyphs.h"
#include "keys.h"
#include "sshkeys.h"
#include "term.h"

enum { W = 1024, H = 768, PANEL_TOP = 214 }; // the panel for the keypad and the menu, in the half pixels of screen.h
enum { TERMINAL, MENU_VIEW, SSH_KEYS } view;
enum { M_FONT, M_SIZE, M_BELL, M_BRIGHTNESS, M_KEYS, M_QUIT, M_COUNT };

#define LED "/sys/class/led_anim"
static term shell;
static bell led;
static keys input;
static struct { int font, size, bell, brightness; } set = {0, 0, BELL_ALL, 2};
static const char *const BELLS[] = {"Off", "Flashes the top LED", "Flashes Select and Start", "Flashes the top LED, Select and Start"};
static const struct { const char *name; int value; } BRIGHTNESS[] = {{"Low", 10}, {"Medium", 30}, {"High", 60}}; // 60 is the driver's limit
static int back;              // lines scrolled up
static int top;               // the first row on screen while the panel covers some
static int menu_at;
static char settings_file[512];
static const char *key_folder, *card_folder;

static ssh_key on_brick[32], on_card[32];
static int brick_count, card_count, card_at;
static char message[2][160];

// ---- settings

static void settings_save(void) {
    char part[520];
    snprintf(part, sizeof part, "%s.new", settings_file);
    FILE *f = fopen(part, "w");
    if (!f) return (void)printf("%s: %s\n", part, strerror(errno));
    fprintf(f, "font %s\nsize %d\nmulti %d\nkeypad %d\nbell %d\nbrightness %d\n", FONTS[set.font].name, set.size, input.pad.multi, input.shown,
            set.bell, set.brightness);
    if (fclose(f) || rename(part, settings_file)) printf("%s: %s\n", settings_file, strerror(errno));
}

static void settings_load(void) {
    char line[100];
    int n;
    FILE *f = fopen(settings_file, "r");
    while (f && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\n")] = 0;
        for (int i = 0; i < FONT_COUNT; i++)
            if (!strncmp(line, "font ", 5) && !strcmp(line + 5, FONTS[i].name)) set.font = i;
        if (sscanf(line, "size %d", &n) == 1) set.size = n;
        if (sscanf(line, "multi %d", &n) == 1) input.pad.multi = !!n;
        if (sscanf(line, "keypad %d", &n) == 1) input.shown = !!n;
        if (sscanf(line, "bell %d", &n) == 1 && n >= 0 && n < COUNT(BELLS)) set.bell = n;
        if (sscanf(line, "brightness %d", &n) == 1 && n >= 0 && n < COUNT(BRIGHTNESS)) set.brightness = n;
    }
    if (f) fclose(f);
    if (set.size < 0 || set.size >= font_sizes(set.font)) set.size = 0;
}

// ---- terminal

static int rows(void) { return H / cell_h; }
static int cols(void) { return W / cell_w; }

// Opens the font that is set, or the one that is always there, and gives the shell the new size.
static int font_apply(void) {
    if (!glyphs_open(set.font, set.size)) {
        printf("%s: %s\n", FONTS[set.font].file, TTF_GetError());
        set.font = FONT_SURE, set.size = 0;
        if (!glyphs_open(set.font, set.size)) return 0;
    }
    back = top = 0;
    if (shell.vt) term_resize(&shell, rows(), cols());
    return 1;
}

static void fill(int x, int y, int w, int h, SDL_Color c) {
    SDL_Rect r = {x, y, w, h};
    SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, 255);
    SDL_RenderFillRect(ren, &r);
}
static SDL_Color rgb(VTermColor c) { return (SDL_Color){c.rgb.red, c.rgb.green, c.rgb.blue, 255}; }

static void draw_terminal(int panel) {
    int left = (W - shell.cols * cell_w) / 2, seen = panel ? 2 * (PANEL_TOP - 5) / cell_h : shell.rows;
    int row = shell.cursor.row, x0 = left, y0 = panel ? 0 : (H - shell.rows * cell_h) / 2;
    if (seen > shell.rows) seen = shell.rows;
    if (shell.cursor_on) { // its row stays in sight. A program that hides it keeps the rows on show
        if (row < top) top = row;
        if (row >= top + seen) top = row - seen + 1;
    }
    if (top > shell.rows - seen) top = shell.rows - seen;
    if (top < 0) top = 0;

    for (int r = 0; r < seen; r++) {
        for (int c = 0; c < shell.cols; c++) {
            VTermScreenCell cell;
            term_cell(&shell, top + r, c, back, &cell);
            uint32_t ch = cell.chars[0];
            if (ch == (uint32_t)-1) continue; // the right half of a wide character
            SDL_Color fg = rgb(cell.fg), bg = rgb(cell.bg);
            int x = x0 + c * cell_w, y = y0 + r * cell_h, w = cell.width * cell_w, bold = cell.attrs.bold;
            int here = !back && top + r == row && c == shell.cursor.col, typed = here && input.pad.len;
            if (cell.attrs.reverse) {
                SDL_Color swap = fg;
                fg = bg, bg = swap;
            }
            if (typed) { // a letter that is not final: underlined, or a dot in place of a password
                char l = input.pad.text[0];
                ch = l == '\n' ? L'↩' : term_secret(&shell) ? L'•' : (uint32_t)(unsigned char)l;
                fg = WHITE, bold = 0;
            } else if (here && shell.cursor_on) {
                bg = WHITE, fg = (SDL_Color){0x0a, 0x0a, 0x0a, 255};
            }
            if (bg.r != 0x0a || bg.g != 0x0a || bg.b != 0x0a) fill(x, y, w, cell_h, bg);
            if (!cell.attrs.conceal || typed) glyph_draw(ch, x, y, fg, bold);
            if (cell.attrs.underline || typed) fill(x, y + glyph_ascent + 1, w, 2, fg);
            if (cell.attrs.strike) fill(x, y + cell_h / 2, w, 2, fg);
        }
    }
    if (back) {
        char line[40];
        int w = 0;
        snprintf(line, sizeof line, "%d lines up", back);
        TTF_SizeUTF8(small, line, &w, NULL);
        box(504 - w / 2, 4, w / 2 + 8, 18, KEY);
        text(small, WHITE, 0, 508 - w / 2, 6, line);
    }
}

// What the buttons do while Start is held, in the places of the keypad.
static void draw_layer(void) {
    static const char *const KEYS[12][2] = {{"L1", "page ↑"}, {"↑", ""}, {"R1", "page ↓"}, {"←", ""}, {"", ""}, {"→", ""},
                                            {"L2", "home"}, {"↓", ""}, {"R2", "end"}, {"", ""}, {"Select", "hide"}, {"", ""}};
    static const struct { const char *button, *does; int x, row; } FACE[] = {{"Y", "alt", 348, 1}, {"X", "tab", 398, 0}, {"A", "ctrl", 448, 1}, {"B", "esc", 398, 2}};
    for (int i = 0; i < 12; i++) {
        int x = 16 + 106 * (i % 3), y = PANEL_TOP + 38 * (i / 3);
        if (!*KEYS[i][0]) continue;
        box(x, y, 100, 32, KEY);
        if (!*KEYS[i][1]) text(big, WHITE, 1, x + 50, y + 16, KEYS[i][0]);
        else text(small, GREY, 0, x + 6, y + 9, KEYS[i][0]), text(small, WHITE, 0, x + 6 + (i == 10 ? 48 : 22), y + 9, KEYS[i][1]);
    }
    for (int i = 0; i < 4; i++) {
        int y = PANEL_TOP + 38 * FACE[i].row, lit = (i == 0 && input.alt) || (i == 2 && input.ctrl);
        box(FACE[i].x, y, 44, 32, lit ? PICKED : KEY);
        text(small, lit ? WHITE : GREY, 1, FACE[i].x + 22, y + 8, FACE[i].button);
        text(small, WHITE, 1, FACE[i].x + 22, y + 22, FACE[i].does);
    }
}

static void draw_waiting(int x, int y) { // Ctrl or Alt, for the next character
    if (!input.ctrl && !input.alt) return;
    box(x, y, 74, 18, PICKED);
    text(small, WHITE, 1, x + 37, y + 9, input.ctrl && input.alt ? "Ctrl Alt" : input.ctrl ? "Ctrl" : "Alt");
}

static void draw_shell(void) {
    draw_terminal(input.shown);
    if (!input.shown) {
        draw_waiting(434, 364);
        return;
    }
    box(0, PANEL_TOP - 5, 512, 384 - PANEL_TOP + 5, BACK);
    box(0, PANEL_TOP - 5, 512, 1, KEY);
    if (input.held & D9_ST) draw_layer();
    else keypad_keys(&input.pad, PANEL_TOP, 32);
    if (!(input.held & D9_ST) && !input.pad.multi) draw_waiting(418, PANEL_TOP + 118);
    else if (!(input.held & D9_ST)) draw_waiting(418, PANEL_TOP + 80);
    text(small, GREY, 0, 16, PANEL_TOP + 152, input.pad.key < D9_STAR ? "Start enter, hold for more   L1 delete  R1 digit  L2 shift  R2 space"
                                                                       : "Start enter, hold for more   L1 delete  R1 more   L2 shift  R2 space");
}

// ---- menu

static void menu_row(int at, const char *name, const char *value) {
    int y = PANEL_TOP + 1 + 25 * at;
    box(16, y, 480, 22, at == menu_at ? PICKED : PANEL);
    text(small, WHITE, 0, 26, y + 4, name);
    text(small, at == menu_at ? WHITE : GREY, 0, 150, y + 4, value);
}

static void draw_menu(void) {
    char size[16], line[60];
    draw_terminal(1);
    box(0, PANEL_TOP - 5, 512, 384 - PANEL_TOP + 5, BACK);
    box(0, PANEL_TOP - 5, 512, 1, KEY);
    font_size_name(set.font, set.size, size);
    snprintf(line, sizeof line, "%-6s %d x %d characters", size, shell.cols, shell.rows);
    menu_row(M_FONT, "Font", FONTS[set.font].name);
    menu_row(M_SIZE, "Size", line);
    menu_row(M_BELL, "Bell", BELLS[set.bell]);
    menu_row(M_BRIGHTNESS, "Bell brightness", BRIGHTNESS[set.brightness].name);
    menu_row(M_KEYS, "SSH keys", "See them, or take in new ones");
    menu_row(M_QUIT, "Quit", "Ends the shell. tmux sessions stay");
    text(small, GREY, 0, 16, PANEL_TOP + 152, menu_at < M_KEYS ? "Left, Right: change   B: back" : "A: open   B: back");
    if (menu_at == M_QUIT) box(16, PANEL_TOP + 150, 480, 20, BACK), text(small, GREY, 0, 16, PANEL_TOP + 152, "A: quit   B: back");
}

// Goes on to the next value of the row, for the font to the next one that is there.
static void menu_change(int by) {
    if (menu_at == M_FONT) {
        do set.font = (set.font + by + FONT_COUNT) % FONT_COUNT;
        while (!font_exists(set.font));
        set.size = 0;
    } else if (menu_at == M_SIZE) {
        int count = font_sizes(set.font);
        set.size = (set.size + by + count) % count;
    } else if (menu_at == M_BELL || menu_at == M_BRIGHTNESS) {
        if (menu_at == M_BELL) set.bell = (set.bell + by + COUNT(BELLS)) % COUNT(BELLS);
        else set.brightness = (set.brightness + by + COUNT(BRIGHTNESS)) % COUNT(BRIGHTNESS);
        bell_end(&led, LED);
        shell.bell = 1; // shows what was picked
    } else return;
    if (menu_at == M_FONT || menu_at == M_SIZE) font_apply();
    settings_save();
}

// ---- SSH keys

static void keys_load(void) {
    brick_count = key_list(key_folder, on_brick, COUNT(on_brick));
    card_count = key_waiting(card_folder, on_card, COUNT(on_card));
    if (card_at >= card_count) card_at = card_count ? card_count - 1 : 0;
}

static void draw_keys(void) {
    enum { SHOW = 6 };
    char line[160];
    text(big, WHITE, 0, 16, 8, "SSH keys");
    snprintf(line, sizeof line, "On the Brick%s", brick_count > SHOW ? ", the first 6" : "");
    text(small, GREY, 0, 16, 36, line);
    for (int i = 0; i < brick_count && i < SHOW; i++) {
        box(16, 52 + 19 * i, 480, 17, PANEL);
        snprintf(line, sizeof line, "%.24s", on_brick[i].name);
        text(small, WHITE, 0, 24, 53 + 19 * i, line);
        snprintf(line, sizeof line, "%.26s", on_brick[i].info);
        text(small, GREY, 0, 196, 53 + 19 * i, line);
        text(small, GREY, 0, 394, 53 + 19 * i, on_brick[i].passphrase ? "passphrase" : "no passphrase");
    }
    if (!brick_count) text(small, WHITE, 0, 16, 54, "None yet");

    int from = card_at >= SHOW ? card_at - SHOW + 1 : 0;
    text(small, GREY, 0, 16, 176, "In the folder Keys on the SD card");
    for (int i = from; i < card_count && i < from + SHOW; i++) {
        int y = 192 + 19 * (i - from);
        box(16, y, 480, 17, i == card_at ? PICKED : PANEL);
        text(small, WHITE, 0, 24, y + 1, on_card[i].name);
    }
    if (!card_count) {
        text(small, WHITE, 0, 16, 194, "Nothing. To add a key, make the folder Keys on the SD card, put the");
        text(small, WHITE, 0, 16, 208, "private key into it, and open this screen again.");
    }
    text(small, WHITE, 0, 16, 316, message[0]);
    text(small, WHITE, 0, 16, 332, message[1]);
    text(small, GREY, 0, 16, 364, card_count ? "A: move it to the Brick   B: back" : "B: back");
}

static void keys_take(void) {
    char name[128];
    snprintf(name, sizeof name, "%s", on_card[card_at].name);
    const char *problem = key_move(card_folder, name, key_folder);
    snprintf(message[0], sizeof message[0], "%s", problem ? problem : "");
    *message[1] = 0;
    keys_load();
    if (problem) return;
    snprintf(message[0], sizeof message[0], "Moved. Use it with: ssh -i ~/.ssh/%.50s NAME@HOST", name);
    for (int i = 0; i < brick_count; i++)
        if (!strcmp(on_brick[i].name, name) && !on_brick[i].passphrase)
            strcpy(message[1], "It has no passphrase, and traces may stay on the card.");
}

// ---- main

static void draw(const char *ended) {
    SDL_SetRenderDrawColor(ren, 0x0a, 0x0a, 0x0a, 255);
    SDL_RenderClear(ren);
    if (view == SSH_KEYS) draw_keys();
    else if (view == MENU_VIEW) draw_menu();
    else draw_shell();
    if (ended) {
        box(0, 360, 512, 24, KEY);
        text(small, WHITE, 0, 16, 365, ended);
    }
    SDL_RenderPresent(ren);
}

int main(int argc, char **argv) {
    unsigned held = 0;
    char ended[80] = "";
    if (argc < 4) return fprintf(stderr, "usage: terminal SETTINGS-FOLDER KEY-FOLDER CARD-FOLDER\n"), 2;
    if (!screen_open("Terminal")) return 1;
    glyph_ren = ren;
    snprintf(settings_file, sizeof settings_file, "%s/settings.txt", argv[1]);
    key_folder = argv[2], card_folder = argv[3];
    keys_init(&input, 0);
    settings_load();
    if (!font_apply()) return printf("font.ttf: %s\n", TTF_GetError()), 1;
    if (!term_open(&shell, rows(), cols(), (char *[]){"/bin/sh", NULL})) return printf("shell: %s\n", strerror(errno)), 1;
    unsigned started = SDL_GetTicks(), pushed = 0;
    int multi = input.pad.multi, shown = input.shown, redraw = 1;

    for (;;) {
        unsigned before = held, now;
        start_tapped = 0;
        int go = read_buttons(&held, NULL);
        unsigned pressed = held & ~before;
        now = SDL_GetTicks();
        if (go == QUIT) break;
        if (held != before || go == MENU || start_tapped) redraw = 1;

        if (term_read(&shell, 8)) redraw = 1;
        bell_step(&led, LED, set.bell, BRIGHTNESS[set.brightness].value, shell.bell, now);
        shell.bell = 0;
        if (back) back += (int)(shell.pushed - pushed); // the lines being read stay where they are
        if (back > shell.back_count) back = shell.back_count;
        pushed = shell.pushed;
        if (shell.ended && !*ended) {
            if (!shell.status || now - started > 2000) break;
            snprintf(ended, sizeof ended, "The shell ended with code %d. Menu quits", shell.status);
            redraw = 1;
        }
        if (*ended) {
            if (go == MENU) break;
        } else if (view == TERMINAL) {
            key_event events[KEYS_MAX];
            char letter = input.pad.text[0];
            int n = keys_step(&input, held, start_tapped, now, events), page = (input.shown ? 2 * (PANEL_TOP - 5) / cell_h : shell.rows) - 1;
            for (int i = 0; i < n; i++) {
                int key = events[i].key;
                if (!shell.full && (key == KEY_PGUP || key == KEY_PGDN)) {
                    back += key == KEY_PGUP ? page : -page;
                    back = back < 0 ? 0 : back > shell.back_count ? shell.back_count : back;
                } else {
                    back = 0;
                    term_send(&shell, &events[i]);
                }
            }
            if (n || letter != input.pad.text[0]) redraw = 1;
            if (multi != input.pad.multi || shown != input.shown) settings_save();
            multi = input.pad.multi, shown = input.shown;
            if (go == MENU) view = MENU_VIEW, menu_at = 0;
        } else if (view == MENU_VIEW) {
            if (pressed & D9_U) menu_at = (menu_at + M_COUNT - 1) % M_COUNT;
            if (pressed & D9_D) menu_at = (menu_at + 1) % M_COUNT;
            if (pressed & (D9_L | D9_R)) menu_change(pressed & D9_R ? 1 : -1);
            if ((pressed & D9_A) && menu_at == M_QUIT) break;
            if ((pressed & D9_A) && menu_at == M_KEYS) view = SSH_KEYS, card_at = 0, **message = *message[1] = 0, keys_load();
            else if ((pressed & D9_B) || go == MENU) {
                view = TERMINAL;
                keys_init(&input, multi); // the button that closed this types nothing
                input.shown = shown;
            }
        } else {
            if ((pressed & D9_U) && card_at) card_at--;
            if ((pressed & D9_D) && card_at + 1 < card_count) card_at++;
            if ((pressed & D9_A) && card_count) keys_take();
            if ((pressed & D9_B) || go == MENU) view = MENU_VIEW;
        }

        if (redraw) draw(*ended ? ended : NULL);
        redraw = 0;
        SDL_Delay(16);
    }
    bell_end(&led, LED);
    term_close(&shell);
    printf("quit\n");
    SDL_Quit();
    return 0;
}
