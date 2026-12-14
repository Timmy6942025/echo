/* Single-lane byte rANS — exact port of ryg_rans/rans_byte.h.
 * Fixed shared probability table derived from a seed string -> zero model bytes.
 * Encoder runs in reverse and writes bytes backwards; decoder runs forward.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define SB 16u
#define M (1u << SB)
#define L (1u << 23)

typedef struct { uint32_t f[256], b[256]; uint16_t sym[M]; } Table;

static void build_table(Table *t) {
    static const uint8_t seed[] =
        "the quick brown fox jumps over the lazy dog 0123456789.,\n\"'abcxyz"
        "sensor,temp=,hum=,ok=1\n";
    uint32_t c[256];
    for (int i = 0; i < 256; i++) c[i] = 16;
    for (size_t i = 0; i < sizeof(seed) - 1; i++) c[seed[i]] += 2;
    uint64_t sum = 0;
    for (int i = 0; i < 256; i++) sum += c[i];
    uint32_t f[256], cum = 0;
    int best = 0;
    for (int i = 0; i < 256; i++) {
        f[i] = (uint32_t)((uint64_t)c[i] * M / sum);
        if (f[i] < 1) f[i] = 1;
        cum += f[i];
        if (c[i] > c[best]) best = i;
    }
    f[best] += (uint32_t)(M - cum);
    cum = 0;
    for (int i = 0; i < 256; i++) {
        t->f[i] = f[i]; t->b[i] = cum;
        for (uint32_t j = 0; j < f[i]; j++) t->sym[cum + j] = (uint16_t)i;
        cum += f[i];
    }
}

/* encode: emit 3-header (R1B + u32 n), then byte stream (backwards), then 4 state bytes. */
size_t r1_encode(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    if (!n || cap < 16) return 0;
    Table t; build_table(&t);
    size_t rcap = 4 * n + 16;
    uint8_t *rev = malloc(rcap);
    if (!rev) abort();
    uint32_t x = L;
    /* write bytes backwards into rev buffer */
    uint8_t *ptr = rev + rcap;
    for (size_t i = n; i > 0; i--) {
        uint32_t s = src[i - 1], f = t.f[s];
        uint32_t xmax = ((L >> SB) << 8) * f; /* = 2^15 * f */
        if (x >= xmax) {
            do { *--ptr = (uint8_t)x; x >>= 8; } while (x >= xmax);
        }
        x = ((x / f) << SB) + (x % f) + t.b[s];

    }
    size_t nb = (size_t)(rev + rcap - ptr);
    if (nb + 16 > cap) { free(rev); return 0; }
    memcpy(dst, "R1B1", 4);
    uint32_t u = (uint32_t)n; memcpy(dst + 4, &u, 4);
    u = (uint32_t)nb; memcpy(dst + 8, &u, 4);
    memcpy(dst + 12, ptr, nb);
    size_t p = 12 + nb;
    dst[p++] = (uint8_t)x;
    dst[p++] = (uint8_t)(x >> 8);
    dst[p++] = (uint8_t)(x >> 16);
    dst[p++] = (uint8_t)(x >> 24);
    free(rev);
    return p;
}

size_t r1_decode(const uint8_t *src, size_t sl, uint8_t *dst, size_t want) {
    if (sl < 16 || memcmp(src, "R1B1", 4)) return 0;
    uint32_t n, nb;
    memcpy(&n, src + 4, 4); memcpy(&nb, src + 8, 4);
    if (n > want || 12u + nb + 4u > sl) return 0;
    const uint8_t *st = src + 12;
    uint32_t x = (uint32_t)st[nb] | ((uint32_t)st[nb+1] << 8) |
                 ((uint32_t)st[nb+2] << 16) | ((uint32_t)st[nb+3] << 24);
    size_t pos = 0;
    Table t; build_table(&t);
    uint8_t *out = malloc(n ? n : 1);
    if (!out) abort();
    for (size_t i = 0; i < n; i++) {
        if (x < L) {
            do x = (x << 8) | st[pos++]; while (x < L);
        }
        uint32_t slot = x & (M - 1);
        uint32_t s = t.sym[slot];
        x = t.f[s] * (x >> SB) + slot - t.b[s];
        out[i] = (uint8_t)s;
    }
    memcpy(dst, out, n);
    free(out);
    return n;
}
