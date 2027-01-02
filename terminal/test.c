// Checks for everything but the drawing: cc … && ./test
#ifndef _GNU_SOURCE // SDL may have set it
#define _GNU_SOURCE
#endif
#include "d9.h"
#include "keys.h"
#include "leds.h"
#include "shapes.h"
#include "sshkeys.h"
#include "term.h"
#include <assert.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wchar.h>

// ---- keys.h: what a row of button presses sends, as text like "ls<enter>"
static keys k;
static unsigned now;
static char got[4096];

static void step(unsigned buttons, int tapped) {
    static const char *const NAME[] = {"", "<enter>", "<esc>", "<tab>", "<bs>", "<up>", "<down>", "<left>", "<right>",
                                       "<pgup>", "<pgdn>", "<home>", "<end>"};
    key_event e[KEYS_MAX];
    int n = keys_step(&k, buttons, tapped, now, e);
    assert(n <= KEYS_MAX);
    for (int i = 0; i < n; i++) {
        size_t at = strlen(got);
        if (e[i].alt) at += (size_t)sprintf(got + at, "M-");
        if (e[i].key != KEY_CHAR) sprintf(got + at, "%s", NAME[e[i].key]);
        else if ((unsigned char)e[i].c < 32) sprintf(got + at, "^%c", e[i].c + 64);
        else sprintf(got + at, "%c", e[i].c);
    }
}
static void at(unsigned ms, unsigned buttons) { now += ms, step(buttons, 0); }
static void tap(unsigned hold, unsigned button) { at(20, hold), at(20, hold | button), at(20, hold), at(300, 0); }
static void sent(const char *want) {
    if (strcmp(got, want)) printf("sent '%s', not '%s'\n", got, want);
    assert(!strcmp(got, want));
    *got = 0;
}
static void start(int multi) { keys_init(&k, multi), *got = 0, at(20, 0); }

static void keys_chorded(void) {
    start(0);
    tap(D9_U, D9_Y), tap(D9_U, D9_X), tap(D9_U, D9_A), tap(D9_U, D9_B), sent("abc2");
    tap(0, D9_L2), tap(0, D9_Y), tap(0, D9_Y), sent("Jj");
    tap(D9_L2, D9_Y), tap(D9_L2, D9_X), step(0, 0), tap(0, D9_Y), sent("JKj"); // held
    tap(0, D9_L2), tap(0, D9_L2), tap(0, D9_Y), tap(0, D9_Y), tap(0, D9_L2), tap(0, D9_Y), sent("JJj"); // locked
    tap(0, D9_R2), tap(0, D9_R1), sent(" 5");
    tap(0, D9_L1), sent("<bs>");
    step(0, 1), sent("<enter>");
    at(20, D9_D), at(20, 0), at(20, D9_D), at(20, D9_D | D9_X), at(20, D9_D), at(300, 0), sent("<enter>"); // new line on key 0
}

static void keys_start_layer(void) {
    start(0);
    tap(D9_ST, D9_U), tap(D9_ST, D9_D), tap(D9_ST, D9_L), tap(D9_ST, D9_R), sent("<up><down><left><right>");
    tap(D9_ST, D9_B), tap(D9_ST, D9_X), tap(D9_ST, D9_L1), tap(D9_ST, D9_R1), tap(D9_ST, D9_L2), tap(D9_ST, D9_R2);
    sent("<esc><tab><pgup><pgdn><home><end>");
    tap(D9_ST, D9_A), assert(k.ctrl), tap(D9_U, D9_A), assert(!k.ctrl), tap(D9_U, D9_A), sent("^Cc");
    tap(D9_ST, D9_A), tap(0, D9_R2), sent("^@");
    tap(D9_ST, D9_A), tap(D9_ST, D9_A), tap(D9_U, D9_A), sent("c"); // twice is off again
    tap(D9_ST, D9_Y), assert(k.alt), tap(D9_U, D9_X), tap(D9_U, D9_X), sent("M-bb");
}

static void keys_no_stray(void) { // Start goes up or down while another button is held
    start(0);
    at(20, D9_ST), at(20, D9_ST | D9_A), at(20, D9_A), at(20, 0), assert(k.ctrl), sent("");
    tap(0, D9_A), sent("^L");
    at(20, D9_A), at(20, D9_A | D9_ST), at(20, D9_ST), at(20, 0), assert(!k.ctrl), sent("l");
    at(20, D9_ST), at(20, D9_ST | D9_U), at(20, D9_U), at(900, D9_U), sent("<up>"); // stops repeating
    at(20, D9_U | D9_Y), at(20, 0), sent("a");
}

static void keys_repeat(void) {
    start(0);
    at(20, D9_L1), at(399, D9_L1), sent("<bs>"), at(1, D9_L1), sent("<bs>"), at(44, D9_L1), sent(""), at(1, D9_L1), sent("<bs>");
    at(20, 0), at(900, 0), sent("");
    at(20, D9_ST | D9_L), at(400, D9_ST | D9_L), at(45, D9_ST | D9_L), sent("<left><left><left>");
}

static void keys_multi(void) {
    start(1);
    at(20, D9_U), at(20, D9_U | D9_A), at(20, D9_U), at(20, D9_U | D9_A), at(20, D9_U), sent("");
    assert(k.pad.len == 1 && k.pad.text[0] == 'b');
    at(800, D9_U), sent("b"), at(2000, D9_U), sent(""), at(20, 0);
    at(20, D9_A), at(20, 0), at(20, D9_B), at(20, 0), sent(""), tap(0, D9_B), sent("<bs>"); // the first was not sent yet
    at(20, D9_A), at(20, 0), at(20, D9_X), at(20, 0), sent("j"), tap(0, D9_X), tap(0, D9_Y), sent("<right><left>");
    at(20, D9_A), at(20, 0), at(20, D9_U), at(20, D9_U | D9_A), sent("j"), at(20, 0), sent("a"); // another key settles it
    at(20, D9_A), at(20, 0), at(20, D9_ST), at(20, 0), step(0, 1), sent("j<enter>"); // so does Start
    tap(D9_ST, D9_A), at(20, D9_A), at(20, 0), at(800, 0), sent("^J");
    tap(0, D9_SEL), assert(!k.pad.multi), tap(0, D9_A), sent("l");
}

static void keys_hidden(void) {
    start(0);
    tap(D9_ST, D9_SEL), assert(!k.shown);
    tap(0, D9_U), tap(0, D9_L), tap(0, D9_A), tap(0, D9_B), tap(0, D9_X), sent("<up><left><enter><esc><tab>");
    tap(0, D9_L1), tap(0, D9_R1), tap(0, D9_L2), tap(0, D9_R2), step(0, 1), sent("<pgup><pgdn><home><end><enter>");
    tap(D9_ST, D9_A), assert(k.ctrl), k.ctrl = 0;
    tap(0, D9_Y), assert(k.shown), sent(""), tap(0, D9_Y), sent("j");
    tap(D9_ST, D9_SEL), assert(!k.shown), tap(0, D9_SEL), assert(k.shown && !k.pad.multi), sent("");
}

// ---- term.h, with a real shell
static term t;
static void shell(const char *command) {
    char *argv[] = {"/bin/sh", "-c", (char *)command, NULL};
    assert(term_open(&t, 24, 80, argv));
}
static const char *row_text(int row, int back) {
    static char out[400];
    int n = 0;
    for (int c = 0; c < t.cols; c++) {
        VTermScreenCell cell;
        term_cell(&t, row, c, back, &cell);
        n += sprintf(out + n, "%lc", cell.chars[0] ? (wint_t)cell.chars[0] : L' ');
    }
    while (n && out[n - 1] == ' ') n--;
    out[n] = 0;
    return out;
}
static int wait_for(int row, const char *want) { // up to 3 s
    for (int i = 0; i < 300; i++) {
        term_read(&t, 5);
        if (!strcmp(row_text(row, 0), want)) return 1;
        usleep(10000);
    }
    printf("row %d is '%s', not '%s'\n", row, row_text(row, 0), want);
    return 0;
}
static void wait_end(void) {
    for (unsigned from = term_ms(); !t.ended && term_ms() - from < 3000;) {
        term_read(&t, 5);
        usleep(10000);
    }
    assert(t.ended);
}

static void term_text(void) {
    VTermScreenCell cell;
    shell("printf 'a\\033[31mb\\033[0m žuto │\\n'; exit 3");
    assert(wait_for(0, "ab žuto │"));
    term_cell(&t, 0, 1, 0, &cell);
    assert(cell.fg.rgb.red == 0xe0 && cell.fg.rgb.green == 0x6c);
    wait_end(), assert(t.status == 3);
    term_close(&t);
    char *none[] = {"/no/such/shell", NULL};
    assert(term_open(&t, 24, 80, none));
    wait_end(), assert(t.status == 127 && strstr(row_text(0, 0), "/no/such/shell: No such file"));
    term_close(&t);
}

static void term_scroll(void) {
    shell("seq 1 3000; read x");
    assert(wait_for(22, "3000"));
    assert(t.back_count == BACK_MAX);
    assert(!strcmp(row_text(0, 1), "2977") && !strcmp(row_text(0, BACK_MAX), "978")); // 978 to 2977 went off the top
    term_resize(&t, 10, 40);
    row_text(0, 5), row_text(9, BACK_MAX); // lines of another width stay inside the grid
    term_close(&t);
    shell("printf '\\033[?1049hfull'; read x");
    assert(wait_for(0, "full") && t.full);
    term_close(&t);
}

static void term_keys(void) {
    if (system("command -v stty od > /dev/null")) return (void)puts("no stty or od here, keys not checked");
    shell("stty size; read a; stty size; stty raw -echo; printf '\\033[?1hgo'; od -An -tx1 -N9");
    assert(wait_for(0, "24 80"));
    term_resize(&t, 30, 90);
    term_send(&t, &(key_event){KEY_ENTER, 0, 0});
    assert(wait_for(2, "30 90") && wait_for(3, "go"));
    term_send(&t, &(key_event){KEY_UP, 0, 0});
    term_send(&t, &(key_event){KEY_CHAR, 3, 0});
    term_send(&t, &(key_event){KEY_CHAR, 'x', 1});
    term_send(&t, &(key_event){KEY_BACKSPACE, 0, 0});
    term_send(&t, &(key_event){KEY_ESC, 0, 0});
    term_send(&t, &(key_event){KEY_TAB, 0, 0});
    assert(wait_for(3, "go 1b 4f 41 03 1b 78 7f 1b 09"));
    term_close(&t);
}

static void term_password(void) {
    if (system("command -v stty > /dev/null")) return (void)puts("no stty here, passwords not checked");
    shell("echo a; read x; stty -echo; echo b; read x; stty echo; echo c; read x");
    assert(wait_for(0, "a") && !term_secret(&t));
    term_send(&t, &(key_event){KEY_ENTER, 0, 0});
    assert(wait_for(2, "b") && term_secret(&t));
    term_send(&t, &(key_event){KEY_ENTER, 0, 0});
    assert(wait_for(3, "c") && !term_secret(&t));
    term_close(&t);
}

static void term_flood(void) { // a program that prints without end leaves time for the buttons, and Ctrl+C stops it
    shell("yes");
    for (int i = 0; i < 50; i++) {
        unsigned from = term_ms();
        term_read(&t, 8);
        assert(term_ms() - from < 60);
        usleep(8000); // as the app does between frames
    }
    term_send(&t, &(key_event){KEY_CHAR, 3, 0});
    wait_end(), assert(t.status == 128 + SIGINT);
    term_close(&t);
}

// ---- shapes.h
static SDL_Rect r[SHAPE_MAX];
static int on(int n, int x, int y) { // is this pixel drawn?
    for (int i = 0; i < n; i++)
        if (x >= r[i].x && x < r[i].x + r[i].w && y >= r[i].y && y < r[i].y + r[i].h) return 1;
    return 0;
}
static void edges(uint32_t c, int w, int h, char *left, char *right, char *top, char *bottom) {
    int n = shape(c, w, h, r);
    assert(n > 0);
    for (int y = 0; y < h; y++) left[y] = (char)on(n, 0, y), right[y] = (char)on(n, w - 1, y);
    for (int x = 0; x < w; x++) top[x] = (char)on(n, x, 0), bottom[x] = (char)on(n, x, h - 1);
}
static void shapes(void) {
    static const int SIZE[][2] = {{12, 22}, {14, 30}, {18, 33}, {21, 45}, {12, 26}, {15, 29}, {17, 34}};
    for (int s = 0; s < 7; s++) {
        int w = SIZE[s][0], h = SIZE[s][1];
        for (uint32_t c = 0x2500; c < 0x2900; c++) { // nothing leaves its cell
            if (c == 0x25a0) c = 0x2800;
            int n = shape(c, w, h, r);
            assert(n <= SHAPE_MAX && (n > 0 || c == 0x2800 || (c >= 0x2571 && c <= 0x2573)));
            for (int i = 0; i < n; i++)
                assert(r[i].x >= 0 && r[i].y >= 0 && r[i].w > 0 && r[i].h > 0 && r[i].x + r[i].w <= w && r[i].y + r[i].h <= h);
        }
        char l1[64], r1[64], t1[64], b1[64], l2[64], r2[64], t2[64], b2[64];
        edges(L'─', w, h, l1, r1, t1, b1), edges(L'┤', w, h, l2, r2, t2, b2);
        assert(memchr(r1, 1, (size_t)h) && !memcmp(r1, l2, (size_t)h) && !memchr(r2, 1, (size_t)h) && !memchr(t1, 1, (size_t)w));
        edges(L'│', w, h, l1, r1, t1, b1), edges(L'╭', w, h, l2, r2, t2, b2);
        assert(memchr(b2, 1, (size_t)w) && !memcmp(b2, t1, (size_t)w) && !memchr(t2, 1, (size_t)w) && !memchr(l2, 1, (size_t)h));
        edges(L'═', w, h, l1, r1, t1, b1), edges(L'╠', w, h, l2, r2, t2, b2);
        assert(!memcmp(l1, r2, (size_t)h));
        assert(shape(L'█', w, h, r) == 1 && r[0].w == w && r[0].h == h);
        int half = shape(L'▄', w, h, r);
        assert(on(half, 0, h - 1) && !on(half, 0, h / 2 - 1) && on(half, 0, h / 2));
        assert(shape(L'⣿', w, h, r) == 8 && shape(L'⠁', w, h, r) == 1);
    }
    assert(!shape('a', 12, 22, r));
}

// ---- sshkeys.h, with keys from ssh-keygen
static void sh(const char *command) { if (system(command)) printf("failed: %s\n", command), abort(); }
static int same(const char *a, const char *b) { return a && !strcmp(a, b) ? 1 : (printf("'%s', not '%s'\n", a ? a : "moved", b), 0); }
static void ssh_keys(void) {
    char dir[] = "/tmp/terminal-test-XXXXXX";
    ssh_key list[8];
    struct stat s;
    assert(mkdtemp(dir) && !chdir(dir));
    sh("mkdir card ssh.old; ssh-keygen -q -t ed25519 -N '' -C me -f card/plain; ssh-keygen -q -t ed25519 -N secret -f card/locked;"
       "ssh-keygen -q -t rsa -b 2048 -m PEM -N secret -f card/old.pem; cp card/plain taken; cp card/plain card/config; cp card/plain card/-rf");
    sh("head -c 200 card/plain > card/broken; echo 'PuTTY-User-Key-File-3: ssh-ed25519' > card/putty.ppk; echo hello > card/note.txt;"
       "ln -s plain card/link; cp card/plain original");
    assert(!key_move("card", "plain", "ssh"));
    assert(!stat("ssh", &s) && (s.st_mode & 0777) == 0700 && !stat("ssh/plain", &s) && (s.st_mode & 0777) == 0600);
    assert(access("card/plain", F_OK) && !system("cmp -s original ssh/plain"));
    sh("cp card/locked other; cp card/locked card/plain");
    assert(same(key_move("card", "plain", "ssh"), "The Brick has a key with this name already"));
    assert(!access("card/plain", F_OK) && !system("cmp -s original ssh/plain"));
    sh("touch ssh/.locked.new"); // left by a move that was cut off
    assert(!key_move("card", "locked", "ssh") && !key_move("card", "old.pem", "ssh") && access("ssh/.locked.new", F_OK));
    assert(same(key_move("card", "broken", "ssh"), "This key is damaged") && access("ssh/broken", F_OK) && !access("card/broken", F_OK));
    assert(same(key_move("card", "putty.ppk", "ssh"), "A PuTTY key. Convert it with puttygen on a computer"));
    assert(same(key_move("card", "locked.pub", "ssh"), "This is a public key, not a private one"));
    assert(same(key_move("card", "note.txt", "ssh"), "Not an SSH key"));
    assert(same(key_move("card", "config", "ssh"), "Rename it first, ssh uses this name itself"));
    assert(same(key_move("card", "-rf", "ssh"), "Rename it first, with letters, digits, dots, _ or -"));
    assert(same(key_move("card", "../taken", "ssh"), "Rename it first, with letters, digits, dots, _ or -"));
    assert(key_move("card", "link", "ssh") && key_move("card", "missing", "ssh") && access("ssh/link", F_OK));
    assert(!system("test \"$(ls -A ssh | tr '\\n' ' ')\" = 'locked old.pem plain '"));

    assert(key_list("ssh", list, 8) == 3 && !strcmp(list[0].name, "locked") && !strcmp(list[2].name, "plain"));
    assert(list[0].passphrase == 1 && list[1].passphrase == 1 && list[2].passphrase == 0);
    assert(!strncmp(list[2].info, "ED25519 SHA256:", 15));
    assert(key_list("ssh", list, 2) == 2 && key_list("nowhere", list, 8) == 0);
    int n = key_waiting("card", list, 8); // everything but hidden files, sorted
    assert(n == 8 && !strcmp(list[0].name, "-rf"));
    if (geteuid()) {
        sh("chmod 500 ssh; cp original card/new");
        assert(same(key_move("card", "new", "ssh"), "Can't write to the key folder: Permission denied") && !access("card/new", F_OK));
        sh("chmod 700 ssh");
    }
    assert(!chdir("/"));
    char clean[80];
    sprintf(clean, "rm -r %s", dir), sh(clean);
}

// The LEDs flash once for a bell, also for many at once, and then are as they were before.
static void bell_led(void) {
    char dir[] = "/tmp/bellXXXXXX", clean[80];
    bell b = {0};
    bell_step(&b, "/nonexistent", BELL_ALL, 60, 1, 10); // a device without the LEDs: nothing happens
    assert(!b.on);
    assert(mkdtemp(dir) && !chdir(dir));
    sh("echo 7 >max_scale; echo 9 >max_scale_f1f2; for z in m f1 f2; do echo '00FF00 ' >effect_rgb_hex_$z; echo -1 >effect_cycles_$z;"
       "echo 1000 >effect_duration_$z; echo 2 >effect_$z; done; cat e* max* >before");
#define SAME "cat e* max* | cmp - before"
#define FLASH(z) "[ $(cat effect_rgb_hex_" z ") = FFFFFF ] && [ $(cat effect_cycles_" z ") = 1 ] && [ $(cat effect_" z ") = 5 ]"
    bell_step(&b, dir, BELL_ALL, 60, 0, 1000), sh(SAME);
    bell_step(&b, dir, BELL_ALL, 60, 1, 1000);
    sh("[ $(cat max_scale) = 60 ] && [ $(cat max_scale_f1f2) = 60 ] && " FLASH("m") " && " FLASH("f1") " && " FLASH("f2"));
    bell_step(&b, dir, BELL_ALL, 60, 1, 1100); // still flashing
    bell_step(&b, dir, BELL_ALL, 60, 0, 1000 + BELL_MS - 1);
    sh("[ $(cat max_scale) = 60 ]");
    bell_step(&b, dir, BELL_ALL, 60, 0, 1000 + BELL_MS), sh(SAME);

    bell_step(&b, dir, BELL_TOP, 10, 1, 3000);
    sh("[ $(cat max_scale) = 10 ] && [ $(cat max_scale_f1f2) = 9 ] && [ $(cat effect_f1) = 2 ] && " FLASH("m"));
    bell_step(&b, dir, 0, 10, 0, 3000 + BELL_MS), sh(SAME); // turned off in the middle of a flash
    bell_step(&b, dir, BELL_BUTTONS, 30, 1, 4000);
    sh("[ $(cat max_scale) = 7 ] && [ $(cat max_scale_f1f2) = 30 ] && [ $(cat effect_m) = 2 ] && " FLASH("f1") " && " FLASH("f2"));
    bell_end(&b, dir), sh(SAME); // quitting in the middle of a flash
    bell_step(&b, dir, 0, 60, 1, 5000), sh(SAME); // off
    assert(!chdir("/"));
    sprintf(clean, "rm -r %s", dir), sh(clean);
}

static void term_bell(void) {
    shell("printf '\\a'; read x");
    for (int i = 0; i < 300 && !t.bell; i++) term_read(&t, 5), usleep(10000);
    assert(t.bell);
    term_close(&t);
}

int main(void) {
    signal(SIGINT, SIG_IGN); // as when started in the background: Ctrl+C has to work in the shell all the same
    assert(setlocale(LC_CTYPE, "C.UTF-8"));
    keys_chorded(), keys_start_layer(), keys_no_stray(), keys_repeat(), keys_multi(), keys_hidden();
    shapes(), ssh_keys();
    term_text(), term_scroll(), term_keys(), term_password(), term_flood(), term_bell(), bell_led();
    puts("terminal ok");
}
