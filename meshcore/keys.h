// The keys of channels and regions, and how a message to a channel looks on air. No drawing, no SDL.
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define SEALED 177 // longest result of sealed()

static uint32_t sha_turn(uint32_t x, int n) { return x >> n | x << (32 - n); }

static void sha256_block(uint32_t h[8], const uint8_t *p) {
    static const uint32_t K[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be,
        0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa,
        0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85,
        0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
        0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
        0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    uint32_t w[64], v[8];
    for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 | (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
    for (int i = 16; i < 64; i++)
        w[i] = w[i - 16] + w[i - 7] + (sha_turn(w[i - 15], 7) ^ sha_turn(w[i - 15], 18) ^ w[i - 15] >> 3)
               + (sha_turn(w[i - 2], 17) ^ sha_turn(w[i - 2], 19) ^ w[i - 2] >> 10);
    memcpy(v, h, sizeof v);
    for (int i = 0; i < 64; i++) {
        uint32_t a = v[7] + (sha_turn(v[4], 6) ^ sha_turn(v[4], 11) ^ sha_turn(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + K[i] + w[i];
        uint32_t b = (sha_turn(v[0], 2) ^ sha_turn(v[0], 13) ^ sha_turn(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
        memmove(v + 1, v, 7 * sizeof *v);
        v[4] += a;
        v[0] = a + b;
    }
    for (int i = 0; i < 8; i++) h[i] += v[i];
}

static void sha256(const void *data, size_t n, uint8_t out[32]) {
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    const uint8_t *p = data;
    uint8_t end[128] = {0};
    size_t left = n;
    for (; left >= 64; left -= 64, p += 64) sha256_block(h, p);
    memcpy(end, p, left);
    end[left] = 0x80;
    int size = left < 56 ? 64 : 128;
    for (int i = 0; i < 8; i++) end[size - 1 - i] = (uint8_t)((uint64_t)n * 8 >> 8 * i);
    for (int i = 0; i < size; i += 64) sha256_block(h, end + i);
    for (int i = 0; i < 32; i++) out[i] = (uint8_t)(h[i / 4] >> (24 - i % 4 * 8));
}

static uint8_t aes_double(uint8_t x) { return (uint8_t)(x << 1 ^ (x & 0x80 ? 0x1b : 0)); }

// Encrypts one block in place.
static void aes128(const uint8_t key[16], uint8_t block[16]) {
    static uint8_t swap[256];
    if (!*swap) {
        uint8_t p = 1, q = 1;
        do { // p goes through all values but 0, and q is its inverse
            p ^= aes_double(p);
            q = (uint8_t)(q ^ q << 1);
            q = (uint8_t)(q ^ q << 2);
            q = (uint8_t)(q ^ q << 4);
            if (q & 0x80) q ^= 9;
            int x = q | q << 8;
            swap[p] = (uint8_t)(x ^ x >> 7 ^ x >> 6 ^ x >> 5 ^ x >> 4 ^ 0x63);
        } while (p != 1);
        swap[0] = 0x63;
    }
    uint8_t k[16], s[16], step = 1;
    memcpy(k, key, 16);
    for (int i = 0; i < 16; i++) block[i] ^= k[i];
    for (int round = 1; round <= 10; round++) {
        for (int i = 0; i < 16; i++) s[i] = swap[block[(i + i % 4 * 4) % 16]];
        for (int i = 0; i < 4; i++) k[i] ^= swap[k[12 + (i + 1) % 4]];
        k[0] ^= step;
        step = aes_double(step);
        for (int i = 4; i < 16; i++) k[i] ^= k[i - 4];
        for (int i = 0; i < 16; i++) {
            const uint8_t *c = s + i / 4 * 4;
            uint8_t a = c[i % 4], b = c[(i + 1) % 4];
            if (round < 10) a = (uint8_t)(c[0] ^ c[1] ^ c[2] ^ c[3] ^ a ^ aes_double(a ^ b));
            block[i] = a ^ k[i];
        }
    }
}

// Writes `n` bytes as 2n digits and a 0.
static void hex(const uint8_t *from, int n, char *to) {
    *to = 0;
    for (int i = 0; i < n; i++) sprintf(to + 2 * i, "%02x", from[i]);
}

// Reads 2n digits. Returns 0 when there are fewer.
static int unhex(const char *from, uint8_t *to, int n) {
    for (int i = 0; i < 2 * n; i++) {
        const char *digits = "0123456789abcdef0123456789ABCDEF", *at = from[i] ? strchr(digits, from[i]) : NULL;
        if (!at) return 0;
        to[i / 2] = (uint8_t)(to[i / 2] << 4 | (at - digits) % 16);
    }
    return 1;
}

static void name_key(const char *name, uint8_t key[16]) {
    uint8_t all[32];
    sha256(name, strlen(name), all);
    memcpy(key, all, 16);
}

// The key of a channel that anyone can join by its name. Returns 0 for any other channel.
static int channel_key(const char *name, uint8_t key[16]) {
    if (!strcmp(name, "Public")) return unhex("8b3387e9c5cdea6ac9e5edbaa115cd72", key, 16);
    if (*name != '#' || !name[1]) return 0;
    name_key(name, key);
    return 1;
}

static void region_key(const char *name, uint8_t key[16]) {
    char full[40];
    snprintf(full, sizeof full, "%s%s", *name == '#' ? "" : "#", name);
    name_key(full, key);
}

// What every copy of a message to a channel has on air: a byte for the channel, then the encrypted text.
static int sealed(const uint8_t key[16], uint32_t when, const char *sender, const char *text, uint8_t out[SEALED]) {
    uint8_t plain[SEALED - 1 + 40] = {0}, all[32];
    for (int i = 0; i < 4; i++) plain[i] = (uint8_t)(when >> 8 * i);
    int n = 5 + snprintf((char *)plain + 5, SEALED - 1 - 5, "%s: %s", sender, text);
    if (n > SEALED - 1) n = SEALED - 1;
    n = (n + 15) / 16 * 16;
    sha256(key, 16, all);
    out[0] = all[0];
    memcpy(out + 1, plain, (size_t)n);
    for (int i = 0; i < n; i += 16) aes128(key, out + 1 + i);
    return 1 + n;
}

// When the packet `raw` is the message `seal`, passed on by a repeater: the first byte of its key. Otherwise -1.
static int passed_on(const uint8_t *raw, int n, const uint8_t *seal, int len) {
    if (n < 2 || (raw[0] >> 2 & 15) != 5 || (raw[0] & 3) > 1) return -1;
    int at = raw[0] & 3 ? 1 : 5; // in a region there are four more bytes
    if (at >= n) return -1;
    int count = raw[at] & 63, size = (raw[at] >> 6) + 1, path = at + 1, data = path + count * size;
    if (!count || n != data + 3 + len - 1 || raw[data] != seal[0] || memcmp(raw + data + 3, seal + 1, (size_t)len - 1)) return -1;
    return raw[data - size];
}
