// Talks to a MeshCore companion radio over USB serial. No drawing, no SDL.
// A frame is '<' to the radio or '>' from it, the length in two bytes, low one first, then the payload:
// a code and its fields. One command at a time waits for its reply; codes from 0x80 come unasked.
// The layouts are those of examples/companion_radio/MyMesh.cpp in MeshCore v1.19.
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#define MESH_FRAME 176          // longest payload
#define MESH_TEXT 160           // longest message, in bytes; to a channel, our name and ": " count too
#define MESH_REPLY_MS 5000      // a radio that takes longer to reply is gone
#define MESH_RETRY_MS 1000      // the same for the first command, which a radio that is still starting misses
#define MESH_BATTERY_MS 60000
#define MESH_CLOCK 1797638400   // 2026-12-19: a Brick clock before this is not set

// What to ask the radio, the most urgent first.
enum { MESH_HELLO = 1, MESH_ABOUT = 2, MESH_TIME = 4, MESH_FORGET = 8, MESH_SEND = 16,
       MESH_CONTACTS = 32, MESH_CHANNELS = 64, MESH_SYNC = 128, MESH_BATTERY = 256 };

typedef struct {
    int fd;                 // the serial port, -1 when there is no radio
    int linked;             // it said who it is; the fields down to `battery` are valid
    uint8_t self[32];       // its public key
    char name[40];
    int battery;            // millivolts, 0 until known
    int caught_up;          // the messages that came while nobody was connected are all read

    uint8_t in[MESH_FRAME + 4]; // frame being read, with its three first bytes
    int got;
    unsigned todo;          // MESH_ bits still to ask
    unsigned asked;         // the one waiting for a reply, 0 when none
    unsigned asked_ms, battery_ms;
    int channel, channels;  // the slot to ask about, and how many there are
    uint32_t since;         // newest change in the contacts
    uint8_t to[32];         // who the message below is for
    uint8_t out[MESH_FRAME]; // message waiting to be sent
    int out_len;
} mesh;

enum { MESH_NOTHING, MESH_SELF, MESH_CONTACT, MESH_CHANNEL, MESH_MESSAGE, MESH_SENT, MESH_REFUSED,
       MESH_DELIVERED, MESH_LOST };

typedef struct {
    int type;
    int channel;       // CHANNEL, MESSAGE: the slot, or -1 for a message from a person
    int kind;          // CONTACT: 1 person, 2 repeater, 3 room, 4 sensor
    uint8_t key[32];   // CONTACT: public key; MESSAGE: its first six bytes
    char name[33];     // CONTACT, CHANNEL; an empty slot has no name
    uint32_t when;     // MESSAGE: the sender's clock
    char text[MESH_FRAME + 1]; // MESSAGE: in a channel it starts with "name: "
    uint32_t ack;      // SENT: what DELIVERED will carry, 0 when nobody confirms
    uint32_t timeout;  // SENT: how long delivery should take, in ms
} mesh_event;

static uint32_t mesh_u32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static void mesh_put32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> 8 * i); }

// Opens a serial port for a radio. Returns -1 when that fails.
static int mesh_open(const char *path) {
    int fd = open(path, O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    struct termios t;
    if (fd < 0) return -1;
    if (tcgetattr(fd, &t)) {
        close(fd);
        return -1;
    }
    cfmakeraw(&t);
    cfsetispeed(&t, B115200);
    cfsetospeed(&t, B115200);
    t.c_cflag |= CLOCAL | CREAD;
    t.c_cflag &= ~(tcflag_t)(HUPCL | CRTSCTS); // dropping the modem lines on close would restart an ESP32
    tcsetattr(fd, TCSANOW, &t);
    tcflush(fd, TCIOFLUSH);
    return fd;
}

// Starts over with the radio on `fd`, or with none when it is -1.
static void mesh_start(mesh *m, int fd) {
    memset(m, 0, sizeof *m);
    m->fd = fd;
    m->todo = MESH_HELLO;
}

// Hands over a message: to the person with public key `key`, or to the channel in slot `channel` when `key`
// is NULL. `attempt` is 0 the first time; later ones also forget the path that did not work.
// Returns 0 when there is no radio, or it has not taken the last message yet.
static int mesh_send(mesh *m, const uint8_t *key, int channel, const char *text, uint32_t when, int attempt) {
    size_t len = strlen(text);
    int n = key ? 13 : 7;
    if (!m->linked || ((m->todo | m->asked) & MESH_SEND) || len > MESH_TEXT) return 0;
    m->out[0] = key ? 2 : 3;
    m->out[1] = 0; // plain text
    m->out[2] = (uint8_t)(key ? attempt : channel);
    mesh_put32(m->out + 3, when);
    if (key) {
        memcpy(m->out + 7, key, 6);
        memcpy(m->to, key, 32);
        if (attempt) m->todo |= MESH_FORGET;
    }
    memcpy(m->out + n, text, len);
    m->out_len = n + (int)len;
    m->todo |= MESH_SEND;
    return 1;
}

static int mesh_lost(mesh *m, mesh_event *e) {
    e->type = m->linked ? MESH_LOST : MESH_NOTHING;
    close(m->fd);
    mesh_start(m, -1);
    return e->type;
}

// Sends the command for one MESH_ bit. Returns 0 when the port does not take it.
static int mesh_ask(mesh *m, unsigned what, unsigned now) {
    uint8_t f[3 + MESH_FRAME] = {'<'}, *p = f + 3;
    int n = 1;
    switch (what) {
    case MESH_HELLO: memcpy(p, "\1\0\0\0\0\0\0\0brick", (size_t)(n = 13)); break;
    case MESH_ABOUT: p[0] = 22, p[1] = 3, n = 2; break; // 3: we know the newer message layout
    case MESH_TIME: p[0] = 6, mesh_put32(p + 1, (uint32_t)time(NULL)), n = 5; break; // it refuses to go back
    case MESH_FORGET: p[0] = 13, memcpy(p + 1, m->to, 32), n = 33; break;
    case MESH_SEND: memcpy(p, m->out, (size_t)(n = m->out_len)); break;
    case MESH_CONTACTS: p[0] = 4, mesh_put32(p + 1, m->since ? m->since - 1 : 0), n = 5; break;
    case MESH_CHANNELS: p[0] = 31, p[1] = (uint8_t)m->channel, n = 2; break;
    case MESH_SYNC: p[0] = 10; break;
    case MESH_BATTERY: p[0] = 20, m->battery_ms = now; break;
    }
    f[1] = (uint8_t)n;
    m->todo &= ~what;
    m->asked = what;
    m->asked_ms = now;
    return write(m->fd, f, (size_t)n + 3) == n + 3;
}

// Reads a message into *e. Returns 0 when it is cut short.
static int mesh_message(const uint8_t *f, int n, mesh_event *e) {
    int person = f[0] == 7 || f[0] == 16, at = f[0] >= 16 ? 4 : 1; // the newer layout has three more bytes
    int text = at + (person ? 12 : 7);
    if (n < text) return 0;
    e->channel = person ? -1 : f[at];
    if (person) memcpy(e->key, f + at, 6);
    e->when = mesh_u32(f + text - 4);
    if (f[text - 5] == 2) text += 4; // signed, in a room: who wrote it comes before the text
    if (n < text) return 0;
    strcpy(e->text, (const char *)f + text);
    e->type = MESH_MESSAGE;
    return 1;
}

// Handles the frame in m->in. Returns 1 when that makes an event.
static int mesh_frame(mesh *m, mesh_event *e, unsigned now) {
    uint8_t *f = m->in + 3;
    int n = m->in[1], code = f[0], refused = code == 1;
    f[n] = 0; // ends the names and texts at the end of a frame
    if (code == 0x83) m->todo |= MESH_SYNC;
    if (code == 0x80 || code == 0x8a) m->todo |= MESH_CONTACTS;
    if (code == 0x82 && n >= 5) {
        e->type = MESH_DELIVERED;
        e->ack = mesh_u32(f + 1);
    }
    if (code >= 0x80) return e->type;

    // a code that does not answer the command is left over from before, and ignored
    switch (m->asked) {
    case MESH_HELLO:
        if (code != 5 || n < 58) return 0;
        m->linked = 1;
        memcpy(m->self, f + 4, 32);
        snprintf(m->name, sizeof m->name, "%s", (char *)f + 58);
        m->todo |= MESH_ABOUT | MESH_CONTACTS | MESH_SYNC | MESH_BATTERY | (time(NULL) > MESH_CLOCK ? MESH_TIME : 0);
        e->type = MESH_SELF;
        break;
    case MESH_ABOUT:
        if (code != 13 && !refused) return 0;
        m->channels = n > 3 && !refused ? f[3] : 0;
        if (m->channels) m->todo |= MESH_CHANNELS;
        break;
    case MESH_TIME:
    case MESH_FORGET:
        if (code && !refused) return 0;
        break;
    case MESH_SEND:
        if (code && code != 6 && !refused) return 0;
        e->type = refused ? MESH_REFUSED : MESH_SENT;
        if (code == 6 && n >= 10) {
            e->ack = mesh_u32(f + 2);
            e->timeout = mesh_u32(f + 6);
        }
        break;
    case MESH_CONTACTS:
        if (code == 2 || code == 3) m->asked_ms = now; // more to come
        if (code == 3 && n >= 132) {
            e->type = MESH_CONTACT;
            memcpy(e->key, f + 1, 32);
            e->kind = f[33];
            memcpy(e->name, f + 100, 32);
        }
        if (code == 4 && n >= 5 && mesh_u32(f + 1) > m->since) m->since = mesh_u32(f + 1);
        if (code != 4 && !refused) return e->type;
        break;
    case MESH_CHANNELS:
        if (code != 18 && !refused) return 0;
        if (code == 18 && n >= 34) {
            e->type = MESH_CHANNEL;
            e->channel = f[1];
            memcpy(e->name, f + 2, 32);
        }
        if (++m->channel < m->channels) m->todo |= MESH_CHANNELS;
        break;
    case MESH_SYNC:
        if (code == 7 || code == 8 || code == 16 || code == 17) mesh_message(f, n, e);
        else if (code == 10 || refused) m->caught_up = 1;
        else if (code != 27) return 0; // 27: data in a channel, for other apps
        if (code != 10 && !refused) m->todo |= MESH_SYNC;
        break;
    case MESH_BATTERY:
        if (code != 12 && !refused) return 0;
        if (code == 12 && n >= 3) m->battery = f[1] | f[2] << 8;
        break;
    default: return 0;
    }
    m->asked = 0;
    return e->type;
}

// Call often. Returns 1 with the next thing that happened in *e, or 0 when there is nothing new.
static int mesh_poll(mesh *m, mesh_event *e, unsigned now) {
    memset(e, 0, sizeof *e);
    if (m->fd < 0) return 0;
    for (;;) {
        ssize_t r = read(m->fd, m->in + m->got, 1); // ponytail: a call per byte, at most 12 thousand a second
        if (r < 0 && errno == EINTR) continue;
        if (r < 0 && errno == EAGAIN) break;
        if (r <= 0) return mesh_lost(m, e);
        m->got++;
        int n = m->in[1] | m->in[2] << 8;
        if (m->in[0] != '>' || (m->got == 3 && (!n || n > MESH_FRAME))) m->got = 0; // noise, like the start-up log
        if (m->got <= 3 || m->got < 3 + n) continue;
        m->got = 0;
        if (mesh_frame(m, e, now)) return 1;
    }
    if (m->asked) return now - m->asked_ms >= (m->linked ? MESH_REPLY_MS : MESH_RETRY_MS) ? mesh_lost(m, e) : 0;
    if (m->linked && now - m->battery_ms >= MESH_BATTERY_MS) m->todo |= MESH_BATTERY;
    if (m->todo && !mesh_ask(m, m->todo & -m->todo, now)) return mesh_lost(m, e);
    return 0;
}
