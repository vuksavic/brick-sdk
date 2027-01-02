// MeshCore messages on the TrimUI Brick, through a companion radio on the USB port.
// mesh.h talks to the radio, chat.h keeps the messages, reply.h puts the answers of other nodes into words,
// menu.h has the menus, map.h and map_view.h the map. Typing is D9 (../d9).
#ifndef _GNU_SOURCE
#define _GNU_SOURCE // strcasestr
#endif
#include "chat.h"
#include "mesh.h"
#define D9_MAX MESH_TEXT
#include "../d9/sdl/leds.h"
#include "../d9/sdl/screen.h"
#include "reply.h"
#include "map.h"
#include <sys/stat.h>

#define ROWS 12       // chats on screen
#define COLS 36       // letters in a line of a message
#define LOOK_MS 1000  // look for a radio this often
#define CHECK_MS 250  // look for messages that got no reply this often
#define REPEAT_MS 20000 // repeaters pass on a message within this long
#define NOISE_MS 5000 // ask for the noise this often while its page is open

static mesh radio;
static d9 s;                // the message being typed
static int open_chat = -1;  // the chat on screen, or picked in the list: an index into chats, -1 for the top one
static int draft = -1;      // the chat that `s` is for
static int sending = -1;    // the chat with a message the radio has not taken yet
static int scroll;          // how far above the newest message we are
static enum { LIST, READ, WRITE, MENU_VIEW, ASK_VIEW, MAP_VIEW } view;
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

static void send_problem(const chat *c);
static int tell(chat *c, const char *command);
static void start_writing(int c);
static void show_message(const chat *c, int i);
static void show_chat(int c);
static void map_open(int c);
static void map_heard(const mesh_event *e, unsigned now);
#include "menu.h"
#include "map_view.h"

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
    for (int i = 0; i < chats_n; i++) // a repeater or a sensor is listed only if it wrote something
        if (*chats[i].name && (chats[i].channel >= 0 || (chats[i].known && chats[i].kind % 2) || chats[i].n)) list[n++] = i;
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
    int top = top_row(row, n);
    for (int i = top; i < n && i < top + ROWS; i++) {
        const chat *c = &chats[order[i]];
        int y = 36 + 27 * (i - top), x = 24;
        box(16, y, 480, 25, i == row ? PICKED : PANEL);
        if (c->channel >= 0 && *chat_name(c) != '#') text(big, WHITE, 0, x, y + 2, "#"), x += 14;
        chat_wrap(chat_name(c), 16, line);
        text(big, WHITE, 0, x, y + 2, line);
        if (c->n) {
            const msg *m = &c->msgs[c->n - 1];
            char last[CHAT_TEXT + 5];
            snprintf(last, sizeof last, "%s%s", ours(m) ? "me: " : "", m->text);
            chat_wrap(last, 33, line);
            text(small, i == row ? WHITE : GREY, 0, 196, y + 4, line);
        } else if (c->kind > 1) {
            text(small, i == row ? WHITE : GREY, 0, 196, y + 4, kind_name(c->kind));
        }
        if (c->fresh) {
            snprintf(line, sizeof line, "%d new", c->fresh);
            text_right(big, c->notify == NOTIFY_NEVER && i != row ? GREY : WHITE, 490, y + 2, line);
        }
    }
    if (!n) text(small, GREY, 1, 256, 180, radio.linked ? "Reading the contacts" : "Plug the radio into the free USB port");
    text(small, *problem ? WHITE : GREY, 0, 16, 364, *problem ? problem : n ? "A: open  Y: options  X: search  Start: more  Menu: quit" : "Start: more  Menu: quit");
}

// ---- a chat

static int height(const msg *m) {
    char line[CHAT_LINE];
    int h = 12;
    for (const char *p = m->text; p; h += 20) p = chat_wrap(p, COLS, line);
    return h;
}

// What is next to a message: when it came, and how it is doing or how it was received.
static void describe(const chat *c, const msg *m, char note[48]) {
    char today[16];
    time_t now = time(NULL);
    strftime(today, sizeof today, "%d %b", localtime(&now));
    strftime(note, 20, "%d %b", localtime(&m->when));
    if (!strcmp(note, today)) strftime(note, 20, "%H:%M", localtime(&m->when));
    char *to = note + strlen(note);
    int person = c->channel < 0 && c->kind != 2;
    switch (m->state) {
    case '.': sprintf(to, person && m->attempt % MESH_TRIES ? " try %d of %d" : " sending", m->attempt % MESH_TRIES + 1, MESH_TRIES); break;
    case '+': strcpy(to, " delivered"); break;
    case '!': strcpy(to, person ? " not confirmed" : " not sent"); break;
    case '>': strcpy(to, m->quiet ? " not repeated" : " sent"); break;
    case '=': sprintf(to, m->heard_n > 1 ? " repeated by %d" : " repeated", m->heard_n); break;
    default:
        if (m->sent_at && m->hops > 0) to += sprintf(to, " %d hop%s", m->hops, m->hops > 1 ? "s" : "");
        if (m->sent_at && !m->hops) to += sprintf(to, " direct");
        if (m->sent_at && m->snr != MESH_NO_SNR) sprintf(to, " %.0f dB", m->snr / 4.0);
    }
}

// The messages that end `scroll` above the newest one, between `top` and `bottom`.
static void draw_messages(const chat *c, int top, int bottom) {
    char line[CHAT_LINE], note[48];
    SDL_Rect clip = {0, top * 2, 1024, (bottom - top) * 2};
    int y = bottom + scroll;
    if (!c->n) text(small, GREY, 1, 256, (top + bottom) / 2, "No messages yet");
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
        box(x, y, w, h - 4, ours(m) ? KEY : mentions(m->text, radio.name) ? PICKED : PANEL);
        int at = y + 3;
        for (const char *p = m->text; p; at += 20) {
            p = chat_wrap(p, COLS, line);
            text(big, WHITE, 0, x + 8, at, line);
        }
        describe(c, m, note);
        if (ours(m)) text_right(small, m->state == '!' || m->quiet ? WHITE : GREY, x - 6, y + 5, note);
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

// Scrolls to a message.
static void show_message(const chat *c, int i) {
    scroll = 0;
    for (int j = i + 1; j < c->n; j++) scroll += height(&c->msgs[j]);
    scroll_by(c, 0, 320);
}

// Our last message, if it got no receipt, or no repeater passed it on. Commands are not sent twice: what we
// keep of them has no passwords.
static msg *unanswered(chat *c) {
    for (int i = c->n - 1; i >= 0; i--)
        if (ours(&c->msgs[i])) return c->kind != 2 && !c->msgs[i].command && (c->msgs[i].state == '!' || c->msgs[i].quiet) ? &c->msgs[i] : NULL;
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
        text(big, WHITE, 0, 16, 10, (chat_wrap(chat_name(c), 32, line), line));
        snprintf(line, sizeof line, "%d left  Start: send%s", left(c), c->kind == 2 ? " command" : "");
        if (blank() && unanswered(c)) strcpy(line, "Start: send it again");
        if (view == WRITE) text_right(small, radio.linked && left(c) >= 0 ? GREY : WHITE, 496, 12, radio.linked ? line : "no radio");
    }
    if (view == WRITE) {
        draw_messages(c, 36, 148);
        text_box(&s, 152, 2);
        keypad(&s, 214, 32);
    } else {
        draw_messages(c, 36, 356);
        text(small, GREY, 0, 16, 364, c->kind == 2 ? "A: write a command  Y: options  D-pad: scroll  Menu: chats" : "A: write  Y: options  D-pad: scroll  Menu: chats");
    }
}

// Goes to writing in a chat, and keeps what was typed for it before.
static void start_writing(int c) {
    if (draft != c) {
        int multi = s.multi;
        d9_init(&s);
        s.multi = multi;
    }
    s.held = ~0u; // the press that leads here does not type
    draft = open_chat = c;
    depth = -1;
    view = WRITE;
    scroll = 0;
}

// Gives the radio a message of the chat. Returns 0 when it takes none now.
static int hand_over(chat *c, msg *m, const char *what, int attempt) {
    if (m->command) {
        mesh_region(&radio, NULL);
        if (!mesh_tell(&radio, c->key, what, (uint32_t)m->when)) return 0;
    } else {
        if (c->channel >= 0) mesh_region(&radio, *c->region ? c->region : NULL);
        if (!mesh_send(&radio, c->channel < 0 ? c->key : NULL, c->channel, what, (uint32_t)m->when, attempt)) return 0;
    }
    m->attempt = attempt;
    m->handed = 1;
    m->taken = m->quiet = m->heard_n = 0;
    sending = (int)(c - chats);
    return 1;
}

// A new message, or a command for a repeater or a room.
static int send_new(chat *c, const char *what, int command) {
    static time_t last;
    char keep[CHAT_TEXT + 1];
    time_t now = time(NULL);
    if (!radio.linked) return say("Not sent: no radio", ""), 0;
    if (now <= last) now = last + 1; // the same text in the same second would count as one message
    msg try = {.when = now, .command = command};
    if (!hand_over(c, &try, what, 0)) return say("Not sent: the radio is busy", ""), 0;
    last = now;
    snprintf(keep, sizeof keep, "%.160s", what);
    if (command) hide_secrets(keep);
    if (!chat_add(c, command ? '>' : '.', now, keep)) say("Sent, but not saved: ", strerror(errno));
    c->msgs[c->n - 1].handed = 1;
    c->msgs[c->n - 1].command = command;
    return 1;
}

static int tell(chat *c, const char *command) { return send_new(c, command, 1); }

// Start: sends what was typed, or with nothing typed, our last message again if it did not get through.
static void send(chat *c) {
    if (blank()) {
        msg *m = unanswered(c);
        if (!m) return;
        if (!radio.linked) return say("Not sent: no radio", "");
        if (hand_over(c, m, m->text, c->channel < 0 ? m->attempt + 1 : 0)) chat_mark(c, m, '.');
        else say("Not sent: the radio is busy", "");
    } else if (left(c) < 0) {
        say("Not sent: too long", "");
    } else if (send_new(c, s.text, c->kind == 2)) {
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
        if (c->msgs[i].handed) return &c->msgs[i];
    return NULL;
}

// A message came in. Returns 1 when it should flash the LEDs.
static int received(const mesh_event *e) {
    char name[33], all[CHAT_TEXT + 1];
    const uint8_t *k = e->key;
    time_t now = time(NULL), when = e->when;
    if (radio.caught_up || when > now) when = now; // the sender's clock matters only for what came while we were away
    chat *c = chat_find(e->channel < 0 ? k : NULL, e->channel);
    if (e->channel < 0) hex(k, 6, name);
    else snprintf(name, sizeof name, "channel %d", e->channel);
    if (!c) c = chat_get(e->channel < 0 ? k : NULL, e->channel, name);
    snprintf(all, sizeof all, "%s", e->text);
    if (mesh_u32(e->author)) { // in a room: who wrote it
        hex(e->author, 4, name);
        for (int i = 0; i < chats_n; i++)
            if (chats[i].channel < 0 && !memcmp(chats[i].key, e->author, 4)) snprintf(name, sizeof name, "%s", chat_name(&chats[i]));
        snprintf(all, sizeof all, "%.32s: %.160s", name, e->text);
    }
    if (e->command) hide_secrets(all);
    if (chat_repeated(c, e->when, all)) return 0;
    if (!(e->command && asked_secret(c) ? chat_add_secret : chat_add)(c, '*', when, all)) say("A message was not saved: ", strerror(errno));
    msg *m = &c->msgs[c->n - 1];
    m->sent_at = e->when;
    m->snr = e->snr;
    m->hops = e->hops;
    if ((view == READ || view == WRITE) && c - chats == open_chat && scroll) scroll += height(m); // stay where we read
    return c->notify == NOTIFY_ALL || (c->notify == NOTIFY_MENTIONS && mentions(all, radio.name));
}

// A message to a person ran out of tries: says what may be wrong.
static void send_problem(const chat *c) {
    int met = 0;
    char why[80];
    for (int i = 0; i < c->n && !met; i++) met = !ours(&c->msgs[i]) || c->msgs[i].state == '+';
    if (met) snprintf(why, sizeof why, "%.24s: out of reach, or only the receipt got lost", chat_name(c));
    else snprintf(why, sizeof why, "%.20s may not have you yet. Announce yourself: Start", chat_name(c));
    say(why, "");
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
            open_chat = draft = sending = depth = -1;
            heard_n = nearby_n = packets_n = 0;
            map_picked = map_chat = -1;
            look.km = 0;
            view = LIST;
        }
        memcpy(self, radio.self, 32);
        break;
    case MESH_CONTACT:
        c = chat_get(e->key, -1, *e->name ? e->name : "?");
        memcpy(c->key, e->key, 32);
        memcpy(c->card, e->card, MESH_CARD);
        c->known = 1;
        c->kind = e->kind;
        break;
    case MESH_CHANNEL:
        c = chat_find(NULL, e->channel);
        if (c && !strcmp(c->name, e->name)) memcpy(c->secret, e->key, 16);
        if (c ? !strcmp(c->name, e->name) : !*e->name) break;
        if (c && c - chats == open_chat) view = LIST, draft = depth = -1; // what was typed is not for the new channel
        c = chat_get(NULL, e->channel, e->name);
        memcpy(c->secret, e->key, 16);
        break;
    case MESH_MESSAGE:
        rang |= received(e);
        break;
    case MESH_SENT:
        if ((m = handed_over())) {
            m->handed = 0;
            m->taken = 1;
            m->flood = e->flood;
            m->acks[m->attempt % 4] = e->ack;
            m->due = now + e->timeout;
            if (chats[sending].channel >= 0) { // the radio does not tell us about packets that are longer
                uint8_t seal[SEALED];
                int n = sealed(chats[sending].secret, (uint32_t)m->when, radio.name, m->text, seal);
                m->due = n <= 161 ? (now + REPEAT_MS) | 1 : 0;
            }
            if (!e->ack) chat_mark(&chats[sending], m, '>');
        }
        sending = -1;
        break;
    case MESH_LOST:
        printf("radio lost\n");
        if (ordered == LISTEN || ordered == REPLY) row_add("The radio is gone", "");
        ordered = NONE;
        then_n = 0;
        if (waiting.code) waiting.code = 0, row_add("The radio is gone", "");
        // fall through
    case MESH_REFUSED:
        if (e->type == MESH_REFUSED) say("The radio did not take the message", "");
        if ((m = handed_over())) m->handed = 0, chat_mark(&chats[sending], m, '!');
        sending = -1;
        break;
    case MESH_DELIVERED:
        for (int i = 0; i < chats_n; i++)
            for (int j = 0; j < chats[i].n; j++)
                if (chat_acked(&chats[i].msgs[j], e->ack)) chat_mark(&chats[i], &chats[i].msgs[j], '+');
        break;
    case MESH_DONE: carried_out(e, now); break;
    case MESH_PUSH: news(e, now); break;
    }
}

// Sends messages again whose receipt is late, and gives up after the last try. If a receipt still comes, they
// count as delivered. Channels get no receipts: there it notes when no repeater passed the message on, and
// sending again is up to the person, because it costs everyone airtime. Returns 1 for a change.
static int give_up(unsigned now) {
    int changed = 0;
    for (int i = 0; i < chats_n; i++)
        for (int j = 0; j < chats[i].n; j++) {
            msg *m = &chats[i].msgs[j];
            if (m->state == '>' && m->due && !m->quiet && !m->command && chats[i].channel >= 0 && (int)(now - m->due) >= 0) m->quiet = changed = 1;
            if (m->state != '.' || !m->taken || (int)(now - m->due) < 0) continue;
            int more = radio.linked && (m->attempt + 1) % MESH_TRIES;
            if (more && !hand_over(&chats[i], m, m->text, m->attempt + 1)) continue; // busy: at the next check
            if (!more) chat_mark(&chats[i], m, '!');
            if (!more) send_problem(&chats[i]);
            changed = 1;
        }
    return changed;
}

static void draw(void) {
    if (view == LIST) draw_list();
    else if (view == MENU_VIEW) draw_page();
    else if (view == ASK_VIEW) draw_question();
    else if (view == MAP_VIEW) draw_map();
    else draw_chat(&chats[open_chat]);
}

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : "MeshCore", *port = argc > 2 ? argv[2] : NULL;
    if (!screen_open("MeshCore")) return 1;
    map_font = TTF_OpenFont("map.ttf", 12);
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
    unsigned looked = 0, checked = 0, listened = 0;
    unsigned moved = 0, wait = 0;    // last step of a held D-pad, and how long until the next

    while (go != QUIT) {
        unsigned now = SDL_GetTicks(), began = now;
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
            redraw |= give_up(now) | node_late(now);
            checked = now;
        }
        if ((view == MAP_VIEW || (view == MENU_VIEW && pages[depth].page == PACKETS)) && !ordered && (!listened || now - listened >= NOISE_MS)) {
            if (mesh_do(&radio, "\70\1", 2)) ordered = NOISE;
            listened = now | 1;
        }

        start_tapped = 0;
        go = read_buttons(&held, view == WRITE ? &s : view == ASK_VIEW ? &answer : NULL);
        now = SDL_GetTicks();
        unsigned pressed = held & ~before;
        before = held;
        if ((pressed || go) && *problem) *problem = 0, redraw = 1;
        int move = !!(held & D9_D) - !!(held & D9_U);
        int step = move && view != WRITE && view != ASK_VIEW && (pressed & (D9_U | D9_D) || now - moved >= wait);
        if (step) {
            wait = pressed ? D9_HOLD_MS : view != READ ? 2 * D9_REPEAT_MS : D9_REPEAT_MS;
            moved = now;
            redraw = 1;
        }
        int page = (pressed & D9_R ? ROWS - 1 : 0) - (pressed & D9_L ? ROWS - 1 : 0); // left and right: a screen at once
        if (view == ASK_VIEW) {
            d9_step(&answer, held, now);
            if (start_tapped) answered(), redraw = 1;
            if (memcmp(&answer, &drawn, sizeof answer)) redraw = 1;
        } else if (view == MENU_VIEW) {
            if (step || page || (pressed & (D9_A | D9_B | D9_X))) page_step(pressed, (step ? move : 0) + page), redraw = 1;
        } else if (view == MAP_VIEW) {
            redraw |= map_step(held, pressed, now);
        } else if (view == WRITE) {
            d9_step(&s, held, now);
            if (start_tapped) send(&chats[open_chat]), redraw = 1;
        } else if (view == READ) {
            if (step) scroll_by(&chats[open_chat], -30 * move, 320);
            if (pressed & D9_A) start_writing(open_chat), redraw = 1;
            else if (pressed & D9_Y) page_open(OPTIONS), redraw = 1;
        } else {
            int *order, row, n = list_chats(&order, &row), to = row + (step ? move : 0) + page;
            if (n && (step || page)) open_chat = order[to < 0 ? 0 : to >= n ? n - 1 : to], redraw = 1;
            if (n && (pressed & D9_A)) show_chat(order[row]), redraw = 1;
            else if (n && (pressed & D9_Y)) open_chat = order[row], page_open(OPTIONS), redraw = 1;
            else if (pressed & D9_X) do_act(ASK_SEARCH, 0, ""), redraw = 1;
            else if (start_tapped) page_open(MAIN), redraw = 1;
        }
        if (go == MENU) {
            redraw = 1;
            if (view == LIST) go = QUIT;
            else if (view == MENU_VIEW) page_back();
            else if (view == MAP_VIEW) map_close();
            else view = view == WRITE ? READ : view == ASK_VIEW ? ask_from : LIST;
        }

        if ((view == READ || view == WRITE) && chats[open_chat].fresh) chat_seen(&chats[open_chat]);
        if (battery != radio.battery) battery = radio.battery, redraw = 1;
        if (redraw || (view == WRITE && memcmp(&s, &drawn, sizeof s))) {
            box(0, 0, 512, 384, BACK);
            draw();
            SDL_RenderPresent(ren);
            memcpy(&drawn, view == ASK_VIEW ? &answer : &s, sizeof s);
            redraw = 0;
        }
        unsigned took = SDL_GetTicks() - began;
        SDL_Delay(took < 15 ? 16 - took : 1);
    }
    bell_end(&led, LED);
    printf("quit\n");
    if (radio.fd >= 0) close(radio.fd);
    SDL_Quit();
    return 0;
}
