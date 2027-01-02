// What the radio and the nodes of the mesh answer, as rows of text to show. No drawing, no SDL.
// Include chat.h and mesh.h first.
#include <math.h>
#include <stdarg.h>

typedef struct { char name[40], value[128]; } row;
static row rows[64];
static int rows_n;

static void row_add(const char *name, const char *format, ...) {
    va_list args;
    if (rows_n == (int)(sizeof rows / sizeof *rows)) return;
    row *r = &rows[rows_n++];
    snprintf(r->name, sizeof r->name, "%s", name);
    va_start(args, format);
    vsnprintf(r->value, sizeof r->value, format, args);
    va_end(args);
}

static int number(const uint8_t *p, int bytes) { // low byte first, signed
    uint32_t v = 0;
    for (int i = 0; i < bytes; i++) v |= (uint32_t)p[i] << 8 * i;
    return bytes == 2 ? (int16_t)v : (int)v;
}

// A time in its largest unit.
static const char *span(long s, char *to) {
    if (s < 60) sprintf(to, "%ld s", s < 0 ? 0 : s);
    else if (s < 3600) sprintf(to, "%ld min", s / 60);
    else if (s < 86400) sprintf(to, "%ld h", s / 3600);
    else sprintf(to, s < 2 * 86400 ? "%ld day" : "%ld days", s / 86400);
    return to;
}

// When our radio last heard someone, by its own clock: that of a repeater is often wrong.
static const char *last_heard(const uint8_t card[MESH_CARD], uint32_t now) {
    static char to[32];
    uint32_t at = mesh_u32(card + CARD_HEARD);
    if (!mesh_u32(card + CARD_ADVERT)) return "never";
    if (at < 1767225600) return "before the radio knew the time"; // 2026: without power it starts again in 2024
    span((long)now - (long)at, to);
    return strcat(to, " ago");
}

// The kinds the radio adds by itself when they announce themselves, as bits 1 to 4.
static int kinds_added(int manual, int adding) { return manual & 1 ? adding & 0x1e : 0x1e; }

static const char *kinds_text(int kinds) {
    static const char *const NAMES[] = {"people", "repeaters", "rooms", "sensors"};
    static char to[48];
    *to = 0;
    for (int i = 0; i < 4; i++)
        if (kinds & 2 << i) sprintf(to + strlen(to), "%s%s", *to ? ", " : "", NAMES[i]);
    return kinds == 0x1e ? "everyone" : *to ? to : "nobody";
}

// What a contact may read of ours: bit 0 battery, 1 position, 2 sensors. The radio answers nobody who may not read the battery.
static const char *may_read(int bits) {
    static const char *const TEXT[] = {"battery", "battery, position", "battery, sensors", "everything"};
    return bits & 1 ? TEXT[bits >> 1 & 3] : "nothing";
}
static int may_read_next(int bits) { return bits & 1 ? (bits & 7) == 7 ? 0 : (bits & 7) + 2 : 1; }

// Whether a radio may pass on messages at `khz`. Puts where it may into `to`, which has room for 200.
static int may_repeat(const uint8_t *f, int n, uint32_t khz, char *to) {
    int may = 0, len = 0;
    *to = 0;
    for (int at = 1; at + 8 <= n && len < 150; at += 8) {
        uint32_t low = mesh_u32(f + at), high = mesh_u32(f + at + 4);
        may |= khz >= low && khz <= high;
        len += sprintf(to + len, low == high ? "%s%.7g" : "%s%.7g-%.7g", len ? ", " : "", low / 1e3, high / 1e3);
    }
    if (len) strcat(to, " MHz");
    return may;
}

// What our own radio answers to a command, in as many rows as it takes.
static void said_rows(const char *what) {
    char line[CHAT_LINE];
    if (!*what) row_add("It said nothing", "");
    while (what && *what) {
        what = chat_wrap(what, 58, line);
        row_add("", "%s", line);
    }
}

// The repeater whose key starts with `first`, or those two digits when we know none or several.
static const char *who(uint8_t first) {
    static char digits[3];
    const chat *found = NULL;
    hex(&first, 1, digits);
    for (int i = 0; i < chats_n; i++) {
        if (chats[i].channel >= 0 || chats[i].kind != 2 || chats[i].key[0] != first) continue;
        if (found) return digits;
        found = &chats[i];
    }
    return found ? chat_name(found) : digits;
}

// A path is a byte with how many repeaters and how many bytes each has, then their bytes. `n` is how many
// bytes there are. `to` has room for 200.
static const char *path_text(const uint8_t *path, int n, char *to) {
    int count = *path & 63, size = (*path >> 6) + 1, at = 0;
    if (*path == 0xff || 1 + count * size > n) return strcpy(to, "not known yet");
    if (!count) return strcpy(to, "direct");
    for (int i = 0; i < count && at < 150; i++) at += sprintf(to + at, "%s%s", i ? ", " : "", who(path[1 + i * size]));
    return to;
}

// The way of a trace to a contact: over the repeaters on its path and back. Only repeaters and rooms pass
// it on, so a person can't be at the far end. Returns its length, 0 when there is no such way.
static int trace_path(const uint8_t card[MESH_CARD], uint8_t to[130]) {
    int count = card[CARD_HOPS] & 63, size = (card[CARD_HOPS] >> 6) + 1, n = 0;
    if (card[CARD_HOPS] == 0xff || count * size > 64) return 0;
    for (int i = 0; i < count; i++) to[n++] = card[CARD_PATH + i * size];
    if (card[CARD_KIND] == 2) to[n++] = card[0];
    for (int i = n - 2; i >= 0; i--) to[n++] = to[i];
    return n;
}

static void trace_rows(const uint8_t *f, int n) {
    int count = n > 3 ? f[2] : 0;
    if (!count || n < 12 + 2 * count + 1) return;
    for (int i = 0; i <= count; i++) row_add(i < count ? who(f[12 + i]) : "Back here", "%.1f dB", (int8_t)f[12 + count + i] / 4.0);
}

static void path_rows(const uint8_t *f, int n) {
    char to[200];
    int there = n > 8 ? 1 + (f[8] & 63) * ((f[8] >> 6) + 1) : 0;
    if (n < 10 || 8 + there >= n) return;
    row_add("There", "%s", path_text(f + 8, there, to));
    row_add("Back", "%s", path_text(f + 8 + there, n - 8 - there, to));
}

// The answer of a repeater or a room to "how are you".
static void status_rows(const uint8_t *f, int n) {
    char to[40];
    const uint8_t *d = f + 8;
    if (n < 8 + 48) return;
    row_add("Battery", "%.2f V", (d[0] | d[1] << 8) / 1000.0);
    row_add("Running for", "%s", span(number(d + 20, 4), to));
    row_add("Noise", "%d dBm", number(d + 4, 2));
    row_add("Last signal", "%d dBm, %.1f dB", number(d + 6, 2), number(d + 42, 2) / 4.0);
    row_add("Received", "%u", (unsigned)number(d + 8, 4));
    row_add("Sent", "%u", (unsigned)number(d + 12, 4));
    row_add("Time spent sending", "%s", span(number(d + 16, 4), to));
    row_add("Waiting to be sent", "%d", number(d + 2, 2));
}

// Sensor values: a channel, a kind, and a value with its high byte first.
static void telemetry_rows(const uint8_t *f, int n) {
    static const struct { uint8_t kind, bytes, sign, digits; double unit; const char *name, *suffix; } KINDS[] = {
        {0, 1, 0, 0, 1, "Input", ""}, {1, 1, 0, 0, 1, "Output", ""}, {2, 2, 1, 2, 100, "Analog input", ""},
        {3, 2, 1, 2, 100, "Analog output", ""}, {100, 4, 0, 0, 1, "Sensor", ""}, {101, 2, 0, 0, 1, "Light", " lux"},
        {102, 1, 0, 0, 1, "Presence", ""}, {103, 2, 1, 1, 10, "Temperature", " °C"}, {104, 1, 0, 1, 2, "Humidity", " %"},
        {115, 2, 0, 1, 10, "Air pressure", " hPa"}, {116, 2, 0, 2, 100, "Voltage", " V"}, {117, 2, 0, 3, 1000, "Current", " A"},
        {118, 4, 0, 0, 1, "Frequency", " Hz"}, {120, 1, 0, 0, 1, "Percentage", " %"}, {121, 2, 1, 0, 1, "Altitude", " m"},
        {125, 2, 0, 0, 1, "Concentration", " ppm"}, {128, 2, 0, 0, 1, "Power", " W"}, {130, 4, 0, 2, 1000, "Distance", " m"},
        {131, 4, 0, 2, 1000, "Energy", " kWh"}, {132, 2, 0, 0, 1, "Direction", "°"}, {142, 1, 0, 0, 1, "Switch", ""}};
    for (int at = 8; at + 2 < n;) {
        int channel = f[at], kind = f[at + 1], k = 0;
        char name[40];
        at += 2;
        if (kind == 136 && at + 9 <= n) { // a position: three values with three bytes each
            int v[3];
            for (int i = 0; i < 3; i++) v[i] = (int32_t)((uint32_t)f[at + 3 * i] << 24 | (uint32_t)f[at + 3 * i + 1] << 16 | (uint32_t)f[at + 3 * i + 2] << 8) / 256;
            row_add("Position", "%.4f, %.4f", v[0] / 1e4, v[1] / 1e4);
            at += 9;
            continue;
        }
        while (k < (int)(sizeof KINDS / sizeof *KINDS) && KINDS[k].kind != kind) k++;
        if (k == (int)(sizeof KINDS / sizeof *KINDS) || at + KINDS[k].bytes > n) return; // no telling where the next one starts
        uint32_t v = 0;
        for (int i = 0; i < KINDS[k].bytes; i++) v = v << 8 | f[at++];
        snprintf(name, sizeof name, channel > 1 ? "%s %d" : "%s", KINDS[k].name, channel); // 1 is the node itself
        row_add(channel == 1 && kind == 116 ? "Battery" : name, "%.*f%s", KINDS[k].digits,
                (KINDS[k].sign ? (double)(int16_t)v : (double)v) / KINDS[k].unit, KINDS[k].suffix);
    }
}

// What our own radio hears.
static void stats_rows(const uint8_t *f, int n) {
    char to[40];
    if (n < 14 || f[1] != 1) return;
    row_add("Noise", "%d dBm", number(f + 2, 2));
    if (f[5] == 0x80) row_add("Last signal", "none yet");
    else row_add("Last signal", "%d dBm, %.1f dB", (int8_t)f[4], (int8_t)f[5] / 4.0);
    row_add("Time spent sending", "%s", span(number(f + 6, 4), to));
    row_add("Time spent receiving", "%s", span(number(f + 10, 4), to));
}

// From one place to another, in millionths of a degree. "" when one of them is not set.
static const char *distance(int lat, int lon, int to_lat, int to_lon, char *to) {
    const double DEG = 3.14159265358979 / 180 / 1e6;
    *to = 0;
    if ((!lat && !lon) || (!to_lat && !to_lon)) return to;
    double north = sin((to_lat - lat) * DEG / 2), east = sin(((double)to_lon - lon) * DEG / 2);
    double a = north * north + cos(lat * DEG) * cos(to_lat * DEG) * east * east, km = 2 * 6371 * asin(sqrt(a < 1 ? a : 1));
    double x = cos(to_lat * DEG) * sin(((double)to_lon - lon) * DEG);
    double y = cos(lat * DEG) * sin(to_lat * DEG) - sin(lat * DEG) * cos(to_lat * DEG) * cos(((double)to_lon - lon) * DEG);
    static const char *const WAY[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    const char *way = WAY[(int)floor(atan2(x, y) / 3.14159265358979 * 4 + 8.5) % 8];
    if (km < 1) sprintf(to, "%d m %s", (int)(km * 100 + .5) * 10, way);
    else sprintf(to, km < 10 ? "%.1f km %s" : "%.0f km %s", km, way);
    return to;
}

// A packet the radio heard, from the frame with its raw bytes. "" when it is cut short.
static const char *packet_text(const uint8_t *f, int n, char *to) {
    static const char *const KIND[16] = {"request", "answer", "message", "receipt", "announcement", "channel text", "channel data", "login",
                                         "path", "trace", "part", "search", "other", "other", "other", "other"};
    int route = n > 4 ? f[3] & 3 : 0, at = route % 3 ? 4 : 8;
    *to = 0;
    if (n <= at) return to;
    int len = sprintf(to, "%s, ", KIND[f[3] >> 2 & 15]), hops = f[at] & 63;
    len += route > 1 ? sprintf(to + len, "by path") : sprintf(to + len, "%d hop%s", hops, hops == 1 ? "" : "s");
    sprintf(to + len, ", %.1f dB", (int8_t)f[1] / 4.0);
    return to;
}

// A person or a channel in a link, as MeshCore's own apps share them.
typedef struct {
    int person, kind;
    char name[33];
    uint8_t key[32];
} shared;

static int link_read(const char *text, shared *l) {
    const char *at = strstr(text, "meshcore://"), *p;
    int named = 0, keyed = 0;
    if (!at) return 0;
    at += strlen("meshcore://");
    memset(l, 0, sizeof *l);
    l->kind = 1;
    l->person = !strncmp(at, "contact/add?", 12);
    if (!l->person && strncmp(at, "channel/add?", 12)) return 0;
    for (p = at + 11; *p == '?' || *p == '&'; p += strcspn(p, "& \n")) {
        p++;
        if (!strncmp(p, "name=", 5)) {
            int n = 0;
            for (const char *c = p + 5; *c && !strchr("& \n", *c) && n < 32; c++) {
                uint8_t b = 0;
                if (*c == '%' && unhex(c + 1, &b, 1)) c += 2;
                else b = *c == '+' ? ' ' : (uint8_t)*c;
                l->name[n++] = b < ' ' ? ' ' : (char)b;
            }
            named = n;
        }
        if (!strncmp(p, "secret=", 7) && !l->person) keyed = unhex(p + 7, l->key, 16);
        if (!strncmp(p, "public_key=", 11) && l->person) keyed = unhex(p + 11, l->key, 32);
        if (!strncmp(p, "type=", 5) && p[5] >= '1' && p[5] <= '4') l->kind = p[5] - '0';
    }
    return named && keyed;
}

// `to` has room for 200.
static const char *channel_link(const char *name, const uint8_t key[16], char *to) {
    int n = sprintf(to, "meshcore://channel/add?name=");
    for (; *name; name++) n += sprintf(to + n, isalnum((unsigned char)*name) ? "%c" : "%%%02X", (unsigned char)*name);
    n += sprintf(to + n, "&secret=");
    hex(key, 16, to + n);
    return to;
}
