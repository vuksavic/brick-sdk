// Lines, blocks and braille, drawn as rectangles that fill their cell, so they meet in every font.
#include <SDL.h>
#include <string.h>

enum { SHAPE_MAX = 260 };

// U+2500 to U+257F: how each arm of the character looks, two bits each for left, right, up and down.
// 0 none, 1 light, 2 heavy, 3 double. Made from the Unicode names. Dashes are drawn whole, round corners square.
static const unsigned char ARMS[128] = {
    0x05, 0x0a, 0x50, 0xa0, 0x05, 0x0a, 0x50, 0xa0, 0x05, 0x0a, 0x50, 0xa0, 0x44, 0x48, 0x84, 0x88,
    0x41, 0x42, 0x81, 0x82, 0x14, 0x18, 0x24, 0x28, 0x11, 0x12, 0x21, 0x22, 0x54, 0x58, 0x64, 0x94,
    0xa4, 0x68, 0x98, 0xa8, 0x51, 0x52, 0x61, 0x91, 0xa1, 0x62, 0x92, 0xa2, 0x45, 0x46, 0x49, 0x4a,
    0x85, 0x86, 0x89, 0x8a, 0x15, 0x16, 0x19, 0x1a, 0x25, 0x26, 0x29, 0x2a, 0x55, 0x56, 0x59, 0x5a,
    0x65, 0x95, 0xa5, 0x66, 0x69, 0x96, 0x99, 0x6a, 0x9a, 0xa6, 0xa9, 0xaa, 0x05, 0x0a, 0x50, 0xa0,
    0x0f, 0xf0, 0x4c, 0xc4, 0xcc, 0x43, 0xc1, 0xc3, 0x1c, 0x34, 0x3c, 0x13, 0x31, 0x33, 0x5c, 0xf4,
    0xfc, 0x53, 0xf1, 0xf3, 0x4f, 0xc5, 0xcf, 0x1f, 0x35, 0x3f, 0x5f, 0xf5, 0xff, 0x44, 0x41, 0x11,
    0x14, 0x00, 0x00, 0x00, 0x01, 0x10, 0x04, 0x40, 0x02, 0x20, 0x08, 0x80, 0x09, 0x90, 0x06, 0x60
};

static void shape_add(SDL_Rect *out, int *n, int x, int y, int w, int h) {
    if (w > 0 && h > 0 && *n < SHAPE_MAX) out[(*n)++] = (SDL_Rect){x, y, w, h};
}

// Fills `out` for a cell of w x h pixels. Returns how many, 0 for characters that come from a font.
static int shape(uint32_t c, int w, int h, SDL_Rect *out) {
    int n = 0, line = w / 8 + 1;
    if (c >= 0x2500 && c <= 0x257f) {
        int arms = ARMS[c - 0x2500], x = (w - line) / 2, y = (h - line) / 2;
        for (int side = 0; side < 4; side++) {
            int look = arms >> 2 * side & 3, vertical = side > 1;
            int from = side % 2 ? (vertical ? y : x) : 0, to = side % 2 ? (vertical ? h : w) : (vertical ? y : x) + line;
            int across = vertical ? x : y; // where the line lies
            for (int i = 0; i < (look == 3 ? 2 : !!look); i++) {
                int at = look == 3 ? across + (i ? line : -line) : look == 2 ? across - line / 2 : across;
                int thick = look == 2 ? 2 * line : line;
                if (vertical) shape_add(out, &n, at, from, thick, to - from);
                else shape_add(out, &n, from, at, to - from, thick);
            }
        }
    } else if (c >= 0x2580 && c <= 0x259f) {
        static const unsigned char QUARTERS[] = {4, 8, 1, 13, 9, 7, 11, 2, 6, 14}; // ▖▗▘▙▚▛▜▝▞▟: top left 1, right 2, below 4, 8
        int k = (int)(c - 0x2580);
        if (k == 0) shape_add(out, &n, 0, 0, w, h / 2);
        else if (k <= 8) shape_add(out, &n, 0, h * (8 - k) / 8, w, h - h * (8 - k) / 8);
        else if (k <= 15) shape_add(out, &n, 0, 0, w * (16 - k) / 8, h);
        else if (k == 16) shape_add(out, &n, w / 2, 0, w - w / 2, h);
        else if (k <= 19) { // ░▒▓ as dots, one, two or three out of four
            for (int y = 0; y < h; y += line)
                for (int x = 0; x < w; x += line) {
                    int odd = (x / line) % 2 + 2 * ((y / line) % 2);
                    if (odd == 0 || (k > 17 && odd == 3) || (k > 18 && odd == 1))
                        shape_add(out, &n, x, y, x + line > w ? w - x : line, y + line > h ? h - y : line);
                }
        } else if (k == 20) shape_add(out, &n, 0, 0, w, h / 8 + 1);
        else if (k == 21) shape_add(out, &n, w - w / 8 - 1, 0, w / 8 + 1, h);
        else
            for (int q = 0; q < 4; q++)
                if (QUARTERS[k - 22] >> q & 1)
                    shape_add(out, &n, q % 2 ? w / 2 : 0, q / 2 ? h / 2 : 0, q % 2 ? w - w / 2 : w / 2, q / 2 ? h - h / 2 : h / 2);
    } else if (c >= 0x2800 && c <= 0x28ff) {
        static const unsigned char DOT[8] = {0, 2, 4, 1, 3, 5, 6, 7}; // bit to place, counted left to right and down
        int dot = w / 6 + 1;
        for (int bit = 0; bit < 8; bit++)
            if (c >> bit & 1)
                shape_add(out, &n, (DOT[bit] % 2 ? 3 * w / 4 : w / 4) - dot / 2, h * (2 * (DOT[bit] / 2) + 1) / 8 - dot / 2, dot, dot);
    }
    return n;
}
