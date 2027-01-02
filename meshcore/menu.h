// The menus of MeshCore on the Brick: pages of rows, a page to type an answer, and what each row does.
// Part of main.c, which has the chats on screen and everything else.
// A page is made again from scratch whenever it is drawn or pressed, so it always shows what is true now.

enum page { MAIN, OPTIONS, RADIO, PRESETS, NODES, QUICK, CALL, FOUND, NEARBY, HEARD, LINKS, COMMANDS, ANSWER, PACKETS, CONFIRM, ADDING };

// What a row does when it is picked. NONE is only there to read.
enum act { NONE, OPEN_PAGE, ANNOUNCE, ASK_SEARCH, ASK_CHANNEL, LOOK_NEARBY, OPEN_MAP, LIGHTS, BRIGHT, // the main menu
           NOTIFY, ASK_REGION, ASK_ALIAS, SAVE_LINK, REMOVE, SHARE, FIND_PATH, FORGET_PATH, TRACE, SENSORS, STATUS, SHOW_MAP, ASK_PASSWORD, FAVOURITE, MAY_READ, // a chat
           ASK_COMMAND, COMMAND, CALL_NAME, QUICK_ONE, ASK_QUICK, OPEN_FOUND, OPEN_NODE, ADD_NEAR, ADD_HEARD, ADD_LINK, ADD_CHAT_LINK,
           ASK_NAME, PRESET, ASK_TUNING, ASK_POWER, ASK_MESH_REGION, ASK_PLACE, MANUAL, SHARE_PLACE, PATH_SIZE, LISTEN, // the radio
           REPEAT, ADD_KIND, ASK_HOPS, TWICE, GPS, ASK_GPS, READERS, ASK_ORDER, RESTART,
           YES, NO,
           ASK_SECRET, SET_RADIO, REFRESH, REFETCH, NOISE, NODE, FLAGS, CARD, RANGES, REPLY }; // not in any row

typedef struct {
    char name[48], value[200];
    enum act act;
    int arg;
} item;

static item items[700]; // more than a radio has contacts
static int items_n;
static struct { enum page page; int picked; } pages[8];
static int depth = -1;          // the page on screen, -1 when there is none
static int menu_from;           // the view under the menus
static int ask_from;            // the view under the question

static d9 answer;               // what is being typed as an answer
static enum act asked;
static char question[64], hint[80];
static char new_channel[33];    // the name of the channel whose key is being asked

static enum act ordered;        // what the radio is doing for us
static char ordered_done[80];   // what to say when it is done
static uint8_t then[5];         // the command after it, for a setting that takes two
static int then_n;
static int flags_mask, flags_new; // what FLAGS changes about a contact

// A question to another node, which answers over the mesh, or not at all.
static struct {
    int code;                   // the news that answers it, 0 when nothing is asked
    uint8_t key[6], command[2 + 32 + 130];
    int n, tries;
    unsigned due;               // 0 until the radio has sent it
    char title[64];
} waiting;

static char wanted[40];         // what we searched for
static char confirm[2][72];     // what YES would do
static enum act confirm_act;
static int confirm_arg;

typedef struct { uint8_t key[32]; int kind, there, here; } neighbour;
static neighbour nearby[24];
static int nearby_n;
static uint8_t heard[24][MESH_CARD]; // people who announced themselves and are not in the contacts
static int heard_n;
static struct { time_t when; char text[64]; } packets[12]; // the newest first
static int packets_n, noise;

static const struct { const char *name; uint32_t khz, hz; uint8_t sf, cr, path; } PRESET_LIST[] = {
    // from https://api.meshcore.nz/api/v1/config on 2027-01-02, without the two that are deprecated; path: bytes per repeater, 0 to leave it
    {"Australia", 915800, 250000, 10, 5, 2}, {"Australia (Narrow)", 916575, 62500, 7, 7, 2}, {"Australia (Mid)", 915075, 125000, 9, 5, 2},
    {"Australia: SA, WA", 923125, 62500, 8, 8, 2}, {"Australia: QLD", 923125, 62500, 8, 5, 2}, {"Brazil", 923125, 62500, 8, 8, 0},
    {"Canada", 910525, 62500, 7, 5, 3}, {"Costa Rica", 910525, 125000, 11, 5, 0}, {"Czech Republic", 869432, 62500, 7, 5, 2},
    {"EU/UK (Narrow)", 869618, 62500, 8, 8, 0}, {"EU 433 (Long range)", 433650, 250000, 11, 5, 0}, {"EU 433 (Narrow)", 433650, 62500, 8, 8, 0},
    {"Hungary", 869618, 62500, 7, 5, 2}, {"Netherlands", 869618, 62500, 7, 5, 0}, {"Netherlands (Limburg)", 869618, 62500, 8, 8, 2},
    {"New Zealand (Narrow)", 917375, 62500, 7, 5, 2}, {"New Zealand (Gisborne)", 917375, 250000, 11, 5, 1}, {"Portugal 433", 433375, 62500, 9, 6, 2},
    {"Portugal 868", 869618, 62500, 7, 6, 2}, {"Slovakia", 869618, 62500, 7, 5, 2}, {"Switzerland", 869618, 62500, 8, 8, 0},
    {"Thailand", 921000, 62500, 7, 5, 0}, {"USA", 910525, 62500, 7, 5, 0}, {"USA: Southern California", 927875, 62500, 7, 5, 3},
    {"Vietnam", 920250, 62500, 8, 5, 0}};

static const char *const COMMAND_LIST[][2] = {
    {"Version", "ver"}, {"Name", "get name"}, {"Clock", "clock"}, {"Set its clock", "clock sync"}, {"Neighbours", "neighbors"},
    {"Radio settings", "get radio"}, {"Power", "get tx"}, {"Does it pass on messages", "get repeat"}, {"Pass on messages", "set repeat on"},
    {"Stop passing on messages", "set repeat off"}, {"Announce itself", "advert"}, {"Clear its counters", "clear stats"}, {"Restart", "reboot"}};

static const char *const READER_NAMES[] = {"nobody", "chosen people", "everyone", "?"};

static const char *const KIND_NAMES[5] = {"", "person", "repeater", "room", "sensor"};
static const char *kind_name(int kind) { return KIND_NAMES[kind > 0 && kind < 5 ? kind : 0]; }

// ---- pages

static item *add(enum act act, int arg, const char *name, const char *format, ...) {
    va_list args;
    item *i = &items[items_n < COUNT(items) ? items_n++ : COUNT(items) - 1];
    i->act = act;
    i->arg = arg;
    snprintf(i->name, sizeof i->name, "%s", name);
    va_start(args, format);
    vsnprintf(i->value, sizeof i->value, format, args);
    va_end(args);
    return i;
}

static void page_open(enum page page) {
    if (depth < 0) menu_from = view == MENU_VIEW ? LIST : view;
    if (depth == COUNT(pages) - 1) depth--;
    pages[++depth].page = page;
    pages[depth].picked = 0;
    view = MENU_VIEW;
}

static void page_back(void) {
    if (pages[depth].page == ANSWER) waiting.code = 0;
    if (--depth < 0) view = menu_from;
}

// Leaves all the menus for the open chat.
static void show_chat(int c) {
    depth = -1;
    open_chat = c;
    scroll = 0;
    view = READ;
}

static void ask(enum act what, const char *title, const char *help, const char *now) {
    int multi = s.multi;
    d9_init(&answer);
    answer.multi = multi;
    for (; *now; now++) answer.shift = 0, d9_add(&answer, *now);
    asked = what;
    snprintf(question, sizeof question, "%s", title);
    snprintf(hint, sizeof hint, "%s", help);
    if (view != ASK_VIEW) ask_from = view;
    view = ASK_VIEW;
}

// Who wrote a message in a channel or a room, or 0.
static int writer(const msg *m, char name[33]) {
    const char *end = strstr(m->text, ": ");
    if (ours(m) || !end || end == m->text || end - m->text > 32) return 0;
    snprintf(name, 33, "%.*s", (int)(end - m->text), m->text);
    return 1;
}

static void fill_options(const chat *c) {
    static const char *const NOTIFY_NAMES[] = {"every message", "when I'm called", "never"};
    char to[200], key[33];
    shared l;
    int lat, lon, group = c->channel >= 0 || c->kind == 3, server = c->kind == 2 || c->kind == 3, n = 0;
    for (int i = c->n - 1; i >= 0 && i > c->n - 20 && n < 5; i--)
        if (!ours(&c->msgs[i]) && link_read(c->msgs[i].text, &l)) {
            snprintf(to, sizeof to, "Add %s", l.name);
            add(ADD_CHAT_LINK, i, to, "%s", l.person ? kind_name(l.kind) : "channel");
            n++;
        }
    if (c->kind != 2) add(OPEN_PAGE, QUICK, "Quick message", "");
    if (group) add(OPEN_PAGE, CALL, "Call someone", "");
    if (c->channel < 0 && !c->known) add(NONE, 0, "Not in the radio's contacts", "");
    if (server && c->known) {
        add(ASK_PASSWORD, 0, "Log in", c->admin < 0 ? "" : c->admin ? "as administrator" : "as a guest");
        add(OPEN_PAGE, COMMANDS, "Commands", "");
        add(STATUS, 0, "How is it doing", "");
    }
    add(NOTIFY, 0, "Flash the LEDs", "%s", NOTIFY_NAMES[c->notify]);
    add(ASK_ALIAS, 0, "My name for it", "%s", c->alias);
    if (c->channel >= 0) {
        add(ASK_REGION, 0, "Stays in the region", "%s", !*c->region ? "as the radio is set" : *c->region == '*' ? "everywhere" : c->region);
        hex(c->secret, 16, key);
        add(NONE, 0, "Key", "%s", key);
        add(SAVE_LINK, 0, "Save its link to links.txt", "");
        add(REMOVE, 0, "Remove this channel", "");
    } else if (c->known) {
        add(SENSORS, 0, "Ask for battery and sensors", "");
        int flags = c->card[CARD_FLAGS], chosen = 0;
        for (int i = 0; i < 6; i += 2) chosen |= (radio.telemetry >> i & 3) == 1;
        add(FAVOURITE, 0, "Favourite", flags & 1 ? "yes" : "no");
        if (c->kind == 1 && chosen) add(MAY_READ, 0, "May read of mine", "%s", may_read(flags >> 1));
        add(NONE, 0, "Last heard", "%s", last_heard(c->card, (uint32_t)time(NULL)));
        distance(radio.lat, radio.lon, number(c->card + CARD_LAT, 4), number(c->card + CARD_LON, 4), to);
        if (*to) add(NONE, 0, "Distance", "%s", to);
        if (map_at(c, &lat, &lon)) add(SHOW_MAP, 0, "Show on the map", "");
        add(NONE, 0, "Path", "%s", path_text(c->card + CARD_HOPS, 65, to));
        add(FIND_PATH, 0, "Find the path", "");
        if (c->card[CARD_HOPS] != 0xff) add(TRACE, 0, "Trace the path", "signal at each step");
        if (c->card[CARD_HOPS] != 0xff) add(FORGET_PATH, 0, "Forget the path", "");
        add(SHARE, 0, "Introduce it to people nearby", "");
        add(REMOVE, 0, "Remove from the contacts", "");
    }
}

static void fill_radio(void) {
    char to[64];
    if (!radio.linked) {
        add(NONE, 0, "No radio", "");
        return;
    }
    add(ASK_NAME, 0, "Name", "%s", radio.name);
    add(OPEN_PAGE, PRESETS, "Frequency", "%.3f MHz, SF%d, %g kHz, CR%d", radio.freq / 1e3, radio.sf, radio.bw / 1e3, radio.cr);
    add(ASK_POWER, 0, "Power", "%d of %d dBm", radio.power, radio.power_max);
    add(ASK_MESH_REGION, 0, "Messages stay in the region", "%s", *radio.region ? radio.region : "everywhere");
    if (radio.version >= 9) add(REPEAT, 0, "Pass on the messages of others", radio.repeat ? "yes" : "no");
    if (radio.adding < 0) add(MANUAL, 0, "Add people who announce themselves", radio.manual & 1 ? "no" : "yes");
    else add(OPEN_PAGE, ADDING, "Add who announces themselves", "%s", kinds_text(kinds_added(radio.manual, radio.adding)));
    add(TWICE, 0, "Send receipts twice", radio.acks ? "yes" : "no");
    if (radio.version >= 10) add(PATH_SIZE, 0, "Bytes per repeater in a path", "%d", radio.path_mode + 1);
    if (radio.lat || radio.lon) snprintf(to, sizeof to, "%.4f, %.4f", radio.lat / 1e6, radio.lon / 1e6);
    else strcpy(to, "not set");
    add(ASK_PLACE, 0, "Position", "%s", to);
    add(SHARE_PLACE, 0, "Announce the position too", radio.share_place ? "yes" : "no");
    if (radio.gps >= 0) add(GPS, 0, "GPS", radio.gps ? "on" : "off");
    if (radio.gps >= 0) add(ASK_GPS, 0, "How often the GPS looks", "");
    add(READERS, 0, "Who may read my battery", "%s", READER_NAMES[radio.telemetry & 3]);
    add(READERS, 2, "Who may read my position", "%s", READER_NAMES[radio.telemetry >> 2 & 3]);
    add(READERS, 4, "Who may read my sensors", "%s", READER_NAMES[radio.telemetry >> 4 & 3]);
    add(LISTEN, 0, "What it hears", "");
    add(NONE, 0, "Battery", "%.2f V", radio.battery / 1e3);
    if (*radio.model) add(NONE, 0, "Model", "%s", radio.model);
    if (*radio.firmware) add(NONE, 0, "Firmware", "%s", radio.firmware);
    if (radio.version >= 14) add(ASK_ORDER, 0, "Command for the radio", "");
    add(RESTART, 0, "Restart the radio", "");
}

static void fill_found(void) {
    for (int i = 0; i < chats_n; i++)
        if (*chats[i].name && (strcasestr(chat_name(&chats[i]), wanted) || strcasestr(chats[i].name, wanted)))
            add(OPEN_FOUND, i << 12, chat_name(&chats[i]), "%s", chats[i].channel < 0 ? kind_name(chats[i].kind) : "channel");
    for (int i = 0; i < chats_n; i++)
        for (int j = chats[i].n - 1; j >= 0; j--)
            if (strcasestr(chats[i].msgs[j].text, wanted)) add(OPEN_FOUND, i << 12 | (j + 1), chat_name(&chats[i]), "%s", chats[i].msgs[j].text);
}

// Calls `each` for the lines of a file. Returns how many there were.
static int lines(const char *file, void (*each)(const char *line, int i)) {
    char line[300];
    int n = 0;
    FILE *f = fopen(file, "r");
    while (f && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (*line) each(line, n++);
    }
    if (f) fclose(f);
    return n;
}

static void fill_link(const char *line, int i) {
    shared l;
    if (link_read(line, &l)) add(ADD_LINK, i, l.name, "%s", l.person ? kind_name(l.kind) : "channel");
}

static void fill_quick(const char *line, int i) { add(QUICK_ONE, i, line, ""); }

static int by_name(const void *a, const void *b) { return strcasecmp(((const item *)a)->name, ((const item *)b)->name); }

// Makes the rows of the page on screen. Returns its title.
static const char *fill(void) {
    static char title[64];
    chat *c = open_chat >= 0 && open_chat < chats_n ? &chats[open_chat] : NULL;
    char name[48], name2[33];
    int nodes = 0;
    items_n = 0;
    switch (pages[depth].page) {
    case MAIN:
        add(ANNOUNCE, 0, "Announce myself nearby", "");
        add(ANNOUNCE, 1, "Announce myself to the whole mesh", "");
        add(ASK_SEARCH, 0, "Search", "");
        add(ASK_CHANNEL, 0, "Add a channel", "");
        if (!access("links.txt", R_OK)) add(OPEN_PAGE, LINKS, "Add from links.txt", "");
        for (int i = 0; i < heard_n; i++) nodes += !chat_find(heard[i], -1) || !chat_find(heard[i], -1)->known;
        if (nodes) add(OPEN_PAGE, HEARD, "Announced, not added", "%d", nodes);
        nodes = 0;
        for (int i = 0; i < chats_n; i++) nodes += chats[i].known && (chats[i].kind == 2 || chats[i].kind == 4);
        add(OPEN_PAGE, NODES, "Repeaters and sensors", "%d", nodes);
        add(OPEN_MAP, 0, "Map", "");
        add(LOOK_NEARBY, 0, "Look for repeaters nearby", "");
        add(OPEN_PAGE, RADIO, "Radio", "%s", radio.linked ? radio.name : "not connected");
        add(OPEN_PAGE, PACKETS, "Packets on air", "");
        add(LIGHTS, 0, "LEDs for a new message", "%s", BELLS[lights]);
        add(BRIGHT, 0, "Brightness of the LEDs", "%s", BRIGHTNESS[brightness].name);
        return "MeshCore";
    case OPTIONS:
        if (c) fill_options(c);
        snprintf(title, sizeof title, "%s", c ? chat_name(c) : "");
        return title;
    case RADIO: fill_radio(); return "Radio";
    case PRESETS:
        for (int i = 0; i < COUNT(PRESET_LIST); i++)
            add(PRESET, i, PRESET_LIST[i].name, "%.3f MHz, SF%d, CR%d", PRESET_LIST[i].khz / 1e3, PRESET_LIST[i].sf, PRESET_LIST[i].cr);
        add(ASK_TUNING, 0, "Other values", "");
        return "Frequency";
    case NODES:
        for (int i = 0; i < chats_n; i++)
            if (chats[i].known && (chats[i].kind == 2 || chats[i].kind == 4)) add(OPEN_NODE, i, chat_name(&chats[i]), "%s", kind_name(chats[i].kind));
        qsort(items, (size_t)items_n, sizeof *items, by_name);
        return "Repeaters and sensors";
    case QUICK:
        lines("quick.txt", fill_quick);
        add(ASK_QUICK, 0, "New quick message", "");
        return "Quick message";
    case CALL:
        for (int i = c ? c->n - 1 : -1; i >= 0 && items_n < 30; i--) {
            int known = !writer(&c->msgs[i], name2);
            for (int j = 0; j < items_n && !known; j++) known = !strcmp(items[j].name, name2);
            if (!known) add(CALL_NAME, 0, name2, "");
        }
        if (!items_n) add(NONE, 0, "Nobody has written here yet", "");
        return "Call someone";
    case FOUND:
        fill_found();
        if (!items_n) add(NONE, 0, "Nothing found", "");
        snprintf(title, sizeof title, "Search: %s", wanted);
        return title;
    case NEARBY:
        for (int i = 0; i < nearby_n; i++) {
            const chat *known = chat_find(nearby[i].key, -1);
            snprintf(name, sizeof name, "%s %02x%02x", kind_name(nearby[i].kind), nearby[i].key[0], nearby[i].key[1]);
            add(ADD_NEAR, i, known && known->known ? chat_name(known) : name, "hears us %.1f dB, we hear it %.1f dB", nearby[i].there / 4.0, nearby[i].here / 4.0);
        }
        if (!items_n) add(NONE, 0, "Nobody has answered yet", "");
        return "Nearby";
    case HEARD:
        for (int i = heard_n - 1; i >= 0; i--) {
            const chat *known = chat_find(heard[i], -1);
            if (!known || !known->known) add(ADD_HEARD, i, (char *)heard[i] + CARD_NAME, "%s", kind_name(heard[i][CARD_KIND]));
        }
        if (!items_n) add(NONE, 0, "Everyone is added", "");
        return "Announced, not added";
    case LINKS:
        lines("links.txt", fill_link);
        if (!items_n) add(NONE, 0, "No meshcore:// links in links.txt", "");
        return "Add from links.txt";
    case COMMANDS:
        for (int i = 0; i < COUNT(COMMAND_LIST); i++) add(COMMAND, i, COMMAND_LIST[i][0], "%s", COMMAND_LIST[i][1]);
        add(ASK_COMMAND, 0, "Other command", "");
        return "Commands";
    case ANSWER:
        for (int i = 0; i < rows_n; i++) add(NONE, 0, rows[i].name, "%s", rows[i].value);
        if (!items_n) add(NONE, 0, "Waiting for an answer", waiting.tries > 1 ? "try %d of 3" : "", waiting.tries);
        return waiting.title;
    case PACKETS:
        for (int i = 0; i < packets_n; i++) {
            strftime(name, sizeof name, "%H:%M:%S", localtime(&packets[i].when));
            add(NONE, 0, name, "%s", packets[i].text);
        }
        if (!items_n) add(NONE, 0, "Nothing heard yet", "");
        if (!noise) return "Packets on air";
        snprintf(title, sizeof title, "Packets on air, noise %d dBm", noise);
        return title;
    case CONFIRM:
        add(NONE, 0, "", "%s", confirm[1]);
        add(NO, 0, "No", "");
        add(YES, 0, "Yes", "");
        return confirm[0];
    case ADDING: {
        static const char *const KINDS[] = {"People", "Repeaters", "Rooms", "Sensors"};
        if (!radio.linked || radio.adding < 0) {
            add(NONE, 0, "No radio", "");
            return "Add who announces themselves";
        }
        for (int i = 0; i < 4; i++) add(ADD_KIND, 2 << i, KINDS[i], kinds_added(radio.manual, radio.adding) & 2 << i ? "yes" : "no");
        if (radio.add_hops < 2) add(ASK_HOPS, 0, "From how far", radio.add_hops ? "in direct reach" : "anywhere");
        else add(ASK_HOPS, 0, "From how far", "over %d repeater%s at most", radio.add_hops - 1, radio.add_hops > 2 ? "s" : "");
        add(ADD_KIND, 1, "When full, replace the oldest", radio.adding & 1 ? "yes, never a favourite" : "no");
        return "Add who announces themselves";
    }
    }
    return "";
}

static int top_row(int picked, int n) {
    int top = picked - ROWS / 2;
    if (top > n - ROWS) top = n - ROWS;
    return top < 0 ? 0 : top;
}

static void draw_page(void) {
    char line[CHAT_LINE];
    const char *title = fill();
    int *picked = &pages[depth].picked;
    if (*picked >= items_n) *picked = items_n - 1;
    if (*picked < 0) *picked = 0;
    text(big, WHITE, 0, 16, 10, (chat_wrap(title, 42, line), line));
    sprintf(line, "%d of %d", *picked + 1, items_n);
    if (items_n > ROWS) text_right(small, GREY, 496, 12, line);
    for (int top = top_row(*picked, items_n), i = top; i < items_n && i < top + ROWS; i++) {
        int y = 36 + 27 * (i - top), w = 0, each = 0;
        box(16, y, 480, 25, i == *picked ? PICKED : PANEL);
        chat_wrap(items[i].name, 44, line);
        TTF_SizeUTF8(big, line, &w, NULL);
        text(big, items[i].act || i == *picked ? WHITE : GREY, 0, 24, y + 2, line);
        TTF_SizeUTF8(small, "0", &each, NULL);
        int room = each ? (460 - w / 2) * 2 / each : 0;
        if (!*items[i].name) text(small, i == *picked ? WHITE : GREY, 0, 24, y + 4, items[i].value);
        else if (*items[i].value && room > 2) text_right(small, i == *picked ? WHITE : GREY, 488, y + 4, (chat_wrap(items[i].value, room, line), line));
    }
    const char *help = pages[depth].page == QUICK ? "A: choose  X: delete  Menu: back" : "A: choose  Menu: back";
    text(small, *problem ? WHITE : GREY, 0, 16, 364, *problem ? problem : help);
}

static void draw_question(void) {
    text(big, WHITE, 0, 16, 10, question);
    text_right(small, GREY, 496, 12, "Start: OK  Menu: back");
    text(small, WHITE, 0, 16, 40, *problem ? problem : hint);
    text_box(&answer, 60, 4);
    keypad(&answer, 214, 32);
}

static void confirm_first(enum act act, int arg, const char *title, const char *warning) {
    confirm_act = act;
    confirm_arg = arg;
    snprintf(confirm[0], sizeof confirm[0], "%s", title);
    snprintf(confirm[1], sizeof confirm[1], "%s", warning);
    page_open(CONFIRM);
    pages[depth].picked = 1; // on "No"
}

// ---- the radio and the mesh

// Gives the radio a command. `done` is what to say when it is carried out.
static int order(enum act what, const void *command, int n, const char *done) {
    if (!mesh_do(&radio, command, n)) {
        say(radio.linked ? "The radio is still busy, try again" : "No radio", "");
        return 0;
    }
    ordered = what;
    snprintf(ordered_done, sizeof ordered_done, "%s", done);
    return 1;
}

// A command that is its code and the key of the open chat.
static int order_for(const chat *c, enum act what, int code, const char *done) {
    uint8_t f[33] = {(uint8_t)code};
    memcpy(f + 1, c->key, 32);
    return order(what, f, 33, done);
}

// Asks another node, and shows the answer on a page of its own.
static void ask_node(const chat *c, int answer_code, const void *command, int n, const char *title) {
    memset(&waiting, 0, sizeof waiting);
    memcpy(waiting.command, command, (size_t)n);
    waiting.n = n;
    if (!order(NODE, command, n, "")) return;
    memcpy(waiting.key, c->key, 6);
    waiting.code = answer_code;
    waiting.tries = 1;
    snprintf(waiting.title, sizeof waiting.title, "%s: %.40s", title, chat_name(c));
    rows_n = 0;
    page_open(ANSWER);
}

// Gives the radio a contact as it should be.
static int set_card(enum act what, const uint8_t card[MESH_CARD], int n, const char *done) {
    uint8_t f[1 + MESH_CARD] = {9};
    memcpy(f + 1, card, (size_t)n);
    return order(what, f, 1 + n, done);
}

static void add_card(const uint8_t card[MESH_CARD]) {
    char done[80];
    snprintf(done, sizeof done, "Added %.32s%s", (const char *)card + CARD_NAME, card[CARD_KIND] == 1 ? ". They need you in their contacts too" : "");
    set_card(REFRESH, card, CARD_LON + 4, done); // without the last field: the radio sets the time
}

static void set_channel(int slot, const char *name, const uint8_t key[16], const char *done) {
    uint8_t f[50] = {32, (uint8_t)slot};
    snprintf((char *)f + 2, 32, "%s", name);
    memcpy(f + 34, key, 16);
    order(REFRESH, f, 50, done);
}

static void add_shared(const shared *l) {
    char done[80];
    if (l->person) {
        uint8_t card[MESH_CARD] = {0};
        memcpy(card, l->key, 32);
        card[CARD_KIND] = (uint8_t)l->kind;
        card[CARD_HOPS] = 0xff;
        memcpy(card + CARD_NAME, l->name, 32);
        card[CARD_NAME + 31] = 0;
        add_card(card);
        return;
    }
    int slot = 0;
    for (int i = 0; i < chats_n; i++)
        if (chats[i].channel >= 0 && *chats[i].name && !memcmp(chats[i].secret, l->key, 16)) return say("It is already there: ", chats[i].name);
    while (slot < radio.channels && chat_find(NULL, slot) && *chat_find(NULL, slot)->name) slot++;
    if (slot >= radio.channels) return say(radio.linked ? "The radio has no room for another channel" : "No radio", "");
    snprintf(done, sizeof done, "Added %.32s", l->name);
    set_channel(slot, l->name, l->key, done);
}

// Changes a contact's flags: reads it first, because the radio may know a newer path than we do.
static void set_flags(const chat *c, int mask, int flags, const char *done) {
    flags_mask = mask;
    flags_new = flags;
    order_for(c, FLAGS, 30, done);
}

static void set_others(int manual, int telemetry, int share_place, int acks, const char *done) {
    uint8_t f[5] = {38, (uint8_t)manual, (uint8_t)telemetry, (uint8_t)share_place, (uint8_t)acks};
    order(REFRESH, f, 5, done);
}

// Whom the radio adds by itself: bits as in radio.adding.
static void set_adding(int adding, int hops) {
    uint8_t f[3] = {58, (uint8_t)adding, (uint8_t)hops};
    int manual = (adding & 0x1e) == 0x1e ? radio.manual & ~1 : radio.manual | 1;
    if (!order(REFRESH, f, 3, "Saved") || manual == radio.manual) return;
    memcpy(then, (uint8_t[]){38, (uint8_t)manual, (uint8_t)radio.telemetry, (uint8_t)radio.share_place, (uint8_t)radio.acks}, 5);
    then_n = 5;
}

static void set_path_size(int bytes) {
    uint8_t f[3] = {61, 0, (uint8_t)(bytes - 1)};
    order(REFRESH, f, 3, "Saved");
}

static void set_tuning(uint32_t khz, uint32_t hz, int sf, int cr, int path, int repeat) {
    uint8_t f[12] = {11};
    mesh_put32(f + 1, khz);
    mesh_put32(f + 5, hz);
    f[9] = (uint8_t)sf;
    f[10] = (uint8_t)cr;
    f[11] = (uint8_t)repeat;
    if (!order(SET_RADIO, f, radio.version >= 9 ? 12 : 11, "Saved") || !path || radio.version < 10) return;
    memcpy(then, (uint8_t[]){61, 0, (uint8_t)(path - 1)}, 3);
    then_n = 3;
}

// The radio carried out an order, or refused it.
static void carried_out(const mesh_event *e, unsigned now) {
    static const char *const WHY[] = {"", "it does not know how", "it does not have that", "it has no room", "not now", "it cannot save", "it does not take that value"};
    enum act what = ordered;
    char to[200];
    ordered = NONE;
    if (what == REFETCH) {
        chat *c = e->code == 3 && e->len > MESH_CARD ? chat_find(e->data + 1, -1) : NULL;
        if (c) memcpy(c->card, e->data + 1, MESH_CARD);
        return;
    }
    if (what == NOISE) {
        if (e->code == 24 && e->len >= 4) noise = number(e->data + 2, 2);
        return;
    }
    if (e->code == 1) {
        waiting.code = 0;
        if ((what == NODE || what == LISTEN || what == REPLY) && depth >= 0 && pages[depth].page == ANSWER) page_back();
        then_n = 0;
        if (what == SET_RADIO && radio.repeat) return say("Refused: it passes on messages, and may not do that there", "");
        return say("The radio refused: ", WHY[e->len > 1 && e->data[1] < COUNT(WHY) ? e->data[1] : 0]);
    }
    if (what == NODE) { // on its way: now the answer has to come
        if (e->code == 6 && e->len >= 10) waiting.due = (now + mesh_u32(e->data + 6) + 1000) | 1;
    } else if (what == LISTEN) {
        stats_rows(e->data, e->len);
    } else if (what == REPLY) {
        said_rows(e->code == 29 ? (const char *)e->data + 1 : "");
        mesh_again(&radio); // it may have changed a setting
    } else if (what == RANGES) {
        if (depth < 0 || view != MENU_VIEW || pages[depth].page != RADIO) return; // no longer looking
        if (e->code != 26) say("The radio does not say where it may pass on messages", "");
        else if (!may_repeat(e->data, e->len, radio.freq, to)) say("It may pass on messages only at ", *to ? to : "no frequency");
        else confirm_first(REPEAT, 0, "Pass on the messages of others?", "It sends more, which takes battery and airtime");
    } else if (what == FLAGS) {
        uint8_t card[MESH_CARD];
        if (e->code != 3 || e->len <= MESH_CARD) return say("The radio does not have this contact", "");
        memcpy(card, e->data + 1, MESH_CARD);
        card[CARD_FLAGS] = (uint8_t)((card[CARD_FLAGS] & ~flags_mask) | flags_new);
        strcpy(to, ordered_done);
        set_card(CARD, card, MESH_CARD, to); // with its time, or it would count as heard just now
    } else {
        say(ordered_done, "");
        if (what == REFRESH || what == SET_RADIO) mesh_again(&radio);
        chat *c = what == CARD ? chat_find(radio.work + 1, -1) : NULL;
        if (c) memcpy(c->card, radio.work + 1, MESH_CARD);
        if (!then_n) return;
        strcpy(to, ordered_done);
        order(REFRESH, then, then_n, to);
        then_n = 0;
    }
}

// An answer that did not come in time: ask twice more, because answers get lost more often than questions.
static int node_late(unsigned now) {
    if (!waiting.code || !waiting.due || (int)(now - waiting.due) < 0) return 0;
    if (waiting.tries < 3) {
        if (!mesh_do(&radio, waiting.command, waiting.n)) return 0; // busy: soon
        ordered = NODE;
        waiting.due = 0;
        waiting.tries++;
        return 1;
    }
    const chat *c = chat_find(waiting.key, -1);
    row_add("No answer", "asked 3 times");
    if (waiting.code == 0x85) row_add("A wrong password gets no answer either", "");
    else if (waiting.code == 0x87 && c && c->admin < 0) row_add("It may want you to log in first", "");
    else if (waiting.code == 0x8b || waiting.code == 0x8d) row_add("It may not answer everyone", "");
    waiting.code = 0;
    return 1;
}

static void passed_by(const mesh_event *e, unsigned now) {
    char to[64];
    if (!*packet_text(e->data, e->len, to)) return;
    memmove(packets + 1, packets, sizeof packets - sizeof *packets);
    packets_n += packets_n < COUNT(packets);
    packets[0].when = time(NULL);
    strcpy(packets[0].text, to);
    for (int i = 0; i < chats_n; i++) // our own message to a channel, back from a repeater?
        for (int j = chats[i].n - 1; chats[i].channel >= 0 && j >= 0 && j >= chats[i].n - 10; j--) {
            msg *m = &chats[i].msgs[j];
            uint8_t seal[SEALED];
            if (!m->due || (m->state != '>' && m->state != '=') || (int)(now - m->due) > 60000) continue;
            int from = passed_on(e->data + 3, e->len - 3, seal, sealed(chats[i].secret, (uint32_t)m->when, radio.name, m->text, seal));
            if (from < 0) continue;
            if (m->state != '=') chat_mark(&chats[i], m, '=');
            m->quiet = 0;
            if (m->heard_n < COUNT(m->heard) && !memchr(m->heard, from, (size_t)m->heard_n)) m->heard[m->heard_n++] = (uint8_t)from;
        }
}

// News from the radio that nobody waits for, except `waiting`.
static void news(const mesh_event *e, unsigned now) {
    const uint8_t *f = e->data;
    int mine = e->code == waiting.code || (waiting.code == 0x85 && e->code == 0x86);
    chat *c;
    if (e->code == 0x88) return map_heard(e, now), passed_by(e, now);
    if (e->code == 0x8a && e->len > MESH_CARD) { // someone announced themselves for the first time
        for (int i = 0; i < heard_n; i++)
            if (!memcmp(heard[i], f + 1, 32)) return;
        if (heard_n == COUNT(heard)) memmove(heard, heard + 1, (size_t)--heard_n * sizeof *heard);
        memcpy(heard[heard_n], f + 1, MESH_CARD);
        heard[heard_n++][CARD_NAME + 31] = 0;
    }
    if (e->code == 0x8f && e->len >= 33 && (c = chat_find(f + 1, -1))) c->known = 0;
    if (e->code == 0x90) say("The radio has no room for more contacts, remove some", "");
    if (e->code == 0x81 && e->len >= 33 && !ordered) { // a new path
        uint8_t get[33] = {30};
        memcpy(get + 1, f + 1, 32);
        if (mesh_do(&radio, get, 33)) ordered = REFETCH;
    }
    if (e->code == 0x8e && e->len >= 4 + 6 + 32 && (f[4] & 0xf0) == 0x90) { // a neighbour answers
        for (int i = 0; i < nearby_n; i++)
            if (!memcmp(nearby[i].key, f + 10, 32)) return;
        if (nearby_n == COUNT(nearby)) return;
        neighbour *n = &nearby[nearby_n++];
        memcpy(n->key, f + 10, 32);
        n->kind = f[4] & 15;
        n->there = (int8_t)f[5];
        n->here = (int8_t)f[1];
    }
    if ((e->code == 0x85 || e->code == 0x86) && e->len >= 8 && (c = chat_find(f + 2, -1))) c->admin = e->code == 0x86 ? -1 : f[1] == 1;
    if (!mine || e->len < 8 || (e->code == 0x89 ? memcmp(f + 4, waiting.command + 1, 4) : memcmp(f + 2, waiting.key, 6))) return;
    rows_n = 0;
    switch (e->code) {
    case 0x85:
        row_add("Logged in", f[1] == 1 ? "as administrator" : "as a guest");
        c = chat_find(f + 2, -1);
        if (c && c->kind == 3) row_add("Posts from now on come to its chat", "");
        break;
    case 0x86: row_add("It refused the password", ""); break;
    case 0x87: status_rows(f, e->len); break;
    case 0x89: trace_rows(f, e->len); break;
    case 0x8b: telemetry_rows(f, e->len); break;
    case 0x8d: path_rows(f, e->len); break;
    }
    if (!rows_n) row_add("It answered with nothing we can read", "");
    waiting.code = 0;
}

// ---- what the rows do

static void type_in(const char *what) {
    int shift = s.shift;
    s.pending = -1;
    for (; *what; what++) {
        s.shift = 0;
        if (s.len < MESH_TEXT) d9_add(&s, *what);
    }
    s.shift = shift;
}

static int line_wanted;
static char line_found[300];
static void line_pick(const char *line, int i) { if (i == line_wanted) strcpy(line_found, line); }

static void quick_remove(int which) {
    char line[300];
    int i = 0, ok;
    FILE *from = fopen("quick.txt", "r"), *to = fopen("quick.new", "w");
    while (from && to && fgets(line, sizeof line, from))
        if (!line[strcspn(line, "\r\n")] || !strcspn(line, "\r\n") || i++ != which) fputs(line, to);
    ok = from && to;
    if (from) fclose(from);
    if (to && fclose(to)) ok = 0;
    if (!ok || rename("quick.new", "quick.txt")) say("Not saved: ", strerror(errno));
}

static void append(const char *file, const char *line, const char *done) {
    FILE *f = fopen(file, "a");
    if (f) fprintf(f, "%s\n", line);
    if (!f || fclose(f)) say("Not saved: ", strerror(errno));
    else say(done, "");
}

static void do_act(enum act act, int arg, const char *name) {
    chat *c = open_chat >= 0 && open_chat < chats_n ? &chats[open_chat] : NULL;
    char to[200];
    uint8_t f[64] = {0};
    shared l;
    switch (act) {
    case OPEN_PAGE: page_open((enum page)arg); break;
    case ANNOUNCE:
        f[0] = 7, f[1] = (uint8_t)arg;
        order(ANNOUNCE, f, 2, arg ? "Announced to the whole mesh" : "Announced to everyone in direct reach");
        break;
    case ASK_SEARCH: ask(act, "Search", "Names, and the messages kept on the Brick", ""); break;
    case ASK_CHANNEL: ask(act, "Name of the channel", "With # in front it is public: anyone can join it by its name", "#"); break;
    case LOOK_NEARBY:
        f[0] = 55, f[1] = 0x80, f[2] = 1 << 2 | 1 << 3 | 1 << 4;
        mesh_put32(f + 3, (uint32_t)time(NULL) ^ SDL_GetTicks()); // a tag
        if (!order(act, f, 11, "Asked, the answers come within a few seconds")) break;
        nearby_n = 0;
        page_open(NEARBY);
        break;
    case OPEN_MAP: map_open(-1); break;
    case SHOW_MAP: map_open(open_chat); break;
    case LIGHTS: leds_next(&lights, COUNT(BELLS)); break;
    case BRIGHT: leds_next(&brightness, COUNT(BRIGHTNESS)); break;
    case NOTIFY:
        arg = c->notify == NOTIFY_ALL && (c->channel >= 0 || c->kind == 3) ? NOTIFY_MENTIONS : c->notify == NOTIFY_NEVER ? NOTIFY_ALL : NOTIFY_NEVER;
        sprintf(to, "%d", arg);
        if (!chat_set(c, "notify", to)) say("Not saved: ", strerror(errno));
        break;
    case ASK_REGION: ask(act, "Messages to this channel stay in", "Empty: as the radio is set. *: everywhere", c->region); break;
    case ASK_ALIAS: ask(act, "My name for it", "Only on this Brick. Empty: its own name", c->alias); break;
    case SAVE_LINK: append("links.txt", channel_link(c->name, c->secret, to), "Saved. Whoever has the link can read the channel"); break;
    case REMOVE:
        snprintf(to, sizeof to, "Remove %.32s?", chat_name(c));
        confirm_first(act, 0, to, c->channel < 0 ? "What you wrote each other stays in the list" : "To come back you need its key");
        break;
    case SHARE: order_for(c, act, 16, "Introduced to everyone in direct reach"); break;
    case FORGET_PATH:
        if (order_for(c, act, 13, "The next message looks for a new path")) c->card[CARD_HOPS] = 0xff;
        break;
    case FIND_PATH:
        f[0] = 52;
        memcpy(f + 2, c->key, 32);
        ask_node(c, 0x8d, f, 34, "Path");
        break;
    case TRACE: {
        uint8_t t[10 + 130] = {36};
        int n = trace_path(c->card, t + 10);
        mesh_put32(t + 1, (uint32_t)time(NULL) ^ SDL_GetTicks());
        if (n) ask_node(c, 0x89, t, 10 + n, "Trace");
        else say("Nothing to trace, no repeater in between", "");
        break;
    }
    case SENSORS:
        f[0] = 39;
        memcpy(f + 4, c->key, 32);
        ask_node(c, 0x8b, f, 36, "Sensors");
        break;
    case STATUS:
        f[0] = 27;
        memcpy(f + 1, c->key, 32);
        ask_node(c, 0x87, f, 33, "Status");
        break;
    case ASK_PASSWORD: ask(act, "Password", "Empty: as a guest. It is not saved", ""); break;
    case ASK_COMMAND: ask(act, "Command", "For its administrator. Passwords in it are not saved", ""); break;
    case COMMAND:
        if (!strcmp(COMMAND_LIST[arg][1], "reboot") || !strcmp(COMMAND_LIST[arg][1], "set repeat off")) {
            snprintf(to, sizeof to, "%s: %.32s?", COMMAND_LIST[arg][0], chat_name(c));
            confirm_first(act, arg, to, "Others may be relying on it");
        } else if (tell(c, COMMAND_LIST[arg][1])) show_chat(open_chat);
        break;
    case CALL_NAME:
        snprintf(to, sizeof to, "@[%s] ", name);
        start_writing(open_chat);
        type_in(to);
        break;
    case QUICK_ONE:
        line_wanted = arg; // the row may have cut it short
        lines("quick.txt", line_pick);
        start_writing(open_chat);
        type_in(line_found);
        break;
    case ASK_QUICK: ask(act, "New quick message", "Kept in quick.txt, a line for each", ""); break;
    case OPEN_FOUND:
        show_chat(arg >> 12);
        if (arg & 4095) show_message(&chats[open_chat], (arg & 4095) - 1);
        break;
    case OPEN_NODE:
        open_chat = arg;
        page_open(OPTIONS);
        break;
    case ADD_NEAR:
        if ((c = chat_find(nearby[arg].key, -1)) && c->known) {
            open_chat = (int)(c - chats);
            page_open(OPTIONS);
            break;
        }
        memset(&l, 0, sizeof l);
        l.person = 1;
        l.kind = nearby[arg].kind;
        memcpy(l.key, nearby[arg].key, 32);
        snprintf(l.name, sizeof l.name, "%.31s", name); // until it announces its own
        add_shared(&l);
        break;
    case ADD_HEARD: add_card(heard[arg]); break;
    case ADD_LINK:
        line_wanted = arg;
        lines("links.txt", line_pick);
        if (link_read(line_found, &l)) add_shared(&l);
        break;
    case ADD_CHAT_LINK:
        if (arg < c->n && link_read(c->msgs[arg].text, &l)) add_shared(&l);
        break;
    case ASK_NAME: ask(act, "Name of the radio", "What others see", radio.name); break;
    case PRESET:
        confirm_first(act, arg, PRESET_LIST[arg].name, "Only radios with the same values hear you");
        break;
    case ASK_TUNING:
        sprintf(to, "%.3f, %g, %d, %d", radio.freq / 1e3, radio.bw / 1e3, radio.sf, radio.cr);
        ask(act, "Frequency", "MHz, bandwidth in kHz, SF, CR. Mind what is legal where you are", to);
        break;
    case ASK_POWER:
        sprintf(to, "%d", radio.power);
        snprintf(line_found, sizeof line_found, "In dBm, %d at most. Mind what is legal where you are", radio.power_max);
        ask(act, "Power", line_found, to);
        break;
    case ASK_MESH_REGION: ask(act, "Messages stay in the region", "As your mesh calls it, like nl. Empty: everywhere", radio.region); break;
    case ASK_PLACE:
        *to = 0;
        if (radio.lat || radio.lon) sprintf(to, "%.5f, %.5f", radio.lat / 1e6, radio.lon / 1e6);
        ask(act, "Position", "Latitude, longitude. Empty: none", to);
        break;
    case MANUAL: set_others(radio.manual ^ 1, radio.telemetry, radio.share_place, radio.acks, radio.manual & 1 ? "People who announce themselves are added" : "You add people yourself: Start, Announced"); break;
    case SHARE_PLACE: set_others(radio.manual, radio.telemetry, !radio.share_place, radio.acks, radio.share_place ? "The position stays here" : "The position goes out when you announce yourself"); break;
    case PATH_SIZE: set_path_size((radio.path_mode + 1) % 3 + 1); break;
    case TWICE: set_others(radio.manual, radio.telemetry, radio.share_place, !radio.acks, radio.acks ? "Receipts go out once" : "Receipts go out twice, so fewer get lost"); break;
    case READERS: {
        int next = ((radio.telemetry >> arg & 3) + 1) % 3, all = (radio.telemetry & ~(3 << arg)) | next << arg;
        set_others(radio.manual, all, radio.share_place, radio.acks,
                   next && !(all & 3) ? "Saved, but without the battery nobody gets an answer" : next == 1 ? "Saved. Choose them in the options of their chats" : "Saved");
        break;
    }
    case FAVOURITE: set_flags(c, 1, ~c->card[CARD_FLAGS] & 1, c->card[CARD_FLAGS] & 1 ? "No longer a favourite" : "A favourite: a full radio keeps it"); break;
    case MAY_READ: set_flags(c, 7 << 1, may_read_next(c->card[CARD_FLAGS] >> 1) << 1, "Saved"); break;
    case ADD_KIND: set_adding(((radio.adding & 1) | kinds_added(radio.manual, radio.adding)) ^ arg, radio.add_hops); break;
    case ASK_HOPS:
        *to = 0;
        if (radio.add_hops) sprintf(to, "%d", radio.add_hops - 1);
        ask(act, "From how far", "Repeaters in between, 0 to 63. Empty: anywhere", to);
        break;
    case REPEAT:
        if (radio.repeat) set_tuning(radio.freq, radio.bw, radio.sf, radio.cr, 0, 0);
        else order(RANGES, "\74", 1, "");
        break;
    case GPS: order(REFRESH, radio.gps ? "\51gps:0" : "\51gps:1", 6, radio.gps ? "The GPS is off" : "The GPS is on. The first position can take minutes"); break;
    case ASK_GPS: ask(act, "How often the GPS looks", "In seconds, 1 to 86400. The radio does not tell what it is now", ""); break;
    case ASK_ORDER: ask(act, "Command for the radio", "Like get buzzer, or set pin 123456. It is not saved", ""); break;
    case RESTART: confirm_first(act, 0, "Restart the radio?", "It is back in a few seconds"); break;
    case LISTEN:
        if (!order(act, "\70\1", 2, "")) break;
        snprintf(waiting.title, sizeof waiting.title, "What the radio hears");
        waiting.code = 0;
        waiting.tries = 1;
        rows_n = 0;
        page_open(ANSWER);
        break;
    case NO: page_back(); break;
    case YES:
        page_back();
        if (confirm_act == PRESET)
            set_tuning(PRESET_LIST[confirm_arg].khz, PRESET_LIST[confirm_arg].hz, PRESET_LIST[confirm_arg].sf, PRESET_LIST[confirm_arg].cr, PRESET_LIST[confirm_arg].path, radio.repeat);
        else if (confirm_act == REPEAT) set_tuning(radio.freq, radio.bw, radio.sf, radio.cr, 0, 1);
        else if (confirm_act == RESTART) {
            if (order(RESTART, "\23reboot", 7, "")) say("The radio restarts", ""); // and never answers
        } else if (confirm_act == COMMAND && tell(c, COMMAND_LIST[confirm_arg][1])) show_chat(open_chat);
        else if (confirm_act == REMOVE && c->channel >= 0) {
            set_channel(c->channel, "", f, "Removed");
            depth = -1, view = LIST;
        } else if (confirm_act == REMOVE && order_for(c, REMOVE, 15, "Removed")) {
            c->known = c->kind = 0;
            depth = -1, view = LIST;
        }
        break;
    default: break;
    }
}

// Start: the answer is typed. A wrong one stays on screen, with what is wrong.
static void answered(void) {
    chat *c = open_chat >= 0 && open_chat < chats_n ? &chats[open_chat] : NULL;
    char typed[D9_MAX + 1], *t = typed, to[80];
    uint8_t f[64] = {0};
    shared l = {0};
    strcpy(typed, answer.text); // a refused answer stays as it was typed
    while (*t == ' ') t++;
    for (size_t n = strlen(t); n && strchr(" \n", t[n - 1]); n--) t[n - 1] = 0;
    for (char *p = t; *p; p++)
        if (*p == '\n') *p = ' ';
    switch (asked) {
    case ASK_SEARCH:
        if (!*t) return say("Nothing typed", "");
        snprintf(wanted, sizeof wanted, "%s", t);
        view = ask_from;
        page_open(FOUND);
        return;
    case ASK_CHANNEL:
        if (!*t || !strcmp(t, "#") || strlen(t) > 31) return say("It needs 1 to 31 letters", "");
        snprintf(new_channel, sizeof new_channel, "%s", t);
        snprintf(l.name, sizeof l.name, "%s", t);
        if (!channel_key(t, l.key)) return ask(ASK_SECRET, "Key of the channel", "32 digits from 0 to f. Empty: make a new one", "");
        add_shared(&l);
        break;
    case ASK_SECRET:
        snprintf(l.name, sizeof l.name, "%s", new_channel);
        if (*t && (strlen(t) != 32 || !unhex(t, l.key, 16))) return say("It needs 32 digits from 0 to f", "");
        if (!*t) {
            FILE *random = fopen("/dev/urandom", "r");
            int ok = random && fread(l.key, 16, 1, random) == 1;
            if (random) fclose(random);
            if (!ok) return say("No random numbers for a key: ", strerror(errno));
        }
        add_shared(&l);
        break;
    case ASK_REGION:
    case ASK_ALIAS:
        if (strlen(t) > 30) return say("At most 30 letters", "");
        if (!chat_set(c, asked == ASK_REGION ? "region" : "alias", t)) say("Not saved: ", strerror(errno));
        break;
    case ASK_PASSWORD: {
        uint8_t in[33 + 16] = {26};
        if (strlen(t) > 15) return say("At most 15 letters", "");
        memcpy(in + 1, c->key, 32);
        memcpy(in + 33, t, strlen(t));
        view = ask_from;
        ask_node(c, 0x85, in, 33 + (int)strlen(t), "Log in");
        d9_init(&answer); // forget the password
        return;
    }
    case ASK_COMMAND:
        if (!*t || !tell(c, t)) return;
        show_chat(open_chat);
        return;
    case ASK_QUICK:
        if (!*t) return say("Nothing typed", "");
        append("quick.txt", t, "Saved");
        break;
    case ASK_NAME:
        if (!*t || strlen(t) > 31) return say("It needs 1 to 31 letters", "");
        f[0] = 8;
        memcpy(f + 1, t, strlen(t));
        if (!order(REFRESH, f, 1 + (int)strlen(t), "Saved. Announce yourself, so others see the new name")) return;
        break;
    case ASK_TUNING: {
        double mhz, khz;
        int sf, cr;
        if (sscanf(t, "%lf%*[, ]%lf%*[, ]%d%*[, ]%d", &mhz, &khz, &sf, &cr) != 4 || mhz < 150 || mhz > 2500 || khz < 7 || khz > 500 || sf < 5 || sf > 12 || cr < 5 || cr > 8)
            return say("It needs four values, like 869.618, 62.5, 8, 8", "");
        set_tuning((uint32_t)(mhz * 1000 + .5), (uint32_t)(khz * 1000 + .5), sf, cr, 0, radio.repeat);
        break;
    }
    case ASK_POWER: {
        char *end;
        long dbm = strtol(t, &end, 10);
        if (end == t || *end || dbm < -9 || dbm > radio.power_max) {
            sprintf(to, "-9 to %d", radio.power_max);
            return say("It needs a number, ", to);
        }
        f[0] = 12, f[1] = (uint8_t)dbm;
        if (!order(REFRESH, f, 2, "Saved")) return;
        break;
    }
    case ASK_MESH_REGION:
        if (strlen(t) > 29) return say("At most 29 letters", "");
        f[0] = 63;
        snprintf((char *)f + 1, 31, "%s", t);
        if (*t) region_key(t, f + 32);
        if (!order(REFRESH, f, *t ? 48 : 1, "Saved")) return;
        break;
    case ASK_PLACE: {
        double lat = 0, lon = 0;
        if (*t && (sscanf(t, "%lf%*[, ]%lf", &lat, &lon) != 2 || lat < -90 || lat > 90 || lon < -180 || lon > 180))
            return say("It needs two numbers, like 44.8125, 20.4612", "");
        f[0] = 14;
        mesh_put32(f + 1, (uint32_t)(int32_t)lround(lat * 1e6));
        mesh_put32(f + 5, (uint32_t)(int32_t)lround(lon * 1e6));
        if (!order(REFRESH, f, 9, "Saved")) return;
        break;
    }
    case ASK_HOPS:
    case ASK_GPS: {
        char *end;
        long n = strtol(t, &end, 10), low = asked == ASK_GPS, high = asked == ASK_GPS ? 86400 : 63;
        if ((*t || low) && (end == t || *end || n < low || n > high)) {
            sprintf(to, "%ld to %ld", low, high);
            return say("It needs a number, ", to);
        }
        if (asked == ASK_HOPS) set_adding((radio.adding & 1) | kinds_added(radio.manual, radio.adding), *t ? (int)n + 1 : 0);
        else if (!order(REFRESH, to, sprintf(to, "\51gps_interval:%ld", n), "Saved")) return;
        break;
    }
    case ASK_ORDER:
        if (!*t) return say("Nothing typed", "");
        if (strlen(t) > MESH_TEXT) return say("At most 160 letters", "");
        memmove(typed + 1, t, strlen(t) + 1);
        *typed = 66;
        if (!order(REPLY, typed, (int)strlen(typed), "")) return;
        snprintf(waiting.title, sizeof waiting.title, "The radio's answer");
        waiting.code = 0;
        waiting.tries = 1;
        rows_n = 0;
        view = ask_from;
        page_open(ANSWER);
        d9_init(&answer); // it may have been a password
        return;
    default: break;
    }
    view = ask_from;
}

// A button on a page. `step` moves the picked row.
static void page_step(unsigned pressed, int step) {
    fill();
    int *picked = &pages[depth].picked;
    *picked += step;
    if (*picked >= items_n) *picked = items_n - 1;
    if (*picked < 0) *picked = 0;
    item i = items[*picked];
    if ((pressed & D9_X) && pages[depth].page == QUICK && i.act == QUICK_ONE) quick_remove(i.arg);
    if (pressed & D9_A) do_act(i.act, i.arg, i.name);
    else if (pressed & D9_B) page_back();
}
