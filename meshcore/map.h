// Where the contacts are, and the outlines under them. No drawing, no SDL. Include chat.h, mesh.h and reply.h first.
// Positions are in millionths of a degree, as the radio has them. Pixels are those of the small picture that
// map_view.h doubles.
#include <math.h>
#include <dirent.h>

#define MAP_W 512
#define MAP_H 356      // the line of help is below
#define MAP_NEAREST 2  // km across the screen
#define MAP_WIDEST 1024
#define MAP_STREETS 16 // the streets of a city are loaded from here on, and dropped when it is more than twice that
#define MAP_FIRST 32   // it opens at least this wide
#define MAP_TAKEN 1600 // marks and names on screen
#define MAP_KM 0.0001112 // in a millionth of a degree of latitude
#define MAP_RAD (3.14159265358979 / 180 / 1e6)

typedef struct { int lat, lon, km; } map_look; // the middle, and how wide
typedef struct { int lat, lon; } map_point;
typedef struct { char kind; int first, n, south, north, west, east; } map_line; // kinds are those of map.py
typedef struct { char kind, name[33]; int lat, lon; } map_town;
typedef struct { int x, y, w, h; } map_box;
typedef struct { int lat, lon, to_lat, to_lon, dashed; } map_leg;

static map_point *map_points;
static map_line *map_lines;
static map_town *map_towns;
static int map_points_n, map_lines_n, map_towns_n;
static unsigned char map_cells[1800][3600]; // tenths of a degree, 1 where there is a fine layer
static int map_areas_n;
typedef struct { char file[300]; map_point low, high; } map_city; // south west and north east
static map_city *map_cities;
static int map_cities_n, map_city_in = -1;        // the one that is loaded, after the lines and towns of map.txt
static int map_own_points, map_own_lines, map_own_towns; // how many of them are from map.txt

static int map_east(int from, int to) { // the short way, also across the date line
    long long d = (long long)to - from;
    return (int)(d > 180000000 ? d - 360000000 : d < -180000000 ? d + 360000000 : d);
}

static double map_km(int lat, int lon, int to_lat, int to_lon) { // good enough to compare and to fit a view
    return hypot((to_lat - lat) * MAP_KM, map_east(lon, to_lon) * MAP_KM * cos(lat * MAP_RAD));
}

static void map_xy(const map_look *l, int lat, int lon, int *x, int *y) {
    double scale = MAP_KM * MAP_W / l->km;
    *x = (int)lround(MAP_W / 2 + map_east(l->lon, lon) * scale * cos(l->lat * MAP_RAD));
    *y = (int)lround(MAP_H / 2 - (lat - l->lat) * scale);
}

static void map_back(const map_look *l, int x, int y, int *lat, int *lon) {
    double scale = MAP_KM * MAP_W / l->km;
    double north = l->lat + (MAP_H / 2 - y) / scale, east = l->lon + (x - MAP_W / 2) / scale / cos(l->lat * MAP_RAD);
    *lat = (int)(north > 85e6 ? 85e6 : north < -85e6 ? -85e6 : north);
    *lon = (int)(east >= 180e6 ? east - 360e6 : east < -180e6 ? east + 360e6 : east);
}

static void map_move(map_look *l, int x, int y) { map_back(l, MAP_W / 2 + x, MAP_H / 2 + y, &l->lat, &l->lon); }

static void map_zoom(map_look *l, int out) {
    l->km = out > 0 ? l->km * 2 : l->km / 2;
    if (l->km > MAP_WIDEST) l->km = MAP_WIDEST;
    if (l->km < MAP_NEAREST) l->km = MAP_NEAREST;
}

// How many pixels a round distance takes, and that distance.
static int map_scale(int km, int *metres) {
    static const int STEP[] = {1, 2, 5};
    int px = 0;
    for (int ten = 100; ten <= 100000; ten *= 10)
        for (int i = 0; i < 3; i++) {
            int wide = (int)((long long)STEP[i] * ten * MAP_W / (km * 1000LL));
            if (wide <= MAP_W / 4) px = wide, *metres = STEP[i] * ten;
        }
    return px;
}

// ---- map.txt

static int map_number(const char **at, double most, int *to) {
    char *end;
    double v = strtod(*at, &end);
    if (end == *at || !(fabs(v) <= most)) return 0; // also nan
    *at = end;
    *to = (int)lround(v * 1e6);
    return 1;
}

static int map_pair(const char **at, map_point *p) {
    return map_number(at, 90, &p->lat) && *(*at)++ == ',' && map_number(at, 180, &p->lon);
}

static void *map_room(void *list, int n, size_t each) { // for one more
    if (n && (n & (n - 1))) return list;
    void *more = realloc(list, (size_t)(n ? 2 * n : 1) * each);
    if (!more) abort();
    return more;
}

static int map_read_line(const char *s) {
    char kind = *s;
    map_point p, q;
    if (!strchr("awrstWBT", kind) || s[1] != ' ') return 0;
    s += 2;
    if (kind == 'a') {
        if (!map_pair(&s, &p) || !map_pair(&s, &q)) return 0;
        for (int i = 0; i < 1800; i++) // the cells whose middle is inside
            for (int j = 0, lat = i * 100000 - 89950000; lat > p.lat && lat < q.lat && j < 3600; j++)
                if (j * 100000 - 179950000 > p.lon && j * 100000 - 179950000 < q.lon) map_cells[i][j] = 1;
        map_areas_n++;
        return 1;
    }
    if (kind == 't' || kind == 'T') {
        if (!map_pair(&s, &p) || *s++ != ' ' || !*s) return 0;
        map_towns = map_room(map_towns, map_towns_n, sizeof *map_towns);
        map_town *t = &map_towns[map_towns_n++];
        t->kind = kind, t->lat = p.lat, t->lon = p.lon;
        snprintf(t->name, sizeof t->name, "%s", s);
        return 1;
    }
    map_line l = {.kind = kind, .first = map_points_n, .south = 90000000, .north = -90000000, .west = 180000000, .east = -180000000};
    for (s += strspn(s, " "); *s; s += strspn(s, " "), l.n++) {
        if (!map_pair(&s, &p) || (*s && *s != ' ')) break;
        map_points = map_room(map_points, map_points_n, sizeof *map_points);
        map_points[map_points_n++] = p;
        if (p.lat < l.south) l.south = p.lat;
        if (p.lat > l.north) l.north = p.lat;
        if (p.lon < l.west) l.west = p.lon;
        if (p.lon > l.east) l.east = p.lon;
    }
    if (*s || l.n < 2) {
        map_points_n = l.first;
        return 0;
    }
    map_lines = map_room(map_lines, map_lines_n, sizeof *map_lines);
    map_lines[map_lines_n++] = l;
    return 1;
}

// Adds a file to what is there. Returns how many lines it could not read, or -1 without a file.
static int map_add(const char *file, int city) {
    char *line = NULL;
    size_t room = 0;
    int bad = 0;
    FILE *f = fopen(file, "r");
    if (!f) return -1;
    while (getline(&line, &room, f) > 0) {
        line[strcspn(line, "\r\n")] = 0;
        if (city && *line == 'a') continue; // map_find_cities has it
        if (*line && *line != '#') bad += !map_read_line(line);
    }
    free(line);
    fclose(f);
    return bad;
}

// The same, in place of what was there.
static int map_read(const char *file) {
    map_points_n = map_lines_n = map_towns_n = map_areas_n = 0;
    map_city_in = -1;
    memset(map_cells, 0, sizeof map_cells);
    int bad = map_add(file, 0);
    map_own_points = map_points_n, map_own_lines = map_lines_n, map_own_towns = map_towns_n;
    return bad;
}

// Looks up which cities there are, and where. Their second line says it.
static void map_find_cities(const char *folder) {
    map_cities_n = 0;
    DIR *d = opendir(folder);
    for (struct dirent *e; d && (e = readdir(d));) {
        char line[100];
        const char *s = line + 2, *end = strrchr(e->d_name, '.');
        map_city c;
        if (*e->d_name == '.' || !end || strcmp(end, ".txt")) continue;
        if (snprintf(c.file, sizeof c.file, "%s/%s", folder, e->d_name) >= (int)sizeof c.file) continue;
        FILE *f = fopen(c.file, "r");
        if (!f) continue;
        int good = fgets(line, sizeof line, f) && fgets(line, sizeof line, f) && !strncmp(line, "a ", 2) && map_pair(&s, &c.low) && map_pair(&s, &c.high);
        fclose(f);
        if (!good) continue;
        map_cities = map_room(map_cities, map_cities_n, sizeof *map_cities);
        map_cities[map_cities_n++] = c;
    }
    if (d) closedir(d);
}

static int map_in_city(int lat, int lon) { // the loaded one
    const map_city *c = &map_cities[map_city_in];
    return lat > c->low.lat && lat < c->high.lat && lon > c->low.lon && lon < c->high.lon;
}

// The fine layer covers this, so the coarse one is not needed.
static int map_fine(int lat, int lon) {
    int i = (lat + 90000000) / 100000, j = (lon + 180000000) / 100000;
    return map_cells[i < 1800 ? i : 1799][j < 3600 ? j : 3599];
}

// Loads the city in view when it is close enough, and drops it when it is far. Of two in view it takes the nearer one.
static void map_city_step(const map_look *l) {
    int want = -1;
    double best = 0;
    map_point low, high;
    map_back(l, 0, MAP_H, &low.lat, &low.lon);
    map_back(l, MAP_W, 0, &high.lat, &high.lon);
    for (int i = 0; i < map_cities_n && l->km <= MAP_STREETS; i++) {
        const map_city *c = &map_cities[i];
        if (c->low.lat > high.lat || c->high.lat < low.lat || c->low.lon > high.lon || c->high.lon < low.lon) continue;
        double far = map_km(l->lat, l->lon, c->low.lat / 2 + c->high.lat / 2, c->low.lon / 2 + c->high.lon / 2);
        if (want < 0 || far < best) want = i, best = far;
    }
    if (want == map_city_in || (want < 0 && l->km <= 2 * MAP_STREETS)) return; // zooming in and out does not load it each time
    map_points_n = map_own_points, map_lines_n = map_own_lines, map_towns_n = map_own_towns;
    map_city_in = want;
    if (want >= 0) map_add(map_cities[want].file, 1);
}

// ---- the contacts

// Strangers choose their position, so it can be anything.
static int map_at(const chat *c, int *lat, int *lon) {
    if (c->channel >= 0 || !c->known) return 0;
    *lat = number(c->card + CARD_LAT, 4);
    *lon = number(c->card + CARD_LON, 4);
    return (*lat || *lon) && *lat >= -90000000 && *lat <= 90000000 && *lon >= -180000000 && *lon <= 180000000;
}

typedef struct { double km; int i; } map_near;
static int map_nearer(const void *a, const void *b) {
    const map_near *x = a, *y = b;
    return x->km != y->km ? (x->km > y->km) - (x->km < y->km) : x->i - y->i;
}

// The contacts with a position, the nearest first. Returns how many.
static int map_sorted(int from_lat, int from_lon, map_near **to) {
    static map_near *list;
    int n = 0, lat, lon;
    map_near *more = realloc(list, (size_t)(chats_n + 1) * sizeof *list);
    if (!more) abort();
    *to = list = more;
    for (int i = 0; i < chats_n; i++)
        if (map_at(&chats[i], &lat, &lon)) list[n++] = (map_near){map_km(from_lat, from_lon, lat, lon), i};
    qsort(list, (size_t)n, sizeof *list, map_nearer);
    return n;
}

// The contact that is the `nth` nearest, and around again after the last. -1 when there is none.
static int map_nth(int lat, int lon, int nth) {
    map_near *list;
    int n = map_sorted(lat, lon, &list);
    return n ? list[nth % n].i : -1;
}

static int map_less(const void *a, const void *b) { return (*(const int *)a > *(const int *)b) - (*(const int *)a < *(const int *)b); }

// The first view: around the middle contact, and wide enough for nine in ten. Ours is where we are, or 0, 0.
// Its `km` is 0 when nobody has a position.
static map_look map_open_look(int our_lat, int our_lon) {
    map_look l = {our_lat, our_lon, MAP_FIRST};
    map_near *list;
    int n = map_sorted(our_lat, our_lon, &list), *all = malloc((size_t)(n + 1) * sizeof *all), lat, lon;
    if (!all) abort();
    for (int axis = 0; axis < 2 && n; axis++) {
        for (int i = 0; i < n; i++) map_at(&chats[list[i].i], &lat, &lon), all[i] = axis ? lon : lat;
        qsort(all, (size_t)n, sizeof *all, map_less);
        *(axis ? &l.lon : &l.lat) = all[n / 2];
    }
    free(all);
    if (!n && !our_lat && !our_lon) l.km = 0;
    if (!n) return l;
    n = map_sorted(l.lat, l.lon, &list);
    while (l.km < MAP_WIDEST && list[(n * 9 + 9) / 10 - 1].km * 1.1 > l.km * (MAP_H / 2.0 / MAP_W)) l.km *= 2;
    return l;
}

// The repeater whose key starts like this. -1 when we know none, or several.
static int map_repeater(const uint8_t *id, int size) {
    int found = -1;
    for (int i = 0; i < chats_n; i++) {
        if (chats[i].channel >= 0 || !chats[i].known || chats[i].kind != 2 || memcmp(chats[i].key, id, (size_t)size)) continue;
        if (found >= 0) return -1;
        found = i;
    }
    return found;
}

// Looks into a packet that the radio heard. Returns how many bytes of its key the repeater it came from has in
// *id, or 0 when it came from no repeater, or does not say which. *from is the key of who announces themselves, or NULL.
static int map_packet(const uint8_t *raw, int n, const uint8_t **id, const uint8_t **from) {
    *from = NULL;
    if (n < 2 || (raw[0] & 3) > 1) return 0; // sent along a path, it lists only the repeaters still ahead
    int at = raw[0] & 3 ? 1 : 5; // in a region there are four more bytes
    if (at >= n) return 0;
    int count = raw[at] & 63, size = (raw[at] >> 6) + 1, data = at + 1 + count * size;
    if (size > 3 || data > n) return 0;
    if ((raw[0] >> 2 & 15) == 4 && n - data >= 100) *from = raw + data; // the key, the time and the signature
    *id = raw + data - size;
    return count ? size : 0;
}

// 0: heard within an hour, 1: within a day, 2: longer ago, or not known. By our own clock and that of our radio.
static int map_age(const chat *c, uint32_t now) {
    uint32_t at = mesh_u32(c->card + CARD_ADVERT) ? mesh_u32(c->card + CARD_HEARD) : 0;
    if (c->heard > (time_t)at) at = (uint32_t)c->heard;
    if (at > now) at = now;
    return now - at < 3600 ? 0 : now - at < 86400 ? 1 : 2;
}

// The way to a contact, in at most 65 legs. One that skips a repeater we can't place is dashed. Returns how many.
static int map_path(const chat *c, int our_lat, int our_lon, map_leg *legs) {
    const uint8_t *path = c->card + CARD_HOPS;
    int count = *path & 63, size = (*path >> 6) + 1, n = 0, gap = 0, lat = our_lat, lon = our_lon, to_lat, to_lon;
    if (*path == 0xff || count * size > 64) return 0;
    for (int i = 0; i <= count; i++) {
        int at = i < count ? map_repeater(path + 1 + i * size, size) : (int)(c - chats);
        if (at < 0 || !map_at(&chats[at], &to_lat, &to_lon)) {
            gap = 1;
            continue;
        }
        if (lat || lon) legs[n++] = (map_leg){lat, lon, to_lat, to_lon, gap};
        lat = to_lat, lon = to_lon, gap = 0;
    }
    return n;
}

// ---- names that don't cover each other

static int map_fits(const map_box *taken, int n, map_box b) {
    if (b.x < 0 || b.y < 0 || b.x + b.w > MAP_W || b.y + b.h > MAP_H) return 0;
    for (int i = 0; i < n; i++)
        if (b.x < taken[i].x + taken[i].w && taken[i].x < b.x + b.w && b.y < taken[i].y + taken[i].h && taken[i].y < b.y + b.h) return 0;
    return 1;
}

static void map_take(map_box *taken, int *n, map_box b) {
    if (*n < MAP_TAKEN) taken[(*n)++] = b;
}

// Finds room for the label of the mark at (x, y): all of it, `w` by `h`, or else only its name, `name_w` by `name_h`.
// Returns 2, 1, or 0 when neither fits.
static int map_place(map_box *taken, int *n, int x, int y, int w, int name_w, int h, int name_h, map_box *b) {
    static const signed char WAY[8][2] = {{1, 0}, {-1, 0}, {1, -1}, {1, 1}, {-1, -1}, {-1, 1}, {0, -1}, {0, 1}};
    for (int all = 1; all >= 0; all--)
        for (int i = 0; i < 8; i++) {
            int dx = WAY[i][0], dy = WAY[i][1], far = dx && dy ? 10 : 14;
            b->w = all ? w : name_w;
            b->h = all ? h : name_h;
            b->x = dx > 0 ? x + far : dx ? x - far - b->w : x - b->w / 2;
            b->y = dy > 0 ? y + far : dy ? y - far - b->h : y - b->h / 2;
            if (!map_fits(taken, *n, *b)) continue;
            map_take(taken, n, *b);
            return 1 + all;
        }
    return 0;
}
