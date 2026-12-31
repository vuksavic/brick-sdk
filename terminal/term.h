// A program on a pseudo-terminal, its output as a grid of characters, and the lines that scrolled off the top.
#include <errno.h>
#include <fcntl.h>
#include <pty.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#include <vterm.h>

enum { BACK_MAX = 2000 }; // lines kept

typedef struct {
    int cols;
    VTermScreenCell cells[];
} term_line;

typedef struct {
    int fd;
    pid_t pid;
    VTerm *vt;
    VTermScreen *screen;
    int rows, cols;
    VTermPos cursor;
    int cursor_on;
    int full;    // a full-screen program is running, there is nothing to scroll
    int changed; // since the last term_read
    int ended, status; // the exit code, or 128 + the signal
    term_line *back[BACK_MAX]; // a ring, the oldest line at back_first
    int back_first, back_count;
    int bell;        // it rang; set back to 0 by who shows it
    unsigned pushed; // lines that ever scrolled off
} term;

static unsigned term_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned)(t.tv_sec * 1000 + t.tv_nsec / 1000000);
}

static void term_write(const char *bytes, size_t n, void *ctx) {
    term *t = ctx;
    if (write(t->fd, bytes, n) < 0) return; // full only if the program ignores its input
}
static int term_damage(VTermRect r, void *ctx) { (void)r; return ((term *)ctx)->changed = 1; }
static int term_cursor(VTermPos to, VTermPos from, int visible, void *ctx) {
    (void)from, (void)visible;
    ((term *)ctx)->cursor = to;
    return ((term *)ctx)->changed = 1;
}
static int term_prop(VTermProp prop, VTermValue *v, void *ctx) {
    term *t = ctx;
    if (prop == VTERM_PROP_CURSORVISIBLE) t->cursor_on = v->boolean;
    if (prop == VTERM_PROP_ALTSCREEN) t->full = v->boolean;
    return t->changed = 1;
}
static int term_bell_rang(void *ctx) { return ((term *)ctx)->bell = 1; }
static int term_push(int cols, const VTermScreenCell *cells, void *ctx) {
    term *t = ctx;
    size_t size = sizeof(VTermScreenCell) * (size_t)cols;
    term_line *line = malloc(sizeof *line + size);
    if (!line) return 0;
    line->cols = cols;
    memcpy(line->cells, cells, size);
    int at = (t->back_first + t->back_count) % BACK_MAX;
    if (t->back_count == BACK_MAX) {
        free(t->back[at]);
        t->back_first = (at + 1) % BACK_MAX;
    } else t->back_count++;
    t->back[at] = line;
    t->pushed++;
    return 1;
}

static int term_open(term *t, int rows, int cols, char *const argv[]) {
    static const VTermScreenCallbacks CALLS = {
        .damage = term_damage, .movecursor = term_cursor, .settermprop = term_prop, .bell = term_bell_rang, .sb_pushline = term_push};
    memset(t, 0, sizeof *t);
    struct winsize size = {.ws_row = (unsigned short)rows, .ws_col = (unsigned short)cols};
    t->pid = forkpty(&t->fd, NULL, NULL, &size);
    if (t->pid < 0) return 0;
    if (!t->pid) {
        for (int i = 1; i < NSIG; i++) signal(i, SIG_DFL); // one that whoever started us ignores would stay ignored
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, NULL);
        for (int fd = 3; fd < 1024; fd++) close(fd); // the app's screen, sound and buttons
        if (getenv("HOME") && chdir(getenv("HOME"))) printf("%s: %s\n", getenv("HOME"), strerror(errno));
        execvp(argv[0], argv);
        printf("%s: %s\n", argv[0], strerror(errno));
        fflush(stdout);
        _exit(127);
    }
    fcntl(t->fd, F_SETFL, O_NONBLOCK);
    fcntl(t->fd, F_SETFD, FD_CLOEXEC);
    t->rows = rows, t->cols = cols, t->cursor_on = 1;
    t->vt = vterm_new(rows, cols);
    vterm_set_utf8(t->vt, 1);
    vterm_output_set_callback(t->vt, term_write, t);
    t->screen = vterm_obtain_screen(t->vt);
    VTermColor fg, bg;
    vterm_color_rgb(&fg, 0xe5, 0xe5, 0xe5);
    vterm_color_rgb(&bg, 0x0a, 0x0a, 0x0a);
    vterm_screen_set_default_colors(t->screen, &fg, &bg);
    // The 16 colours that programs ask for by number. libvterm's own blue is too dark to read here.
    static const unsigned COLORS[16] = {0x171717, 0xe06c6c, 0x8fc27a, 0xd9b668, 0x7aa2e0, 0xc08ad0, 0x6fbfc0, 0xc8c8c8,
                                        0x737373, 0xff8b8b, 0xaee094, 0xf5d483, 0x9dc0ff, 0xdfa8ee, 0x8fdede, 0xffffff};
    for (int i = 0; i < 16; i++) {
        VTermColor c;
        vterm_color_rgb(&c, (uint8_t)(COLORS[i] >> 16), (uint8_t)(COLORS[i] >> 8), (uint8_t)COLORS[i]);
        vterm_state_set_palette_color(vterm_obtain_state(t->vt), i, &c);
    }
    vterm_screen_enable_altscreen(t->screen, 1);
    vterm_screen_set_callbacks(t->screen, &CALLS, t);
    vterm_screen_reset(t->screen, 1);
    return 1;
}

// Takes in what the program printed, for at most about `budget` ms. Returns 1 when the screen changed.
// Pause between calls: while a program prints without end, reading without a break can keep Ctrl+C from it (Linux 7.4).
static int term_read(term *t, unsigned budget) {
    char buf[4096];
    unsigned from = term_ms();
    int left = 0;
    ssize_t n;
    t->changed = 0;
    if (t->ended) return 0;
    int gone = t->pid && waitpid(t->pid, &t->status, WNOHANG) == t->pid; // looked at first, so what it printed last is still read
    if (gone) t->status = WIFEXITED(t->status) ? WEXITSTATUS(t->status) : 128 + WTERMSIG(t->status), t->pid = 0;
    while ((n = read(t->fd, buf, sizeof buf)) > 0) {
        vterm_input_write(t->vt, buf, (size_t)n);
        if ((left = !gone && term_ms() - from >= budget)) break;
    }
    if (!left && !t->pid) t->ended = t->changed = 1; // something it left in the background may hold the terminal open
    return t->changed;
}

static void term_send(term *t, const key_event *e) {
    static const VTermKey KEY[] = {0, VTERM_KEY_ENTER, VTERM_KEY_ESCAPE, VTERM_KEY_TAB, VTERM_KEY_BACKSPACE, VTERM_KEY_UP,
                                   VTERM_KEY_DOWN, VTERM_KEY_LEFT, VTERM_KEY_RIGHT, VTERM_KEY_PAGEUP, VTERM_KEY_PAGEDOWN,
                                   VTERM_KEY_HOME, VTERM_KEY_END};
    if (e->key != KEY_CHAR) {
        vterm_keyboard_key(t->vt, KEY[e->key], e->alt ? VTERM_MOD_ALT : VTERM_MOD_NONE);
    } else { // not through libvterm: it sends Ctrl+I, J, M and [ in a form that few programs know
        char bytes[2] = {27, e->c};
        term_write(bytes + !e->alt, 1 + (size_t)!!e->alt, t);
    }
}

static void term_resize(term *t, int rows, int cols) {
    if (rows == t->rows && cols == t->cols) return;
    struct winsize size = {.ws_row = (unsigned short)rows, .ws_col = (unsigned short)cols};
    t->rows = rows, t->cols = cols;
    vterm_set_size(t->vt, rows, cols);
    ioctl(t->fd, TIOCSWINSZ, &size);
}

// The character at a place on the screen, `back` lines scrolled up. Colours come out as RGB.
static void term_cell(term *t, int row, int col, int back, VTermScreenCell *cell) {
    row -= back;
    memset(cell, 0, sizeof *cell);
    cell->width = 1;
    if (row >= 0) {
        vterm_screen_get_cell(t->screen, (VTermPos){row, col}, cell);
    } else if (-row <= t->back_count) {
        const term_line *line = t->back[(t->back_first + t->back_count + row) % BACK_MAX];
        if (col < line->cols) *cell = line->cells[col];
        else vterm_state_get_default_colors(vterm_obtain_state(t->vt), &cell->fg, &cell->bg);
    }
    vterm_screen_convert_color_to_rgb(t->screen, &cell->fg);
    vterm_screen_convert_color_to_rgb(t->screen, &cell->bg);
}

// The program reads a line and does not show it, as when it asks for a password. Shells at their prompt do not count,
// they show the letters themselves.
static int term_secret(term *t) {
    struct termios mode;
    return !tcgetattr(t->fd, &mode) && (mode.c_lflag & ICANON) && !(mode.c_lflag & ECHO);
}

static void term_close(term *t) {
    close(t->fd); // hangs up: the shell and what runs in it get SIGHUP
    if (t->pid) kill(t->pid, SIGHUP), waitpid(t->pid, NULL, WNOHANG);
    for (int i = 0; i < t->back_count; i++) free(t->back[(t->back_first + i) % BACK_MAX]);
    vterm_free(t->vt);
}
