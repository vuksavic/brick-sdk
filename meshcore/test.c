// Checks the radio protocol against a pretend radio, and the saved chats in a temporary folder: make test
#include <assert.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include "chat.h"
#include "mesh.h"

static int radio; // the pretend radio's end of the cable
static mesh m;
static mesh_event e;
static unsigned now = 1000;

static void says(const void *payload, int n) {
    uint8_t f[200] = {'>', (uint8_t)n, 0};
    memcpy(f + 3, payload, (size_t)n);
    assert(write(radio, f, (size_t)n + 3) == n + 3);
}

// The app must have sent exactly this, and nothing after it.
static void hears(const void *payload, int n) {
    uint8_t f[200];
    assert(read(radio, f, 3) == 3 && f[0] == '<' && f[1] == n && f[2] == 0);
    assert(read(radio, f, (size_t)n) == n && !memcmp(f, payload, (size_t)n));
    assert(recv(radio, f, 1, MSG_DONTWAIT) == -1);
}

static int event(void) { return mesh_poll(&m, &e, now) ? e.type : MESH_NOTHING; }

static void plug_in(void) {
    int pair[2];
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, pair) && !fcntl(pair[0], F_SETFL, O_NONBLOCK));
    radio = pair[1];
    mesh_start(&m, pair[0]);
    assert(event() == MESH_NOTHING);
    hears("\1\0\0\0\0\0\0\0brick", 13);
}

static const uint8_t KEY[32] = {0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff, 7, 8, 9};

static void self(const char *name) {
    uint8_t f[100] = {5, 1, 22, 22, 1, 2, 3};
    strcpy((char *)f + 58, name);
    says(f, 58 + (int)strlen(name));
}

static void contact(const char *name, int type) {
    uint8_t f[148] = {3};
    memcpy(f + 1, KEY, 32);
    f[33] = (uint8_t)type;
    strcpy((char *)f + 100, name);
    says(f, 148);
}

static void channel(int i, const char *name) {
    uint8_t f[50] = {18, (uint8_t)i};
    strcpy((char *)f + 2, name);
    says(f, 50);
}

// From plugging in to having nothing left to ask.
static void greet(void) {
    plug_in();
    self("me");
    assert(event() == MESH_SELF && !strcmp(m.name, "me") && m.self[0] == 1 && m.linked && !m.caught_up);
    assert(event() == MESH_NOTHING);
    hears("\26\3", 2);
    says("\15\16\257\2", 4); // version 14, 350 contacts, 2 channels
    assert(event() == MESH_NOTHING);
    uint8_t clock[5];
    assert(recv(radio, clock, 3, 0) == 3 && clock[1] == 5 && recv(radio, clock, 5, 0) == 5 && clock[0] == 6);
    assert(labs((long)mesh_u32(clock + 1) - (long)time(NULL)) < 5);
    says("\1\6", 2); // its clock is ahead of ours and it refuses: not our problem
    assert(event() == MESH_NOTHING);
    hears("\4\0\0\0\0", 5);
    says("\2\1\0\0\0", 5);
    contact("Ana", 1);
    says("\4\12\0\0\0", 5);
    assert(event() == MESH_CONTACT && !strcmp(e.name, "Ana") && !memcmp(e.key, KEY, 32) && e.kind == 1);
    assert(event() == MESH_NOTHING);
    hears("\37\0", 2);
    channel(0, "Public");
    assert(event() == MESH_CHANNEL && e.channel == 0 && !strcmp(e.name, "Public"));
    assert(event() == MESH_NOTHING);
    hears("\37\1", 2);
    channel(1, ""); // an empty slot is reported too, in case it had a channel before
    assert(event() == MESH_CHANNEL && e.channel == 1 && !*e.name);
    assert(event() == MESH_NOTHING);
    hears("\12", 1);
    says("\12", 1);
    assert(event() == MESH_NOTHING && m.caught_up);
    hears("\24", 1);
    says("\14\237\17", 3);
    assert(event() == MESH_NOTHING && m.battery == 3999);
    assert(event() == MESH_NOTHING);
}

static void radio_tests(void) {
    uint8_t f[200], text[MESH_TEXT + 1];
    assert(mesh_open("/dev/null") < 0 && mesh_open("/dev/missing") < 0); // not a serial port
    greet();

    // a message waiting: take messages until there are no more, in both the old and the new layout
    says("\203", 1);
    assert(event() == MESH_NOTHING);
    hears("\12", 1);
    says("\20\50\0\0\xaa\xbb\xcc\xdd\xee\xff\377\0\1\2\0\0hi there", 24);
    assert(event() == MESH_MESSAGE && e.channel < 0 && !memcmp(e.key, KEY, 6) && e.when == 0x201 && !strcmp(e.text, "hi there"));
    assert(event() == MESH_NOTHING);
    hears("\12", 1);
    says("\7\xaa\xbb\xcc\xdd\xee\xff\377\2\1\2\0\0SIGNok", 19); // signed: four more bytes before the text
    assert(event() == MESH_MESSAGE && !strcmp(e.text, "ok"));
    assert(event() == MESH_NOTHING);
    hears("\12", 1);
    says("\21\50\0\0\1\377\0\1\2\0\0Bo: hey", 18);
    assert(event() == MESH_MESSAGE && e.channel == 1 && !strcmp(e.text, "Bo: hey"));
    assert(event() == MESH_NOTHING);
    hears("\12", 1);
    says("\20\50\0\0\xaa", 5); // cut short: skipped, and the next one is still asked for
    assert(event() == MESH_NOTHING);
    hears("\12", 1);
    says("\12", 1);
    assert(event() == MESH_NOTHING);

    // someone new was heard: ask only for contacts changed since
    says("\200", 1);
    assert(event() == MESH_NOTHING);
    hears("\4\11\0\0\0", 5);
    says("\200", 1); // and again while the list is coming: ask once more after it
    says("\4\0\0\0\0", 5);
    assert(event() == MESH_NOTHING);
    hears("\4\11\0\0\0", 5);
    says("\4\0\0\0\0", 5);
    assert(event() == MESH_NOTHING);

    // to a person: the radio takes it, then it is delivered
    assert(mesh_send(&m, KEY, -1, "yo", 0x01020304, 0));
    assert(!mesh_send(&m, KEY, -1, "two", 1, 0)); // one at a time
    assert(event() == MESH_NOTHING);
    hears("\2\0\0\4\3\2\1\xaa\xbb\xcc\xdd\xee\xff" "yo", 15);
    assert(!mesh_send(&m, KEY, -1, "two", 1, 0));
    says("\6\1\11\10\7\6\350\3\0\0", 10);
    assert(event() == MESH_SENT && e.ack == 0x06070809 && e.timeout == 1000);
    says("\202\11\10\7\6\1\0\0\0", 9);
    assert(event() == MESH_DELIVERED && e.ack == 0x06070809);

    // a second attempt first forgets the path that did not work
    assert(mesh_send(&m, KEY, -1, "yo", 0x01020304, 1));
    assert(event() == MESH_NOTHING);
    f[0] = 13;
    memcpy(f + 1, KEY, 32);
    hears(f, 33);
    says("\0", 1);
    assert(event() == MESH_NOTHING);
    hears("\2\0\1\4\3\2\1\xaa\xbb\xcc\xdd\xee\xff" "yo", 15);
    says("\1\2", 2);
    assert(event() == MESH_REFUSED);

    // to a channel: taken, and nobody confirms it
    assert(mesh_send(&m, NULL, 1, "all", 0x01020304, 0));
    assert(event() == MESH_NOTHING);
    hears("\3\0\1\4\3\2\1all", 10);
    says("\0", 1);
    assert(event() == MESH_SENT && !e.ack);

    // the longest message fits a frame
    memset(text, 'x', MESH_TEXT);
    text[MESH_TEXT] = 0;
    assert(mesh_send(&m, KEY, -1, (char *)text, 0, 0) && event() == MESH_NOTHING);
    assert(recv(radio, f, sizeof f, 0) == 3 + 13 + MESH_TEXT && f[1] == 13 + MESH_TEXT);
    says("\6\0\1\0\0\0\1\0\0\0", 10);
    assert(event() == MESH_SENT);

    // noise, and a frame arriving in pieces
    assert(write(radio, "boot: x\n>\377\377", 11) == 11);
    assert(write(radio, ">\11\0\202\1\0", 6) == 6);
    assert(event() == MESH_NOTHING);
    assert(write(radio, "\0\0\1\0\0\0", 6) == 6);
    assert(event() == MESH_DELIVERED && e.ack == 1);

    // the battery is read every minute
    now += MESH_BATTERY_MS;
    assert(event() == MESH_NOTHING);
    hears("\24", 1);
    // no reply to that: the radio is gone
    now += MESH_REPLY_MS;
    assert(event() == MESH_LOST && !m.linked && m.fd < 0);
    assert(event() == MESH_NOTHING);
    assert(!mesh_send(&m, KEY, -1, "no", 1, 0));
    close(radio);

    // back again, then unplugged
    greet();
    close(radio);
    assert(event() == MESH_LOST && m.fd < 0);

    // something else on that port never answers: dropped quietly
    plug_in();
    now += MESH_RETRY_MS;
    assert(event() == MESH_NOTHING && m.fd < 0);
    close(radio);
}

static void wraps(const char *from, int cols, const char *expected) {
    char got[400] = "", line[CHAT_LINE];
    while (from) {
        from = chat_wrap(from, cols, line);
        strcat(strcat(got, line), from ? "|" : "");
    }
    if (strcmp(got, expected)) fprintf(stderr, "wrapped: %s\nexpected: %s\n", got, expected);
    assert(!strcmp(got, expected));
}

static void chat_tests(void) {
    char dir[] = "/tmp/chats-XXXXXX", line[300];
    assert(mkdtemp(dir) && !chdir(dir));
    setenv("TZ", "CET-1", 1);
    tzset();

    // what was added is there after a restart, with its state, time and new lines
    chat *c = chat_get(KEY, -1, "Ana");
    assert(c && c->n == 0 && !strcmp(c->file, "aabbccddeeff.txt") && access(c->file, F_OK));
    assert(chat_add(c, '*', 1797721854, "hi\nyou \\n \xc5\xa1\tx"));
    assert(chat_add(c, '.', 1797721860, "one"));
    assert(chat_add(c, '.', 1797721861, "  two "));
    assert(c->n == 3 && c->fresh == 1);
    chat_mark(c, &c->msgs[1], '+');
    assert(c->msgs[1].state == '+');
    FILE *f = fopen(c->file, "r");
    assert(fgets(line, sizeof line, f) && !strcmp(line, "# Ana\n"));
    assert(fgets(line, sizeof line, f) && !strcmp(line, "* 2026-12-20 00:10:54 hi\\nyou \\\\n \xc5\xa1 x\n"));
    assert(fgets(line, sizeof line, f) && !strcmp(line, "+ 2026-12-20 00:11:00 one\n"));
    fclose(f);
    chats_clear();
    c = chat_get(KEY, -1, "Ana");
    assert(c->n == 3 && c->fresh == 1 && c->msgs[0].when == 1797721854 && !strcmp(c->msgs[0].text, "hi\nyou \\n \xc5\xa1 x"));
    assert(c->msgs[1].state == '+' && c->msgs[2].state == '!' && !strcmp(c->msgs[2].text, "  two ")); // nobody waits for its answer any more

    // read once, read after a restart too
    chat_seen(c);
    assert(!c->fresh && c->msgs[0].state == '<');
    chats_clear();
    c = chat_get(KEY, -1, "Ana B"); // and people can change their name
    assert(!c->fresh && c->msgs[0].state == '<' && !strcmp(c->name, "Ana B") && chat_get(KEY, -1, "Ana") == c && chats_n == 1);

    // a line cut short by a power cut costs only itself
    f = fopen(c->file, "a");
    assert(fputs("* 2026-12-20 00:", f) >= 0 && !fclose(f));
    assert(chat_add(c, '*', 1797721900, "after"));
    chats_clear();
    c = chat_get(KEY, -1, "Ana");
    assert(c->n == 4 && !strcmp(c->msgs[3].text, "after"));

    // channels: file names that a FAT card accepts, and a slot that gets another channel
    c = chat_get(NULL, 0, "a/b: \xc5\xa1?");
    assert(!strcmp(c->file, "channel a%2Fb%3A %C5%A1%3F.txt"));
    assert(chat_add(c, '>', 1, "x") && chat_get(NULL, 0, "a/b: \xc5\xa1?")->n == 1);
    c = chat_get(NULL, 0, "other");
    assert(c->n == 0 && !strcmp(c->file, "channel other.txt") && chats_n == 2);

    // a message that cannot be saved is still shown
    assert(!mkdir("channel full.txt", 0700));
    c = chat_get(NULL, 1, "full");
    assert(!chat_add(c, '*', 1, "x") && c->n == 1 && c->fresh == 1);
    chat_seen(c);
    assert(!c->fresh);

    // a long chat keeps its newest part in memory, and marking still hits the right line
    c = chat_get(NULL, 2, "long");
    for (int i = 0; i < 2 * CHAT_KEEP + 5; i++) {
        snprintf(line, sizeof line, "%d", i);
        assert(chat_add(c, '>', i, line));
    }
    assert(c->n >= CHAT_KEEP && c->n <= 2 * CHAT_KEEP && atoi(c->msgs[c->n - 1].text) == 2 * CHAT_KEEP + 4);
    chat_mark(c, &c->msgs[c->n - 2], '!');
    chats_clear();
    c = chat_get(NULL, 2, "long");
    assert(atoi(c->msgs[c->n - 2].text) == 2 * CHAT_KEEP + 3 && c->msgs[c->n - 2].state == '!' && c->msgs[c->n - 1].state == '>');

    // the longest text, all of it escaped
    memset(line, '\\', CHAT_TEXT);
    line[CHAT_TEXT] = 0;
    assert(chat_add(c, '<', 5, line));
    chats_clear();
    c = chat_get(NULL, 2, "long");
    assert(!strcmp(c->msgs[c->n - 1].text, line));
    chats_clear();

    wraps("", 10, "");
    wraps("one two three", 8, "one two |three");
    wraps("one two", 7, "one two");
    wraps("one two three", 7, "one two|three");
    wraps("one two ", 7, "one two");
    wraps("a\n\nb", 8, "a||b");
    wraps("abcdefghij", 4, "abcd|efgh|ij");
    wraps("\xc5\xa1\xc4\x91\xc4\x8d\xc4\x87 \xd0\xb6\xd0\xb6", 4, "\xc5\xa1\xc4\x91\xc4\x8d\xc4\x87|\xd0\xb6\xd0\xb6"); // letters, not bytes
    wraps("ok \xf0\x9f\x91\x8d!", 10, "ok \xe2\x96\xa1!"); // the font has no emoji
    wraps("cut \xc5", 10, "cut ?"); // half a letter at the end
    wraps("\xff\x80x", 10, "??x");

    snprintf(line, sizeof line, "rm -r %s", dir);
    assert(!system(line));
}

int main(void) {
    radio_tests();
    chat_tests();
    printf("meshcore ok\n");
    return 0;
}
