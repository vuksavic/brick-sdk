// Checks the radio protocol against a pretend radio, and the saved chats in a temporary folder: make test
#define _GNU_SOURCE
#include <assert.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include "chat.h"
#include "mesh.h" // with keys.h
#include "reply.h"
#include "map.h"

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
    uint8_t f[100] = {5, 1, 20, 22, 1, 2, 3};
    memcpy(f + 36, "\x40\xe2\x01\0\xc0\x1d\xfe\xff\1\1\2\1\xe2\x44\x0d\0\x24\xf4\0\0\10\5", 22);
    strcpy((char *)f + 58, name);
    says(f, 58 + (int)strlen(name));
}

static void contact(const char *name, int type) {
    uint8_t f[148] = {3};
    memcpy(f + 1, KEY, 32);
    f[33] = (uint8_t)type;
    f[35] = 2;
    strcpy((char *)f + 100, name);
    says(f, 148);
}

static void channel(int i, const char *name) {
    uint8_t f[50] = {18, (uint8_t)i};
    strcpy((char *)f + 2, name);
    memset(f + 34, 7, 16);
    says(f, 50);
}

// From plugging in to having nothing left to ask.
static void greet(void) {
    plug_in();
    self("me");
    assert(event() == MESH_SELF && !strcmp(m.name, "me") && m.self[0] == 1 && m.linked && !m.caught_up);
    assert(m.power == 20 && m.power_max == 22 && m.lat == 123456 && m.lon == -123456 && m.acks == 1 && m.share_place == 1);
    assert(m.telemetry == 2 && m.manual == 1 && m.freq == 869602 && m.bw == 62500 && m.sf == 8 && m.cr == 5);
    assert(event() == MESH_NOTHING);
    hears("\26\3", 2);
    uint8_t about[82] = {13, 14, 175, 2}; // version 14, 350 contacts, 2 channels
    strcpy((char *)about + 20, "Heltec V3");
    strcpy((char *)about + 60, "v1.19.0");
    about[80] = 1;
    about[81] = 2;
    says(about, 82);
    assert(event() == MESH_NOTHING && m.version == 14 && !strcmp(m.model, "Heltec V3") && !strcmp(m.firmware, "v1.19.0"));
    assert(m.repeat == 1 && m.path_mode == 2);
    uint8_t clock[5];
    assert(recv(radio, clock, 3, 0) == 3 && clock[1] == 5 && recv(radio, clock, 5, 0) == 5 && clock[0] == 6);
    assert(labs((long)mesh_u32(clock + 1) - (long)time(NULL)) < 5);
    says("\1\6", 2); // its clock is ahead of ours and it refuses: not our problem
    assert(event() == MESH_NOTHING);
    hears("\4\0\0\0\0", 5);
    says("\2\1\0\0\0", 5);
    contact("A\n< 2026-12-20 00:19:47 x", 1); // a name must not add lines to the file of the chat
    assert(event() == MESH_CONTACT && !strcmp(e.name, "A < 2026-12-20 00:19:47 x"));
    contact("Ana", 1);
    says("\4\12\0\0\0", 5);
    assert(event() == MESH_CONTACT && !strcmp(e.name, "Ana") && !memcmp(e.key, KEY, 32) && e.kind == 1);
    assert(!memcmp(e.card, KEY, 32) && e.card[32] == 1 && e.card[34] == 2 && !strcmp((char *)e.card + 99, "Ana"));
    assert(event() == MESH_NOTHING);
    hears("\37\0", 2);
    channel(0, "Public");
    assert(event() == MESH_CHANNEL && e.channel == 0 && !strcmp(e.name, "Public") && e.key[0] == 7 && e.key[15] == 7);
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
    hears("\100", 1);
    uint8_t region[48] = {28, '#', 'n', 'l'};
    says(region, 48);
    assert(event() == MESH_NOTHING && !strcmp(m.region, "#nl"));
    assert(m.adding == -1 && m.gps == -1);
    hears("\73", 1);
    says("\31\3\2", 3); // people, and make room; from direct reach and one repeater away
    assert(event() == MESH_NOTHING && m.adding == 3 && m.add_hops == 2);
    hears("\50", 1);
    says("\25gps:1", 6);
    assert(event() == MESH_NOTHING && m.gps == 1);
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
    assert(e.snr == 40 && e.hops == MESH_ROUTED && !e.author[0] && !e.command);
    assert(event() == MESH_NOTHING);
    hears("\12", 1);
    says("\7\xaa\xbb\xcc\xdd\xee\xff\377\2\1\2\0\0SIGNok", 19); // signed: four more bytes before the text
    assert(event() == MESH_MESSAGE && !strcmp(e.text, "ok") && !memcmp(e.author, "SIGN", 4) && e.snr == MESH_NO_SNR);
    assert(event() == MESH_NOTHING);
    hears("\12", 1);
    says("\21\366\0\0\1\103\0\1\2\0\0Bo: hey", 18); // -2.5 dB, over three repeaters with two bytes each
    assert(event() == MESH_MESSAGE && e.channel == 1 && !strcmp(e.text, "Bo: hey") && e.snr == -10 && e.hops == 3);
    assert(event() == MESH_NOTHING);
    hears("\12", 1);
    says("\20\50\0\0\xaa\xbb\xcc\xdd\xee\xff\0\1\1\2\0\0v1.19", 21); // what a repeater answers to a command
    assert(event() == MESH_MESSAGE && e.command && !e.hops && !strcmp(e.text, "v1.19"));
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
    hears("\66\0", 2); // an earlier run may have left the radio in another region
    says("\0", 1);
    assert(event() == MESH_NOTHING);
    hears("\2\0\0\4\3\2\1\xaa\xbb\xcc\xdd\xee\xff" "yo", 15);
    assert(!mesh_send(&m, KEY, -1, "two", 1, 0));
    says("\6\1\11\10\7\6\350\3\0\0", 10);
    assert(event() == MESH_SENT && e.ack == 0x06070809 && e.timeout == 1000 && e.flood);
    says("\202\11\10\7\6\1\0\0\0", 9);
    assert(event() == MESH_DELIVERED && e.ack == 0x06070809);

    // the second attempt takes the same path, in case only the receipt was lost
    assert(mesh_send(&m, KEY, -1, "yo", 0x01020304, 1) && event() == MESH_NOTHING);
    hears("\2\0\1\4\3\2\1\xaa\xbb\xcc\xdd\xee\xff" "yo", 15);
    says("\1\2", 2);
    assert(event() == MESH_REFUSED);

    // the third forgets the path that did not work
    assert(mesh_send(&m, KEY, -1, "yo", 0x01020304, 2) && event() == MESH_NOTHING);
    f[0] = 13;
    memcpy(f + 1, KEY, 32);
    hears(f, 33);
    says("\0", 1);
    assert(event() == MESH_NOTHING);
    hears("\2\0\2\4\3\2\1\xaa\xbb\xcc\xdd\xee\xff" "yo", 15);
    says("\6\1\1\0\0\0\1\0\0\0", 10);
    assert(event() == MESH_SENT);

    // the fourth also leaves the region, because that may be what keeps the message from arriving
    assert(mesh_send(&m, KEY, -1, "yo", 0x01020304, 3) && event() == MESH_NOTHING);
    hears("\66\1", 2);
    says("\0", 1);
    assert(event() == MESH_NOTHING);
    hears(f, 33);
    says("\0", 1);
    assert(event() == MESH_NOTHING);
    hears("\2\0\3\4\3\2\1\xaa\xbb\xcc\xdd\xee\xff" "yo", 15);
    says("\6\1\1\0\0\0\1\0\0\0", 10);
    assert(event() == MESH_SENT);

    // a command for a repeater
    mesh_region(&m, NULL);
    assert(mesh_tell(&m, KEY, "ver", 0x01020304) && event() == MESH_NOTHING);
    hears("\66\0", 2);
    says("\0", 1);
    assert(event() == MESH_NOTHING);
    hears("\2\1\0\4\3\2\1\xaa\xbb\xcc\xdd\xee\xff" "ver", 16);
    says("\6\1\0\0\0\0\1\0\0\0", 10);
    assert(event() == MESH_SENT && !e.ack);

    // to a channel: taken, and nobody confirms it
    mesh_region(&m, "nl");
    assert(mesh_send(&m, NULL, 1, "all", 0x01020304, 0) && event() == MESH_NOTHING);
    hears("\66\0\xa8\x28\x9f\x73\x66\x5c\x28\x05\x7d\x4f\x38\x15\xa6\x00\x29\x21", 18);
    says("\1\1", 2); // an old radio knows no regions
    assert(event() == MESH_NOTHING);
    hears("\3\0\1\4\3\2\1all", 10);
    says("\0", 1);
    assert(event() == MESH_SENT && !e.ack);
    mesh_region(&m, "*"); // everywhere
    assert(mesh_send(&m, NULL, 1, "all", 0x01020304, 0) && event() == MESH_NOTHING);
    hears("\66\1", 2);
    says("\0", 1);
    assert(event() == MESH_NOTHING);
    hears("\3\0\1\4\3\2\1all", 10);
    says("\0", 1);
    assert(event() == MESH_SENT);

    // any other command, one at a time, with its reply as it is
    assert(mesh_do(&m, "\7\1", 2) && !mesh_do(&m, "\7", 1) && event() == MESH_NOTHING);
    hears("\7\1", 2);
    assert(!mesh_do(&m, "\7", 1));
    says("\1\3", 2);
    assert(event() == MESH_DONE && e.code == 1 && e.len == 2 && e.data[1] == 3);
    assert(mesh_do(&m, "\70\1", 2) && event() == MESH_NOTHING);
    hears("\70\1", 2);
    says("\211\0\0\0", 4); // something else in between
    assert(event() == MESH_PUSH && e.code == 0x89 && e.len == 4);
    says("\30\1\220\377", 4);
    assert(event() == MESH_DONE && e.code == 24 && e.len == 4 && e.data[2] == 0x90);

    // after changing a setting: read them all again
    mesh_again(&m);
    assert(event() == MESH_NOTHING);
    hears("\1\0\0\0\0\0\0\0brick", 13);
    self("new");
    assert(event() == MESH_SELF && !strcmp(m.name, "new"));
    m.todo = 0;

    // the longest message fits a frame
    memset(text, 'x', MESH_TEXT);
    text[MESH_TEXT] = 0;
    assert(mesh_send(&m, KEY, -1, (char *)text, 0, 0) && event() == MESH_NOTHING);
    hears("\66\0", 2); // back in its own region
    says("\0", 1);
    assert(event() == MESH_NOTHING);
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
    m.todo = MESH_ADDING | MESH_VALUES; // a radio that knows neither, or has no GPS
    assert(event() == MESH_NOTHING);
    hears("\73", 1);
    says("\1\1", 2);
    assert(event() == MESH_NOTHING && m.adding == -1);
    hears("\50", 1);
    says("\25xgps:1", 7);
    assert(event() == MESH_NOTHING && m.gps == -1);
    m.todo = MESH_VALUES;
    assert(event() == MESH_NOTHING);
    hears("\50", 1);
    says("\25x:1,gps:0", 10);
    assert(event() == MESH_NOTHING && m.gps == 0);
    close(radio);
    assert(event() == MESH_LOST && m.fd < 0);

    // something else on that port never answers: dropped quietly
    plug_in();
    now += MESH_RETRY_MS;
    assert(event() == MESH_NOTHING && m.fd < 0);
    close(radio);
}

static void is(const uint8_t *got, const char *expected) {
    char s[129] = "";
    hex(got, (int)strlen(expected) / 2, s);
    if (strcmp(s, expected)) fprintf(stderr, "got: %s\nexpected: %s\n", s, expected);
    assert(!strcmp(s, expected));
}

// The expected values are from Python's hashlib and from OpenSSL.
static void key_tests(void) {
    uint8_t out[200], key[16], block[16], raw[200] = {0x15, 0};
    char x[120];
    sha256("abc", 3, out);
    is(out, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    memset(x, 'x', 119);
    sha256(x, 119, out); // the padding needs a block of its own
    is(out, "000b48d4edf0fa7bee3c6236ecd2785baa5db4eeb8bb54341b029e0d9fa5fb0c");
    assert(unhex("000102030405060708090a0b0c0d0e0f", key, 16) && unhex("00112233445566778899AABBCCDDEEFF", block, 16));
    assert(!unhex("0001", key, 16) && !unhex("000102030405060708090a0b0c0d0e0g", out, 16));
    aes128(key, block);
    is(block, "69c4e0d86a7b0430d8cdb78070b4c55a");

    // a public channel's key comes from its name, others have a key of their own
    assert(channel_key("#test", key));
    is(key, "9cd8fcf22a47333b591d96a2b848b73f");
    assert(channel_key("Public", key));
    is(key, "8b3387e9c5cdea6ac9e5edbaa115cd72");
    assert(!channel_key("friends", key));
    region_key("nl", key); // regions have the same kind of key, with or without the #
    is(key, "a8289f73665c28057d4f3815a6002921");
    region_key("#nl", key);
    is(key, "a8289f73665c28057d4f3815a6002921");

    // our message to a channel, heard again from a repeater
    channel_key("Public", key);
    int n = sealed(key, 0x01020304, "me", "hello mesh, all well", out);
    assert(n == 33);
    is(out, "1191138fef6c67d0be58f2ce3f43773754f7b725573f7ffd56c15ca6dfb401d247");
    raw[1] = 2, raw[2] = 0x77, raw[3] = 0x78, raw[4] = out[0]; // two repeaters, then the channel and two bytes of checksum
    memcpy(raw + 7, out + 1, 32);
    assert(passed_on(raw, 39, out, n) == 0x78); // the last one is who we hear
    raw[38] ^= 1;
    assert(passed_on(raw, 39, out, n) < 0); // another message
    raw[38] ^= 1;
    assert(passed_on(raw, 38, out, n) < 0 && passed_on(raw, 1, out, n) < 0 && passed_on(raw, 0, out, n) < 0);
    raw[0] = 0x11; // another kind of packet
    assert(passed_on(raw, 39, out, n) < 0);
    memmove(raw + 5, raw + 1, 38); // in a region: four more bytes before the path
    raw[0] = 0x14;
    assert(passed_on(raw, 43, out, n) == 0x78);
    uint8_t wide[200] = {0x15, 0x41, 0x99, 0x98}; // one repeater named with two bytes
    wide[4] = out[0];
    memcpy(wide + 7, out + 1, 32);
    assert(passed_on(wide, 39, out, n) == 0x99);
    wide[1] = 0xff; // a path longer than the packet
    assert(passed_on(wide, 39, out, n) < 0);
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

    // settings of a chat are lines in its file, the last one counts, also before the first message
    c = chat_get(NULL, 3, "set");
    assert(c->notify == NOTIFY_ALL && !*c->region && !*c->alias);
    assert(chat_set(c, "notify", "2") && chat_set(c, "region", "nl") && chat_set(c, "notify", "1") && chat_set(c, "alias", "my name"));
    assert(chat_add(c, '>', 5, "%notify 0")); // a message is no setting
    chats_clear();
    c = chat_get(NULL, 3, "set");
    assert(c->n == 1 && c->notify == NOTIFY_MENTIONS && !strcmp(c->region, "nl") && !strcmp(c->alias, "my name") && !strcmp(chat_name(c), "my name"));
    assert(chat_set(c, "region", "") && chat_set(c, "alias", "") && chat_set(c, "notify", "9"));
    chats_clear();
    c = chat_get(NULL, 3, "set");
    assert(!*c->region && !strcmp(chat_name(c), "set") && c->notify == NOTIFY_ALL);

    // a repeater passed it on: kept after a restart
    chat_mark(c, &c->msgs[0], '=');
    chats_clear();
    c = chat_get(NULL, 3, "set");
    assert(c->msgs[0].state == '=');

    // the same message twice, because our receipt got lost
    msg *last = chat_push(c, '<', 5, -1);
    last->sent_at = 77;
    strcpy(last->text, "hey");
    assert(chat_repeated(c, 77, "hey") && !chat_repeated(c, 78, "hey") && !chat_repeated(c, 77, "hey!"));
    last->state = '>';
    assert(!chat_repeated(c, 77, "hey")); // that one is ours

    // receipts: each attempt has its own, and a late one counts
    last->acks[0] = 5, last->acks[2] = 6;
    assert(chat_acked(last, 5) && chat_acked(last, 6) && !chat_acked(last, 7) && !chat_acked(last, 0));

    assert(mentions("hi @[me], ok", "me") && !mentions("hi @[mel]", "me") && !mentions("hi me", "me") && !mentions("@[]", ""));
    hide_secrets(strcpy(line, "password hunter2"));
    assert(!strcmp(line, "password ***"));
    hide_secrets(strcpy(line, "set guest.password hi there"));
    assert(!strcmp(line, "set guest.password ***"));
    hide_secrets(strcpy(line, "set prv.key 00ff"));
    assert(!strcmp(line, "set prv.key ***"));
    hide_secrets(strcpy(line, "password now: hunter2")); // what a repeater answers to a new one
    assert(!strcmp(line, "password now: ***"));
    hide_secrets(strcpy(line, "set bridge.secret abc"));
    assert(!strcmp(line, "set bridge.secret ***"));
    hide_secrets(strcpy(line, "get name"));
    assert(!strcmp(line, "get name"));

    // the answer to a question for a password is on screen, but not in the file
    c = chat_get(NULL, 7, "ask");
    assert(!asked_secret(c));
    assert(chat_add(c, '>', 1766189990, "get guest.password") && chat_add(c, '>', 1766189991, "ver"));
    assert(asked_secret(c)); // answers can come late
    assert(chat_add_secret(c, '*', 1766189992, "> hunter2") && !strcmp(c->msgs[c->n - 1].text, "> hunter2"));
    {
        char all[500] = "";
        FILE *f = fopen(c->file, "r");
        assert(f && fread(all, 1, sizeof all - 1, f) && strstr(all, " ***\n") && !strstr(all, "hunter2"));
        fclose(f);
    }
    for (int i = 0; i < 4; i++) assert(chat_add(c, '>', 1766189993 + i, "get name"));
    assert(!asked_secret(c));

    // the longest text, all of it escaped
    c = chat_get(NULL, 2, "long");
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

static void shows(int i, const char *name, const char *value) {
    if (i >= rows_n || strcmp(rows[i].name, name) || strcmp(rows[i].value, value))
        fprintf(stderr, "row %d of %d: %s | %s\nexpected: %s | %s\n", i, rows_n, rows[i].name, rows[i].value, name, value);
    assert(i < rows_n && !strcmp(rows[i].name, name) && !strcmp(rows[i].value, value));
}

static void reply_tests(void) {
    char out[200];
    shared l;
    chats_clear();
    chat *hill = chat_get((const uint8_t *)"\x51hill.", -1, "Hill");
    hill->kind = 2;
    chat *ana = chat_get((const uint8_t *)"\x52" "ana..", -1, "Ana"); // not a repeater, so never on a path
    ana->kind = 1;
    assert(!strcmp(who(0x51), "Hill") && !strcmp(who(0x52), "52"));
    chat_get((const uint8_t *)"\x53" "one..", -1, "One")->kind = 2;
    chat_get((const uint8_t *)"\x53" "two..", -1, "Two")->kind = 2;
    assert(!strcmp(who(0x53), "53")); // it could be either

    // paths: none, direct, over repeaters, with long names of repeaters, and broken
    uint8_t card[MESH_CARD] = {0};
    uint32_t now = 1800000000;
    mesh_put32(card + CARD_HEARD, now - 7200);
    assert(!strcmp(last_heard(card, now), "never")); // added from a link: that time is when it was added
    mesh_put32(card + CARD_ADVERT, 1720000000); // its own clock is wrong, ours counts
    assert(!strcmp(last_heard(card, now), "2 h ago"));
    mesh_put32(card + CARD_HEARD, 1715770351 + 90000); // our radio had lost the time
    assert(!strcmp(last_heard(card, now), "before the radio knew the time"));
    memset(card, 0, sizeof card);
    card[CARD_HOPS] = 0xff;
    assert(!strcmp(path_text(card + CARD_HOPS, 65, out), "not known yet"));
    card[CARD_HOPS] = 0;
    assert(!strcmp(path_text(card + CARD_HOPS, 65, out), "direct"));
    memcpy(card + CARD_HOPS, "\2\x51\x99", 3);
    assert(!strcmp(path_text(card + CARD_HOPS, 65, out), "Hill, 99"));
    memcpy(card + CARD_HOPS, "\x42\x51\1\x99\2", 5);
    assert(!strcmp(path_text(card + CARD_HOPS, 65, out), "Hill, 99"));
    assert(!strcmp(path_text(card + CARD_HOPS, 3, out), "not known yet"));

    // the way to trace a path: there and back, for a repeater with itself at the far end
    uint8_t way[130];
    memcpy(card, "\x77", 1);
    memcpy(card + CARD_HOPS, "\2\x51\x99", 3);
    card[CARD_KIND] = 1;
    assert(trace_path(card, way) == 3 && !memcmp(way, "\x51\x99\x51", 3));
    card[CARD_KIND] = 2;
    assert(trace_path(card, way) == 5 && !memcmp(way, "\x51\x99\x77\x99\x51", 5));
    card[CARD_HOPS] = 0;
    assert(trace_path(card, way) == 1 && way[0] == 0x77);
    card[CARD_KIND] = 1;
    assert(!trace_path(card, way)); // a person passes nothing on
    card[CARD_HOPS] = 0xff;
    assert(!trace_path(card, way));

    rows_n = 0;
    trace_rows((const uint8_t *)"\x89\0\2\0tag.auth\x51\x99\50\366\24", 17);
    assert(rows_n == 3);
    shows(0, "Hill", "10.0 dB");
    shows(1, "99", "-2.5 dB");
    shows(2, "Back here", "5.0 dB");
    rows_n = 0;
    trace_rows((const uint8_t *)"\x89\0\50\0tag.auth\x51", 13); // cut short
    assert(!rows_n);

    rows_n = 0;
    path_rows((const uint8_t *)"\x8d\0" "abcdef\1\x51\2\x99\x51", 13);
    shows(0, "There", "Hill");
    shows(1, "Back", "99, Hill");

    // what a repeater says about itself
    uint8_t st[60] = {0x87, 0};
    memcpy(st + 8, "\xf8\x0f\0\0\x91\xff\xa6\xff\x10\x27\0\0\x64\0\0\0\x10\x0e\0\0\x80\x51\1\0", 24);
    rows_n = 0;
    status_rows(st, 60);
    shows(0, "Battery", "4.09 V");
    shows(1, "Running for", "1 day");
    shows(2, "Noise", "-111 dBm");
    shows(3, "Last signal", "-90 dBm, 0.0 dB");
    shows(4, "Received", "10000");
    shows(5, "Sent", "100");
    shows(6, "Time spent sending", "1 h");
    rows_n = 0;
    status_rows(st, 20);
    assert(!rows_n);

    // sensors
    rows_n = 0;
    telemetry_rows((const uint8_t *)"\x8b\0" "abcdef\1\x74\1\x9a\1\x67\xff\xf6\2\x68\x65\1\x88\6\xd6\0\3\x1f\0\0\x27\x10\3\x50\0", 33);
    assert(rows_n == 4); // it stops at a kind it does not know
    shows(0, "Battery", "4.10 V");
    shows(1, "Temperature", "-1.0 \xc2\xb0" "C");
    shows(2, "Humidity 2", "50.5 %");
    shows(3, "Position", "44.8000, 20.4544");

    // the radio's own numbers
    rows_n = 0;
    stats_rows((const uint8_t *)"\30\1\x90\xff\xa6\x14\x3c\0\0\0\x78\0\0\0", 14);
    shows(0, "Noise", "-112 dBm");
    rows_n = 0;
    stats_rows((const uint8_t *)"\30\1\x90\xff\x98\x80\0\0\0\0\0\0\0\0", 14); // just switched on
    shows(1, "Last signal", "none yet");

    // whom the radio adds by itself: everyone, or some kinds
    assert(kinds_added(0, 0) == 0x1e && kinds_added(0, 1) == 0x1e && kinds_added(1, 0) == 0 && kinds_added(1, 5) == 4);
    assert(!strcmp(kinds_text(0x1e), "everyone") && !strcmp(kinds_text(0), "nobody") && !strcmp(kinds_text(2), "people"));
    assert(!strcmp(kinds_text(2 | 8), "people, rooms"));

    // what one person may read: without the battery there is no answer at all
    assert(!strcmp(may_read(0), "nothing") && !strcmp(may_read(1), "battery") && !strcmp(may_read(3), "battery, position"));
    assert(!strcmp(may_read(5), "battery, sensors") && !strcmp(may_read(7), "everything") && !strcmp(may_read(6), "nothing"));
    assert(may_read_next(0) == 1 && may_read_next(1) == 3 && may_read_next(3) == 5 && may_read_next(5) == 7 && may_read_next(7) == 0);
    assert(may_read_next(6) == 1);

    // where the radio may pass on messages
    uint8_t may[17] = {26};
    mesh_put32(may + 1, 433000), mesh_put32(may + 5, 433000), mesh_put32(may + 9, 869400), mesh_put32(may + 13, 869650);
    assert(may_repeat(may, 17, 433000, out) && may_repeat(may, 17, 869618, out) && !may_repeat(may, 17, 433001, out));
    assert(!strcmp(out, "433, 869.4-869.65 MHz"));
    assert(!may_repeat(may, 16, 869618, out) && !strcmp(out, "433 MHz")); // cut short
    assert(!may_repeat(may, 1, 433000, out) && !*out);

    // what it answers to a command
    rows_n = 0;
    said_rows("> off");
    shows(0, "", "> off");
    rows_n = 0;
    said_rows("one two three four five six seven eight nine ten eleven twelve\nthirteen");
    assert(rows_n == 3);
    shows(0, "", "one two three four five six seven eight nine ten eleven ");
    shows(1, "", "twelve");
    shows(2, "", "thirteen");
    rows_n = 0;
    said_rows("");
    shows(0, "It said nothing", "");

    assert(!strcmp(distance(44800000, 20450000, 44800000, 20463000, out), "1.0 km E"));
    assert(!strcmp(distance(44800000, 20450000, 44801000, 20450000, out), "110 m N"));
    assert(!strcmp(distance(44800000, 20450000, 48200000, 16370000, out), "490 km NW"));
    assert(!strcmp(distance(0, 0, 48200000, 16370000, out), "")); // no position set
    assert(!strcmp(span(5, out), "5 s") && !strcmp(span(125, out), "2 min") && !strcmp(span(3 * 86400, out), "3 days") && !strcmp(span(7200, out), "2 h"));

    // packets on air
    assert(!strcmp(packet_text((const uint8_t *)"\x88\x1e\xa6\x15\2\x51\x99\x11....", 12, out), "channel text, 2 hops, 7.5 dB"));
    assert(!strcmp(packet_text((const uint8_t *)"\x88\xe2\xa6\x10" "abcd\0....", 13, out), "announcement, 0 hops, -7.5 dB"));
    assert(!strcmp(packet_text((const uint8_t *)"\x88\0\0\x0e\2\x51\x99...", 10, out), "receipt, by path, 0.0 dB"));
    assert(!strcmp(packet_text((const uint8_t *)"\x88\0\0", 3, out), ""));

    // links, as MeshCore's own apps share them
    assert(link_read("join meshcore://channel/add?name=My%20Mesh+2&secret=8b3387e9c5cdea6ac9e5edbaa115cd72 now", &l));
    assert(!l.person && !strcmp(l.name, "My Mesh 2") && l.key[0] == 0x8b && l.key[15] == 0x72);
    assert(link_read("meshcore://contact/add?name=Bo&public_key=9cd8fcf22a47333b591d96a2b848b73f457b1bb1a3ea2453a885f9e5787765b1&type=3", &l));
    assert(l.person && l.kind == 3 && !strcmp(l.name, "Bo") && l.key[31] == 0xb1);
    assert(!link_read("meshcore://channel/add?name=x&secret=8b33", &l) && !link_read("meshcore://channel/add?secret=8b3387e9c5cdea6ac9e5edbaa115cd72", &l));
    assert(!link_read("hello", &l) && !link_read("meshcore://contact/add?name=Bo", &l) && !link_read("meshcore://", &l));
    unhex("8b3387e9c5cdea6ac9e5edbaa115cd72", way, 16);
    assert(!strcmp(channel_link("a b&#\xc5\xa1", way, out), "meshcore://channel/add?name=a%20b%26%23%C5%A1&secret=8b3387e9c5cdea6ac9e5edbaa115cd72"));
    assert(link_read(out, &l) && !strcmp(l.name, "a b&#\xc5\xa1"));
    chats_clear();
}

// ---- the map

// A contact for the map. `key` is the start of its public key.
static chat *node(const char *key, int kind, const char *name, int lat, int lon) {
    uint8_t k[32] = {0};
    unhex(key, k, (int)strlen(key) / 2);
    chat *c = chat_get(k, -1, name);
    memcpy(c->key, k, 32);
    memset(c->card, 0, sizeof c->card);
    c->known = 1, c->kind = kind;
    c->card[CARD_HOPS] = 0xff;
    mesh_put32(c->card + CARD_LAT, (uint32_t)lat);
    mesh_put32(c->card + CARD_LON, (uint32_t)lon);
    return c;
}

static int apart(map_box a, map_box b) { return a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y; }

static void map_tests(void) {
    // pixels and back; a step east is as long as a step north
    map_look l = {47600000, -122330000, 32};
    int x, y, lat, lon;
    map_xy(&l, l.lat, l.lon, &x, &y);
    assert(x == MAP_W / 2 && y == MAP_H / 2);
    map_xy(&l, l.lat + 89928, l.lon, &x, &y); // 10 km north
    assert(x == MAP_W / 2 && y == MAP_H / 2 - 160);
    map_xy(&l, l.lat, l.lon + 133363, &x, &y); // 10 km east
    assert(abs(x - MAP_W / 2 - 160) <= 1 && y == MAP_H / 2);
    map_back(&l, x, y, &lat, &lon);
    assert(abs(lat - l.lat) < 300 && abs(lon - l.lon - 133363) < 900);
    map_look fiji = {-17000000, 179900000, 64};
    map_xy(&fiji, -17000000, -179900000, &x, &y); // just across the date line
    assert(x > MAP_W / 2 && x < MAP_W);
    map_xy(&l, -89000000, 57000000, &x, &y); // the other side of the world does not overflow
    assert(y > MAP_H);

    // zoom and moving stay within limits
    for (int i = 0; i < 20; i++) map_zoom(&l, 1);
    assert(l.km == MAP_WIDEST);
    for (int i = 0; i < 20; i++) map_zoom(&l, -1);
    assert(l.km == MAP_NEAREST);
    l.km = MAP_WIDEST;
    for (int i = 0; i < 50; i++) map_move(&l, 400, -400);
    assert(l.lat == 85000000 && l.lon >= -180000000 && l.lon < 180000000);

    // the file: good lines, and all kinds of broken ones
    char dir[] = "/tmp/meshmapXXXXXX";
    assert(mkdtemp(dir) && !chdir(dir));
    FILE *f = fopen("map.txt", "w");
    fputs("# a comment\na 47.5,-122.5 47.7,-122.1\na -45.1,170 -45,170.1\nw 47.60000,-122.30000 47.61000,-122.31000 47.62,-122.3\r\nr 47.6,-122.3\nr 47.6,-122.3 91,0\n"
          "r 47.6,-122.3 nan,0\nx 1,2 3,4\nt 47.6,-122.33 Town  of Many\nt 47.6,-122.33\nw 1,2 3\nT 1,2 \377\nB 1,2 3,4", f);
    for (int i = 0; i < 9000; i++) fputc(' ', f);
    fputs("\n\n", f);
    fclose(f);
    assert(map_read("map.txt") == 6);
    assert(map_lines_n == 2 && map_towns_n == 2 && map_points_n == 5);
    assert(map_lines[0].kind == 'w' && map_lines[0].n == 3 && map_lines[1].kind == 'B' && map_points[map_lines[1].first + 1].lon == 4000000);
    assert(map_lines[0].south == 47600000 && map_lines[0].north == 47620000 && map_lines[0].west == -122310000 && map_lines[0].east == -122300000);
    assert(!strcmp(map_towns[0].name, "Town  of Many") && map_towns[0].lat == 47600000);
    assert(map_fine(47600000, -122300000) && !map_fine(47800000, -122300000) && map_fine(-45050000, 170050000) && !map_fine(0, 0) && map_areas_n == 2);
    assert(!map_fine(90000000, 180000000) && !map_fine(-90000000, -180000000));
    assert(map_read("map.txt") == 6 && map_lines_n == 2); // again: not twice

    // a city: there when close, gone when far
    assert(!mkdir("cities", 0700) && (f = fopen("cities/one.txt", "w")));
    fputs("# a comment\na 47.5,-122.4 47.7,-122.2\ns 47.6,-122.3 47.61,-122.31\nt 47.6,-122.3 Hill\n", f);
    fclose(f);
    assert((f = fopen("cities/broken.txt", "w")) && fputs("a 1,2 3,4\n", f) >= 0 && !fclose(f));
    map_find_cities("cities");
    assert(map_cities_n == 1);
    map_look at = {47600000, -122300000, 32};
    map_city_step(&at);
    assert(map_city_in == -1 && map_lines_n == 2);
    at.km = 16, map_city_step(&at), map_city_step(&at);
    assert(map_city_in == 0 && map_lines_n == 3 && map_lines[2].kind == 's' && map_towns_n == 3 && map_areas_n == 2);
    assert(map_in_city(47600000, -122300000) && !map_in_city(47600000, -122100000));
    at.km = 32, map_city_step(&at);
    assert(map_city_in == 0 && map_lines_n == 3);
    at.km = 64, map_city_step(&at);
    assert(map_city_in == -1 && map_lines_n == 2 && map_towns_n == 2 && map_points_n == 5);
    at = (map_look){0, 0, 2}, map_city_step(&at);
    assert(map_city_in == -1);
    assert(!unlink("cities/one.txt") && !unlink("cities/broken.txt") && !rmdir("cities"));
    map_find_cities("cities");
    assert(!map_cities_n);
    assert(!unlink("map.txt") && !rmdir(dir));
    assert(map_read("none.txt") == -1 && !map_lines_n && !map_towns_n && !map_fine(47600000, -122300000));

    // who has a position
    chats_clear();
    chat *c = node("aa11", 2, "Alpha", 47600000, -122300000);
    assert(map_at(c, &lat, &lon) && lat == 47600000 && lon == -122300000);
    c->known = 0;
    assert(!map_at(c, &lat, &lon)); // removed from the radio
    assert(!map_at(node("b0", 1, "Nowhere", 0, 0), &lat, &lon));
    assert(!map_at(node("b1", 1, "Beyond", 91000000, 0), &lat, &lon) && !map_at(node("b2", 1, "Beyond", 0, -180000001), &lat, &lon));
    assert(!map_at(chat_get(NULL, 0, "Public"), &lat, &lon));

    // the opening view: nine in ten fit
    chats_clear();
    for (int i = 0; i < 19; i++) {
        char key[5];
        sprintf(key, "%02x01", i);
        node(key, 2, "near", 47600000 + 10000 * i, -122300000);
    }
    node("f001", 2, "far", 10000000, 10000000);
    l = map_open_look(0, 0);
    assert(l.km == 32 && abs(l.lat - 47700000) < 20000 && l.lon == -122300000); // 20 km from first to last, and the map is less high than wide
    chats_clear();
    l = map_open_look(0, 0);
    assert(!l.km); // nothing to show
    l = map_open_look(47600000, -122300000);
    assert(l.km == 32 && l.lat == 47600000); // only ourselves
    node("aa", 2, "one", 47600000, -122300000);
    assert(map_open_look(0, 0).km == 32);

    // the nearest to a point, and the next ones
    chats_clear();
    node("01", 2, "a", 47600000, -122300000);
    node("02", 2, "b", 47600000, -122500000);
    node("03", 1, "c", 47600000, -122350000);
    node("04", 1, "nowhere", 0, 0);
    assert(map_nth(47600000, -122310000, 0) == 0 && map_nth(47600000, -122310000, 1) == 2 && map_nth(47600000, -122310000, 2) == 1);
    assert(map_nth(47600000, -122310000, 3) == 0); // around again
    chats_clear();
    assert(map_nth(0, 0, 0) == -1);

    // a repeater by the start of its key
    int alpha = (int)(node("aa1122", 2, "Alpha", 47600000, -122300000) - chats), alpine = (int)(node("aa3344", 2, "Alpine", 47700000, -122300000) - chats);
    int beta = (int)(node("bb5566", 2, "Beta", 47800000, -122300000) - chats);
    node("bb7788", 1, "Person", 47800000, -122300000);
    assert(map_repeater((uint8_t[]){0xaa}, 1) == -1 && map_repeater((uint8_t[]){0xaa, 0x11}, 2) == alpha && map_repeater((uint8_t[]){0xaa, 0x33, 0x44}, 3) == alpine);
    assert(map_repeater((uint8_t[]){0xbb}, 1) == beta && map_repeater((uint8_t[]){0xcc}, 1) == -1);

    // whom a packet came from: the last repeater of a flood, and who announces themselves
    const uint8_t *id, *who_;
    uint8_t flood[] = {5 << 2 | 1, 2, 0xaa, 0xbb, 9, 9}, scoped[] = {5 << 2, 1, 2, 3, 4, 1, 0xbb, 9}, wide[] = {5 << 2 | 1, 0x42, 0xaa, 0x11, 0xaa, 0x33, 9};
    assert(map_packet(flood, sizeof flood, &id, &who_) == 1 && *id == 0xbb && !who_);
    assert(map_packet(scoped, sizeof scoped, &id, &who_) == 1 && *id == 0xbb);
    assert(map_packet(wide, sizeof wide, &id, &who_) == 2 && id[0] == 0xaa && id[1] == 0x33);
    flood[0] = 5 << 2 | 2; // by a known path: the ones still ahead
    assert(map_packet(flood, sizeof flood, &id, &who_) == 0);
    flood[0] = 5 << 2 | 1;
    assert(map_packet(flood, 3, &id, &who_) == 0 && map_packet(flood, 1, &id, &who_) == 0 && map_packet(flood, 0, &id, &who_) == 0);
    wide[1] = 0xc1; // four bytes each: not in use
    assert(map_packet(wide, sizeof wide, &id, &who_) == 0);
    uint8_t advert[2 + 100] = {4 << 2 | 1, 0, 0xbb, 0x55};
    assert(map_packet(advert, sizeof advert, &id, &who_) == 0 && who_ == advert + 2);
    assert(map_packet(advert, 30, &id, &who_) == 0 && !who_);

    // how long ago, in three steps
    uint32_t t = 1798900000;
    c = &chats[beta];
    mesh_put32(c->card + CARD_ADVERT, 1);
    mesh_put32(c->card + CARD_HEARD, t - 60);
    assert(map_age(c, t) == 0);
    mesh_put32(c->card + CARD_HEARD, t - 7200);
    assert(map_age(c, t) == 1);
    mesh_put32(c->card + CARD_HEARD, t - 90000);
    assert(map_age(c, t) == 2);
    c->heard = t - 5; // a packet came through it
    assert(map_age(c, t) == 0);
    c->heard = 0;
    mesh_put32(c->card + CARD_HEARD, 1715770351); // the radio did not know the time
    assert(map_age(c, t) == 2);

    // the path to a contact: solid where both ends are known, dashed across the others
    map_leg legs[66];
    c = node("dd", 1, "Dora", 47900000, -122300000);
    assert(map_path(c, 47500000, -122300000, legs) == 0); // none known
    c->card[CARD_HOPS] = 0;
    assert(map_path(c, 47500000, -122300000, legs) == 1 && !legs[0].dashed && legs[0].lat == 47500000 && legs[0].to_lat == 47900000);
    assert(map_path(c, 0, 0, legs) == 0); // we don't know where we are
    memcpy(c->card + CARD_HOPS, "\x43\xaa\x11\xaa\x00\xbb\x55", 7);
    assert(map_path(c, 47500000, -122300000, legs) == 3);
    assert(!legs[0].dashed && legs[0].to_lat == 47600000 && legs[1].dashed && legs[1].to_lat == 47800000 && !legs[2].dashed && legs[2].to_lat == 47900000);
    assert(map_path(c, 0, 0, legs) == 2 && legs[0].lat == 47600000);
    c->card[CARD_HOPS] = 0x7f; // longer than its 64 bytes
    assert(map_path(c, 47500000, -122300000, legs) == 0);

    // labels: never over each other or a mark, never off the map, fewer lines when it gets crowded
    static map_box taken[MAP_TAKEN], put[200];
    int n = 0, many = 0, full = 0, name = 0, none = 0;
    srand(1);
    for (int i = 0; i < 60; i++) map_take(taken, &n, (map_box){rand() % MAP_W - 4, rand() % MAP_H - 4, 9, 9});
    map_box marks[60];
    memcpy(marks, taken, sizeof marks);
    for (int i = 0; i < 60; i++) {
        map_box b;
        int lines = map_place(taken, &n, marks[i].x + 4, marks[i].y + 4, 70, 50, 36, 12, &b);
        full += lines == 2, name += lines == 1, none += !lines;
        if (!lines) continue;
        assert(b.w == (lines == 2 ? 70 : 50) && b.h == (lines == 2 ? 36 : 12));
        assert(b.x >= 0 && b.y >= 0 && b.x + b.w <= MAP_W && b.y + b.h <= MAP_H);
        for (int j = 0; j < 60; j++) assert(apart(b, marks[j]));
        for (int j = 0; j < many; j++) assert(apart(b, put[j]));
        put[many++] = b;
    }
    assert(full > 5 && name > 5 && none);
    n = MAP_TAKEN;
    map_take(taken, &n, (map_box){0, 0, 1, 1}); // full: no room, no harm
    assert(n == MAP_TAKEN);

    // the scale bar
    int metres;
    assert(map_scale(512, &metres) == 100 && metres == 100000 && map_scale(2, &metres) == 128 && metres == 500);
    assert(map_scale(32, &metres) == 80 && metres == 5000 && map_scale(1024, &metres) == 100 && metres == 200000);
    chats_clear();
}

int main(void) {
    key_tests();
    radio_tests();
    chat_tests();
    reply_tests();
    map_tests();
    printf("meshcore ok\n");
    return 0;
}
