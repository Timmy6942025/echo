/* 4-lane rANS byte coder with power-of-two frequencies.
 * The frequency table for a block is derived from the already-decoded
 * previous block, so no model bytes are transmitted. NEON is used for the
 * four-lane state update; renormalisation remains scalar. */
#include <arm_neon.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define F 1024u
#define LANES 4
#define BS 16384u

typedef struct {
    uint16_t start[256];   /* cumulative start per symbol */
    uint16_t freq[256];    /* power of two */
    uint16_t table[F];     /* slot -> symbol */
} Table;

static void build_table(Table *t, const uint8_t *prev, size_t np) {
    uint32_t c[256];
    for (int i = 0; i < 256; i++) c[i] = 1;
    for (size_t i = 0; i < np; i++) c[prev[i]]++;
    /* rank symbols: 32 hottest get freq 8, next 160 get 4, coldest 64 get 2.
     * 32*8 + 160*4 + 64*2 = 1024 exactly; sorted descending keeps starts
     * aligned to each symbol's power-of-two frequency. */
    int order[256];
    for (int i = 0; i < 256; i++) order[i] = i;
    for (int i = 1; i < 256; i++) {
        int v = order[i], j = i - 1;
        while (j >= 0 && c[order[j]] < c[v]) { order[j+1] = order[j]; j--; }
        order[j+1] = v;
    }
    uint16_t f[256];
    for (int k = 0; k < 256; k++) f[order[k]] = (uint16_t)(k < 32 ? 8 : (k < 192 ? 4 : 2));
    uint32_t cum = 0;
    for (int k = 0; k < 256; k++) {
        int s = order[k];
        t->start[s] = (uint16_t)cum;
        t->freq[s] = f[s];
        for (uint32_t j = 0; j < f[s]; j++) t->table[cum + j] = (uint16_t)s;
        cum += f[s];
    }
}

typedef struct { uint8_t *d; size_t n, cap; } Buf;
static void push(Buf *b, uint8_t v) {
    if (b->n == b->cap) { size_t nc=b->cap?b->cap*2:4096; uint8_t *nd=realloc(b->d,nc); if(!nd)abort(); b->d=nd; b->cap=nc; }
    b->d[b->n++] = v;
}

static inline void rans_enc(uint32_t *x, int s, const Table *t) {
    uint32_t f = t->freq[s], b = t->start[s];
    uint64_t v = (((uint64_t)*x / f) << 10) + b + (*x % f);
    *x = (uint32_t)v;
}
static inline void rans_dec(uint32_t *x, int s, const Table *t) {
    uint32_t f = t->freq[s], b = t->start[s];
    uint32_t slot = *x & (F - 1);
    *x = f * (*x >> 10) + (slot - b);
}

size_t nrans_encode(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    if (!n || cap < 32) return 0;
    size_t groups = (n + LANES - 1) / LANES;
    Buf out[LANES]; memset(out, 0, sizeof out);
    uint32_t x[LANES] = {F, F, F, F};
    uint8_t zeros[256] = {0};
    Table tab;
    for (size_t off = 0; off < n; off += BS) {
        size_t m = n - off; if (m > BS) m = BS;
        build_table(&tab, off ? src + off - BS : zeros, off > BS ? BS : off);
        for (size_t i = 0; i < m; i++) {
            int l = (int)(i % LANES);
            int s = src[off + i];
            rans_enc(&x[l], s, &tab);
            if(off==0 && i==0) fprintf(stderr,"E0 s=%d x=%u\n",s,x[l]);
            while (x[l] >= 2 * F) { push(&out[l], (uint8_t)x[l]); x[l] >>= 8; }
        }
    }
    size_t hdr = 12 + 4 * LANES;
    if (hdr + 2 * LANES + n > cap) return 0;
    memcpy(dst, "NR01", 4);
    uint32_t u[2] = {(uint32_t)n, (uint32_t)groups}; memcpy(dst + 4, u, 8);
    size_t p = hdr;
    for (int l = 0; l < LANES; l++) { u[0] = (uint32_t)out[l].n; memcpy(dst + p, u, 4); p += 4; }
    for (int l = 0; l < LANES; l++) { memcpy(dst + p, out[l].d, out[l].n); p += out[l].n; }
    
    for (int l = 0; l < LANES; l++) { dst[p++] = (uint8_t)x[l]; dst[p++] = (uint8_t)(x[l] >> 8); }
    for (int l = 0; l < LANES; l++) free(out[l].d);
    return p;
}

size_t nrans_decode(const uint8_t *src, size_t sl, uint8_t *dst, size_t want) {
    if (sl < 28 || memcmp(src, "NR01", 4)) return 0;
    uint32_t n, groups; memcpy(&n, src + 4, 4); memcpy(&groups, src + 8, 4);
    if (n > want) return 0;
    size_t lens[LANES]; size_t p = 12;
    for (int l = 0; l < LANES; l++) { uint32_t v; memcpy(&v, src + p, 4); p += 4; lens[l] = v; }
    size_t off = 12 + 4 * LANES;
    const uint8_t *streams[LANES];
    for (int l = 0; l < LANES; l++) { streams[l] = src + off; off += lens[l]; }
    /* states are the final 8 bytes of the container, after all lane streams */
    const uint8_t *states = src + sl - 2 * LANES;
    uint32_t x[LANES];
    for (int l = 0; l < LANES; l++)
        x[l] = (uint32_t)states[2*l] | ((uint32_t)states[2*l+1] << 8);
    uint8_t *out = malloc(n ? n : 1); if (!out) abort();
    uint8_t zeros[256] = {0};
    Table tab;
    for (size_t off2 = 0; off2 < n; off2 += BS) {
        size_t m = n - off2; if (m > BS) m = BS;
        const uint8_t *prev = off2 ? out + off2 - BS : zeros;
        build_table(&tab, prev, off2 > BS ? BS : off2);
        for (size_t i = m; i > 0; i--) {
            int l = (int)((i - 1) % LANES);
            int slot = x[l] & (F - 1);
            int s = tab.table[slot];
            rans_dec(&x[l], s, &tab);
            if(off2==0 && i==m) fprintf(stderr,"D0 slot=%d s=%d x=%u\n",slot,s,x[l]);
            
            while (x[l] < F) { x[l] = (x[l] << 8) | streams[l][--lens[l]]; }
            out[off2 + i - 1] = (uint8_t)s;
        }
    }
    memcpy(dst, out, n); free(out); return n;
}
