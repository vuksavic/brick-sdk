// The chats: one per person and channel, kept in memory and in a text file each in the current folder.
// No drawing, no SDL. A line of a file is a message: its state, when, and the text with \n for a new line:
//   + 2026-12-20 00:11:00 on my way
// The state is one character, so it can be changed in place. A line can also be a setting of the chat, and the
// last one of a kind counts:
//   %notify 1
#include <ctype.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define CHAT_TEXT 200 // longest text, in bytes: a message and who wrote it
#define CHAT_LINE 256 // room for a wrapped line
#define CHAT_KEEP 200 // at least this many of the newest messages stay in memory, at most twice as many

// States: '*' received, '<' received and read, '.' on its way, '+' delivered, '!' no reply, '>' sent to a
// channel, '=' and a repeater passed it on
typedef struct {
    char state;
    time_t when;
    long at;        // where its line starts in the file, -1 when it could not be saved
    // the rest is only in memory
    uint32_t acks[4]; // '.' and '!': what the delivery receipt of each attempt will carry
    int handed;     // the radio has not said yet whether it takes it
    int taken;      // '.': it has
    int quiet;      // '>': no repeater passed it on
    int command;    // for a repeater or a room, which answers with a message and no receipt
    unsigned due;   // '.', '>': when to stop waiting for a receipt or a repeater, in ms, 0 for not waiting
    int attempt;    // 0 the first time
    int flood;      // it went to everyone, not by a known path
    uint32_t sent_at; // '*' and '<': the sender's clock, 0 when not known
    int snr, hops;  // the same, as in mesh_event
    uint8_t heard[8]; // '=': the repeaters we heard passing it on
    int heard_n;
    char text[CHAT_TEXT + 1];
} msg;

enum { NOTIFY_ALL, NOTIFY_MENTIONS, NOTIFY_NEVER };

typedef struct {
    uint8_t key[32]; // a person's public key, or only the first six bytes for someone not in the contacts
    int channel;     // the radio's slot, -1 for a person
    int kind;        // a contact's type, 1 for a person; 0 when not known
    char name[33];
    char file[128];
    msg *msgs;       // oldest first
    int n, room;
    int fresh;       // how many are '*'
    int known;       // a person: in the radio's contacts, and `card` is what it knows
    uint8_t card[147];
    uint8_t secret[16]; // a channel: its key
    int admin;       // a repeater or a room: -1 not logged in, 1 as its administrator, 0 as anyone else
    time_t heard;    // a packet last came straight from it, since the app started
    unsigned ring;   // the same in ms, for the map; 0 when it is long ago
    // settings, saved in the file
    int notify;      // NOTIFY_
    char region[32]; // where messages to this channel stay: "" as the radio is set, "*" everywhere
    char alias[33];  // our own name for it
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
        if (!more) abort(); // a few hundred bytes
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

static const char *chat_name(const chat *c) { return *c->alias ? c->alias : c->name; }

static void chat_setting(chat *c, const char *what, const char *value) {
    if (!strcmp(what, "notify")) c->notify = *value >= '0' && *value <= '2' ? *value - '0' : 0;
    if (!strcmp(what, "region")) snprintf(c->region, sizeof c->region, "%s", value);
    if (!strcmp(what, "alias")) snprintf(c->alias, sizeof c->alias, "%s", value);
}

static void chat_load(chat *c) {
    char line[32 + 2 * CHAT_TEXT];
    FILE *f = fopen(c->file, "r");
    for (long at = 0; f && fgets(line, sizeof line, f); at = ftell(f)) {
        struct tm t = {.tm_isdst = -1};
        int end = 0;
        char *value = *line == '%' ? strchr(line, ' ') : NULL;
        if (value) {
            *value++ = 0;
            value[strcspn(value, "\n")] = 0;
            chat_setting(c, line + 1, value);
        }
        sscanf(line + 1, " %d-%d-%d %d:%d:%d%n", &t.tm_year, &t.tm_mon, &t.tm_mday, &t.tm_hour, &t.tm_min, &t.tm_sec, &end);
        if (!end || line[1 + end] != ' ' || !strchr("*<.+!>=", *line)) continue; // the name, or a line cut short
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
    c->admin = -1;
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

// Adds a line to the chat's file. Returns 0 when that fails (see errno), or 1 with where it starts in *where.
static int chat_write(chat *c, const char *line, size_t n, long *where) {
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
    int ok = fwrite(line, 1, n, f) == n && !fflush(f) && !fsync(fileno(f));
    ok = !fclose(f) && ok;
    if (ok) *where = at;
    return ok;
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

    return chat_write(c, line, (size_t)(to - line), &m->at);
}

static int chat_set(chat *c, const char *what, const char *value) {
    char line[80];
    long at;
    chat_setting(c, what, value);
    return chat_write(c, line, (size_t)snprintf(line, sizeof line, "%%%s %.60s\n", what, value), &at);
}

// The message is already there. People send it again when our receipt did not reach them.
static int chat_repeated(const chat *c, uint32_t sent_at, const char *text) {
    for (int i = c->n - 1; i >= 0 && i >= c->n - 30; i--) {
        const msg *m = &c->msgs[i];
        if ((m->state == '*' || m->state == '<') && m->sent_at == sent_at && !strcmp(m->text, text)) return 1;
    }
    return 0;
}

static int chat_acked(const msg *m, uint32_t ack) {
    for (int i = 0; i < 4; i++)
        if (ack && m->acks[i] == ack) return 1;
    return 0;
}

// The text calls for `name`, the way MeshCore apps write it: @[name]
static int mentions(const char *text, const char *name) {
    char call[48];
    snprintf(call, sizeof call, "@[%s]", name);
    return *name && strstr(text, call);
}

// Commands for a repeater are kept like messages, but without the passwords in them.
static void hide_secrets(char *command) {
    static const char *const BEFORE[] = {"password now: ", "password ", "secret ", "prv.key "}; // the first answers the second
    for (int i = 0; i < 4; i++) {
        char *at = strstr(command, BEFORE[i]);
        if (!at || !at[strlen(BEFORE[i])]) continue;
        strcpy(at + strlen(BEFORE[i]), "***");
        return;
    }
}

// One of our last commands asked for a secret, so what comes now may be it.
static int asked_secret(const chat *c) {
    for (int i = c->n - 1, ours = 0; i >= 0 && ours < 4; i--) {
        const msg *m = &c->msgs[i];
        if (m->state == '*' || m->state == '<') continue;
        ours++;
        if (strstr(m->text, "get ") && (strstr(m->text, "password") || strstr(m->text, "secret") || strstr(m->text, "prv.key"))) return 1;
    }
    return 0;
}

// Adds a message that is only on screen. The file gets *** in its place.
static int chat_add_secret(chat *c, char state, time_t when, const char *text) {
    int ok = chat_add(c, state, when, "***");
    snprintf(c->msgs[c->n - 1].text, CHAT_TEXT + 1, "%s", text);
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
