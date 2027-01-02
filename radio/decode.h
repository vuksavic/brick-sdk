// The decoders that run beside the Radio app, what they print, and the list made of it. Needs dsp.h. No drawing.
// The includer defines _GNU_SOURCE, for pipe2.
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

// ---- a program that reads samples and prints lines

#define STUCK_MS 2000
#define CHILD_BUFFER (4 << 20) // what the pipe does not take yet, 2 s at 960 kS/s
#define CHILD_LINE 4096

typedef struct {
    pid_t pid; // 0 when not running
    int in, out;
    uint8_t left[CHILD_BUFFER];
    int left_n;
    unsigned took;  // when the pipe last took something, or there was nothing to take
    char line[CHILD_LINE];
    int line_n, skip;
    unsigned again; // when it was last started again
    int quick;      // how often that was soon after the time before
} child;

static int child_start(child *c, char *const argv[]) {
    int in[2], out[2];
    c->pid = c->left_n = c->line_n = c->skip = 0;
    if (pipe2(in, O_CLOEXEC)) return 0;
    if (pipe2(out, O_CLOEXEC)) {
        close(in[0]), close(in[1]);
        return 0;
    }
    signal(SIGPIPE, SIG_IGN); // writing to a child that is gone is an error here, not the end of the app
    c->pid = fork();
    if (!c->pid) {
        signal(SIGPIPE, SIG_DFL);
        dup2(in[0], 0);
        dup2(out[1], 1);
        execvp(argv[0], argv);
        _exit(127);
    }
    close(in[0]), close(out[1]);
    c->in = in[1], c->out = out[0];
    if (c->pid < 0) {
        close(c->in), close(c->out);
        c->pid = 0;
        return 0;
    }
    fcntl(c->in, F_SETFL, O_NONBLOCK);
    fcntl(c->out, F_SETFL, O_NONBLOCK);
    return 1;
}

static void child_stop(child *c) {
    if (!c->pid) return;
    close(c->in), close(c->out);
    kill(c->pid, SIGKILL); // it has nothing to save
    waitpid(c->pid, NULL, 0);
    c->pid = 0;
}

// Never waits. Returns 0 when the child is gone or has not read for 2 s: start it again.
static int child_feed(child *c, const void *data, int n, unsigned now_ms) {
    if (!c->pid || c->left_n + n > CHILD_BUFFER) return 0;
    memcpy(c->left + c->left_n, data, (size_t)n);
    if (!c->left_n) c->took = now_ms;
    c->left_n += n;
    int at = 0;
    while (at < c->left_n) {
        ssize_t w = write(c->in, c->left + at, (size_t)(c->left_n - at));
        if (w < 0 && errno == EINTR) continue;
        if (w < 0 && errno != EAGAIN) return 0;
        if (w <= 0) break;
        at += (int)w;
        c->took = now_ms;
    }
    c->left_n -= at;
    memmove(c->left, c->left + at, (size_t)c->left_n);
    return !c->left_n || now_ms - c->took < STUCK_MS;
}

// The next line it printed. Returns 0 when there is none yet. A line longer than the buffer is left out.
static int child_line(child *c, char *line, int size) {
    for (;;) {
        char *end = memchr(c->line, '\n', (size_t)c->line_n);
        if (end) {
            int n = (int)(end - c->line), good = !c->skip && n < size;
            if (good) memcpy(line, c->line, (size_t)n), line[n] = 0;
            c->skip = 0;
            c->line_n -= n + 1;
            memmove(c->line, end + 1, (size_t)c->line_n);
            if (good) return 1;
            continue;
        }
        if (c->line_n == sizeof c->line) c->line_n = 0, c->skip = 1;
        ssize_t n = c->pid ? read(c->out, c->line + c->line_n, sizeof c->line - (size_t)c->line_n) : 0;
        if (n <= 0) return 0;
        c->line_n += (int)n;
    }
}

// For a child that prints records: a letter, the length as two bytes, and the content, up to CHILD_LINE of it.
// Returns the length, or -1 when there is none yet.
static int child_record(child *c, char *kind, uint8_t *data) {
    ssize_t got = c->pid ? read(c->out, c->line + c->line_n, sizeof c->line - (size_t)c->line_n) : 0;
    if (got > 0) c->line_n += (int)got;
    if (c->line_n < 3) return -1;
    int n = (uint8_t)c->line[1] | (uint8_t)c->line[2] << 8;
    if (n + 3 > CHILD_LINE) child_stop(c), c->line_n = 0; // not what it prints
    if (n + 3 > c->line_n) return -1;
    *kind = c->line[0];
    memcpy(data, c->line + 3, (size_t)n);
    c->line_n -= n + 3;
    memmove(c->line, c->line + n + 3, (size_t)c->line_n);
    return n;
}

// Whether to start a child that is gone again: at most once a second, and no more when it was gone within 5 s four
// times in a row.
enum { WAIT, AGAIN, GIVE_UP };
static int child_again(child *c, unsigned now_ms) {
    if (c->quick > 3 || now_ms - c->again < 1000) return WAIT;
    c->quick = now_ms - c->again < 5000 ? c->quick + 1 : 0;
    c->again = now_ms;
    return c->quick > 3 ? GIVE_UP : AGAIN;
}

// ---- a line of JSON

typedef struct { char key[24], val[200]; } field; // a pager message is the longest

static const char *json_space(const char *p) { return p + strspn(p, " \t\r\n"); }

// Copies the string at `p` without its quotes. Returns what follows it, or NULL when it does not end.
static const char *json_string(const char *p, char *out, int size) {
    int n = 0;
    for (p++; *p != '"'; p++) {
        unsigned c = (unsigned char)*p;
        char utf[4] = {(char)c};
        if (!c) return NULL;
        if (c == '\\') {
            p++;
            if (!*p) return NULL;
            utf[0] = strchr("nrtbf", *p) ? ' ' : *p;
            if (*p == 'u') {
                char hex[5] = "";
                for (int i = 0; i < 4; i++)
                    if (!(hex[i] = p[1 + i])) return NULL;
                c = (unsigned)strtoul(hex, NULL, 16);
                p += 4;
                if (c < 32) utf[0] = ' ';
                else if (c < 0x80) utf[0] = (char)c;
                else if (c < 0x800) utf[0] = (char)(0xc0 | c >> 6), utf[1] = (char)(0x80 | (c & 63));
                else utf[0] = (char)(0xe0 | c >> 12), utf[1] = (char)(0x80 | (c >> 6 & 63)), utf[2] = (char)(0x80 | (c & 63));
            }
        } else if (c < 32) utf[0] = ' ';
        int len = (int)strlen(utf);
        if (n + len < size) memcpy(out + n, utf, (size_t)len), n += len;
        else size = n + 1; // full: nothing shorter may follow
    }
    out[n] = 0;
    return p + 1;
}

// Reads one flat object. Lists and objects inside it are kept as text. Returns how many fields, 0 if it is broken.
static int json_fields(const char *line, field *out, int max) {
    int n = 0;
    const char *p = json_space(line);
    if (*p != '{') return 0;
    p = json_space(p + 1);
    while (*p != '}') {
        field one, *f = n < max ? &out[n] : &one;
        if (*p != '"' || !(p = json_string(p, f->key, sizeof f->key))) return 0;
        p = json_space(p);
        if (*p != ':') return 0;
        p = json_space(p + 1);
        if (*p == '"') {
            if (!(p = json_string(p, f->val, sizeof f->val))) return 0;
        } else {
            const char *from = p;
            char skipped[2];
            for (int deep = 0; deep || !strchr(",}", *p); ) {
                if (!*p) return 0;
                if (*p == '"') {
                    if (!(p = json_string(p, skipped, sizeof skipped))) return 0;
                    continue;
                }
                deep += (*p == '[' || *p == '{') - (*p == ']' || *p == '}');
                p++;
            }
            int len = (int)(p - from);
            while (len && from[len - 1] == ' ') len--;
            if (!len) return 0;
            snprintf(f->val, sizeof f->val, "%.*s", len, from);
        }
        if (n < max) n++;
        p = json_space(p);
        if (*p == ',') {
            p = json_space(p + 1);
            if (*p != '"') return 0;
        } else if (*p != '}') return 0;
    }
    return n;
}

static const char *field_get(const field *f, int n, const char *key) {
    for (int i = 0; i < n; i++)
        if (!strcmp(f[i].key, key)) return f[i].val;
    return NULL;
}

// ---- who was heard. Times are in seconds since 1970, by the count of samples.

#define ROWS_MAX 50
#define UNKNOWN_S 1.0 // a burst nobody decoded for this long is unknown
#define REPEAT_S 0.5  // the same device again within this is still the same message
#define NEAR_S 0.03   // the decoder's times and ours differ by less

typedef struct {
    unsigned key;    // stays the same when the row moves
    char name[48];
    uint32_t hz;
    float db, ms;
    int count, known;
    double at;       // last heard
    field f[24];     // what the decoder said
    int nf;
    int n;           // on and off times of the last burst, as in `burst`
    uint32_t us[64];
} row;

static row rows[ROWS_MAX]; // newest first
static int rows_n;

static struct { burst b; uint32_t hz; int known, listed; unsigned key; } heard[32]; // the last bursts, a ring
static unsigned heard_n;

// Makes room at the top. `i` is the row that moves there, or -1 for a new one.
static row *rows_top(int i) {
    static unsigned key;
    static row r;
    if (i >= 0) r = rows[i];
    else memset(&r, 0, sizeof r), r.key = ++key, i = rows_n < ROWS_MAX ? rows_n++ : ROWS_MAX - 1;
    memmove(rows + 1, rows, (size_t)i * sizeof *rows);
    rows[0] = r;
    return rows;
}

static int during(const burst *b, double at) { return at > b->at - NEAR_S && at < b->at + b->ms / 1000 + NEAR_S; }

static void rows_measured(row *r, const burst *b, uint32_t hz) {
    r->hz = hz, r->db = b->db, r->ms = b->ms, r->n = b->n;
    memcpy(r->us, b->us, sizeof r->us);
}

static void rows_burst(const burst *b, uint32_t centre) {
    int i = (int)(heard_n++ % 32);
    heard[i].b = *b;
    heard[i].hz = (uint32_t)((int64_t)centre + b->offset);
    heard[i].known = heard[i].listed = 0;
    for (int j = 0; j < rows_n; j++) // the decoder may be faster than us
        if (rows[j].known && during(b, rows[j].at)) rows_measured(&rows[j], b, heard[i].hz), heard[i].known = 1;
}

static void rows_decode(const field *f, int n, double child_started) {
    char name[48];
    const char *model = field_get(f, n, "model"), *id = field_get(f, n, "id"), *channel = field_get(f, n, "channel");
    const char *time = field_get(f, n, "time"), *mhz = field_get(f, n, "freq"), *db = field_get(f, n, "rssi");
    double at;
    int i = 0;
    if (!model || !time || sscanf(time, "@%lf", &at) != 1) return;
    at += child_started;
    if (!mhz) mhz = field_get(f, n, "freq1");
    if (id || channel) snprintf(name, sizeof name, "%.28s %.16s", model, id ? id : channel);
    else snprintf(name, sizeof name, "%.40s", model);
    for (; i < rows_n; i++) {
        const char *was = field_get(rows[i].f, rows[i].nf, "channel");
        if (rows[i].known && !strcmp(rows[i].name, name) && !strcmp(was ? was : "", channel ? channel : "")) break;
    }
    row *r = rows_top(i < rows_n ? i : -1);
    if (!r->count || at - r->at >= REPEAT_S || at < r->at) r->count++;
    strcpy(r->name, name);
    r->known = 1;
    r->at = at;
    r->nf = n;
    memcpy(r->f, f, (size_t)n * sizeof *f);
    for (int j = 0; j < 32 && j < (int)heard_n; j++) {
        if (!during(&heard[j].b, at)) continue;
        rows_measured(r, &heard[j].b, heard[j].hz);
        heard[j].known = 1;
        for (int k = 1; heard[j].listed && k < rows_n; k++) // it was called unknown too early
            if (rows[k].key == heard[j].key && !--rows[k].count)
                memmove(rows + k, rows + k + 1, (size_t)(--rows_n - k) * sizeof *rows);
        heard[j].listed = 0;
        return;
    }
    if (mhz && !r->hz) r->hz = (uint32_t)(atof(mhz) * 1e6 + 0.5);
    if (db) r->db = (float)atof(db);
}

// Lists the bursts that nobody decoded in time. `now` is the time of the newest sample.
static void rows_tick(double now) {
    for (unsigned j = heard_n > 32 ? heard_n - 32 : 0; j < heard_n; j++) {
        const burst *b = &heard[j % 32].b;
        if (heard[j % 32].known || heard[j % 32].listed || now < b->at + b->ms / 1000 + UNKNOWN_S) continue;
        uint32_t hz = heard[j % 32].hz;
        int i = 0;
        for (; i < rows_n; i++) {
            double apart = fabs((double)rows[i].hz - hz), ratio = b->ms / (rows[i].ms + 1e-3f);
            if (!rows[i].known && apart <= 25000 && ratio >= 0.8 && ratio <= 1.25) break;
        }
        row *r = rows_top(i < rows_n ? i : -1);
        r->count++;
        r->at = b->at;
        if (r->count == 1) snprintf(r->name, sizeof r->name, "unknown %.2f MHz", hz / 1e6);
        rows_measured(r, b, hz);
        heard[j % 32].listed = 1;
        heard[j % 32].key = r->key;
    }
}

// The most telling values of a row, short enough for the list.
static void row_text(const row *r, char *out, int size) {
    static const struct { const char *key, *as; } TELL[] = {
        {"temperature_C", "%.1f °C"}, {"temperature_F", "%.1f °F"}, {"humidity", "%.0f%%"}, {"pressure_kPa", "%.0f kPa"},
        {"pressure_PSI", "%.1f PSI"}, {"pressure_bar", "%.2f bar"}, {"wind_avg_km_h", "%.0f km/h"}, {"wind_avg_m_s", "%.1f m/s"},
        {"rain_mm", "%.1f mm"}, {"power_W", "%.0f W"}};
    static const char *const SKIP[] = {"time", "model", "id", "channel", "mod", "freq", "freq1", "freq2", "rssi", "snr",
                                       "noise", "mic", "battery_ok", "subtype", "count", "num_rows", "rows"};
    int n = 0, told = 0;
    *out = 0;
    if (!r->known) {
        snprintf(out, (size_t)size, r->ms < 10 ? "%.1f ms" : "%.0f ms", (double)r->ms);
        return;
    }
    for (int i = 0; i < (int)(sizeof TELL / sizeof *TELL) && told < 2; i++) {
        const char *v = field_get(r->f, r->nf, TELL[i].key);
        if (!v || n >= size - 1) continue;
        if (told++) n += snprintf(out + n, (size_t)(size - n), "  ");
        if (n < size) n += snprintf(out + n, (size_t)(size - n), TELL[i].as, atof(v));
    }
    for (int i = 0; i < r->nf && !told; i++) {
        int skip = 0;
        for (int j = 0; j < (int)(sizeof SKIP / sizeof *SKIP); j++) skip |= !strcmp(r->f[i].key, SKIP[j]);
        if (skip) continue;
        snprintf(out, (size_t)size, "%s %s", r->f[i].key, r->f[i].val);
        told = 1;
    }
}

// ---- pagers

// "address  text", from what multimon-ng says. Returns 0 when it has no text.
static int pager_text(const field *f, int n, char *out, int size) {
    static const char *const TEXT[] = {"alpha", "numeric", "skyper", "message"};
    const char *to = field_get(f, n, "address"), *p = NULL;
    char text[sizeof f->val];
    int len = 0;
    if (!to) to = field_get(f, n, "capcode");
    for (int i = 0; i < 4 && !p; i++) p = field_get(f, n, TEXT[i]);
    if (!to || !p) return 0;
    while (*p) { // control characters come as <NUL>, <CR>
        size_t name = *p == '<' ? strspn(p + 1, "ABCDEFGHIJKLMNOPQRSTUVWXYZ") : 0;
        int control = name >= 2 && p[1 + name] == '>';
        text[len++] = control ? ' ' : *p;
        p += control ? name + 2 : 1;
    }
    while (len && text[len - 1] == ' ') len--;
    if (!len) return 0;
    snprintf(out, (size_t)size, "%s  %.*s", to, len, text);
    return 1;
}
