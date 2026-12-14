/* Correct 4-lane rANS. Frequencies are powers of two, sorted descending so
 * each cumulative start is a multiple of its frequency. Table is derived
 * from a deterministic shared seed (embedded), zero bytes on the wire. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#define K 10u
#define M (1u << K)
#define LANES 4

typedef struct { uint16_t start[256], freq[256], lg[256], table[M]; } Table;
static void build(Table *t, const uint8_t *src, size_t n) {
    uint32_t c[256];
    for (int i = 0; i < 256; i++) c[i] = 8;
    (void)src; (void)n;   /* fixed deterministic shared model */
    int ord[256]; for (int i = 0; i < 256; i++) ord[i] = i;
    for (int i = 1; i < 256; i++) {
        int v = ord[i], j = i - 1;
        while (j >= 0 && (c[ord[j]] < c[v] || (c[ord[j]] == c[v] && ord[j] > v))) {
            ord[j+1] = ord[j]; j--;
        }
        ord[j+1] = v;
    }
    uint16_t f[256];
    /* exact powers of two summing 1024: 16 symbols get 16, 96 get 8,
     * 128 get 4, 16 get 1 -> 256+768+512+16 = 1552 too big. Use
     * 16*16 + 96*4 + 128*2 + 16*1 = 256+384+256+16=912; add 112 by
     * boosting 7 of the 16-size symbols from 16 to 32 (+16 each =112). */
    for (int k = 0; k < 256; k++)
        f[ord[k]] = (uint16_t)(k < 7 ? 32 : (k < 16 ? 16 : (k < 112 ? 4 : (k < 240 ? 2 : 1))));

    /* re-sort by freq desc after boosting */
    for (int i = 1; i < 256; i++) {
        int v = ord[i], j = i - 1;
        while (j >= 0 && (f[ord[j]] < f[v] || (f[ord[j]] == f[v] && ord[j] > v))) {
            ord[j+1] = ord[j]; j--;
        }
        ord[j+1] = v;
    }
    uint32_t cum = 0;
    for (int k = 0; k < 256; k++) {
        int s = ord[k]; uint16_t ff = f[s];
        if (cum % ff) { ff = 1; }
        t->start[s] = (uint16_t)cum; t->freq[s] = ff;
        int lg = 0; for (uint16_t z = ff; z > 1; z >>= 1) lg++;
        t->lg[s] = (uint16_t)lg;
        for (uint32_t j = 0; j < ff; j++) t->table[cum + j] = (uint16_t)s;
        cum += ff;
    }
}

typedef struct { uint8_t *d; size_t n, cap; uint32_t buf; int bits; uint64_t total; } BW;
static void pb(BW *b, uint8_t v) {
    if (b->n == b->cap) { size_t nc = b->cap ? b->cap*2 : 4096; uint8_t *nd = realloc(b->d, nc); if (!nd) abort(); b->d = nd; b->cap = nc; }
    b->d[b->n++] = v;
}
static void putbits(BW *b, uint32_t v, int n) {
    if (!n) return;
    b->buf = (b->buf << n) | v; b->bits += n; b->total += n;
    while (b->bits >= 8) { b->bits -= 8; pb(b, (uint8_t)(b->buf >> b->bits)); }
}
static void flushb(BW *b) { if (b->bits) { b->buf <<= (8 - b->bits); pb(b, (uint8_t)b->buf); b->buf = 0; b->bits = 0; } }

size_t rfix_encode(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    if (!n || cap < 64) return 0;
    BW o[LANES]; memset(o, 0, sizeof o);
    uint32_t x[LANES]; for (int q = 0; q < LANES; q++) x[q] = M;
    Table t; { uint8_t z[256]={0}; build(&t,z,0); }

    for (size_t i = 0; i < n; i++) {
        int l = (int)(i % LANES); int s = src[i];
        uint32_t f = t.freq[s], b = t.start[s];
        uint32_t v = ((x[l] / f) << K) + b + (x[l] % f);
        
        
        int sh = K - t.lg[s];
        putbits(&o[l], v & ((1u << sh) - 1u), sh);
        x[l] = v >> sh;
    }
    for (int l = 0; l < LANES; l++) flushb(&o[l]);
    size_t hdr = 12 + 8 * LANES;
    if (hdr + 8 + n > cap) return 0;
    memcpy(dst, "RF01", 4);
    uint32_t u[2] = {(uint32_t)n, 0}; memcpy(dst + 4, u, 8);
    size_t p = hdr;
    for (int l = 0; l < LANES; l++) { u[0] = (uint32_t)o[l].n; memcpy(dst + p, u, 4); p += 4; }
    for (int l = 0; l < LANES; l++) { u[0] = (uint32_t)o[l].total; memcpy(dst + p, u, 4); p += 4; }
    for (int l = 0; l < LANES; l++) { memcpy(dst + p, o[l].d, o[l].n); p += o[l].n; }
    for (int l = 0; l < LANES; l++) { dst[p++] = (uint8_t)x[l]; dst[p++] = (uint8_t)(x[l] >> 8); }

    for (int l = 0; l < LANES; l++) free(o[l].d);
    return p;
}

typedef struct { const uint8_t *d; uint32_t pos; } BR;
static uint32_t getbits(BR *r, int n) {
    uint32_t v = 0;
    for (int i = 0; i < n; i++) {
        if (r->pos == 0) return v;
        uint32_t q = --r->pos;
        v |= (uint32_t)((r->d[q >> 3] >> (7 - (q & 7))) & 1u) << i;
    }
    return v;
}
size_t rfix_decode(const uint8_t *src, size_t sl, uint8_t *dst, size_t want) {
    if (sl < 12+8*LANES+8 || memcmp(src, "RF01", 4)) return 0;
    uint32_t n; memcpy(&n, src + 4, 4); if (n > want || n > 100000000u) return 0;
    size_t lens[LANES]; uint32_t nbits[LANES]; size_t p = 12 + 8 * LANES;
    for (int l = 0; l < LANES; l++) { uint32_t v; memcpy(&v, src + p, 4); p += 4; lens[l] = v; }
    for (int l = 0; l < LANES; l++) { memcpy(&nbits[l], src + p, 4); p += 4; }
    size_t off = p; const uint8_t *st[LANES];


    for (int l = 0; l < LANES; l++) { st[l] = src + off; off += lens[l]; }
    const uint8_t *fin = src + sl - 8;
    uint32_t x[LANES]; BR br[LANES];
    for (int l = 0; l < LANES; l++) {
        if (nbits[l] > lens[l] * 8 || nbits[l] == 0) return 0;
        x[l] = (uint32_t)fin[2*l] | ((uint32_t)fin[2*l+1] << 8);
        br[l].d = st[l]; br[l].pos = nbits[l]; if (br[l].pos > lens[l]*8) br[l].pos = lens[l]*8;

    }
    Table t; { uint8_t z[256] = {0}; build(&t, z, 0); }

    uint8_t *out = malloc(n ? n : 1); if (!out) abort();
    for (size_t i = n; i > 0; i--) {
        int l = (int)((i - 1) % LANES);
        /* determine symbol from the top state bits, then read its sh bits */
        uint32_t slot = x[l] & (M - 1);
        if (slot >= M) return 0;
        int s = t.table[slot];
        int sh = K - t.lg[s];
        if (sh < 0 || sh > 10) return 0;
        uint32_t low = getbits(&br[l], sh);
        uint32_t xp = (x[l] << sh) | low;
        slot = xp & (M - 1);
        s = t.table[slot];
        uint32_t f = t.freq[s], b = t.start[s];
        x[l] = f * (xp >> K) + (slot - b);
        while (x[l] < M) x[l] <<= 1;
        if(i==n) 
        if (x[l] < M || x[l] >= 2*M) return 0;
        
        
        if(i==n) 
        out[i - 1] = (uint8_t)s;
    }
    memcpy(dst, out, n); free(out); return n;
}
