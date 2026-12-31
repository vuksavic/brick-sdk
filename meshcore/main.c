// MeshCore messages on the TrimUI Brick, through a companion radio on the USB port.
// mesh.h talks to the radio, chat.h keeps the messages. Typing is D9 (../d9).
#include "chat.h"
#include "mesh.h"
#define D9_MAX MESH_TEXT
#include "../d9/sdl/leds.h"
#include "../d9/sdl/screen.h"
#include <sys/stat.h>

#define ROWS 12       // chats on screen
#define COLS 36       // letters in a line of a message
#define LOOK_MS 1000  // look for a radio this often
#define CHECK_MS 250  // look for messages that got no reply this often

static mesh radio;
static d9 s;                // the message being typed
static int open_chat = -1;  // the chat on screen, or picked in the list: an index into chats, -1 for the top one
static int draft = -1;      // the chat that `s` is for
static int sending = -1;    // the chat with a message the radio has not taken yet
static int scroll;          // how far above the newest message we are
static enum { LIST, READ, WRITE } view;
static char problem[80];    // shown until the next press
static bell led;            // flashes when a message comes in
static int rang, lights = BELL_ALL, brightness = 2; // indexes into BELLS and BRIGHTNESS

static void say(const char *what, const char *why) {
    snprintf(problem, sizeof problem, "%s%.50s", what, why);
    printf("%s\n", problem);
}

// Goes on to the next value of the setting, and flashes to show it.
static void leds_next(int *setting, int count) {
    *setting = (*setting + 1) % count;
    snprintf(problem, sizeof problem, "LEDs for a new message: %s, %s", BELLS[lights], BRIGHTNESS[brightness].name);
    bell_end(&led, LED);
    rang = 1;
    FILE *f = fopen("leds.txt", "w");
    if (f) fprintf(f, "%d %d\n", lights, brightness);
    if (!f || fclose(f)) say("The LED setting was not saved: ", strerror(errno));
}

static void leds_load(void) {
    int l, b;
    FILE *f = fopen("leds.txt", "r");
    if (f && fscanf(f, "%d %d", &l, &b) == 2 && l >= 0 && l < COUNT(BELLS) && b >= 0 && b < COUNT(BRIGHTNESS)) lights = l, brightness = b;
    if (f) fclose(f);
}

static int ours(const msg *m) { return m->state != '*' && m->state != '<'; }

// ---- the list

static time_t newest(const chat *c) { return c->n ? c->msgs[c->n - 1].when : 0; }

static int newest_first(const void *a, const void *b) {
    const chat *x = &chats[*(const int *)a], *y = &chats[*(const int *)b];
    if (newest(x) != newest(y)) return newest(x) < newest(y) ? 1 : -1;
    if ((x->channel < 0) != (y->channel < 0)) return x->channel < 0 ? 1 : -1; // channels before people
    return x < y ? -1 : 1;
}

// Sorts the chats to show into *order. Returns how many, and the row of the picked one.
static int list_chats(int **order, int *row) {
    static int *list;
    int n = 0;
    int *more = realloc(list, (size_t)(chats_n + 1) * sizeof *list);
    if (!more) abort();
    *order = list = more;
    for (int i = 0; i < chats_n; i++) // a repeater or a room is listed only if it wrote something
        if (*chats[i].name && (chats[i].channel >= 0 || chats[i].kind == 1 || chats[i].n)) list[n++] = i;
    qsort(list, (size_t)n, sizeof *list, newest_first);
    *row = 0;
    for (int i = 0; i < n; i++)
        if (list[i] == open_chat) *row = i;
    return n;
}

static void draw_list(void) {
    char line[CHAT_LINE];
    int *order, row, n = list_chats(&order, &row);
    text(big, WHITE, 0, 16, 10, "MeshCore");
    int tenths = (radio.battery + 50) / 100;
    if (radio.linked) snprintf(line, sizeof line, tenths ? "%s  %d.%d V" : "%s", radio.name, tenths / 10, tenths % 10);
    text_right(small, GREY, 496, 12, radio.linked ? line : "no radio");
    int top = row - ROWS / 2;
    if (top > n - ROWS) top = n - ROWS;
    if (top < 0) top = 0;
    for (int i = top; i < n && i < top + ROWS; i++) {
        const chat *c = &chats[order[i]];
        int y = 36 + 27 * (i - top), x = 24;
        box(16, y, 480, 25, i == row ? PICKED : PANEL);
        if (c->channel >= 0) text(big, WHITE, 0, x, y + 2, "#"), x += 14;
        chat_wrap(c->name, 16, line);
        text(big, WHITE, 0, x, y + 2, line);
        if (c->n) {
            const msg *m = &c->msgs[c->n - 1];
            char last[CHAT_TEXT + 5];
            snprintf(last, sizeof last, "%s%s", ours(m) ? "me: " : "", m->text);
            chat_wrap(last, 33, line);
            text(small, i == row ? WHITE : GREY, 0, 196, y + 4, line);
        }
        if (c->fresh) {
            snprintf(line, sizeof line, "%d new", c->fresh);
            text_right(big, WHITE, 490, y + 2, line);
        }
    }
    if (!n) text(small, GREY, 1, 256, 180, radio.linked ? "Reading the contacts" : "Plug the radio into the free USB port");
    text(small, *problem ? WHITE : GREY, 0, 16, 364, *problem ? problem : n ? "A: open  Y: LEDs  X: LED brightness  Menu: quit" : "Y: LEDs  X: LED brightness  Menu: quit");
}

// ---- a chat

static int height(const msg *m) {
    char line[CHAT_LINE];
    int h = 12;
    for (const char *p = m->text; p; h += 20) p = chat_wrap(p, COLS, line);
    return h;
}

// The messages that end `scroll` above the newest one, between `top` and `bottom`.
static void draw_messages(const chat *c, int top, int bottom) {
    char line[CHAT_LINE], note[40], today[16];
    time_t now = time(NULL);
    SDL_Rect clip = {0, top * 2, 1024, (bottom - top) * 2};
    int y = bottom + scroll;
    if (!c->n) text(small, GREY, 1, 256, (top + bottom) / 2, "No messages yet");
    strftime(today, sizeof today, "%d %b", localtime(&now));
    SDL_RenderSetClipRect(ren, &clip);
    for (int i = c->n - 1; i >= 0 && y > top; i--) {
        const msg *m = &c->msgs[i];
        int h = height(m), w = 0, x = 16;
        y -= h;
        if (y >= bottom) continue;
        for (const char *p = m->text; p;) {
            int this;
            p = chat_wrap(p, COLS, line);
            TTF_SizeUTF8(big, line, &this, NULL);
            if (this > w) w = this;
        }
        w = w / 2 + 16;
        if (ours(m)) x = 496 - w;
        box(x, y, w, h - 4, ours(m) ? KEY : PANEL);
        int at = y + 3;
        for (const char *p = m->text; p; at += 20) {
            p = chat_wrap(p, COLS, line);
            text(big, WHITE, 0, x + 8, at, line);
        }
        strftime(note, sizeof note, "%d %b", localtime(&m->when));
        if (!strcmp(note, today)) strftime(note, sizeof note, "%H:%M", localtime(&m->when));
        if (ours(m))
            strcat(note, m->state == '.' ? " sending" : m->state == '+' ? " delivered" : m->state == '>' ? " sent"
                         : c->channel < 0 ? " no reply" : " not sent");
        if (ours(m)) text_right(small, m->state == '!' ? WHITE : GREY, x - 6, y + 5, note);
        else text(small, GREY, 0, x + w + 6, y + 5, note);
    }
    SDL_RenderSetClipRect(ren, NULL);
}

// Keeps the scroll position inside the chat when its messages are shown `h` high.
static void scroll_by(const chat *c, int by, int h) {
    int max = -h;
    for (int i = 0; i < c->n; i++) max += height(&c->msgs[i]);
    scroll += by;
    if (scroll > max) scroll = max;
    if (scroll < 0) scroll = 0;
}

// Our last message, if it got no reply.
static msg *unanswered(chat *c) {
    for (int i = c->n - 1; i >= 0; i--)
        if (ours(&c->msgs[i])) return c->msgs[i].state == '!' ? &c->msgs[i] : NULL;
    return NULL;
}

static int blank(void) { return !s.text[strspn(s.text, " \n")]; }

// How many more letters fit. The radio puts "name: " before what we send to a channel.
static int left(const chat *c) { return MESH_TEXT - (c->channel < 0 ? 0 : (int)strlen(radio.name) + 2) - s.len; }

static void draw_chat(chat *c) {
    char line[CHAT_LINE];
    if (*problem) {
        text(small, WHITE, 0, 16, 12, problem);
    } else {
        text(big, WHITE, 0, 16, 10, (chat_wrap(c->name, 32, line), line));
        snprintf(line, sizeof line, "%d left  Start: send", left(c));
        if (blank() && unanswered(c)) strcpy(line, "Start: send it again");
        if (view == WRITE) text_right(small, radio.linked && left(c) >= 0 ? GREY : WHITE, 496, 12, radio.linked ? line : "no radio");
    }
    if (view == WRITE) {
        draw_messages(c, 36, 148);
        text_box(&s, 152, 2);
        keypad(&s, 214, 32);
    } else {
        draw_messages(c, 36, 356);
        text(small, GREY, 0, 16, 364, "A: write  D-pad: scroll  Menu: chats");
    }
}

// Start: sends what was typed, or with nothing typed, our last message again if it got no reply.
static void send(chat *c) {
    static time_t last;
    const uint8_t *key = c->channel < 0 ? c->key : NULL;
    if (!radio.linked) {
        say("Not sent: no radio", "");
    } else if (blank()) {
        msg *m = unanswered(c);
        if (!m || !mesh_send(&radio, key, c->channel, m->text, (uint32_t)m->when, m->attempt + 1)) return;
        m->attempt++;
        m->ack = 0;
        chat_mark(c, m, '.');
        sending = open_chat;
    } else if (left(c) < 0) {
        say("Not sent: too long", "");
    } else {
        time_t now = time(NULL);
        if (now <= last) now = last + 1; // the same text in the same second would count as one message
        if (!mesh_send(&radio, key, c->channel, s.text, (uint32_t)now, 0)) return say("Not sent: the radio is busy", "");
        last = now;
        if (!chat_add(c, '.', now, s.text)) say("Sent, but not saved: ", strerror(errno));
        sending = open_chat;
        int multi = s.multi;
        d9_init(&s);
        s.multi = multi;
        scroll = 0;
    }
}

// ---- the radio

// The message that the radio has not taken yet.
static msg *handed_over(void) {
    chat *c = sending < 0 ? NULL : &chats[sending];
    for (int i = c ? c->n - 1 : -1; i >= 0; i--)
        if (c->msgs[i].state == '.' && !c->msgs[i].ack) return &c->msgs[i];
    return NULL;
}

static void received(const mesh_event *e) {
    char name[33];
    const uint8_t *k = e->key;
    time_t now = time(NULL), when = e->when;
    if (radio.caught_up || when > now) when = now; // the sender's clock matters only for what came while we were away
    chat *c = chat_find(e->channel < 0 ? k : NULL, e->channel);
    if (e->channel < 0) snprintf(name, sizeof name, "%02x%02x%02x%02x%02x%02x", k[0], k[1], k[2], k[3], k[4], k[5]);
    else snprintf(name, sizeof name, "channel %d", e->channel);
    if (!c) c = chat_get(e->channel < 0 ? k : NULL, e->channel, name);
    if (!chat_add(c, '*', when, e->text)) say("A message was not saved: ", strerror(errno));
    if (view != LIST && c - chats == open_chat && scroll) scroll += height(&c->msgs[c->n - 1]); // stay where we read
}

static void happened(const mesh_event *e, unsigned now) {
    static uint8_t self[32];
    msg *m;
    chat *c;
    switch (e->type) {
    case MESH_SELF:
        printf("radio: %s\n", radio.name);
        if (memcmp(self, radio.self, 32)) { // another radio has other channels and contacts
            chats_clear();
            open_chat = draft = sending = -1;
            view = LIST;
        }
        memcpy(self, radio.self, 32);
        break;
    case MESH_CONTACT:
        c = chat_get(e->key, -1, *e->name ? e->name : "?");
        memcpy(c->key, e->key, 32);
        c->kind = e->kind;
        break;
    case MESH_CHANNEL:
        c = chat_find(NULL, e->channel);
        if (c ? !strcmp(c->name, e->name) : !*e->name) break;
        if (c && c - chats == open_chat) view = LIST, draft = -1; // what was typed is not for the new channel
        chat_get(NULL, e->channel, e->name);
        break;
    case MESH_MESSAGE:
        received(e);
        rang = 1;
        break;
    case MESH_SENT:
        if ((m = handed_over())) {
            m->ack = e->ack;
            m->due = now + e->timeout;
            if (!e->ack) chat_mark(&chats[sending], m, '>');
        }
        sending = -1;
        break;
    case MESH_LOST: printf("radio lost\n"); // fall through
    case MESH_REFUSED:
        if ((m = handed_over())) chat_mark(&chats[sending], m, '!');
        sending = -1;
        break;
    case MESH_DELIVERED:
        for (int i = 0; i < chats_n; i++)
            for (int j = 0; j < chats[i].n; j++)
                if (chats[i].msgs[j].ack == e->ack && e->ack) chat_mark(&chats[i], &chats[i].msgs[j], '+');
        break;
    }
}

// Gives up on messages whose reply is late. If it still comes, they count as delivered. Returns 1 for a change.
static int give_up(unsigned now) {
    int changed = 0;
    for (int i = 0; i < chats_n; i++)
        for (int j = 0; j < chats[i].n; j++) {
            msg *m = &chats[i].msgs[j];
            if (m->state != '.' || !m->ack || (int)(now - m->due) < 0) continue;
            chat_mark(&chats[i], m, '!');
            changed = 1;
        }
    return changed;
}

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : "MeshCore", *port = argc > 2 ? argv[2] : NULL;
    if (!screen_open("MeshCore")) return 1;
    mkdir(dir, 0777);
    if (chdir(dir)) {
        printf("%s: %s\n", dir, strerror(errno));
        return 1;
    }
    leds_load();
    mesh_start(&radio, -1);
    d9_init(&s);
    s.multi = 1;

    static d9 drawn;                 // the typing state on screen
    int redraw = 1, go = GO_ON, next = 0, battery = 0;
    unsigned held = 0, before = ~0u; // buttons still down from launching the app are not presses
    unsigned looked = 0, checked = 0;
    unsigned moved = 0, wait = 0;    // last step of a held D-pad, and how long until the next

    while (go != QUIT) {
        unsigned now = SDL_GetTicks();
        if (radio.fd < 0 && (!looked || now - looked >= LOOK_MS)) {
            char usb[20];
            snprintf(usb, sizeof usb, "/dev/ttyUSB%d", next++ % 4);
            mesh_start(&radio, mesh_open(port ? port : usb));
            looked = now | 1;
        }
        for (mesh_event e; mesh_poll(&radio, &e, now); redraw = 1) happened(&e, now);
        bell_step(&led, LED, lights, BRIGHTNESS[brightness].value, rang, now);
        rang = 0;
        if (now - checked >= CHECK_MS) {
            redraw |= give_up(now);
            checked = now;
        }

        start_tapped = 0;
        go = read_buttons(&held, view == WRITE ? &s : NULL);
        now = SDL_GetTicks();
        unsigned pressed = held & ~before;
        before = held;
        if ((pressed || go) && *problem) *problem = 0, redraw = 1;
        int move = !!(held & D9_D) - !!(held & D9_U);
        int step = move && view != WRITE && (pressed & (D9_U | D9_D) || now - moved >= wait);
        if (step) {
            wait = pressed ? D9_HOLD_MS : view == LIST ? 2 * D9_REPEAT_MS : D9_REPEAT_MS;
            moved = now;
            redraw = 1;
        }
        if (view == WRITE) {
            d9_step(&s, held, now);
            if (start_tapped) send(&chats[open_chat]), redraw = 1;
        } else if (view == READ) {
            if (step) scroll_by(&chats[open_chat], -30 * move, 320);
            if (pressed & D9_A) {
                if (draft != open_chat) {
                    int multi = s.multi;
                    d9_init(&s);
                    s.multi = multi;
                }
                s.held = ~0u; // this press does not type
                draft = open_chat;
                view = WRITE;
                scroll = 0;
                redraw = 1;
            }
        } else {
            int *order, row, n = list_chats(&order, &row);
            if (pressed & D9_Y) leds_next(&lights, COUNT(BELLS)), redraw = 1;
            if (pressed & D9_X) leds_next(&brightness, COUNT(BRIGHTNESS)), redraw = 1;
            if (step && row + move >= 0 && row + move < n) open_chat = order[row + move];
            if (n && (pressed & D9_A)) {
                open_chat = order[row];
                view = READ;
                scroll = 0;
                redraw = 1;
            }
        }
        if (go == MENU) {
            redraw = 1;
            if (view == LIST) go = QUIT;
            else view = view == WRITE ? READ : LIST;
        }

        if (view != LIST && chats[open_chat].fresh) chat_seen(&chats[open_chat]);
        if (battery != radio.battery) battery = radio.battery, redraw = 1;
        if (redraw || (view == WRITE && memcmp(&s, &drawn, sizeof s))) {
            box(0, 0, 512, 384, BACK);
            if (view == LIST) draw_list();
            else draw_chat(&chats[open_chat]);
            SDL_RenderPresent(ren);
            memcpy(&drawn, &s, sizeof s);
            redraw = 0;
        }
        SDL_Delay(16);
    }
    bell_end(&led, LED);
    printf("quit\n");
    if (radio.fd >= 0) close(radio.fd);
    SDL_Quit();
    return 0;
}
