// The chats: one per person and channel, kept in memory and in a text file each in the current folder.
// No drawing, no SDL. A line of a file is a message: its state, when, and the text with \n for a new line:
//   + 2026-12-20 00:11:00 on my way
// The state is one character, so it can be changed in place.
#include <ctype.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define CHAT_TEXT 176 // longest text, in bytes
#define CHAT_LINE 256 // room for a wrapped line
#define CHAT_KEEP 200 // at least this many of the newest messages stay in memory, at most twice as many

// States: '*' received, '<' received and read, '.' on its way, '+' delivered, '!' no reply, '>' sent to a channel
typedef struct {
    char state;
    time_t when;
    long at;        // where its line starts in the file, -1 when it could not be saved
    uint32_t ack;   // '.' and '!': what the delivery receipt will carry, 0 while the radio has not taken it
    unsigned due;   // '.': when to stop waiting for it, in ms
    int attempt;
    char text[CHAT_TEXT + 1];
} msg;

typedef struct {
    uint8_t key[32]; // a person's public key, or only the first six bytes for someone not in the contacts
    int channel;     // the radio's slot, -1 for a person
    int kind;        // a contact's type, 1 for a person; 0 when not known
    char name[33];
    char file[128];
    msg *msgs;       // oldest first
    int n, room;
    int fresh;       // how many are '*'
} chat;

static chat *chats;
static int chats_n;

static void chats_clear(void) {
    for (int i = 0; i < chats_n; i++) free(chats[i].msgs);
    free(chats);
    chats = NULL;
    chats_n = 0;
}

static chat *chat_find(const uint8_t *key, int channel) {
    for (int i = 0; i < chats_n; i++)
        if (key ? chats[i].channel < 0 && !memcmp(chats[i].key, key, 6) : chats[i].channel == channel) return &chats[i];
    return NULL;
}

static msg *chat_push(chat *c, char state, time_t when, long at) {
    if (c->n == 2 * CHAT_KEEP) memmove(c->msgs, c->msgs + CHAT_KEEP, (size_t)(c->n = CHAT_KEEP) * sizeof *c->msgs);
    if (c->n == c->room) {
        msg *more = realloc(c->msgs, (size_t)(c->room + 20) * sizeof *more);
        if (!more) abort(); // ponytail: a few hundred bytes
        c->msgs = more;
        c->room += 20;
    }
    msg *m = &c->msgs[c->n++];
    memset(m, 0, sizeof *m);
    m->state = state;
    m->when = when;
    m->at = at;
    c->fresh += state == '*'; // also counts messages that are no longer in memory
    return m;
}

static void chat_load(chat *c) {
    char line[32 + 2 * CHAT_TEXT];
    FILE *f = fopen(c->file, "r");
    for (long at = 0; f && fgets(line, sizeof line, f); at = ftell(f)) {
        struct tm t = {.tm_isdst = -1};
        int end = 0;
        sscanf(line + 1, " %d-%d-%d %d:%d:%d%n", &t.tm_year, &t.tm_mon, &t.tm_mday, &t.tm_hour, &t.tm_min, &t.tm_sec, &end);
        if (!end || line[1 + end] != ' ' || !strchr("*<.+!>", *line)) continue; // the name, or a line cut short
        const char *from = line + 1 + end + 1;
        t.tm_year -= 1900;
        t.tm_mon--;
        msg *m = chat_push(c, *line == '.' ? '!' : *line, mktime(&t), at); // nobody waits for that reply now
        for (int n = 0; *from && *from != '\n' && n < CHAT_TEXT; from++) {
            if (*from == '\\' && from[1]) m->text[n++] = *++from == 'n' ? '\n' : *from;
            else m->text[n++] = *from;
        }
    }
    if (f) fclose(f);
}

// The chat with a person, or in a channel when `key` is NULL. Makes it, with what its file holds, when it is
// new. The pointer is good until the next one is made.
static chat *chat_get(const uint8_t *key, int channel, const char *name) {
    chat *c = chat_find(key, channel);
    if (c && !strcmp(c->name, name)) return c;
    if (c && key) { // a new name
        snprintf(c->name, sizeof c->name, "%s", name);
        return c;
    }
    if (c) { // the slot has another channel now
        free(c->msgs);
    } else {
        chat *more = realloc(chats, (size_t)(chats_n + 1) * sizeof *chats);
        if (!more) abort();
        chats = more;
        c = &chats[chats_n++];
    }
    memset(c, 0, sizeof *c);
    c->channel = key ? -1 : channel;
    snprintf(c->name, sizeof c->name, "%s", name);
    if (key) {
        memcpy(c->key, key, 6);
        for (int i = 0; i < 6; i++) sprintf(c->file + 2 * i, "%02x", key[i]);
    } else {
        int n = sprintf(c->file, "channel ");
        for (const char *p = c->name; *p; p++) // what a FAT card does not take in a file name becomes %XX
            n += sprintf(c->file + n, isalnum((unsigned char)*p) || strchr(" #-_.,()", *p) ? "%c" : "%%%02X", (unsigned char)*p);
    }
    strcat(c->file, ".txt");
    chat_load(c);
    return c;
}

// Adds a message and saves it. Returns 0 when saving fails (see errno); it is then only in memory.
static int chat_add(chat *c, char state, time_t when, const char *text) {
    msg *m = chat_push(c, state, when, -1);
    char line[32 + 2 * CHAT_TEXT], *to = line;
    snprintf(m->text, sizeof m->text, "%s", text);
    for (char *p = m->text; *p; p++)
        if ((unsigned char)*p < ' ' && *p != '\n') *p = ' ';

    *to++ = state;
    to += strftime(to, 30, " %Y-%m-%d %H:%M:%S ", localtime(&when));
    for (const char *p = m->text; *p; p++) {
        if (*p == '\n' || *p == '\\') *to++ = '\\';
        *to++ = *p == '\n' ? 'n' : *p;
    }
    *to++ = '\n';

    FILE *f = fopen(c->file, "a+");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long at = ftell(f);
    if (!at) at = fprintf(f, "# %s\n", c->name);
    else if (!fseek(f, -1, SEEK_END) && fgetc(f) != '\n') { // a power cut ended the last line early
        fseek(f, 0, SEEK_END);
        fputc('\n', f);
        at++;
    }
    fseek(f, 0, SEEK_END);
    int ok = fwrite(line, 1, (size_t)(to - line), f) == (size_t)(to - line) && !fflush(f) && !fsync(fileno(f));
    ok = !fclose(f) && ok;
    if (ok) m->at = at;
    return ok;
}

// Changes a message's state, also in the file. `m` is one of c->msgs.
static void chat_mark(chat *c, msg *m, char state) {
    c->fresh -= m->state == '*';
    m->state = state;
    FILE *f = m->at < 0 ? NULL : fopen(c->file, "r+");
    if (!f) return;
    if (!fseek(f, m->at, SEEK_SET)) fputc(state, f);
    fclose(f);
}

static void chat_seen(chat *c) {
    for (int i = c->n - 1; i >= 0 && c->fresh; i--)
        if (c->msgs[i].state == '*') chat_mark(c, &c->msgs[i], '<');
    c->fresh = 0;
}

// Copies the first line of `from`, cut after the last space that fits in `cols` letters, into `line` in a form
// the font can show. Returns where the next line starts, or NULL after the last one.
static const char *chat_wrap(const char *from, int cols, char line[CHAT_LINE]) {
    const char *p = from, *cut = NULL;
    char *to = line, *cut_to = line;
    for (int col = 0; *p && *p != '\n'; col++) {
        if (col == cols) {
            if (*p == ' ') cut = p + 1, cut_to = to; // the space after a full line is not shown
            else if (!cut) cut = p, cut_to = to;
            *cut_to = 0;
            return *cut ? cut : NULL;
        }
        unsigned char c = (unsigned char)*p;
        int n = c < 0x80 ? 1 : c < 0xc2 ? 0 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : c < 0xf5 ? 4 : 0;
        for (int i = 1; i < n; i++)
            if ((p[i] & 0xc0) != 0x80) n = 0; // cut short
        if (!n) *to++ = '?', n = 1;
        else if (n == 4) memcpy(to, "□", 3), to += 3; // emoji: SDL_ttf 2.0.14 only knows two-byte characters
        else memcpy(to, p, (size_t)n), to += n;
        p += n;
        if (c == ' ') cut = p, cut_to = to;
    }
    *to = 0;
    return *p ? p + 1 : NULL;
}
