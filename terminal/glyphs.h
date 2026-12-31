// Characters in one of several fonts, kept as pictures in one texture. A character the font lacks comes from the
// fallback fonts. Works with the SDL_ttf 2.0.14 of the Brick.
#include "shapes.h"
#include <SDL_ttf.h>
#include <stdio.h>

typedef struct {
    const char *name, *file;
    int pixels; // for a pixel font, the size at which one of its pixels is one screen pixel
} font_file;

static const font_file FONTS[] = {
    {"Monaco 9", "fonts/Monaco-9.ttf", 11}, {"Monaco 12", "fonts/Monaco-12.ttf", 15}, {"ProFont 9", "fonts/ProFont-9.ttf", 11},
    {"GohuFont 8", "fonts/GohuFont-8.ttf", 11}, {"SauceCodePro", "fonts/SauceCodePro.ttf", 0}, {"Menlo", "fonts/Menlo.ttf", 0},
    {"SF Mono", "fonts/SFMono.ttf", 0}, {"Courier", "fonts/Courier.ttf", 0}, {"JetBrains Mono", "font.ttf", 0}};
enum { FONT_COUNT = sizeof FONTS / sizeof *FONTS, FONT_SURE = FONT_COUNT - 1, ATLAS = 1024, SLOTS = 4096 };
static const int SMOOTH[] = {20, 24, 28};

static SDL_Renderer *glyph_ren;
static TTF_Font *glyph_fonts[3]; // the chosen one, JetBrains Mono, SauceCodePro
static int cell_w, cell_h, glyph_ascent;
static SDL_Texture *atlas;
static int atlas_columns, atlas_slots, atlas_used, slot_w, slot_h;
static struct { uint32_t c; int slot; } glyph_table[SLOTS]; // by character, open addressing; c is 0 when free

static int font_exists(int font) {
    SDL_RWops *f = SDL_RWFromFile(FONTS[font].file, "rb");
    if (f) SDL_RWclose(f);
    return !!f;
}
static int font_sizes(int font) { return FONTS[font].pixels ? 2 : 3; }
static void font_size_name(int font, int size, char out[16]) {
    snprintf(out, 16, FONTS[font].pixels ? "%dx" : "%d", FONTS[font].pixels ? size + 2 : SMOOTH[size]);
}

static TTF_Font *glyph_load(const char *file, int pixels) {
    TTF_Font *f = TTF_OpenFont(file, pixels);
    if (f) TTF_SetFontHinting(f, TTF_HINTING_NONE); // it would move the squares of the pixel fonts
    return f;
}

// Switches the font and sets cell_w and cell_h. Returns 0, and changes nothing, when the font can't be opened.
static int glyphs_open(int font, int size) {
    int pixels = FONTS[font].pixels ? FONTS[font].pixels * (size + 2) : SMOOTH[size], w = 0;
    TTF_Font *f = glyph_load(FONTS[font].file, pixels);
    if (!f || TTF_GlyphMetrics(f, 'M', NULL, NULL, NULL, NULL, &w) || w < 4) {
        if (f) TTF_CloseFont(f);
        return 0;
    }
    for (int i = 0; i < 3; i++)
        if (glyph_fonts[i]) TTF_CloseFont(glyph_fonts[i]);
    cell_w = w;
    cell_h = TTF_FontAscent(f) - TTF_FontDescent(f); // TTF_FontHeight has one more in old versions
    glyph_ascent = TTF_FontAscent(f);
    glyph_fonts[0] = f;
    glyph_fonts[1] = glyph_load("font.ttf", cell_w * 5 / 3); // both are 0.6 wide
    glyph_fonts[2] = glyph_load("fonts/SauceCodePro.ttf", cell_w * 5 / 3);
    slot_w = 2 * cell_w, slot_h = cell_h + 8;
    atlas_columns = ATLAS / slot_w;
    atlas_slots = atlas_columns * (ATLAS / slot_h);
    atlas_used = 0;
    memset(glyph_table, 0, sizeof glyph_table);
    if (!atlas) {
        atlas = SDL_CreateTexture(glyph_ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, ATLAS, ATLAS);
        SDL_SetTextureBlendMode(atlas, SDL_BLENDMODE_BLEND);
    }
    return 1;
}

static void glyph_utf8(uint32_t c, char out[5]) {
    int n = c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
    out[n] = 0;
    for (int i = n - 1; i > 0; i--, c >>= 6) out[i] = (char)(0x80 | (c & 63));
    out[0] = (char)(n == 1 ? c : (0xf00 >> n & 0xff) | c);
}

static int glyph_slot(uint32_t c) {
    unsigned at = c * 2654435761u % SLOTS;
    while (glyph_table[at].c && glyph_table[at].c != c) at = (at + 1) % SLOTS;
    if (glyph_table[at].c) return glyph_table[at].slot;
    if (atlas_used == atlas_slots) { // full: start over
        memset(glyph_table, 0, sizeof glyph_table);
        atlas_used = 0;
        at = c * 2654435761u % SLOTS;
    }
    int slot = atlas_used++, font = 0;
    glyph_table[at].c = c;
    glyph_table[at].slot = slot;

    // only the icons are above U+FFFF, and SDL_ttf 2.0.14 can't ask for those
    if (c > 0xffff) font = 2;
    else while (font < 3 && !(glyph_fonts[font] && TTF_GlyphIsProvided(glyph_fonts[font], (Uint16)c))) font++;
    if (font == 3 || !glyph_fonts[font]) font = glyph_fonts[1] ? 1 : 0; // a box: Monaco's sign for a missing character is a dot
    char utf8[5];
    glyph_utf8(c, utf8);
    static Uint32 *pixels;
    SDL_Rect to = {slot % atlas_columns * slot_w, slot / atlas_columns * slot_h, slot_w, slot_h};
    pixels = SDL_realloc(pixels, (size_t)(slot_w * slot_h) * 4);
    SDL_memset(pixels, 0, (size_t)(slot_w * slot_h) * 4);
    SDL_Surface *s = TTF_RenderUTF8_Blended(glyph_fonts[font], utf8, (SDL_Color){255, 255, 255, 255});
    int down = font ? glyph_ascent - TTF_FontAscent(glyph_fonts[font]) : 0; // onto the same line
    for (int y = 0; s && y < s->h; y++)
        for (int x = 0; x < s->w && x < slot_w; x++)
            if (y + down >= 0 && y + down < slot_h)
                pixels[(y + down) * slot_w + x] = ((Uint32 *)((char *)s->pixels + y * s->pitch))[x];
    SDL_UpdateTexture(atlas, &to, pixels, slot_w * 4);
    if (s) SDL_FreeSurface(s);
    return slot;
}

static void glyph_draw(uint32_t c, int x, int y, SDL_Color color, int bold) {
    SDL_Rect rects[SHAPE_MAX];
    if (c <= ' ') return;
    int n = shape(c, cell_w, cell_h, rects);
    if (n) {
        for (int i = 0; i < n; i++) rects[i].x += x, rects[i].y += y;
        SDL_SetRenderDrawColor(glyph_ren, color.r, color.g, color.b, 255);
        SDL_RenderFillRects(glyph_ren, rects, n);
        return;
    }
    if (c == 0x2800) return; // empty braille
    int slot = glyph_slot(c);
    SDL_Rect from = {slot % atlas_columns * slot_w, slot / atlas_columns * slot_h, slot_w, slot_h}, to = {x, y, slot_w, slot_h};
    SDL_SetTextureColorMod(atlas, color.r, color.g, color.b);
    SDL_RenderCopy(glyph_ren, atlas, &from, &to);
    to.x++; // bold is drawn twice. More than one apart fills the holes of the small fonts
    if (bold) SDL_RenderCopy(glyph_ren, atlas, &from, &to);
}
