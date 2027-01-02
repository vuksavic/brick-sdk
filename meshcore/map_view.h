// The map of the mesh on screen, and its buttons. Part of main.c. map.h has the sums.
// The look is that of viz1090 by Nathan Matsuda: outlines on black, small square letters, and something moves only
// when there is news. All is drawn small, into `map_canvas`, and then doubled.
#define MAP_RING_MS 600
#define MAP_SPEED 220 // pixels a second while the D-pad is held
#define MAP_DETAIL 64 // km across: the fine layer shows from here on

enum { M_RANGE = 0x262626, M_ROAD = 0x303030, M_CITY_ROAD = 0x484848, M_WATER = 0x505050, M_TOWN = 0x6a6a6a, M_LINE = 0x525252 };
static const Uint8 M_AGE[] = {230, 165, 110}; // a contact, by map_age

static SDL_Texture *map_canvas, *map_ground; // ground: the outlines alone
static TTF_Font *map_font;    // opened by main, before it goes to the folder of the chats
static map_look look;         // km is 0 until the map was open once
static map_look map_drawn;    // what map_ground shows
static int map_picked = -1;   // a contact, as an index into chats
static map_look map_anchor;   // where X counts from
static int map_count;         // how often it was pressed there
static int map_from, map_chat; // the view to go back to, and its chat
static unsigned map_ms;       // the last step of a held D-pad

static void map_color(unsigned rgb) { SDL_SetRenderDrawColor(ren, (Uint8)(rgb >> 16), (Uint8)(rgb >> 8), (Uint8)rgb, 255); }
static unsigned map_gray(int v) { return (unsigned)(v << 16 | v << 8 | v); }

static void map_fill(int x, int y, int w, int h, unsigned rgb) {
    SDL_Rect r = {x, y, w, h};
    map_color(rgb);
    SDL_RenderFillRect(ren, &r);
}

// A string as a white picture. They are kept, because the same names are drawn in every frame while the map moves.
// It is good until the next call.
typedef struct { char str[64]; SDL_Texture *t; int w, h; } map_word;
static map_word *map_string(const char *str) {
    static map_word words[1024];
    unsigned hash = 5381;
    for (const char *p = str; *p; p++) hash = hash * 33 + (unsigned char)*p;
    map_word *m = &words[hash % COUNT(words)];
    if (m->t && !strcmp(m->str, str)) return m;
    SDL_DestroyTexture(m->t); // another one with the same place; NULL is fine
    SDL_Surface *s = TTF_RenderUTF8_Solid(map_font, str, WHITE);
    snprintf(m->str, sizeof m->str, "%s", str);
    m->t = s ? SDL_CreateTextureFromSurface(ren, s) : NULL;
    m->w = s ? s->w : 0, m->h = s ? s->h : 0;
    SDL_FreeSurface(s);
    return m;
}

static int map_wide(const char *str) { return map_string(str)->w; }

static void map_text(int x, int y, unsigned rgb, const char *str) {
    map_word *m = map_string(str);
    if (!m->t) return;
    SDL_SetTextureColorMod(m->t, (Uint8)(rgb >> 16), (Uint8)(rgb >> 8), (Uint8)rgb);
    SDL_RenderCopy(ren, m->t, NULL, &(SDL_Rect){x, y, m->w, m->h});
}

static void map_circle(int x, int y, int r) {
    SDL_Point p[73];
    int n = r < 12 ? 16 : 72;
    for (int i = 0; i <= n; i++) p[i] = (SDL_Point){x + (int)lround(r * cos(i * 6.2831853 / n)), y + (int)lround(r * sin(i * 6.2831853 / n))};
    SDL_RenderDrawLines(ren, p, n + 1);
}

// Returns 0 when something is missing.
static int map_ready(void) {
    if (map_canvas) return 1;
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0"); // doubled pixels stay sharp
    if (!map_font) return fail("map.ttf");
    map_ground = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, MAP_W, MAP_H);
    map_canvas = map_ground ? SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, MAP_W, MAP_H) : NULL;
    if (!map_canvas) return fail("map");
    int bad = map_read("map.txt");
    map_find_cities("cities");
    printf("map.txt: %d lines, %d points, %d towns, %d not read, %d cities\n", map_lines_n, map_points_n, map_towns_n, bad, map_cities_n);
    return 1;
}

// Opens the map, on a contact when `c` is not -1.
static void map_open(int c) {
    int lat, lon;
    if (!map_ready()) return say("The map does not open, see log.txt", "");
    if (!look.km) look = map_open_look(radio.lat, radio.lon);
    if (menu_from != MAP_VIEW) map_from = menu_from, map_chat = open_chat;
    if (c >= 0 && map_at(&chats[c], &lat, &lon)) {
        map_picked = c;
        if (!look.km) look.km = MAP_FIRST;
        look.lat = lat, look.lon = lon;
        map_count = 0;
    }
    depth = -1;
    view = MAP_VIEW;
}

static void map_close(void) {
    view = map_from;
    open_chat = map_chat;
}

// A packet came in: a ring for the repeater it came from, and for who announces themselves.
static void map_heard(const mesh_event *e, unsigned now) {
    const uint8_t *id, *from;
    int size = e->len > 3 ? map_packet(e->data + 3, e->len - 3, &id, &from) : 0, c = size ? map_repeater(id, size) : -1;
    chat *who = e->len > 3 && from ? chat_find(from, -1) : NULL;
    if (c >= 0) chats[c].ring = now | 1, chats[c].heard = time(NULL);
    if (who) who->ring = now | 1;
}

// ---- drawing

static void map_outlines(void) {
    SDL_Point p[256];
    int fine = look.km <= MAP_DETAIL, x, y, lat[2], lon[2];
    map_city_step(&look);
    map_back(&look, 0, MAP_H, &lat[0], &lon[0]);
    map_back(&look, MAP_W, 0, &lat[1], &lon[1]);
    double tiny = MAP_KM * MAP_W / look.km; // pixels in a millionth of a degree
    SDL_SetRenderTarget(ren, map_ground);
    map_color(0);
    SDL_RenderClear(ren);
    for (int pass = 0; pass < 2; pass++) // water over roads
        for (int i = 0; i < map_lines_n; i++) {
            const map_line *l = &map_lines[i];
            int road = l->kind == 'r' || l->kind == 's', small = road || l->kind == 'w';
            if (l->kind == 's' && look.km > MAP_STREETS / 2) continue; // thousands of lines: 30 frames a second on the Brick
            int under = map_city_in >= 0 && i < map_own_lines && l->kind != 'B'; // the city has it finer
            if (road == pass || (small && !fine)) continue;
            if (l->north < lat[0] || l->south > lat[1] || (lon[0] < lon[1] && (l->east < lon[0] || l->west > lon[1]))) continue;
            if ((l->north - l->south) * tiny < 2 && (l->east - l->west) * tiny < 2) continue; // no more than a dot
            map_color(l->kind == 'r' && i >= map_own_lines ? M_CITY_ROAD : road ? M_ROAD : l->kind == 'B' ? M_LINE : M_WATER);
            int n = 0, side = 0;
            for (int j = 0; j < l->n; j++) {
                const map_point *at = &map_points[l->first + j];
                if ((fine && l->kind == 'W' && map_fine(at->lat, at->lon)) || (under && map_in_city(at->lat, at->lon))) { // the fine layer has it
                    if (n > 1) SDL_RenderDrawLines(ren, p, n);
                    n = 0;
                    continue;
                }
                map_xy(&look, at->lat, at->lon, &x, &y);
                int last = side;
                side = (x < 0) | (x >= MAP_W) << 1 | (y < 0) << 2 | (y >= MAP_H) << 3;
                if (n && (side & last)) { // both ends are past the same edge
                    if (n > 1) SDL_RenderDrawLines(ren, p, n);
                    p[0] = (SDL_Point){x, y}, n = 1;
                    continue;
                }
                if (n && j < l->n - 1 && abs(x - p[n - 1].x) + abs(y - p[n - 1].y) < 3) continue; // too close to see
                p[n++] = (SDL_Point){x, y};
                if (n == COUNT(p)) SDL_RenderDrawLines(ren, p, n), p[0] = p[n - 1], n = 1;
            }
            if (n > 1) SDL_RenderDrawLines(ren, p, n);
        }
    map_drawn = look;
}

static void map_dashes(int x, int y, int to_x, int to_y) {
    double far = hypot(to_x - x, to_y - y);
    if (far > 4000) return; // zoomed in so far that it is nowhere near the screen
    for (double at = 0; at < far; at += 7) {
        double end = at + 3 < far ? at + 3 : far;
        SDL_RenderDrawLine(ren, x + (int)((to_x - x) * at / far), y + (int)((to_y - y) * at / far), x + (int)((to_x - x) * end / far), y + (int)((to_y - y) * end / far));
    }
}

static void map_mark(int kind, int x, int y) {
    if (kind == 2) map_circle(x, y, 4);
    else if (kind == 3) SDL_RenderDrawRect(ren, &(SDL_Rect){x - 4, y - 4, 9, 9});
    else if (kind == 4) SDL_RenderDrawLines(ren, (SDL_Point[]){{x - 4, y + 4}, {x, y - 4}, {x + 4, y + 4}, {x - 4, y + 4}}, 4);
    else SDL_RenderDrawLine(ren, x - 3, y - 3, x + 3, y + 3), SDL_RenderDrawLine(ren, x - 3, y + 3, x + 3, y - 3);
}

// The label of a contact in brackets, and a line from it to its mark.
static void map_label(map_box *taken, int *n, int i, int x, int y, uint32_t now) {
    const chat *c = &chats[i];
    char name[CHAT_LINE], far[64] = "", line[2][CHAT_LINE];
    int lat, lon, lines = 0, w, name_w, high = TTF_FontHeight(map_font);
    map_box b;
    chat_wrap(chat_name(c), i == map_picked ? 32 : 18, name);
    map_at(c, &lat, &lon);
    distance(radio.lat, radio.lon, lat, lon, far);
    if (*far) strcpy(line[lines++], far);
    if (c->heard) strcat((char *)span((long)now - (long)c->heard, line[lines++]), " ago");
    else strcpy(line[lines++], last_heard(c->card, now));
    w = name_w = map_wide(name);
    for (int j = 0; j < lines; j++) w = map_wide(line[j]) > w ? map_wide(line[j]) : w;
    int all = map_place(taken, n, x, y, w + 6, name_w + 6, high * (1 + lines) + 3, high + 3, &b);
    if (!all) return;
    unsigned rim = i == map_picked ? 0xffffff : M_LINE;
    int side = b.x > x ? b.x : b.x + b.w <= x ? b.x + b.w - 1 : x, level = b.y > y ? b.y : b.y + b.h <= y ? b.y + b.h - 1 : y;
    map_color(rim);
    SDL_RenderDrawLine(ren, x + (side > x ? 6 : side < x ? -6 : 0), y + (level > y ? 6 : level < y ? -6 : 0), side, level);
    map_fill(b.x, b.y, b.w, b.h, 0);
    map_fill(b.x, b.y, b.w, 1, rim);
    map_fill(b.x, b.y + b.h - 1, b.w, 1, rim);
    map_fill(b.x, b.y, 1, 4, rim), map_fill(b.x + b.w - 1, b.y, 1, 4, rim);
    map_fill(b.x, b.y + b.h - 4, 1, 4, rim), map_fill(b.x + b.w - 1, b.y + b.h - 4, 1, 4, rim);
    map_text(b.x + 3, b.y + 2, i == map_picked ? 0xffffff : map_gray(M_AGE[map_age(c, now)]), name);
    for (int j = 0; all > 1 && j < lines; j++) map_text(b.x + 3, b.y + 2 + high * (j + 1), 0x8a8a8a, line[j]);
}

// A tag at the bottom: its name dark on light, and the value. Returns where the next one starts.
static int map_tag(map_box *taken, int *n, int x, const char *name, const char *value) {
    int a = map_wide(name) + 6, b = map_wide(value) + 6, h = TTF_FontHeight(map_font) + 2, y = MAP_H - h - 3;
    map_fill(x, y, a + b, h, 0xc4c4c4);
    map_fill(x + a, y + 1, b - 1, h - 2, 0);
    map_text(x + 3, y + 1, 0, name);
    map_text(x + a + 3, y + 1, 0xe0e0e0, value);
    map_take(taken, n, (map_box){x - 2, y - 2, a + b + 4, h + 4});
    return x + a + b + 5;
}

static int map_seen(int x, int y) { return x >= 0 && y >= 0 && x < MAP_W && y < MAP_H; }

static void draw_map(void) {
    static map_box taken[MAP_TAKEN];
    static map_near *near;
    map_leg legs[65];
    char line[CHAT_LINE];
    uint32_t now = (uint32_t)time(NULL);
    unsigned ms = SDL_GetTicks();
    int n = 0, x, y, x2, y2, lat, lon, metres = 0, placed = 0, all = 0, heard = 0, ours = radio.lat || radio.lon;
    for (int i = 0; i < chats_n; i++) {
        all += chats[i].channel < 0 && chats[i].known;
        placed += map_at(&chats[i], &lat, &lon);
        heard += chats[i].kind == 2 && chats[i].heard && now - (uint32_t)chats[i].heard < 600;
    }
    if (!look.km) look = map_open_look(radio.lat, radio.lon); // the contacts may come after the map was opened
    if (!look.km) {
        text(small, GREY, 1, 256, 170, all ? "None of your contacts shares a position" : radio.linked ? "No contacts yet" : "No radio");
        text(small, GREY, 1, 256, 190, "Yours: Start, Radio, Position");
        text(small, GREY, 0, 16, 364, "Menu: back");
        return;
    }
    if (memcmp(&look, &map_drawn, sizeof look)) map_outlines();
    SDL_SetRenderTarget(ren, map_canvas);
    SDL_RenderCopy(ren, map_ground, NULL, NULL);

    // without outlines, rings at round distances around us, or around the middle
    int bar = map_scale(look.km, &metres);
    if (!map_lines_n) {
        map_xy(&look, ours ? radio.lat : look.lat, ours ? radio.lon : look.lon, &x, &y);
        map_color(M_RANGE);
        for (int i = 1; i < 12; i++) map_circle(x, y, i * bar);
    }

    // what names must not cover
    map_fill(8, 8, bar, 1, 0xc4c4c4), map_fill(8, 5, 1, 7, 0xc4c4c4), map_fill(8 + bar, 5, 1, 7, 0xc4c4c4);
    sprintf(line, metres < 1000 ? "%d m" : "%d km", metres < 1000 ? metres : metres / 1000);
    map_text(13 + bar, 2, 0xc4c4c4, line);
    map_take(taken, &n, (map_box){0, 0, bar + 18 + map_wide(line), 16});
    sprintf(line, "%d/%d", placed, all);
    x = map_tag(taken, &n, 6, "pos", line);
    sprintf(line, "%d", heard);
    x = map_tag(taken, &n, x, "heard", line);
    sprintf(line, "%d", noise);
    if (noise) map_tag(taken, &n, x, "noise", line);
    if (map_areas_n) { // the fine layer is theirs
        int w = map_wide("© OpenStreetMap");
        map_fill(MAP_W - w - 10, MAP_H - 18, w + 10, 18, 0);
        map_text(MAP_W - w - 6, MAP_H - TTF_FontHeight(map_font) - 4, M_TOWN, "© OpenStreetMap");
        map_take(taken, &n, (map_box){MAP_W - w - 10, MAP_H - 18, w + 10, 18});
    }

    // the path to the picked contact
    if (map_picked >= chats_n || (map_picked >= 0 && !map_at(&chats[map_picked], &lat, &lon))) map_picked = -1;
    int steps = map_picked < 0 ? 0 : map_path(&chats[map_picked], radio.lat, radio.lon, legs);
    for (int i = 0; i < steps; i++) {
        map_xy(&look, legs[i].lat, legs[i].lon, &x, &y);
        map_xy(&look, legs[i].to_lat, legs[i].to_lon, &x2, &y2);
        map_color(0xb0b0b0);
        if (legs[i].dashed) map_dashes(x, y, x2, y2);
        else SDL_RenderDrawLine(ren, x, y, x2, y2);
    }

    // the picked one is off the screen: an arrow at the edge
    if (map_picked >= 0 && map_at(&chats[map_picked], &lat, &lon) && (map_xy(&look, lat, lon, &x, &y), !map_seen(x, y))) {
        double dx = x - MAP_W / 2.0, dy = y - MAP_H / 2.0, far = hypot(dx, dy);
        double side = (MAP_W / 2.0 - 14) / fabs(dx), up = (MAP_H / 2.0 - 28) / fabs(dy), k = side < up ? side : up;
        int tip_x = (int)(MAP_W / 2.0 + dx * k), tip_y = (int)(MAP_H / 2.0 + dy * k);
        dx *= 12 / far, dy *= 12 / far;
        map_color(0xffffff);
        SDL_RenderDrawLines(ren, (SDL_Point[]){{tip_x - (int)(dx - dy / 2), tip_y - (int)(dy + dx / 2)}, {tip_x, tip_y}, {tip_x - (int)(dx + dy / 2), tip_y - (int)(dy - dx / 2)}, {tip_x - (int)(dx - dy / 2), tip_y - (int)(dy + dx / 2)}}, 4);
        map_take(taken, &n, (map_box){tip_x - 14, tip_y - 14, 28, 28});
    }

    // the marks, then their labels: the picked one first, then who was heard last
    if (ours) {
        map_xy(&look, radio.lat, radio.lon, &x, &y);
        map_fill(x - 5, y, 11, 1, 0xffffff), map_fill(x, y - 5, 1, 11, 0xffffff);
        map_take(taken, &n, (map_box){x - 6, y - 6, 13, 13});
    }
    map_near *more = realloc(near, (size_t)(chats_n + 1) * sizeof *near);
    if (!more) abort();
    near = more;
    int shown = 0;
    for (int i = 0; i < chats_n; i++) {
        if (!map_at(&chats[i], &lat, &lon)) continue;
        map_xy(&look, lat, lon, &x, &y);
        int age = (int)(ms - chats[i].ring);
        if (age < 0) age = 0;
        if (chats[i].ring && age < MAP_RING_MS) {
            map_color(map_gray(230 - 200 * age / MAP_RING_MS));
            if (x > -60 && y > -60 && x < MAP_W + 60 && y < MAP_H + 60) map_circle(x, y, 6 + 44 * age / MAP_RING_MS);
        } else chats[i].ring = 0;
        if (!map_seen(x, y)) continue;
        map_color(i == map_picked ? 0xffffff : map_gray(M_AGE[map_age(&chats[i], now)]));
        map_mark(chats[i].kind, x, y);
        if (i == map_picked) SDL_RenderDrawRect(ren, &(SDL_Rect){x - 7, y - 7, 15, 15});
        map_take(taken, &n, (map_box){x - 6, y - 6, 13, 13});
        uint32_t at = mesh_u32(chats[i].card + CARD_HEARD);
        near[shown++] = (map_near){i == map_picked ? -1e18 : -(double)(chats[i].heard > (time_t)at ? (uint32_t)chats[i].heard : at), i};
    }
    qsort(near, (size_t)shown, sizeof *near, map_nearer);
    for (int i = 0; i < shown; i++) {
        map_at(&chats[near[i].i], &lat, &lon);
        map_xy(&look, lat, lon, &x, &y);
        map_label(taken, &n, near[i].i, x, y, now);
    }

    // towns where there is room left, the large ones first as in the file
    int fine = look.km <= MAP_DETAIL, low[2], high[2];
    map_back(&look, 0, MAP_H, &low[0], &low[1]);
    map_back(&look, MAP_W, 0, &high[0], &high[1]);
    for (int coarse = fine ? 0 : 1; coarse < 2; coarse++)
        for (int i = 0, names = 0; i < map_towns_n && names < 30; i++) {
            const map_town *t = &map_towns[i];
            if (t->lat < low[0] || t->lat > high[0] || (low[1] < high[1] && (t->lon < low[1] || t->lon > high[1]))) continue;
            if ((t->kind == 'T') != coarse || (fine && coarse && map_fine(t->lat, t->lon))) continue;
            map_xy(&look, t->lat, t->lon, &x, &y);
            if (!map_seen(x, y)) continue;
            chat_wrap(t->name, 32, line);
            map_box b = {x - map_wide(line) / 2 - 2, y - TTF_FontHeight(map_font) / 2, map_wide(line) + 4, TTF_FontHeight(map_font)};
            if (!map_fits(taken, n, b)) continue;
            map_take(taken, &n, b);
            map_fill(b.x, b.y, b.w, b.h, 0);
            map_text(b.x + 2, b.y, M_TOWN, line);
            names++;
        }

    SDL_SetRenderTarget(ren, NULL);
    SDL_RenderCopy(ren, map_canvas, NULL, &(SDL_Rect){0, 0, MAP_W * 2, MAP_H * 2});
    text(small, *problem ? WHITE : GREY, 0, 16, 364, *problem ? problem : map_picked < 0 ? "X: pick  L1 R1: zoom  D-pad: move  Menu: back" : "A: open  Y: options  X: next  L1 R1: zoom  Menu: back");
}

// ---- buttons

// Returns 1 when there is something new to draw.
static int map_step(unsigned held, unsigned pressed, unsigned now) {
    int lat, lon, x = !!(held & D9_R) - !!(held & D9_L), y = !!(held & D9_D) - !!(held & D9_U), news = !!pressed;
    for (int i = 0; i < chats_n && !news; i++) news = !!chats[i].ring; // a ring spreads
    if (pressed & D9_B) return map_close(), 1;
    if (!look.km) return news;
    if (x || y) { // moves as far in a slow frame as in two fast ones
        unsigned ms = map_ms && now - map_ms < 100 ? now - map_ms : 16;
        int by = (int)(MAP_SPEED * ms / 1000);
        map_move(&look, x * by, y * by);
        map_count = 0;
        news = 1;
    }
    map_ms = x || y ? now | 1 : 0;
    if (pressed & (D9_L1 | D9_R1)) map_zoom(&look, pressed & D9_L1 ? 1 : -1);
    if (pressed & D9_X) {
        if (!map_count) map_anchor = look;
        map_picked = map_nth(map_anchor.lat, map_anchor.lon, map_count++);
        if (map_picked >= 0 && map_at(&chats[map_picked], &lat, &lon)) {
            map_xy(&look, lat, lon, &x, &y);
            if (!map_seen(x, y)) look.lat = lat, look.lon = lon;
        }
    }
    if (map_picked >= 0 && (pressed & D9_A)) show_chat(map_picked);
    else if (map_picked >= 0 && (pressed & D9_Y)) open_chat = map_picked, page_open(OPTIONS);
    return news;
}
