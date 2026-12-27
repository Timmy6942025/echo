#include "aurora3.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdio.h>

static int g_fast = 0;
static int g_small = 0;
static int g_small46 = 0;
static int g_small27 = 0;
static int g_small_force = -1;

#define A3_MAGIC      0x33525541u   /* "AUR3" */
#define A3_MAXLEN     4096u
#define A3_MINMATCH   4u
#define A3_LITRUN_SYMS 18u
#define A3_LEN_SYMS   64u
#define A3_DIST_SYMS  128u
#define A3_MAX_NCTX   256u
#define A3_MAX_RAW    65536u
#define A3_MAX_DCTX   128u
#define A3_MAX_LENCTX 64u
#define A3_MAX_RUNCTX 32u
#define A3_RING       8192u
#define A3_RING_MASK  (A3_RING - 1u)
#define A3_SRING      512u
#define A3_SRING_MASK (A3_SRING - 1u)
#define A3_LRING      4096u
#define A3_LRING_MASK (A3_LRING - 1u)
#define A3_CHUNK      1024u
#define A3_INF        0xFFFFFFFFu
#define A3_NIL        0xFFFFFFFFu
#define A3_SEQ_BITS   9u
#define A3_SEQ_SIZE   (1u << A3_SEQ_BITS)

typedef struct {
    uint8_t nctx_log2;
    uint8_t ndctx;
    uint8_t raw_sel;
    uint8_t ctx_fixed;
    uint8_t shared_bm;
    uint8_t lit_bits_sel;
    uint8_t lenctx_mode;
    uint8_t runctx_mode;
    uint16_t ntables;
    uint8_t fine;
    uint8_t variant;
} A3Cfg;
static const A3Cfg a3_small_cfgs[21] = {
    { 4, 1, 2, 1, 1, 0, 0, 0, 16, 0, 0 },
    { 4, 1, 1, 1, 1, 0, 0, 0, 16, 0, 0 },
    { 4, 1, 2, 1, 1, 0, 0, 0, 8, 0, 0 },
    { 4, 1, 1, 1, 1, 0, 0, 0, 8, 0, 0 },
    { 4, 1, 2, 1, 1, 0, 0, 0, 4, 0, 0 },
    { 4, 1, 1, 1, 1, 0, 0, 0, 4, 0, 0 },
    { 4, 1, 2, 1, 1, 0, 0, 0, 2, 0, 0 },
    { 4, 1, 1, 1, 1, 0, 0, 0, 2, 0, 0 },
    { 4, 1, 2, 1, 1, 0, 0, 0, 1, 0, 0 },
    { 4, 1, 1, 1, 1, 0, 0, 0, 1, 0, 0 },
    { 3, 1, 2, 1, 1, 0, 0, 0, 8, 0, 0 },
    { 3, 1, 1, 1, 1, 0, 0, 0, 8, 0, 0 },
    { 3, 1, 2, 1, 1, 0, 0, 0, 4, 0, 0 },
    { 3, 1, 1, 1, 1, 0, 0, 0, 4, 0, 0 },
    { 3, 1, 2, 1, 1, 0, 0, 0, 2, 0, 0 },
    { 3, 1, 1, 1, 1, 0, 0, 0, 2, 0, 0 },
    { 2, 1, 2, 1, 1, 0, 0, 0, 4, 0, 0 },
    { 2, 1, 1, 1, 1, 0, 0, 0, 4, 0, 0 },
    { 2, 1, 2, 1, 1, 0, 0, 0, 2, 0, 0 },
    { 2, 1, 1, 1, 1, 0, 0, 0, 2, 0, 0 },
    { 2, 1, 22, 1, 1, 0, 0, 0, 4, 0, 0 },
};
static const A3Cfg a3_small27_cfgs[2] = {
    { 4, 1, 27, 0, 1, 0, 0, 0, 16, 0, 0 },
    { 3, 1, 27, 0, 1, 0, 0, 0, 8, 0, 0 },
};
static const uint8_t a3_small_order[20] = { 16, 10, 0, 17, 11, 1, 18, 19, 12, 13, 2, 3, 4, 5, 14, 15, 6, 7, 8, 9 };
static const uint8_t a3_small46_order[21] = { 20, 16, 10, 0, 17, 11, 1, 18, 19, 12, 13, 2, 3, 4, 5, 14, 15, 6, 7, 8, 9 };
static int a3_small_rank_n(const A3Cfg *c, const uint8_t *order, int n) {
    for (int i = 0; i < n; i++) {
        const A3Cfg *nc = &a3_small_cfgs[order[i]];
        if (c->nctx_log2 == nc->nctx_log2 && c->ndctx == nc->ndctx && c->raw_sel == nc->raw_sel &&
            c->ctx_fixed == nc->ctx_fixed && c->shared_bm == nc->shared_bm && c->lit_bits_sel == nc->lit_bits_sel &&
            c->lenctx_mode == nc->lenctx_mode && c->runctx_mode == nc->runctx_mode &&
            c->ntables == nc->ntables && c->fine == nc->fine)
            return i;
    }
    return 99;
}
static int a3_small_rank(const A3Cfg *c) { return a3_small_rank_n(c, a3_small_order, 20); }
static int a3_small46_rank(const A3Cfg *c) { return a3_small_rank_n(c, a3_small46_order, 21); }

typedef struct {
    uint8_t litrun_len[A3_MAX_RUNCTX][A3_LITRUN_SYMS];
    uint16_t litrun_code[A3_MAX_RUNCTX][A3_LITRUN_SYMS];
    uint8_t len_len[A3_MAX_LENCTX][A3_LEN_SYMS];
    uint16_t len_code[A3_MAX_LENCTX][A3_LEN_SYMS];
    uint8_t dist_len[A3_MAX_DCTX][A3_DIST_SYMS];
    uint16_t dist_code[A3_MAX_DCTX][A3_DIST_SYMS];
    uint8_t lit_len[A3_MAX_NCTX][256];
    uint16_t lit_code[A3_MAX_NCTX][256];
    uint8_t cmap[A3_MAX_RAW];
    uint8_t lit_ctx_lut[256];
    uint16_t ntables;
    uint8_t lit_tabmap[A3_MAX_NCTX];
    uint8_t lit_tabrep[A3_MAX_NCTX];
    uint16_t run_freq[A3_MAX_RUNCTX][A3_LITRUN_SYMS];
    uint16_t len_freq[A3_MAX_LENCTX][A3_LEN_SYMS];
    uint16_t dist_freq[A3_MAX_DCTX][A3_DIST_SYMS];
    uint8_t rans_use;
    uint8_t litlen_rans;
    uint8_t bm_all;
    uint8_t bm_range;
    uint8_t bm_min, bm_max;
    uint8_t bm_bits[32];
    uint8_t litlen_len[12];
    uint16_t litlen_freq[12];
    uint16_t litlen_rsz;
    uint8_t litlen_delta;
    uint8_t litlen_dlen[23];
    uint16_t litlen_dbytes;
    uint8_t litlen_sparse;
    uint16_t litlen_snz[A3_MAX_NCTX];
    uint16_t litlen_srsz;
    uint8_t litlen_sbits[65536];
    uint8_t cmap_rans;
    uint8_t cmap_cond;
    uint8_t lit_adapt;
    uint16_t cmap_freq[A3_MAX_NCTX];
    uint16_t cmap_rsz;
    A3Cfg cfg;
    uint32_t nctx, nrunctx, nlenctx, lit_bits;
} Tables;

typedef struct { uint32_t litrun, mlen, dist; } Token;

typedef struct {
    uint32_t raw_sel;
    uint32_t raw_size;
    uint32_t total_nz;
    uint32_t *nz_off;
    uint8_t *nz_sym;
    uint32_t *nz_cnt;
    uint64_t *rmass;
    int valid;
} A3LitNz;

typedef struct {
    uint32_t *lit_raw;
    uint32_t raw_size;
    uint32_t litrun[A3_MAX_RUNCTX][A3_LITRUN_SYMS];
    uint32_t len[A3_MAX_LENCTX][A3_LEN_SYMS];
    uint32_t dist[A3_MAX_DCTX][A3_DIST_SYMS];
    uint64_t ex_run, ex_len, ex_dist;
    const A3LitNz *nz;
} Stats;

typedef struct {
    uint32_t lit[A3_MAX_NCTX][256];
    uint32_t len[A3_MAX_LENCTX][A3_MAXLEN + 1];
    uint32_t dist[A3_MAX_DCTX][A3_DIST_SYMS];
    uint32_t lit_amort;
    uint32_t run0[A3_MAX_RUNCTX];
} Prices;

/* ------------------------------------------------------------------ */
/* bit writer                                                          */
/* ------------------------------------------------------------------ */
typedef struct { uint8_t *p, *end; uint64_t buf; uint32_t nbits; int err; } BW;
static inline void bw_init(BW *w, uint8_t *p, uint8_t *end) {
    w->p = p; w->end = end; w->buf = 0; w->nbits = 0; w->err = 0;
}
static inline void bw_put(BW *w, uint32_t v, uint32_t n) {
    if (n == 0) return;
    if (n < 32) v &= (1u << n) - 1u;
    w->buf |= (uint64_t)v << w->nbits;
    w->nbits += n;
    if (w->nbits >= 32) {
        if (w->p + 4 > w->end) { w->err = 1; return; }
        memcpy(w->p, &w->buf, 4);
        w->p += 4;
        w->buf >>= 32;
        w->nbits -= 32;
    }
}
static inline void bw_flush(BW *w) {
    while (w->nbits > 0) {
        if (w->p >= w->end) { w->err = 1; return; }
        *w->p++ = (uint8_t)(w->buf & 0xFF);
        w->buf >>= 8;
        w->nbits = w->nbits > 8 ? w->nbits - 8 : 0;
    }
}
typedef struct { uint64_t low; uint32_t range; uint8_t *p, *end; uint8_t cache; uint64_t cache_size; int err; } A3RCEnc;
static void a3rc_shift_low(A3RCEnc *e) {
    if ((uint32_t)e->low < 0xFF000000u || (e->low >> 32) != 0) {
        uint8_t temp = e->cache;
        do {
            if (e->p >= e->end) { e->err = 1; return; }
            *e->p++ = (uint8_t)(temp + (uint8_t)(e->low >> 32)); temp = 0xFF;
        } while (--e->cache_size != 0);
        e->cache = (uint8_t)((uint32_t)e->low >> 24);
    }
    e->cache_size++;
    e->low = (uint32_t)e->low << 8;
}
static void a3rc_enc_init(A3RCEnc *e, uint8_t *p, uint8_t *end) { e->low = 0; e->range = 0xFFFFFFFFu; e->p = p; e->end = end; e->cache = 0; e->cache_size = 1; e->err = 0; }
static inline void a3rc_enc_bit(A3RCEnc *e, uint16_t *prob, uint32_t bit) {
    uint32_t p = *prob;
    uint32_t bound = (e->range >> 11) * p;
    if (!bit) { e->range = bound; *prob = (uint16_t)(p + ((2048 - p) >> 5)); }
    else { e->low += bound; e->range -= bound; *prob = (uint16_t)(p - (p >> 5)); }
    while (e->range < (1u << 24)) { e->range <<= 8; a3rc_shift_low(e); }
}
static void a3rc_enc_flush(A3RCEnc *e) { for (int i = 0; i < 5; i++) a3rc_shift_low(e); }

/* ------------------------------------------------------------------ */
/* huffman                                                             */
/* ------------------------------------------------------------------ */
static inline int heap_less(const uint64_t *w, int a, int b) {
    return w[a] < w[b] || (w[a] == w[b] && a < b);
}
static inline void heap_push(int *h, int *hn, const uint64_t *w, int v) {
    int i = (*hn)++;
    h[i] = v;
    while (i) {
        int p = (i - 1) >> 1;
        if (!heap_less(w, h[i], h[p])) break;
        int t = h[i]; h[i] = h[p]; h[p] = t; i = p;
    }
}
static inline int heap_pop(int *h, int *hn, const uint64_t *w) {
    int r = h[0];
    h[0] = h[--(*hn)];
    int i = 0;
    for (;;) {
        int l = 2 * i + 1, rr = l + 1, s = i;
        if (l < *hn && heap_less(w, h[l], h[s])) s = l;
        if (rr < *hn && heap_less(w, h[rr], h[s])) s = rr;
        if (s == i) break;
        int t = h[i]; h[i] = h[s]; h[s] = t; i = s;
    }
    return r;
}
__attribute__((optimize("Os"))) static void huff_lengths(const uint32_t *freq, int n, int maxlen, uint8_t *lens) {
    if (n <= 0) return;
    int used = 0, only = -1;
    for (int i = 0; i < n; i++) if (freq[i]) { used++; only = i; }
    memset(lens, 0, (size_t)n);
    if (used == 0) { lens[0] = 1; return; }
    if (used == 1) { lens[only] = 1; return; }

    uint64_t w[2 * 256];
    int parent[2 * 256];
    int heap[2 * 256], hn = 0;
    for (int i = 0; i < n; i++) {
        if (freq[i]) {
            w[i] = freq[i]; parent[i] = -1;
            heap_push(heap, &hn, w, i);
        }
    }
    int next = n;
    while (hn > 1) {
        int a = heap_pop(heap, &hn, w);
        int b = heap_pop(heap, &hn, w);
        w[next] = w[a] + w[b];
        parent[next] = -1;
        parent[a] = parent[b] = next;
        heap_push(heap, &hn, w, next);
        next++;
    }
    int maxd = 0;
    for (int i = 0; i < n; i++) {
        if (!freq[i]) continue;
        int d = 0, p = i;
        while (parent[p] != -1) { d++; p = parent[p]; }
        lens[i] = (uint8_t)d;
        if (d > maxd) maxd = d;
    }
    if (maxd <= maxlen) return;

    for (int i = 0; i < n; i++)
        if (lens[i] > maxlen) lens[i] = (uint8_t)maxlen;
    uint64_t kraft = 0;
    for (int i = 0; i < n; i++)
        if (lens[i]) kraft += (uint64_t)1 << (maxlen - lens[i]);
    const uint64_t target = (uint64_t)1 << maxlen;

    while (kraft > target) {
        int best = -1;
        for (int i = 0; i < n; i++) {
            if (!freq[i] || lens[i] >= maxlen) continue;
            if (best < 0 || freq[i] < freq[best] ||
                (freq[i] == freq[best] && lens[i] > lens[best])) best = i;
        }
        if (best < 0) break;
        kraft -= (uint64_t)1 << (maxlen - lens[best] - 1);
        lens[best]++;
    }
    while (kraft < target) {
        int best = -1;
        for (int i = 0; i < n; i++) {
            if (!freq[i] || lens[i] <= 1) continue;
            uint64_t add = (uint64_t)1 << (maxlen - lens[i] + 1);
            if (add > target - kraft) continue;
            if (best < 0 || freq[i] > freq[best] ||
                (freq[i] == freq[best] && lens[i] < lens[best])) best = i;
        }
        if (best < 0) break;
        kraft += (uint64_t)1 << (maxlen - lens[best] + 1);
        lens[best]--;
    }
}

static const uint8_t a3_rev8_tab[256] = { 0,128,64,192,32,160,96,224,16,144,80,208,48,176,112,240,8,136,72,200,40,168,104,232,24,152,88,216,56,184,120,248,4,132,68,196,36,164,100,228,20,148,84,212,52,180,116,244,12,140,76,204,44,172,108,236,28,156,92,220,60,188,124,252,2,130,66,194,34,162,98,226,18,146,82,210,50,178,114,242,10,138,74,202,42,170,106,234,26,154,90,218,58,186,122,250,6,134,70,198,38,166,102,230,22,150,86,214,54,182,118,246,14,142,78,206,46,174,110,238,30,158,94,222,62,190,126,254,1,129,65,193,33,161,97,225,17,145,81,209,49,177,113,241,9,137,73,201,41,169,105,233,25,153,89,217,57,185,121,249,5,133,69,197,37,165,101,229,21,149,85,213,53,181,117,245,13,141,77,205,45,173,109,237,29,157,93,221,61,189,125,253,3,131,67,195,35,163,99,227,19,147,83,211,51,179,115,243,11,139,75,203,43,171,107,235,27,155,91,219,59,187,123,251,7,135,71,199,39,167,103,231,23,151,87,215,55,183,119,247,15,143,79,207,47,175,111,239,31,159,95,223,63,191,127,255 };
static inline uint32_t rev_bits(uint32_t v, int n) {
#if defined(__aarch64__)
    uint32_t r_;
    __asm__("rbit %w0, %w1" : "=r"(r_) : "r"(v));
    return r_ >> (32 - n);
#else
    if (n <= 8) return (uint32_t)a3_rev8_tab[v & 255u] >> (8 - n);
    return ((uint32_t)a3_rev8_tab[v & 255u] << (n - 8)) | ((uint32_t)a3_rev8_tab[(v >> 8) & 255u] >> (16 - n));
#endif
}
static inline __attribute__((always_inline)) void huff_codes(const uint8_t *lens, int n, uint16_t *codes) {
    uint16_t bl[16];
    memset(bl, 0, sizeof bl);
    for (int i = 0; i < n; i++) bl[lens[i]]++;
    bl[0] = 0;
    uint32_t nextc[16], code = 0;
    for (int b = 1; b <= 15; b++) { code = (code + (uint32_t)bl[b - 1]) << 1; nextc[b] = code; }
    for (int i = 0; i < n; i++) {
        int l = lens[i];
        codes[i] = l ? (uint16_t)rev_bits(nextc[l]++, l) : 0;
    }
}
static inline __attribute__((always_inline)) void huff_codes_sparse(const uint8_t *lens, const uint8_t *idx, uint32_t m, uint16_t *codes) {
    uint16_t bl[16];
    memset(bl, 0, sizeof bl);
    for (uint32_t j = 0; j < m; j++) bl[lens[idx[j]]]++;
    bl[0] = 0;
    uint32_t nextc[16], code = 0;
    for (int b = 1; b <= 15; b++) { code = (code + (uint32_t)bl[b - 1]) << 1; nextc[b] = code; }
    for (uint32_t j = 0; j < m; j++) {
        uint32_t i = idx[j];
        int l = lens[i];
        codes[i] = l ? (uint16_t)rev_bits(nextc[l]++, l) : 0;
    }
}
static inline __attribute__((always_inline)) void huff_codes_tused(const uint8_t *lens, const uint8_t *idx, uint32_t m, const uint16_t *bl, uint16_t *codes) {
    uint32_t nextc[16], code = 0;
    for (int b = 1; b <= 15; b++) { code = (code + (uint32_t)bl[b - 1]) << 1; nextc[b] = code; }
    for (uint32_t j = 0; j < m; j++) {
        uint32_t i = idx[j];
        int l = lens[i];
        codes[i] = (uint16_t)rev_bits(nextc[l]++, l);
    }
}
static inline __attribute__((always_inline)) void huff_codes_counts(const uint8_t *lens, const uint8_t *idx, uint32_t m, const uint16_t *bl, uint16_t *codes) {
    uint32_t nextc[16], code = 0;
    for (int b = 1; b <= 15; b++) { code = (code + (uint32_t)bl[b - 1]) << 1; nextc[b] = code; }
    if (idx) {
        for (uint32_t j = 0; j < m; j++) {
            uint32_t i = idx[j];
            int l = lens[i];
            codes[i] = l ? (uint16_t)rev_bits(nextc[l]++, l) : 0;
        }
    } else {
        for (uint32_t i = 0; i < m; i++) {
            int l = lens[i];
            codes[i] = l ? (uint16_t)rev_bits(nextc[l]++, l) : 0;
        }
    }
}
static inline void fill16(uint16_t *p, uint32_t n, uint16_t v) {
    uint64_t w = (uint64_t)v * 0x0001000100010001ULL;
    uint32_t i = 0;
#if defined(__aarch64__)
    for (; i + 32 <= n; i += 32) {
        __asm__ volatile("stp %0, %0, [%1]\n\tstp %0, %0, [%1, #16]\n\tstp %0, %0, [%1, #32]\n\tstp %0, %0, [%1, #48]"
                         :: "r"(w), "r"(p + i) : "memory");
    }
    for (; i + 8 <= n; i += 8) {
        __asm__ volatile("stp %0, %0, [%1]" :: "r"(w), "r"(p + i) : "memory");
    }
#endif
    for (; i + 4 <= n; i += 4) memcpy(p + i, &w, 8);
    for (; i < n; i++) p[i] = v;
}
static inline void a3_fill16pat(uint16_t *tab, uint64_t w0, uint64_t w1) {
    for (int i = 0; i < 128; i += 2) {
        memcpy(tab + i * 4, &w0, 8);
        memcpy(tab + (i + 1) * 4, &w1, 8);
    }
}
static inline void a3_fill_stride(uint16_t *tab, uint32_t c, uint32_t step, uint32_t cnt, uint16_t e) {
    uint16_t *tp = tab + c;
    while (cnt >= 4) { tp[0] = e; tp[step] = e; tp[step * 2] = e; tp[step * 3] = e; tp += step * 4; cnt -= 4; }
    if (cnt >= 2) { tp[0] = e; tp[step] = e; tp += step * 2; cnt -= 2; }
    if (cnt) *tp = e;
}
static int hdec_build(uint16_t *tab, int maxlen, const uint8_t *lens, int n) {
    uint32_t size = 1u << maxlen;
    uint64_t kraft = 0;
    int used = 0;
    uint16_t bl[16];
    memset(bl, 0, sizeof bl);
    for (int i = 0; i < n; i++) {
        int l = lens[i];
        if (l > maxlen) return -1;
        if (l) { kraft += (uint64_t)1 << (maxlen - l); used++; bl[l]++; }
    }
    if (!used || kraft > ((uint64_t)1 << maxlen)) return -1;
    if (kraft < ((uint64_t)1 << maxlen)) {
        fill16(tab, size, (uint16_t)((0u << 4) | (uint32_t)maxlen));
    }
    uint32_t nextc[16], code = 0;
    for (int b = 1; b <= maxlen; b++) { code = (code + (uint32_t)bl[b - 1]) << 1; nextc[b] = code; }
    uint16_t l1e[2] = { 0, 0 }, l2e[4] = { 0, 0, 0, 0 };
    uint32_t l1c[2] = { 0, 0 }, l2c[4] = { 0, 0, 0, 0 };
    int l1n = 0, l2n = 0;
    for (int s = 0; s < n; s++) {
        int l = lens[s];
        if (!l) continue;
        uint32_t c = rev_bits(nextc[l]++, l);
        uint32_t step = 1u << l;
        uint16_t e = (uint16_t)(((uint32_t)s << 4) | (uint32_t)l);
        uint32_t cnt = size >> l;
        uint16_t *tp = tab + c;
        if (cnt == 1) { *tp = e; continue; }
        if (cnt == 2) { tp[0] = e; tp[step] = e; continue; }
        if (l == 1) { l1e[l1n] = e; l1c[l1n] = c; l1n++; continue; }
        if (l == 2) { l2e[l2n] = e; l2c[l2n] = c; l2n++; continue; }
        a3_fill_stride(tab, c, step, cnt, e);
    }
    if (l1n == 2 && size == 512) {
        uint16_t pat[2] = { 0, 0 };
        for (int i = 0; i < 2; i++) pat[l1c[i] & 1] = l1e[i];
        uint64_t w = (uint64_t)pat[0] | ((uint64_t)pat[1] << 16);
        w |= w << 32;
        a3_fill16pat(tab, w, w);
    } else {
        for (int i = 0; i < l1n; i++) a3_fill_stride(tab, l1c[i], 2, size >> 1, l1e[i]);
    }
    if (l2n == 4 && size == 512) {
        uint16_t pat[4] = { 0, 0, 0, 0 };
        for (int i = 0; i < 4; i++) pat[l2c[i] & 3] = l2e[i];
        uint64_t w = (uint64_t)pat[0] | ((uint64_t)pat[1] << 16) | ((uint64_t)pat[2] << 32) | ((uint64_t)pat[3] << 48);
        a3_fill16pat(tab, w, w);
    } else {
        for (int i = 0; i < l2n; i++) a3_fill_stride(tab, l2c[i], 4, size >> 2, l2e[i]);
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* symbol helpers                                                      */
/* ------------------------------------------------------------------ */
static inline uint32_t len_code(uint32_t len, int fine, uint32_t *extra, uint32_t *ebits) {
    if (len <= 17) { *extra = 0; *ebits = 0; return len - 2; }
    uint32_t L = len - 2;
    int k = 31 - __builtin_clz(L);
    if (!fine) {
        uint32_t bit = (L >> (k - 1)) & 1u;
        uint32_t code = 16u + (uint32_t)(2 * (k - 4)) + bit;
        uint32_t base = (2u | bit) << (k - 1);
        *extra = L - base;
        *ebits = (uint32_t)(k - 1);
        return code;
    }
    uint32_t idx = (L >> (k - 2)) & 3u;
    uint32_t code = 16u + (uint32_t)(4 * (k - 4)) + idx;
    uint32_t base = (4u | idx) << (k - 2);
    *extra = L - base;
    *ebits = (uint32_t)(k - 2);
    return code;
}
__attribute__((always_inline)) static inline uint32_t dist_code(uint32_t d, int fine, uint32_t *extra, uint32_t *ebits) {
    if (d <= 3) { *extra = 0; *ebits = 0; return 3 + d; }
    int k = 31 - __builtin_clz(d);
    if (!fine) {
        uint32_t bit = (d >> (k - 1)) & 1u;
        uint32_t slot = (uint32_t)(2 * (k - 2)) + bit;
        uint32_t base = (2u | bit) << (k - 1);
        *extra = d - base;
        *ebits = (uint32_t)(k - 1);
        return 7 + slot;
    }
    uint32_t idx = (d >> (k - 2)) & 3u;
    uint32_t slot = (uint32_t)(4 * (k - 2)) + idx;
    uint32_t base = (4u | idx) << (k - 2);
    *extra = d - base;
    *ebits = (uint32_t)(k - 2);
    return 7 + slot;
}
static inline uint32_t a3_len_syms(const A3Cfg *c) { return (c->fine & 1) ? 64u : 32u; }
static inline uint32_t a3_dist_syms(const A3Cfg *c) { return (c->fine & 1) ? 128u : ((c->fine & 2) ? 65u : 50u); }
static inline uint32_t litrun_sym(uint32_t run) {
    if (run < 15) return run;
    if (run < 271) return 15;
    if (run < 65807) return 16;
    return 17;
}
static inline uint32_t litrun_extra_bits(uint32_t sym) {
    return sym == 15 ? 8 : sym == 16 ? 16 : sym == 17 ? 24 : 0;
}
static inline uint32_t prev_ctx(uint32_t prev_len, uint32_t prev_type, uint32_t mode) {
    if (mode == 0) return 0;
    if (mode == 1) return prev_type == 2 ? 1u : 0u;
    return prev_len <= 4 ? 0u : prev_len <= 8 ? 1u : prev_len <= 16 ? 2u : 3u;
}
static const uint8_t a3_lc8_tab[256] = {
    0,0,0,0,1,2,2,3,3,4,4,4,4,5,5,5,5,6,6,6,6,6,6,6,6,7,7,7,7,7,7,7,
    7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,
    7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,
    7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,
    7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,
    7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,
    7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,
    7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,
};
static const uint8_t a3_lc16_tab[256] = {
    0,0,0,1,2,3,4,5,5,6,6,7,7,8,8,8,8,9,9,9,9,10,10,10,10,11,11,11,11,11,11,11,
    11,12,12,12,12,12,12,12,12,12,12,12,12,12,12,12,12,13,13,13,13,13,13,13,13,13,13,13,13,13,13,13,
    13,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,
    14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,
    14,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,
    15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,
    15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,
    15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,
};
static inline uint32_t lc8(uint32_t l) { return l < 256 ? a3_lc8_tab[l] : 7u; }
static inline uint32_t lc16(uint32_t l) { return l < 256 ? a3_lc16_tab[l] : 15u; }
static inline uint32_t a3_nrunctx(const A3Cfg *c) {
    if (c->variant < 2) return 1u << c->runctx_mode;
    return c->runctx_mode == 0 ? 1u : c->runctx_mode == 1 ? 2u : c->runctx_mode == 2 ? 4u : c->runctx_mode == 3 ? 16u : 32u;
}
static inline uint32_t a3_nlenctx(const A3Cfg *c) {
    if (c->variant < 2) return 1u << c->lenctx_mode;
    return c->lenctx_mode == 0 ? 1u : c->lenctx_mode == 1 ? 2u : c->lenctx_mode == 2 ? 4u : c->lenctx_mode == 3 ? 16u : c->lenctx_mode == 4 ? 32u : 64u;
}
__attribute__((always_inline)) static inline uint32_t runctx_of(uint32_t prev_len, uint32_t prev_type, uint32_t prev_runlen, uint32_t mode, int variant) {
    if (variant < 2) return prev_ctx(prev_len, prev_type, mode);
    switch (mode) {
    case 0: return 0;
    case 1: return prev_type == 2 ? 1u : 0u;
    case 2: return prev_len <= 4 ? 0u : prev_len <= 8 ? 1u : prev_len <= 16 ? 2u : 3u;
    case 3: return lc8(prev_len) + (prev_runlen > 0 ? 8u : 0u);
    default: return lc16(prev_len) + (prev_runlen > 0 ? 16u : 0u);
    }
}
__attribute__((always_inline)) static inline uint32_t lenctx_of(uint32_t prev_len, uint32_t prev_type, uint32_t cur_litrun, uint32_t prev_runlen, uint32_t mode, int variant) {
    if (variant < 2) return prev_ctx(prev_len, prev_type, mode);
    switch (mode) {
    case 0: return 0;
    case 1: return prev_type == 2 ? 1u : 0u;
    case 2: return prev_len <= 4 ? 0u : prev_len <= 8 ? 1u : prev_len <= 16 ? 2u : 3u;
    case 3: return lc8(prev_len) + (cur_litrun > 0 ? 8u : 0u);
    case 4: return lc16(prev_len) + (cur_litrun > 0 ? 16u : 0u);
    default: return lc16(prev_len) + (cur_litrun > 0 ? 16u : 0u) + (prev_runlen > 0 ? 32u : 0u);
    }
}
static const uint8_t a3_byte_class_tab[256] = { 9,9,9,9,9,9,9,9,9,4,4,9,9,4,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,3,5,6,8,8,8,8,6,7,7,8,8,5,7,5,6,2,2,2,2,2,2,2,2,2,2,5,5,6,6,6,5,8,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,7,8,7,8,7,8,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,7,8,7,8,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,11,11,11,11,11,11,11,11,11,11,11,11,11,11,11,11,11,11,11,11,11,11,11,11,11,11,11,11,11,11,11,11,12,12,12,12,12,12,12,12,12,12,12,12,12,12,12,12,12,12,12,12,12,12,12,12,12,12,12,12,12,12,12,12,13,13,13,13,13,13,13,13,13,13,13,13,13,13,13,13,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,15 };
static inline uint32_t byte_class(uint32_t c) {
    return a3_byte_class_tab[c & 255u];
}
static inline uint32_t dctx_of(uint32_t len, uint32_t ndctx, int variant) {
    uint32_t x;
    if (variant) {
        if (len <= 3) return 0;
        x = 1u + ((len - 4u) >> 3);
    } else {
        x = (len - 2u) >> 3;
    }
    return x < ndctx ? x : ndctx - 1;
}
static const uint8_t a3_dbase_tab[32] = {
    0,0,0,0, 1,1,1,1,1,1,1,1, 2,2,2,2,2,2,2,2, 3,3,3,3,3,3,3,3, 3,3,3,3
};
static inline uint32_t a3_dbase(uint32_t len) { return len < 32 ? a3_dbase_tab[len] : 3u; }
__attribute__((always_inline)) static inline uint32_t dctx_of2(uint32_t len, uint32_t litrun, uint32_t prev_len, uint32_t ndctx, int variant, uint32_t pdb) {
    if (variant < 2) return dctx_of(len, ndctx, variant);
    uint32_t base = len <= 3 ? 0u : (1u + ((len - 4u) >> 3)) < 4u ? (1u + ((len - 4u) >> 3)) : 3u;
    if (ndctx <= 4) return base;
    if (ndctx <= 8) return base + (litrun > 0 ? 4u : 0u);
    if (ndctx <= 32) return base + (litrun > 0 ? 4u : 0u) + (prev_len <= 4 ? 0u : prev_len <= 8 ? 8u : prev_len <= 16 ? 16u : 24u);
    if (ndctx <= 64) return base + (litrun > 0 ? 4u : 0u) + (lc8(prev_len) << 3);
    uint32_t lc4 = prev_len <= 4 ? 0u : prev_len <= 8 ? 1u : prev_len <= 16 ? 2u : 3u;
    return base + (litrun > 0 ? 4u : 0u) + (lc4 << 3) + (pdb << 5);
}
__attribute__((always_inline)) static inline uint32_t pdb_of(uint32_t dsym) {
    return dsym < 16 ? 0u : dsym < 32 ? 1u : dsym < 48 ? 2u : 3u;
}
static inline int rep_find(const uint32_t *reps, uint32_t d) {
    for (int i = 0; i < 4; i++) if (reps[i] == d) return i;
    return -1;
}
static inline void rep_move(uint32_t *reps, int r) {
    uint32_t t = reps[r];
    for (int i = r; i > 0; i--) reps[i] = reps[i - 1];
    reps[0] = t;
}
static inline void rep_shift(uint32_t *reps, uint32_t d) {
    reps[3] = reps[2]; reps[2] = reps[1]; reps[1] = reps[0]; reps[0] = d;
}

/* ------------------------------------------------------------------ */
/* literal context                                                     */
/* ------------------------------------------------------------------ */
static inline uint32_t a3_raw_bits(uint32_t raw_sel) {
    if (raw_sel == 22) return 2u;
    if (raw_sel == 1) return 4u;
    if (raw_sel == 0 || raw_sel == 10 || raw_sel == 12 || raw_sel == 13) return 6u;
    if (raw_sel == 11 || raw_sel == 14 || raw_sel == 15) return 7u;
    if (raw_sel == 32 || raw_sel == 33 || raw_sel == 34) return 12u;
    if (raw_sel == 35 || raw_sel == 36 || raw_sel == 37) return 16u;
    if (raw_sel == 38 || raw_sel == 39) return 14u;
    if (raw_sel == 40 || raw_sel == 41) return 15u;
    if (raw_sel >= 42 && raw_sel <= 47) return 16u;
    if (raw_sel >= 48 && raw_sel <= 51) return 14u;
    if (raw_sel >= 52 && raw_sel <= 53) return 16u;
    if (raw_sel == 54 || raw_sel == 55) return 15u;
    if (raw_sel >= 56 && raw_sel <= 59) return 16u;
    return 8u;
}
static inline uint32_t a3_raw_size(uint32_t raw_sel) {
    return 1u << a3_raw_bits(raw_sel);
}
static inline uint32_t a3_cmap_parent(uint32_t raw_sel, uint32_t r) {
    if (raw_sel == 32 || raw_sel == 33 || raw_sel == 34 || raw_sel == 36 || raw_sel == 37) return r & 0xFFu;
    uint32_t rb = a3_raw_bits(raw_sel);
    if (rb <= 12) return r & 0xFFu;
    return r >> (rb - 12);
}
static inline uint32_t a3_raw_ctx(uint32_t prev, uint32_t prev2, uint32_t prev3, uint32_t mb, uint32_t pos, uint32_t raw_sel) {
    switch (raw_sel) {
    case 0: return prev >> 2;
    case 1: return byte_class(prev);
    case 2: return prev;
    case 3: return (prev & 0x3Fu) | (prev2 & 0xC0u);
    case 4: return ((prev * 0x9E3779B1u) ^ (prev2 * 0x85EBCA6Bu)) >> 24;
    case 5: return ((prev * 0x9E3779B1u) ^ (mb * 0x85EBCA6Bu)) >> 24;
    case 6: return ((prev * 0x9E3779B1u) ^ (prev2 * 0x85EBCA6Bu) ^ (mb * 0xC2B2AE35u)) >> 24;
    case 7: return ((prev * 0x9E3779B1u) ^ (prev2 * 0x85EBCA6Bu) ^ (prev3 * 0xC2B2AE35u)) >> 24;
    case 8: return ((prev >> 2) & 0x3Fu) | ((pos & 3u) << 6);
    case 9: return ((prev >> 4) << 4) | (pos & 15u);
    case 10: return ((prev >> 3) & 0x1Fu) | ((pos & 1u) << 5);
    case 11: return ((prev >> 2) & 0x3Fu) | ((pos & 1u) << 6);
    case 12: return ((prev >> 4) & 0x0Fu) | ((pos & 3u) << 4);
    case 13: return ((prev >> 3) & 0x1Fu) | (((prev2 >> 7) & 1u) << 5);
    case 14: return (((prev * 0x9E3779B1u) ^ (prev2 * 0x85EBCA6Bu)) >> 25) & 0x7Fu;
    case 15: return (prev >> 1) & 0x7Fu;
    case 16: return (prev & 0xF0u) | (mb & 0x0Fu);
    case 17: return (mb & 0xF0u) | (prev & 0x0Fu);
    case 18: return prev ^ mb;
    case 19: return byte_class(prev) | (byte_class(prev2) << 4);
    case 20: return ((prev >> 4) << 4) | ((prev2 >> 4) & 0x0Fu);
    case 21: return (prev & 0x3Fu) | ((pos & 3u) << 6);
    case 22: return (prev >> 5) & 3u;
    case 23: return (prev & 0x0Fu) | ((prev2 & 0x0Fu) << 4);
    case 24: return (prev & 0x3Fu) | ((prev2 & 0x03u) << 6);
    case 25: return (prev & 0xC0u) | (prev2 & 0x3Fu);
    case 26: return (prev & 0x3Fu) | (((prev2 >> 2) & 0x03u) << 6);
    case 27: return (prev & 0x7Fu) | ((prev2 & 0x01u) << 7);
    case 28: return byte_class(prev) | (prev2 & 0xF0u);
    case 29: return byte_class(prev) | (mb & 0xF0u);
    case 30: return (prev & 0xF0u) | (byte_class(prev2) & 0x0Fu);
    case 31: return (((prev * 0x9E3779B1u) ^ (prev2 * 0x85EBCA6Bu) ^ (pos * 0xC2B2AE35u)) >> 24) & 0xFFu;
    case 32: return prev | ((prev2 >> 4) << 8);
    case 33: return prev | ((mb >> 4) << 8);
    case 34: return byte_class(prev) | ((prev2 >> 4) << 4) | ((mb >> 4) << 8);
    case 35: return prev | ((prev2 >> 4) << 8) | ((mb >> 4) << 12);
    case 36: return prev | (mb << 8);
    case 37: return prev | (prev2 << 8);
    case 38: return prev | ((prev2 >> 4) << 8) | ((pos & 3u) << 12);
    case 39: return prev | ((mb >> 4) << 8) | ((pos & 3u) << 12);
    case 40: return prev | ((prev2 >> 4) << 8) | ((pos & 7u) << 12);
    case 41: return prev | ((mb >> 4) << 8) | ((pos & 7u) << 12);
    case 42: return (prev << 8) | ((prev2 >> 4) << 4) | (mb >> 4);
    case 43: return (prev << 8) | ((mb >> 4) << 4) | (prev2 >> 4);
    case 44: return (prev << 8) | mb;
    case 45: return (prev << 8) | prev2;
    case 46: return (prev << 8) | ((mb >> 4) << 4) | (pos & 15u);
    case 47: return (prev << 8) | ((prev2 >> 4) << 4) | (pos & 15u);
    case 48: return (prev << 6) | (mb >> 2);
    case 49: return (prev << 6) | (prev2 >> 2);
    case 50: return (prev << 6) | ((mb >> 4) << 2) | (prev2 >> 6);
    case 51: return (prev << 6) | ((prev2 >> 4) << 2) | (mb >> 6);
    case 52: return (prev << 8) | ((mb >> 3) << 3) | (prev2 >> 5);
    case 53: return (prev << 8) | ((prev2 >> 3) << 3) | (mb >> 5);
    case 54: return (prev << 7) | (mb >> 1);
    case 55: return (prev << 7) | (prev2 >> 1);
    case 56: return (prev << 8) | ((mb >> 4) << 4) | (prev3 >> 4);
    case 57: return (prev << 8) | ((prev2 >> 4) << 4) | (prev3 >> 4);
    case 58: return (prev << 8) | ((prev2 >> 4) << 4) | ((mb >> 4) & 0xFu);
    case 59: return (prev << 8) | ((mb >> 4) << 4) | ((prev2 >> 4) & 0xFu);
    default: return 0;
    }
}
static inline uint32_t lit_ctx_at(const Tables *t, const uint8_t *src, uint32_t pos, uint32_t lastd) {
    uint32_t prev = pos ? src[pos - 1] : 0;
    uint32_t raw_sel = t->cfg.raw_sel;
    if (raw_sel <= 2) return t->lit_ctx_lut[prev];
    uint32_t prev2 = pos > 1 ? src[pos - 2] : 0;
    uint32_t prev3 = pos > 2 ? src[pos - 3] : 0;
    uint32_t mb = (lastd && pos >= lastd) ? src[pos - lastd] : 0;
    uint32_t raw = a3_raw_ctx(prev, prev2, prev3, mb, pos, raw_sel);
    return t->cfg.ctx_fixed ? (raw >> (a3_raw_bits(raw_sel) - t->cfg.nctx_log2)) : t->cmap[raw];
}

/* ------------------------------------------------------------------ */
/* match finder                                                        */
/* ------------------------------------------------------------------ */
typedef struct {
    uint32_t *head;
    uint32_t *prev;
    const uint8_t *src;
    uint32_t n;
    uint32_t mask;
    uint32_t depth;
    uint32_t nice;
    uint32_t maxlen;
} Finder;
static inline uint32_t fhash(const Finder *f, const uint8_t *p) {
    uint32_t v;
    memcpy(&v, p, 4);
    uint32_t hb = (uint32_t)__builtin_ctz(f->mask + 1);
    return (v * 2654435761u) >> (32 - hb);
}
__attribute__((always_inline)) static inline uint32_t match_len_from(const uint8_t *a, const uint8_t *b, uint32_t l, uint32_t lim) {
    while (l + 8 <= lim) {
        uint64_t x, y;
        memcpy(&x, a + l, 8);
        memcpy(&y, b + l, 8);
        uint64_t d = x ^ y;
        if (d) return l + (uint32_t)(__builtin_ctzll(d) >> 3);
        l += 8;
    }
    while (l < lim && a[l] == b[l]) l++;
    return l;
}
static inline uint32_t match_len(const uint8_t *a, const uint8_t *b, uint32_t lim) {
    return match_len_from(a, b, 0, lim);
}
static int finder_init(Finder *f, const uint8_t *src, uint32_t n, int hb, uint32_t depth, uint32_t nice, uint32_t maxlen) {
    f->src = src; f->n = n;
    f->mask = (1u << hb) - 1u;
    f->depth = depth; f->nice = nice; f->maxlen = maxlen;
    f->head = (uint32_t *)malloc(((size_t)f->mask + 1) * sizeof(uint32_t));
    f->prev = (uint32_t *)malloc(((size_t)n + 1) * sizeof(uint32_t));
    if (!f->head || !f->prev) { free(f->head); free(f->prev); f->head = NULL; f->prev = NULL; return -1; }
    memset(f->head, 0xFF, ((size_t)f->mask + 1) * sizeof(uint32_t));
    return 0;
}
static void finder_free(Finder *f) { free(f->head); free(f->prev); f->head = NULL; f->prev = NULL; }

/* CSR hash-chain finder: bucket lists of positions per hash, walked
 * backwards sequentially.  Produces exactly the same candidate order as
 * the linked-list Finder (positions with the same 4-byte hash, most
 * recent first) but turns the pointer chase into a contiguous scan. */
typedef struct { uint32_t h, idx; } CsrCacheEnt;
typedef struct {
    uint32_t *buckets;
    uint32_t *start;
    CsrCacheEnt *cache;
    const uint8_t *src;
    uint32_t n;
    uint32_t mask;
    uint32_t hb;
    uint32_t depth;
    uint32_t nice;
    uint32_t maxlen;
} CsrFinder;
static inline uint32_t csr_hash(const CsrFinder *f, const uint8_t *p) {
    uint32_t v;
    memcpy(&v, p, 4);
    return (v * 2654435761u) >> (32 - f->hb);
}
static int csr_init(CsrFinder *f, const uint8_t *src, uint32_t n, int hb, uint32_t depth, uint32_t nice, uint32_t maxlen) {
    f->src = src; f->n = n; f->hb = (uint32_t)hb; f->mask = (1u << hb) - 1u;
    f->depth = depth; f->nice = nice; f->maxlen = maxlen;
    size_t nb = (size_t)f->mask + 1;
    f->start = (uint32_t *)calloc(nb + 2, sizeof(uint32_t));
    f->buckets = (uint32_t *)malloc(((size_t)n + 1) * sizeof(uint32_t));
    f->cache = (CsrCacheEnt *)malloc(65536 * sizeof(CsrCacheEnt));
    if (!f->start || !f->buckets || !f->cache) { free(f->start); free(f->buckets); free(f->cache); f->start = f->buckets = NULL; f->cache = NULL; return -1; }
    for (int i = 0; i < 65536; i++) { f->cache[i].h = 0xFFFFFFFFu; f->cache[i].idx = 0; }
    for (uint32_t p = 0; p + 4 <= n; p++) {
        if (p + 24 + 4 <= n) {
            uint32_t hp = csr_hash(f, src + p + 24);
            __builtin_prefetch(&f->start[hp + 1], 1, 1);
        }
        f->start[csr_hash(f, src + p) + 1]++;
    }
    for (size_t h = 0; h < nb; h++) f->start[h + 1] += f->start[h];
    uint32_t total = f->start[nb];
    if (n >= 4) {
        for (uint32_t p = n - 3; p-- > 0; ) {
            if (p >= 24) {
                uint32_t hp = csr_hash(f, src + p - 24);
                __builtin_prefetch(&f->start[hp + 1], 1, 1);
            }
            uint32_t h = csr_hash(f, src + p);
            f->buckets[--f->start[h + 1]] = p;
        }
    }
    f->start[nb + 1] = total;
    return 0;
}
static void csr_free(CsrFinder *f) { free(f->buckets); free(f->start); free(f->cache); f->buckets = f->start = NULL; f->cache = NULL; }
static void csr_find_best(CsrFinder *f, uint32_t pos, uint32_t *best_len, uint32_t *best_dist) {
    *best_len = 0; *best_dist = 0;
    uint32_t maxlen = f->n - pos;
    if (maxlen > f->maxlen) maxlen = f->maxlen;
    if (maxlen < 4 || pos + 4 > f->n) return;
    uint32_t h = csr_hash(f, f->src + pos);
    uint32_t lo = f->start[h + 1];
    uint32_t hi = f->start[h + 2];
    uint32_t idx;
    CsrCacheEnt *ce = &f->cache[h & 65535u];
    if (ce->h == h && ce->idx >= lo && ce->idx <= hi) {
        idx = ce->idx;
        uint32_t steps = 0;
        while (idx < hi && f->buckets[idx] < pos && steps < 8) { idx++; steps++; }
        if (idx < hi && f->buckets[idx] < pos) {
            uint32_t a = idx, b = hi;
            while (a < b) {
                uint32_t m = (a + b) >> 1;
                if (f->buckets[m] < pos) a = m + 1; else b = m;
            }
            idx = a;
        }
    } else {
        uint32_t a = lo, b = hi;
        while (a < b) {
            uint32_t m = (a + b) >> 1;
            if (f->buckets[m] < pos) a = m + 1; else b = m;
        }
        idx = a;
    }
    ce->h = h; ce->idx = idx;
    uint32_t best = 0, bd = 0;
    uint32_t depth = f->depth;
    const uint8_t *s = f->src;
    while (idx > lo && depth--) {
        uint32_t cand = f->buckets[--idx];
        if (best == maxlen) break;
        if (s[cand + best] == s[pos + best]) {
            uint32_t l = match_len(s + cand, s + pos, maxlen);
            if (l > best) {
                best = l; bd = pos - cand;
                if (best >= f->nice) break;
            }
        }
    }
    *best_len = best; *best_dist = bd;
}
static inline void finder_insert2(Finder *f, uint32_t pos) {
    if (pos + 4 > f->n) return;
    uint32_t h = fhash(f, f->src + pos);
    f->prev[pos] = f->head[h];
    f->head[h] = pos;
}
__attribute__((optimize("Os"))) static void find_best(Finder *f, uint32_t pos, uint32_t *best_len, uint32_t *best_dist) {
    *best_len = 0; *best_dist = 0;
    uint32_t maxlen = f->n - pos;
    if (maxlen > f->maxlen) maxlen = f->maxlen;
    if (maxlen < 4 || pos + 4 > f->n) return;
    uint32_t h = fhash(f, f->src + pos);
    uint32_t cand = f->head[h];
    uint32_t best = 0, bd = 0;
    uint32_t depth = f->depth;
    const uint8_t *s = f->src;
    while (cand != A3_NIL && depth--) {
        if (best == maxlen) break;
        if (s[cand + best] == s[pos + best]) {
            uint32_t l = match_len(s + cand, s + pos, maxlen);
            if (l > best) {
                best = l; bd = pos - cand;
                if (best >= f->nice) break;
            }
        }
        cand = f->prev[cand];
    }
    *best_len = best; *best_dist = bd;
}
static int find_frontier(Finder *f, uint32_t pos, uint32_t *lens, uint32_t *dists, int maxp) {
    uint32_t maxlen = f->n - pos;
    if (maxlen > f->maxlen) maxlen = f->maxlen;
    if (maxlen < 4 || pos + 4 > f->n) return 0;
    uint32_t h = fhash(f, f->src + pos);
    uint32_t cand = f->head[h];
    uint32_t best = 0;
    int np = 0;
    uint32_t depth = f->depth;
    const uint8_t *s = f->src;
    while (cand != A3_NIL && depth--) {
        if (best == maxlen) break;
        if (s[cand + best] == s[pos + best]) {
            uint32_t l = match_len(s + cand, s + pos, maxlen);
            if (l > best) {
                best = l;
                if (np < maxp) { lens[np] = l; dists[np] = pos - cand; np++; }
                else if (l > lens[np - 1]) { lens[np - 1] = l; dists[np - 1] = pos - cand; }
                if (best >= f->nice) break;
            }
        }
        cand = f->prev[cand];
    }
    return np;
}
static inline uint32_t rep_match_len(const uint8_t *src, uint32_t pos, uint32_t d, uint32_t lim) {
    if (d == 0 || d > pos) return 0;
    return match_len(src + pos - d, src + pos, lim);
}
static int best_rep(const uint8_t *src, uint32_t pos, uint32_t n, const uint32_t *reps,
                    uint32_t maxlen, uint32_t *len, uint32_t *idx) {
    uint32_t lim = n - pos;
    if (lim > maxlen) lim = maxlen;
    uint32_t bl = 0, bi = 0;
    for (uint32_t r = 0; r < 4; r++) {
        uint32_t d = reps[r];
        if (d == 0 || d > pos) continue;
        uint32_t l = match_len(src + pos - d, src + pos, lim);
        if (l >= 2 && l > bl) { bl = l; bi = r; }
    }
    *len = bl; *idx = bi;
    return bl >= 2;
}

/* binary tree match finder */
typedef struct {
    uint32_t *head;
    uint32_t *son;
    const uint8_t *src;
    uint32_t n;
    uint32_t mask;
    uint32_t depth;
    uint32_t nice;
    uint32_t maxlen;
} BtFinder;
static inline uint32_t bhash(const BtFinder *f, const uint8_t *p) {
    uint32_t v;
    memcpy(&v, p, 4);
    uint32_t hb = (uint32_t)__builtin_ctz(f->mask + 1);
    return (v * 2654435761u) >> (32 - hb);
}
static int bt_init(BtFinder *f, const uint8_t *src, uint32_t n, int hb, uint32_t depth, uint32_t nice, uint32_t maxlen) {
    f->src = src; f->n = n; f->mask = (1u << hb) - 1u;
    f->depth = depth; f->nice = nice; f->maxlen = maxlen;
    f->head = (uint32_t *)malloc(((size_t)f->mask + 1) * sizeof(uint32_t));
    f->son = (uint32_t *)malloc(((size_t)n * 2 + 2) * sizeof(uint32_t));
    if (!f->head || !f->son) { free(f->head); free(f->son); f->head = NULL; f->son = NULL; return -1; }
    memset(f->head, 0xFF, ((size_t)f->mask + 1) * sizeof(uint32_t));
    return 0;
}
static void bt_free(BtFinder *f) { free(f->head); free(f->son); f->head = NULL; f->son = NULL; }
__attribute__((optimize("Os"))) static int bt_find_insert(BtFinder *f, uint32_t pos, uint32_t *lens, uint32_t *dists, int maxp) {
    uint32_t maxlen = f->n - pos;
    if (maxlen > f->maxlen) maxlen = f->maxlen;
    if (maxlen < 4 || pos + 4 > f->n) return 0;
    uint32_t h = bhash(f, f->src + pos);
    uint32_t cur = f->head[h];
    f->head[h] = pos;
    uint32_t *son = f->son;
    uint32_t *ptrL = &son[2 * pos];
    uint32_t *ptrR = &son[2 * pos + 1];
    uint32_t lenL = 0, lenR = 0;
    uint32_t best = 0;
    int np = 0, record = 1;
    uint32_t depth = f->depth;
    const uint8_t *s = f->src;
    while (cur != A3_NIL && depth--) {
        uint32_t len = match_len_from(s + cur, s + pos, lenL < lenR ? lenL : lenR, maxlen);
        if (len > best) {
            best = len;
            if (record) {
                if (np < maxp) { lens[np] = len; dists[np] = pos - cur; np++; }
                else if (len > lens[np - 1]) { lens[np - 1] = len; dists[np - 1] = pos - cur; }
                if (best >= f->nice) record = 0;
            }
        }
        if (len == maxlen) {
            *ptrL = son[2 * cur];
            *ptrR = son[2 * cur + 1];
            return np;
        }
        if (s[cur + len] < s[pos + len]) {
            *ptrL = cur;
            ptrL = &son[2 * cur + 1];
            cur = *ptrL;
            lenL = len;
        } else {
            *ptrR = cur;
            ptrR = &son[2 * cur];
            cur = *ptrR;
            lenR = len;
        }
    }
    *ptrL = A3_NIL;
    *ptrR = A3_NIL;
    return np;
}

/* ------------------------------------------------------------------ */
/* static rANS for command streams (M=1024)                            */
/* ------------------------------------------------------------------ */
#define A3_RANS_BITS 10u
#define A3_RANS_M    (1u << A3_RANS_BITS)
#define A3_RANS_L    (1u << 23)
typedef struct { uint8_t *ptr; uint32_t x; } R3Enc;
static inline void r3_enc_init(R3Enc *e, uint8_t *end) { e->ptr = end; e->x = A3_RANS_L; }
static inline void r3_enc_put(R3Enc *e, uint32_t start, uint32_t freq) {
    uint32_t x = e->x;
    uint32_t xmax = ((A3_RANS_L >> A3_RANS_BITS) << 8) * freq;
    while (x >= xmax) { *--e->ptr = (uint8_t)(x & 0xFF); x >>= 8; }
    e->x = ((x / freq) << A3_RANS_BITS) + (x % freq) + start;
}
static inline uint8_t *r3_enc_done(R3Enc *e) {
    uint32_t x = e->x;
    e->ptr -= 4;
    e->ptr[0] = (uint8_t)x; e->ptr[1] = (uint8_t)(x >> 8);
    e->ptr[2] = (uint8_t)(x >> 16); e->ptr[3] = (uint8_t)(x >> 24);
    return e->ptr;
}
typedef struct { const uint8_t *p, *end; uint32_t x; int err; } R3Dec;
static inline __attribute__((always_inline)) uint32_t r3_dec_sym(R3Dec *d, const uint32_t *tab) {
    uint32_t x = d->x;
    uint32_t slot = x & (A3_RANS_M - 1u);
    uint32_t e = tab[slot];
    uint32_t sym = e >> 21;
    uint32_t f = (e >> 10) & 2047u;
    uint32_t start = e & 1023u;
    x = f * (x >> A3_RANS_BITS) + slot - start;
    while (x < A3_RANS_L) {
        if (d->p >= d->end) { d->err = 1; return 0; }
        x = (x << 8) | *d->p++;
    }
    d->x = x;
    return sym;
}
static inline __attribute__((always_inline)) uint32_t r3_dec_bin(R3Dec *d, uint32_t f0) {
    uint32_t x = d->x;
    uint32_t slot = x & (A3_RANS_M - 1u);
    uint32_t b = (uint32_t)(slot >= f0);
    uint32_t f = f0 + b * (A3_RANS_M - 2u * f0);
    uint32_t start = b * f0;
    x = f * (x >> A3_RANS_BITS) + slot - start;
    while (x < A3_RANS_L) {
        if (d->p >= d->end) { d->err = 1; return 0; }
        x = (x << 8) | *d->p++;
    }
    d->x = x;
    return b;
}
static void rans_starts(const uint16_t *freq, int n, uint16_t *start) {
    uint32_t s = 0;
    for (int i = 0; i < n; i++) { start[i] = (uint16_t)s; s += freq[i]; }
}
__attribute__((optimize("Os"))) static void rans_norm(const uint32_t *cnt, int n, uint16_t *freq) {
    memset(freq, 0, (size_t)n * sizeof(uint16_t));
    uint64_t total = 0;
    for (int i = 0; i < n; i++) total += cnt[i];
    if (!total) { freq[0] = A3_RANS_M; return; }
    uint32_t sum = 0;
    int best = -1;
    for (int i = 0; i < n; i++) {
        if (!cnt[i]) continue;
        uint32_t f = (uint32_t)(((uint64_t)cnt[i] * A3_RANS_M + total / 2) / total);
        if (!f) f = 1;
        freq[i] = (uint16_t)f; sum += f;
        if (best < 0 || cnt[i] > cnt[best]) best = i;
    }
    while (sum < A3_RANS_M) { freq[best]++; sum++; }
    while (sum > A3_RANS_M) {
        int bi = -1;
        for (int i = 0; i < n; i++) if (freq[i] > 1 && (bi < 0 || freq[i] > freq[bi])) bi = i;
        if (bi < 0) break;
        freq[bi]--; sum--;
    }
}

/* ------------------------------------------------------------------ */
/* stats / tables                                                      */
/* ------------------------------------------------------------------ */
static void compute_lit_raw(const uint8_t *src, const Token *toks, uint32_t nt,
                            uint32_t raw_sel, uint32_t *out, uint32_t pos_base) {
    memset(out, 0, (size_t)a3_raw_size(raw_sel) * 256 * sizeof(uint32_t));
    uint32_t pos = pos_base, lastd = 0;
    for (uint32_t i = 0; i < nt; i++) {
        uint32_t run = toks[i].litrun;
        for (uint32_t j = 0; j < run; j++) {
            uint32_t prev = pos ? src[pos - 1] : 0;
            uint32_t prev2 = pos > 1 ? src[pos - 2] : 0;
            uint32_t prev3 = pos > 2 ? src[pos - 3] : 0;
            uint32_t mb = (lastd && pos >= lastd) ? src[pos - lastd] : 0;
            uint32_t raw = a3_raw_ctx(prev, prev2, prev3, mb, pos, raw_sel);
            out[raw * 256 + src[pos]]++;
            pos++;
        }
        uint32_t len = toks[i].mlen;
        if (len) { lastd = toks[i].dist; pos += len; }
    }
}
static void lit_nz_free(A3LitNz *nz) {
    free(nz->nz_off); free(nz->nz_sym); free(nz->nz_cnt); free(nz->rmass);
    memset(nz, 0, sizeof *nz);
}
__attribute__((optimize("Os"))) static int lit_nz_build(A3LitNz *nz, const uint8_t *src, const Token *toks, uint32_t nt, uint32_t raw_sel) {
    lit_nz_free(nz);
    uint32_t raw_size = a3_raw_size(raw_sel);
    uint32_t totlit = 0;
    for (uint32_t i = 0; i < nt; i++) totlit += toks[i].litrun;
    uint32_t *cnt = (uint32_t *)calloc(raw_size, sizeof(uint32_t));
    uint32_t *cur = (uint32_t *)malloc((size_t)raw_size * sizeof(uint32_t));
    uint32_t *sorted = (uint32_t *)malloc((size_t)(totlit ? totlit : 1) * sizeof(uint32_t));
    uint32_t *symcnt = (uint32_t *)calloc(256, sizeof(uint32_t));
    if (!cnt || !cur || !sorted || !symcnt) { free(cnt); free(cur); free(sorted); free(symcnt); return -1; }
    uint32_t pos = 0, lastd = 0;
    for (uint32_t i = 0; i < nt; i++) {
        uint32_t run = toks[i].litrun;
        for (uint32_t j = 0; j < run; j++) {
            uint32_t prev = pos ? src[pos - 1] : 0;
            uint32_t prev2 = pos > 1 ? src[pos - 2] : 0;
            uint32_t prev3 = pos > 2 ? src[pos - 3] : 0;
            uint32_t mb = (lastd && pos >= lastd) ? src[pos - lastd] : 0;
            uint32_t raw = a3_raw_ctx(prev, prev2, prev3, mb, pos, raw_sel);
            cnt[raw]++;
            pos++;
        }
        uint32_t len = toks[i].mlen;
        if (len) { lastd = toks[i].dist; pos += len; }
    }
    uint32_t off = 0;
    for (uint32_t r = 0; r < raw_size; r++) { cur[r] = off; off += cnt[r]; }
    pos = 0; lastd = 0;
    for (uint32_t i = 0; i < nt; i++) {
        uint32_t run = toks[i].litrun;
        for (uint32_t j = 0; j < run; j++) {
            uint32_t prev = pos ? src[pos - 1] : 0;
            uint32_t prev2 = pos > 1 ? src[pos - 2] : 0;
            uint32_t prev3 = pos > 2 ? src[pos - 3] : 0;
            uint32_t mb = (lastd && pos >= lastd) ? src[pos - lastd] : 0;
            uint32_t raw = a3_raw_ctx(prev, prev2, prev3, mb, pos, raw_sel);
            sorted[cur[raw]++] = (raw << 8) | src[pos];
            pos++;
        }
        uint32_t len = toks[i].mlen;
        if (len) { lastd = toks[i].dist; pos += len; }
    }
    uint32_t *nz_off = (uint32_t *)malloc(((size_t)raw_size + 1) * sizeof(uint32_t));
    uint64_t *rmass = (uint64_t *)calloc(raw_size, sizeof(uint64_t));
    if (!nz_off || !rmass) { free(cnt); free(cur); free(sorted); free(symcnt); free(nz_off); free(rmass); return -1; }
    nz_off[0] = 0;
    for (uint32_t r = 0; r < raw_size; r++) nz_off[r + 1] = cur[r];
    uint32_t total_nz = 0;
    for (uint32_t r = 0; r < raw_size; r++) {
        uint32_t lo = nz_off[r], hi = nz_off[r + 1];
        if (lo == hi) continue;
        rmass[r] = hi - lo;
        uint64_t bits[4] = { 0, 0, 0, 0 };
        for (uint32_t j = lo; j < hi; j++) {
            uint32_t sy = sorted[j] & 255u;
            bits[sy >> 6] |= 1ull << (sy & 63);
        }
        total_nz += (uint32_t)(__builtin_popcountll(bits[0]) + __builtin_popcountll(bits[1]) + __builtin_popcountll(bits[2]) + __builtin_popcountll(bits[3]));
    }
    uint8_t *nz_sym = (uint8_t *)malloc(total_nz ? total_nz : 1);
    uint32_t *nz_cnt = (uint32_t *)malloc((size_t)(total_nz ? total_nz : 1) * sizeof(uint32_t));
    if (!nz_sym || !nz_cnt) { free(cnt); free(cur); free(sorted); free(symcnt); free(nz_off); free(rmass); free(nz_sym); free(nz_cnt); return -1; }
    uint32_t k = 0;
    for (uint32_t r = 0; r < raw_size; r++) {
        uint32_t lo = nz_off[r], hi = nz_off[r + 1];
        nz_off[r] = k;
        if (lo == hi) continue;
        uint64_t bits[4] = { 0, 0, 0, 0 };
        for (uint32_t j = lo; j < hi; j++) {
            uint32_t sy = sorted[j] & 255u;
            symcnt[sy]++;
            bits[sy >> 6] |= 1ull << (sy & 63);
        }
        for (int w = 0; w < 4; w++) {
            uint64_t b = bits[w];
            while (b) {
                uint32_t sy = (uint32_t)(w * 64 + __builtin_ctzll(b));
                b &= b - 1;
                nz_sym[k] = (uint8_t)sy;
                nz_cnt[k] = symcnt[sy];
                symcnt[sy] = 0;
                k++;
            }
        }
    }
    nz_off[raw_size] = k;
    free(cnt); free(cur); free(sorted); free(symcnt);
    nz->raw_sel = raw_sel; nz->raw_size = raw_size; nz->total_nz = total_nz;
    nz->nz_off = nz_off; nz->nz_sym = nz_sym; nz->nz_cnt = nz_cnt; nz->rmass = rmass;
    nz->valid = 1;
    return 0;
}
__attribute__((optimize("Os"))) static void count_tokens(const uint8_t *src, uint32_t n, const Token *toks, uint32_t nt,
                         const A3Cfg *cfg, Stats *st, const uint32_t (*pre_raw)[256], uint32_t pos_base) {
    (void)n;
    { uint32_t *lr_save = st->lit_raw; const A3LitNz *nz_save = st->nz; memset(st, 0, sizeof(*st)); st->lit_raw = lr_save; st->nz = nz_save; }
    if (st->nz) {
        st->raw_size = 0;
    } else {
        st->raw_size = a3_raw_size(cfg->raw_sel);
        memset(st->lit_raw, 0, (size_t)st->raw_size * 256 * sizeof(uint32_t));
        if (pre_raw) memcpy(st->lit_raw, pre_raw, (size_t)st->raw_size * 256 * sizeof(uint32_t));
    }
    uint32_t pos = pos_base, reps[4] = { 0, 0, 0, 0 };
    uint32_t prev_len = 0, prev_type = 0, lastd = 0, prev_runlen = 0, prev_pdb = 0;
    for (uint32_t i = 0; i < nt; i++) {
        uint32_t run = toks[i].litrun;
        uint32_t run_ctx = runctx_of(prev_len, prev_type, prev_runlen, cfg->runctx_mode, cfg->variant);
        uint32_t rsym = litrun_sym(run);
        st->litrun[run_ctx][rsym]++;
        st->ex_run += litrun_extra_bits(rsym);
        if (st->nz || pre_raw) {
            pos += run;
        } else {
            for (uint32_t j = 0; j < run; j++) {
                uint32_t prev = pos ? src[pos - 1] : 0;
                uint32_t prev2 = pos > 1 ? src[pos - 2] : 0;
                uint32_t prev3 = pos > 2 ? src[pos - 3] : 0;
                uint32_t mb = (lastd && pos >= lastd) ? src[pos - lastd] : 0;
                uint32_t raw = a3_raw_ctx(prev, prev2, prev3, mb, pos, cfg->raw_sel);
                st->lit_raw[raw * 256 + src[pos]]++;
                pos++;
            }
        }
        uint32_t len = toks[i].mlen;
        if (len) {
            uint32_t e, eb;
            uint32_t lc = len_code(len, (int)(cfg->fine & 1), &e, &eb);
            uint32_t len_ctx = lenctx_of(prev_len, prev_type, run, prev_runlen, cfg->lenctx_mode, cfg->variant);
            st->len[len_ctx][lc]++;
            st->ex_len += eb;
            uint32_t d = toks[i].dist;
            int r = rep_find(reps, d);
            uint32_t dc = dctx_of2(len, run, prev_len, cfg->ndctx, cfg->variant, prev_pdb);
            if (r >= 0) {
                st->dist[dc][r]++;
                rep_move(reps, r);
                prev_type = 2;
                prev_pdb = pdb_of((uint32_t)r);
            } else {
                uint32_t code = dist_code(d, (int)(cfg->fine & 1), &e, &eb);
                st->dist[dc][code]++;
                st->ex_dist += eb;
                rep_shift(reps, d);
                prev_type = 1;
                prev_pdb = pdb_of(code);
            }
            lastd = reps[0];
            prev_len = len;
            prev_runlen = run;
            pos += len;
        }
    }
}

static double ent_bits(const uint32_t *cnt, int n) {
    uint64_t tot = 0;
    for (int i = 0; i < n; i++) tot += cnt[i];
    if (!tot) return 0;
    double h = 0;
    for (int i = 0; i < n; i++) if (cnt[i]) {
        double p = (double)cnt[i] / (double)tot;
        h -= p * log2(p);
    }
    return h * (double)tot;
}

/* Clustering of raw literal contexts into nctx clusters.  Leave-one-out
 * assignment avoids the self-influence bias of small clusters. */
__attribute__((optimize("Os"))) static float *a3_get_logt(void) {
    static float *tab = NULL;
    static int ready = 0;
    if (__atomic_load_n(&ready, __ATOMIC_ACQUIRE)) return tab;
    float *p = (float *)malloc(65536 * sizeof(float));
    if (!p) return NULL;
    for (int i = 0; i < 65536; i++) p[i] = (float)log2((double)i + 1.0);
    float *old = __atomic_exchange_n(&tab, p, __ATOMIC_ACQ_REL);
    if (old) { free(p); p = old; }
    __atomic_store_n(&ready, 1, __ATOMIC_RELEASE);
    return p;
}
static int cmap_initial(const A3Cfg *cfg, Tables *t) {
    uint32_t nctx = 1u << cfg->nctx_log2;
    uint32_t raw_sel = cfg->raw_sel;
    uint32_t raw_size = a3_raw_size(raw_sel);
    uint32_t raw_bits = a3_raw_bits(raw_sel);
    uint8_t *cmap = t->cmap;
    uint8_t *lut = t->lit_ctx_lut;
    memset(cmap, 0, raw_size);
    if (raw_sel == 1) {
        uint32_t sh = 4 - cfg->nctx_log2;
        for (uint32_t b = 0; b < 256; b++) lut[b] = (uint8_t)(byte_class(b) >> sh);
        return 1;
    }
    if (cfg->ctx_fixed) {
        uint32_t sh = raw_bits - cfg->nctx_log2;
        for (uint32_t r = 0; r < raw_size; r++) cmap[r] = (uint8_t)(r >> sh);
        if (raw_sel <= 2) {
            for (uint32_t b = 0; b < 256; b++) {
                uint32_t raw_b = raw_sel == 0 ? (b >> 2) : b;
                lut[b] = cmap[raw_b];
            }
        }
        return 1;
    }
    for (uint32_t r = 0; r < raw_size; r++) {
        uint32_t c;
        if (raw_sel >= 32) c = r & (nctx - 1);
        else if (raw_sel == 3) c = (r & 0x3Fu) >> (6 - (cfg->nctx_log2 < 6 ? cfg->nctx_log2 : 6));
        else c = r >> (raw_bits - cfg->nctx_log2);
        if (c >= nctx) c = nctx - 1;
        cmap[r] = (uint8_t)c;
    }
    return 0;
}
__attribute__((optimize("Os"))) static void build_cmap_cluster(const A3LitNz *nz, const A3Cfg *cfg, Tables *t) {
    uint32_t nctx = 1u << cfg->nctx_log2;
    uint32_t raw_sel = cfg->raw_sel;
    uint32_t raw_size = nz->raw_size;
    uint8_t *cmap = t->cmap;
    uint8_t *lut = t->lit_ctx_lut;
    float *logt = a3_get_logt();
    if (!logt) {
        uint32_t raw_bits = a3_raw_bits(raw_sel);
        uint32_t sh = raw_bits - cfg->nctx_log2;
        for (uint32_t r = 0; r < raw_size; r++) cmap[r] = (uint8_t)(r >> sh);
        if (raw_sel <= 2)
            for (uint32_t b = 0; b < 256; b++) lut[b] = cmap[raw_sel == 0 ? (b >> 2) : b];
        return;
    }
#define LOGV(v) ((v) < 65536u ? logt[v] : (float)log2((double)(v) + 1.0))
    const uint32_t *nz_off = nz->nz_off;
    const uint8_t *nz_sym = nz->nz_sym;
    const uint32_t *nz_cnt = nz->nz_cnt;
    const uint64_t *rmass = nz->rmass;
    uint32_t *tab = (uint32_t *)malloc((size_t)256 * nctx * sizeof(uint32_t));
    float *logtab = (float *)malloc((size_t)256 * nctx * sizeof(float));
    uint64_t *tot = (uint64_t *)malloc((size_t)nctx * sizeof(uint64_t));
    float *ltot = (float *)malloc((size_t)nctx * sizeof(float));
    double *cost = (double *)malloc((size_t)nctx * sizeof(double));
    if (!tab || !logtab || !tot || !ltot || !cost) {
        free(tab); free(logtab); free(tot); free(ltot); free(cost);
        uint32_t raw_bits = a3_raw_bits(raw_sel);
        uint32_t sh = raw_bits - cfg->nctx_log2;
        for (uint32_t r = 0; r < raw_size; r++) cmap[r] = (uint8_t)(r >> sh);
        return;
    }
    int niter = raw_size > 256 ? 4 : 6;
    for (int it = 0; it < niter; it++) {
        memset(tab, 0, (size_t)256 * nctx * sizeof(uint32_t));
        memset(tot, 0, (size_t)nctx * sizeof(uint64_t));
        for (uint32_t r = 0; r < raw_size; r++) {
            if (!rmass[r]) continue;
            uint32_t c = cmap[r];
            for (uint32_t j = nz_off[r]; j < nz_off[r + 1]; j++) {
                tab[(size_t)nz_sym[j] * nctx + c] += nz_cnt[j];
                tot[c] += nz_cnt[j];
            }
        }
        for (uint32_t c = 0; c < nctx; c++) ltot[c] = LOGV((uint32_t)(tot[c] + 256));
        for (uint32_t i = 0; i < 256u * nctx; i++) logtab[i] = LOGV(tab[i]);
        int changed = 0;
        for (uint32_t r = 0; r < raw_size; r++) {
            uint64_t rt = rmass[r];
            if (!rt) continue;
            uint32_t cur = cmap[r];
            float saved = ltot[cur];
            ltot[cur] = LOGV((uint32_t)(tot[cur] - rt + 256));
            for (uint32_t c = 0; c < nctx; c++) cost[c] = 0.0;
            for (uint32_t j = nz_off[r]; j < nz_off[r + 1]; j++) {
                uint32_t s = nz_sym[j], v = nz_cnt[j];
                uint32_t *row = tab + (size_t)s * nctx;
                float *lrow = logtab + (size_t)s * nctx;
                uint32_t saved = row[cur];
                float saved_l = lrow[cur];
                row[cur] = saved - v;
                lrow[cur] = LOGV(saved - v);
                for (uint32_t c = 0; c < nctx; c++) {
                    cost[c] += (double)v * (double)(ltot[c] - lrow[c]);
                }
                row[cur] = saved;
                lrow[cur] = saved_l;
            }
            ltot[cur] = saved;
            double bestcost = 1e300;
            int bestc = (int)cur;
            for (uint32_t c = 0; c < nctx; c++) {
                if (cost[c] < bestcost) { bestcost = cost[c]; bestc = (int)c; }
            }
            if (bestc != (int)cur) { cmap[r] = (uint8_t)bestc; changed = 1; }
        }
        if (!changed) break;
    }
    if (raw_size <= 256) {
        uint64_t cmass[A3_MAX_NCTX];
        uint32_t cnz[A3_MAX_NCTX];
        for (int guard = 0; guard < (int)nctx; guard++) {
            memset(cmass, 0, sizeof cmass); memset(cnz, 0, sizeof cnz);
            for (uint32_t r = 0; r < raw_size; r++) {
                uint32_t c = cmap[r];
                if (rmass[r]) { cmass[c] += rmass[r]; cnz[c]++; }
            }
            int empty = -1;
            for (uint32_t c = 0; c < nctx; c++) if (!cmass[c]) { empty = (int)c; break; }
            if (empty < 0) break;
            int src_r = -1; uint64_t bestm = 0;
            for (uint32_t r = 0; r < raw_size; r++) {
                uint32_t c = cmap[r];
                if (c == (uint32_t)empty) continue;
                if (rmass[r] && cnz[c] >= 2) {
                    if (src_r < 0 || rmass[r] < bestm) { src_r = (int)r; bestm = rmass[r]; }
                }
            }
            if (src_r < 0) break;
            cmap[src_r] = (uint8_t)empty;
        }
    } else {
        uint8_t prevc = 0;
        for (uint32_t r = 0; r < raw_size; r++) {
            if (rmass[r]) prevc = cmap[r];
            else cmap[r] = prevc;
        }
    }
#undef LOGV
    free(tab); free(logtab); free(tot); free(ltot); free(cost);
    if (raw_sel <= 2) {
        for (uint32_t b = 0; b < 256; b++) {
            uint32_t raw_b = raw_sel == 0 ? (b >> 2) : b;
            lut[b] = cmap[raw_b];
        }
    }
}
__attribute__((optimize("Os"))) static void build_cmap(const uint32_t *raw, const A3Cfg *cfg, Tables *t) {
    if (cmap_initial(cfg, t)) return;
    uint32_t raw_sel = cfg->raw_sel;
    uint32_t raw_size = a3_raw_size(raw_sel);
    A3LitNz nz;
    memset(&nz, 0, sizeof nz);
    nz.raw_sel = raw_sel; nz.raw_size = raw_size;
    nz.nz_off = (uint32_t *)malloc(((size_t)raw_size + 1) * sizeof(uint32_t));
    nz.rmass = (uint64_t *)calloc(raw_size, sizeof(uint64_t));
    uint32_t total_nz = 0;
    if (nz.nz_off && nz.rmass) {
        for (uint32_t r = 0; r < raw_size; r++) {
            uint64_t rt = 0;
            for (int s = 0; s < 256; s++) { uint32_t v = raw[r * 256 + s]; if (v) { rt += v; total_nz++; } }
            nz.rmass[r] = rt;
        }
        nz.nz_sym = (uint8_t *)malloc(total_nz ? total_nz : 1);
        nz.nz_cnt = (uint32_t *)malloc((size_t)(total_nz ? total_nz : 1) * sizeof(uint32_t));
    }
    if (!nz.nz_off || !nz.rmass || !nz.nz_sym || !nz.nz_cnt) {
        lit_nz_free(&nz);
        uint32_t raw_bits = a3_raw_bits(raw_sel);
        uint32_t sh = raw_bits - cfg->nctx_log2;
        for (uint32_t r = 0; r < raw_size; r++) t->cmap[r] = (uint8_t)(r >> sh);
        return;
    }
    uint32_t k = 0;
    for (uint32_t r = 0; r < raw_size; r++) {
        nz.nz_off[r] = k;
        for (int s = 0; s < 256; s++) { uint32_t v = raw[r * 256 + s]; if (v) { nz.nz_sym[k] = (uint8_t)s; nz.nz_cnt[k] = v; k++; } }
    }
    nz.nz_off[raw_size] = k;
    nz.total_nz = k;
    nz.valid = 1;
    build_cmap_cluster(&nz, cfg, t);
    lit_nz_free(&nz);
}
__attribute__((optimize("Os"))) static void build_cmap_nz(const A3LitNz *nz, const A3Cfg *cfg, Tables *t) {
    if (cmap_initial(cfg, t)) return;
    build_cmap_cluster(nz, cfg, t);
}
static size_t rans_size_vals(const uint8_t *vals, uint32_t n, const uint16_t *freq, const uint16_t *starts) {
    uint32_t x = A3_RANS_L;
    size_t bytes = 4;
    for (int i = (int)n - 1; i >= 0; i--) {
        uint32_t v = vals[i];
        uint32_t f = freq[v], s = starts[v];
        uint32_t xmax = ((A3_RANS_L >> A3_RANS_BITS) << 8) * f;
        while (x >= xmax) { bytes++; x >>= 8; }
        x = ((x / f) << A3_RANS_BITS) + (x % f) + s;
    }
    return bytes;
}
typedef struct {
    int valid;
    uint32_t nctx_log2, raw_sel, ctx_fixed;
    uint32_t raw_size;
    uint8_t *cmap;
    uint8_t lut[256];
    uint8_t cmap_rans, cmap_cond;
    uint16_t cmap_rsz;
    uint16_t cmap_freq[A3_MAX_NCTX];
} CmapCacheEnt;
#define A3_CMAP_CACHE 64
typedef struct { CmapCacheEnt e[A3_CMAP_CACHE]; int next; } CmapCache;
static inline void cmap_cache_clear(CmapCache *c) {
    c->next = 0;
    for (int i = 0; i < A3_CMAP_CACHE; i++) {
        free(c->e[i].cmap);
        c->e[i].cmap = NULL;
        c->e[i].valid = 0;
    }
}
static inline uint32_t raw_cmap_bytes(const A3Cfg *cfg);
__attribute__((optimize("Os"))) static int build_tables(const Stats *st, const A3Cfg *cfg, Tables *t, CmapCache *cmc) {
    t->cfg = *cfg;
    t->nctx = 1u << cfg->nctx_log2;
    t->nrunctx = a3_nrunctx(cfg);
    t->nlenctx = a3_nlenctx(cfg);
    t->lit_bits = 9u + cfg->lit_bits_sel;
    uint32_t lit_maxlen = t->lit_bits > 11u ? 11u : t->lit_bits;
    for (uint32_t c = 0; c < t->nrunctx; c++) {
        huff_lengths(st->litrun[c], A3_LITRUN_SYMS, 9, t->litrun_len[c]);
        huff_codes(t->litrun_len[c], A3_LITRUN_SYMS, t->litrun_code[c]);
    }
    uint32_t nl = a3_len_syms(cfg), nd = a3_dist_syms(cfg);
    for (uint32_t c = 0; c < t->nlenctx; c++) {
        huff_lengths(st->len[c], (int)nl, 9, t->len_len[c]);
        huff_codes(t->len_len[c], (int)nl, t->len_code[c]);
    }
    for (uint32_t d = 0; d < cfg->ndctx; d++) {
        huff_lengths(st->dist[d], (int)nd, 9, t->dist_len[d]);
        huff_codes(t->dist_len[d], (int)nd, t->dist_code[d]);
    }
    CmapCacheEnt *hit = NULL;
    if (cmc) {
        for (int i = 0; i < A3_CMAP_CACHE; i++)
            if (cmc->e[i].valid && cmc->e[i].nctx_log2 == cfg->nctx_log2 &&
                cmc->e[i].raw_sel == cfg->raw_sel && cmc->e[i].ctx_fixed == cfg->ctx_fixed) {
                hit = &cmc->e[i]; break;
            }
        uint32_t raw_size = a3_raw_size(cfg->raw_sel);
        if (hit) {
            memcpy(t->cmap, hit->cmap, raw_size);
            memcpy(t->lit_ctx_lut, hit->lut, 256);
        } else {
            if (st->nz) build_cmap_nz(st->nz, cfg, t);
            else build_cmap(st->lit_raw, cfg, t);
        }
    } else {
        if (st->nz) build_cmap_nz(st->nz, cfg, t);
        else build_cmap(st->lit_raw, cfg, t);
    }
    t->cmap_rans = 0; t->cmap_cond = 0; t->cmap_rsz = 0; t->lit_adapt = 0;
    memset(t->cmap_freq, 0, sizeof t->cmap_freq);
    if (hit) {
        t->cmap_rans = hit->cmap_rans; t->cmap_cond = hit->cmap_cond; t->cmap_rsz = hit->cmap_rsz;
        memcpy(t->cmap_freq, hit->cmap_freq, sizeof t->cmap_freq);
    } else {
        uint32_t cmb = raw_cmap_bytes(cfg);
        if (cmb) {
            uint32_t raw_size = a3_raw_size(cfg->raw_sel);
            uint32_t nctx = t->nctx;
            uint32_t hist[A3_MAX_NCTX];
            uint8_t *vals = (uint8_t *)malloc(raw_size);
            if (vals) {
                size_t bestsz = cmb;
                for (int mode = 0; mode < 2; mode++) {
                    if (mode == 1 && cfg->variant != 2) break;
                    memset(hist, 0, sizeof hist);
                    uint32_t pv = 0;
                    for (uint32_t r = 0; r < raw_size; r++) {
                        uint32_t v = t->cmap[r];
                        if (v >= nctx) v = nctx - 1;
                        uint32_t base = 0;
                        if (mode == 1) {
                            uint32_t pp = a3_cmap_parent(cfg->raw_sel, r);
                            if (pp != r) base = t->cmap[pp];
                        } else base = pv;
                        uint32_t d = (v - base + nctx) % nctx;
                        vals[r] = (uint8_t)d;
                        hist[d]++;
                        pv = v;
                    }
                    uint16_t freq[A3_MAX_NCTX], stt[A3_MAX_NCTX];
                    rans_norm(hist, (int)nctx, freq);
                    rans_starts(freq, (int)nctx, stt);
                    size_t rsz = rans_size_vals(vals, raw_size, freq, stt);
                    uint32_t used = 0;
                    for (uint32_t c = 0; c < nctx; c++) if (freq[c]) used++;
                    size_t hsz = 3 + (nctx + A3_RANS_BITS * used + 7) / 8 + rsz;
                    if (hsz < bestsz) {
                        bestsz = hsz;
                        t->cmap_rans = mode == 0 ? 1 : 0;
                        t->cmap_cond = mode == 1 ? 1 : 0;
                        t->cmap_rsz = (uint16_t)rsz;
                        memcpy(t->cmap_freq, freq, sizeof freq);
                    }
                }
                free(vals);
            }
        }
        if (cmc) {
            uint32_t raw_size = a3_raw_size(cfg->raw_sel);
            int slot = -1;
            for (int i = 0; i < A3_CMAP_CACHE; i++) if (!cmc->e[i].valid) { slot = i; break; }
            if (slot < 0) { slot = cmc->next; cmc->next = (cmc->next + 1) % A3_CMAP_CACHE; }
            CmapCacheEnt *e = &cmc->e[slot];
            uint8_t *nc = (uint8_t *)realloc(e->cmap, raw_size);
            if (nc) {
                e->cmap = nc;
                e->valid = 1; e->nctx_log2 = cfg->nctx_log2; e->raw_sel = cfg->raw_sel; e->ctx_fixed = cfg->ctx_fixed;
                e->raw_size = raw_size;
                memcpy(e->cmap, t->cmap, raw_size);
                memcpy(e->lut, t->lit_ctx_lut, 256);
                e->cmap_rans = t->cmap_rans; e->cmap_cond = t->cmap_cond; e->cmap_rsz = t->cmap_rsz;
                memcpy(e->cmap_freq, t->cmap_freq, sizeof e->cmap_freq);
            }
        }
    }
    for (uint32_t c = 0; c < t->nrunctx; c++) rans_norm(st->litrun[c], A3_LITRUN_SYMS, t->run_freq[c]);
    for (uint32_t c = 0; c < t->nlenctx; c++) rans_norm(st->len[c], (int)nl, t->len_freq[c]);
    for (uint32_t d = 0; d < cfg->ndctx; d++) rans_norm(st->dist[d], (int)nd, t->dist_freq[d]);
    t->rans_use = 0;
    uint32_t raw_size = a3_raw_size(cfg->raw_sel);
    uint32_t (*lit)[256] = (uint32_t (*)[256])calloc((size_t)t->nctx, 256 * sizeof(uint32_t));
    if (!lit) return -1;
    if (st->nz) {
        const A3LitNz *nz = st->nz;
        for (uint32_t r = 0; r < raw_size; r++) {
            uint32_t c;
            if (cfg->raw_sel == 1) c = r >> (4 - cfg->nctx_log2);
            else c = t->cmap[r];
            if (c >= t->nctx) c = t->nctx - 1;
            for (uint32_t j = nz->nz_off[r]; j < nz->nz_off[r + 1]; j++) lit[c][nz->nz_sym[j]] += nz->nz_cnt[j];
        }
    } else {
        for (uint32_t r = 0; r < raw_size; r++) {
            uint32_t c;
            if (cfg->raw_sel == 1) c = r >> (4 - cfg->nctx_log2);
            else c = t->cmap[r];
            if (c >= t->nctx) c = t->nctx - 1;
            for (int s = 0; s < 256; s++) lit[c][s] += st->lit_raw[r * 256 + s];
        }
    }
    uint32_t eff_nt = cfg->ntables ? cfg->ntables : t->nctx;
    if (eff_nt > t->nctx) eff_nt = t->nctx;
    if (!cfg->shared_bm) eff_nt = t->nctx;
    if (eff_nt < 1) eff_nt = 1;
    t->ntables = (uint16_t)eff_nt;
    if (eff_nt == t->nctx) {
        for (uint32_t c = 0; c < t->nctx; c++) {
            t->lit_tabmap[c] = (uint8_t)c;
            t->lit_tabrep[c] = (uint8_t)c;
            uint64_t totc = 0;
            for (int si = 0; si < 256; si++) totc += lit[c][si];
            if (!totc) {
                memset(t->lit_len[c], 0, 256);
                memset(t->lit_code[c], 0, sizeof(t->lit_code[c]));
            } else {
                huff_lengths(lit[c], 256, (int)lit_maxlen, t->lit_len[c]);
                huff_codes(t->lit_len[c], 256, t->lit_code[c]);
            }
        }
    } else {
        uint32_t h[A3_MAX_NCTX][256];
        uint32_t cl[A3_MAX_NCTX];
        int active[A3_MAX_NCTX];
        int nc = (int)t->nctx;
        for (uint32_t c = 0; c < t->nctx; c++) {
            memcpy(h[c], lit[c], sizeof(h[c]));
            cl[c] = c; active[c] = 1;
        }
        while (nc > (int)eff_nt) {
            double bestd = 1e300;
            int ba = -1, bb = -1;
            for (int a = 0; a < (int)t->nctx; a++) {
                if (!active[a]) continue;
                double ta = 0, ca = 0;
                for (int s = 0; s < 256; s++) if (h[a][s]) { double f = (double)h[a][s]; ta += f; ca += f * log2(f); }
                for (int b = a + 1; b < (int)t->nctx; b++) {
                    if (!active[b]) continue;
                    double tb = 0, cb = 0, tab = 0, cab = 0;
                    for (int s = 0; s < 256; s++) {
                        double fa = (double)h[a][s], fb = (double)h[b][s];
                        if (fb) { tb += fb; cb += fb * log2(fb); }
                        double fm = fa + fb;
                        if (fm) { tab += fm; cab += fm * log2(fm); }
                    }
                    double hab = tab ? cab - tab * log2(tab) : 0.0;
                    double ha = ta ? ca - ta * log2(ta) : 0.0;
                    double hb = tb ? cb - tb * log2(tb) : 0.0;
                    double d = hab - ha - hb;
                    if (d < bestd) { bestd = d; ba = a; bb = b; }
                }
            }
            if (ba < 0) break;
            for (int s = 0; s < 256; s++) h[ba][s] += h[bb][s];
            for (uint32_t c = 0; c < t->nctx; c++) if (cl[c] == (uint32_t)bb) cl[c] = (uint32_t)ba;
            active[bb] = 0; nc--;
        }
        int remap[A3_MAX_NCTX];
        int id = 0;
        for (int a = 0; a < (int)t->nctx; a++) if (active[a]) remap[a] = id++;
        for (uint32_t c = 0; c < t->nctx; c++) t->lit_tabmap[c] = (uint8_t)remap[cl[c]];
        uint8_t tablen[A3_MAX_NCTX][256];
        memset(tablen, 0, sizeof tablen);
        int got[A3_MAX_NCTX];
        memset(got, 0, sizeof got);
        for (int a = 0; a < (int)t->nctx; a++) {
            if (!active[a]) continue;
            int tid = remap[a];
            uint64_t toth = 0;
            for (int si = 0; si < 256; si++) toth += h[a][si];
            if (toth) huff_lengths(h[a], 256, (int)lit_maxlen, tablen[tid]);
        }
        for (uint32_t c = 0; c < t->nctx; c++) {
            uint32_t tid = t->lit_tabmap[c];
            if (!got[tid]) { got[tid] = 1; t->lit_tabrep[tid] = (uint8_t)c; }
            memcpy(t->lit_len[c], tablen[tid], 256);
            huff_codes(t->lit_len[c], 256, t->lit_code[c]);
        }
    }
    {
        uint8_t bm[32];
        memset(bm, 0, 32);
        for (uint32_t c = 0; c < t->nctx; c++)
            for (int i = 0; i < 256; i++)
                if (t->lit_len[c][i]) bm[i >> 3] |= (uint8_t)(1u << (i & 7));
        memcpy(t->bm_bits, bm, 32);
        t->bm_all = 1;
        for (int i = 0; i < 32; i++) if (bm[i] != 0xFFu) { t->bm_all = 0; break; }
        t->bm_range = 0; t->bm_min = 0; t->bm_max = 255;
        if (!t->bm_all) {
            int lo = -1, hi = -1;
            for (int i = 0; i < 256; i++)
                if (bm[i >> 3] & (1u << (i & 7))) { if (lo < 0) lo = i; hi = i; }
            if (lo >= 0) {
                uint32_t span = (uint32_t)(hi - lo + 1);
                uint32_t rb = (span + 7) / 8;
                if (2 + rb < 32) { t->bm_range = 1; t->bm_min = (uint8_t)lo; t->bm_max = (uint8_t)hi; }
            }
        }
        uint32_t nt = t->ntables ? t->ntables : t->nctx;
        uint8_t vals[A3_MAX_NCTX * 256];
        uint32_t nv = 0;
        uint32_t hist[12];
        memset(hist, 0, sizeof hist);
        for (uint32_t k = 0; k < nt; k++) {
            uint32_t c = t->lit_tabrep[k];
            for (int i = 0; i < 256; i++)
                if (bm[i >> 3] & (1u << (i & 7))) {
                    uint8_t v = t->lit_len[c][i];
                    vals[nv++] = v;
                    hist[v]++;
                }
        }
        huff_lengths(hist, 12, 7, t->litlen_len);
        uint64_t hbits = 0;
        for (uint32_t i = 0; i < nv; i++) hbits += t->litlen_len[vals[i]];
        size_t hcost = 6 + (size_t)((hbits + 7) / 8);
        rans_norm(hist, 12, t->litlen_freq);
        uint16_t lst[12];
        rans_starts(t->litlen_freq, 12, lst);
        size_t rsz = rans_size_vals(vals, nv, t->litlen_freq, lst);
        uint32_t used = 0;
        for (int v = 0; v < 12; v++) if (t->litlen_freq[v]) used++;
        size_t rcost = 3 + (size_t)((12 + 10 * used + 7) / 8) + rsz;
        uint32_t hd[23]; memset(hd, 0, sizeof hd);
        if (nv) {
            for (uint32_t k = 0; k < nt; k++) {
                uint32_t c = t->lit_tabrep[k];
                int prev = 0;
                for (int i = 0; i < 256; i++)
                    if (bm[i >> 3] & (1u << (i & 7))) {
                        int v = t->lit_len[c][i];
                        int d = v - prev + 11;
                        if (d < 0) d = 0;
                        if (d > 22) d = 22;
                        hd[d]++;
                        prev = v;
                    }
            }
        }
        huff_lengths(hd, 23, 7, t->litlen_dlen);
        uint64_t dbits = 0;
        if (nv) {
            for (uint32_t k = 0; k < nt; k++) {
                uint32_t c = t->lit_tabrep[k];
                int prev = 0;
                for (int i = 0; i < 256; i++)
                    if (bm[i >> 3] & (1u << (i & 7))) {
                        int v = t->lit_len[c][i];
                        int d = v - prev + 11;
                        if (d < 0) d = 0;
                        if (d > 22) d = 22;
                        dbits += t->litlen_dlen[d];
                        prev = v;
                    }
            }
        }
        size_t dcost = 12 + (size_t)((dbits + 7) / 8);
        t->litlen_dbytes = (uint16_t)((dbits + 7) / 8);
        uint32_t M = 0;
        for (int i = 0; i < 256; i++) if (bm[i >> 3] & (1u << (i & 7))) M++;
        uint32_t bitsM = 0;
        while ((1u << bitsM) < M + 1u) bitsM++;
        uint32_t snz[A3_MAX_NCTX]; memset(snz, 0, sizeof snz);
        uint32_t slh[12]; memset(slh, 0, sizeof slh);
        uint32_t Msum = 0;
        for (uint32_t k = 0; k < nt; k++) {
            uint32_t c = t->lit_tabrep[k];
            uint32_t cnt = 0;
            for (int i = 0; i < 256; i++)
                if (bm[i >> 3] & (1u << (i & 7))) {
                    uint32_t v = t->lit_len[c][i];
                    if (v) { cnt++; if (v < 12) slh[v]++; }
                }
            snz[k] = cnt;
            Msum += cnt;
        }
        uint8_t slen[12]; memcpy(slen, t->litlen_len, 12);
        if (M && Msum) huff_lengths(slh, 12, 7, slen);
        uint64_t svbits = 0;
        for (uint32_t k = 0; k < nt; k++) {
            uint32_t c = t->lit_tabrep[k];
            for (int i = 0; i < 256; i++)
                if (bm[i >> 3] & (1u << (i & 7))) {
                    uint32_t v = t->lit_len[c][i];
                    if (v) svbits += slen[v];
                }
        }
        size_t rsz_sp = 0;
        if (M && Msum && nt <= 16) {
            uint8_t *barr = (uint8_t *)malloc((size_t)nt * M + 16);
            if (barr) {
                for (uint32_t k = 0; k < nt; k++) {
                    uint32_t c = t->lit_tabrep[k];
                    uint32_t j = 0;
                    for (int i = 0; i < 256; i++)
                        if (bm[i >> 3] & (1u << (i & 7))) barr[k * M + j++] = t->lit_len[c][i] ? 1 : 0;
                }
                uint8_t *endb = t->litlen_sbits + sizeof(t->litlen_sbits);
                R3Enc e;
                r3_enc_init(&e, endb);
                int bad = 0;
                for (int k = (int)nt - 1; k >= 0 && !bad; k--) {
                    if (snz[k] == 0 || snz[k] == M) continue;
                    uint32_t cnts[2] = { M - snz[k], snz[k] };
                    uint16_t fq[2], stt[2];
                    rans_norm(cnts, 2, fq);
                    if (!fq[0] || !fq[1]) { bad = 1; break; }
                    rans_starts(fq, 2, stt);
                    for (int j = (int)M - 1; j >= 0; j--) {
                        uint32_t b = barr[(uint32_t)k * M + (uint32_t)j];
                        r3_enc_put(&e, stt[b], fq[b]);
                    }
                }
                if (!bad) {
                    uint8_t *stp = r3_enc_done(&e);
                    size_t rsz2 = (size_t)(endb - stp);
                    if (rsz2 < sizeof(t->litlen_sbits)) {
                        memmove(t->litlen_sbits, stp, rsz2);
                        rsz_sp = rsz2;
                        t->litlen_srsz = (uint16_t)rsz2;
                    }
                }
                free(barr);
            }
        }
        size_t spcost = (size_t)-1;
        if (M && Msum && rsz_sp)
            spcost = 6 + (size_t)((nt * bitsM + 7) / 8) + 3 + rsz_sp + (size_t)((svbits + 7) / 8);
        t->litlen_delta = 0;
        t->litlen_rans = 0;
        t->litlen_sparse = 0;
        if (M && Msum && rsz_sp && spcost <= hcost && spcost <= rcost && spcost <= dcost) {
            t->litlen_sparse = 1;
            for (uint32_t kk = 0; kk < nt && kk < A3_MAX_NCTX; kk++) t->litlen_snz[kk] = (uint16_t)snz[kk];
            memcpy(t->litlen_len, slen, 12);
        } else if (nv && rcost <= hcost && rcost <= dcost) {
            t->litlen_rans = 1;
            t->litlen_rsz = (uint16_t)rsz;
        } else if (nv && dcost < hcost) {
            t->litlen_delta = 1;
            t->litlen_rsz = (uint16_t)rsz;
        } else {
            t->litlen_rsz = (uint16_t)rsz;
        }
    }
    free(lit);
    return 0;
}

static inline uint32_t freq_price(uint32_t f, uint32_t eb) {
    if (!f) return (15u + eb) << 4;
    double b = log2((double)A3_RANS_M / (double)f);
    return (uint32_t)(b * 16.0 + 0.5) + (eb << 4);
}
__attribute__((optimize("Os"))) static void make_prices(Tables *t, const Token *toks, uint32_t nt, Prices *pr) {
    uint8_t ru = t->rans_use;
    for (uint32_t c = 0; c < t->nctx; c++)
        for (uint32_t s = 0; s < 256; s++) {
            uint32_t l = t->lit_len[c][s];
            pr->lit[c][s] = (l ? l : (t->lit_bits + 4u)) << 4;
        }
    for (uint32_t c = 0; c < t->nlenctx; c++)
        for (uint32_t L = 2; L <= A3_MAXLEN; L++) {
            uint32_t e, eb;
            uint32_t code = len_code(L, (int)(t->cfg.fine & 1), &e, &eb);
            (void)ru;
            pr->len[c][L] = freq_price(t->len_freq[c][code], eb);
        }
    for (uint32_t c = 0; c < t->nrunctx; c++) pr->run0[c] = freq_price(t->run_freq[c][0], 0);
    uint32_t pnd = a3_dist_syms(&t->cfg);
    for (uint32_t d = 0; d < t->cfg.ndctx; d++)
        for (uint32_t c = 0; c < pnd; c++) {
            pr->dist[d][c] = freq_price(t->dist_freq[d][c], 0);
        }
    uint64_t bits = 0, lits = 0, base = 0;
    uint32_t reps[4] = { 0, 0, 0, 0 };
    uint32_t prev_len = 0, prev_type = 0, prev_runlen = 0;
    for (uint32_t i = 0; i < nt; i++) {
        uint32_t run = toks[i].litrun;
        uint32_t sym = litrun_sym(run);
        uint32_t rc = runctx_of(prev_len, prev_type, prev_runlen, t->cfg.runctx_mode, t->cfg.variant);
        bits += (freq_price(t->run_freq[rc][sym], litrun_extra_bits(sym)) + 8) >> 4;
        base += (pr->run0[rc] + 8) >> 4;
        lits += run;
        if (toks[i].mlen) {
            uint32_t d = toks[i].dist;
            int r = rep_find(reps, d);
            if (r >= 0) { rep_move(reps, r); prev_type = 2; }
            else { rep_shift(reps, d); prev_type = 1; }
            prev_len = toks[i].mlen;
            prev_runlen = run;
        }
    }
    pr->lit_amort = (lits && bits > base) ? (uint32_t)(((bits - base) << 4) / lits) : 0;
}

/* ------------------------------------------------------------------ */
/* greedy parse                                                        */
/* ------------------------------------------------------------------ */
static inline uint32_t h3_of(const uint8_t *p) {
    uint32_t v = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);
    return (v * 2654435761u) >> 12;
}
static uint32_t parse_greedy(const uint8_t *src, uint32_t n, Token *toks, uint32_t cap,
                             uint32_t depth, uint32_t nice, uint32_t maxlen, int hashbits, int variant) {
    CsrFinder f;
    if (csr_init(&f, src, n, hashbits, depth, nice, maxlen)) return 0;
    uint32_t *head3 = NULL;
    if (variant) {
        head3 = (uint32_t *)malloc((1u << 20) * sizeof(uint32_t));
        if (head3) memset(head3, 0xFF, (1u << 20) * sizeof(uint32_t));
    }
    uint32_t nt = 0, pos = 0, litrun = 0;
    uint32_t reps[4] = { 0, 0, 0, 0 };
    while (pos < n) {
        uint32_t blen = 0, bdist = 0;
        csr_find_best(&f, pos, &blen, &bdist);
        uint32_t rlen = 0, ridx = 0;
        best_rep(src, pos, n, reps, maxlen, &rlen, &ridx);
        uint32_t l3 = 0, d3 = 0;
        if (head3 && pos + 3 <= n) {
            uint32_t h = h3_of(src + pos);
            uint32_t cand = head3[h];
            head3[h] = pos;
            if (cand != A3_NIL && pos - cand <= (1u << 20)) {
                uint32_t lim = n - pos; if (lim > maxlen) lim = maxlen;
                if (src[cand] == src[pos] && src[cand + 1] == src[pos + 1] && src[cand + 2] == src[pos + 2]) {
                    l3 = match_len_from(src + cand, src + pos, 3, lim);
                    d3 = pos - cand;
                }
            }
        }
        uint32_t clen = 0, cdist = 0;
        int isrep = 0;
        if (rlen >= 2 && (blen < A3_MINMATCH || rlen + 1 >= blen)) {
            clen = rlen; cdist = reps[ridx]; isrep = 1;
        } else if (blen >= A3_MINMATCH) {
            clen = blen; cdist = bdist;
            if (l3 > clen) { clen = l3; cdist = d3; }
        } else if (l3 >= 3) {
            clen = l3; cdist = d3;
        }
        if (clen) {
            if (pos + 1 < n && clen < f.nice) {
                uint32_t nblen = 0, nbdist = 0, nrlen = 0, nridx = 0;
                csr_find_best(&f, pos + 1, &nblen, &nbdist);
                best_rep(src, pos + 1, n, reps, maxlen, &nrlen, &nridx);
                uint32_t nlen = 0;
                if (nrlen >= 2 && (nblen < A3_MINMATCH || nrlen + 1 >= nblen)) nlen = nrlen;
                else if (nblen >= A3_MINMATCH) nlen = nblen;
                if (nlen > clen + 1) { litrun++; pos++; continue; }
            }
            if (nt >= cap) { csr_free(&f); free(head3); return 0; }
            toks[nt].litrun = litrun; toks[nt].mlen = clen; toks[nt].dist = cdist; nt++;
            litrun = 0;
            if (isrep) rep_move(reps, (int)ridx); else rep_shift(reps, cdist);
            pos += clen;
        } else {
            litrun++; pos++;
        }
    }
    if (litrun) {
        if (nt >= cap) { csr_free(&f); free(head3); return 0; }
        toks[nt].litrun = litrun; toks[nt].mlen = 0; toks[nt].dist = 0; nt++;
    }
    csr_free(&f); free(head3);
    return nt;
}

/* ------------------------------------------------------------------ */
/* optimal parse (forward DP)                                          */
/* ------------------------------------------------------------------ */
typedef struct {
    uint32_t cost;
    uint32_t rep[4];
    uint32_t dist;
    uint16_t len;
    uint16_t pmlen;
    uint8_t type;
    uint8_t ridx;
    uint8_t runlen;
    uint8_t pmtype;
    uint8_t prun;
    uint8_t pdb;
} DpNode;
static inline void dp_set2(DpNode *t, uint32_t nc, uint16_t len, uint32_t dist,
                           uint8_t type, uint8_t ridx, uint32_t r0, uint32_t r1, uint32_t r2, uint32_t r3,
                           uint8_t runlen, uint16_t pmlen, uint8_t pmtype, uint8_t prun, uint8_t pdb) {
    if (nc >= t->cost) return;
    t->cost = nc; t->len = len; t->dist = dist; t->type = type; t->ridx = ridx; t->runlen = runlen;
    t->pmlen = pmlen; t->pmtype = pmtype; t->prun = prun; t->pdb = pdb;
    t->rep[0] = r0; t->rep[1] = r1; t->rep[2] = r2; t->rep[3] = r3;
}
static inline DpNode *dp_tgt(DpNode *dpS, DpNode *dpL, uint32_t q, uint32_t L, uint32_t *lmax_q) {
    if (L <= A3_SRING) return &dpS[(q + L) & A3_SRING_MASK];
    if (q + L > *lmax_q) *lmax_q = q + L;
    return &dpL[(q + L) & A3_LRING_MASK];
}
static inline DpNode *dp_pop(DpNode *dpS, DpNode *dpL, uint32_t pos) {
    DpNode *cs = &dpS[pos & A3_SRING_MASK];
    DpNode *cl = &dpL[pos & A3_LRING_MASK];
    return cl->cost <= cs->cost ? cl : cs;
}
static const uint16_t len_cands[] = {
    2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
    18, 20, 24, 28, 32, 40, 48, 64, 80, 96, 128, 160, 192,
    256, 320, 384, 480, 511, 640, 768, 1024, 1536, 2048, 3072, 4096
};
#define N_LEN_CANDS ((int)(sizeof(len_cands) / sizeof(len_cands[0])))

typedef struct {
    uint8_t *np;
    uint16_t *lens;
    uint32_t *dists;
    uint32_t n;
    uint32_t total;
    uint32_t cap;
} MatchStore;
static void ms_free(MatchStore *ms) {
    free(ms->np); free(ms->lens); free(ms->dists);
    ms->np = NULL; ms->lens = NULL; ms->dists = NULL;
}
static int ms_build(MatchStore *ms, const uint8_t *src, uint32_t n, int hb, uint32_t depth, uint32_t nice, uint32_t maxlen) {
    ms->n = n; ms->total = 0;
    ms->cap = (uint32_t)((size_t)n * 2 + 64);
    ms->np = (uint8_t *)malloc((size_t)n + 1);
    ms->lens = (uint16_t *)malloc((size_t)ms->cap * sizeof(uint16_t));
    ms->dists = (uint32_t *)malloc((size_t)ms->cap * sizeof(uint32_t));
    if (!ms->np || !ms->lens || !ms->dists) { ms_free(ms); return -1; }
    BtFinder cbf;
    if (bt_init(&cbf, src, n, hb, depth, nice, maxlen)) { ms_free(ms); return -1; }
    for (uint32_t q = 0; q < n; q++) {
        if (q + 20 + 4 <= n) {
            uint32_t hq = bhash(&cbf, src + q + 20);
            __builtin_prefetch(&cbf.head[hq], 1, 1);
        }
        uint32_t lens[8], dists[8];
        int np = bt_find_insert(&cbf, q, lens, dists, 8);
        if (ms->total + (uint32_t)np > ms->cap) {
            uint32_t ncap = ms->cap + ms->cap / 2 + 1024;
            uint16_t *nl = (uint16_t *)realloc(ms->lens, (size_t)ncap * sizeof(uint16_t));
            if (!nl) { bt_free(&cbf); ms_free(ms); return -1; }
            ms->lens = nl;
            uint32_t *nd = (uint32_t *)realloc(ms->dists, (size_t)ncap * sizeof(uint32_t));
            if (!nd) { bt_free(&cbf); ms_free(ms); return -1; }
            ms->dists = nd;
            ms->cap = ncap;
        }
        ms->np[q] = (uint8_t)np;
        for (int i = 0; i < np; i++) {
            ms->lens[ms->total] = (uint16_t)lens[i];
            ms->dists[ms->total] = dists[i];
            ms->total++;
        }
    }
    bt_free(&cbf);
    return 0;
}
static uint32_t parse_dp(const uint8_t *src, uint32_t n, const Prices *pr, Token *toks, uint32_t cap,
                         const Tables *t, uint32_t depth, uint32_t nice, uint32_t maxlen, int hashbits,
                         int use_bt, uint32_t token_pen, const MatchStore *mc, int variant,
                         const uint32_t *prev3) {
    Finder f;
    BtFinder bf;
    int use_chain2 = 0;
    if (!mc) {
        if (use_bt) {
            if (bt_init(&bf, src, n, hashbits, depth, nice, maxlen)) return 0;
            if (use_chain2 && finder_init(&f, src, n, hashbits, 16, nice, maxlen)) { bt_free(&bf); return 0; }
        } else {
            if (finder_init(&f, src, n, hashbits, depth, nice, maxlen)) return 0;
        }
    }
    uint32_t ms_idx = 0;
    DpNode *dpS = (DpNode *)malloc(A3_SRING * sizeof(DpNode));
    DpNode *dpL = (DpNode *)malloc(A3_LRING * sizeof(DpNode));
    uint32_t *rmeta = (uint32_t *)malloc(((size_t)n + 1) * sizeof(uint32_t));
    uint32_t *rdist = (uint32_t *)malloc(((size_t)n + 1) * sizeof(uint32_t));
    uint32_t l3_maxd = 0;
    if (variant) l3_maxd = n <= 65536u ? (1u << 30) : 1024u;
    if (!dpS || !dpL || !rmeta || !rdist) {
        free(dpS); free(dpL); free(rmeta); free(rdist);
        if (!mc) { if (use_bt) { bt_free(&bf); if (use_chain2) finder_free(&f); } else finder_free(&f); }
        return 0;
    }
    uint32_t run_price[A3_MAX_RUNCTX][A3_LITRUN_SYMS];
    for (uint32_t rc = 0; rc < t->nrunctx; rc++)
        for (uint32_t sy = 0; sy < A3_LITRUN_SYMS; sy++)
            run_price[rc][sy] = freq_price(t->run_freq[rc][sy], litrun_extra_bits(sy));
    for (uint32_t i = 0; i < A3_SRING; i++) dpS[i].cost = A3_INF;
    for (uint32_t i = 0; i < A3_LRING; i++) dpL[i].cost = A3_INF;
    dpS[0].cost = variant ? run_price[0][0] : 0;
    dpS[0].rep[0] = dpS[0].rep[1] = dpS[0].rep[2] = dpS[0].rep[3] = 0;
    dpS[0].len = 0; dpS[0].type = 0; dpS[0].runlen = 0;
    dpS[0].pmlen = 0; dpS[0].pmtype = 0; dpS[0].prun = 0; dpS[0].pdb = 0;
    const uint16_t *cands = len_cands;
    const int ncands = N_LEN_CANDS;
    uint32_t cand_lp[A3_MAX_LENCTX][64];
    for (uint32_t lc = 0; lc < t->nlenctx; lc++)
        for (int ci = 0; ci < ncands; ci++) cand_lp[lc][ci] = pr->len[lc][cands[ci]];
    typedef struct { uint32_t d, pos, len; } A3RepCache;
    A3RepCache rcache[32];
    for (int i = 0; i < 32; i++) { rcache[i].d = 0; rcache[i].pos = 0xFFFFFFFFu; rcache[i].len = 0; }
    uint32_t cand_dc1[64], cand_rc1[64], cand_rc2[64], cand_base[64];
    const uint32_t *cand_drow1[64];
    for (int ci = 0; ci < ncands; ci++) {
        uint32_t L = cands[ci];
        cand_dc1[ci] = dctx_of2(L, 0, 0, t->cfg.ndctx, variant, 0);
        cand_rc1[ci] = runctx_of(L, 1, 0, t->cfg.runctx_mode, variant);
        cand_rc2[ci] = runctx_of(L, 2, 0, t->cfg.runctx_mode, variant);
        cand_base[ci] = L <= 3 ? 0u : (1u + ((L - 4u) >> 3)) < 4u ? (1u + ((L - 4u) >> 3)) : 3u;
        cand_drow1[ci] = pr->dist[cand_dc1[ci]];
    }
    const int lit_fast = t->cfg.raw_sel <= 2;
    const uint8_t *lit_lut = t->lit_ctx_lut;

    uint32_t lmax_q = 0;
    for (uint32_t q = 0; q < n; q++) {
        DpNode *cq;
        if (q > lmax_q) cq = &dpS[q & A3_SRING_MASK];
        else cq = dp_pop(dpS, dpL, q);
        uint32_t cost = cq->cost;
        dpS[q & A3_SRING_MASK].cost = A3_INF;
        if (q <= lmax_q) dpL[q & A3_LRING_MASK].cost = A3_INF;
        uint32_t prev_len = variant >= 2 ? cq->pmlen : cq->len;
        uint32_t prev_type = variant >= 2 ? cq->pmtype : cq->type;
        uint32_t prev_runlen = variant >= 2 ? cq->prun : 0;
        uint32_t prev_pdb = variant >= 2 ? cq->pdb : 0;
        if (q) {
            rmeta[q] = (uint32_t)cq->len | ((uint32_t)cq->type << 16) | ((uint32_t)cq->ridx << 18);
            rdist[q] = cq->dist;
        }
        const uint32_t reps[4] = { cq->rep[0], cq->rep[1], cq->rep[2], cq->rep[3] };
        uint32_t runlen = cq->runlen;
        uint32_t run_ctx = runctx_of(prev_len, prev_type, prev_runlen, t->cfg.runctx_mode, variant);
        uint32_t len_ctx = lenctx_of(prev_len, prev_type, runlen, prev_runlen, t->cfg.lenctx_mode, variant);
        uint32_t run0 = variant ? run_price[run_ctx][runlen] : pr->run0[run_ctx];
        const uint32_t *lp = cand_lp[len_ctx];
        uint8_t prun_b = runlen > 0 ? 1 : 0;

        /* literal */
        {
            uint32_t ctx = lit_fast ? lit_lut[q ? src[q - 1] : 0] : lit_ctx_at(t, src, q, reps[0]);
            if (variant) {
                uint8_t nrl = runlen < 14 ? (uint8_t)(runlen + 1) : (runlen == 14 ? 15 : (uint8_t)runlen);
                uint32_t nc = cost + pr->lit[ctx][src[q]] + run_price[run_ctx][nrl] - run_price[run_ctx][runlen];
                dp_set2(&dpS[(q + 1) & A3_SRING_MASK], nc, 1, 0, 0, 0, reps[0], reps[1], reps[2], reps[3], nrl, (uint16_t)prev_len, (uint8_t)prev_type, (uint8_t)prev_runlen, (uint8_t)prev_pdb);
            } else {
                uint32_t nc = cost + pr->lit[ctx][src[q]] + pr->lit_amort;
                dp_set2(&dpS[(q + 1) & A3_SRING_MASK], nc, 1, 0, 0, 0, reps[0], reps[1], reps[2], reps[3], 0, (uint16_t)prev_len, (uint8_t)prev_type, (uint8_t)prev_runlen, (uint8_t)prev_pdb);
            }
        }

        /* rep matches */
        uint32_t rlen[4] = { 0, 0, 0, 0 };
        {
            uint32_t rlim = n - q;
            if (rlim > maxlen) rlim = maxlen;
            for (uint32_t r = 0; r < 4; r++) {
                uint32_t d = reps[r];
                if (d == 0 || d > q) continue;
                A3RepCache *ce = &rcache[d & 31u];
                uint32_t hit = (ce->len >= 2 && ce->d == d && ce->pos == q - 1);
                uint32_t l0 = hit ? ce->len - 1 : 0;
                if (l0 > rlim) l0 = rlim;
                uint32_t l = match_len_from(src + q - d, src + q, l0, rlim);
                ce->d = d; ce->pos = q; ce->len = l;
                if (l < 2) continue;
                rlen[r] = l;
                if (l > 16) {
                    uint32_t nr[4];
                    { uint32_t tmp = reps[r]; for (int z = (int)r; z > 0; z--) nr[z] = reps[z - 1]; nr[0] = tmp;
                      for (int z = (int)r + 1; z < 4; z++) nr[z] = reps[z]; }
                    uint32_t cand[3] = { l, l - 1, l - 2 };
                    for (int j = 0; j < 3; j++) {
                        uint32_t L = cand[j];
                        if (L < 2 || L > maxlen) continue;
                        uint32_t nrc = runctx_of(L, 2, runlen, t->cfg.runctx_mode, variant);
                        uint32_t dc = dctx_of2(L, runlen, prev_len, t->cfg.ndctx, variant, prev_pdb);
                        uint32_t nc = cost + (variant ? run_price[nrc][0] : run0) + pr->dist[dc][r] + pr->len[len_ctx][L] + token_pen;
                        dp_set2(dp_tgt(dpS, dpL, q, L, &lmax_q), nc, (uint16_t)L, d, 2, (uint8_t)r, nr[0], nr[1], nr[2], nr[3], 0, (uint16_t)L, 2, prun_b, 0);
                    }
                }
            }
            if (rlen[0] | rlen[1] | rlen[2] | rlen[3]) {
                uint32_t rmax = rlen[0];
                if (rlen[1] > rmax) rmax = rlen[1];
                if (rlen[2] > rmax) rmax = rlen[2];
                if (rlen[3] > rmax) rmax = rlen[3];
                for (int ci = 0; ci < ncands && cands[ci] <= rmax; ci++) {
                    uint32_t L = cands[ci];
                    const uint32_t *dr = variant < 2 ? cand_drow1[ci] : pr->dist[dctx_of2(L, runlen, prev_len, t->cfg.ndctx, variant, prev_pdb)];
                    uint32_t bestc = A3_INF; int br = -1;
                    if (rlen[0] >= L) { bestc = dr[0]; br = 0; }
                    if (rlen[1] >= L && dr[1] < bestc) { bestc = dr[1]; br = 1; }
                    if (rlen[2] >= L && dr[2] < bestc) { bestc = dr[2]; br = 2; }
                    if (rlen[3] >= L && dr[3] < bestc) { bestc = dr[3]; br = 3; }
                    if (br < 0) continue;
                    uint32_t nr[4];
                    { uint32_t tmp = reps[br]; for (int z = br; z > 0; z--) nr[z] = reps[z - 1]; nr[0] = tmp;
                      for (int z = br + 1; z < 4; z++) nr[z] = reps[z]; }
                    uint32_t nrc = variant < 2 ? cand_rc2[ci] : runctx_of(L, 2, runlen, t->cfg.runctx_mode, variant);
                    uint32_t nc = cost + (variant ? run_price[nrc][0] : run0) + bestc + lp[ci] + token_pen;
                    dp_set2(dp_tgt(dpS, dpL, q, L, &lmax_q), nc, (uint16_t)L, reps[br], 2, (uint8_t)br, nr[0], nr[1], nr[2], nr[3], 0, (uint16_t)L, 2, prun_b, 0);
                }
            }
        }

        /* normal matches */
        {
            uint32_t lens_buf[16], dists_buf[16];
            uint16_t lens16_buf[16];
            const uint16_t *lens;
            const uint32_t *dists;
            int np;
            if (mc) {
                np = mc->np[q];
                lens = mc->lens + ms_idx;
                dists = mc->dists + ms_idx;
                ms_idx += (uint32_t)np;
            } else if (use_bt) {
                np = bt_find_insert(&bf, q, lens_buf, dists_buf, 8);
                if (use_chain2) {
                    uint32_t lens2[8], dists2[8];
                    int np2 = find_frontier(&f, q, lens2, dists2, 8);
                    finder_insert2(&f, q);
                    for (int i = 0; i < np2 && np < 16; i++) { lens_buf[np] = lens2[i]; dists_buf[np] = dists2[i]; np++; }
                }
                for (int i = 0; i < np; i++) lens16_buf[i] = (uint16_t)lens_buf[i];
                lens = lens16_buf; dists = dists_buf;
            } else {
                np = find_frontier(&f, q, lens_buf, dists_buf, 8); finder_insert2(&f, q);
                for (int i = 0; i < np; i++) lens16_buf[i] = (uint16_t)lens_buf[i];
                lens = lens16_buf; dists = dists_buf;
            }
            uint32_t dcode[16], debc[16];
            uint8_t dpdb[16];
            for (int i = 0; i < np; i++) {
                uint32_t e, eb;
                dcode[i] = dist_code(dists[i], (int)(t->cfg.fine & 1), &e, &eb);
                debc[i] = eb << 4;
                dpdb[i] = (uint8_t)pdb_of(dcode[i]);
            }
            uint32_t nmax = np ? lens[np - 1] : 0;
            uint32_t suf_min[8][16];
            uint8_t suf_arg[8][16];
            if (np > 1) {
                if (variant < 2) {
                    for (uint32_t row = 0; row < t->cfg.ndctx; row++) {
                        const uint32_t *drow = pr->dist[row];
                        uint32_t mn = A3_INF; int ai = np - 1;
                        for (int i = np - 1; i >= 0; i--) {
                            uint32_t v = drow[dcode[i]] + debc[i];
                            if (v <= mn) { mn = v; ai = i; }
                            suf_min[row][i] = mn; suf_arg[row][i] = (uint8_t)ai;
                        }
                    }
                } else {
                    uint32_t off = dctx_of2(0, runlen, prev_len, t->cfg.ndctx, 2, prev_pdb);
                    uint32_t dc_b[4] = { off, off + 1, off + 2, off + 3 };
                    for (int row = 1; row < 4; row++) {
                        const uint32_t *drow = pr->dist[dc_b[row]];
                        uint32_t mn = A3_INF; int ai = np - 1;
                        for (int i = np - 1; i >= 0; i--) {
                            uint32_t v = drow[dcode[i]] + debc[i];
                            if (v <= mn) { mn = v; ai = i; }
                            suf_min[row][i] = mn; suf_arg[row][i] = (uint8_t)ai;
                        }
                    }
                }
            }
            if (np == 1) {
                uint32_t L0 = lens[0], d0 = dists[0], code0 = dcode[0], eb0 = debc[0];
                uint8_t pdb0 = dpdb[0];
                for (int ci = 2; ci < ncands && cands[ci] <= L0; ci++) {
                    uint32_t L = cands[ci];
                    uint32_t dc = variant < 2 ? cand_dc1[ci] : dctx_of2(L, runlen, prev_len, t->cfg.ndctx, variant, prev_pdb);
                    const uint32_t *drow = variant < 2 ? cand_drow1[ci] : pr->dist[dc];
                    uint32_t bestc = drow[code0] + eb0;
                    uint32_t nrc = variant < 2 ? cand_rc1[ci] : runctx_of(L, 1, runlen, t->cfg.runctx_mode, variant);
                    uint32_t nc = cost + (variant ? run_price[nrc][0] : run0) + bestc + lp[ci] + token_pen;
                    dp_set2(dp_tgt(dpS, dpL, q, L, &lmax_q), nc, (uint16_t)L, d0, 1, 0, d0, reps[0], reps[1], reps[2], 0, (uint16_t)L, 1, prun_b, pdb0);
                }
            } else if (np > 1) {
                int i0 = 0;
                for (int ci = 2; ci < ncands && cands[ci] <= nmax; ci++) {
                    uint32_t L = cands[ci];
                    while (lens[i0] < L) i0++;
                    uint32_t row = variant < 2 ? cand_dc1[ci] : cand_base[ci];
                    uint32_t bestc = suf_min[row][i0]; int bi = suf_arg[row][i0];
                    uint32_t d = dists[bi];
                    uint32_t nrc = variant < 2 ? cand_rc1[ci] : runctx_of(L, 1, runlen, t->cfg.runctx_mode, variant);
                    uint32_t nc = cost + (variant ? run_price[nrc][0] : run0) + bestc + lp[ci] + token_pen;
                    dp_set2(dp_tgt(dpS, dpL, q, L, &lmax_q), nc, (uint16_t)L, d, 1, 0, d, reps[0], reps[1], reps[2], 0, (uint16_t)L, 1, prun_b, dpdb[bi]);
                }
            }
            for (int i = 0; i < np; i++) {
                uint32_t L0 = lens[i], d = dists[i];
                if (L0 > 16) {
                    uint32_t code = dcode[i], eb_cost = debc[i];
                    uint32_t nr[4] = { d, reps[0], reps[1], reps[2] };
                    uint32_t cand[3] = { L0, L0 - 1, L0 - 2 };
                    for (int j = 0; j < 3; j++) {
                        uint32_t L = cand[j];
                        if (L < A3_MINMATCH || L > maxlen) continue;
                        uint32_t dc = dctx_of2(L, runlen, prev_len, t->cfg.ndctx, variant, prev_pdb);
                        uint32_t nrc = runctx_of(L, 1, runlen, t->cfg.runctx_mode, variant);
                        uint32_t nc = cost + (variant ? run_price[nrc][0] : run0) + pr->dist[dc][code] + eb_cost + pr->len[len_ctx][L] + token_pen;
                        dp_set2(dp_tgt(dpS, dpL, q, L, &lmax_q), nc, (uint16_t)L, d, 1, 0, nr[0], nr[1], nr[2], nr[3], 0, (uint16_t)L, 1, prun_b, dpdb[i]);
                    }
                }
            }
            if (prev3 && q + 3 <= n) {
                uint32_t cand = prev3[q];
                if (cand != A3_NIL && q - cand <= l3_maxd) {
                    uint32_t lim = n - q; if (lim > maxlen) lim = maxlen;
                    if (src[cand] == src[q] && src[cand + 1] == src[q + 1] && src[cand + 2] == src[q + 2]) {
                        uint32_t l3 = match_len_from(src + cand, src + q, 3, lim);
                        uint32_t d3 = q - cand;
                        uint32_t e, eb;
                        uint32_t code = dist_code(d3, (int)(t->cfg.fine & 1), &e, &eb);
                        uint32_t nr[4] = { d3, reps[0], reps[1], reps[2] };
                        uint32_t dc3 = dctx_of2(3, runlen, prev_len, t->cfg.ndctx, variant, prev_pdb);
                        uint32_t nrc3 = runctx_of(3, 1, runlen, t->cfg.runctx_mode, variant);
                        uint32_t nc = cost + pr->dist[dc3][code] + (eb << 4) + pr->len[len_ctx][3] + token_pen + run_price[nrc3][0];
                        uint8_t pdb3 = (uint8_t)pdb_of(code);
                        dp_set2(&dpS[(q + 3) & A3_SRING_MASK], nc, 3, d3, 1, 0, nr[0], nr[1], nr[2], nr[3], 0, 3, 1, prun_b, pdb3);
                        if (l3 > 3) {
                            uint32_t ebc = eb << 4;
                            for (int ci = 2; ci < ncands && cands[ci] <= l3; ci++) {
                                uint32_t L = cands[ci];
                                uint32_t dc = variant < 2 ? cand_dc1[ci] : dctx_of2(L, runlen, prev_len, t->cfg.ndctx, variant, prev_pdb);
                                uint32_t nrc = variant < 2 ? cand_rc1[ci] : runctx_of(L, 1, runlen, t->cfg.runctx_mode, variant);
                                uint32_t dcst = variant < 2 ? cand_drow1[ci][code] : pr->dist[dc][code];
                                uint32_t nc2 = cost + dcst + ebc + lp[ci] + token_pen + run_price[nrc][0];
                                dp_set2(dp_tgt(dpS, dpL, q, L, &lmax_q), nc2, (uint16_t)L, d3, 1, 0, nr[0], nr[1], nr[2], nr[3], 0, (uint16_t)L, 1, prun_b, pdb3);
                            }
                        }
                    }
                }
            }
        }
    }
    {
        DpNode *t2 = dp_pop(dpS, dpL, n);
        rmeta[n] = (uint32_t)t2->len | ((uint32_t)t2->type << 16) | ((uint32_t)t2->ridx << 18);
        rdist[n] = t2->dist;
    }
    uint32_t nt = 0, lit_after = 0, q = n;
    int bad = 0;
    while (q > 0) {
        uint32_t meta = rmeta[q];
        uint32_t len = meta & 0xFFFFu;
        uint8_t type = (uint8_t)((meta >> 16) & 3);
        if (!len || len > q) { bad = 1; break; }
        if (type == 0) {
            lit_after++;
            q -= 1;
        } else {
            if (nt == 0 && lit_after) {
                if (nt >= cap) { bad = 1; break; }
                toks[nt].litrun = lit_after; toks[nt].mlen = 0; toks[nt].dist = 0; nt++;
                lit_after = 0;
            } else if (lit_after) {
                toks[nt - 1].litrun = lit_after;
                lit_after = 0;
            }
            if (nt >= cap) { bad = 1; break; }
            toks[nt].litrun = 0;
            toks[nt].mlen = len;
            toks[nt].dist = rdist[q];
            nt++;
            q -= len;
        }
    }
    if (!bad) {
        if (lit_after) {
            if (nt > 0) {
                toks[nt - 1].litrun = lit_after;
            } else {
                if (nt >= cap) bad = 1;
                else { toks[nt].litrun = lit_after; toks[nt].mlen = 0; toks[nt].dist = 0; nt++; }
            }
        }
        if (!bad) {
            for (uint32_t i = 0; i < nt / 2; i++) {
                Token tmp = toks[i]; toks[i] = toks[nt - 1 - i]; toks[nt - 1 - i] = tmp;
            }
        }
    }
    if (bad) nt = 0;
    free(dpS); free(dpL); free(rmeta); free(rdist);
    if (!mc) { if (use_bt) { bt_free(&bf); if (use_chain2) finder_free(&f); } else finder_free(&f); }
    return nt;
}

/* ------------------------------------------------------------------ */
/* compact header bit io + length prefix code                          */
/* ------------------------------------------------------------------ */
static const uint8_t a3_lbits[12] = {1,10,9,7,5,3,3,3,4,6,8,10};
static const uint16_t a3_lcode[12] = {0,0x3FF,0x1FE,0x7E,0x1E,4,5,6,0xE,0x3E,0xFE,0x3FE};
typedef struct { uint8_t *p; uint32_t buf; int nbits; } HBW;
static inline void hbw_put(HBW *w, uint32_t v, int n) {
    if (n <= 0) return;
    w->buf |= (v & ((n >= 32 ? 0xFFFFFFFFu : ((1u << n) - 1u)))) << w->nbits;
    w->nbits += n;
    while (w->nbits >= 8) { *w->p++ = (uint8_t)w->buf; w->buf >>= 8; w->nbits -= 8; }
}
static inline void hbw_len(HBW *w, uint8_t len) { hbw_put(w, rev_bits(a3_lcode[len], a3_lbits[len]), a3_lbits[len]); }
static inline void hbw_flush(HBW *w) { if (w->nbits) { *w->p++ = (uint8_t)w->buf; w->buf = 0; w->nbits = 0; } }
/* signed delta code for literal length tables: 0->1b, +-1->3b, +-2/3->5b, +-4..7->7b, +-8..11->9b */
static inline int a3_dbits(int d) {
    int a = d < 0 ? -d : d;
    if (a == 0) return 1;
    if (a == 1) return 3;
    if (a <= 3) return 5;
    if (a <= 7) return 7;
    return 9;
}
static inline uint32_t a3_dcode(int d) {
    int a = d < 0 ? -d : d;
    int neg = d < 0;
    if (a == 0) return 0;
    if (a == 1) return 1u | ((uint32_t)neg << 1);
    if (a <= 3) return 1u | ((uint32_t)neg << 1) | ((uint32_t)(a - 1) << 2);
    if (a <= 7) return 1u | ((uint32_t)neg << 1) | ((uint32_t)(a - 1) << 2);
    return 1u | ((uint32_t)neg << 1) | ((uint32_t)(a - 1) << 2);
}
static inline void hbw_delta(HBW *w, int d) { hbw_put(w, a3_dcode(d), a3_dbits(d)); }
typedef struct { const uint8_t *p, *end; uint64_t buf; int nbits; int err; uint64_t bitpos; } HBR;
static inline void hbr_refill(HBR *r) {
    while (r->nbits <= 32 && r->p + 4 <= r->end) {
        uint32_t v; memcpy(&v, r->p, 4);
        r->buf |= (uint64_t)v << r->nbits;
        r->p += 4; r->nbits += 32;
    }
    while (r->nbits <= 32 && r->p < r->end) { r->buf |= (uint64_t)(*r->p++) << r->nbits; r->nbits += 8; }
}
static inline uint32_t hbr_peek(HBR *r, int n) {
    if (r->nbits < n) hbr_refill(r);
    return (uint32_t)(r->buf & ((1u << n) - 1u));
}
static inline void hbr_skip(HBR *r, int n) { r->buf >>= n; r->nbits -= n; r->bitpos += (uint64_t)n; if (r->nbits < 0) r->err = 1; }
static inline uint32_t hbr_get_sym(HBR *r, const uint16_t *tab) {
    if (r->nbits < 7) hbr_refill(r);
    uint32_t le = tab[(uint32_t)(r->buf & 127u)];
    int n = (int)(le & 15);
    r->buf >>= n; r->nbits -= n; r->bitpos += (uint64_t)n;
    if (r->nbits < 0) r->err = 1;
    return le;
}
static void a3_lentab_build(uint16_t *tab) {
    memset(tab, 0, 1024 * sizeof(uint16_t));
    for (int v = 0; v < 12; v++) {
        int n = a3_lbits[v];
        uint32_t r = rev_bits(a3_lcode[v], n);
        uint32_t step = 1u << n;
        uint16_t e = (uint16_t)((v << 4) | n);
        for (uint32_t x = r; x < 1024; x += step) tab[x] = e;
    }
}
static inline uint32_t hbr_len(HBR *r, const uint16_t *tab) {
    uint32_t e = tab[hbr_peek(r, 10)];
    uint32_t n = e & 15, v = e >> 4;
    if (!n) { r->err = 1; return 0; }
    hbr_skip(r, (int)n);
    return v;
}

/* ------------------------------------------------------------------ */
/* header serialization                                                */
/* ------------------------------------------------------------------ */
static inline uint32_t raw_cmap_bytes(const A3Cfg *cfg) {
    if (cfg->raw_sel == 1 || cfg->ctx_fixed || cfg->nctx_log2 == 0) return 0;
    return (a3_raw_size(cfg->raw_sel) * cfg->nctx_log2 + 7) / 8;
}
static inline uint32_t rans_used_cnt(const uint16_t *freq, int n) {
    uint32_t u = 0;
    for (int i = 0; i < n; i++) if (freq[i]) u++;
    return u;
}
static void bm_union(const Tables *t, uint32_t nctx, uint8_t *bm) {
    memset(bm, 0, 32);
    for (uint32_t c = 0; c < nctx; c++)
        for (int i = 0; i < 256; i++)
            if (t->lit_len[c][i]) bm[i >> 3] |= (uint8_t)(1u << (i & 7));
}
__attribute__((optimize("Os"))) static void hdr_len_hist_cmd(const Tables *t, const A3Cfg *cfg, uint8_t ru, uint8_t *llen) {
    uint32_t nrunctx = a3_nrunctx(cfg);
    uint32_t nlenctx = a3_nlenctx(cfg);
    uint32_t hist[12];
    memset(hist, 0, sizeof hist);
    if (!(ru & 1))
        for (uint32_t c = 0; c < nrunctx; c++)
            for (uint32_t i = 0; i < A3_LITRUN_SYMS; i++) hist[t->litrun_len[c][i]]++;
    uint32_t nl = a3_len_syms(cfg), nd = a3_dist_syms(cfg);
    if (!(ru & 2))
        for (uint32_t c = 0; c < nlenctx; c++)
            for (uint32_t i = 0; i < nl; i++) hist[t->len_len[c][i]]++;
    if (!(ru & 4))
        for (uint32_t d = 0; d < cfg->ndctx; d++)
            for (uint32_t i = 0; i < nd; i++) hist[t->dist_len[d][i]]++;
    huff_lengths(hist, 12, 7, llen);
}
static inline size_t hdr_u32_size(uint32_t v) { return v < 0xFFFFu ? 2u : 6u; }
static inline uint8_t *hdr_put_u32(uint8_t *p, uint32_t v) {
    if (v < 0xFFFFu) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); return p + 2; }
    p[0] = 0xFF; p[1] = 0xFF;
    p[2] = (uint8_t)v; p[3] = (uint8_t)(v >> 8); p[4] = (uint8_t)(v >> 16); p[5] = (uint8_t)(v >> 24);
    return p + 6;
}
static inline int hdr_get_u32(const uint8_t **pp, const uint8_t *end, uint32_t *out) {
    const uint8_t *p = *pp;
    if ((size_t)(end - p) < 2) return -1;
    uint32_t v = (uint32_t)p[0] | ((uint32_t)p[1] << 8);
    if (v == 0xFFFFu) {
        if ((size_t)(end - p) < 6) return -1;
        v = (uint32_t)p[2] | ((uint32_t)p[3] << 8) | ((uint32_t)p[4] << 16) | ((uint32_t)p[5] << 24);
        p += 6;
    } else p += 2;
    *pp = p; *out = v; return 0;
}
__attribute__((optimize("Os"))) static size_t header_size(const Tables *t, const A3Cfg *cfg, uint32_t cmd_size, const uint32_t rans_sz[3]) {
    uint32_t nrunctx = a3_nrunctx(cfg);
    uint32_t nlenctx = a3_nlenctx(cfg);
    uint32_t nctx = 1u << cfg->nctx_log2;
    uint8_t ru = t->rans_use;
    size_t sz = 7 + (cfg->variant == 1 ? 2u : cfg->variant == 2 ? 4u : 0u) + (cmd_size >= 0xFFFFu ? 4u : 0u);
    for (int s = 0; s < 3; s++) if (ru & (1u << s)) sz += hdr_u32_size(rans_sz[s]);
    {
        uint32_t cmb = raw_cmap_bytes(cfg);
        if (t->cmap_rans || t->cmap_cond) {
            uint32_t used = 0;
            for (uint32_t c = 0; c < nctx; c++) if (t->cmap_freq[c]) used++;
            sz += 2 + (nctx + A3_RANS_BITS * used + 7) / 8 + t->cmap_rsz;
        } else sz += cmb;
    }
    if (!t->bm_all) {
        if (t->bm_range) sz += 2 + (((uint32_t)t->bm_max - t->bm_min + 1 + 7) / 8);
        else sz += 32;
    }
    uint32_t nt = t->ntables ? t->ntables : nctx;
    uint32_t nl = a3_len_syms(cfg), nd = a3_dist_syms(cfg);
    uint8_t lc_len[12];
    hdr_len_hist_cmd(t, cfg, ru, lc_len);
    size_t cbits = 0;
    if (!(ru & 1))
        for (uint32_t c = 0; c < nrunctx; c++)
            for (uint32_t i = 0; i < A3_LITRUN_SYMS; i++) cbits += lc_len[t->litrun_len[c][i]];
    if (!(ru & 2))
        for (uint32_t c = 0; c < nlenctx; c++)
            for (uint32_t i = 0; i < nl; i++) cbits += lc_len[t->len_len[c][i]];
    if (!(ru & 4))
        for (uint32_t d = 0; d < cfg->ndctx; d++)
            for (uint32_t i = 0; i < nd; i++) cbits += lc_len[t->dist_len[d][i]];
    sz += 5 + (cbits + 7) / 8;
    if (!t->lit_adapt) {
    if (t->litlen_sparse) {
        uint32_t M = 0;
        for (int i = 0; i < 256; i++) if (t->bm_bits[i >> 3] & (1u << (i & 7))) M++;
        uint32_t bitsM = 0;
        while ((1u << bitsM) < M + 1u) bitsM++;
        size_t vbits = 0;
        for (uint32_t k = 0; k < nt; k++) {
            uint32_t c = t->lit_tabrep[k];
            for (int i = 0; i < 256; i++)
                if (t->bm_bits[i >> 3] & (1u << (i & 7))) {
                    uint32_t v = t->lit_len[c][i];
                    if (v) vbits += t->litlen_len[v];
                }
        }
        sz += 5 + (nt * bitsM + 7) / 8 + 2 + t->litlen_srsz + (vbits + 7) / 8;
    } else if (t->litlen_rans) {
        uint32_t used = 0;
        for (int v = 0; v < 12; v++) if (t->litlen_freq[v]) used++;
        sz += (12 + 10 * used + 7) / 8 + 2 + t->litlen_rsz;
    } else if (t->litlen_delta) {
        sz += 9 + t->litlen_dbytes;
    } else {
        size_t lbits = 0;
        for (uint32_t k = 0; k < nt; k++) {
            uint32_t c = t->lit_tabrep[k];
            for (int i = 0; i < 256; i++)
                if (t->bm_bits[i >> 3] & (1u << (i & 7))) lbits += t->litlen_len[t->lit_len[c][i]];
        }
        sz += 5 + (lbits + 7) / 8;
    }
    }
    size_t rbits = 0;
    if (ru & 1)
        for (uint32_t c = 0; c < nrunctx; c++) rbits += A3_LITRUN_SYMS + 10u * rans_used_cnt(t->run_freq[c], A3_LITRUN_SYMS);
    if (ru & 2)
        for (uint32_t c = 0; c < nlenctx; c++) rbits += nl + 10u * rans_used_cnt(t->len_freq[c], (int)nl);
    if (ru & 4)
        for (uint32_t d = 0; d < cfg->ndctx; d++) rbits += nd + 10u * rans_used_cnt(t->dist_freq[d], (int)nd);
    sz += (rbits + 7) / 8;
    if (nt < nctx && !t->lit_adapt) sz += (nctx * (cfg->variant == 2 ? 8u : 4u) + 7) / 8;
    return sz;
}
static size_t write_header(uint8_t *dst, size_t cap, const Tables *t, const A3Cfg *cfg,
                           uint32_t cmd_size, const uint32_t rans_sz[3]) {
    uint32_t nctx = 1u << cfg->nctx_log2;
    uint32_t nrunctx = a3_nrunctx(cfg);
    uint32_t nlenctx = a3_nlenctx(cfg);
    uint8_t ru = t->rans_use;
    uint32_t nt = t->ntables ? t->ntables : nctx;
    uint32_t nl = a3_len_syms(cfg), nd = a3_dist_syms(cfg);
    size_t need = header_size(t, cfg, cmd_size, rans_sz);
    if (cap < need) return 0;
    if (cfg->variant == 2) {
        dst[0] = (uint8_t)(2u | ((uint32_t)cfg->nctx_log2 << 2));
        dst[1] = (uint8_t)((cfg->ctx_fixed & 1) | ((cfg->fine & 3) << 1) |
                           ((cfg->lit_bits_sel & 3) << 3) | ((cfg->lenctx_mode & 7) << 5));
        dst[2] = (uint8_t)cfg->raw_sel;
        dst[3] = (uint8_t)(cmd_size >= 0xFFFFu ? 0xFFu : cmd_size);
        dst[4] = (uint8_t)(cmd_size >= 0xFFFFu ? 0xFFu : (cmd_size >> 8));
        dst[5] = ru;
        dst[6] = (uint8_t)((t->bm_all ? 1u : 0u) | (t->lit_adapt ? 64u : ((t->litlen_rans ? 2u : 0u) | (t->litlen_delta ? 8u : 0u) | (t->litlen_sparse ? 128u : 0u))) | (t->cmap_rans ? 4u : 0u) | (t->bm_range ? 16u : 0u) | (t->cmap_cond ? 32u : 0u));
    } else {
        dst[0] = (uint8_t)((cfg->variant ? 1u : 3u) | ((uint32_t)cfg->nctx_log2 << 2) | ((uint32_t)(cfg->ndctx - 1) << 5));
        dst[1] = (uint8_t)((cfg->ctx_fixed & 1) | ((cfg->fine & 1) << 1) |
                           ((cfg->lit_bits_sel & 3) << 2) | ((cfg->lenctx_mode & 3) << 4) |
                           ((cfg->runctx_mode & 3) << 6));
        dst[2] = (uint8_t)((cfg->raw_sel & 15u) | ((nt - 1u) << 4));
        if (cfg->variant) dst[2] = (uint8_t)(cfg->raw_sel & 15u);
        dst[3] = (uint8_t)(cmd_size >= 0xFFFFu ? 0xFFu : cmd_size);
        dst[4] = (uint8_t)(cmd_size >= 0xFFFFu ? 0xFFu : (cmd_size >> 8));
        dst[5] = ru;
        dst[6] = (uint8_t)((t->bm_all ? 1u : 0u) | (t->litlen_rans ? 2u : 0u) | (t->cmap_rans ? 4u : 0u) | (t->litlen_delta ? 8u : 0u) | (t->bm_range ? 16u : 0u) | (((cfg->fine >> 1) & 1u) << 5) | (((cfg->raw_sel >> 4) & 1u) << 6) | (t->litlen_sparse ? 128u : 0u));
    }
    uint8_t *p = dst + 7;
    if (cfg->variant == 1) { *p++ = (uint8_t)cfg->raw_sel; *p++ = (uint8_t)nt; }
    else if (cfg->variant == 2) {
        *p++ = (uint8_t)cfg->ndctx;
        *p++ = (uint8_t)(nt - 1);
        *p++ = (uint8_t)(cfg->runctx_mode & 7);
        *p++ = 0;
    }
    if (cmd_size >= 0xFFFFu) {
        p[0] = (uint8_t)cmd_size; p[1] = (uint8_t)(cmd_size >> 8);
        p[2] = (uint8_t)(cmd_size >> 16); p[3] = (uint8_t)(cmd_size >> 24);
        p += 4;
    }
    for (int s = 0; s < 3; s++) {
        if (!(ru & (1u << s))) continue;
        p = hdr_put_u32(p, rans_sz[s]);
    }
    uint32_t cmb = raw_cmap_bytes(cfg);
    if (cmb) {
        uint32_t raw_size = a3_raw_size(cfg->raw_sel);
        if (t->cmap_rans || t->cmap_cond) {
            HBW w = { p, 0, 0 };
            for (uint32_t c = 0; c < nctx; c++) hbw_put(&w, t->cmap_freq[c] ? 1u : 0u, 1);
            for (uint32_t c = 0; c < nctx; c++)
                if (t->cmap_freq[c]) hbw_put(&w, t->cmap_freq[c] == A3_RANS_M ? 0u : t->cmap_freq[c], A3_RANS_BITS);
            hbw_flush(&w);
            p = w.p;
            p[0] = (uint8_t)t->cmap_rsz; p[1] = (uint8_t)(t->cmap_rsz >> 8);
            p += 2;
            uint16_t cst[A3_MAX_NCTX];
            rans_starts(t->cmap_freq, (int)nctx, cst);
            R3Enc e;
            r3_enc_init(&e, p + t->cmap_rsz);
            uint32_t pv = 0;
            uint8_t *dv = (uint8_t *)malloc(raw_size);
            if (!dv) return 0;
            for (uint32_t r = 0; r < raw_size; r++) {
                uint32_t v = t->cmap[r];
                if (v >= nctx) v = nctx - 1;
                uint32_t base = pv;
                if (t->cmap_cond) {
                    uint32_t pp = a3_cmap_parent(cfg->raw_sel, r);
                    base = pp != r ? t->cmap[pp] : 0;
                }
                dv[r] = (uint8_t)((v - base + nctx) % nctx);
                pv = v;
            }
            for (int r = (int)raw_size - 1; r >= 0; r--) {
                uint32_t v = dv[r];
                r3_enc_put(&e, cst[v], t->cmap_freq[v]);
            }
            free(dv);
            if (r3_enc_done(&e) != p) return 0;
            p += t->cmap_rsz;
        } else {
            HBW w = { p, 0, 0 };
            for (uint32_t r = 0; r < raw_size; r++) hbw_put(&w, t->cmap[r], cfg->nctx_log2);
            hbw_flush(&w);
            p += cmb;
        }
    }
    if (!t->bm_all) {
        if (t->bm_range) {
            p[0] = t->bm_min; p[1] = t->bm_max; p += 2;
            uint32_t span = (uint32_t)t->bm_max - t->bm_min + 1;
            uint32_t rb = (span + 7) / 8;
            memset(p, 0, rb);
            for (uint32_t k = 0; k < span; k++) {
                uint32_t i = t->bm_min + k;
                if (t->bm_bits[i >> 3] & (1u << (i & 7))) p[k >> 3] |= (uint8_t)(1u << (k & 7));
            }
            p += rb;
        } else {
            memcpy(p, t->bm_bits, 32);
            p += 32;
        }
    }
    uint8_t lc_len[12];
    hdr_len_hist_cmd(t, cfg, ru, lc_len);
    uint16_t lc_code[12];
    huff_codes(lc_len, 12, lc_code);
    {
        HBW w = { p, 0, 0 };
        for (int v = 0; v < 12; v++) hbw_put(&w, lc_len[v], 3);
        hbw_flush(&w);
        p = w.p;
    }
    {
        HBW w = { p, 0, 0 };
        if (!(ru & 1))
            for (uint32_t c = 0; c < nrunctx; c++)
                for (uint32_t i = 0; i < A3_LITRUN_SYMS; i++) hbw_put(&w, lc_code[t->litrun_len[c][i]], lc_len[t->litrun_len[c][i]]);
        if (!(ru & 2))
            for (uint32_t c = 0; c < nlenctx; c++)
                for (uint32_t i = 0; i < nl; i++) hbw_put(&w, lc_code[t->len_len[c][i]], lc_len[t->len_len[c][i]]);
        if (!(ru & 4))
            for (uint32_t d = 0; d < cfg->ndctx; d++)
                for (uint32_t i = 0; i < nd; i++) hbw_put(&w, lc_code[t->dist_len[d][i]], lc_len[t->dist_len[d][i]]);
        hbw_flush(&w);
        p = w.p;
    }
    if (!t->lit_adapt) {
    if (t->litlen_sparse) {
        HBW w = { p, 0, 0 };
        for (int v = 0; v < 12; v++) hbw_put(&w, t->litlen_len[v], 3);
        hbw_flush(&w);
        p = w.p;
        uint32_t M = 0;
        for (int i = 0; i < 256; i++) if (t->bm_bits[i >> 3] & (1u << (i & 7))) M++;
        uint32_t bitsM = 0;
        while ((1u << bitsM) < M + 1u) bitsM++;
        HBW wc = { p, 0, 0 };
        for (uint32_t k = 0; k < nt; k++) hbw_put(&wc, t->litlen_snz[k], (int)bitsM);
        hbw_flush(&wc);
        p = wc.p;
        p[0] = (uint8_t)t->litlen_srsz; p[1] = (uint8_t)(t->litlen_srsz >> 8);
        p += 2;
        memcpy(p, t->litlen_sbits, t->litlen_srsz);
        p += t->litlen_srsz;
        uint16_t sv_code[12];
        huff_codes(t->litlen_len, 12, sv_code);
        HBW wv = { p, 0, 0 };
        for (uint32_t k = 0; k < nt; k++) {
            uint32_t c = t->lit_tabrep[k];
            for (int i = 0; i < 256; i++)
                if (t->bm_bits[i >> 3] & (1u << (i & 7))) {
                    uint32_t v = t->lit_len[c][i];
                    if (v) hbw_put(&wv, sv_code[v], t->litlen_len[v]);
                }
        }
        hbw_flush(&wv);
        p = wv.p;
    } else if (t->litlen_rans) {
        HBW w = { p, 0, 0 };
        for (int v = 0; v < 12; v++) hbw_put(&w, t->litlen_freq[v] ? 1u : 0u, 1);
        for (int v = 0; v < 12; v++) if (t->litlen_freq[v]) hbw_put(&w, t->litlen_freq[v] == A3_RANS_M ? 0u : t->litlen_freq[v], 10);
        hbw_flush(&w);
        p = w.p;
        p[0] = (uint8_t)t->litlen_rsz;
        p[1] = (uint8_t)(t->litlen_rsz >> 8);
        p += 2;
        uint16_t lst[12];
        rans_starts(t->litlen_freq, 12, lst);
        R3Enc e;
        r3_enc_init(&e, p + t->litlen_rsz);
        for (int k = (int)nt - 1; k >= 0; k--) {
            uint32_t c = t->lit_tabrep[k];
            for (int i = 255; i >= 0; i--)
                if (t->bm_bits[i >> 3] & (1u << (i & 7))) {
                    uint32_t v = t->lit_len[c][i];
                    r3_enc_put(&e, lst[v], t->litlen_freq[v]);
                }
        }
        if (r3_enc_done(&e) != p) return 0;
        p += t->litlen_rsz;
    } else if (t->litlen_delta) {
        uint16_t dcode[23];
        huff_codes(t->litlen_dlen, 23, dcode);
        {
            HBW w = { p, 0, 0 };
            for (int v = 0; v < 23; v++) hbw_put(&w, t->litlen_dlen[v], 3);
            hbw_flush(&w);
            p = w.p;
        }
        {
            HBW w = { p, 0, 0 };
            for (uint32_t k = 0; k < nt; k++) {
                uint32_t c = t->lit_tabrep[k];
                int prev = 0;
                for (int i = 0; i < 256; i++)
                    if (t->bm_bits[i >> 3] & (1u << (i & 7))) {
                        int v = t->lit_len[c][i];
                        int d = v - prev + 11;
                        if (d < 0) d = 0;
                        if (d > 22) d = 22;
                        hbw_put(&w, dcode[d], t->litlen_dlen[d]);
                        prev = v;
                    }
            }
            hbw_flush(&w);
            p = w.p;
        }
    } else {
        uint16_t lt_code[12];
        huff_codes(t->litlen_len, 12, lt_code);
        {
            HBW w = { p, 0, 0 };
            for (int v = 0; v < 12; v++) hbw_put(&w, t->litlen_len[v], 3);
            hbw_flush(&w);
            p = w.p;
        }
        {
            HBW w = { p, 0, 0 };
            for (uint32_t k = 0; k < nt; k++) {
                uint32_t c = t->lit_tabrep[k];
                for (int i = 0; i < 256; i++)
                    if (t->bm_bits[i >> 3] & (1u << (i & 7))) {
                        uint32_t v = t->lit_len[c][i];
                        hbw_put(&w, lt_code[v], t->litlen_len[v]);
                    }
            }
            hbw_flush(&w);
            p = w.p;
        }
    }
    }
    {
        HBW w = { p, 0, 0 };
        if (ru & 1)
            for (uint32_t c = 0; c < nrunctx; c++)
                for (uint32_t i = 0; i < A3_LITRUN_SYMS; i++) hbw_put(&w, t->run_freq[c][i] ? 1u : 0u, 1);
        if (ru & 1)
            for (uint32_t c = 0; c < nrunctx; c++)
                for (uint32_t i = 0; i < A3_LITRUN_SYMS; i++)
                    if (t->run_freq[c][i]) hbw_put(&w, t->run_freq[c][i] == A3_RANS_M ? 0u : t->run_freq[c][i], 10);
        if (ru & 2)
            for (uint32_t c = 0; c < nlenctx; c++)
                for (uint32_t i = 0; i < nl; i++) hbw_put(&w, t->len_freq[c][i] ? 1u : 0u, 1);
        if (ru & 2)
            for (uint32_t c = 0; c < nlenctx; c++)
                for (uint32_t i = 0; i < nl; i++)
                    if (t->len_freq[c][i]) hbw_put(&w, t->len_freq[c][i] == A3_RANS_M ? 0u : t->len_freq[c][i], 10);
        if (ru & 4)
            for (uint32_t d = 0; d < cfg->ndctx; d++)
                for (uint32_t i = 0; i < nd; i++) hbw_put(&w, t->dist_freq[d][i] ? 1u : 0u, 1);
        if (ru & 4)
            for (uint32_t d = 0; d < cfg->ndctx; d++)
                for (uint32_t i = 0; i < nd; i++)
                    if (t->dist_freq[d][i]) hbw_put(&w, t->dist_freq[d][i] == A3_RANS_M ? 0u : t->dist_freq[d][i], 10);
        hbw_flush(&w);
        p = w.p;
    }
    if (nt < nctx && !t->lit_adapt) {
        HBW wm = { p, 0, 0 };
        for (uint32_t c = 0; c < nctx; c++) hbw_put(&wm, t->lit_tabmap[c], cfg->variant == 2 ? 8 : 4);
        hbw_flush(&wm);
        p = wm.p;
    }
    return (size_t)(p - dst);
}

__attribute__((optimize("Os"))) static size_t encode_block(Tables *t, const Token *toks, uint32_t nt,
                           const uint8_t *src, uint32_t n, uint8_t *dst, size_t cap,
                           uint8_t *cmdbuf, uint8_t *litbuf, size_t bufsz, uint32_t pos_base) {
    (void)n;
    BW lit;
    bw_init(&lit, litbuf, litbuf + bufsz);
    const A3Cfg *cfg = &t->cfg;
    int adapt = t->lit_adapt != 0;
    uint16_t *aprob = NULL;
    A3RCEnc arc;
    if (adapt) {
        aprob = (uint16_t *)malloc((size_t)t->nctx * 768 * sizeof(uint16_t));
        if (!aprob) return 0;
        for (size_t ai = 0; ai < (size_t)t->nctx * 768; ai++) aprob[ai] = 1024;
        a3rc_enc_init(&arc, litbuf, litbuf + bufsz);
    }
    uint64_t *meta = (uint64_t *)malloc(((size_t)nt + 1) * sizeof(uint64_t));
    if (!meta) { free(aprob); return 0; }
    uint32_t pos = pos_base, reps[4] = { 0, 0, 0, 0 };
    uint32_t prev_len = 0, prev_type = 0, lastd = 0, prev_runlen = 0, prev_pdb = 0;
    uint64_t huff_bits[3] = { 0, 0, 0 };
    uint32_t sym_count[3] = { 0, 0, 0 };
    for (uint32_t i = 0; i < nt; i++) {
        uint32_t run = toks[i].litrun;
        uint32_t sym = litrun_sym(run);
        uint32_t rc = runctx_of(prev_len, prev_type, prev_runlen, cfg->runctx_mode, cfg->variant);
        uint64_t m = (uint64_t)(sym & 31u) | ((uint64_t)(rc & 31u) << 5);
        huff_bits[0] += t->litrun_len[rc][sym];
        sym_count[0]++;
        for (uint32_t j = 0; j < run; j++) {
            uint32_t s = src[pos];
            if (adapt) {
                uint32_t prev = pos ? src[pos - 1] : 0;
                int matched = lastd && pos >= lastd;
                uint32_t mb = matched ? src[pos - lastd] : 0;
                uint32_t raw = prev | ((mb >> 4) << 8);
                uint32_t c = t->cmap[raw];
                if (c >= t->nctx) c = t->nctx - 1;
                uint16_t *pr = aprob + (size_t)c * 768;
                uint32_t sym = 1;
                if (matched) {
                    for (int b = 7; b >= 0; b--) {
                        uint32_t bit = (s >> b) & 1u;
                        uint32_t idx = sym + (((mb >> b) & 1u) ? 0x200u : 0x100u);
                        a3rc_enc_bit(&arc, &pr[idx], bit);
                        sym = (sym << 1) | bit;
                    }
                } else {
                    for (int b = 7; b >= 0; b--) {
                        uint32_t bit = (s >> b) & 1u;
                        a3rc_enc_bit(&arc, &pr[sym], bit);
                        sym = (sym << 1) | bit;
                    }
                }
            } else {
                uint32_t ctx = lit_ctx_at(t, src, pos, lastd);
                bw_put(&lit, t->lit_code[ctx][s], t->lit_len[ctx][s]);
            }
            pos++;
        }
        uint32_t len = toks[i].mlen;
        if (len) {
            uint32_t e, eb;
            uint32_t lc = len_code(len, (int)(cfg->fine & 1), &e, &eb);
            uint32_t lctx = lenctx_of(prev_len, prev_type, run, prev_runlen, cfg->lenctx_mode, cfg->variant);
            uint32_t d = toks[i].dist;
            int r = rep_find(reps, d);
            uint32_t dc = dctx_of2(len, run, prev_len, cfg->ndctx, cfg->variant, prev_pdb);
            uint32_t dsym;
            if (r >= 0) { dsym = (uint32_t)r; rep_move(reps, r); prev_type = 2; }
            else { uint32_t e2, eb2; dsym = dist_code(d, (int)(cfg->fine & 1), &e2, &eb2); rep_shift(reps, d); prev_type = 1; }
            prev_pdb = pdb_of(dsym);
            m |= ((uint64_t)(lc & 63u) << 10) | ((uint64_t)(lctx & 63u) << 16) | ((uint64_t)(dsym & 127u) << 22) |
                 ((uint64_t)(dc & 127u) << 29) | ((uint64_t)1u << 36);
            huff_bits[1] += t->len_len[lctx][lc];
            huff_bits[2] += t->dist_len[dc][dsym];
            sym_count[1]++; sym_count[2]++;
            lastd = reps[0];
            prev_len = len;
            prev_runlen = run;
            pos += len;
        }
        meta[i] = m;
    }
    size_t ls;
    if (adapt) {
        a3rc_enc_flush(&arc);
        if (arc.err) { free(aprob); free(meta); return 0; }
        ls = (size_t)(arc.p - litbuf);
        free(aprob);
    } else {
        bw_flush(&lit);
        if (lit.err) { free(meta); return 0; }
        ls = (size_t)(lit.p - litbuf);
    }

    t->rans_use = 0;
    size_t rcap = (size_t)nt * 2 + 64;
    uint8_t *rbuf[3] = { NULL, NULL, NULL };
    uint8_t *rptr[3] = { NULL, NULL, NULL };
    uint32_t rsz[3] = { 0, 0, 0 };
    if (nt && sym_count[0]) {
        uint16_t run_st[A3_MAX_RUNCTX][A3_LITRUN_SYMS];
        uint16_t len_st[A3_MAX_LENCTX][A3_LEN_SYMS];
        uint16_t dist_st[A3_MAX_DCTX][A3_DIST_SYMS];
        for (uint32_t c = 0; c < t->nrunctx; c++) rans_starts(t->run_freq[c], A3_LITRUN_SYMS, run_st[c]);
        uint32_t nl = a3_len_syms(cfg), nd = a3_dist_syms(cfg);
        for (uint32_t c = 0; c < t->nlenctx; c++) rans_starts(t->len_freq[c], (int)nl, len_st[c]);
        for (uint32_t d = 0; d < cfg->ndctx; d++) rans_starts(t->dist_freq[d], (int)nd, dist_st[d]);
        int ok = 1;
        for (int s = 0; s < 3; s++) {
            rbuf[s] = (uint8_t *)malloc(rcap);
            if (!rbuf[s]) { ok = 0; break; }
        }
        if (ok) {
            for (int s = 0; s < 3; s++) {
                R3Enc e;
                r3_enc_init(&e, rbuf[s] + rcap);
                if (s == 0) {
                    for (int i = (int)nt - 1; i >= 0; i--) {
                        uint64_t m = meta[i];
                        uint32_t sym = (uint32_t)(m & 31u), rc = (uint32_t)((m >> 5) & 31u);
                        r3_enc_put(&e, run_st[rc][sym], t->run_freq[rc][sym]);
                    }
                } else if (s == 1) {
                    for (int i = (int)nt - 1; i >= 0; i--) {
                        uint64_t m = meta[i];
                        if (!((m >> 36) & 1u)) continue;
                        uint32_t sym = (uint32_t)((m >> 10) & 63u), c = (uint32_t)((m >> 16) & 63u);
                        r3_enc_put(&e, len_st[c][sym], t->len_freq[c][sym]);
                    }
                } else {
                    for (int i = (int)nt - 1; i >= 0; i--) {
                        uint64_t m = meta[i];
                        if (!((m >> 36) & 1u)) continue;
                        uint32_t sym = (uint32_t)((m >> 22) & 127u), c = (uint32_t)((m >> 29) & 127u);
                        r3_enc_put(&e, dist_st[c][sym], t->dist_freq[c][sym]);
                    }
                }
                rptr[s] = r3_enc_done(&e);
                rsz[s] = (uint32_t)((rbuf[s] + rcap) - rptr[s]);
            }
            uint8_t ru = 0;
            for (int s = 0; s < 3; s++) {
                if (!sym_count[s]) continue;
                size_t huff_b = (size_t)((huff_bits[s] + 7) / 8);
                size_t huff_tb_bits = 0, rans_tb_bits = 0;
                if (s == 0) {
                    for (uint32_t c = 0; c < t->nrunctx; c++) {
                        for (uint32_t i = 0; i < A3_LITRUN_SYMS; i++) huff_tb_bits += a3_lbits[t->litrun_len[c][i]];
                        rans_tb_bits += A3_LITRUN_SYMS + 10u * rans_used_cnt(t->run_freq[c], A3_LITRUN_SYMS);
                    }
                } else if (s == 1) {
                    for (uint32_t c = 0; c < t->nlenctx; c++) {
                        for (uint32_t i = 0; i < nl; i++) huff_tb_bits += a3_lbits[t->len_len[c][i]];
                        rans_tb_bits += nl + 10u * rans_used_cnt(t->len_freq[c], (int)nl);
                    }
                } else {
                    for (uint32_t d = 0; d < cfg->ndctx; d++) {
                        for (uint32_t i = 0; i < nd; i++) huff_tb_bits += a3_lbits[t->dist_len[d][i]];
                        rans_tb_bits += nd + 10u * rans_used_cnt(t->dist_freq[d], (int)nd);
                    }
                }
                size_t huff_tb_b = (huff_tb_bits + 7) / 8;
                size_t rans_tb_b = (rans_tb_bits + 7) / 8;
                if ((size_t)rsz[s] + rans_tb_b + 3 < huff_b + huff_tb_b) ru |= (uint8_t)(1u << s);
            }
            if (g_fast || getenv("A3_NORANS")) ru = 0;
            if (cfg->variant == 2 && n > (32u << 20)) ru = 0;
            t->rans_use = ru;
        }
    }
    {
        uint8_t ru = t->rans_use;
        BW cmd;
        bw_init(&cmd, cmdbuf, cmdbuf + bufsz);
        for (uint32_t i = 0; i < nt; i++) {
            uint64_t m = meta[i];
            uint32_t run = toks[i].litrun;
            uint32_t sym = (uint32_t)(m & 31u), rc = (uint32_t)((m >> 5) & 31u);
            if (!(ru & 1)) bw_put(&cmd, t->litrun_code[rc][sym], t->litrun_len[rc][sym]);
            if (sym == 15) bw_put(&cmd, run - 15, 8);
            else if (sym == 16) bw_put(&cmd, run - 271, 16);
            else if (sym == 17) bw_put(&cmd, run - 65807, 24);
            if ((m >> 36) & 1u) {
                uint32_t len = toks[i].mlen;
                uint32_t e, eb;
                uint32_t lc = len_code(len, (int)(cfg->fine & 1), &e, &eb);
                uint32_t lctx = (uint32_t)((m >> 16) & 63u);
                uint32_t dsym = (uint32_t)((m >> 22) & 127u);
                uint32_t dc = (uint32_t)((m >> 29) & 127u);
                if (!(ru & 2)) bw_put(&cmd, t->len_code[lctx][lc], t->len_len[lctx][lc]);
                if (eb) bw_put(&cmd, e, eb);
                uint32_t e2 = 0, eb2 = 0;
                if (dsym >= 7) dist_code(toks[i].dist, (int)(cfg->fine & 1), &e2, &eb2);
                if (!(ru & 4)) bw_put(&cmd, t->dist_code[dc][dsym], t->dist_len[dc][dsym]);
                if (eb2) bw_put(&cmd, e2, eb2);
            }
        }
        bw_flush(&cmd);
        if (cmd.err) {
            for (int s = 0; s < 3; s++) free(rbuf[s]);
            free(meta);
            return 0;
        }
        size_t cs = (size_t)(cmd.p - cmdbuf);
        size_t payload = cs;
        for (int s = 0; s < 3; s++) if (ru & (1u << s)) payload += rsz[s];
        size_t hs = write_header(dst, cap, t, cfg, (uint32_t)payload, rsz);
        size_t total = 0;
        if (hs && hs + payload + ls <= cap) {
            uint8_t *p = dst + hs;
            for (int s = 0; s < 3; s++) {
                if (!(ru & (1u << s))) continue;
                memcpy(p, rptr[s], rsz[s]);
                p += rsz[s];
            }
            memcpy(p, cmdbuf, cs); p += cs;
            memcpy(p, litbuf, ls);
            total = (size_t)(p + ls - dst);
        }
        for (int s = 0; s < 3; s++) free(rbuf[s]);
        free(meta);
        return total;
    }
}

__attribute__((optimize("Os"))) static size_t estimate_block_size(const Stats *st, const Tables *t, const A3Cfg *cfg) {
    uint32_t nctx = 1u << cfg->nctx_log2;
    uint32_t raw_size = a3_raw_size(cfg->raw_sel);
    uint32_t raw_bits = a3_raw_bits(cfg->raw_sel);
    uint64_t lit_bits = 0;
    if (st->nz) {
        const A3LitNz *nz = st->nz;
        for (uint32_t r = 0; r < raw_size; r++) {
            uint32_t c;
            if (cfg->raw_sel == 1) c = r >> (4 - cfg->nctx_log2);
            else if (cfg->ctx_fixed) c = r >> (raw_bits - cfg->nctx_log2);
            else c = t->cmap[r];
            if (c >= nctx) c = nctx - 1;
            for (uint32_t j = nz->nz_off[r]; j < nz->nz_off[r + 1]; j++)
                lit_bits += (uint64_t)nz->nz_cnt[j] * t->lit_len[c][nz->nz_sym[j]];
        }
    } else {
        for (uint32_t r = 0; r < raw_size; r++) {
            uint32_t c;
            if (cfg->raw_sel == 1) c = r >> (4 - cfg->nctx_log2);
            else if (cfg->ctx_fixed) c = r >> (raw_bits - cfg->nctx_log2);
            else c = t->cmap[r];
            if (c >= nctx) c = nctx - 1;
            for (int sym = 0; sym < 256; sym++) {
                uint32_t f = st->lit_raw[r * 256 + sym];
                if (f) lit_bits += (uint64_t)f * t->lit_len[c][sym];
            }
        }
    }
    size_t ls = (size_t)((lit_bits + 7) / 8);
    uint64_t hb[3] = { 0, 0, 0 };
    double ent[3] = { 0, 0, 0 };
    uint64_t cnt[3] = { 0, 0, 0 };
    for (uint32_t c = 0; c < t->nrunctx; c++) {
        uint64_t cc = 0; double ce = 0;
        for (uint32_t i = 0; i < A3_LITRUN_SYMS; i++) {
            uint32_t f = st->litrun[c][i];
            if (!f) continue;
            hb[0] += (uint64_t)f * t->litrun_len[c][i];
            cc += f; ce += (double)f * log2((double)f);
        }
        cnt[0] += cc;
        if (cc) ent[0] += (double)cc * log2((double)cc) - ce;
    }
    uint32_t nl = a3_len_syms(cfg), nd = a3_dist_syms(cfg);
    for (uint32_t c = 0; c < t->nlenctx; c++) {
        uint64_t cc = 0; double ce = 0;
        for (uint32_t i = 0; i < nl; i++) {
            uint32_t f = st->len[c][i];
            if (!f) continue;
            hb[1] += (uint64_t)f * t->len_len[c][i];
            cc += f; ce += (double)f * log2((double)f);
        }
        cnt[1] += cc;
        if (cc) ent[1] += (double)cc * log2((double)cc) - ce;
    }
    for (uint32_t c = 0; c < cfg->ndctx; c++) {
        uint64_t cc = 0; double ce = 0;
        for (uint32_t i = 0; i < nd; i++) {
            uint32_t f = st->dist[c][i];
            if (!f) continue;
            hb[2] += (uint64_t)f * t->dist_len[c][i];
            cc += f; ce += (double)f * log2((double)f);
        }
        cnt[2] += cc;
        if (cc) ent[2] += (double)cc * log2((double)cc) - ce;
    }
    size_t rsz[3] = { 0, 0, 0 };
    for (int k = 0; k < 3; k++) {
        if (!cnt[k]) continue;
        double bits = ent[k];
        rsz[k] = (size_t)(bits / 8.0) + 6;
    }
    uint8_t ru = 0;
    for (int k = 0; k < 3; k++) {
        if (!cnt[k]) continue;
        size_t hb2 = (size_t)((hb[k] + 7) / 8);
        size_t htb = 0, rtb = 0;
        if (k == 0) {
            for (uint32_t c = 0; c < t->nrunctx; c++) {
                for (uint32_t i = 0; i < A3_LITRUN_SYMS; i++) htb += a3_lbits[t->litrun_len[c][i]];
                rtb += A3_LITRUN_SYMS + 10u * rans_used_cnt(t->run_freq[c], A3_LITRUN_SYMS);
            }
        } else if (k == 1) {
            for (uint32_t c = 0; c < t->nlenctx; c++) {
                for (uint32_t i = 0; i < nl; i++) htb += a3_lbits[t->len_len[c][i]];
                rtb += nl + 10u * rans_used_cnt(t->len_freq[c], (int)nl);
            }
        } else {
            for (uint32_t d = 0; d < cfg->ndctx; d++) {
                for (uint32_t i = 0; i < nd; i++) htb += a3_lbits[t->dist_len[d][i]];
                rtb += nd + 10u * rans_used_cnt(t->dist_freq[d], (int)nd);
            }
        }
        htb = (htb + 7) / 8; rtb = (rtb + 7) / 8;
        if (rsz[k] + rtb + 3 < hb2 + htb) ru |= (uint8_t)(1u << k);
    }
    if (g_fast || getenv("A3_NORANS")) ru = 0;
    Tables *tw = (Tables *)t;
    tw->rans_use = ru;
    uint64_t cs_bits = st->ex_run + st->ex_len + st->ex_dist;
    for (int k = 0; k < 3; k++) if (!(ru & (1u << k))) cs_bits += hb[k];
    size_t cs = (size_t)((cs_bits + 7) / 8);
    size_t payload = cs;
    for (int k = 0; k < 3; k++) if (ru & (1u << k)) payload += rsz[k];
    uint32_t rsz32[3] = { (uint32_t)rsz[0], (uint32_t)rsz[1], (uint32_t)rsz[2] };
    size_t hs = header_size(t, cfg, (uint32_t)payload, rsz32);
    return hs + payload + ls;
}

/* parse configuration */
typedef struct {
    uint32_t depth, nice, hashbits, maxlen, iters, token_pen;
    int use_bt;
} A3Parse;

static const A3Cfg a3_base_cfg = { 4, 4, 0, 0, 0, 2, 2, 2 };

static int cfg_valid(const A3Cfg *c, uint32_t n) {
    (void)n;
    if (c->nctx_log2 > (c->variant == 2 ? 8u : (c->variant ? 6u : 4u))) return 0;
    if (!c->shared_bm) return 0;
    if (c->fine > 3) return 0;
    if (c->ndctx < 1 || c->ndctx > (c->variant == 2 ? 128u : 8u)) return 0;
    if (c->raw_sel > (c->variant == 2 ? 59u : 31u)) return 0;
    if (c->ntables > (1u << c->nctx_log2)) return 0;
    if (c->lit_bits_sel > 3) return 0;
    if (c->variant == 2) { if (c->lenctx_mode > 5 || c->runctx_mode > 4) return 0; }
    else if (c->lenctx_mode > 2 || c->runctx_mode > 2) return 0;
    if (c->raw_sel == 1) {
        if (c->nctx_log2 > 4) return 0;
        if (!c->ctx_fixed) return 0;
    }
    uint32_t rb = a3_raw_bits(c->raw_sel);
    if (c->nctx_log2 > rb) return 0;
    if (c->ctx_fixed && c->raw_sel == 1 && c->nctx_log2 > 4) return 0;
    return 1;
}

__attribute__((optimize("Os"))) static size_t compress_block(const uint8_t *src, uint32_t n, uint8_t *dst, size_t cap, size_t limit,
                             const A3Parse *ps, int variant) {
    uint32_t cap_tok = n / 2 + 16;
    Token *toksA = (Token *)malloc((size_t)cap_tok * sizeof(Token));
    Token *toksB = (Token *)malloc((size_t)cap_tok * sizeof(Token));
    Token *toksBest = NULL;
    Token *toksAlt = NULL;
    Stats *st = (Stats *)malloc(sizeof(Stats));
    if (st) { st->nz = NULL; st->lit_raw = (uint32_t *)malloc((size_t)(variant == 2 ? 65536 : 256) * 256 * sizeof(uint32_t)); if (!st->lit_raw) { free(st); st = NULL; } }
    Tables *tabs = (Tables *)malloc(sizeof(Tables));
    Prices *pr = (Prices *)malloc(sizeof(Prices));
    size_t bufsz = (size_t)n * 3 / 2 + 65536;
    uint8_t *cmdbuf = (uint8_t *)malloc(bufsz);
    uint8_t *litbuf = (uint8_t *)malloc(bufsz);
    uint8_t *encbuf = (uint8_t *)malloc(bufsz);
    size_t best = 0;
    Token *toksG = NULL;
    MatchStore ms;
    MatchStore *mc = NULL;
    if (!toksA || !toksB || !st || !tabs || !pr || !cmdbuf || !litbuf || !encbuf) goto out;

    Token *cur = toksA, *next = toksB;
    int track_best = n <= (64u << 20);
    if (track_best) {
        toksBest = (Token *)malloc((size_t)cap_tok * sizeof(Token));
        if (!toksBest) goto out;
    }
    if (n <= (1u << 20)) {
        toksAlt = (Token *)malloc((size_t)cap_tok * sizeof(Token));
    }
    if (ps->use_bt && n <= (64u << 20)) {
        if (ms_build(&ms, src, n, (int)ps->hashbits, ps->depth, ps->nice, ps->maxlen) == 0) mc = &ms;
    }
    uint32_t *prev3 = NULL;
    if (variant) {
        prev3 = (uint32_t *)malloc((size_t)n * sizeof(uint32_t));
        uint32_t *head3 = (uint32_t *)malloc((1u << 20) * sizeof(uint32_t));
        if (!prev3 || !head3) { free(prev3); free(head3); prev3 = NULL; goto out; }
        memset(head3, 0xFF, (1u << 20) * sizeof(uint32_t));
        for (uint32_t q = 0; q + 3 <= n; q++) {
            uint32_t h = h3_of(src + q);
            prev3[q] = head3[h];
            head3[h] = q;
        }
        free(head3);
    }
    uint32_t best_nt = 0;
    size_t best_est_iter = (size_t)-1;
    uint32_t alt_nt = 0;
    size_t alt_score = (size_t)-1;
    int exact_track = n <= (2u << 20);
    A3Cfg basecfg = a3_base_cfg;
    basecfg.variant = (uint8_t)variant;
    if (variant == 2) { basecfg.nctx_log2 = 6; basecfg.ndctx = 32; basecfg.raw_sel = 33; basecfg.shared_bm = 1; basecfg.lenctx_mode = 4; basecfg.runctx_mode = 4; basecfg.ntables = 64; }
    if (n > (8u << 20)) basecfg.fine = 2;
    uint32_t nt = 0;
    nt = parse_greedy(src, n, cur, cap_tok, ps->depth, ps->nice, ps->maxlen, (int)ps->hashbits, variant);
    if (!nt) goto out;
    uint32_t greedy_nt = nt;
    uint32_t pens[8] = { 4, 8, 16, 24, 192, 32, 64, 96 };
    int npens = variant == 2 ? 1 : (g_fast ? 8 : 5);
    { const char *ev = getenv("A3_TOKENPEN"); if (ev) { int v = atoi(ev); if (v >= 0 && v <= 4096) { pens[0] = (uint32_t)v; npens = 1; } } }
    if (n > (1u << 20)) { pens[0] = ps->token_pen; npens = 1; }
    if (npens > 1) {
        toksG = (Token *)malloc((size_t)cap_tok * sizeof(Token));
        if (!toksG) goto out;
        memcpy(toksG, cur, (size_t)greedy_nt * sizeof(Token));
    }
    for (int pi = 0; pi < npens; pi++) {
        uint32_t pen = pens[pi];
        if (npens > 1) { memcpy(cur, toksG, (size_t)greedy_nt * sizeof(Token)); nt = greedy_nt; }
        for (uint32_t it = 0; it < ps->iters; it++) {
            count_tokens(src, n, cur, nt, &basecfg, st, NULL, 0);
            build_tables(st, &basecfg, tabs, NULL);
            size_t score = 0;
            if (pi == 0 && it == 0 && limit) {
                score = encode_block(tabs, cur, nt, src, n, encbuf, bufsz, cmdbuf, litbuf, bufsz, 0);
                if (!score || score > limit) { best = 0; goto out; }
            } else if (exact_track) {
                score = encode_block(tabs, cur, nt, src, n, encbuf, bufsz, cmdbuf, litbuf, bufsz, 0);
            } else {
                score = estimate_block_size(st, tabs, &basecfg);
            }
            if (toksBest && score && score < best_est_iter) {
                best_est_iter = score;
                best_nt = nt;
                memcpy(toksBest, cur, (size_t)nt * sizeof(Token));
            }
            if (toksAlt && pen == 192 && score && score < alt_score) {
                alt_score = score;
                alt_nt = nt;
                memcpy(toksAlt, cur, (size_t)nt * sizeof(Token));
            }
            if (it + 1 < ps->iters) {
                make_prices(tabs, cur, nt, pr);
                uint32_t nt2 = parse_dp(src, n, pr, next, cap_tok, tabs, ps->depth, ps->nice, ps->maxlen,
                                        (int)ps->hashbits, ps->use_bt, pen, mc, variant, prev3);
                if (!nt2) break;
                int same = nt2 == nt && memcmp(cur, next, (size_t)nt * sizeof(Token)) == 0;
                Token *tmp = cur; cur = next; next = tmp; nt = nt2;
                if (same) break;
            }
        }
    }
    if (toksBest && best_nt) { memcpy(cur, toksBest, (size_t)best_nt * sizeof(Token)); nt = best_nt; }
    /* configuration trials on the final token stream */
    {
        Token *cand_toks[2];
        uint32_t cand_nt[2];
        int ncand = 1;
        cand_toks[0] = cur; cand_nt[0] = nt;
        if (!g_small && toksAlt && alt_nt && alt_nt < nt) { cand_toks[1] = toksAlt; cand_nt[1] = alt_nt; ncand = 2; }
        int best_rank = 99;
        for (int ci_cand = 0; ci_cand < ncand; ci_cand++) {
        cur = cand_toks[ci_cand]; nt = cand_nt[ci_cand];
        int cand_won = 0;
        A3Cfg cfgs[256];
        int ncfg = 0;
        if (variant == 2) {
                static const uint8_t rs_list[] = { 33, 35, 44 };
                static const uint8_t ctx_list[][3] = {
                    { 8, 3, 3 }, { 32, 4, 4 }, { 64, 4, 4 }, { 8, 4, 4 }, { 32, 3, 3 }, { 32, 4, 3 }
                };
                static const uint8_t ctx_list_big[][3] = {
                    { 32, 4, 4 }, { 64, 4, 4 }, { 32, 3, 3 }, { 32, 4, 3 },
                    { 128, 5, 4 }, { 128, 4, 4 }, { 64, 5, 4 }, { 128, 5, 3 }
                };
                unsigned nrs = n <= (1u << 20) ? 1u : 3u;
                int big = n > (8u << 20) && n <= (32u << 20);
                unsigned nctxl = n <= (1u << 20) ? 4u : (big ? 8u : 6u);
                for (unsigned ri = 0; ri < nrs; ri++) {
                    for (unsigned ci = 0; ci < nctxl; ci++) {
                        const uint8_t *cl = big ? ctx_list_big[ci] : ctx_list[ci];
                        A3Cfg v2a = { 6, cl[0], rs_list[ri], 0, 1, 2, cl[1], cl[2], 64, 0, 2 };
                        cfgs[ncfg++] = v2a;
                    }
                }
        } else if (variant) {
            A3Cfg p19a = { 4, 4, 19, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = p19a;
            A3Cfg v15 = { 4, 4, 27, 0, 1, 2, 2, 2, 0, 1 }; cfgs[ncfg++] = v15;
            A3Cfg p27d = { 6, 4, 27, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = p27d;
            A3Cfg p29d = { 6, 4, 29, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = p29d;
            A3Cfg p30c = { 5, 4, 30, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = p30c;
            A3Cfg p27c = { 5, 4, 27, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = p27c;
            A3Cfg p29c = { 5, 4, 29, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = p29c;
            A3Cfg p30d = { 6, 4, 30, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = p30d;
            A3Cfg p20c = { 5, 4, 20, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = p20c;
            A3Cfg p20d = { 6, 4, 20, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = p20d;
            A3Cfg p2d = { 6, 4, 2, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = p2d;
            A3Cfg p30b3 = { 3, 4, 30, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = p30b3;
            A3Cfg p19c = { 5, 4, 19, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = p19c;
            A3Cfg p2c = { 5, 4, 2, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = p2c;
            A3Cfg p30a = { 4, 4, 30, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = p30a;
            A3Cfg p29a = { 4, 4, 29, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = p29a;
            A3Cfg p27a = { 4, 4, 27, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = p27a;
            A3Cfg p20a = { 4, 4, 20, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = p20a;
            A3Cfg p19b = { 3, 4, 19, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = p19b;
            A3Cfg p30b = { 3, 4, 30, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = p30b;
            A3Cfg p27b = { 3, 4, 27, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = p27b;
            A3Cfg p29b = { 3, 4, 29, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = p29b;
            A3Cfg p20b = { 3, 4, 20, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = p20b;
            A3Cfg p2b = { 3, 4, 2, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = p2b;
            A3Cfg p19d = { 6, 4, 19, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = p19d;
            A3Cfg p27e = { 5, 4, 27, 0, 1, 2, 2, 2, 0, 1 }; cfgs[ncfg++] = p27e;
            A3Cfg p29e = { 5, 4, 29, 0, 1, 2, 2, 2, 0, 1 }; cfgs[ncfg++] = p29e;
            A3Cfg p30e = { 5, 4, 30, 0, 1, 2, 2, 2, 0, 1 }; cfgs[ncfg++] = p30e;
            A3Cfg p19e = { 5, 4, 19, 0, 1, 2, 2, 2, 0, 1 }; cfgs[ncfg++] = p19e;
            A3Cfg p20e = { 5, 4, 20, 0, 1, 2, 2, 2, 0, 1 }; cfgs[ncfg++] = p20e;
            A3Cfg p2e = { 5, 4, 2, 0, 1, 2, 2, 2, 0, 1 }; cfgs[ncfg++] = p2e;
            A3Cfg p27f = { 6, 4, 27, 0, 1, 2, 2, 2, 0, 1 }; cfgs[ncfg++] = p27f;
            A3Cfg p29f = { 6, 4, 29, 0, 1, 2, 2, 2, 0, 1 }; cfgs[ncfg++] = p29f;
            A3Cfg p30f = { 6, 4, 30, 0, 1, 2, 2, 2, 0, 1 }; cfgs[ncfg++] = p30f;
            A3Cfg p19f = { 6, 4, 19, 0, 1, 2, 2, 2, 0, 1 }; cfgs[ncfg++] = p19f;
            A3Cfg p20f = { 6, 4, 20, 0, 1, 2, 2, 2, 0, 1 }; cfgs[ncfg++] = p20f;
            A3Cfg p2f = { 6, 4, 2, 0, 1, 2, 2, 2, 0, 1 }; cfgs[ncfg++] = p2f;
        }
        if (variant != 2) {
        A3Cfg c1 = { 2, 4, 0, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = c1; /* 4 prev>>2 ctx, shared 11b */
        A3Cfg c2 = { 3, 4, 0, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = c2; /* 8 prev>>2 ctx */
        A3Cfg c3 = { 4, 4, 0, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = c3; /* 16 prev>>2 shared */
        A3Cfg c4 = { 4, 4, 0, 0, 1, 2, 2, 2, 0, 1 }; cfgs[ncfg++] = c4; /* 16 prev>>2 fine */
        A3Cfg h4f = { 4, 4, 4, 0, 1, 2, 2, 2, 0, 1 }; cfgs[ncfg++] = h4f;
        A3Cfg h5f = { 4, 4, 5, 0, 1, 2, 2, 2, 0, 1 }; cfgs[ncfg++] = h5f;
        A3Cfg h6f = { 4, 4, 6, 0, 1, 2, 2, 2, 0, 1 }; cfgs[ncfg++] = h6f;
        A3Cfg c6f = { 4, 4, 3, 0, 1, 2, 2, 2, 0, 1 }; cfgs[ncfg++] = c6f;
        A3Cfg c7f = { 4, 4, 2, 0, 1, 2, 2, 2, 0, 1 }; cfgs[ncfg++] = c7f;
        A3Cfg c5f = { 3, 4, 3, 0, 1, 2, 2, 2, 0, 1 }; cfgs[ncfg++] = c5f;
        A3Cfg c5 = { 3, 4, 3, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = c5; /* 8 order-2 shared */
        A3Cfg c6 = { 4, 4, 3, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = c6; /* 16 order-2 shared */
        A3Cfg c7 = { 4, 4, 2, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = c7; /* 16 prev shared */
        A3Cfg c8 = { 3, 4, 2, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = c8; /* 8 prev shared */
        { A3Cfg x16a = { 4, 4, 16, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = x16a;
          A3Cfg x16b = { 3, 4, 16, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = x16b;
          A3Cfg x17a = { 4, 4, 17, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = x17a;
          A3Cfg x17b = { 3, 4, 17, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = x17b;
          A3Cfg x18a = { 4, 4, 18, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = x18a;
          A3Cfg x18b = { 3, 4, 18, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = x18b;
          A3Cfg x19a = { 4, 4, 19, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = x19a;
          A3Cfg x19b = { 3, 4, 19, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = x19b;
          A3Cfg x20a = { 4, 4, 20, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = x20a;
          A3Cfg x20b = { 3, 4, 20, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = x20b;
          A3Cfg x21a = { 4, 4, 21, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = x21a;
          A3Cfg x21b = { 3, 4, 21, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = x21b;
          for (int rx = 22; rx <= 31; rx++) {
              if (ncfg < 176) { A3Cfg xa = { 4, 4, (uint8_t)rx, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = xa; }
              if (ncfg < 176) { A3Cfg xb = { 3, 4, (uint8_t)rx, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = xb; }
          }
        }
        {
            A3Cfg v1 = { 3, 4, 20, 0, 1, 2, 2, 2, 0, 1 }; cfgs[ncfg++] = v1;
            A3Cfg v2 = { 3, 4, 27, 0, 1, 2, 2, 2, 0, 1 }; cfgs[ncfg++] = v2;
            A3Cfg v3 = { 3, 4, 11, 0, 1, 2, 2, 2, 0, 1 }; cfgs[ncfg++] = v3;
            A3Cfg v4 = { 3, 8, 20, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = v4;
            A3Cfg v5 = { 3, 8, 27, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = v5;
            A3Cfg v6 = { 3, 8, 11, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = v6;
            A3Cfg v7 = { 3, 4, 20, 0, 1, 1, 2, 2 }; cfgs[ncfg++] = v7;
            A3Cfg v8 = { 3, 4, 27, 0, 1, 1, 2, 2 }; cfgs[ncfg++] = v8;
            A3Cfg v9 = { 3, 4, 3, 0, 1, 2, 2, 2, 4 }; cfgs[ncfg++] = v9;
            A3Cfg v10 = { 3, 4, 20, 0, 1, 2, 2, 2, 4 }; cfgs[ncfg++] = v10;
            A3Cfg v11 = { 3, 4, 27, 0, 1, 2, 2, 2, 4 }; cfgs[ncfg++] = v11;
            A3Cfg v12 = { 3, 4, 20, 0, 1, 2, 2, 2, 6 }; cfgs[ncfg++] = v12;
            A3Cfg v13 = { 3, 4, 27, 0, 1, 2, 2, 2, 6 }; cfgs[ncfg++] = v13;
            A3Cfg v14 = { 4, 4, 20, 0, 1, 2, 2, 2, 0, 1 }; cfgs[ncfg++] = v14;
            A3Cfg v15 = { 4, 4, 27, 0, 1, 2, 2, 2, 0, 1 }; cfgs[ncfg++] = v15;
            A3Cfg v16 = { 3, 4, 2, 0, 1, 2, 2, 2, 4 }; cfgs[ncfg++] = v16;
            A3Cfg v17 = { 3, 4, 2, 0, 1, 2, 2, 2, 6 }; cfgs[ncfg++] = v17;
            A3Cfg v18 = { 3, 8, 2, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = v18;
        }
        { A3Cfg bc3a = { 3, 4, 1, 1, 1, 2, 2, 2 }; cfgs[ncfg++] = bc3a;
          A3Cfg bc3b = { 3, 4, 1, 1, 1, 2, 2, 2, 1 }; cfgs[ncfg++] = bc3b;
          A3Cfg bc3c = { 3, 4, 1, 1, 1, 2, 2, 2, 2 }; cfgs[ncfg++] = bc3c;
          A3Cfg bc4a = { 4, 4, 1, 1, 1, 2, 2, 2 }; cfgs[ncfg++] = bc4a;
          A3Cfg bc4b = { 4, 4, 1, 1, 1, 2, 2, 2, 1 }; cfgs[ncfg++] = bc4b;
          A3Cfg bc4c = { 4, 4, 1, 1, 1, 2, 2, 2, 2 }; cfgs[ncfg++] = bc4c;
          A3Cfg bc4d = { 4, 4, 1, 1, 1, 2, 2, 2, 4 }; cfgs[ncfg++] = bc4d;
        }
        { A3Cfg c1b3 = { 2, 4, 0, 0, 1, 3, 2, 2 }; cfgs[ncfg++] = c1b3;
          A3Cfg c2b3 = { 3, 4, 0, 0, 1, 3, 2, 2 }; cfgs[ncfg++] = c2b3;
          A3Cfg c3b3 = { 4, 4, 0, 0, 1, 3, 2, 2 }; cfgs[ncfg++] = c3b3;
          A3Cfg c6b3 = { 4, 4, 3, 0, 1, 3, 2, 2 }; cfgs[ncfg++] = c6b3;
          A3Cfg c7b3 = { 4, 4, 2, 0, 1, 3, 2, 2 }; cfgs[ncfg++] = c7b3;
          A3Cfg c8b3 = { 3, 4, 2, 0, 1, 3, 2, 2 }; cfgs[ncfg++] = c8b3;
          A3Cfg c5b3 = { 3, 4, 3, 0, 1, 3, 2, 2 }; cfgs[ncfg++] = c5b3;
          A3Cfg r11b3 = { 4, 4, 11, 0, 1, 3, 2, 2 }; cfgs[ncfg++] = r11b3;
          A3Cfg r11c3 = { 3, 4, 11, 0, 1, 3, 2, 2 }; cfgs[ncfg++] = r11c3;
          A3Cfg r20c3 = { 3, 4, 20, 0, 1, 3, 2, 2 }; cfgs[ncfg++] = r20c3;
          A3Cfg r20a3 = { 4, 4, 20, 0, 1, 3, 2, 2 }; cfgs[ncfg++] = r20a3;
          A3Cfg r15b3 = { 4, 4, 15, 0, 1, 3, 2, 2 }; cfgs[ncfg++] = r15b3;
          A3Cfg r10a = { 4, 4, 10, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = r10a;
          A3Cfg r10b = { 3, 4, 10, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = r10b;
          A3Cfg r11a = { 4, 4, 11, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = r11a;
          A3Cfg r11b = { 3, 4, 11, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = r11b;
          A3Cfg r12a = { 4, 4, 12, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = r12a;
          A3Cfg r12b = { 3, 4, 12, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = r12b;
          A3Cfg r13a = { 4, 4, 13, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = r13a;
          A3Cfg r13b = { 3, 4, 13, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = r13b;
          A3Cfg r14a = { 4, 4, 14, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = r14a;
          A3Cfg r14b = { 3, 4, 14, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = r14b;
          A3Cfg r15a = { 4, 4, 15, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = r15a;
          A3Cfg r15b = { 3, 4, 15, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = r15b;
        }
#define A3_NTV(base, ntval) do { if (ncfg < 240) { A3Cfg _v = (base); _v.ntables = (ntval); cfgs[ncfg++] = _v; } } while (0)
        A3_NTV(c1, 1);
        A3_NTV(c2, 1); A3_NTV(c2, 2);
        A3_NTV(c3, 1); A3_NTV(c3, 2);
        A3_NTV(c5, 1); A3_NTV(c5, 2);
        A3_NTV(c6, 1); A3_NTV(c6, 2);
        A3_NTV(c7, 1); A3_NTV(c7, 2);
        A3_NTV(c8, 1); A3_NTV(c8, 2);
        {
            A3Cfg h4 = { 4, 4, 4, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = h4; /* 16 order-2 hash */
            A3Cfg h5 = { 4, 4, 5, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = h5; /* 16 match-byte hash */
            A3Cfg h6 = { 4, 4, 6, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = h6; /* 16 o2+mb hash */
            A3_NTV(h4, 1); A3_NTV(h4, 2);
            A3_NTV(h5, 1); A3_NTV(h5, 2);
            A3_NTV(h6, 1); A3_NTV(h6, 2);
        }
        if (n <= 1024u * 1024u) {
            A3Cfg g1 = { 3, 4, 4, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = g1;
            A3Cfg g2 = { 3, 4, 5, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = g2;
            A3Cfg g3 = { 3, 4, 6, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = g3;
            A3Cfg g4 = { 3, 4, 7, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = g4;
            A3Cfg g5 = { 3, 4, 8, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = g5;
            A3Cfg g6 = { 3, 4, 9, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = g6;
            A3Cfg f1 = { 2, 4, 2, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = f1;
            A3Cfg f2 = { 2, 4, 3, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = f2;
            A3Cfg f3 = { 2, 4, 4, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = f3;
            A3Cfg f4 = { 2, 4, 5, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = f4;
            A3Cfg f5 = { 2, 4, 8, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = f5;
            A3Cfg f6 = { 2, 4, 9, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = f6;
            A3_NTV(f1, 1); A3_NTV(f2, 1); A3_NTV(f3, 1); A3_NTV(f4, 1); A3_NTV(f5, 1); A3_NTV(f6, 1);
            A3Cfg s7 = { 4, 4, 7, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = s7;
            A3Cfg s8 = { 4, 4, 8, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = s8;
            A3Cfg s9 = { 4, 4, 9, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = s9;
            A3Cfg m1 = { 4, 8, 2, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = m1;
            A3Cfg m2 = { 4, 8, 3, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = m2;
            A3Cfg m3 = { 4, 8, 4, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = m3;
            A3Cfg b1 = { 4, 4, 2, 0, 1, 1, 2, 2 }; cfgs[ncfg++] = b1;
            A3Cfg b2 = { 4, 4, 2, 0, 1, 0, 2, 2 }; cfgs[ncfg++] = b2;
            A3Cfg b3 = { 3, 4, 2, 0, 1, 0, 2, 2 }; cfgs[ncfg++] = b3;
            A3Cfg b4 = { 3, 4, 8, 0, 1, 0, 2, 2 }; cfgs[ncfg++] = b4;
            A3Cfg j1 = { 4, 4, 2, 0, 1, 2, 2, 2, 8 }; cfgs[ncfg++] = j1;
            A3Cfg j2 = { 4, 4, 3, 0, 1, 2, 2, 2, 8 }; cfgs[ncfg++] = j2;
            A3Cfg j3 = { 4, 4, 4, 0, 1, 2, 2, 2, 8 }; cfgs[ncfg++] = j3;
            A3Cfg j4 = { 4, 4, 8, 0, 1, 2, 2, 2, 8 }; cfgs[ncfg++] = j4;
            A3Cfg j5 = { 4, 4, 3, 0, 1, 2, 2, 2, 4 }; cfgs[ncfg++] = j5;
            A3Cfg j6 = { 3, 4, 4, 0, 1, 2, 2, 2, 4 }; cfgs[ncfg++] = j6;
            A3Cfg q1 = { 2, 4, 3, 0, 1, 2, 2, 2, 0, 1 }; cfgs[ncfg++] = q1;
            A3Cfg q2 = { 3, 4, 8, 0, 1, 2, 2, 2, 0, 1 }; cfgs[ncfg++] = q2;
            A3Cfg q3 = { 4, 4, 3, 0, 1, 2, 2, 2, 8, 1 }; cfgs[ncfg++] = q3;
            A3Cfg q4 = { 4, 8, 3, 0, 1, 2, 2, 2, 0, 1 }; cfgs[ncfg++] = q4;
            A3Cfg q5 = { 3, 4, 2, 0, 1, 2, 2, 2, 0, 1 }; cfgs[ncfg++] = q5;
            A3Cfg q6 = { 4, 4, 8, 0, 1, 2, 2, 2, 0, 1 }; cfgs[ncfg++] = q6;
        }
        if (n <= 1024u * 1024u) {
            A3Cfg n1 = { 0, 4, 0, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = n1; /* 1 lit ctx */
            A3Cfg n2 = { 1, 4, 0, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = n2; /* 2 lit ctx prev>>2 */
            A3Cfg n3 = { 1, 4, 2, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = n3; /* 2 lit ctx prev */
            A3Cfg n4 = { 1, 4, 3, 0, 1, 2, 2, 2 }; cfgs[ncfg++] = n4; /* 2 lit ctx order-2 */
            A3Cfg n5 = { 0, 4, 0, 0, 1, 0, 2, 2 }; cfgs[ncfg++] = n5; /* 1 lit ctx 9b LUT */
        }
        if (n <= 32u * 1024u) {
            A3Cfg t1 = { 2, 1, 1, 1, 1, 2, 0, 0 }; cfgs[ncfg++] = t1; /* tiny class 4 */
            A3Cfg t2 = { 2, 2, 1, 1, 1, 2, 1, 1 }; cfgs[ncfg++] = t2;
            A3Cfg t3 = { 3, 1, 1, 1, 1, 2, 0, 0 }; cfgs[ncfg++] = t3;
            A3Cfg t4 = { 4, 1, 1, 1, 1, 2, 0, 0 }; cfgs[ncfg++] = t4;
            A3Cfg t1b3 = { 2, 1, 1, 1, 1, 3, 0, 0 }; cfgs[ncfg++] = t1b3;
            A3Cfg t3b3 = { 3, 1, 1, 1, 1, 3, 0, 0 }; cfgs[ncfg++] = t3b3;
            A3Cfg t4b3 = { 4, 1, 1, 1, 1, 3, 0, 0 }; cfgs[ncfg++] = t4b3;
            A3_NTV(t1, 1); A3_NTV(t2, 1); A3_NTV(t3, 1); A3_NTV(t4, 1);
        }
        }
#undef A3_NTV
        {
            int w = 0;
            for (int ci = 0; ci < ncfg; ci++)
                if (cfgs[ci].lit_bits_sel != 3) cfgs[w++] = cfgs[ci];
            ncfg = w;
        }
        for (int ci = 0; ci < ncfg; ci++) if (n > (8u << 20) && cfgs[ci].fine == 0) cfgs[ci].fine = 2;
        if (variant) for (int ci = 0; ci < ncfg; ci++) cfgs[ci].variant = (uint8_t)variant;
        { const char *ev = getenv("A3_NT"); if (ev) { int v = atoi(ev); if (v >= 1 && v <= 16) for (int ci = 0; ci < ncfg; ci++) cfgs[ci].ntables = (uint8_t)v; } }
        if (g_fast) {
            int w = 0;
            for (int ci = 0; ci < ncfg; ci++)
                if (cfgs[ci].raw_sel <= 2 && cfgs[ci].ctx_fixed == 1) cfgs[w++] = cfgs[ci];
            ncfg = w;
            static const A3Cfg fast_extra[] = {
                { 4, 4, 2, 1, 1, 0, 0, 0, 16, 0 },
                { 4, 4, 2, 1, 1, 0, 2, 2, 16, 0 },
                { 4, 4, 2, 1, 1, 0, 1, 1, 16, 0 },
                { 4, 4, 2, 1, 1, 0, 0, 0, 8, 0 },
                { 4, 4, 2, 1, 1, 0, 2, 2, 8, 0 },
                { 4, 4, 2, 1, 1, 0, 1, 1, 8, 0 },
                { 4, 4, 2, 1, 1, 0, 0, 0, 4, 0 },
                { 4, 4, 2, 1, 1, 0, 2, 2, 4, 0 },
                { 4, 4, 2, 1, 1, 0, 0, 0, 2, 0 },
                { 4, 4, 2, 1, 1, 0, 2, 2, 2, 0 },
                { 4, 4, 2, 1, 1, 0, 0, 0, 1, 0 },
                { 4, 4, 2, 1, 1, 0, 2, 2, 1, 0 },
                { 3, 4, 2, 1, 1, 0, 0, 0, 8, 0 },
                { 3, 4, 2, 1, 1, 0, 2, 2, 8, 0 },
                { 3, 4, 2, 1, 1, 0, 0, 0, 4, 0 },
                { 3, 4, 2, 1, 1, 0, 2, 2, 4, 0 },
                { 4, 1, 2, 1, 1, 0, 0, 0, 4, 0 },
                { 4, 2, 2, 1, 1, 0, 0, 0, 4, 0 },
                { 4, 1, 2, 1, 1, 0, 0, 0, 8, 0 },
                { 4, 2, 2, 1, 1, 0, 0, 0, 8, 0 },
                { 4, 1, 2, 1, 1, 0, 0, 0, 16, 0 },
                { 4, 2, 2, 1, 1, 0, 0, 0, 16, 0 },
            };
            static const A3Cfg fast_extra_small[] = {
                { 2, 1, 2, 1, 1, 0, 0, 0, 4, 0 },
                { 2, 1, 2, 1, 1, 0, 2, 2, 4, 0 },
                { 2, 1, 2, 1, 1, 0, 1, 1, 4, 0 },
                { 2, 2, 2, 1, 1, 0, 0, 0, 4, 0 },
                { 2, 2, 2, 1, 1, 0, 2, 2, 4, 0 },
                { 2, 1, 2, 1, 1, 0, 0, 0, 2, 0 },
                { 2, 1, 2, 1, 1, 0, 0, 0, 1, 0 },
                { 2, 2, 2, 1, 1, 0, 0, 0, 2, 0 },
                { 2, 2, 2, 1, 1, 0, 0, 0, 1, 0 },
                { 3, 1, 2, 1, 1, 0, 0, 0, 8, 0 },
                { 3, 1, 2, 1, 1, 0, 2, 2, 8, 0 },
                { 3, 1, 2, 1, 1, 0, 0, 0, 4, 0 },
                { 3, 1, 2, 1, 1, 0, 0, 0, 2, 0 },
                { 3, 1, 2, 1, 1, 0, 0, 0, 1, 0 },
                { 3, 2, 2, 1, 1, 0, 0, 0, 8, 0 },
                { 3, 2, 2, 1, 1, 0, 2, 2, 8, 0 },
                { 3, 2, 2, 1, 1, 0, 0, 0, 4, 0 },
                { 3, 2, 2, 1, 1, 0, 0, 0, 2, 0 },
                { 3, 2, 2, 1, 1, 0, 0, 0, 1, 0 },
            };
            for (size_t fi = 0; fi < sizeof(fast_extra) / sizeof(fast_extra[0]) && ncfg < 240; fi++) cfgs[ncfg++] = fast_extra[fi];
            if (n <= 32u * 1024u)
                for (size_t fi = 0; fi < sizeof(fast_extra_small) / sizeof(fast_extra_small[0]) && ncfg < 240; fi++) cfgs[ncfg++] = fast_extra_small[fi];
            for (int ci = 0; ci < ncfg; ci++) cfgs[ci].lit_bits_sel = 0;
        }
        if (g_small) {
            ncfg = 0;
            int nsc = g_small46 ? 21 : 20;
            for (int fi = 0; fi < nsc && ncfg < 240; fi++) cfgs[ncfg++] = a3_small_cfgs[fi];
            if (n > (8u << 20)) for (int ci = 0; ci < ncfg; ci++) cfgs[ci].fine = 2;
        }
        if (g_small27) {
            ncfg = 0;
            cfgs[ncfg++] = a3_small27_cfgs[0];
            cfgs[ncfg++] = a3_small27_cfgs[1];
        }
        int cfgmax = ncfg;
        if (variant == 2) {
            if (n > (8u << 20) && n <= (32u << 20) && cfgmax > 24) cfgmax = 24;
            else if (n > (1u << 20) && cfgmax > 18) cfgmax = 18;
        } else if (variant) {
            if (n > (1u << 20) && cfgmax > 12) cfgmax = 12;
        } else {
            if (n > (12u << 20) && cfgmax > 8) cfgmax = 8;
        }
        int cfgonly = g_small_force;
        { const char *ev = getenv("A3_CFGMAX"); if (ev) { int v = atoi(ev); if (v >= 0 && v < cfgmax) cfgmax = v; } }
        { const char *ev = getenv("A3_CFGONLY"); if (ev) cfgonly = atoi(ev); }
        int best_ci = -1;
        int valid[256];
        size_t estsz[256];
        int nvalid = 0;
        uint32_t (*rawhist)[256] = (uint32_t (*)[256])malloc(32 * 256 * 256 * sizeof(uint32_t));
        uint8_t rh_valid[32];
        memset(rh_valid, 0, sizeof rh_valid);
        CmapCache cmc;
        memset(&cmc, 0, sizeof cmc);
        A3LitNz nzc[4];
        int nzc_valid = 0;
        memset(nzc, 0, sizeof nzc);
        int fast_ci = -1;
        size_t fast_est = 0;
        for (int ci = 0; ci < cfgmax && nvalid < 256; ci++) {
            if (cfgonly >= 0 && ci != cfgonly) continue;
            if (!cfg_valid(&cfgs[ci], n)) continue;
            uint32_t rs = cfgs[ci].raw_sel & 31u;
            if (variant == 2) {
                const A3LitNz *nz = NULL;
                for (int z = 0; z < nzc_valid; z++) if (nzc[z].raw_sel == cfgs[ci].raw_sel) { nz = &nzc[z]; break; }
                if (!nz && nzc_valid < 4 && lit_nz_build(&nzc[nzc_valid], src, cur, nt, cfgs[ci].raw_sel) == 0) {
                    nz = &nzc[nzc_valid]; nzc_valid++;
                }
                st->nz = nz;
                count_tokens(src, n, cur, nt, &cfgs[ci], st, NULL, 0);
            }
            else if (!rawhist) { count_tokens(src, n, cur, nt, &cfgs[ci], st, NULL, 0); }
            else {
                if (!rh_valid[rs]) {
                    compute_lit_raw(src, cur, nt, rs, (uint32_t *)(rawhist + rs * 256), 0);
                    rh_valid[rs] = 1;
                }
                if (cmc.next >= 0) { /* cache valid */ }
                count_tokens(src, n, cur, nt, &cfgs[ci], st, rawhist + rs * 256, 0);
            }
            build_tables(st, &cfgs[ci], tabs, (variant == 2 || rawhist) ? &cmc : NULL);
            size_t sz = estimate_block_size(st, tabs, &cfgs[ci]);
            if (sz) { valid[nvalid] = ci; estsz[nvalid] = sz; nvalid++; }
            if (variant && n <= 65536u && sz && cfgs[ci].raw_sel <= 2 && (fast_ci < 0 || sz < fast_est)) { fast_ci = ci; fast_est = sz; }
        }
        free(rawhist);
        A3Cfg cbcfg;
        uint8_t chave = 0;
        size_t cbest = 0;
        int ntry = nvalid < 5 ? nvalid : 5;
        if (g_small) {
            size_t min_est = 0;
            for (int a = 0; a < nvalid; a++) if (!min_est || estsz[a] < min_est) min_est = estsz[a];
            int pick = -1;
            if (g_small46) {
                size_t actsz[21];
                memset(actsz, 0, sizeof actsz);
                size_t allow = 100;
                size_t thr = min_est + allow + 64 + (n >> 12);
                for (int a = 0; a < nvalid; a++) {
                    if (estsz[a] > thr) continue;
                    int ci = valid[a];
                    A3Cfg tc = cfgs[ci];
                    size_t sz = estsz[a];
                    if (ps->iters > 1 && n <= (1u << 20)) {
                        count_tokens(src, n, cur, nt, &tc, st, NULL, 0);
                        build_tables(st, &tc, tabs, NULL);
                        make_prices(tabs, cur, nt, pr);
                        uint32_t rpens[3] = { 8, 16, 24 };
                        for (int rp = 0; rp < 3; rp++) {
                            uint32_t nt2 = parse_dp(src, n, pr, next, cap_tok, tabs, ps->depth, ps->nice, ps->maxlen,
                                                    (int)ps->hashbits, ps->use_bt, rpens[rp], mc, variant, prev3);
                            if (!nt2) continue;
                            count_tokens(src, n, next, nt2, &tc, st, NULL, 0);
                            build_tables(st, &tc, tabs, NULL);
                            size_t est2 = estimate_block_size(st, tabs, &tc);
                            if (est2 && est2 < sz + 512) {
                                size_t sz2 = encode_block(tabs, next, nt2, src, n, encbuf, bufsz, cmdbuf, litbuf, bufsz, 0);
                                if (sz2 && sz2 < sz) sz = sz2;
                            }
                        }
                    }
                    actsz[ci] = sz;
                }
                size_t min_act = 0;
                for (int ci = 0; ci < 21; ci++) if (actsz[ci] && (!min_act || actsz[ci] < min_act)) min_act = actsz[ci];
                int pick = -1;
                for (int oi = 0; oi < 21 && pick < 0; oi++) {
                    int ci = a3_small46_order[oi];
                    if (actsz[ci] && actsz[ci] <= min_act + allow) pick = ci;
                }
                if (pick >= 0) {
                    valid[0] = pick;
                    ntry = 1;
                }
            } else {
                size_t allow = (min_est < 65536) ? 32 : (64 + min_est / 50);
                for (int oi = 0; oi < 20 && pick < 0; oi++) {
                    for (int a = 0; a < nvalid; a++)
                        if (valid[a] == a3_small_order[oi] && estsz[a] <= min_est + allow) { pick = valid[a]; break; }
                }
            }
            if (pick < 0) pick = valid[0];
            valid[0] = pick;
            ntry = 1;
        } else {
            for (int a = 0; a < nvalid; a++)
                for (int b = a + 1; b < nvalid; b++)
                    if (estsz[b] < estsz[a]) {
                        size_t ts = estsz[a]; estsz[a] = estsz[b]; estsz[b] = ts;
                        int ti = valid[a]; valid[a] = valid[b]; valid[b] = ti;
                    }
            { const char *ev = getenv("A3_NTRY"); if (ev) { int v = atoi(ev); if (v >= 1 && v <= 64) ntry = nvalid < v ? nvalid : v; } }
        }
        if (g_small27) ntry = nvalid;
        for (int k = 0; k < ntry; k++) {
            A3Cfg tc = cfgs[valid[k]];
            if (variant == 2) {
                const A3LitNz *nz = NULL;
                for (int z = 0; z < nzc_valid; z++) if (nzc[z].raw_sel == tc.raw_sel) { nz = &nzc[z]; break; }
                if (!nz && nzc_valid < 4 && lit_nz_build(&nzc[nzc_valid], src, cur, nt, tc.raw_sel) == 0) {
                    nz = &nzc[nzc_valid]; nzc_valid++;
                }
                st->nz = nz;
            }
            count_tokens(src, n, cur, nt, &tc, st, NULL, 0);
            build_tables(st, &tc, tabs, (variant == 2) ? &cmc : NULL);
            tabs->lit_adapt = (uint8_t)(variant == 2 && tc.raw_sel == 33 && n > (8u << 20) && n <= (32u << 20));
            size_t sz = encode_block(tabs, cur, nt, src, n, encbuf, bufsz, cmdbuf, litbuf, bufsz, 0);
            if (sz && (!cbest || sz < cbest)) {
                cbest = sz;
                cbcfg = tc;
                chave = 1;
            }
            if (sz && (!best || sz < best)) {
                if (sz > cap) continue;
                if (g_small) {
                    int r = g_small46 ? a3_small46_rank(&tc) : a3_small_rank(&tc);
                    if (r > best_rank) continue;
                    best_rank = r;
                }
                memcpy(dst, encbuf, sz);
                best = sz;
                best_ci = valid[k];
                cand_won = 1;
            }
        }
        for (int z = 0; z < nzc_valid; z++) lit_nz_free(&nzc[z]);
        cmap_cache_clear(&cmc);
        st->nz = NULL;
        if (chave) {
            /* Re-parse with the winning configuration's prices at several token penalties. */
            if (best && !getenv("A3_NOREPARSE") && ps->iters > 1 &&
                (n <= (1u << 20) || (variant && n <= (64u << 20)))) {
                count_tokens(src, n, cur, nt, &cbcfg, st, NULL, 0);
                build_tables(st, &cbcfg, tabs, NULL);
                tabs->lit_adapt = (uint8_t)(variant == 2 && cbcfg.raw_sel == 33 && n > (8u << 20) && n <= (32u << 20));
                size_t est0 = estimate_block_size(st, tabs, &cbcfg);
                make_prices(tabs, cur, nt, pr);
                uint32_t rpens[3] = { 8, 16, 24 };
                int nrp = 3;
                if (variant && n > (1u << 20)) { rpens[0] = ps->token_pen; nrp = 1; }
                for (int rp = 0; rp < nrp; rp++) {
                    uint32_t nt2 = parse_dp(src, n, pr, next, cap_tok, tabs, ps->depth, ps->nice, ps->maxlen,
                                            (int)ps->hashbits, ps->use_bt, rpens[rp], mc, variant, prev3);
                    if (!nt2) continue;
                    count_tokens(src, n, next, nt2, &cbcfg, st, NULL, 0);
                    build_tables(st, &cbcfg, tabs, NULL);
                    tabs->lit_adapt = (uint8_t)(variant == 2 && cbcfg.raw_sel == 33 && n > (8u << 20) && n <= (32u << 20));
                    size_t est2 = estimate_block_size(st, tabs, &cbcfg);
                    size_t thr = (variant && n > (1u << 20)) ? est0 + 512 : best + 512;
                    if (est2 && est2 < thr) {
                        size_t sz2 = encode_block(tabs, next, nt2, src, n, encbuf, bufsz, cmdbuf, litbuf, bufsz, 0);
                        if (sz2 && sz2 < best && sz2 <= cap) {
                            if (g_small) {
                                int r = g_small46 ? a3_small46_rank(&cbcfg) : a3_small_rank(&cbcfg);
                                if (r > best_rank) continue;
                                best_rank = r;
                            }
                            memcpy(dst, encbuf, sz2); best = sz2;
                            memcpy(cur, next, (size_t)nt2 * sizeof(Token)); nt = nt2;
                        }
                    }
                }
            }
            /* Tiny files: decode time is dominated by per-table setup.  If a
               raw_sel <= 2 configuration (inlined literal path, fewer tables)
               encodes within 32 bytes of the best, prefer it. */
            if (variant && n <= 65536u && cbcfg.raw_sel > 2 && fast_ci >= 0 && fast_est <= best + 128) {
                A3Cfg fc = cfgs[fast_ci];
                Token *ftoks = (Token *)malloc((size_t)cap_tok * sizeof(Token));
                size_t fbest = 0;
                if (ftoks) {
                    memcpy(ftoks, cur, (size_t)nt * sizeof(Token));
                    uint32_t fnt = nt;
                    count_tokens(src, n, ftoks, fnt, &fc, st, NULL, 0);
                    build_tables(st, &fc, tabs, NULL);
                    size_t szf = encode_block(tabs, ftoks, fnt, src, n, encbuf, bufsz, cmdbuf, litbuf, bufsz, 0);
                    if (szf) fbest = szf;
                    if (fbest && !getenv("A3_NOREPARSE") && ps->iters > 1) {
                        count_tokens(src, n, ftoks, fnt, &fc, st, NULL, 0);
                        build_tables(st, &fc, tabs, NULL);
                        size_t fest0 = estimate_block_size(st, tabs, &fc);
                        make_prices(tabs, ftoks, fnt, pr);
                        uint32_t rpens[3] = { 8, 16, 24 };
                        for (int rp = 0; rp < 3; rp++) {
                            uint32_t nt2 = parse_dp(src, n, pr, next, cap_tok, tabs, ps->depth, ps->nice, ps->maxlen,
                                                    (int)ps->hashbits, ps->use_bt, rpens[rp], mc, variant, prev3);
                            if (!nt2) continue;
                            count_tokens(src, n, next, nt2, &fc, st, NULL, 0);
                            build_tables(st, &fc, tabs, NULL);
                            size_t est2 = estimate_block_size(st, tabs, &fc);
                            if (est2 && est2 < fbest + 512) {
                                size_t sz2 = encode_block(tabs, next, nt2, src, n, encbuf, bufsz, cmdbuf, litbuf, bufsz, 0);
                                if (sz2 && sz2 < fbest) { fbest = sz2; memcpy(ftoks, next, (size_t)nt2 * sizeof(Token)); fnt = nt2; }
                            }
                        }
                    }
                    if (fbest && fbest <= best + 32 && fbest <= cap) {
                        count_tokens(src, n, ftoks, fnt, &fc, st, NULL, 0);
                        build_tables(st, &fc, tabs, NULL);
                        size_t szf2 = encode_block(tabs, ftoks, fnt, src, n, encbuf, bufsz, cmdbuf, litbuf, bufsz, 0);
                        if (szf2 && szf2 <= best + 32 && szf2 <= cap) { memcpy(dst, encbuf, szf2); best = szf2; }
                    }
                    free(ftoks);
                }
            }
        }
        }
    }
out:
    free(toksA); free(toksB); free(toksBest); free(toksAlt); free(toksG); if (mc) ms_free(mc); if (st) free(st->lit_raw); free(st); free(tabs); free(pr);
    free(cmdbuf); free(litbuf); free(encbuf); free(prev3);
    return best;
}

/* ------------------------------------------------------------------ */
/* container                                                           */
/* ------------------------------------------------------------------ */
size_t aurora3_compress_bound(size_t n) {
    return n + n / 8 + 65536 + 64;
}
size_t aurora3_compress_limit_v(const uint8_t *src, size_t n, uint8_t *dst, size_t cap, size_t limit, int variant) {
    if (cap < 16) return 0;
    if (n > 0xFFFFFFF0u) return 0;
    uint32_t block = 8u << 20;
    { const char *e = getenv("A3_BLOCK"); if (e) { long v = atol(e); if (v >= 1024 && v <= (64 << 20)) block = (uint32_t)v; } }
    uint32_t nblocks = (uint32_t)((n + block - 1) / block);
    uint32_t magic = A3_MAGIC, orig = (uint32_t)n;
    memcpy(dst, &magic, 4);
    memcpy(dst + 4, &orig, 4);
    memcpy(dst + 8, &block, 4);
    memcpy(dst + 12, &nblocks, 4);
    A3Parse ps = { 48, 128, 22, A3_MAXLEN, 3, 16, 1 };
    const char *e;
    if ((e = getenv("A3_MAXLEN"))) { int v = atoi(e); if (v >= 16 && v <= (int)A3_MAXLEN) ps.maxlen = (uint32_t)v; }
    if ((e = getenv("A3_ITERS"))) { int v = atoi(e); if (v >= 1 && v <= 16) ps.iters = (uint32_t)v; }
    if ((e = getenv("A3_DEPTH"))) { int v = atoi(e); if (v >= 1 && v <= 4096) ps.depth = (uint32_t)v; }
    if ((e = getenv("A3_NICE"))) { int v = atoi(e); if (v >= 4 && v <= 65535) ps.nice = (uint32_t)v; }
    if ((e = getenv("A3_TOKENPEN"))) { int v = atoi(e); if (v >= 0 && v <= 4096) ps.token_pen = (uint32_t)v; }
    if ((e = getenv("A3_FINDER"))) { int v = atoi(e); if (v >= 0 && v <= 1) ps.use_bt = v; }
    size_t pos = 16, off = 0;
    for (uint32_t b = 0; b < nblocks; b++) {
        uint32_t usize = (uint32_t)((n - off > block) ? block : (n - off));
        if (pos + 8 > cap) return 0;
        size_t blim = 0;
        if (limit) {
            if (pos + 8 >= limit) return 0;
            blim = limit - pos - 8;
        }
        size_t c = compress_block(src + off, usize, dst + pos + 8, cap - pos - 8, blim, &ps, variant);
        if (limit && (c == 0 || c >= usize)) return 0;
        if (c == 0 || c >= usize) {
            if (pos + 8 + usize > cap) return 0;
            uint32_t zero = 0;
            memcpy(dst + pos, &zero, 4);
            memcpy(dst + pos + 4, &usize, 4);
            memmove(dst + pos + 8, src + off, usize);
            pos += 8 + usize;
        } else {
            uint32_t cs = (uint32_t)c;
            memcpy(dst + pos, &cs, 4);
            memcpy(dst + pos + 4, &usize, 4);
            pos += 8 + c;
        }
        if (limit && pos > limit) return 0;
        off += usize;
    }
    return pos;
}
size_t aurora3_compress_limit(const uint8_t *src, size_t n, uint8_t *dst, size_t cap, size_t limit) {
    return aurora3_compress_limit_v(src, n, dst, cap, limit, 0);
}
size_t aurora3_compress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    return aurora3_compress_limit(src, n, dst, cap, 0);
}

/* ------------------------------------------------------------------ */
/* block decode                                                        */
/* ------------------------------------------------------------------ */
static inline __attribute__((always_inline)) void copy_match(uint8_t *p, uint32_t outpos, uint32_t d, uint32_t len, uint8_t *safe16p, uint8_t *safe8p) {
    const uint8_t *s = p - d;
    if (__builtin_expect(d >= 8 && len <= 16 && p + len <= safe16p, 1)) {
        memcpy(p, s, 8);
        memcpy(p + 8, s + 8, 8);
        return;
    }
    if (d >= 16) {
        if (p + len <= safe16p) {
            if (len <= 16) { memcpy(p, s, 16); }
            else { do { memcpy(p, s, 16); p += 16; s += 16; len -= 16; } while ((int32_t)len > 0); }
        } else {
            while (len >= 16) { memcpy(p, s, 16); p += 16; s += 16; len -= 16; }
            if (len) memcpy(p, s, len);
        }
    } else if (d >= 8) {
        if (p + len <= safe8p) {
            if (len <= 8) { memcpy(p, s, 8); }
            else { do { memcpy(p, s, 8); p += 8; s += 8; len -= 8; } while ((int32_t)len > 0); }
        } else {
            while (len >= 8) { memcpy(p, s, 8); p += 8; s += 8; len -= 8; }
            if (len) memcpy(p, s, len);
        }
    } else if (d == 1) {
        memset(p, s[0], len);
    } else if (d == 2) {
        uint16_t v; memcpy(&v, s, 2);
        uint64_t pat = (uint64_t)v * 0x0001000100010001ULL;
        if (len >= 8) {
            uint32_t done = 0;
            do { memcpy(p + done, &pat, 8); done += 8; } while (done + 8 <= len);
            if (done < len) memcpy(p + done, &pat, len - done);
        } else {
            for (uint32_t i = 0; i < len; i++) p[i] = (uint8_t)(pat >> (8 * i));
        }
    } else if (d == 4) {
        uint32_t v; memcpy(&v, s, 4);
        uint64_t pat = (uint64_t)v | ((uint64_t)v << 32);
        if (len >= 8) {
            uint32_t done = 0;
            do { memcpy(p + done, &pat, 8); done += 8; } while (done + 8 <= len);
            if (done < len) memcpy(p + done, &pat, len - done);
        } else {
            for (uint32_t i = 0; i < len; i++) p[i] = (uint8_t)(pat >> (8 * i));
        }
    } else {
        uint32_t done = d;
        if (done > len) done = len;
        for (uint32_t i = 0; i < done; i++) p[i] = s[i];
        while (done < len) {
            uint32_t chunk = done;
            if (chunk > len - done) chunk = len - done;
            if (chunk >= 8) {
                uint32_t k = 0;
                while (k + 8 <= chunk) { memcpy(p + done + k, p + k, 8); k += 8; }
                if (k < chunk) memcpy(p + done + k, p + k, chunk - k);
            } else {
                for (uint32_t k = 0; k < chunk; k++) p[done + k] = p[k];
            }
            done += chunk;
        }
    }
}

typedef struct { uint32_t run, len, dist; } A3Tok;
typedef struct {
    uint64_t lbuf;
    uint32_t lnbits;
    const uint8_t *lp;
    const uint8_t *lend;
    uint32_t prev, prev2, lastd;
    uint32_t arc_range, arc_code;
    const uint8_t *arc_p;
    uint16_t *aprob;
    int lit_adapt;
} A3LitState;

static __attribute__((noinline)) uint32_t a3_lit_run(uint8_t *dst, uint32_t exec_pos, uint32_t run,
        A3LitState *ls, const uint16_t *lit_tab, const uint8_t *ctx_map,
        const uint64_t *lit_info_b, const uint64_t *lit_info_raw,
        const uint32_t *lit_sec_off, const uint32_t *lit_sec_shift,
        uint32_t raw_sel) {
    uint64_t lbuf = ls->lbuf;
    uint32_t lnbits = ls->lnbits;
    const uint8_t *lp = ls->lp;
    const uint8_t *lend = ls->lend;
    const uint8_t *lend8 = lend + 8, *lend128 = lend + 128;
    uint32_t prev = ls->prev, prev2 = ls->prev2, lastd = ls->lastd;
    const uint64_t *lit_info = raw_sel >= 32 ? lit_info_raw : lit_info_b;
#define LREFILL() do { if (lp > lend8) lp = lend128; uint64_t v_; memcpy(&v_, lp, 8); lbuf |= v_ << lnbits; lp += (63 - lnbits) >> 3; lnbits |= 56; } while (0)
#define LIT_ONE(RAW_EXPR, UPD_PREV2) do { \
        uint32_t raw = (RAW_EXPR); \
        uint64_t info = lit_info[raw]; \
        uint32_t le = lit_tab[(uint32_t)info + (uint32_t)(lbuf & (uint32_t)(info >> 32))]; \
        uint32_t ll = le & 15; \
        if (__builtin_expect(ll == 0, 0)) { \
            uint32_t ctx = ctx_map[raw]; \
            uint32_t sh = lit_sec_shift[ctx]; \
            uint32_t idx = (le >> 4) << sh; \
            idx += (uint32_t)((lbuf >> 9) & ((1u << sh) - 1u)); \
            le = lit_tab[lit_sec_off[ctx] + idx]; \
            ll = le & 15; \
        } \
        lbuf >>= ll; lnbits -= ll; \
        uint32_t s = le >> 4; \
        dst[exec_pos++] = (uint8_t)s; \
        if (UPD_PREV2) prev2 = prev; \
        prev = s; \
    } while (0)
#define LIT_LOOP(RAW_EXPR) do { \
        while (run >= 2) { if (lnbits < 24) LREFILL(); LIT_ONE(RAW_EXPR, 1); LIT_ONE(RAW_EXPR, 1); run -= 2; } \
        if (run) { if (lnbits < 12) LREFILL(); LIT_ONE(RAW_EXPR, 1); } \
    } while (0)
#define LIT_LOOP_NP(RAW_EXPR) do { \
        while (run >= 2) { if (lnbits < 24) LREFILL(); LIT_ONE(RAW_EXPR, 0); LIT_ONE(RAW_EXPR, 0); run -= 2; } \
        if (run) { if (lnbits < 12) LREFILL(); LIT_ONE(RAW_EXPR, 0); } \
    } while (0)
    switch (raw_sel) {
    case 3: LIT_LOOP((prev & 0x3Fu) | (prev2 & 0xC0u)); break;
    case 4: LIT_LOOP(((prev * 0x9E3779B1u) ^ (prev2 * 0x85EBCA6Bu)) >> 24); break;
    case 5: LIT_LOOP_NP(({ uint32_t mb = (lastd && exec_pos >= lastd) ? dst[exec_pos - lastd] : 0; ((prev * 0x9E3779B1u) ^ (mb * 0x85EBCA6Bu)) >> 24; })); break;
    case 6: LIT_LOOP(({ uint32_t mb = (lastd && exec_pos >= lastd) ? dst[exec_pos - lastd] : 0; ((prev * 0x9E3779B1u) ^ (prev2 * 0x85EBCA6Bu) ^ (mb * 0xC2B2AE35u)) >> 24; })); break;
    case 7: LIT_LOOP(({ uint32_t prev3 = exec_pos >= 3 ? dst[exec_pos - 3] : 0; ((prev * 0x9E3779B1u) ^ (prev2 * 0x85EBCA6Bu) ^ (prev3 * 0xC2B2AE35u)) >> 24; })); break;
    case 8: LIT_LOOP_NP(((prev >> 2) & 0x3Fu) | ((exec_pos & 3u) << 6)); break;
    case 9: LIT_LOOP_NP(((prev >> 4) << 4) | (exec_pos & 15u)); break;
    case 10: LIT_LOOP_NP(((prev >> 3) & 0x1Fu) | ((exec_pos & 1u) << 5)); break;
    case 11: LIT_LOOP_NP(((prev >> 2) & 0x3Fu) | ((exec_pos & 1u) << 6)); break;
    case 12: LIT_LOOP_NP(((prev >> 4) & 0x0Fu) | ((exec_pos & 3u) << 4)); break;
    case 13: LIT_LOOP(((prev >> 3) & 0x1Fu) | (((prev2 >> 7) & 1u) << 5)); break;
    case 14: LIT_LOOP((((prev * 0x9E3779B1u) ^ (prev2 * 0x85EBCA6Bu)) >> 25) & 0x7Fu); break;
    case 15: LIT_LOOP_NP((prev >> 1) & 0x7Fu); break;
    case 16: LIT_LOOP_NP(({ uint32_t mb = (lastd && exec_pos >= lastd) ? dst[exec_pos - lastd] : 0; (prev & 0xF0u) | (mb & 0x0Fu); })); break;
    case 17: LIT_LOOP_NP(({ uint32_t mb = (lastd && exec_pos >= lastd) ? dst[exec_pos - lastd] : 0; (mb & 0xF0u) | (prev & 0x0Fu); })); break;
    case 18: LIT_LOOP_NP(({ uint32_t mb = (lastd && exec_pos >= lastd) ? dst[exec_pos - lastd] : 0; prev ^ mb; })); break;
    case 19: LIT_LOOP(byte_class(prev) | (byte_class(prev2) << 4)); break;
    case 20: LIT_LOOP(((prev >> 4) << 4) | ((prev2 >> 4) & 0x0Fu)); break;
    case 21: LIT_LOOP_NP((prev & 0x3Fu) | ((exec_pos & 3u) << 6)); break;
    case 22: LIT_LOOP_NP((prev >> 5) & 3u); break;
    case 23: LIT_LOOP((prev & 0x0Fu) | ((prev2 & 0x0Fu) << 4)); break;
    case 24: LIT_LOOP((prev & 0x3Fu) | ((prev2 & 0x03u) << 6)); break;
    case 25: LIT_LOOP((prev & 0xC0u) | (prev2 & 0x3Fu)); break;
    case 26: LIT_LOOP((prev & 0x3Fu) | (((prev2 >> 2) & 0x03u) << 6)); break;
    case 27: LIT_LOOP((prev & 0x7Fu) | ((prev2 & 0x01u) << 7)); break;
    case 28: LIT_LOOP(byte_class(prev) | (prev2 & 0xF0u)); break;
    case 29: LIT_LOOP_NP(({ uint32_t mb = (lastd && exec_pos >= lastd) ? dst[exec_pos - lastd] : 0; byte_class(prev) | (mb & 0xF0u); })); break;
    case 30: LIT_LOOP((prev & 0xF0u) | (byte_class(prev2) & 0x0Fu)); break;
    case 31: LIT_LOOP((((prev * 0x9E3779B1u) ^ (prev2 * 0x85EBCA6Bu) ^ (exec_pos * 0xC2B2AE35u)) >> 24) & 0xFFu); break;
    case 32: LIT_LOOP(prev | ((prev2 >> 4) << 8)); break;
    case 33: LIT_LOOP_NP(({ uint32_t mb = (lastd && exec_pos >= lastd) ? dst[exec_pos - lastd] : 0; (prev | ((mb >> 4) << 8)); })); break;
    case 34: LIT_LOOP(({ uint32_t mb = (lastd && exec_pos >= lastd) ? dst[exec_pos - lastd] : 0; (byte_class(prev) | ((prev2 >> 4) << 4) | ((mb >> 4) << 8)); })); break;
    case 35: LIT_LOOP(({ uint32_t mb = (lastd && exec_pos >= lastd) ? dst[exec_pos - lastd] : 0; (prev | ((prev2 >> 4) << 8) | ((mb >> 4) << 12)); })); break;
    case 36: LIT_LOOP_NP(({ uint32_t mb = (lastd && exec_pos >= lastd) ? dst[exec_pos - lastd] : 0; (prev | (mb << 8)); })); break;
    case 37: LIT_LOOP(prev | (prev2 << 8)); break;
    case 38: LIT_LOOP(prev | ((prev2 >> 4) << 8) | ((exec_pos & 3u) << 12)); break;
    case 39: LIT_LOOP_NP(({ uint32_t mb = (lastd && exec_pos >= lastd) ? dst[exec_pos - lastd] : 0; (prev | ((mb >> 4) << 8) | ((exec_pos & 3u) << 12)); })); break;
    case 40: LIT_LOOP(prev | ((prev2 >> 4) << 8) | ((exec_pos & 7u) << 12)); break;
    case 41: LIT_LOOP_NP(({ uint32_t mb = (lastd && exec_pos >= lastd) ? dst[exec_pos - lastd] : 0; (prev | ((mb >> 4) << 8) | ((exec_pos & 7u) << 12)); })); break;
    case 42: LIT_LOOP(({ uint32_t mb = (lastd && exec_pos >= lastd) ? dst[exec_pos - lastd] : 0; ((prev << 8) | ((prev2 >> 4) << 4) | (mb >> 4)); })); break;
    case 43: LIT_LOOP(({ uint32_t mb = (lastd && exec_pos >= lastd) ? dst[exec_pos - lastd] : 0; ((prev << 8) | ((mb >> 4) << 4) | (prev2 >> 4)); })); break;
    case 44: LIT_LOOP_NP(({ uint32_t mb = (lastd && exec_pos >= lastd) ? dst[exec_pos - lastd] : 0; ((prev << 8) | mb); })); break;
    case 45: LIT_LOOP((prev << 8) | prev2); break;
    case 46: LIT_LOOP_NP(({ uint32_t mb = (lastd && exec_pos >= lastd) ? dst[exec_pos - lastd] : 0; ((prev << 8) | ((mb >> 4) << 4) | (exec_pos & 15u)); })); break;
    case 47: LIT_LOOP((prev << 8) | ((prev2 >> 4) << 4) | (exec_pos & 15u)); break;
    case 48: LIT_LOOP_NP(({ uint32_t mb = (lastd && exec_pos >= lastd) ? dst[exec_pos - lastd] : 0; ((prev << 6) | (mb >> 2)); })); break;
    case 49: LIT_LOOP((prev << 6) | (prev2 >> 2)); break;
    case 50: LIT_LOOP(({ uint32_t mb = (lastd && exec_pos >= lastd) ? dst[exec_pos - lastd] : 0; ((prev << 6) | ((mb >> 4) << 2) | (prev2 >> 6)); })); break;
    case 51: LIT_LOOP(({ uint32_t mb = (lastd && exec_pos >= lastd) ? dst[exec_pos - lastd] : 0; ((prev << 6) | ((prev2 >> 4) << 2) | (mb >> 6)); })); break;
    case 52: LIT_LOOP(({ uint32_t mb = (lastd && exec_pos >= lastd) ? dst[exec_pos - lastd] : 0; ((prev << 8) | ((mb >> 3) << 3) | (prev2 >> 5)); })); break;
    case 53: LIT_LOOP(({ uint32_t mb = (lastd && exec_pos >= lastd) ? dst[exec_pos - lastd] : 0; ((prev << 8) | ((prev2 >> 3) << 3) | (mb >> 5)); })); break;
    case 54: LIT_LOOP_NP(({ uint32_t mb = (lastd && exec_pos >= lastd) ? dst[exec_pos - lastd] : 0; ((prev << 7) | (mb >> 1)); })); break;
    case 55: LIT_LOOP((prev << 7) | (prev2 >> 1)); break;
    case 56: LIT_LOOP(({ uint32_t mb = (lastd && exec_pos >= lastd) ? dst[exec_pos - lastd] : 0; ({ uint32_t prev3 = exec_pos >= 3 ? dst[exec_pos - 3] : 0; ((prev << 8) | ((mb >> 4) << 4) | (prev3 >> 4)); }); })); break;
    case 57: LIT_LOOP(({ uint32_t prev3 = exec_pos >= 3 ? dst[exec_pos - 3] : 0; ((prev << 8) | ((prev2 >> 4) << 4) | (prev3 >> 4)); })); break;
    case 58: LIT_LOOP(({ uint32_t mb = (lastd && exec_pos >= lastd) ? dst[exec_pos - lastd] : 0; ((prev << 8) | ((prev2 >> 4) << 4) | ((mb >> 4) & 0xFu)); })); break;
    case 59: LIT_LOOP(({ uint32_t mb = (lastd && exec_pos >= lastd) ? dst[exec_pos - lastd] : 0; ((prev << 8) | ((mb >> 4) << 4) | ((prev2 >> 4) & 0xFu)); })); break;
    default: LIT_LOOP(0); break;
    }
#undef LIT_LOOP_NP
#undef LIT_LOOP
#undef LIT_ONE
#undef LREFILL
    ls->lbuf = lbuf; ls->lnbits = lnbits; ls->lp = lp; ls->prev = prev; ls->prev2 = prev2;
    return exec_pos;
}
#define A3RC_BIT(pp, bitout) do { \
    uint16_t *_pp = (pp); uint32_t _p = *_pp; \
    uint32_t _bound = (range >> 11) * _p; \
    uint32_t _bit = (code >= _bound); \
    uint32_t _mask = 0u - _bit; \
    range = _bound ^ (((range - _bound) ^ _bound) & _mask); \
    code -= _bound & _mask; \
    uint32_t _up = _p + ((2048 - _p) >> 5); \
    uint32_t _dn = _p - (_p >> 5); \
    *_pp = (uint16_t)(_up ^ ((_up ^ _dn) & _mask)); \
    (bitout) = _bit; \
    if (__builtin_expect(range < (1u << 24), 0)) { range <<= 8; code = (code << 8) | *rp++; } \
} while (0)
static __attribute__((noinline)) uint32_t a3_lit_run_adapt(uint8_t *dst, uint32_t exec_pos, uint32_t run,
        A3LitState *ls, const uint8_t *ctx_map) {
    uint32_t range = ls->arc_range, code = ls->arc_code;
    const uint8_t *rp = ls->arc_p;
    uint16_t *aprob = ls->aprob;
    uint32_t prev = ls->prev, prev2 = ls->prev2, lastd = ls->lastd;
    const uint8_t *lend = ls->lend;
    while (run--) {
        if (__builtin_expect(rp > lend, 0)) rp = lend;
        int matched = lastd && exec_pos >= lastd;
        uint32_t mb = matched ? dst[exec_pos - lastd] : 0;
        uint32_t raw = prev | ((mb >> 4) << 8);
        uint32_t c = ctx_map[raw];
        uint16_t *pr = aprob + (size_t)c * 768;
        uint32_t sym = 1;
        if (matched) {
            uint32_t mbit, bit;
            mbit = (mb >> 7) & 1u; A3RC_BIT(&pr[sym + (mbit ? 0x200u : 0x100u)], bit); sym = (sym << 1) | bit;
            mbit = (mb >> 6) & 1u; A3RC_BIT(&pr[sym + (mbit ? 0x200u : 0x100u)], bit); sym = (sym << 1) | bit;
            mbit = (mb >> 5) & 1u; A3RC_BIT(&pr[sym + (mbit ? 0x200u : 0x100u)], bit); sym = (sym << 1) | bit;
            mbit = (mb >> 4) & 1u; A3RC_BIT(&pr[sym + (mbit ? 0x200u : 0x100u)], bit); sym = (sym << 1) | bit;
            mbit = (mb >> 3) & 1u; A3RC_BIT(&pr[sym + (mbit ? 0x200u : 0x100u)], bit); sym = (sym << 1) | bit;
            mbit = (mb >> 2) & 1u; A3RC_BIT(&pr[sym + (mbit ? 0x200u : 0x100u)], bit); sym = (sym << 1) | bit;
            mbit = (mb >> 1) & 1u; A3RC_BIT(&pr[sym + (mbit ? 0x200u : 0x100u)], bit); sym = (sym << 1) | bit;
            mbit = mb & 1u; A3RC_BIT(&pr[sym + (mbit ? 0x200u : 0x100u)], bit); sym = (sym << 1) | bit;
        } else {
            uint32_t bit;
            A3RC_BIT(&pr[sym], bit); sym = (sym << 1) | bit;
            A3RC_BIT(&pr[sym], bit); sym = (sym << 1) | bit;
            A3RC_BIT(&pr[sym], bit); sym = (sym << 1) | bit;
            A3RC_BIT(&pr[sym], bit); sym = (sym << 1) | bit;
            A3RC_BIT(&pr[sym], bit); sym = (sym << 1) | bit;
            A3RC_BIT(&pr[sym], bit); sym = (sym << 1) | bit;
            A3RC_BIT(&pr[sym], bit); sym = (sym << 1) | bit;
            A3RC_BIT(&pr[sym], bit); sym = (sym << 1) | bit;
        }
        uint32_t s = sym & 0xFF;
        dst[exec_pos++] = (uint8_t)s;
        prev2 = prev; prev = s;
    }
    ls->arc_range = range; ls->arc_code = code; ls->arc_p = rp;
    ls->prev = prev; ls->prev2 = prev2;
    return exec_pos;
}
static __attribute__((noinline)) uint32_t a3_exec_chunk(uint8_t *dst, uint32_t exec_pos, uint32_t ntok,
        const A3Tok *tok_arr, A3LitState *ls, const uint16_t *lit_tab,
        const uint8_t *lit_ctx_lut, const uint32_t *lit_off, const uint32_t *lit_mask_ctx,
        const uint32_t *lit_sec_off, const uint32_t *lit_sec_shift, uint32_t usize,
        uint32_t raw_sel, const uint8_t *ctx_map, const uint64_t *lit_info_b,
        const uint64_t *lit_info_raw, uint32_t lit_sh, uint32_t lit_mode, const uint16_t *lit_base_b) {
    uint64_t lbuf = ls->lbuf;
    uint32_t lnbits = ls->lnbits;
    const uint8_t *lp = ls->lp;
    const uint8_t *lend = ls->lend;
    uint32_t prev = ls->prev, prev2 = ls->prev2, lastd = ls->lastd;
    uint8_t *op = dst + exec_pos;
    uint32_t safe16 = usize >= 15 ? usize - 15 : 0;
    uint32_t safe8 = usize >= 7 ? usize - 7 : 0;
    uint8_t *safe16p = dst + safe16, *safe8p = dst + safe8;
    if (ls->lit_adapt) {
        for (uint32_t i = 0; i < ntok; i++) {
            A3Tok tok = tok_arr[i];
            uint32_t run = tok.run, len = tok.len, dist = tok.dist;
            if (run) {
                uint32_t ep = (uint32_t)(op - dst);
                ls->prev = prev; ls->prev2 = prev2; ls->lastd = lastd;
                ep = a3_lit_run_adapt(dst, ep, run, ls, ctx_map);
                op = dst + ep;
                prev = ls->prev; prev2 = ls->prev2;
            }
            if (len) {
                uint32_t ep = (uint32_t)(op - dst);
                copy_match(op, ep, dist, len, safe16p, safe8p);
                op += len;
                prev = op[-1];
                prev2 = op[-2];
                lastd = dist;
            }
        }
        ls->prev = prev; ls->prev2 = prev2; ls->lastd = lastd;
        return (uint32_t)(op - dst);
    }
#define LREFILL() do { if (lp > lend + 8) lp = lend + 128; uint64_t v_; memcpy(&v_, lp, 8); lbuf |= v_ << lnbits; lp += (63 - lnbits) >> 3; lnbits |= 56; } while (0)
#define LIT_ONE_B() do { \
        uint64_t info_ = lit_info_b[prev]; \
        uint32_t le_ = lit_tab[(uint32_t)info_ + (uint32_t)(lbuf & (uint32_t)(info_ >> 32))]; \
        uint32_t ll_ = le_ & 15; \
        if (__builtin_expect(ll_ == 0, 0)) { \
            uint32_t ctx_ = lit_ctx_lut[prev]; \
            uint32_t sh_ = lit_sec_shift[ctx_]; \
            uint32_t idx_ = (le_ >> 4) << sh_; \
            idx_ += (uint32_t)((lbuf >> 9) & ((1u << sh_) - 1u)); \
            le_ = lit_tab[lit_sec_off[ctx_] + idx_]; \
            ll_ = le_ & 15; \
        } \
        lbuf >>= ll_; lnbits -= ll_; \
        uint32_t s_ = le_ >> 4; \
        *op++ = (uint8_t)s_; \
        prev = s_; \
    } while (0)
#define LIT_ONE_R(RAW_EXPR, UPD_PREV2) do { \
        uint32_t raw_ = (RAW_EXPR); \
        uint64_t info_ = lit_info_raw[raw_]; \
        uint32_t le_ = lit_tab[(uint32_t)info_ + (uint32_t)(lbuf & (uint32_t)(info_ >> 32))]; \
        uint32_t ll_ = le_ & 15; \
        if (__builtin_expect(ll_ == 0, 0)) { \
            uint32_t ctx_ = ctx_map[raw_]; \
            uint32_t sh_ = lit_sec_shift[ctx_]; \
            uint32_t idx_ = (le_ >> 4) << sh_; \
            idx_ += (uint32_t)((lbuf >> 9) & ((1u << sh_) - 1u)); \
            le_ = lit_tab[lit_sec_off[ctx_] + idx_]; \
            ll_ = le_ & 15; \
        } \
        lbuf >>= ll_; lnbits -= ll_; \
        uint32_t s_ = le_ >> 4; \
        dst[ep++] = (uint8_t)s_; \
        if (UPD_PREV2) prev2 = prev; \
        prev = s_; \
    } while (0)
#define EXEC_LOOP_B() do { \
    for (uint32_t i = 0; i < ntok; i++) { \
        A3Tok tok = tok_arr[i]; \
        uint32_t run = tok.run, len = tok.len, dist = tok.dist; \
        if (run) { \
            while (run >= 4) { LREFILL(); LIT_ONE_B(); LIT_ONE_B(); LIT_ONE_B(); LIT_ONE_B(); run -= 4; } \
            if (run >= 2) { LREFILL(); LIT_ONE_B(); LIT_ONE_B(); run -= 2; } \
            if (run) { LREFILL(); LIT_ONE_B(); } \
        } \
        if (len) { \
            uint32_t ep = (uint32_t)(op - dst); \
            copy_match(op, ep, dist, len, safe16p, safe8p); \
            op += len; \
            prev = op[-1]; \
        } \
    } \
} while (0)
#define EXEC_LOOP_R(RAW_EXPR, UPD_PREV2, UPD_MPREV2, UPD_LASTD) do { \
    uint32_t ep = (uint32_t)(op - dst); \
    for (uint32_t i = 0; i < ntok; i++) { \
        A3Tok tok = tok_arr[i]; \
        uint32_t run = tok.run, len = tok.len, dist = tok.dist; \
        if (run) { \
            while (run >= 4) { LREFILL(); LIT_ONE_R(RAW_EXPR, UPD_PREV2); LIT_ONE_R(RAW_EXPR, UPD_PREV2); LIT_ONE_R(RAW_EXPR, UPD_PREV2); LIT_ONE_R(RAW_EXPR, UPD_PREV2); run -= 4; } \
            if (run >= 2) { LREFILL(); LIT_ONE_R(RAW_EXPR, UPD_PREV2); LIT_ONE_R(RAW_EXPR, UPD_PREV2); run -= 2; } \
            if (run) { LREFILL(); LIT_ONE_R(RAW_EXPR, UPD_PREV2); } \
        } \
        if (len) { \
            copy_match(dst + ep, ep, dist, len, safe16p, safe8p); \
            ep += len; \
            prev = dst[ep - 1]; \
            if (UPD_MPREV2) prev2 = dst[ep - 2]; \
            if (UPD_LASTD) lastd = dist; \
        } \
    } \
    op = dst + ep; \
} while (0)
#define LIT_ONE_D(CTX_EXPR) do { \
        uint32_t ctx_ = (CTX_EXPR); \
        uint32_t le_ = lit_tab[(ctx_ << 9) | (uint32_t)(lbuf & 511)]; \
        uint32_t ll_ = le_ & 15; \
        lbuf >>= ll_; lnbits -= ll_; \
        uint32_t s_ = le_ >> 4; \
        *op++ = (uint8_t)s_; \
        prev = s_; \
    } while (0)
#define LIT_ONE_BB() do { \
        uint32_t le_ = lit_tab[(uint32_t)lit_base_b[prev] + (uint32_t)(lbuf & 511)]; \
        uint32_t ll_ = le_ & 15; \
        lbuf >>= ll_; lnbits -= ll_; \
        uint32_t s_ = le_ >> 4; \
        *op++ = (uint8_t)s_; \
        prev = s_; \
    } while (0)
#define EXEC_LOOP_BD(CTX_EXPR) do { \
    for (uint32_t i = 0; i < ntok; i++) { \
        A3Tok tok = tok_arr[i]; \
        uint32_t run = tok.run, len = tok.len, dist = tok.dist; \
        if (run) { \
            while (run >= 6) { LREFILL(); LIT_ONE_D(CTX_EXPR); LIT_ONE_D(CTX_EXPR); LIT_ONE_D(CTX_EXPR); LIT_ONE_D(CTX_EXPR); LIT_ONE_D(CTX_EXPR); LIT_ONE_D(CTX_EXPR); run -= 6; } \
            if (run >= 4) { LREFILL(); LIT_ONE_D(CTX_EXPR); LIT_ONE_D(CTX_EXPR); LIT_ONE_D(CTX_EXPR); LIT_ONE_D(CTX_EXPR); run -= 4; } \
            if (run >= 2) { LREFILL(); LIT_ONE_D(CTX_EXPR); LIT_ONE_D(CTX_EXPR); run -= 2; } \
            if (run) { LREFILL(); LIT_ONE_D(CTX_EXPR); } \
        } \
        if (len) { \
            uint32_t ep = (uint32_t)(op - dst); \
            copy_match(op, ep, dist, len, safe16p, safe8p); \
            op += len; \
            prev = op[-1]; \
        } \
    } \
} while (0)
#define EXEC_LOOP_BB() do { \
    for (uint32_t i = 0; i < ntok; i++) { \
        A3Tok tok = tok_arr[i]; \
        uint32_t run = tok.run, len = tok.len, dist = tok.dist; \
        if (run) { \
            while (run >= 4) { LREFILL(); LIT_ONE_BB(); LIT_ONE_BB(); LIT_ONE_BB(); LIT_ONE_BB(); run -= 4; } \
            if (run >= 2) { LREFILL(); LIT_ONE_BB(); LIT_ONE_BB(); run -= 2; } \
            if (run) { LREFILL(); LIT_ONE_BB(); } \
        } \
        if (len) { \
            uint32_t ep = (uint32_t)(op - dst); \
            copy_match(op, ep, dist, len, safe16p, safe8p); \
            op += len; \
            prev = op[-1]; \
        } \
    } \
} while (0)
    if (lit_mode == 1) {
        EXEC_LOOP_BD(prev >> lit_sh);
    } else if (lit_mode == 2) {
        EXEC_LOOP_BB();
    } else if (lit_mode == 3) {
        EXEC_LOOP_BD(((prev >> 5) & 3u));
    } else switch (raw_sel) {
    case 0: case 1: case 2: EXEC_LOOP_B(); break;
    case 8: EXEC_LOOP_R(((prev >> 2) & 0x3Fu) | ((ep & 3u) << 6), 0, 0, 0); break;
    case 11: EXEC_LOOP_R(((prev >> 2) & 0x3Fu) | ((ep & 1u) << 6), 0, 0, 0); break;
    case 17: EXEC_LOOP_R(({ uint32_t mb_ = (lastd && ep >= lastd) ? dst[ep - lastd] : 0; (mb_ & 0xF0u) | (prev & 0x0Fu); }), 0, 0, 1); break;
    case 18: EXEC_LOOP_R(({ uint32_t mb_ = (lastd && ep >= lastd) ? dst[ep - lastd] : 0; prev ^ mb_; }), 0, 0, 1); break;
    case 24: EXEC_LOOP_R((prev & 0x3Fu) | ((prev2 & 0x03u) << 6), 1, 1, 0); break;
    case 27: EXEC_LOOP_R((prev & 0x7Fu) | ((prev2 & 0x01u) << 7), 1, 1, 0); break;
    case 33: EXEC_LOOP_R(({ uint32_t mb_ = (lastd && ep >= lastd) ? dst[ep - lastd] : 0; (prev | ((mb_ >> 4) << 8)); }), 0, 0, 1); break;
    case 35: EXEC_LOOP_R(({ uint32_t mb_ = (lastd && ep >= lastd) ? dst[ep - lastd] : 0; (prev | ((prev2 >> 4) << 8) | ((mb_ >> 4) << 12)); }), 1, 1, 1); break;
    case 44: EXEC_LOOP_R(({ uint32_t mb_ = (lastd && ep >= lastd) ? dst[ep - lastd] : 0; ((prev << 8) | mb_); }), 0, 0, 1); break;
    default:
        for (uint32_t i = 0; i < ntok; i++) {
            A3Tok tok = tok_arr[i];
            uint32_t run = tok.run, len = tok.len, dist = tok.dist;
            __builtin_prefetch(dst + tok_arr[i + 3].dist);
            if (run) {
                uint32_t ep = (uint32_t)(op - dst);
                ls->lbuf = lbuf; ls->lnbits = lnbits; ls->lp = lp; ls->prev = prev; ls->prev2 = prev2; ls->lastd = lastd;
                ep = a3_lit_run(dst, ep, run, ls, lit_tab, ctx_map, lit_info_b, lit_info_raw,
                                lit_sec_off, lit_sec_shift, raw_sel);
                op = dst + ep;
                lbuf = ls->lbuf; lnbits = ls->lnbits; lp = ls->lp; prev = ls->prev; prev2 = ls->prev2;
            }
            if (len) {
                uint32_t ep = (uint32_t)(op - dst);
                copy_match(op, ep, dist, len, safe16p, safe8p);
                op += len;
                prev = op[-1];
                prev2 = op[-2];
                lastd = dist;
            }
        }
        break;
    }
#undef EXEC_LOOP_R
#undef EXEC_LOOP_B
#undef LIT_ONE_R
#undef LIT_ONE_B
#undef LREFILL
#undef EXEC_LOOP_BB
#undef EXEC_LOOP_BD
#undef LIT_ONE_BB
#undef LIT_ONE_D
    ls->lbuf = lbuf;
    ls->lnbits = lnbits;
    ls->lp = lp;
    ls->prev = prev;
    ls->prev2 = prev2;
    ls->lastd = lastd;
    return (uint32_t)(op - dst);
}

static void r3_tab_build(uint32_t *tab, const uint16_t *freq, int n) {
    uint32_t s = 0;
    for (int i = 0; i < n; i++) {
        uint32_t f = freq[i];
        if (!f) continue;
        uint32_t e = ((uint32_t)i << 21) | (f << 10) | s;
        for (uint32_t k = 0; k < f; k++) tab[s + k] = e;
        s += f;
    }
}

typedef struct {
    uint8_t *dst;
    uint32_t usize, block_off;
    const uint16_t *lt_tab, *len_tab, *dist_tab;
    const uint16_t *lit_tab;
    const uint8_t *lit_ctx_lut;
    const uint32_t *lit_off, *lit_mask_ctx, *lit_sec_off, *lit_sec_shift;
    const uint8_t *cmap;
    const uint8_t *ctx_map;
    const uint64_t *lit_info_b;
    const uint64_t *lit_info_raw;
    const uint8_t *cmdbuf, *litbuf;
    uint32_t bit_len, lit_size;
    uint32_t ndctx, fine, raw_sel, ctx_fixed, nctx_log2;
    uint32_t runctx_mode, lenctx_mode;
    uint32_t nd;
    uint32_t lit_sh, lit_mode;
    const uint16_t *lit_base_b;
    const uint16_t *const *lit_ptr;
    uint32_t variant;
    uint32_t ru;
    const uint32_t *rt_run, *rt_len, *rt_dist;
    R3Dec rd_run, rd_len, rd_dist;
    uint16_t *aprob;
    uint32_t lit_adapt;
} A3CmdCtx;

static __attribute__((noinline)) size_t a3_cmd_loop_huff(const A3CmdCtx *c) {
    uint8_t *dst = c->dst;
    uint32_t usize = c->usize, block_off = c->block_off;
    const uint16_t *lt_tab = c->lt_tab, *len_tab = c->len_tab, *dist_tab = c->dist_tab;
    const uint16_t *lit_tab = c->lit_tab;
    const uint8_t *lit_ctx_lut = c->lit_ctx_lut;
    const uint32_t *lit_off = c->lit_off, *lit_mask_ctx = c->lit_mask_ctx;
    const uint32_t *lit_sec_off = c->lit_sec_off, *lit_sec_shift = c->lit_sec_shift;
    const uint8_t *cmap = c->cmap;
    const uint8_t *ctx_map = c->ctx_map;
    const uint64_t *lit_info_b = c->lit_info_b;
    const uint64_t *lit_info_raw = c->lit_info_raw;
    const uint8_t *cp = c->cmdbuf, *cend = cp + c->bit_len;
    const uint8_t *lp = c->litbuf, *lend = lp + c->lit_size;
    uint32_t ndctx = c->ndctx, fine = c->fine;
    uint32_t raw_sel = c->raw_sel, ctx_fixed = c->ctx_fixed, nctx_log2 = c->nctx_log2;
    uint32_t runctx_mode = c->runctx_mode, lenctx_mode = c->lenctx_mode;
    uint32_t nd = c->nd;
    uint64_t cbuf = 0, lbuf = 0;
    uint32_t cnbits = 0, lnbits = 0;
    {
        uint64_t v;
        memcpy(&v, cp, 8);
        cbuf |= v << cnbits;
        cp += (63 - cnbits) >> 3;
        cnbits |= 56;
        memcpy(&v, lp, 8);
        lbuf |= v << lnbits;
        lp += (63 - lnbits) >> 3;
        lnbits |= 56;
    }
    uint32_t outpos = 0, prev = block_off ? dst[block_off - 1] : 0;
    uint32_t prev2 = block_off > 1 ? dst[block_off - 2] : 0;
    uint32_t reps[4] = { 0, 0, 0, 0 };
    uint64_t rhead = 0;
    uint32_t lc_prev = 0, rep_flag = 0;
    uint32_t ctx_pair[128];
    uint16_t super_tab[16 * 256];
    {
        uint8_t pair_seen[256];
        memset(pair_seen, 0xff, sizeof pair_seen);
        uint32_t npairs = 0;
        int use_super = (usize >= 32768 && c->bit_len >= 1024);
        for (uint32_t rf = 0; rf < 2; rf++) {
            for (uint32_t lc = 0; lc < 64; lc++) {
                uint32_t lcc = lc < 15 ? lc : 15;
                uint32_t lb = (lcc > 2) + (lcc > 6) + (lcc > 14);
                uint32_t rc = runctx_mode == 0 ? 0u : (runctx_mode == 1 ? rf : lb);
                uint32_t lcx = lenctx_mode == 0 ? 0u : (lenctx_mode == 1 ? rf : lb);
                uint32_t cp = rc | (lcx << 4);
                uint32_t pi = 0;
                if (use_super) {
                    if (pair_seen[cp] == 0xff) {
                        if (npairs >= 16) { use_super = 0; }
                        else {
                            pair_seen[cp] = (uint8_t)npairs;
                            const uint16_t *rt = lt_tab + (rc << 9);
                            const uint16_t *lt = len_tab + (lcx << 9);
                            uint16_t *st = super_tab + (npairs << 8);
                            for (uint32_t x = 0; x < 256; x++) {
                                uint32_t e = rt[x];
                                uint32_t l = e & 15;
                                uint32_t sym = e >> 4;
                                uint16_t se = 0;
                                if (sym < 15) {
                                    uint32_t e2 = lt[(x >> l) & 255];
                                    uint32_t l2 = e2 & 15;
                                    uint32_t lc2 = e2 >> 4;
                                    if (lc2 < 16 && l + l2 <= 8) {
                                        uint32_t dc = dctx_of(lc2 + 2, ndctx, (int)c->variant);
                                        se = (uint16_t)(sym | (lc2 << 4) | ((l + l2) << 8) | (dc << 12));
                                    }
                                }
                                st[x] = se;
                            }
                            npairs++;
                        }
                    }
                    if (use_super) pi = pair_seen[cp];
                }
                ctx_pair[(rf << 6) | lc] = cp | (pi << 24);
            }
        }
        if (!use_super) {
            memset(super_tab, 0, 256 * sizeof(uint16_t));
            for (uint32_t i = 0; i < 128; i++) ctx_pair[i] &= 0xffu;
        }
    }
    const uint32_t seq_mask = A3_SEQ_SIZE - 1;
    uint64_t dist_de[A3_DIST_SYMS];
    for (uint32_t s = 0; s < nd - 7; s++) {
        if (!(fine & 1)) {
            uint32_t k = 2 + (s >> 1);
            uint32_t bit = s & 1u;
            dist_de[s] = (uint64_t)((2u | bit) << (k - 1)) | ((uint64_t)(k - 1) << 32);
        } else {
            uint32_t k = 2 + (s >> 2);
            uint32_t idx = s & 3u;
            dist_de[s] = (uint64_t)((4u | idx) << (k - 2)) | ((uint64_t)(k - 2) << 32);
        }
    }
    A3Tok tok_arr[A3_CHUNK + 4];
    int done = (usize == 0);
    A3LitState ls = { lbuf, lnbits, lp, lend, prev, prev2, 0 };
    if (c->lit_adapt) {
        ls.lit_adapt = 1;
        ls.aprob = c->aprob;
        ls.arc_range = 0xFFFFFFFFu;
        ls.arc_code = 0;
        ls.arc_p = c->litbuf;
        for (int ai = 0; ai < 5; ai++) ls.arc_code = (ls.arc_code << 8) | *ls.arc_p++;
    }
    uint32_t gbase = block_off;
#define CREFILL_FAST() do { uint64_t v_; memcpy(&v_, cp, 8); cbuf |= v_ << cnbits; cp += (63 - cnbits) >> 3; cnbits |= 56; } while (0)
#define CGET(n) ((uint32_t)(cbuf & ((1ull << (n)) - 1ull)))
    while (!done) {
        uint32_t chunk_start = gbase + outpos;
        uint32_t ntok = 0;
        const uint32_t *cp_row = rep_flag ? ctx_pair + 64 : ctx_pair;
        while (outpos < usize && ntok < A3_CHUNK) {
            uint32_t cpv = cp_row[lc_prev];
            uint32_t cp2 = cpv & 0xff;
            uint32_t so = cpv >> 16;
            CREFILL_FAST();
            uint16_t se = super_tab[so + (uint32_t)(cbuf & 255)];
            uint32_t run, len, dc, lc;
            if (__builtin_expect(se != 0, 1)) {
                run = se & 15;
                lc = (se >> 4) & 15;
                len = lc + 2;
                uint32_t bits = (se >> 8) & 15;
                dc = se >> 12;
                uint32_t rem = (uint32_t)usize - outpos;
                if (__builtin_expect(run >= rem, 0)) {
                    if (run != rem) goto fail_loop;
                    tok_arr[ntok++] = (A3Tok){ run, 0, 0 };
                    outpos += run;
                    break;
                }
                cbuf >>= bits; cnbits -= bits;
                if (len > rem - run) goto fail_loop;
            } else {
                uint32_t run_ctx = cp2 & 15;
                uint32_t len_ctx = cp2 >> 4;
                uint32_t e = lt_tab[(run_ctx << 9) | (uint32_t)(cbuf & seq_mask)];
                uint32_t l = e & 15;
                cbuf >>= l; cnbits -= l;
                uint32_t sym = e >> 4;
                if (sym < 15) run = sym;
                else {
                    if (sym == 15) { run = 15 + CGET(8); cbuf >>= 8; cnbits -= 8; }
                    else if (sym == 16) { run = 271 + CGET(16); cbuf >>= 16; cnbits -= 16; }
                    else { run = 65807 + CGET(24); cbuf >>= 24; cnbits -= 24; }
                }
                uint32_t rem = (uint32_t)usize - outpos;
                if (run >= rem) {
                    if (run != rem) goto fail_loop;
                    tok_arr[ntok++] = (A3Tok){ run, 0, 0 };
                    outpos += run;
                    break;
                }
                uint32_t e2 = len_tab[(len_ctx << 9) | (uint32_t)(cbuf & seq_mask)];
                uint32_t l2 = e2 & 15;
                cbuf >>= l2; cnbits -= l2;
                lc = e2 >> 4;
                if (lc < 16) { len = lc + 2; dc = dctx_of(len, ndctx, (int)c->variant); }
                else if (!(fine & 1)) {
                    uint32_t s = lc - 16;
                    int k = 4 + (int)(s >> 1);
                    uint32_t bit = s & 1u;
                    uint32_t eb = (uint32_t)(k - 1);
                    if (eb > 12) goto fail_loop;
                    uint32_t extra = CGET(eb);
                    cbuf >>= eb; cnbits -= eb;
                    len = 2 + ((2u | bit) << (k - 1)) + extra;
                    dc = dctx_of(len, ndctx, (int)c->variant);
                } else {
                    uint32_t s = lc - 16;
                    int k = 4 + (int)(s >> 2);
                    uint32_t idx = s & 3u;
                    uint32_t eb = (uint32_t)(k - 2);
                    if (eb > 12) goto fail_loop;
                    uint32_t extra = CGET(eb);
                    cbuf >>= eb; cnbits -= eb;
                    len = 2 + ((4u | idx) << (k - 2)) + extra;
                    dc = dctx_of(len, ndctx, (int)c->variant);
                }
                if (dc >= ndctx) dc = ndctx - 1;
                if (len > rem - run) goto fail_loop;
                if (cnbits < 40) CREFILL_FAST();
            }
            uint32_t e3 = dist_tab[(dc << 9) | (uint32_t)(cbuf & seq_mask)];
            uint32_t l3 = e3 & 15;
            cbuf >>= l3; cnbits -= l3;
            uint32_t dsym = e3 >> 4;
            uint32_t d;
            if (dsym >= 7) {
                uint32_t slot = dsym - 7;
                uint64_t de = dist_de[slot];
                uint32_t eb = (uint32_t)(de >> 32);
                uint32_t extra = CGET(eb);
                cbuf >>= eb; cnbits -= eb;
                d = (uint32_t)de + extra;
                rhead = (rhead - 1) & 3;
                reps[rhead] = d;
                rep_flag = 0; cp_row = ctx_pair;
            } else if (dsym >= 4) {
                d = dsym - 3;
                rhead = (rhead - 1) & 3;
                reps[rhead] = d;
                rep_flag = 0; cp_row = ctx_pair;
            } else {
                uint32_t idx = (rhead + dsym) & 3;
                d = reps[idx];
                while (idx != rhead) {
                    reps[idx] = reps[(idx - 1) & 3];
                    idx = (idx - 1) & 3;
                }
                reps[rhead] = d;
                if (d == 0) goto fail_loop;
                rep_flag = 1; cp_row = ctx_pair + 64;
            }
            uint32_t limit = outpos + run + block_off;
            if (d > limit) goto fail_loop;
            tok_arr[ntok++] = (A3Tok){ run, len, d };
            outpos += run + len;
            lc_prev = lc;
        }
        if (outpos == usize) done = 1;
        tok_arr[ntok] = (A3Tok){ 0, 0, 0 };
        tok_arr[ntok + 1] = (A3Tok){ 0, 0, 0 };
        tok_arr[ntok + 2] = (A3Tok){ 0, 0, 0 };
        {
            a3_exec_chunk(dst, chunk_start, ntok, tok_arr, &ls, lit_tab, lit_ctx_lut,
                          lit_off, lit_mask_ctx, lit_sec_off, lit_sec_shift, gbase + (uint32_t)usize,
                          raw_sel, ctx_map, lit_info_b, lit_info_raw,
                          c->lit_sh, c->lit_mode, c->lit_base_b);
            if (c->lit_adapt) lp = ls.arc_p;
            else { lp = ls.lp; lnbits = ls.lnbits; lbuf = ls.lbuf; }
            prev = ls.prev; prev2 = ls.prev2;
        }
        if (!c->lit_adapt && lp > lend + 64) goto fail_loop;
    }
    if (cp - cend > (ptrdiff_t)(cnbits >> 3)) goto fail_loop;
    if (c->lit_adapt) { if (lp > lend) goto fail_loop; }
    else if (lp - lend > (ptrdiff_t)(lnbits >> 3)) goto fail_loop;
    return usize;
fail_loop:
    return (size_t)-1;
#undef CREFILL_FAST
#undef CGET
}

static __attribute__((noinline)) size_t a3_cmd_loop_huff_fast(const A3CmdCtx *c) {
    uint8_t *dst = c->dst;
    uint32_t usize = c->usize, block_off = c->block_off;
    const uint16_t *lt_tab = c->lt_tab, *len_tab = c->len_tab, *dist_tab = c->dist_tab;
    const uint16_t *lit_tab = c->lit_tab;
    const uint8_t *lit_ctx_lut = c->lit_ctx_lut;
    const uint32_t *lit_off = c->lit_off, *lit_mask_ctx = c->lit_mask_ctx;
    const uint32_t *lit_sec_off = c->lit_sec_off, *lit_sec_shift = c->lit_sec_shift;
    const uint8_t *cmap = c->cmap;
    const uint8_t *ctx_map = c->ctx_map;
    const uint64_t *lit_info_b = c->lit_info_b;
    const uint64_t *lit_info_raw = c->lit_info_raw;
    const uint8_t *cp = c->cmdbuf, *cend = cp + c->bit_len;
    const uint8_t *lp = c->litbuf, *lend = lp + c->lit_size;
    uint32_t raw_sel = c->raw_sel, ctx_fixed = c->ctx_fixed, nctx_log2 = c->nctx_log2;
    uint32_t runctx_mode = c->runctx_mode, lenctx_mode = c->lenctx_mode;
    uint32_t nd = c->nd;
    uint64_t cbuf = 0, lbuf = 0;
    uint32_t cnbits = 0, lnbits = 0;
    {
        uint64_t v;
        memcpy(&v, cp, 8);
        cbuf |= v << cnbits;
        cp += (63 - cnbits) >> 3;
        cnbits |= 56;
        memcpy(&v, lp, 8);
        lbuf |= v << lnbits;
        lp += (63 - lnbits) >> 3;
        lnbits |= 56;
    }
    uint32_t outpos = 0, prev = block_off ? dst[block_off - 1] : 0;
    uint32_t prev2 = block_off > 1 ? dst[block_off - 2] : 0;
    uint32_t reps[4] = { 0, 0, 0, 0 };
    uint64_t rhead = 0;
    uint32_t lc_prev = 0, rep_flag = 0;
    uint8_t ctx_pair_lc[128];
    for (uint32_t rf = 0; rf < 2; rf++) {
        for (uint32_t lc = 0; lc < 64; lc++) {
            uint32_t lcc = lc < 15 ? lc : 15;
            uint32_t lb = (lcc > 2) + (lcc > 6) + (lcc > 14);
            uint32_t rc = runctx_mode == 0 ? 0u : (runctx_mode == 1 ? rf : lb);
            uint32_t lcx = lenctx_mode == 0 ? 0u : (lenctx_mode == 1 ? rf : lb);
            ctx_pair_lc[(rf << 6) | lc] = (uint8_t)(rc | (lcx << 4));
        }
    }
    const uint32_t seq_mask = A3_SEQ_SIZE - 1;
    uint64_t dist_de[A3_DIST_SYMS];
    for (uint32_t s = 0; s < nd - 7; s++) {
        uint32_t k = 2 + (s >> 1);
        uint32_t bit = s & 1u;
        dist_de[s] = (uint64_t)((2u | bit) << (k - 1)) | ((uint64_t)(k - 1) << 32);
    }
    A3Tok tok_arr[A3_CHUNK + 4];
    int done = (usize == 0);
    A3LitState ls = { lbuf, lnbits, lp, lend, prev, prev2, 0 };
    if (c->lit_adapt) {
        ls.lit_adapt = 1;
        ls.aprob = c->aprob;
        ls.arc_range = 0xFFFFFFFFu;
        ls.arc_code = 0;
        ls.arc_p = c->litbuf;
        for (int ai = 0; ai < 5; ai++) ls.arc_code = (ls.arc_code << 8) | *ls.arc_p++;
    }
    uint32_t gbase = block_off;
#define CREFILL_FAST() do { uint64_t v_; memcpy(&v_, cp, 8); cbuf |= v_ << cnbits; cp += (63 - cnbits) >> 3; cnbits |= 56; } while (0)
#define CGET(n) ((uint32_t)(cbuf & ((1ull << (n)) - 1ull)))
    while (!done) {
        uint32_t chunk_start = gbase + outpos;
        uint32_t ntok = 0;
        while (outpos < usize && ntok < A3_CHUNK) {
            uint32_t cp2 = ctx_pair_lc[(rep_flag << 6) | lc_prev];
            uint32_t run_ctx = cp2 & 15;
            uint32_t len_ctx = cp2 >> 4;
            CREFILL_FAST();
            uint32_t e = lt_tab[(run_ctx << 9) | (uint32_t)(cbuf & seq_mask)];
            uint32_t l = e & 15;
            cbuf >>= l; cnbits -= l;
            uint32_t sym = e >> 4;
            uint32_t run;
            if (sym < 15) run = sym;
            else {
                if (sym == 15) { run = 15 + CGET(8); cbuf >>= 8; cnbits -= 8; }
                else if (sym == 16) { run = 271 + CGET(16); cbuf >>= 16; cnbits -= 16; }
                else { run = 65807 + CGET(24); cbuf >>= 24; cnbits -= 24; }
            }
            uint32_t rem = (uint32_t)usize - outpos;
            if (run >= rem) {
                if (run != rem) goto fail_loop;
                tok_arr[ntok++] = (A3Tok){ run, 0, 0 };
                outpos += run;
                break;
            }
            uint32_t e2 = len_tab[(len_ctx << 9) | (uint32_t)(cbuf & seq_mask)];
            uint32_t l2 = e2 & 15;
            cbuf >>= l2; cnbits -= l2;
            uint32_t lc = e2 >> 4;
            uint32_t len;
            if (lc < 16) len = lc + 2;
            else {
                uint32_t s = lc - 16;
                int k = 4 + (int)(s >> 1);
                uint32_t bit = s & 1u;
                uint32_t eb = (uint32_t)(k - 1);
                if (eb > 12) goto fail_loop;
                uint32_t extra = CGET(eb);
                cbuf >>= eb; cnbits -= eb;
                len = 2 + ((2u | bit) << (k - 1)) + extra;
            }
            if (len > rem - run) goto fail_loop;
            if (cnbits < 40) CREFILL_FAST();
            uint32_t e3 = dist_tab[(uint32_t)(cbuf & seq_mask)];
            uint32_t l3 = e3 & 15;
            cbuf >>= l3; cnbits -= l3;
            uint32_t dsym = e3 >> 4;
            uint32_t d;
            if (dsym >= 7) {
                uint32_t slot = dsym - 7;
                uint64_t de = dist_de[slot];
                uint32_t eb = (uint32_t)(de >> 32);
                uint32_t extra = CGET(eb);
                cbuf >>= eb; cnbits -= eb;
                d = (uint32_t)de + extra;
                rhead = (rhead - 1) & 3;
                reps[rhead] = d;
                rep_flag = 0;
            } else if (dsym >= 4) {
                d = dsym - 3;
                rhead = (rhead - 1) & 3;
                reps[rhead] = d;
                rep_flag = 0;
            } else {
                uint32_t idx = (rhead + dsym) & 3;
                d = reps[idx];
                while (idx != rhead) {
                    reps[idx] = reps[(idx - 1) & 3];
                    idx = (idx - 1) & 3;
                }
                reps[rhead] = d;
                if (d == 0) goto fail_loop;
                rep_flag = 1;
            }
            uint32_t limit = outpos + run + block_off;
            if (d > limit) goto fail_loop;
            tok_arr[ntok++] = (A3Tok){ run, len, d };
            outpos += run + len;
            lc_prev = lc;
        }
        if (outpos == usize) done = 1;
        tok_arr[ntok] = (A3Tok){ 0, 0, 0 };
        tok_arr[ntok + 1] = (A3Tok){ 0, 0, 0 };
        tok_arr[ntok + 2] = (A3Tok){ 0, 0, 0 };
        {
            a3_exec_chunk(dst, chunk_start, ntok, tok_arr, &ls, lit_tab, lit_ctx_lut,
                          lit_off, lit_mask_ctx, lit_sec_off, lit_sec_shift, gbase + (uint32_t)usize,
                          raw_sel, ctx_map, lit_info_b, lit_info_raw,
                          c->lit_sh, c->lit_mode, c->lit_base_b);
            if (c->lit_adapt) lp = ls.arc_p;
            else { lp = ls.lp; lnbits = ls.lnbits; lbuf = ls.lbuf; }
            prev = ls.prev; prev2 = ls.prev2;
        }
        if (!c->lit_adapt && lp > lend + 64) goto fail_loop;
    }
    if (cp - cend > (ptrdiff_t)(cnbits >> 3)) goto fail_loop;
    if (c->lit_adapt) { if (lp > lend) goto fail_loop; }
    else if (lp - lend > (ptrdiff_t)(lnbits >> 3)) goto fail_loop;
    return usize;
fail_loop:
    return (size_t)-1;
#undef CREFILL_FAST
#undef CGET
}


static inline void a3_build_super_tab(uint16_t *super_tab, uint32_t super_n, uint32_t super_maxbits,
                                      const uint16_t *lt_tab, const uint16_t *len_tab) {
    for (uint32_t x = 0; x < super_n; x++) {
        uint32_t e = lt_tab[x];
        uint32_t l = e & 15;
        uint32_t sym = e >> 4;
        uint32_t e2 = len_tab[(x >> l) & 511];
        uint32_t l2 = e2 & 15;
        uint32_t lc2 = e2 >> 4;
        uint32_t ok = (uint32_t)(sym < 15) & (uint32_t)(lc2 < 16) & (uint32_t)(l + l2 <= super_maxbits);
        uint32_t se = sym | ((lc2 + 2) << 4) | ((l + l2) << 9);
        super_tab[x] = ok ? (uint16_t)se : (uint16_t)0;
    }
}
static __attribute__((noinline)) size_t a3_cmd_loop_huff_nd1(const A3CmdCtx *c) {
    uint8_t *dst = c->dst;
    uint32_t usize = c->usize, block_off = c->block_off;
    const uint16_t *lt_tab = c->lt_tab, *len_tab = c->len_tab, *dist_tab = c->dist_tab;
    const uint16_t *lit_tab = c->lit_tab;
    const uint8_t *lit_ctx_lut = c->lit_ctx_lut;
    const uint32_t *lit_off = c->lit_off, *lit_mask_ctx = c->lit_mask_ctx;
    const uint32_t *lit_sec_off = c->lit_sec_off, *lit_sec_shift = c->lit_sec_shift;
    const uint8_t *cmap = c->cmap;
    const uint8_t *ctx_map = c->ctx_map;
    const uint64_t *lit_info_b = c->lit_info_b;
    const uint64_t *lit_info_raw = c->lit_info_raw;
    const uint8_t *cp = c->cmdbuf, *cend = cp + c->bit_len;
    const uint8_t *lp = c->litbuf, *lend = lp + c->lit_size;
    uint32_t raw_sel = c->raw_sel;
    uint32_t nd = c->nd;
    uint64_t cbuf = 0, lbuf = 0;
    uint32_t cnbits = 0, lnbits = 0;
    {
        uint64_t v;
        memcpy(&v, cp, 8);
        cbuf = v;
        cp += 7;
        cnbits = 56;
        memcpy(&v, lp, 8);
        lbuf = v;
        lp += 7;
        lnbits = 56;
    }
    uint32_t outpos = 0, gpos = block_off, prev = block_off ? dst[block_off - 1] : 0;
    uint32_t prev2 = block_off > 1 ? dst[block_off - 2] : 0;
    uint32_t reps[4] = { 0, 0, 0, 0 };
    uint64_t rhead = 0;
    const uint32_t seq_mask = A3_SEQ_SIZE - 1;
    uint64_t dist_de[A3_DIST_SYMS];
    for (uint32_t s = 0; s < nd - 7; s++) {
        uint32_t k = 2 + (s >> 1);
        uint32_t bit = s & 1u;
        uint32_t eb = k - 1;
        uint32_t base = (2u | bit) << eb;
        uint32_t mask = (1u << eb) - 1u;
        dist_de[s + 7] = (uint64_t)mask | ((uint64_t)base << 32) | ((uint64_t)eb << 56);
    }
    uint16_t super_tab[512];
    uint32_t super_n = (c->bit_len >= 4096) ? 512u : 256u;
    uint32_t super_mask = super_n - 1u;
    uint32_t super_maxbits = (super_n == 512u) ? 9u : 8u;
    int use_super = (c->bit_len >= 512);
    if (use_super) {
        a3_build_super_tab(super_tab, super_n, super_maxbits, lt_tab, len_tab);
    }
    A3Tok tok_arr[A3_CHUNK + 4];
    int done = (usize == 0);
    A3LitState ls = { lbuf, lnbits, lp, lend, prev, prev2, 0 };
    if (c->lit_adapt) {
        ls.lit_adapt = 1;
        ls.aprob = c->aprob;
        ls.arc_range = 0xFFFFFFFFu;
        ls.arc_code = 0;
        ls.arc_p = c->litbuf;
        for (int ai = 0; ai < 5; ai++) ls.arc_code = (ls.arc_code << 8) | *ls.arc_p++;
    }
    uint32_t gbase = block_off;
#define CREFILL_FAST() do { uint64_t v_; memcpy(&v_, cp, 8); cbuf |= v_ << cnbits; cp += (63 - cnbits) >> 3; cnbits |= 56; } while (0)
#define CGET(n) ((uint32_t)(cbuf & ((1ull << (n)) - 1ull)))
#define CGETX(eb) CGET(eb)
    while (!done) {
        uint32_t chunk_start = gbase + outpos;
        A3Tok *tp = tok_arr;
        A3Tok *tend = tok_arr + A3_CHUNK;
        uint32_t rem = (uint32_t)usize - outpos;
        if (use_super) {
            while (rem && tp < tend) {
                CREFILL_FAST();
                uint32_t se = super_tab[cbuf & super_mask];
                uint32_t run, len;
                if (__builtin_expect(se != 0, 1)) {
                    run = se & 15;
                    len = (se >> 4) & 31;
                    uint32_t bits = se >> 9;
                    if (__builtin_expect(rem < 32, 0)) {
                        if (run >= rem) {
                            if (run != rem) goto fail_loop;
                            *tp++ = (A3Tok){ run, 0, 0 };
                            outpos += run;
                            gpos += run;
                            rem = 0;
                            break;
                        }
                        if (len > rem - run) goto fail_loop;
                    }
                    cbuf >>= bits; cnbits -= bits;
                } else {
                    uint32_t e = lt_tab[cbuf & seq_mask];
                    uint32_t l = e & 15;
                    cbuf >>= l; cnbits -= l;
                    uint32_t sym = e >> 4;
                    if (sym < 15) run = sym;
                    else if (sym == 15) { run = 15 + CGET(8); cbuf >>= 8; cnbits -= 8; }
                    else if (sym == 16) { run = 271 + CGET(16); cbuf >>= 16; cnbits -= 16; }
                    else { run = 65807 + CGET(24); cbuf >>= 24; cnbits -= 24; }
                    if (run >= rem) {
                        if (run != rem) goto fail_loop;
                        *tp++ = (A3Tok){ run, 0, 0 };
                        outpos += run;
                        gpos += run;
                        rem = 0;
                        break;
                    }
                    uint32_t e2 = len_tab[cbuf & seq_mask];
                    uint32_t l2 = e2 & 15;
                    cbuf >>= l2; cnbits -= l2;
                    uint32_t lc = e2 >> 4;
                    if (lc < 16) len = lc + 2;
                    else {
                        uint32_t s = lc - 16;
                        int k = 4 + (int)(s >> 1);
                        uint32_t bit = s & 1u;
                        uint32_t eb = (uint32_t)(k - 1);
                        if (eb > 12) goto fail_loop;
                        uint32_t extra = CGET(eb);
                        cbuf >>= eb; cnbits -= eb;
                        len = 2 + ((2u | bit) << (k - 1)) + extra;
                    }
                    if (len > rem - run) goto fail_loop;
                    CREFILL_FAST();
                }
                uint32_t e3 = dist_tab[cbuf & seq_mask];
                uint32_t l3 = e3 & 15;
                cbuf >>= l3; cnbits -= l3;
                uint32_t dsym = e3 >> 4;
                uint32_t d;
                if (dsym >= 7) {
                    uint64_t de = dist_de[dsym];
                    uint32_t extra = (uint32_t)cbuf & (uint32_t)de;
                    uint32_t eb = (uint32_t)(de >> 56);
                    cbuf >>= eb; cnbits -= eb;
                    d = ((uint32_t)(de >> 32) & 0xffffffu) + extra;
                    rhead = (rhead - 1) & 3;
                    reps[rhead] = d;
                    if (d > gpos) {
                        uint32_t limit = gpos + run;
                        if (d > limit) goto fail_loop;
                    }
                } else if (dsym >= 4) {
                    d = dsym - 3;
                    rhead = (rhead - 1) & 3;
                    reps[rhead] = d;
                    if (d > gpos) {
                        uint32_t limit = gpos + run;
                        if (d > limit) goto fail_loop;
                    }
                } else if (dsym == 0) {
                    d = reps[rhead];
                    if (d == 0) goto fail_loop;
                } else {
                    uint32_t idx = ((uint32_t)rhead + dsym) & 3;
                    d = reps[idx];
                    do {
                        reps[idx] = reps[(idx - 1) & 3];
                        idx = (idx - 1) & 3;
                    } while (idx != (uint32_t)rhead);
                    reps[rhead] = d;
                    if (d == 0) goto fail_loop;
                }
                *tp++ = (A3Tok){ run, len, d };
                outpos += run + len;
                gpos += run + len;
                rem -= run + len;
            }
        } else {
            while (rem && tp < tend) {
                CREFILL_FAST();
                uint32_t e = lt_tab[cbuf & seq_mask];
                uint32_t l = e & 15;
                cbuf >>= l; cnbits -= l;
                uint32_t sym = e >> 4;
                uint32_t run;
                if (sym < 15) run = sym;
                else if (sym == 15) { run = 15 + CGET(8); cbuf >>= 8; cnbits -= 8; }
                else if (sym == 16) { run = 271 + CGET(16); cbuf >>= 16; cnbits -= 16; }
                else { run = 65807 + CGET(24); cbuf >>= 24; cnbits -= 24; }
                if (run >= rem) {
                    if (run != rem) goto fail_loop;
                    *tp++ = (A3Tok){ run, 0, 0 };
                    outpos += run;
                    gpos += run;
                    rem = 0;
                    break;
                }
                uint32_t e2 = len_tab[cbuf & seq_mask];
                uint32_t l2 = e2 & 15;
                cbuf >>= l2; cnbits -= l2;
                uint32_t lc = e2 >> 4;
                uint32_t len;
                if (lc < 16) len = lc + 2;
                else {
                    uint32_t s = lc - 16;
                    int k = 4 + (int)(s >> 1);
                    uint32_t bit = s & 1u;
                    uint32_t eb = (uint32_t)(k - 1);
                    if (eb > 12) goto fail_loop;
                    uint32_t extra = CGET(eb);
                    cbuf >>= eb; cnbits -= eb;
                    len = 2 + ((2u | bit) << (k - 1)) + extra;
                }
                if (len > rem - run) goto fail_loop;
                CREFILL_FAST();
                uint32_t e3 = dist_tab[cbuf & seq_mask];
                uint32_t l3 = e3 & 15;
                cbuf >>= l3; cnbits -= l3;
                uint32_t dsym = e3 >> 4;
                uint32_t d;
                if (dsym >= 7) {
                    uint64_t de = dist_de[dsym];
                    uint32_t extra = (uint32_t)cbuf & (uint32_t)de;
                    uint32_t eb = (uint32_t)(de >> 56);
                    cbuf >>= eb; cnbits -= eb;
                    d = ((uint32_t)(de >> 32) & 0xffffffu) + extra;
                    rhead = (rhead - 1) & 3;
                    reps[rhead] = d;
                    if (d > gpos) {
                        uint32_t limit = gpos + run;
                        if (d > limit) goto fail_loop;
                    }
                } else if (dsym >= 4) {
                    d = dsym - 3;
                    rhead = (rhead - 1) & 3;
                    reps[rhead] = d;
                    if (d > gpos) {
                        uint32_t limit = gpos + run;
                        if (d > limit) goto fail_loop;
                    }
                } else if (dsym == 0) {
                    d = reps[rhead];
                    if (d == 0) goto fail_loop;
                } else {
                    uint32_t idx = ((uint32_t)rhead + dsym) & 3;
                    d = reps[idx];
                    do {
                        reps[idx] = reps[(idx - 1) & 3];
                        idx = (idx - 1) & 3;
                    } while (idx != (uint32_t)rhead);
                    reps[rhead] = d;
                    if (d == 0) goto fail_loop;
                }
                *tp++ = (A3Tok){ run, len, d };
                outpos += run + len;
                gpos += run + len;
                rem -= run + len;
            }
        }
        if (outpos == usize) done = 1;
        uint32_t ntok = (uint32_t)(tp - tok_arr);
        tok_arr[ntok] = (A3Tok){ 0, 0, 0 };
        tok_arr[ntok + 1] = (A3Tok){ 0, 0, 0 };
        tok_arr[ntok + 2] = (A3Tok){ 0, 0, 0 };
        {
            a3_exec_chunk(dst, chunk_start, ntok, tok_arr, &ls, lit_tab, lit_ctx_lut,
                          lit_off, lit_mask_ctx, lit_sec_off, lit_sec_shift, gbase + (uint32_t)usize,
                          raw_sel, ctx_map, lit_info_b, lit_info_raw,
                          c->lit_sh, c->lit_mode, c->lit_base_b);
            if (c->lit_adapt) lp = ls.arc_p;
            else { lp = ls.lp; lnbits = ls.lnbits; lbuf = ls.lbuf; }
            prev = ls.prev; prev2 = ls.prev2;
        }
        if (!c->lit_adapt && lp > lend + 64) goto fail_loop;
    }
    if (cp - cend > (ptrdiff_t)(cnbits >> 3)) goto fail_loop;
    if (c->lit_adapt) { if (lp > lend) goto fail_loop; }
    else if (lp - lend > (ptrdiff_t)(lnbits >> 3)) goto fail_loop;
    return usize;
fail_loop:
    return (size_t)-1;
#undef CREFILL_FAST
#undef CGET
#undef CGETX
}

static __attribute__((noinline)) size_t a3_cmd_loop_huff_nd1_fused(const A3CmdCtx *c) {
    uint8_t *dst = c->dst;
    uint32_t usize = c->usize, block_off = c->block_off;
    const uint16_t *lt_tab = c->lt_tab, *len_tab = c->len_tab, *dist_tab = c->dist_tab;
    const uint16_t *lit_tab = c->lit_tab;
    const uint8_t *cp = c->cmdbuf, *cend = cp + c->bit_len;
    const uint8_t *lp = c->litbuf, *lend = lp + c->lit_size;
    const uint8_t *lend8 = lend + 8, *lend128 = lend + 128;
    uint32_t nd = c->nd;
    uint32_t lit_sh = c->lit_sh;
    uint64_t cbuf = 0, lbuf = 0;
    uint32_t cnbits = 0, lnbits = 0;
    {
        uint64_t v;
        memcpy(&v, cp, 8); cbuf = v; cp += 7; cnbits = 56;
        memcpy(&v, lp, 8); lbuf = v; lp += 7; lnbits = 56;
    }
    uint32_t prev = block_off ? dst[block_off - 1] : 0;
    uint32_t reps[4] = { 0, 0, 0, 0 };
    uint64_t rhead = 0;
    const uint32_t seq_mask = A3_SEQ_SIZE - 1;
    uint64_t dist_de[A3_DIST_SYMS];
    for (uint32_t s = 0; s < nd - 7; s++) {
        uint32_t k = 2 + (s >> 1);
        uint32_t bit = s & 1u;
        uint32_t eb = k - 1;
        uint32_t base = (2u | bit) << eb;
        uint32_t mask = (1u << eb) - 1u;
        dist_de[s + 7] = (uint64_t)mask | ((uint64_t)base << 32) | ((uint64_t)eb << 56);
    }
    uint16_t super_tab[512];
    uint32_t super_n = (c->bit_len >= 4096) ? 512u : 256u;
    uint32_t super_mask = super_n - 1u;
    uint32_t super_maxbits = (super_n == 512u) ? 9u : 8u;
    a3_build_super_tab(super_tab, super_n, super_maxbits, lt_tab, len_tab);
    uint8_t *op = dst + block_off;
    uint32_t rem = usize;
    uint32_t safe16 = usize >= 15 ? usize - 15 : 0;
    uint32_t safe8 = usize >= 7 ? usize - 7 : 0;
    const uint8_t *lim16 = dst + safe16;
#define CREFILL_FAST() do { uint64_t v_; memcpy(&v_, cp, 8); cbuf |= v_ << cnbits; cp += (63 - cnbits) >> 3; cnbits |= 56; } while (0)
#define CGET(n) ((uint32_t)(cbuf & ((1ull << (n)) - 1ull)))
#define CGETX(eb) CGET(eb)
#define LREFILL() do { if (lp > lend8) lp = lend128; uint64_t v_; memcpy(&v_, lp, 8); lbuf |= v_ << lnbits; lp += (63 - lnbits) >> 3; lnbits |= 56; } while (0)
#if defined(__aarch64__)
#define COPY16(dst_, src_) do { uint64_t a_, b_; __asm__ volatile("ldp %0, %1, [%3]\n\tstp %0, %1, [%2]" : "=&r"(a_), "=&r"(b_) : "r"(dst_), "r"(src_) : "memory"); } while (0)
#else
#define COPY16(dst_, src_) do { memcpy((dst_), (src_), 8); memcpy((dst_) + 8, (src_) + 8, 8); } while (0)
#endif
#define LIT_D() do { \
        uint32_t ctx_ = prev >> lit_sh; \
        uint32_t le_ = lit_tab[(ctx_ << 9) | (uint32_t)(lbuf & 511)]; \
        uint32_t ll_ = le_ & 15; \
        lbuf >>= ll_; lnbits -= ll_; \
        uint32_t s_ = le_ >> 4; \
        *op++ = (uint8_t)s_; \
        prev = s_; \
    } while (0)
#define EXEC_LITS(run_) do { \
        uint32_t r_ = (run_); \
        if (r_ >= 4) { \
            LREFILL(); LIT_D(); LIT_D(); LIT_D(); LIT_D(); r_ -= 4; \
            while (r_ >= 4) { LREFILL(); LIT_D(); LIT_D(); LIT_D(); LIT_D(); r_ -= 4; } \
        } \
        if (r_ & 2) { LREFILL(); LIT_D(); LIT_D(); } \
        if (r_ & 1) { LREFILL(); LIT_D(); } \
    } while (0)
    while (rem >= 32) {
        CREFILL_FAST();
        uint32_t se = super_tab[cbuf & super_mask];
        uint32_t run, len;
        if (__builtin_expect(se != 0, 1)) {
            run = se & 15;
            len = (se >> 4) & 31;
            uint32_t bits = se >> 9;
            cbuf >>= bits; cnbits -= bits;
        } else {
            uint32_t e = lt_tab[cbuf & seq_mask];
            uint32_t l = e & 15;
            cbuf >>= l; cnbits -= l;
            uint32_t sym = e >> 4;
            if (sym < 15) run = sym;
            else if (sym == 15) { run = 15 + CGET(8); cbuf >>= 8; cnbits -= 8; }
            else if (sym == 16) { run = 271 + CGET(16); cbuf >>= 16; cnbits -= 16; }
            else { run = 65807 + CGET(24); cbuf >>= 24; cnbits -= 24; }
            if (run >= rem) {
                if (run != rem) goto fail_loop;
                len = 0;
                goto exec_tok;
            }
            uint32_t e2 = len_tab[cbuf & seq_mask];
            uint32_t l2 = e2 & 15;
            cbuf >>= l2; cnbits -= l2;
            uint32_t lc = e2 >> 4;
            if (lc < 16) len = lc + 2;
            else {
                uint32_t s = lc - 16;
                int k = 4 + (int)(s >> 1);
                uint32_t bit = s & 1u;
                uint32_t eb = (uint32_t)(k - 1);
                if (eb > 12) goto fail_loop;
                uint32_t extra = CGET(eb);
                cbuf >>= eb; cnbits -= eb;
                len = 2 + ((2u | bit) << (k - 1)) + extra;
            }
            if (len > rem - run) goto fail_loop;
            CREFILL_FAST();
        }
        {
            uint32_t e3 = dist_tab[cbuf & seq_mask];
            uint32_t l3 = e3 & 15;
            cbuf >>= l3; cnbits -= l3;
            uint32_t dsym = e3 >> 4;
            uint32_t d;
            if (dsym >= 7) {
                uint64_t de = dist_de[dsym];
                uint32_t extra = (uint32_t)cbuf & (uint32_t)de;
                uint32_t eb = (uint32_t)(de >> 56);
                cbuf >>= eb; cnbits -= eb;
                d = ((uint32_t)(de >> 32) & 0xffffffu) + extra;
                rhead = (rhead - 1) & 3;
                reps[rhead] = d;
            } else if (dsym >= 4) {
                d = dsym - 3;
                rhead = (rhead - 1) & 3;
                reps[rhead] = d;
            } else if (dsym == 0) {
                d = reps[rhead];
                if (d == 0) goto fail_loop;
            } else {
                uint32_t idx = ((uint32_t)rhead + dsym) & 3;
                d = reps[idx];
                do {
                    reps[idx] = reps[(idx - 1) & 3];
                    idx = (idx - 1) & 3;
                } while (idx != (uint32_t)rhead);
                reps[rhead] = d;
                if (d == 0) goto fail_loop;
            }

            EXEC_LITS(run);
            if (len) {
                const uint8_t *s = (const uint8_t *)((uintptr_t)op - d);
                __asm__ goto("cmp %w0, #16\n\tccmp %w1, #17, #2, hs\n\tccmp %w2, #16, #2, cc\n\tccmp %x3, %x4, #2, cc\n\tccmp %x5, %x6, #2, cc\n\tb.cs %l[slow_]"
                             : : "r"(d), "r"(len), "r"(run), "r"(op), "r"(lim16), "r"(dst), "r"(s) : "cc" : slow_);
                COPY16(op, s);
                goto done_;
            slow_: {
                    if (__builtin_expect((uintptr_t)s < (uintptr_t)dst, 0)) goto fail_loop;
                    uint32_t ep = (uint32_t)(op - dst);
                    copy_match(op, ep, d, len, dst + safe16, dst + safe8);
                }
            done_: ;
                op += len;
                prev = op[-1];
            }
            rem -= run + len;
            continue;
        }
    exec_tok:
        EXEC_LITS(run);
        rem -= run;
    }
    while (rem) {
        CREFILL_FAST();
        uint32_t se = super_tab[cbuf & super_mask];
        uint32_t run, len;
        if (se != 0) {
            run = se & 15;
            len = (se >> 4) & 31;
            uint32_t bits = se >> 9;
            if (run >= rem) {
                if (run != rem) goto fail_loop;
                len = 0;
                goto tail_exec;
            }
            if (len > rem - run) goto fail_loop;
            cbuf >>= bits; cnbits -= bits;
        } else {
            uint32_t e = lt_tab[cbuf & seq_mask];
            uint32_t l = e & 15;
            cbuf >>= l; cnbits -= l;
            uint32_t sym = e >> 4;
            if (sym < 15) run = sym;
            else if (sym == 15) { run = 15 + CGET(8); cbuf >>= 8; cnbits -= 8; }
            else if (sym == 16) { run = 271 + CGET(16); cbuf >>= 16; cnbits -= 16; }
            else { run = 65807 + CGET(24); cbuf >>= 24; cnbits -= 24; }
            if (run >= rem) {
                if (run != rem) goto fail_loop;
                len = 0;
                goto tail_exec;
            }
            uint32_t e2 = len_tab[cbuf & seq_mask];
            uint32_t l2 = e2 & 15;
            cbuf >>= l2; cnbits -= l2;
            uint32_t lc = e2 >> 4;
            if (lc < 16) len = lc + 2;
            else {
                uint32_t s = lc - 16;
                int k = 4 + (int)(s >> 1);
                uint32_t bit = s & 1u;
                uint32_t eb = (uint32_t)(k - 1);
                if (eb > 12) goto fail_loop;
                uint32_t extra = CGET(eb);
                cbuf >>= eb; cnbits -= eb;
                len = 2 + ((2u | bit) << (k - 1)) + extra;
            }
            if (len > rem - run) goto fail_loop;
            CREFILL_FAST();
        }
        {
            uint32_t e3 = dist_tab[cbuf & seq_mask];
            uint32_t l3 = e3 & 15;
            cbuf >>= l3; cnbits -= l3;
            uint32_t dsym = e3 >> 4;
            uint32_t d;
            if (dsym >= 7) {
                uint64_t de = dist_de[dsym];
                uint32_t extra = (uint32_t)cbuf & (uint32_t)de;
                uint32_t eb = (uint32_t)(de >> 56);
                cbuf >>= eb; cnbits -= eb;
                d = ((uint32_t)(de >> 32) & 0xffffffu) + extra;
                rhead = (rhead - 1) & 3;
                reps[rhead] = d;
            } else if (dsym >= 4) {
                d = dsym - 3;
                rhead = (rhead - 1) & 3;
                reps[rhead] = d;
            } else if (dsym == 0) {
                d = reps[rhead];
                if (d == 0) goto fail_loop;
            } else {
                uint32_t idx = ((uint32_t)rhead + dsym) & 3;
                d = reps[idx];
                do {
                    reps[idx] = reps[(idx - 1) & 3];
                    idx = (idx - 1) & 3;
                } while (idx != (uint32_t)rhead);
                reps[rhead] = d;
                if (d == 0) goto fail_loop;
            }

            EXEC_LITS(run);
            if (len) {
                const uint8_t *s = (const uint8_t *)((uintptr_t)op - d);
                if (__builtin_expect((uintptr_t)s < (uintptr_t)dst, 0)) goto fail_loop;
                uint32_t ep = (uint32_t)(op - dst);
                copy_match(op, ep, d, len, dst + safe16, dst + safe8);
                op += len;
                prev = op[-1];
            }
            rem -= run + len;
            continue;
        }
    tail_exec:
        EXEC_LITS(run);
        rem -= run;
    }
    if (cp - cend > (ptrdiff_t)(cnbits >> 3)) goto fail_loop;
    if (lp - lend > (ptrdiff_t)(lnbits >> 3)) goto fail_loop;
    return usize;
fail_loop:
    return (size_t)-1;
#undef CREFILL_FAST
#undef CGET
#undef CGETX
#undef LREFILL
#undef LIT_D
#undef EXEC_LITS
#undef COPY16
}

static __attribute__((noinline, optimize("no-unroll-loops"))) size_t a3_cmd_loop_huff_nd1_fused27(const A3CmdCtx *c) {
    uint8_t *dst = c->dst;
    uint32_t usize = c->usize, block_off = c->block_off;
    const uint16_t *lt_tab = c->lt_tab, *len_tab = c->len_tab, *dist_tab = c->dist_tab;
    const uint16_t *lit_tab = c->lit_tab;
    const uint16_t *const *lit_ptr = c->lit_ptr;
    const uint8_t *cp = c->cmdbuf, *cend = cp + c->bit_len;
    const uint8_t *lp = c->litbuf, *lend = lp + c->lit_size;
    const uint8_t *lend8 = lend + 8, *lend128 = lend + 128;
    uint32_t nd = c->nd;
    uint64_t cbuf = 0, lbuf = 0;
    uint32_t cnbits = 0, lnbits = 0;
    {
        uint64_t v;
        memcpy(&v, cp, 8); cbuf = v; cp += 7; cnbits = 56;
        memcpy(&v, lp, 8); lbuf = v; lp += 7; lnbits = 56;
    }
    uint32_t prev = block_off ? dst[block_off - 1] : 0;
    uint32_t prev2 = block_off > 1 ? dst[block_off - 2] : 0;
    uint32_t reps[4] = { 0, 0, 0, 0 };
    uint64_t rhead = 0;
    const uint32_t seq_mask = A3_SEQ_SIZE - 1;
    uint64_t dist_de[A3_DIST_SYMS];
    for (uint32_t s = 0; s < nd - 7; s++) {
        uint32_t k = 2 + (s >> 1);
        uint32_t bit = s & 1u;
        uint32_t eb = k - 1;
        uint32_t base = (2u | bit) << eb;
        uint32_t mask = (1u << eb) - 1u;
        dist_de[s + 7] = (uint64_t)mask | ((uint64_t)base << 32) | ((uint64_t)eb << 56);
    }
    uint16_t super_tab[512];
    uint32_t super_n = (c->bit_len >= 4096) ? 512u : 256u;
    uint32_t super_mask = super_n - 1u;
    uint32_t super_maxbits = (super_n == 512u) ? 9u : 8u;
    a3_build_super_tab(super_tab, super_n, super_maxbits, lt_tab, len_tab);
    uint8_t *op = dst + block_off;
    uint32_t rem = usize;
    uint32_t safe16 = usize >= 15 ? usize - 15 : 0;
    uint32_t safe8 = usize >= 7 ? usize - 7 : 0;
#define CREFILL_FAST() do { uint64_t v_; memcpy(&v_, cp, 8); cbuf |= v_ << cnbits; cp += (63 - cnbits) >> 3; cnbits |= 56; } while (0)
#define CGET(n) ((uint32_t)(cbuf & ((1ull << (n)) - 1ull)))
#define LREFILL() do { if (lp > lend8) lp = lend128; uint64_t v_; memcpy(&v_, lp, 8); lbuf |= v_ << lnbits; lp += (63 - lnbits) >> 3; lnbits |= 56; } while (0)
#if defined(__aarch64__)
#define COPY16(dst_, src_) do { uint64_t a_, b_; __asm__ volatile("ldp %0, %1, [%3]\n\tstp %0, %1, [%2]" : "=&r"(a_), "=&r"(b_) : "r"(dst_), "r"(src_) : "memory"); } while (0)
#else
#define COPY16(dst_, src_) do { memcpy((dst_), (src_), 8); memcpy((dst_) + 8, (src_) + 8, 8); } while (0)
#endif
#define LIT_D() do { \
        uint32_t raw_ = (prev & 0x7Fu) | ((prev2 & 1u) << 7); \
        uint32_t le_ = lit_ptr[raw_][(uint32_t)(lbuf & 511)]; \
        uint32_t ll_ = le_ & 15; \
        lbuf >>= ll_; lnbits -= ll_; \
        uint32_t s_ = le_ >> 4; \
        *op++ = (uint8_t)s_; \
        prev2 = prev; prev = s_; \
    } while (0)
#define EXEC_LITS(run_) do { \
        uint32_t r_ = (run_); \
        if (r_ >= 4) { \
            LREFILL(); LIT_D(); LIT_D(); LIT_D(); LIT_D(); r_ -= 4; \
            while (r_ >= 4) { LREFILL(); LIT_D(); LIT_D(); LIT_D(); LIT_D(); r_ -= 4; } \
        } \
        if (r_ & 2) { LREFILL(); LIT_D(); LIT_D(); } \
        if (r_ & 1) { LREFILL(); LIT_D(); } \
    } while (0)
    const uint8_t *lim16 = dst + safe16;
    while (rem) {
        CREFILL_FAST();
        uint32_t se = super_tab[cbuf & super_mask];
        uint32_t run, len;
        if (__builtin_expect(se != 0, 1)) {
            run = se & 15;
            len = (se >> 4) & 31;
            uint32_t bits = se >> 9;
            if (__builtin_expect(rem < 32, 0)) {
                if (run >= rem) {
                    if (run != rem) goto fail_loop;
                    len = 0;
                    goto exec_tok;
                }
                if (len > rem - run) goto fail_loop;
            }
            cbuf >>= bits; cnbits -= bits;
        } else {
            uint32_t e = lt_tab[cbuf & seq_mask];
            uint32_t l = e & 15;
            cbuf >>= l; cnbits -= l;
            uint32_t sym = e >> 4;
            if (sym < 15) run = sym;
            else if (sym == 15) { run = 15 + CGET(8); cbuf >>= 8; cnbits -= 8; }
            else if (sym == 16) { run = 271 + CGET(16); cbuf >>= 16; cnbits -= 16; }
            else { run = 65807 + CGET(24); cbuf >>= 24; cnbits -= 24; }
            if (run >= rem) {
                if (run != rem) goto fail_loop;
                len = 0;
                goto exec_tok;
            }
            uint32_t e2 = len_tab[cbuf & seq_mask];
            uint32_t l2 = e2 & 15;
            cbuf >>= l2; cnbits -= l2;
            uint32_t lc = e2 >> 4;
            if (lc < 16) len = lc + 2;
            else {
                uint32_t s = lc - 16;
                int k = 4 + (int)(s >> 1);
                uint32_t bit = s & 1u;
                uint32_t eb = (uint32_t)(k - 1);
                if (eb > 12) goto fail_loop;
                uint32_t extra = CGET(eb);
                cbuf >>= eb; cnbits -= eb;
                len = 2 + ((2u | bit) << (k - 1)) + extra;
            }
            if (len > rem - run) goto fail_loop;
            CREFILL_FAST();
        }
        {
            uint32_t e3 = dist_tab[cbuf & seq_mask];
            uint32_t l3 = e3 & 15;
            cbuf >>= l3; cnbits -= l3;
            uint32_t dsym = e3 >> 4;
            uint32_t d;
            if (dsym >= 7) {
                uint64_t de = dist_de[dsym];
                uint32_t extra = (uint32_t)cbuf & (uint32_t)de;
                uint32_t eb = (uint32_t)(de >> 56);
                cbuf >>= eb; cnbits -= eb;
                d = ((uint32_t)(de >> 32) & 0xffffffu) + extra;
                rhead = (rhead - 1) & 3;
                reps[rhead] = d;
            } else if (dsym >= 4) {
                d = dsym - 3;
                rhead = (rhead - 1) & 3;
                reps[rhead] = d;
            } else if (dsym == 0) {
                d = reps[rhead];
                if (d == 0) goto fail_loop;
            } else {
                uint32_t idx = ((uint32_t)rhead + dsym) & 3;
                d = reps[idx];
                do {
                    reps[idx] = reps[(idx - 1) & 3];
                    idx = (idx - 1) & 3;
                } while (idx != (uint32_t)rhead);
                reps[rhead] = d;
                if (d == 0) goto fail_loop;
            }
            EXEC_LITS(run);
            if (len) {
                const uint8_t *s = (const uint8_t *)((uintptr_t)op - d);
                __asm__ goto("cmp %w0, #16\n\tccmp %w1, #17, #2, hs\n\tccmp %w2, #16, #2, cc\n\tccmp %x3, %x4, #2, cc\n\tccmp %x5, %x6, #2, cc\n\tb.cs %l[slow_]"
                             : : "r"(d), "r"(len), "r"(run), "r"(op), "r"(lim16), "r"(dst), "r"(s) : "cc" : slow_);
                COPY16(op, s);
                goto done_;
            slow_: {
                    if (__builtin_expect((uintptr_t)s < (uintptr_t)dst, 0)) goto fail_loop;
                    uint32_t ep_ = (uint32_t)(op - dst);
                    copy_match(op, ep_, d, len, dst + safe16, dst + safe8);
                }
            done_: ;
                op += len;
                prev = op[-1];
                prev2 = op[-2];
            }
            rem -= run + len;
            continue;
        }
    exec_tok:
        EXEC_LITS(run);
        rem -= run;
    }
    if (cp - cend > (ptrdiff_t)(cnbits >> 3)) goto fail_loop;
    if (lp - lend > (ptrdiff_t)(lnbits >> 3)) goto fail_loop;
    return usize;
fail_loop:
    return (size_t)-1;
#undef CREFILL_FAST
#undef CGET
#undef LREFILL
#undef LIT_D
#undef EXEC_LITS
#undef COPY16
}

static __attribute__((noinline)) size_t a3_cmd_loop_huff_nd1_fused3(const A3CmdCtx *c) {
    uint8_t *dst = c->dst;
    uint32_t usize = c->usize, block_off = c->block_off;
    const uint16_t *lt_tab = c->lt_tab, *len_tab = c->len_tab, *dist_tab = c->dist_tab;
    const uint16_t *lit_tab = c->lit_tab;
    const uint8_t *cp = c->cmdbuf, *cend = cp + c->bit_len;
    const uint8_t *lp = c->litbuf, *lend = lp + c->lit_size;
    const uint8_t *lend8 = lend + 8, *lend128 = lend + 128;
    uint32_t nd = c->nd;
    uint64_t cbuf = 0, lbuf = 0;
    uint32_t cnbits = 0, lnbits = 0;
    {
        uint64_t v;
        memcpy(&v, cp, 8); cbuf = v; cp += 7; cnbits = 56;
        memcpy(&v, lp, 8); lbuf = v; lp += 7; lnbits = 56;
    }
    uint32_t prev = block_off ? dst[block_off - 1] : 0;
    uint32_t reps[4] = { 0, 0, 0, 0 };
    uint64_t rhead = 0;
    const uint32_t seq_mask = A3_SEQ_SIZE - 1;
    uint64_t dist_de[A3_DIST_SYMS];
    for (uint32_t s = 0; s < nd - 7; s++) {
        uint32_t k = 2 + (s >> 1);
        uint32_t bit = s & 1u;
        uint32_t eb = k - 1;
        uint32_t base = (2u | bit) << eb;
        uint32_t mask = (1u << eb) - 1u;
        dist_de[s + 7] = (uint64_t)mask | ((uint64_t)base << 32) | ((uint64_t)eb << 56);
    }
    uint16_t super_tab[512];
    uint32_t super_n = (c->bit_len >= 4096) ? 512u : 256u;
    uint32_t super_mask = super_n - 1u;
    uint32_t super_maxbits = (super_n == 512u) ? 9u : 8u;
    a3_build_super_tab(super_tab, super_n, super_maxbits, lt_tab, len_tab);
    uint8_t *op = dst + block_off;
    uint32_t rem = usize;
    uint32_t safe16 = usize >= 15 ? usize - 15 : 0;
    uint32_t safe8 = usize >= 7 ? usize - 7 : 0;
    const uint8_t *lim16 = dst + safe16;
#define CREFILL_FAST() do { uint64_t v_; memcpy(&v_, cp, 8); cbuf |= v_ << cnbits; cp += (63 - cnbits) >> 3; cnbits |= 56; } while (0)
#define CGET(n) ((uint32_t)(cbuf & ((1ull << (n)) - 1ull)))
#define CGETX(eb) CGET(eb)
#define LREFILL() do { if (lp > lend8) lp = lend128; uint64_t v_; memcpy(&v_, lp, 8); lbuf |= v_ << lnbits; lp += (63 - lnbits) >> 3; lnbits |= 56; } while (0)
#if defined(__aarch64__)
#define COPY16(dst_, src_) do { uint64_t a_, b_; __asm__ volatile("ldp %0, %1, [%3]\n\tstp %0, %1, [%2]" : "=&r"(a_), "=&r"(b_) : "r"(dst_), "r"(src_) : "memory"); } while (0)
#else
#define COPY16(dst_, src_) do { memcpy((dst_), (src_), 8); memcpy((dst_) + 8, (src_) + 8, 8); } while (0)
#endif
#if defined(__aarch64__)
#define LIT_D() do { \
        uint32_t idx_ = (uint32_t)(lbuf & 511); \
        uint32_t ctx_ = prev >> 5; \
        __asm__("bfi %w0, %w1, #9, #2" : "+r"(idx_) : "r"(ctx_)); \
        uint32_t le_ = lit_tab[idx_]; \
        uint32_t ll_ = le_ & 15; \
        lbuf >>= ll_; lnbits -= ll_; \
        uint32_t s_ = le_ >> 4; \
        *op++ = (uint8_t)s_; \
        prev = s_; \
    } while (0)
#else
#define LIT_D() do { \
        uint32_t ctx_ = (prev >> 5) & 3u; \
        const uint16_t *t_ = lit_tab + (ctx_ << 9); \
        uint32_t le_ = t_[(uint32_t)(lbuf & 511)]; \
        uint32_t ll_ = le_ & 15; \
        lbuf >>= ll_; lnbits -= ll_; \
        uint32_t s_ = le_ >> 4; \
        *op++ = (uint8_t)s_; \
        prev = s_; \
    } while (0)
#endif
#define EXEC_LITS(run_) do { \
        uint32_t r_ = (run_); \
        if (r_ >= 4) { \
            LREFILL(); LIT_D(); LIT_D(); LIT_D(); LIT_D(); r_ -= 4; \
            while (r_ >= 4) { LREFILL(); LIT_D(); LIT_D(); LIT_D(); LIT_D(); r_ -= 4; } \
        } \
        if (r_ & 2) { LREFILL(); LIT_D(); LIT_D(); } \
        if (r_ & 1) { LREFILL(); LIT_D(); } \
    } while (0)
    while (rem >= 32) {
        CREFILL_FAST();
        uint32_t se = super_tab[cbuf & super_mask];
        uint32_t run, len;
        if (__builtin_expect(se != 0, 1)) {
            run = se & 15;
            len = (se >> 4) & 31;
            uint32_t bits = se >> 9;
            cbuf >>= bits; cnbits -= bits;
        } else {
            uint32_t e = lt_tab[cbuf & seq_mask];
            uint32_t l = e & 15;
            cbuf >>= l; cnbits -= l;
            uint32_t sym = e >> 4;
            if (sym < 15) run = sym;
            else if (sym == 15) { run = 15 + CGET(8); cbuf >>= 8; cnbits -= 8; }
            else if (sym == 16) { run = 271 + CGET(16); cbuf >>= 16; cnbits -= 16; }
            else { run = 65807 + CGET(24); cbuf >>= 24; cnbits -= 24; }
            if (run >= rem) {
                if (run != rem) goto fail_loop;
                len = 0;
                goto exec_tok;
            }
            uint32_t e2 = len_tab[cbuf & seq_mask];
            uint32_t l2 = e2 & 15;
            cbuf >>= l2; cnbits -= l2;
            uint32_t lc = e2 >> 4;
            if (lc < 16) len = lc + 2;
            else {
                uint32_t s = lc - 16;
                int k = 4 + (int)(s >> 1);
                uint32_t bit = s & 1u;
                uint32_t eb = (uint32_t)(k - 1);
                if (eb > 12) goto fail_loop;
                uint32_t extra = CGET(eb);
                cbuf >>= eb; cnbits -= eb;
                len = 2 + ((2u | bit) << (k - 1)) + extra;
            }
            if (len > rem - run) goto fail_loop;
            CREFILL_FAST();
        }
        {
            uint32_t e3 = dist_tab[cbuf & seq_mask];
            uint32_t l3 = e3 & 15;
            cbuf >>= l3; cnbits -= l3;
            uint32_t dsym = e3 >> 4;
            uint32_t d;
            if (dsym >= 7) {
                uint64_t de = dist_de[dsym];
                uint32_t extra = (uint32_t)cbuf & (uint32_t)de;
                uint32_t eb = (uint32_t)(de >> 56);
                cbuf >>= eb; cnbits -= eb;
                d = ((uint32_t)(de >> 32) & 0xffffffu) + extra;
                rhead = (rhead - 1) & 3;
                reps[rhead] = d;
            } else if (dsym >= 4) {
                d = dsym - 3;
                rhead = (rhead - 1) & 3;
                reps[rhead] = d;
            } else if (dsym == 0) {
                d = reps[rhead];
                if (d == 0) goto fail_loop;
            } else {
                uint32_t idx = ((uint32_t)rhead + dsym) & 3;
                d = reps[idx];
                do {
                    reps[idx] = reps[(idx - 1) & 3];
                    idx = (idx - 1) & 3;
                } while (idx != (uint32_t)rhead);
                reps[rhead] = d;
                if (d == 0) goto fail_loop;
            }

            EXEC_LITS(run);
            if (len) {
                const uint8_t *s = (const uint8_t *)((uintptr_t)op - d);
                __asm__ goto("cmp %w0, #16\n\tccmp %w1, #17, #2, hs\n\tccmp %w2, #16, #2, cc\n\tccmp %x3, %x4, #2, cc\n\tccmp %x5, %x6, #2, cc\n\tb.cs %l[slow_]"
                             : : "r"(d), "r"(len), "r"(run), "r"(op), "r"(lim16), "r"(dst), "r"(s) : "cc" : slow_);
                COPY16(op, s);
                goto done_;
            slow_: {
                    if (__builtin_expect((uintptr_t)s < (uintptr_t)dst, 0)) goto fail_loop;
                    uint32_t ep = (uint32_t)(op - dst);
                    copy_match(op, ep, d, len, dst + safe16, dst + safe8);
                }
            done_: ;
                op += len;
                prev = op[-1];
            }
            rem -= run + len;
            continue;
        }
    exec_tok:
        EXEC_LITS(run);
        rem -= run;
    }
    while (rem) {
        CREFILL_FAST();
        uint32_t se = super_tab[cbuf & super_mask];
        uint32_t run, len;
        if (se != 0) {
            run = se & 15;
            len = (se >> 4) & 31;
            uint32_t bits = se >> 9;
            if (run >= rem) {
                if (run != rem) goto fail_loop;
                len = 0;
                goto tail_exec;
            }
            if (len > rem - run) goto fail_loop;
            cbuf >>= bits; cnbits -= bits;
        } else {
            uint32_t e = lt_tab[cbuf & seq_mask];
            uint32_t l = e & 15;
            cbuf >>= l; cnbits -= l;
            uint32_t sym = e >> 4;
            if (sym < 15) run = sym;
            else if (sym == 15) { run = 15 + CGET(8); cbuf >>= 8; cnbits -= 8; }
            else if (sym == 16) { run = 271 + CGET(16); cbuf >>= 16; cnbits -= 16; }
            else { run = 65807 + CGET(24); cbuf >>= 24; cnbits -= 24; }
            if (run >= rem) {
                if (run != rem) goto fail_loop;
                len = 0;
                goto tail_exec;
            }
            uint32_t e2 = len_tab[cbuf & seq_mask];
            uint32_t l2 = e2 & 15;
            cbuf >>= l2; cnbits -= l2;
            uint32_t lc = e2 >> 4;
            if (lc < 16) len = lc + 2;
            else {
                uint32_t s = lc - 16;
                int k = 4 + (int)(s >> 1);
                uint32_t bit = s & 1u;
                uint32_t eb = (uint32_t)(k - 1);
                if (eb > 12) goto fail_loop;
                uint32_t extra = CGET(eb);
                cbuf >>= eb; cnbits -= eb;
                len = 2 + ((2u | bit) << (k - 1)) + extra;
            }
            if (len > rem - run) goto fail_loop;
            CREFILL_FAST();
        }
        {
            uint32_t e3 = dist_tab[cbuf & seq_mask];
            uint32_t l3 = e3 & 15;
            cbuf >>= l3; cnbits -= l3;
            uint32_t dsym = e3 >> 4;
            uint32_t d;
            if (dsym >= 7) {
                uint64_t de = dist_de[dsym];
                uint32_t extra = (uint32_t)cbuf & (uint32_t)de;
                uint32_t eb = (uint32_t)(de >> 56);
                cbuf >>= eb; cnbits -= eb;
                d = ((uint32_t)(de >> 32) & 0xffffffu) + extra;
                rhead = (rhead - 1) & 3;
                reps[rhead] = d;
            } else if (dsym >= 4) {
                d = dsym - 3;
                rhead = (rhead - 1) & 3;
                reps[rhead] = d;
            } else if (dsym == 0) {
                d = reps[rhead];
                if (d == 0) goto fail_loop;
            } else {
                uint32_t idx = ((uint32_t)rhead + dsym) & 3;
                d = reps[idx];
                do {
                    reps[idx] = reps[(idx - 1) & 3];
                    idx = (idx - 1) & 3;
                } while (idx != (uint32_t)rhead);
                reps[rhead] = d;
                if (d == 0) goto fail_loop;
            }

            EXEC_LITS(run);
            if (len) {
                const uint8_t *s = (const uint8_t *)((uintptr_t)op - d);
                if (__builtin_expect((uintptr_t)s < (uintptr_t)dst, 0)) goto fail_loop;
                uint32_t ep = (uint32_t)(op - dst);
                copy_match(op, ep, d, len, dst + safe16, dst + safe8);
                op += len;
                prev = op[-1];
            }
            rem -= run + len;
            continue;
        }
    tail_exec:
        EXEC_LITS(run);
        rem -= run;
    }
    if (cp - cend > (ptrdiff_t)(cnbits >> 3)) goto fail_loop;
    if (lp - lend > (ptrdiff_t)(lnbits >> 3)) goto fail_loop;
    return usize;
fail_loop:
    return (size_t)-1;
#undef CREFILL_FAST
#undef CGET
#undef CGETX
#undef LREFILL
#undef LIT_D
#undef EXEC_LITS
#undef COPY16
}

static __attribute__((noinline)) size_t a3_cmd_loop_huff_nd1_fused2(const A3CmdCtx *c) {
    uint8_t *dst = c->dst;
    uint32_t usize = c->usize, block_off = c->block_off;
    const uint16_t *lt_tab = c->lt_tab, *len_tab = c->len_tab, *dist_tab = c->dist_tab;
    const uint16_t *lit_tab = c->lit_tab;
    const uint16_t *lit_base_b = c->lit_base_b;
    const uint8_t *cp = c->cmdbuf, *cend = cp + c->bit_len;
    const uint8_t *lp = c->litbuf, *lend = lp + c->lit_size;
    const uint8_t *lend8 = lend + 8, *lend128 = lend + 128;
    uint32_t nd = c->nd;
    uint64_t cbuf = 0, lbuf = 0;
    uint32_t cnbits = 0, lnbits = 0;
    {
        uint64_t v;
        memcpy(&v, cp, 8); cbuf = v; cp += 7; cnbits = 56;
        memcpy(&v, lp, 8); lbuf = v; lp += 7; lnbits = 56;
    }
    uint32_t prev = block_off ? dst[block_off - 1] : 0;
    uint32_t reps[4] = { 0, 0, 0, 0 };
    uint64_t rhead = 0;
    const uint32_t seq_mask = A3_SEQ_SIZE - 1;
    uint64_t dist_de[A3_DIST_SYMS];
    for (uint32_t s = 0; s < nd - 7; s++) {
        uint32_t k = 2 + (s >> 1);
        uint32_t bit = s & 1u;
        uint32_t eb = k - 1;
        uint32_t base = (2u | bit) << eb;
        uint32_t mask = (1u << eb) - 1u;
        dist_de[s + 7] = (uint64_t)mask | ((uint64_t)base << 32) | ((uint64_t)eb << 56);
    }
    uint16_t super_tab[512];
    uint32_t super_n = (c->bit_len >= 4096) ? 512u : 256u;
    uint32_t super_mask = super_n - 1u;
    uint32_t super_maxbits = (super_n == 512u) ? 9u : 8u;
    a3_build_super_tab(super_tab, super_n, super_maxbits, lt_tab, len_tab);
    uint8_t *op = dst + block_off;
    uint32_t rem = usize;
    uint32_t safe16 = usize >= 15 ? usize - 15 : 0;
    uint32_t safe8 = usize >= 7 ? usize - 7 : 0;
    const uint8_t *lim16 = dst + safe16;
#define CREFILL_FAST() do { uint64_t v_; memcpy(&v_, cp, 8); cbuf |= v_ << cnbits; cp += (63 - cnbits) >> 3; cnbits |= 56; } while (0)
#define CGET(n) ((uint32_t)(cbuf & ((1ull << (n)) - 1ull)))
#define CGETX(eb) CGET(eb)
#define LREFILL() do { if (lp > lend8) lp = lend128; uint64_t v_; memcpy(&v_, lp, 8); lbuf |= v_ << lnbits; lp += (63 - lnbits) >> 3; lnbits |= 56; } while (0)
#if defined(__aarch64__)
#define COPY16(dst_, src_) do { uint64_t a_, b_; __asm__ volatile("ldp %0, %1, [%3]\n\tstp %0, %1, [%2]" : "=&r"(a_), "=&r"(b_) : "r"(dst_), "r"(src_) : "memory"); } while (0)
#else
#define COPY16(dst_, src_) do { memcpy((dst_), (src_), 8); memcpy((dst_) + 8, (src_) + 8, 8); } while (0)
#endif
#define LIT_D() do { \
        uint32_t le_ = lit_tab[(uint32_t)lit_base_b[prev] + (uint32_t)(lbuf & 511)]; \
        uint32_t ll_ = le_ & 15; \
        lbuf >>= ll_; lnbits -= ll_; \
        uint32_t s_ = le_ >> 4; \
        *op++ = (uint8_t)s_; \
        prev = s_; \
    } while (0)
#define EXEC_LITS(run_) do { \
        uint32_t r_ = (run_); \
        if (r_ >= 4) { \
            LREFILL(); LIT_D(); LIT_D(); LIT_D(); LIT_D(); r_ -= 4; \
            while (r_ >= 4) { LREFILL(); LIT_D(); LIT_D(); LIT_D(); LIT_D(); r_ -= 4; } \
        } \
        if (r_ & 2) { LREFILL(); LIT_D(); LIT_D(); } \
        if (r_ & 1) { LREFILL(); LIT_D(); } \
    } while (0)
    while (rem >= 32) {
        CREFILL_FAST();
        uint32_t se = super_tab[cbuf & super_mask];
        uint32_t run, len;
        if (__builtin_expect(se != 0, 1)) {
            run = se & 15;
            len = (se >> 4) & 31;
            uint32_t bits = se >> 9;
            cbuf >>= bits; cnbits -= bits;
        } else {
            uint32_t e = lt_tab[cbuf & seq_mask];
            uint32_t l = e & 15;
            cbuf >>= l; cnbits -= l;
            uint32_t sym = e >> 4;
            if (sym < 15) run = sym;
            else if (sym == 15) { run = 15 + CGET(8); cbuf >>= 8; cnbits -= 8; }
            else if (sym == 16) { run = 271 + CGET(16); cbuf >>= 16; cnbits -= 16; }
            else { run = 65807 + CGET(24); cbuf >>= 24; cnbits -= 24; }
            if (run >= rem) {
                if (run != rem) goto fail_loop;
                len = 0;
                goto exec_tok;
            }
            uint32_t e2 = len_tab[cbuf & seq_mask];
            uint32_t l2 = e2 & 15;
            cbuf >>= l2; cnbits -= l2;
            uint32_t lc = e2 >> 4;
            if (lc < 16) len = lc + 2;
            else {
                uint32_t s = lc - 16;
                int k = 4 + (int)(s >> 1);
                uint32_t bit = s & 1u;
                uint32_t eb = (uint32_t)(k - 1);
                if (eb > 12) goto fail_loop;
                uint32_t extra = CGET(eb);
                cbuf >>= eb; cnbits -= eb;
                len = 2 + ((2u | bit) << (k - 1)) + extra;
            }
            if (len > rem - run) goto fail_loop;
            CREFILL_FAST();
        }
        {
            uint32_t e3 = dist_tab[cbuf & seq_mask];
            uint32_t l3 = e3 & 15;
            cbuf >>= l3; cnbits -= l3;
            uint32_t dsym = e3 >> 4;
            uint32_t d;
            if (dsym >= 7) {
                uint64_t de = dist_de[dsym];
                uint32_t extra = (uint32_t)cbuf & (uint32_t)de;
                uint32_t eb = (uint32_t)(de >> 56);
                cbuf >>= eb; cnbits -= eb;
                d = ((uint32_t)(de >> 32) & 0xffffffu) + extra;
                rhead = (rhead - 1) & 3;
                reps[rhead] = d;
            } else if (dsym >= 4) {
                d = dsym - 3;
                rhead = (rhead - 1) & 3;
                reps[rhead] = d;
            } else if (dsym == 0) {
                d = reps[rhead];
                if (d == 0) goto fail_loop;
            } else {
                uint32_t idx = ((uint32_t)rhead + dsym) & 3;
                d = reps[idx];
                do {
                    reps[idx] = reps[(idx - 1) & 3];
                    idx = (idx - 1) & 3;
                } while (idx != (uint32_t)rhead);
                reps[rhead] = d;
                if (d == 0) goto fail_loop;
            }

            EXEC_LITS(run);
            if (len) {
                const uint8_t *s = (const uint8_t *)((uintptr_t)op - d);
                __asm__ goto("cmp %w0, #16\n\tccmp %w1, #17, #2, hs\n\tccmp %w2, #16, #2, cc\n\tccmp %x3, %x4, #2, cc\n\tccmp %x5, %x6, #2, cc\n\tb.cs %l[slow_]"
                             : : "r"(d), "r"(len), "r"(run), "r"(op), "r"(lim16), "r"(dst), "r"(s) : "cc" : slow_);
                COPY16(op, s);
                goto done_;
            slow_: {
                    if (__builtin_expect((uintptr_t)s < (uintptr_t)dst, 0)) goto fail_loop;
                    uint32_t ep = (uint32_t)(op - dst);
                    copy_match(op, ep, d, len, dst + safe16, dst + safe8);
                }
            done_: ;
                op += len;
                prev = op[-1];
            }
            rem -= run + len;
            continue;
        }
    exec_tok:
        EXEC_LITS(run);
        rem -= run;
    }
    while (rem) {
        CREFILL_FAST();
        uint32_t se = super_tab[cbuf & super_mask];
        uint32_t run, len;
        if (se != 0) {
            run = se & 15;
            len = (se >> 4) & 31;
            uint32_t bits = se >> 9;
            if (run >= rem) {
                if (run != rem) goto fail_loop;
                len = 0;
                goto tail_exec;
            }
            if (len > rem - run) goto fail_loop;
            cbuf >>= bits; cnbits -= bits;
        } else {
            uint32_t e = lt_tab[cbuf & seq_mask];
            uint32_t l = e & 15;
            cbuf >>= l; cnbits -= l;
            uint32_t sym = e >> 4;
            if (sym < 15) run = sym;
            else if (sym == 15) { run = 15 + CGET(8); cbuf >>= 8; cnbits -= 8; }
            else if (sym == 16) { run = 271 + CGET(16); cbuf >>= 16; cnbits -= 16; }
            else { run = 65807 + CGET(24); cbuf >>= 24; cnbits -= 24; }
            if (run >= rem) {
                if (run != rem) goto fail_loop;
                len = 0;
                goto tail_exec;
            }
            uint32_t e2 = len_tab[cbuf & seq_mask];
            uint32_t l2 = e2 & 15;
            cbuf >>= l2; cnbits -= l2;
            uint32_t lc = e2 >> 4;
            if (lc < 16) len = lc + 2;
            else {
                uint32_t s = lc - 16;
                int k = 4 + (int)(s >> 1);
                uint32_t bit = s & 1u;
                uint32_t eb = (uint32_t)(k - 1);
                if (eb > 12) goto fail_loop;
                uint32_t extra = CGET(eb);
                cbuf >>= eb; cnbits -= eb;
                len = 2 + ((2u | bit) << (k - 1)) + extra;
            }
            if (len > rem - run) goto fail_loop;
            CREFILL_FAST();
        }
        {
            uint32_t e3 = dist_tab[cbuf & seq_mask];
            uint32_t l3 = e3 & 15;
            cbuf >>= l3; cnbits -= l3;
            uint32_t dsym = e3 >> 4;
            uint32_t d;
            if (dsym >= 7) {
                uint64_t de = dist_de[dsym];
                uint32_t extra = (uint32_t)cbuf & (uint32_t)de;
                uint32_t eb = (uint32_t)(de >> 56);
                cbuf >>= eb; cnbits -= eb;
                d = ((uint32_t)(de >> 32) & 0xffffffu) + extra;
                rhead = (rhead - 1) & 3;
                reps[rhead] = d;
            } else if (dsym >= 4) {
                d = dsym - 3;
                rhead = (rhead - 1) & 3;
                reps[rhead] = d;
            } else if (dsym == 0) {
                d = reps[rhead];
                if (d == 0) goto fail_loop;
            } else {
                uint32_t idx = ((uint32_t)rhead + dsym) & 3;
                d = reps[idx];
                do {
                    reps[idx] = reps[(idx - 1) & 3];
                    idx = (idx - 1) & 3;
                } while (idx != (uint32_t)rhead);
                reps[rhead] = d;
                if (d == 0) goto fail_loop;
            }

            EXEC_LITS(run);
            if (len) {
                const uint8_t *s = (const uint8_t *)((uintptr_t)op - d);
                if (__builtin_expect((uintptr_t)s < (uintptr_t)dst, 0)) goto fail_loop;
                uint32_t ep = (uint32_t)(op - dst);
                copy_match(op, ep, d, len, dst + safe16, dst + safe8);
                op += len;
                prev = op[-1];
            }
            rem -= run + len;
            continue;
        }
    tail_exec:
        EXEC_LITS(run);
        rem -= run;
    }
    if (cp - cend > (ptrdiff_t)(cnbits >> 3)) goto fail_loop;
    if (lp - lend > (ptrdiff_t)(lnbits >> 3)) goto fail_loop;
    return usize;
fail_loop:
    return (size_t)-1;
#undef CREFILL_FAST
#undef CGET
#undef CGETX
#undef LREFILL
#undef LIT_D
#undef EXEC_LITS
#undef COPY16
}

static __attribute__((noinline)) size_t a3_cmd_loop_v2(const A3CmdCtx *c) {
    uint8_t *dst = c->dst;
    uint32_t usize = c->usize, block_off = c->block_off;
    const uint16_t *lt_tab = c->lt_tab, *len_tab = c->len_tab, *dist_tab = c->dist_tab;
    const uint16_t *lit_tab = c->lit_tab;
    const uint8_t *lit_ctx_lut = c->lit_ctx_lut;
    const uint32_t *lit_off = c->lit_off, *lit_mask_ctx = c->lit_mask_ctx;
    const uint32_t *lit_sec_off = c->lit_sec_off, *lit_sec_shift = c->lit_sec_shift;
    const uint8_t *cmap = c->cmap;
    const uint8_t *ctx_map = c->ctx_map;
    const uint64_t *lit_info_b = c->lit_info_b;
    const uint64_t *lit_info_raw = c->lit_info_raw;
    const uint8_t *cp = c->cmdbuf, *cend = cp + c->bit_len;
    const uint8_t *lp = c->litbuf, *lend = lp + c->lit_size;
    uint32_t ndctx = c->ndctx, fine = c->fine;
    uint32_t raw_sel = c->raw_sel;
    uint32_t runctx_mode = c->runctx_mode, lenctx_mode = c->lenctx_mode;
    uint32_t nd = c->nd, ru = c->ru;
    R3Dec rd_run = c->rd_run, rd_len = c->rd_len, rd_dist = c->rd_dist;
    const uint32_t *rt_run = c->rt_run, *rt_len = c->rt_len, *rt_dist = c->rt_dist;
    uint64_t cbuf = 0, lbuf = 0;
    uint32_t cnbits = 0, lnbits = 0;
    {
        uint64_t v;
        memcpy(&v, cp, 8);
        cbuf |= v << cnbits;
        cp += (63 - cnbits) >> 3;
        cnbits |= 56;
        memcpy(&v, lp, 8);
        lbuf |= v << lnbits;
        lp += (63 - lnbits) >> 3;
        lnbits |= 56;
    }
    uint32_t outpos = 0, prev = block_off ? dst[block_off - 1] : 0;
    uint32_t prev2 = block_off > 1 ? dst[block_off - 2] : 0;
    uint32_t reps[4] = { 0, 0, 0, 0 };
    uint32_t rhead = 0;
    uint32_t prev_len = 0, prev_type = 0, prev_runlen = 0, prev_pdb = 0;
    const uint32_t seq_mask = A3_SEQ_SIZE - 1;
    uint32_t dist_base_tab[A3_DIST_SYMS];
    uint8_t dist_eb_tab[A3_DIST_SYMS];
    for (uint32_t s = 0; s < nd - 7; s++) {
        if (!(fine & 1)) {
            uint32_t k = 2 + (s >> 1);
            uint32_t bit = s & 1u;
            dist_base_tab[s] = (2u | bit) << (k - 1);
            dist_eb_tab[s] = (uint8_t)(k - 1);
        } else {
            uint32_t k = 2 + (s >> 2);
            uint32_t idx = s & 3u;
            dist_base_tab[s] = (4u | idx) << (k - 2);
            dist_eb_tab[s] = (uint8_t)(k - 2);
        }
    }
    A3Tok tok_arr[A3_CHUNK + 4];
    uint32_t tick = 64;
    int done = (usize == 0);
    A3LitState ls = { lbuf, lnbits, lp, lend, prev, prev2, 0 };
    if (c->lit_adapt) {
        ls.lit_adapt = 1;
        ls.aprob = c->aprob;
        ls.arc_range = 0xFFFFFFFFu;
        ls.arc_code = 0;
        ls.arc_p = c->litbuf;
        for (int ai = 0; ai < 5; ai++) ls.arc_code = (ls.arc_code << 8) | *ls.arc_p++;
    }
    uint32_t gbase = block_off;
#define CREFILL_FAST() do { uint64_t v_; memcpy(&v_, cp, 8); cbuf |= v_ << cnbits; cp += (63 - cnbits) >> 3; cnbits |= 56; } while (0)
#define CGET(n) ((uint32_t)(cbuf & ((1ull << (n)) - 1ull)))
    while (!done) {
        uint32_t chunk_start = gbase + outpos;
        uint32_t ntok = 0;
        while (ntok < A3_CHUNK && outpos < usize) {
            uint32_t run_ctx;
            if (runctx_mode == 4) run_ctx = lc16(prev_len) + (prev_runlen > 0 ? 16u : 0u);
            else run_ctx = runctx_of(prev_len, prev_type, prev_runlen, runctx_mode, 2);
            CREFILL_FAST();
            uint32_t sym;
            if (ru & 1) sym = r3_dec_sym(&rd_run, rt_run + (size_t)run_ctx * A3_RANS_M);
            else {
                uint32_t e = lt_tab[(run_ctx << 9) | (uint32_t)(cbuf & seq_mask)];
                uint32_t l = e & 15;
                cbuf >>= l; cnbits -= l;
                sym = e >> 4;
            }
            uint32_t run;
            if (sym < 15) run = sym;
            else if (sym == 15) { run = 15 + CGET(8); cbuf >>= 8; cnbits -= 8; }
            else if (sym == 16) { run = 271 + CGET(16); cbuf >>= 16; cnbits -= 16; }
            else { run = 65807 + CGET(24); cbuf >>= 24; cnbits -= 24; }
            uint32_t rem = (uint32_t)usize - outpos;
            if (run >= rem) {
                if (run != rem) goto fail_loop;
                tok_arr[ntok++] = (A3Tok){ run, 0, 0 };
                outpos += run;
                break;
            }
            uint32_t len_ctx;
            if (lenctx_mode == 4) len_ctx = lc16(prev_len) + (run > 0 ? 16u : 0u);
            else if (lenctx_mode == 5) len_ctx = lc16(prev_len) + (run > 0 ? 16u : 0u) + (prev_runlen > 0 ? 32u : 0u);
            else len_ctx = lenctx_of(prev_len, prev_type, run, prev_runlen, lenctx_mode, 2);
            uint32_t lc;
            if (ru & 2) lc = r3_dec_sym(&rd_len, rt_len + (size_t)len_ctx * A3_RANS_M);
            else {
                uint32_t e2 = len_tab[(len_ctx << 9) | (uint32_t)(cbuf & seq_mask)];
                uint32_t l2 = e2 & 15;
                cbuf >>= l2; cnbits -= l2;
                lc = e2 >> 4;
            }
            uint32_t len;
            if (lc < 16) len = lc + 2;
            else if (!(fine & 1)) {
                uint32_t s = lc - 16;
                int k = 4 + (int)(s >> 1);
                uint32_t bit = s & 1u;
                uint32_t eb = (uint32_t)(k - 1);
                if (eb > 12) goto fail_loop;
                uint32_t extra = CGET(eb);
                cbuf >>= eb; cnbits -= eb;
                len = 2 + ((2u | bit) << (k - 1)) + extra;
            } else {
                uint32_t s = lc - 16;
                int k = 4 + (int)(s >> 2);
                uint32_t idx = s & 3u;
                uint32_t eb = (uint32_t)(k - 2);
                if (eb > 12) goto fail_loop;
                uint32_t extra = CGET(eb);
                cbuf >>= eb; cnbits -= eb;
                len = 2 + ((4u | idx) << (k - 2)) + extra;
            }
            if (len > rem - run) goto fail_loop;
            if (cnbits < 40) CREFILL_FAST();
            uint32_t dc;
            if (ndctx == 64) {
                dc = a3_dbase(len) + (run > 0 ? 4u : 0u) + (lc8(prev_len) << 3);
            } else if (ndctx == 32) {
                dc = a3_dbase(len) + (run > 0 ? 4u : 0u) + (prev_len <= 4 ? 0u : prev_len <= 8 ? 8u : prev_len <= 16 ? 16u : 24u);
            } else {
                dc = dctx_of2(len, run, prev_len, ndctx, 2, prev_pdb);
                if (dc >= ndctx) dc = ndctx - 1;
            }
            uint32_t dsym;
            if (ru & 4) dsym = r3_dec_sym(&rd_dist, rt_dist + (size_t)dc * A3_RANS_M);
            else {
                uint32_t e3 = dist_tab[(dc << 9) | (uint32_t)(cbuf & seq_mask)];
                uint32_t l3 = e3 & 15;
                cbuf >>= l3; cnbits -= l3;
                dsym = e3 >> 4;
            }
            uint32_t d;
            if (dsym >= 7) {
                uint32_t slot = dsym - 7;
                if (slot >= nd - 7) goto fail_loop;
                uint32_t eb = dist_eb_tab[slot];
                uint32_t extra = CGET(eb);
                cbuf >>= eb; cnbits -= eb;
                d = dist_base_tab[slot] + extra;
                rhead = (rhead - 1) & 3;
                reps[rhead] = d;
                prev_type = 1;
            } else if (dsym >= 4) {
                d = dsym - 3;
                rhead = (rhead - 1) & 3;
                reps[rhead] = d;
                prev_type = 1;
            } else {
                uint32_t idx = (rhead + dsym) & 3;
                d = reps[idx];
                while (idx != rhead) {
                    reps[idx] = reps[(idx - 1) & 3];
                    idx = (idx - 1) & 3;
                }
                reps[rhead] = d;
                if (d == 0) goto fail_loop;
                prev_type = 2;
            }
            uint32_t limit = outpos + run + block_off;
            if (d > limit) goto fail_loop;
            tok_arr[ntok++] = (A3Tok){ run, len, d };
            outpos += run + len;
            prev_len = len;
            prev_runlen = run;
            if (ndctx > 64) prev_pdb = pdb_of(dsym);
            if (--tick == 0) {
                tick = 64;
                if (cp > cend + 64) goto fail_loop;
            }
        }
        if (outpos == usize) done = 1;
        tok_arr[ntok] = (A3Tok){ 0, 0, 0 };
        tok_arr[ntok + 1] = (A3Tok){ 0, 0, 0 };
        tok_arr[ntok + 2] = (A3Tok){ 0, 0, 0 };
        {
            a3_exec_chunk(dst, chunk_start, ntok, tok_arr, &ls, lit_tab, lit_ctx_lut,
                          lit_off, lit_mask_ctx, lit_sec_off, lit_sec_shift, gbase + (uint32_t)usize,
                          raw_sel, ctx_map, lit_info_b, lit_info_raw,
                          c->lit_sh, c->lit_mode, c->lit_base_b);
            if (c->lit_adapt) lp = ls.arc_p;
            else { lp = ls.lp; lnbits = ls.lnbits; lbuf = ls.lbuf; }
            prev = ls.prev; prev2 = ls.prev2;
        }
        if (!c->lit_adapt && lp > lend + 64) goto fail_loop;
    }
    if (cp - cend > (ptrdiff_t)(cnbits >> 3)) goto fail_loop;
    if (c->lit_adapt) { if (lp > lend) goto fail_loop; }
    else if (lp - lend > (ptrdiff_t)(lnbits >> 3)) goto fail_loop;
    if (ru & 1) { if (rd_run.err || rd_run.x != A3_RANS_L || rd_run.p != rd_run.end) goto fail_loop; }
    if (ru & 2) { if (rd_len.err || rd_len.x != A3_RANS_L || rd_len.p != rd_len.end) goto fail_loop; }
    if (ru & 4) { if (rd_dist.err || rd_dist.x != A3_RANS_L || rd_dist.p != rd_dist.end) goto fail_loop; }
    return usize;
fail_loop:
    return (size_t)-1;
#undef CREFILL_FAST
#undef CGET
}

static size_t decompress_block_impl(const uint8_t *src, size_t csize, uint8_t *dst, size_t usize, uint32_t block_off, uint8_t *scratch, size_t scratch_cap,
                                    uint8_t *cmap, uint8_t *ctx_map, uint64_t *lit_info_raw) {
    if (csize < 7) return (size_t)-1;
    uint32_t ver = (src[0]) & 3u;
    if (ver != 3u && ver != 1u && ver != 2u) return (size_t)-1;
    if (ver == 1u && csize < 9) return (size_t)-1;
    if (ver == 2u && csize < 11) return (size_t)-1;
    A3Cfg cfg;
    memset(&cfg, 0, sizeof cfg);
    cfg.variant = ver == 2u ? 2u : (ver == 1u ? 1u : 0u);
    uint32_t flags = src[1];
    uint32_t flags2 = src[6];
    int lit_adapt = 0;
    if (ver == 2u) {
        cfg.nctx_log2 = (src[0] >> 2) & 15u;
        cfg.ndctx = src[7];
        cfg.raw_sel = src[2];
        cfg.ntables = (uint16_t)src[8] + 1u;
        cfg.ctx_fixed = flags & 1;
        cfg.fine = (flags >> 1) & 3;
        cfg.lit_bits_sel = (flags >> 3) & 3;
        cfg.lenctx_mode = (flags >> 5) & 7;
        cfg.runctx_mode = src[9] & 7;
        cfg.shared_bm = 1;
        if (flags2 & ~(1u | 2u | 4u | 8u | 16u | 0x20u | 0x40u | 0x80u)) return (size_t)-1;
        if ((flags2 & 2u) && (flags2 & 8u)) return (size_t)-1;
        if ((flags2 & 0x80u) && (flags2 & (2u | 8u))) return (size_t)-1;
        if (cfg.nctx_log2 > 8u || cfg.ndctx < 1 || cfg.ndctx > A3_MAX_DCTX ||
            cfg.lit_bits_sel > 3 || cfg.lenctx_mode > 5 || cfg.runctx_mode > 4 ||
            cfg.raw_sel > 59) return (size_t)-1;
        if ((flags2 & 0x40u) && (cfg.raw_sel != 33 || cfg.nctx_log2 > 6 || (flags2 & (2u | 8u | 0x80u)))) return (size_t)-1;
        lit_adapt = (flags2 & 0x40u) != 0;
    } else {
        cfg.nctx_log2 = (src[0] >> 2) & 7u;
        cfg.ndctx = ((src[0] >> 5) & 7u) + 1u;
        cfg.ctx_fixed = flags & 1;
        cfg.fine = (flags >> 1) & 1;
        if (flags2 & ~(1u | 2u | 4u | 8u | 16u | 0x20u | 0x40u | 0x80u)) return (size_t)-1;
        if ((flags2 & 2u) && (flags2 & 8u)) return (size_t)-1;
        if ((flags2 & 0x80u) && (flags2 & (2u | 8u))) return (size_t)-1;
        cfg.fine |= (uint8_t)(((flags2 >> 5) & 1u) << 1);
        uint32_t raw_hi = (flags2 >> 6) & 1u;
        if (cfg.fine > 3) return (size_t)-1;
        cfg.shared_bm = 1;
        cfg.lit_bits_sel = (flags >> 2) & 3;
        cfg.lenctx_mode = (flags >> 4) & 3;
        cfg.runctx_mode = (flags >> 6) & 3;
        cfg.raw_sel = (uint8_t)((src[2] & 15u) | (raw_hi << 4));
        cfg.ntables = (uint8_t)((src[2] >> 4) + 1u);
        if (ver == 1u) {
            cfg.raw_sel = src[7];
            cfg.ntables = src[8];
        }
        if (cfg.nctx_log2 > (ver == 1u ? 6u : 4u) || cfg.ndctx < 1 || cfg.ndctx > A3_MAX_DCTX ||
            cfg.lit_bits_sel > 3 || cfg.lenctx_mode > 2 || cfg.runctx_mode > 2 ||
            cfg.raw_sel > 31) return (size_t)-1;
    }
    if (cfg.raw_sel == 1 && (!cfg.ctx_fixed || cfg.nctx_log2 > 4)) return (size_t)-1;
    if (cfg.ntables > (1u << cfg.nctx_log2)) return (size_t)-1;
    if (!cfg.shared_bm) return (size_t)-1;
    uint32_t rb = a3_raw_bits(cfg.raw_sel);
    if (cfg.nctx_log2 > rb) return (size_t)-1;
    uint32_t nctx = 1u << cfg.nctx_log2;
    uint32_t nl = a3_len_syms(&cfg), nd = a3_dist_syms(&cfg);
    uint32_t lit_bits = 9u + cfg.lit_bits_sel;
    uint32_t lit_mask = (1u << lit_bits) - 1u;
    uint32_t cmd_size = (uint32_t)src[3] | ((uint32_t)src[4] << 8);
    uint32_t ru = src[5];
    if (ru > 7) return (size_t)-1;
    const uint8_t *p = src + (ver == 2u ? 11 : (ver == 1u ? 9 : 7));
    const uint8_t *end = src + csize;
    if (cmd_size == 0xFFFFu) {
        if ((size_t)(end - p) < 4) return (size_t)-1;
        cmd_size = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
        p += 4;
    }
    uint32_t rsz[3] = { 0, 0, 0 };
    uint32_t sum_rsz = 0;
    for (int st = 0; st < 3; st++) {
        if (!(ru & (1u << st))) continue;
        if (hdr_get_u32(&p, end, &rsz[st])) return (size_t)-1;
        if (rsz[st] < 4) return (size_t)-1;
        sum_rsz += rsz[st];
    }
    if (sum_rsz > cmd_size) return (size_t)-1;
    uint32_t nrunctx = a3_nrunctx(&cfg);
    uint32_t nlenctx = a3_nlenctx(&cfg);
    int pad_lit = (lit_bits == 9 && csize > cmd_size);
    uint32_t bit_len_early = cmd_size - sum_rsz;
    int fused27_ok = (cfg.variant != 2 && cfg.fine == 0 && cfg.ndctx == 1 && cfg.runctx_mode == 0 && cfg.lenctx_mode == 0 && cfg.raw_sel == 27 && cfg.lit_bits_sel == 0 && pad_lit && bit_len_early >= 512 && ru == 0);
    uint32_t lit_sh = 0, lit_mode = 0;
    if (pad_lit && (cfg.raw_sel <= 2 || cfg.raw_sel == 22)) {
        uint32_t rb2 = a3_raw_bits(cfg.raw_sel);
        uint32_t sh2 = rb2 - cfg.nctx_log2;
        if (cfg.raw_sel == 1) {
            lit_mode = 2;
        } else if (cfg.ntables == nctx && cfg.ctx_fixed) {
            if (cfg.raw_sel == 22) {
                lit_mode = 3;
                lit_sh = 0;
            } else {
                lit_mode = 1;
                lit_sh = cfg.raw_sel == 0 ? sh2 + 2 : sh2;
            }
        } else {
            lit_mode = 2;
        }
    }
    uint8_t lit_ctx_lut[256];
    memset(cmap, 0, 256);
    memset(lit_ctx_lut, 0, sizeof lit_ctx_lut);
    uint32_t cmb = raw_cmap_bytes(&cfg);
    if (cmb) {
        uint32_t raw_size = a3_raw_size(cfg.raw_sel);
        if ((flags2 & 4u) || (cfg.variant == 2 && (flags2 & 32u))) {
            int cmap_cond = cfg.variant == 2 && (flags2 & 32u) && !(flags2 & 4u);
            uint16_t cfreq[A3_MAX_NCTX];
            memset(cfreq, 0, sizeof cfreq);
            HBR rc = { p, end, 0, 0, 0, 0 };
            uint64_t bm = 0;
            for (uint32_t c = 0; c < nctx; c++) {
                bm |= (uint64_t)(hbr_peek(&rc, 1) & 1u) << c;
                hbr_skip(&rc, 1);
            }
            uint32_t used = (uint32_t)__builtin_popcountll(bm), fsum = 0;
            for (uint32_t c = 0; c < nctx; c++) {
                if (!(bm & ((uint64_t)1 << c))) continue;
                uint32_t f = hbr_peek(&rc, A3_RANS_BITS); hbr_skip(&rc, A3_RANS_BITS);
                if (!f) f = (used == 1) ? A3_RANS_M : 0;
                if (!f || f > A3_RANS_M) return (size_t)-1;
                cfreq[c] = (uint16_t)f; fsum += f;
            }
            if (rc.err || fsum != A3_RANS_M) return (size_t)-1;
            p += (size_t)((rc.bitpos + 7) / 8);
            if (p > end) return (size_t)-1;
            if ((size_t)(end - p) < 2) return (size_t)-1;
            uint32_t lsz = (uint32_t)p[0] | ((uint32_t)p[1] << 8);
            p += 2;
            if (lsz < 4 || (size_t)(end - p) < lsz) return (size_t)-1;
            uint32_t rl_tab[A3_RANS_M];
            r3_tab_build(rl_tab, cfreq, (int)nctx);
            R3Dec rd;
            rd.x = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
            rd.p = p + 4; rd.end = p + lsz; rd.err = 0;
            uint32_t pv = 0;
            for (uint32_t i = 0; i < raw_size; i++) {
                uint32_t ds = r3_dec_sym(&rd, rl_tab);
                if (rd.err || ds >= nctx) return (size_t)-1;
                uint32_t base = pv;
                if (cmap_cond) {
                    uint32_t pp = a3_cmap_parent(cfg.raw_sel, i);
                    base = pp != i ? cmap[pp] : 0;
                }
                uint32_t v = (base + ds) % nctx;
                cmap[i] = (uint8_t)v;
                pv = v;
            }
            if (rd.err || rd.x != A3_RANS_L || rd.p != rd.end) return (size_t)-1;
            p += lsz;
        } else {
            if ((size_t)(end - p) < cmb) return (size_t)-1;
            HBR rc = { p, end, 0, 0, 0, 0 };
            for (uint32_t i = 0; i < raw_size; i++) {
                uint32_t v = hbr_peek(&rc, cfg.nctx_log2);
                hbr_skip(&rc, cfg.nctx_log2);
                cmap[i] = (uint8_t)v;
                if (v >= nctx) return (size_t)-1;
            }
            if (rc.err) return (size_t)-1;
            p += cmb;
        }
    }
    int fused1 = (cfg.fine == 0 && cfg.ndctx == 1 && cfg.runctx_mode == 0 && cfg.lenctx_mode == 0 &&
                  cfg.raw_sel == 2 && lit_mode == 1 && cmd_size - sum_rsz >= 512);
    int fused3 = (cfg.fine == 0 && cfg.ndctx == 1 && cfg.runctx_mode == 0 && cfg.lenctx_mode == 0 &&
                  cfg.raw_sel == 22 && lit_mode == 3 && cmd_size - sum_rsz >= 512);
    if (!fused1 && !fused3) {
        if (cfg.raw_sel == 1) {
            uint32_t sh = 4 - cfg.nctx_log2;
            for (uint32_t b = 0; b < 256; b++) lit_ctx_lut[b] = (uint8_t)(byte_class(b) >> sh);
        } else if (cfg.raw_sel == 22) {
            for (uint32_t b = 0; b < 256; b++) lit_ctx_lut[b] = (uint8_t)((b >> 5) & 3u);
        } else if (cfg.raw_sel <= 2) {
            uint32_t sh = rb - cfg.nctx_log2;
            for (uint32_t b = 0; b < 256; b++) {
                uint32_t raw_b = cfg.raw_sel == 0 ? (b >> 2) : b;
                lit_ctx_lut[b] = (cfg.nctx_log2 == 0) ? 0u : (cfg.ctx_fixed ? (uint8_t)(raw_b >> sh) : cmap[raw_b]);
            }
        }
    }
    uint8_t litrun_len[A3_MAX_RUNCTX][A3_LITRUN_SYMS], len_len[A3_MAX_LENCTX][A3_LEN_SYMS];
    uint8_t dist_len[A3_MAX_DCTX][A3_DIST_SYMS];
    uint16_t run_freq[A3_MAX_RUNCTX][A3_LITRUN_SYMS], len_freq[A3_MAX_LENCTX][A3_LEN_SYMS];
    uint16_t dist_freq[A3_MAX_DCTX][A3_DIST_SYMS];
    if (ru & 1) memset(run_freq, 0, sizeof run_freq);
    if (ru & 2) memset(len_freq, 0, sizeof len_freq);
    if (ru & 4) memset(dist_freq, 0, sizeof dist_freq);
    uint32_t nt = cfg.ntables;
    uint8_t bm[32];
    uint32_t bm_M = 0;
    uint8_t bm_idx[256];
    if (flags2 & 1u) memset(bm, 0xFF, 32);
    else if (flags2 & 16u) {
        if ((size_t)(end - p) < 2) return (size_t)-1;
        uint32_t lo = p[0], hi = p[1];
        p += 2;
        if (hi < lo) return (size_t)-1;
        uint32_t span = hi - lo + 1;
        uint32_t rb = (span + 7) / 8;
        if ((size_t)(end - p) < rb) return (size_t)-1;
        memset(bm, 0, 32);
        for (uint32_t k = 0; k < span; k++)
            if (p[k >> 3] & (1u << (k & 7))) {
                uint32_t i = lo + k;
                bm[i >> 3] |= (uint8_t)(1u << (i & 7));
            }
        p += rb;
    } else {
        if ((size_t)(end - p) < 32) return (size_t)-1;
        memcpy(bm, p, 32);
        p += 32;
    }
    {
        uint32_t M = 0;
        for (int w = 0; w < 4; w++) {
            uint64_t x;
            memcpy(&x, bm + w * 8, 8);
            while (x) {
                int b = __builtin_ctzll(x);
                bm_idx[M++] = (uint8_t)(w * 64 + b);
                x &= x - 1;
            }
        }
        bm_M = M;
    }
    if ((size_t)(end - p) < 5) return (size_t)-1;
    uint8_t lc_len[12];
    {
        HBR rl = { p, end, 0, 0, 0, 0 };
        for (int v = 0; v < 12; v++) { lc_len[v] = (uint8_t)hbr_peek(&rl, 3); hbr_skip(&rl, 3); }
        p += 5;
    }
    uint16_t lctab[128];
    if (hdec_build(lctab, 7, lc_len, 12)) return (size_t)-1;
    uint8_t tablen[A3_MAX_NCTX][256];
    memset(tablen, 0, (size_t)nt * 256);
    uint8_t tused[A3_MAX_NCTX][256];
    uint16_t tused_n[A3_MAX_NCTX];
    memset(tused_n, 0, sizeof tused_n);
#define SET_TAB(k_, i_, v_) do { \
        uint32_t vv_ = (uint32_t)(v_); \
        tablen[(k_)][(i_)] = (uint8_t)vv_; \
        if (vv_) { lit_bl[(k_)][vv_]++; if (vv_ > lit_mx[(k_)]) lit_mx[(k_)] = (uint8_t)vv_; tused[(k_)][tused_n[(k_)]++] = (uint8_t)(i_); } \
    } while (0)
#define SET_TAB_NZ(k_, i_, v_) do { \
        uint32_t vv_ = (uint32_t)(v_); \
        tablen[(k_)][(i_)] = (uint8_t)vv_; \
        lit_bl[(k_)][vv_]++; if (vv_ > lit_mx[(k_)]) lit_mx[(k_)] = (uint8_t)vv_; \
        tused[(k_)][tused_n[(k_)]++] = (uint8_t)(i_); \
    } while (0)
    uint16_t lit_bl[A3_MAX_NCTX][16];
    uint8_t lit_mx[A3_MAX_NCTX];
    memset(lit_bl, 0, sizeof lit_bl);
    memset(lit_mx, 0, sizeof lit_mx);
    {
        HBR r = { p, end, 0, 0, 0, 0 };
        if (!(ru & 1))
            for (uint32_t c = 0; c < nrunctx; c++)
                for (uint32_t i = 0; i < A3_LITRUN_SYMS; i++) {
                    uint32_t le = hbr_get_sym(&r, lctab);
                    uint32_t v = le >> 4;
                    if (v > 9) return (size_t)-1;
                    litrun_len[c][i] = (uint8_t)v;
                }
        if (!(ru & 2))
            for (uint32_t c = 0; c < nlenctx; c++)
                for (uint32_t i = 0; i < nl; i++) {
                    uint32_t le = hbr_get_sym(&r, lctab);
                    uint32_t v = le >> 4;
                    if (v > 9) return (size_t)-1;
                    len_len[c][i] = (uint8_t)v;
                }
        if (!(ru & 4))
            for (uint32_t d = 0; d < cfg.ndctx; d++)
                for (uint32_t i = 0; i < nd; i++) {
                    uint32_t le = hbr_get_sym(&r, lctab);
                    uint32_t v = le >> 4;
                    if (v > 9) return (size_t)-1;
                    dist_len[d][i] = (uint8_t)v;
                }
        if (r.err) return (size_t)-1;
        p += (size_t)((r.bitpos + 7) / 8);
        if (p > end) return (size_t)-1;
    }
    if (lit_adapt) {
        /* adaptive literal coder: no literal huffman tables in the header */
    } else if (flags2 & 0x80u) {
        if ((size_t)(end - p) < 5) return (size_t)-1;
        uint8_t sl_len[12];
        {
            HBR rl = { p, end, 0, 0, 0, 0 };
            for (int v = 0; v < 12; v++) { sl_len[v] = (uint8_t)hbr_peek(&rl, 3); hbr_skip(&rl, 3); }
        }
        p += 5;
        uint16_t sltab[128];
        if (hdec_build(sltab, 7, sl_len, 12)) return (size_t)-1;
        uint32_t M = bm_M;
        if (!M) return (size_t)-1;
        uint32_t bitsM = 0;
        while ((1u << bitsM) < M + 1u) bitsM++;
        uint32_t snz[A3_MAX_NCTX];
        memset(snz, 0, sizeof snz);
        {
            size_t cbytes = ((size_t)nt * bitsM + 7) / 8;
            if ((size_t)(end - p) < cbytes) return (size_t)-1;
            HBR rc2 = { p, end, 0, 0, 0, 0 };
            for (uint32_t k = 0; k < nt; k++) {
                uint32_t v = hbr_peek(&rc2, (int)bitsM);
                hbr_skip(&rc2, (int)bitsM);
                if (v > M) return (size_t)-1;
                snz[k] = v;
            }
            if (rc2.err) return (size_t)-1;
            p += cbytes;
        }
        if ((size_t)(end - p) < 2) return (size_t)-1;
        uint32_t srsz = (uint32_t)p[0] | ((uint32_t)p[1] << 8);
        p += 2;
        if (srsz < 4 || (size_t)(end - p) < srsz) return (size_t)-1;
        const uint8_t *rp_s = p;
        R3Dec rd;
        rd.x = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
        rd.p = p + 4; rd.end = p + srsz; rd.err = 0;
        const uint8_t *vp = p + srsz;
        HBR vr = { vp, end, 0, 0, 0, 0 };
        for (uint32_t k = 0; k < nt; k++) {
            uint32_t sk = snz[k];
            if (sk == 0) continue;
            uint8_t *tl = tablen[k];
            uint16_t *bl = lit_bl[k];
            uint8_t *tu = tused[k];
            uint32_t tn = tused_n[k];
            uint32_t mx = lit_mx[k];
            if (sk == M) {
                for (uint32_t j = 0; j < M; j++) {
                    uint32_t i = bm_idx[j];
                    uint32_t le = hbr_get_sym(&vr, sltab);
                    uint32_t v = le >> 4;
                    if (v < 1 || v > 11) return (size_t)-1;
                    tl[i] = (uint8_t)v;
                    bl[v]++;
                    if (v > mx) mx = v;
                    tu[tn++] = (uint8_t)i;
                }
                lit_mx[k] = (uint8_t)mx;
                tused_n[k] = (uint16_t)tn;
                continue;
            }
            uint32_t cnts[2] = { M - sk, sk };
            uint16_t fq[2];
            rans_norm(cnts, 2, fq);
            if (!fq[0] || !fq[1]) return (size_t)-1;
            uint32_t f0 = fq[0];
            uint32_t gotnz = 0;
            for (uint32_t j = 0; j < M; j++) {
                uint32_t i = bm_idx[j];
                uint32_t nz = r3_dec_bin(&rd, f0);
                if (rd.err) return (size_t)-1;
                if (!nz) continue;
                uint32_t le = hbr_get_sym(&vr, sltab);
                uint32_t v = le >> 4;
                if (v < 1 || v > 11) return (size_t)-1;
                tl[i] = (uint8_t)v;
                bl[v]++;
                if (v > mx) mx = v;
                tu[tn++] = (uint8_t)i;
                gotnz++;
            }
            lit_mx[k] = (uint8_t)mx;
            tused_n[k] = (uint16_t)tn;
            if (gotnz != sk) return (size_t)-1;
        }
        if (vr.err || rd.err || rd.x != A3_RANS_L || rd.p != rd.end) return (size_t)-1;
        (void)rp_s;
        p = vp + (size_t)((vr.bitpos + 7) / 8);
        if (p > end) return (size_t)-1;
    } else if (flags2 & 8u) {
        if ((size_t)(end - p) < 9) return (size_t)-1;
        uint8_t dlen[23];
        {
            HBR rl = { p, end, 0, 0, 0, 0 };
            for (int v = 0; v < 23; v++) { dlen[v] = (uint8_t)hbr_peek(&rl, 3); hbr_skip(&rl, 3); }
            p += 9;
        }
        uint16_t dtab[128];
        if (hdec_build(dtab, 7, dlen, 23)) return (size_t)-1;
        HBR r = { p, end, 0, 0, 0, 0 };
        for (uint32_t k = 0; k < nt; k++) {
            int prev = 0;
            for (uint32_t j = 0; j < bm_M; j++) {
                uint32_t i = bm_idx[j];
                uint32_t le = hbr_get_sym(&r, dtab);
                int d = (int)(le >> 4);
                int v = prev + d - 11;
                if (v < 0 || v > 11) return (size_t)-1;
                SET_TAB(k, i, v);
                prev = v;
            }
        }
        if (r.err) return (size_t)-1;
        p += (size_t)((r.bitpos + 7) / 8);
        if (p > end) return (size_t)-1;
    } else if (flags2 & 2u) {
        uint16_t litfreq[12];
        memset(litfreq, 0, sizeof litfreq);
        uint32_t lbm = 0;
        HBR r = { p, end, 0, 0, 0, 0 };
        for (int v = 0; v < 12; v++) lbm |= (hbr_peek(&r, 1) & 1u) << v, hbr_skip(&r, 1);
        uint32_t fsum = 0, lused = 0;
        for (int v = 0; v < 12; v++) if (lbm & (1u << v)) lused++;
        for (int v = 0; v < 12; v++) {
            if (!(lbm & (1u << v))) continue;
            uint32_t f = hbr_peek(&r, 10); hbr_skip(&r, 10);
            if (!f) f = (lused == 1) ? A3_RANS_M : 0;
            if (!f || f > A3_RANS_M) return (size_t)-1;
            litfreq[v] = (uint16_t)f; fsum += f;
        }
        if (r.err || fsum != A3_RANS_M) return (size_t)-1;
        p += (size_t)((r.bitpos + 7) / 8);
        if (p > end) return (size_t)-1;
        if ((size_t)(end - p) < 2) return (size_t)-1;
        uint32_t lsz = (uint32_t)p[0] | ((uint32_t)p[1] << 8);
        p += 2;
        if (lsz < 4 || (size_t)(end - p) < lsz) return (size_t)-1;
        uint32_t rl_tab[A3_RANS_M];
        r3_tab_build(rl_tab, litfreq, 12);
        R3Dec rd;
        rd.x = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
        rd.p = p + 4; rd.end = p + lsz; rd.err = 0;
        for (uint32_t k = 0; k < nt; k++)
            for (uint32_t j = 0; j < bm_M; j++) {
                uint32_t i = bm_idx[j];
                uint32_t v = r3_dec_sym(&rd, rl_tab);
                if (rd.err || v > 11) return (size_t)-1;
                SET_TAB(k, i, v);
            }
        if (rd.err || rd.x != A3_RANS_L || rd.p != rd.end) return (size_t)-1;
        p += lsz;
    } else {
        if ((size_t)(end - p) < 5) return (size_t)-1;
        uint8_t lt_len[12];
        {
            HBR rl2 = { p, end, 0, 0, 0, 0 };
            for (int v = 0; v < 12; v++) { lt_len[v] = (uint8_t)hbr_peek(&rl2, 3); hbr_skip(&rl2, 3); }
            p += 5;
        }
        uint16_t lttab[128];
        if (hdec_build(lttab, 7, lt_len, 12)) return (size_t)-1;
        HBR r = { p, end, 0, 0, 0, 0 };
        for (uint32_t k = 0; k < nt; k++)
            for (uint32_t j = 0; j < bm_M; j++) {
                uint32_t i = bm_idx[j];
                uint32_t le = hbr_get_sym(&r, lttab);
                uint32_t v = le >> 4;
                if (v > 11) return (size_t)-1;
                SET_TAB(k, i, v);
            }
        if (r.err) return (size_t)-1;
        p += (size_t)((r.bitpos + 7) / 8);
        if (p > end) return (size_t)-1;
    }
    if (ru) {
        HBR r = { p, end, 0, 0, 0, 0 };
        if (ru & 1) {
            uint32_t rbm[A3_MAX_RUNCTX];
            for (uint32_t c = 0; c < nrunctx; c++) {
                uint32_t b = 0;
                for (uint32_t i = 0; i < A3_LITRUN_SYMS; i++) b |= (hbr_peek(&r, 1) & 1u) << i, hbr_skip(&r, 1);
                rbm[c] = b;
            }
            for (uint32_t c = 0; c < nrunctx; c++) {
                uint32_t sum = 0, used = (uint32_t)__builtin_popcount(rbm[c]);
                for (uint32_t i = 0; i < A3_LITRUN_SYMS; i++) {
                    if (!(rbm[c] & (1u << i))) continue;
                    uint32_t f = hbr_peek(&r, 10); hbr_skip(&r, 10);
                    if (!f) f = (used == 1) ? A3_RANS_M : 0;
                    if (!f || f > A3_RANS_M) return (size_t)-1;
                    run_freq[c][i] = (uint16_t)f; sum += f;
                }
                if (sum != A3_RANS_M) return (size_t)-1;
            }
        }
        if (ru & 2) {
            uint64_t lbm[A3_MAX_LENCTX];
            for (uint32_t c = 0; c < nlenctx; c++) {
                uint64_t b = 0;
                for (uint32_t i = 0; i < nl; i++) b |= (uint64_t)(hbr_peek(&r, 1) & 1u) << i, hbr_skip(&r, 1);
                lbm[c] = b;
            }
            for (uint32_t c = 0; c < nlenctx; c++) {
                uint32_t sum = 0, used = (uint32_t)__builtin_popcountll(lbm[c]);
                for (uint32_t i = 0; i < nl; i++) {
                    if (!(lbm[c] & ((uint64_t)1 << i))) continue;
                    uint32_t f = hbr_peek(&r, 10); hbr_skip(&r, 10);
                    if (!f) f = (used == 1) ? A3_RANS_M : 0;
                    if (!f || f > A3_RANS_M) return (size_t)-1;
                    len_freq[c][i] = (uint16_t)f; sum += f;
                }
                if (sum != A3_RANS_M) return (size_t)-1;
            }
        }
        if (ru & 4) {
            uint64_t dbm[A3_MAX_DCTX][2];
            memset(dbm, 0, sizeof dbm);
            for (uint32_t d = 0; d < cfg.ndctx; d++)
                for (uint32_t i = 0; i < nd; i++) {
                    uint32_t bitv = hbr_peek(&r, 1) & 1u;
                    hbr_skip(&r, 1);
                    dbm[d][i >> 6] |= (uint64_t)bitv << (i & 63);
                }
            for (uint32_t d = 0; d < cfg.ndctx; d++) {
                uint32_t sum = 0, used = (uint32_t)(__builtin_popcountll(dbm[d][0]) + __builtin_popcountll(dbm[d][1]));
                for (uint32_t i = 0; i < nd; i++) {
                    if (!(dbm[d][i >> 6] & ((uint64_t)1 << (i & 63)))) continue;
                    uint32_t f = hbr_peek(&r, 10); hbr_skip(&r, 10);
                    if (!f) f = (used == 1) ? A3_RANS_M : 0;
                    if (!f || f > A3_RANS_M) return (size_t)-1;
                    dist_freq[d][i] = (uint16_t)f; sum += f;
                }
                if (sum != A3_RANS_M) return (size_t)-1;
            }
        }
        if (r.err) return (size_t)-1;
        p += (size_t)((r.bitpos + 7) / 8);
        if (p > end) return (size_t)-1;
    }
    uint32_t lit_off[A3_MAX_NCTX], lit_mask_ctx[A3_MAX_NCTX];
    uint32_t lit_sec_off[A3_MAX_NCTX], lit_sec_shift[A3_MAX_NCTX];
    uint64_t lit_info_b[256];
    uint16_t lit_base_b[256];
    const uint16_t *lit_ptr[256];
    memset(lit_base_b, 0, sizeof lit_base_b);
    uint32_t lit_entries = 0, toff_save[A3_MAX_NCTX], soff_save[A3_MAX_NCTX], shift_save[A3_MAX_NCTX], tab_max[A3_MAX_NCTX];
    uint32_t zero_off = 0; int any_zero = 0;
    uint16_t lit_codes[A3_MAX_NCTX][256];
    for (uint32_t k = 0; k < A3_MAX_NCTX; k++) { toff_save[k] = 0; soff_save[k] = 0; shift_save[k] = 0; }
    {
        uint8_t tmap[A3_MAX_NCTX];
        if (nt < nctx && !lit_adapt) {
            uint32_t tbits = cfg.variant == 2 ? 8u : 4u;
            size_t mb = ((size_t)nctx * tbits + 7) / 8;
            if ((size_t)(end - p) < mb) return (size_t)-1;
            HBR rm = { p, end, 0, 0, 0, 0 };
            for (uint32_t c = 0; c < nctx; c++) {
                uint32_t v = hbr_peek(&rm, (int)tbits);
                hbr_skip(&rm, (int)tbits);
                if (v >= nt) return (size_t)-1;
                tmap[c] = (uint8_t)v;
            }
            if (rm.err) return (size_t)-1;
            p += mb;
        } else {
            for (uint32_t c = 0; c < nctx; c++) tmap[c] = (uint8_t)c;
        }
        if (p > end) return (size_t)-1;
        uint32_t psz[A3_MAX_NCTX], ssz[A3_MAX_NCTX];
        for (uint32_t k = 0; k < nt; k++) {
            uint32_t mx = lit_mx[k];
            if (mx > lit_bits) return (size_t)-1;
            tab_max[k] = mx;
            if (!mx) {
                psz[k] = (pad_lit && lit_mode != 1 && lit_mode != 3) ? 0u : (pad_lit ? 512u : 2u);
                ssz[k] = 0; shift_save[k] = 0;
                memset(lit_codes[k], 0, sizeof lit_codes[k]);
            } else {
                huff_codes_tused(tablen[k], tused[k], tused_n[k], lit_bl[k], lit_codes[k]);
                if (mx <= 9) {
                    psz[k] = pad_lit ? 512u : (1u << mx); ssz[k] = 0; shift_save[k] = 0;
                } else {
                    uint32_t sh = mx - 9;
                    uint64_t seen[8]; memset(seen, 0, sizeof seen);
                    uint32_t nb = 0;
                    for (uint32_t j = 0; j < bm_M; j++) {
                        uint32_t i = bm_idx[j];
                        uint32_t l = tablen[k][i];
                        if (l > 9) {
                            uint32_t pref = lit_codes[k][i] & 511u;
                            if (!(seen[pref >> 6] & (1ULL << (pref & 63)))) {
                                seen[pref >> 6] |= 1ULL << (pref & 63);
                                nb++;
                            }
                        }
                    }
                    psz[k] = 512; shift_save[k] = sh; ssz[k] = nb << sh;
                }
            }
        }
        uint32_t toff[A3_MAX_NCTX], soff[A3_MAX_NCTX];
        uint32_t tot_entries = 0;
        int shared_zero = (pad_lit && lit_mode != 1 && lit_mode != 3);
        for (uint32_t k = 0; k < nt; k++) {
            if (tab_max[k] == 0 && shared_zero) { toff[k] = 0; continue; }
            toff[k] = tot_entries;
            tot_entries += psz[k];
        }
        if (shared_zero) {
            for (uint32_t k = 0; k < nt; k++) if (tab_max[k] == 0) any_zero = 1;
            if (any_zero) { zero_off = tot_entries; tot_entries += 512; }
        }
        for (uint32_t k = 0; k < nt; k++) {
            if (tab_max[k] == 0 && shared_zero) toff[k] = zero_off;
            soff[k] = tot_entries;
            tot_entries += ssz[k];
        }
        if (tot_entries > (1u << 22)) return (size_t)-1;
        for (uint32_t c = 0; c < nctx; c++) {
            uint32_t tk = tmap[c];
            lit_off[c] = toff[tk];
            lit_mask_ctx[c] = pad_lit ? 511u : ((1u << (tab_max[tk] > 9 ? 9 : tab_max[tk])) - 1u);
            lit_sec_off[c] = soff[tk];
            lit_sec_shift[c] = shift_save[tk];
        }
        lit_entries = tot_entries;
        for (uint32_t k = 0; k < nt; k++) { toff_save[k] = toff[k]; soff_save[k] = soff[k]; }
        if (cfg.raw_sel <= 2) {
            if (lit_mode == 0) {
                for (int b = 0; b < 256; b++) {
                    uint32_t c = lit_ctx_lut[b];
                    lit_info_b[b] = (uint64_t)lit_off[c] | ((uint64_t)lit_mask_ctx[c] << 32);
                }
            } else if (lit_mode == 2) {
                for (int b = 0; b < 256; b++) lit_base_b[b] = (uint16_t)lit_off[lit_ctx_lut[b]];
            }
        } else if (!fused27_ok) {
            uint32_t rb = a3_raw_bits(cfg.raw_sel);
            uint32_t raw_size = 1u << rb;
            uint32_t shift = rb - cfg.nctx_log2;
            for (uint32_t r = 0; r < raw_size; r++)
                ctx_map[r] = cfg.ctx_fixed ? (uint8_t)(r >> shift) : cmap[r];
            if (cfg.raw_sel >= 32) {
                for (uint32_t r = 0; r < raw_size; r++) {
                    uint32_t c = ctx_map[r];
                    lit_info_raw[r] = (uint64_t)lit_off[c] | ((uint64_t)lit_mask_ctx[c] << 32);
                }
            } else {
                for (uint32_t r = 0; r < raw_size; r++) {
                    uint32_t c = ctx_map[r];
                    uint64_t info = (uint64_t)lit_off[c] | ((uint64_t)lit_mask_ctx[c] << 32);
                    lit_info_b[r] = info;
                    lit_info_raw[r] = info;
                }
            }
        }
    }
    size_t hs = (size_t)(p - src);
    if (hs > csize || (uint64_t)hs + cmd_size > csize) return (size_t)-1;
    uint32_t lit_size = (uint32_t)(csize - hs - cmd_size);
    uint32_t bit_len = cmd_size - sum_rsz;
    uint32_t bit_off = 0;
    {
        uint32_t s = 0;
        for (int st = 0; st < 3; st++) if (ru & (1u << st)) s += rsz[st];
        bit_off = s;
    }

    size_t need = (size_t)nrunctx * A3_SEQ_SIZE * 2 + (size_t)nlenctx * A3_SEQ_SIZE * 2
                + (size_t)cfg.ndctx * A3_SEQ_SIZE * 2
                + (size_t)lit_entries * 2 + (size_t)nt * 256u * 2u
                + (size_t)((ru & 1) ? nrunctx : 0) * A3_RANS_M * 4
                + (size_t)((ru & 2) ? nlenctx : 0) * A3_RANS_M * 4
                + (size_t)((ru & 4) ? cfg.ndctx : 0) * A3_RANS_M * 4
                + (size_t)bit_len + 16384 + (size_t)lit_size + 256
                + (lit_adapt ? (size_t)nctx * 768 * 2 + 1 : 0);
    uint8_t stackbuf[96 * 1024];
    uint8_t *heapbuf = NULL;
    uint8_t *base = stackbuf;
    if (scratch && scratch_cap >= need) base = scratch;
    else if (need > sizeof(stackbuf)) {
        heapbuf = (uint8_t *)malloc(need);
        if (!heapbuf) return (size_t)-1;
        base = heapbuf;
    }
    size_t off = 0;
    size_t lit_codes_bytes = (size_t)nt * 256u * 2u;
    uint16_t *lit_codes_b = (uint16_t *)(base + off); off += lit_codes_bytes;
    memcpy(lit_codes_b, lit_codes, lit_codes_bytes);
    uint16_t *lt_tab = (uint16_t *)(base + off); off += (size_t)nrunctx * A3_SEQ_SIZE * 2;
    uint16_t *len_tab = (uint16_t *)(base + off); off += (size_t)nlenctx * A3_SEQ_SIZE * 2;
    uint16_t *dist_tab = (uint16_t *)(base + off); off += (size_t)cfg.ndctx * A3_SEQ_SIZE * 2;
    uint16_t *lit_tab = (uint16_t *)(base + off); off += (size_t)lit_entries * 2;
    uint32_t *rt_run = NULL, *rt_len = NULL, *rt_dist = NULL;
    if (ru & 1) { rt_run = (uint32_t *)(base + off); off += (size_t)nrunctx * A3_RANS_M * 4; }
    if (ru & 2) { rt_len = (uint32_t *)(base + off); off += (size_t)nlenctx * A3_RANS_M * 4; }
    if (ru & 4) { rt_dist = (uint32_t *)(base + off); off += (size_t)cfg.ndctx * A3_RANS_M * 4; }
    uint8_t *cmdbuf = base + off; off += (size_t)bit_len + 16384;
    uint8_t *litbuf = base + off;
    uint16_t *aprob = NULL;
    if (lit_adapt) {
        off += (size_t)lit_size + 256;
        off = (off + 1) & ~(size_t)1;
        aprob = (uint16_t *)(base + off);
        off += (size_t)nctx * 768 * 2;
        for (size_t ai = 0; ai < (size_t)nctx * 768; ai++) aprob[ai] = 1024;
    }
    size_t ret = (size_t)-1;
    if (!(ru & 1))
        for (uint32_t c = 0; c < nrunctx; c++)
            if (hdec_build(lt_tab + (size_t)c * A3_SEQ_SIZE, 9, litrun_len[c], A3_LITRUN_SYMS)) goto fail;
    if (!(ru & 2))
        for (uint32_t c = 0; c < nlenctx; c++)
            if (hdec_build(len_tab + (size_t)c * A3_SEQ_SIZE, 9, len_len[c], (int)nl)) goto fail;
    if (!(ru & 4))
        for (uint32_t d = 0; d < cfg.ndctx; d++)
            if (hdec_build(dist_tab + (size_t)d * A3_SEQ_SIZE, 9, dist_len[d], (int)nd)) goto fail;
    if (pad_lit && lit_mode != 1 && lit_mode != 3 && any_zero) {
        uint64_t z = 0x0011001100110011ULL;
        uint64_t *zp = (uint64_t *)(lit_tab + zero_off);
        for (uint32_t i = 0; i < 128; i++) zp[i] = z;
    }
    for (uint32_t k = 0; k < nt; k++) {
        uint32_t mx = tab_max[k];
        if (mx > lit_bits) goto fail;
        uint16_t *ptab = lit_tab + toff_save[k];
        if (!mx) {
            if (pad_lit) {
                if (lit_mode == 1 || lit_mode == 3) fill16(ptab, 512, (uint16_t)((0u << 4) | 1u));
            } else {
                ptab[0] = (uint16_t)((0u << 4) | 1u);
                ptab[1] = (uint16_t)((0u << 4) | 1u);
            }
            continue;
        }
        uint32_t sh = shift_save[k];
        uint32_t kraft = 0;
        for (uint32_t l = 1; l <= mx; l++) kraft += (uint32_t)lit_bl[k][l] << (mx - l);
        int complete = (kraft == (1u << mx));
        const uint8_t *sidx = tused[k];
        uint32_t sm = tused_n[k];
        if (mx <= 9) {
            uint32_t size = pad_lit ? 512u : (1u << mx);
            uint16_t def = (uint16_t)((0u << 4) | mx);
            if (!complete) fill16(ptab, size, def);
            if (size == 512) {
                uint16_t l1e[2] = { 0, 0 }, l2e[4] = { 0, 0, 0, 0 };
                uint32_t l1c[2] = { 0, 0 }, l2c[4] = { 0, 0, 0, 0 };
                int l1n = 0, l2n = 0;
                for (uint32_t j = 0; j < sm; j++) {
                    uint32_t si = sidx[j];
                    uint32_t l = tablen[k][si];
                    uint32_t c = lit_codes_b[k * 256 + si];
                    uint16_t e = (uint16_t)(((uint32_t)si << 4) | l);
                    if (l >= 9) {
                        ptab[c] = e;
                    } else if (l == 8) {
                        ptab[c] = e; ptab[c + 256] = e;
                    } else if (l == 1) {
                        l1e[l1n] = e; l1c[l1n] = c; l1n++;
                    } else if (l == 2) {
                        l2e[l2n] = e; l2c[l2n] = c; l2n++;
                    } else {
                        a3_fill_stride(ptab, c, 1u << l, 512u >> l, e);
                    }
                }
                if (l1n == 2) {
                    uint16_t pat[2] = { 0, 0 };
                    for (int i = 0; i < 2; i++) pat[l1c[i] & 1] = l1e[i];
                    uint64_t w = (uint64_t)pat[0] | ((uint64_t)pat[1] << 16);
                    w |= w << 32;
                    a3_fill16pat(ptab, w, w);
                } else {
                    for (int i = 0; i < l1n; i++) a3_fill_stride(ptab, l1c[i], 2, 256, l1e[i]);
                }
                if (l2n == 4) {
                    uint16_t pat[4] = { 0, 0, 0, 0 };
                    for (int i = 0; i < 4; i++) pat[l2c[i] & 3] = l2e[i];
                    uint64_t w = (uint64_t)pat[0] | ((uint64_t)pat[1] << 16) | ((uint64_t)pat[2] << 32) | ((uint64_t)pat[3] << 48);
                    a3_fill16pat(ptab, w, w);
                } else {
                    for (int i = 0; i < l2n; i++) a3_fill_stride(ptab, l2c[i], 4, 128, l2e[i]);
                }
            } else {
                for (uint32_t j = 0; j < sm; j++) {
                    uint32_t si = sidx[j];
                    uint32_t l = tablen[k][si];
                    uint32_t c = lit_codes_b[k * 256 + si];
                    uint16_t e = (uint16_t)(((uint32_t)si << 4) | l);
                    uint32_t step = 1u << l;
                    for (uint32_t x = c; x < size; x += step) ptab[x] = e;
                }
            }
        } else {
            uint32_t bsize = 1u << sh;
            uint16_t defp = (uint16_t)((0u << 4) | 9u);
            uint16_t defs = (uint16_t)((0u << 4) | mx);
            if (!complete) fill16(ptab, 512, defp);
            uint16_t *stab = lit_tab + soff_save[k];
            int16_t pref_block[512];
            memset(pref_block, 0xff, sizeof pref_block);
            uint32_t nb = 0;
            for (uint32_t j = 0; j < sm; j++) {
                uint32_t si = sidx[j];
                uint32_t l = tablen[k][si];
                if (l <= 9) continue;
                uint32_t c = lit_codes_b[k * 256 + si];
                uint32_t pref = c & 511u;
                if (pref_block[pref] < 0) pref_block[pref] = (int16_t)nb++;
            }
            if (!complete) for (uint32_t b = 0; b < nb; b++) fill16(stab + b * bsize, bsize, defs);
            for (uint32_t j = 0; j < sm; j++) {
                uint32_t si = sidx[j];
                uint32_t l = tablen[k][si];
                uint32_t c = lit_codes_b[k * 256 + si];
                uint16_t e = (uint16_t)(((uint32_t)si << 4) | l);
                if (l <= 9) {
                    uint32_t step = 1u << l;
                    for (uint32_t x = c; x < 512; x += step) ptab[x] = e;
                } else {
                    uint32_t pref = c & 511u;
                    uint32_t b = (uint32_t)pref_block[pref];
                    ptab[pref] = (uint16_t)(b << 4);
                    uint32_t y0 = c >> 9;
                    uint32_t step = 1u << (l - 9);
                    for (uint32_t y = y0; y < bsize; y += step) stab[b * bsize + y] = e;
                }
            }
        }
    }
#undef SET_TAB
    if (fused27_ok) {
        uint32_t raw_size = 1u << a3_raw_bits(cfg.raw_sel);
        for (uint32_t r = 0; r < raw_size; r++) lit_ptr[r] = lit_tab + lit_off[cmap[r]];
    }
    if (ru & 1)
        for (uint32_t c = 0; c < nrunctx; c++) r3_tab_build(rt_run + (size_t)c * A3_RANS_M, run_freq[c], A3_LITRUN_SYMS);
    if (ru & 2)
        for (uint32_t c = 0; c < nlenctx; c++) r3_tab_build(rt_len + (size_t)c * A3_RANS_M, len_freq[c], (int)nl);
    if (ru & 4)
        for (uint32_t d = 0; d < cfg.ndctx; d++) r3_tab_build(rt_dist + (size_t)d * A3_RANS_M, dist_freq[d], (int)nd);

    const uint8_t *rp = src + hs;
    R3Dec rd_run = { NULL, NULL, 0, 0 }, rd_len = { NULL, NULL, 0, 0 }, rd_dist = { NULL, NULL, 0, 0 };
#define R3_INIT(rd, sz) do { \
        if ((sz) < 4) goto fail; \
        (rd).x = (uint32_t)rp[0] | ((uint32_t)rp[1] << 8) | ((uint32_t)rp[2] << 16) | ((uint32_t)rp[3] << 24); \
        (rd).p = rp + 4; (rd).end = rp + (sz); rp += (sz); \
    } while (0)
    if (ru & 1) R3_INIT(rd_run, rsz[0]);
    if (ru & 2) R3_INIT(rd_len, rsz[1]);
    if (ru & 4) R3_INIT(rd_dist, rsz[2]);
#undef R3_INIT
    memcpy(cmdbuf, rp, bit_len);
    memset(cmdbuf + bit_len, 0, 16384);
    memcpy(litbuf, rp + bit_len, lit_size);
    memset(litbuf + lit_size, 0, 256);

    if (cfg.variant == 2) {
        A3CmdCtx cc;
        memset(&cc, 0, sizeof cc);
        cc.dst = dst; cc.usize = usize; cc.block_off = block_off;
        cc.lt_tab = lt_tab; cc.len_tab = len_tab; cc.dist_tab = dist_tab;
        cc.lit_tab = lit_tab; cc.lit_ctx_lut = lit_ctx_lut;
        cc.lit_off = lit_off; cc.lit_mask_ctx = lit_mask_ctx;
        cc.lit_sec_off = lit_sec_off; cc.lit_sec_shift = lit_sec_shift;
        cc.cmap = cmap; cc.ctx_map = ctx_map; cc.lit_info_b = lit_info_b;
        cc.lit_info_raw = lit_info_raw;
        cc.cmdbuf = cmdbuf; cc.bit_len = bit_len;
        cc.litbuf = litbuf; cc.lit_size = lit_size;
        cc.ndctx = cfg.ndctx; cc.fine = cfg.fine; cc.raw_sel = cfg.raw_sel; cc.variant = cfg.variant;
        cc.ctx_fixed = cfg.ctx_fixed; cc.nctx_log2 = cfg.nctx_log2;
        cc.runctx_mode = cfg.runctx_mode; cc.lenctx_mode = cfg.lenctx_mode;
        cc.nd = nd;
        cc.lit_sh = lit_sh; cc.lit_mode = lit_mode; cc.lit_base_b = lit_base_b; cc.lit_ptr = lit_ptr;
        cc.ru = ru;
        cc.rt_run = rt_run; cc.rt_len = rt_len; cc.rt_dist = rt_dist;
        cc.rd_run = rd_run; cc.rd_len = rd_len; cc.rd_dist = rd_dist;
        cc.aprob = aprob; cc.lit_adapt = (uint32_t)lit_adapt;
        ret = a3_cmd_loop_v2(&cc);
        if (ret == (size_t)-1) goto fail_loop;
    } else if (ru == 0) {
        A3CmdCtx cc;
        memset(&cc, 0, sizeof cc);
        cc.dst = dst; cc.usize = usize; cc.block_off = block_off;
        cc.lt_tab = lt_tab; cc.len_tab = len_tab; cc.dist_tab = dist_tab;
        cc.lit_tab = lit_tab; cc.lit_ctx_lut = lit_ctx_lut;
        cc.lit_off = lit_off; cc.lit_mask_ctx = lit_mask_ctx;
        cc.lit_sec_off = lit_sec_off; cc.lit_sec_shift = lit_sec_shift;
        cc.cmap = cmap; cc.ctx_map = ctx_map; cc.lit_info_b = lit_info_b;
        cc.lit_info_raw = lit_info_raw;
        cc.cmdbuf = cmdbuf; cc.bit_len = bit_len;
        cc.litbuf = litbuf; cc.lit_size = lit_size;
        cc.ndctx = cfg.ndctx; cc.fine = cfg.fine; cc.raw_sel = cfg.raw_sel; cc.variant = cfg.variant;
        cc.ctx_fixed = cfg.ctx_fixed; cc.nctx_log2 = cfg.nctx_log2;
        cc.runctx_mode = cfg.runctx_mode; cc.lenctx_mode = cfg.lenctx_mode;
        cc.nd = nd;
        cc.lit_sh = lit_sh; cc.lit_mode = lit_mode; cc.lit_base_b = lit_base_b; cc.lit_ptr = lit_ptr;
        if (cfg.fine == 0 && cfg.ndctx == 1 && cfg.runctx_mode == 0 && cfg.lenctx_mode == 0 && cfg.raw_sel == 2 && lit_mode == 1 && bit_len >= 512)
            ret = a3_cmd_loop_huff_nd1_fused(&cc);
        else if (fused27_ok)
            ret = a3_cmd_loop_huff_nd1_fused27(&cc);
        else if (cfg.fine == 0 && cfg.ndctx == 1 && cfg.runctx_mode == 0 && cfg.lenctx_mode == 0 && cfg.raw_sel == 22 && lit_mode == 3 && bit_len >= 512)
            ret = a3_cmd_loop_huff_nd1_fused3(&cc);
        else if (cfg.fine == 0 && cfg.ndctx == 1 && cfg.runctx_mode == 0 && cfg.lenctx_mode == 0 && cfg.raw_sel == 1 && lit_mode == 2 && bit_len >= 512)
            ret = a3_cmd_loop_huff_nd1_fused2(&cc);
        else if (cfg.fine == 0 && cfg.ndctx == 1 && cfg.runctx_mode == 0 && cfg.lenctx_mode == 0 && (cfg.raw_sel <= 2 || cfg.raw_sel == 22))
            ret = a3_cmd_loop_huff_nd1(&cc);
        else if (cfg.fine == 0 && cfg.ndctx == 1) ret = a3_cmd_loop_huff_fast(&cc);
        else ret = a3_cmd_loop_huff(&cc);
        if (ret == (size_t)-1) goto fail_loop;
    } else {
        const uint8_t *cp = cmdbuf, *cend = cmdbuf + bit_len;
        const uint8_t *lp = litbuf, *lend = litbuf + lit_size;
        uint64_t cbuf = 0, lbuf = 0;
        uint32_t cnbits = 0, lnbits = 0;
        {
            uint64_t v;
            memcpy(&v, cp, 8);
            cbuf |= v << cnbits;
            cp += (63 - cnbits) >> 3;
            cnbits |= 56;
            memcpy(&v, lp, 8);
            lbuf |= v << lnbits;
            lp += (63 - lnbits) >> 3;
            lnbits |= 56;
        }
        uint32_t outpos = 0, prev = block_off ? dst[block_off - 1] : 0;
        uint32_t prev2 = block_off > 1 ? dst[block_off - 2] : 0;
        uint32_t reps[4] = { 0, 0, 0, 0 };
        uint32_t rhead = 0;
        uint32_t len_bucket = 0, rep_flag = 0;
        uint8_t ctx_pair[8];
        for (int i = 0; i < 8; i++) {
            uint32_t rf = (uint32_t)i >> 2, lb = (uint32_t)i & 3;
            uint32_t rc = cfg.runctx_mode == 0 ? 0u : (cfg.runctx_mode == 1 ? rf : lb);
            uint32_t lc = cfg.lenctx_mode == 0 ? 0u : (cfg.lenctx_mode == 1 ? rf : lb);
            ctx_pair[i] = (uint8_t)(rc | (lc << 4));
        }
        const uint32_t seq_mask = A3_SEQ_SIZE - 1;
        uint32_t dist_base_tab[A3_DIST_SYMS];
        uint8_t dist_eb_tab[A3_DIST_SYMS];
        for (uint32_t s = 0; s < nd - 7; s++) {
            if (!(cfg.fine & 1)) {
                uint32_t k = 2 + (s >> 1);
                uint32_t bit = s & 1u;
                dist_base_tab[s] = (2u | bit) << (k - 1);
                dist_eb_tab[s] = (uint8_t)(k - 1);
            } else {
                uint32_t k = 2 + (s >> 2);
                uint32_t idx = s & 3u;
                dist_base_tab[s] = (4u | idx) << (k - 2);
                dist_eb_tab[s] = (uint8_t)(k - 2);
            }
        }
        A3Tok tok_arr[A3_CHUNK + 4];
        uint32_t tick = 64;
        int done = (usize == 0);
        A3LitState ls = { lbuf, lnbits, lp, lend, prev, prev2, 0 };
        uint32_t gbase = block_off;
#define CREFILL_FAST() do { uint64_t v_; memcpy(&v_, cp, 8); cbuf |= v_ << cnbits; cp += (63 - cnbits) >> 3; cnbits |= 56; } while (0)
#define CGET(n) ((uint32_t)(cbuf & ((1ull << (n)) - 1ull)))
        while (!done) {
            uint32_t chunk_start = gbase + outpos;
            uint32_t ntok = 0;
            while (ntok < A3_CHUNK && outpos < usize) {
                uint32_t cp2 = ctx_pair[(rep_flag << 2) | len_bucket];
                uint32_t run_ctx = cp2 & 15;
                uint32_t len_ctx = cp2 >> 4;
                CREFILL_FAST();
                uint32_t sym;
                if (ru & 1) sym = r3_dec_sym(&rd_run, rt_run + (size_t)run_ctx * A3_RANS_M);
                else {
                    uint32_t e = lt_tab[(run_ctx << 9) | (uint32_t)(cbuf & seq_mask)];
                    uint32_t l = e & 15;
                    cbuf >>= l; cnbits -= l;
                    sym = e >> 4;
                }
                uint32_t run;
                if (sym < 15) run = sym;
                else if (sym == 15) { run = 15 + CGET(8); cbuf >>= 8; cnbits -= 8; }
                else if (sym == 16) { run = 271 + CGET(16); cbuf >>= 16; cnbits -= 16; }
                else { run = 65807 + CGET(24); cbuf >>= 24; cnbits -= 24; }
                uint32_t rem = (uint32_t)usize - outpos;
                if (run >= rem) {
                    if (run != rem) goto fail_loop;
                    tok_arr[ntok++] = (A3Tok){ run, 0, 0 };
                    outpos += run;
                    break;
                }
                uint32_t lc;
                if (ru & 2) lc = r3_dec_sym(&rd_len, rt_len + (size_t)len_ctx * A3_RANS_M);
                else {
                    uint32_t e2 = len_tab[(len_ctx << 9) | (uint32_t)(cbuf & seq_mask)];
                    uint32_t l2 = e2 & 15;
                    cbuf >>= l2; cnbits -= l2;
                    lc = e2 >> 4;
                }
                uint32_t len;
                if (lc < 16) len = lc + 2;
                else if (!(cfg.fine & 1)) {
                    uint32_t s = lc - 16;
                    int k = 4 + (int)(s >> 1);
                    uint32_t bit = s & 1u;
                    uint32_t eb = (uint32_t)(k - 1);
                    if (eb > 12) goto fail_loop;
                    uint32_t extra = CGET(eb);
                    cbuf >>= eb; cnbits -= eb;
                    len = 2 + ((2u | bit) << (k - 1)) + extra;
                } else {
                    uint32_t s = lc - 16;
                    int k = 4 + (int)(s >> 2);
                    uint32_t idx = s & 3u;
                    uint32_t eb = (uint32_t)(k - 2);
                    if (eb > 12) goto fail_loop;
                    uint32_t extra = CGET(eb);
                    cbuf >>= eb; cnbits -= eb;
                    len = 2 + ((4u | idx) << (k - 2)) + extra;
                }
                if (len > rem - run) goto fail_loop;
                if (cnbits < 40) CREFILL_FAST();
                uint32_t dc = dctx_of(len, cfg.ndctx, cfg.variant);
                uint32_t dsym;
                if (ru & 4) dsym = r3_dec_sym(&rd_dist, rt_dist + (size_t)dc * A3_RANS_M);
                else {
                    uint32_t e3 = dist_tab[(dc << 9) | (uint32_t)(cbuf & seq_mask)];
                    uint32_t l3 = e3 & 15;
                    cbuf >>= l3; cnbits -= l3;
                    dsym = e3 >> 4;
                }
                uint32_t d;
                if (dsym >= 7) {
                    uint32_t slot = dsym - 7;
                    uint32_t eb = dist_eb_tab[slot];
                    uint32_t extra = CGET(eb);
                    cbuf >>= eb; cnbits -= eb;
                    d = dist_base_tab[slot] + extra;
                    rhead = (rhead - 1) & 3;
                    reps[rhead] = d;
                    rep_flag = 0;
                } else if (dsym >= 4) {
                    d = dsym - 3;
                    rhead = (rhead - 1) & 3;
                    reps[rhead] = d;
                    rep_flag = 0;
                } else {
                    uint32_t idx = (rhead + dsym) & 3;
                    d = reps[idx];
                    while (idx != rhead) {
                        reps[idx] = reps[(idx - 1) & 3];
                        idx = (idx - 1) & 3;
                    }
                    reps[rhead] = d;
                    if (d == 0) goto fail_loop;
                    rep_flag = 1;
                }
                uint32_t limit = outpos + run + block_off;
                if (d > limit) goto fail_loop;
                tok_arr[ntok++] = (A3Tok){ run, len, d };
                outpos += run + len;
                len_bucket = (uint32_t)(len > 4) + (uint32_t)(len > 8) + (uint32_t)(len > 16);
                if (--tick == 0) {
                    tick = 64;
                    if (cp > cend + 64) goto fail_loop;
                }
            }
            if (outpos == usize) done = 1;
            tok_arr[ntok] = (A3Tok){ 0, 0, 0 };
            tok_arr[ntok + 1] = (A3Tok){ 0, 0, 0 };
            tok_arr[ntok + 2] = (A3Tok){ 0, 0, 0 };
            {
                a3_exec_chunk(dst, chunk_start, ntok, tok_arr, &ls, lit_tab, lit_ctx_lut,
                              lit_off, lit_mask_ctx, lit_sec_off, lit_sec_shift, gbase + (uint32_t)usize,
                              cfg.raw_sel, ctx_map, lit_info_b, lit_info_raw,
                              lit_sh, lit_mode, lit_base_b);
                lp = ls.lp; lnbits = ls.lnbits; lbuf = ls.lbuf;
                prev = ls.prev; prev2 = ls.prev2;
            }
            if (lp > lend + 64) goto fail_loop;
        }
        if (cp - cend > (ptrdiff_t)(cnbits >> 3)) goto fail_loop;
        if (lp - lend > (ptrdiff_t)(lnbits >> 3)) goto fail_loop;
        if (ru & 1) { if (rd_run.err || rd_run.x != A3_RANS_L || rd_run.p != rd_run.end) goto fail_loop; }
        if (ru & 2) { if (rd_len.err || rd_len.x != A3_RANS_L || rd_len.p != rd_len.end) goto fail_loop; }
        if (ru & 4) { if (rd_dist.err || rd_dist.x != A3_RANS_L || rd_dist.p != rd_dist.end) goto fail_loop; }
        ret = usize;
    }
fail_loop:
fail:
    free(heapbuf);
    return ret;
}

static size_t decompress_block(const uint8_t *src, size_t csize, uint8_t *dst, size_t usize, uint32_t block_off, uint8_t *scratch, size_t scratch_cap) {
    if (csize < 7) return (size_t)-1;
    if ((src[0] & 3u) != 2u) {
        uint8_t cmap[256], ctx_map[256];
        uint64_t lit_info_raw[256];
        return decompress_block_impl(src, csize, dst, usize, block_off, scratch, scratch_cap, cmap, ctx_map, lit_info_raw);
    }
    uint8_t *cmap = (uint8_t *)malloc(A3_MAX_RAW);
    uint8_t *ctx_map = (uint8_t *)malloc(A3_MAX_RAW);
    uint64_t *lit_info_raw = (uint64_t *)malloc((size_t)A3_MAX_RAW * sizeof(uint64_t));
    if (!cmap || !ctx_map || !lit_info_raw) {
        free(cmap); free(ctx_map); free(lit_info_raw);
        return (size_t)-1;
    }
    size_t r = decompress_block_impl(src, csize, dst, usize, block_off, scratch, scratch_cap, cmap, ctx_map, lit_info_raw);
    free(cmap); free(ctx_map); free(lit_info_raw);
    return r;
}

size_t aurora3_raw_bound(size_t n) {
    return n + n / 8 + 65536 + 64;
}
size_t aurora3_raw_compress_limit_v(const uint8_t *src, size_t n, uint8_t *dst, size_t cap, size_t limit, int variant) {
    if (n > 0xFFFFFFF0u) return 0;
    A3Parse ps = { 48, 128, 22, A3_MAXLEN, 3, 16, 1 };
    if (variant == 2) {
        ps.depth = 128; ps.nice = 256; ps.maxlen = A3_MAXLEN; ps.iters = 3; ps.token_pen = 32; ps.use_bt = 1;
        if (n > (1u << 20)) { ps.depth = 512; ps.nice = 1024; ps.iters = 5; }
        if (n > (8u << 20)) { ps.depth = 64; ps.nice = 128; ps.iters = 3; }
        if (n > (12u << 20)) ps.iters = 2;
    } else if (variant) {
        ps.depth = 128; ps.nice = 256; ps.maxlen = A3_MAXLEN; ps.iters = 3; ps.token_pen = 32; ps.use_bt = 1;
        if (n > (1u << 20)) { ps.depth = 64; ps.nice = 128; }
        if (n > (12u << 20)) ps.iters = 2;
    } else {
        if (n > (1u << 20)) { ps.iters = 2; ps.maxlen = 512; }
        if (n > (12u << 20)) { ps.iters = 1; ps.maxlen = 512; ps.depth = 8; ps.nice = 32; }
    }
    const char *e;
    if ((e = getenv("A3_MAXLEN"))) { int v = atoi(e); if (v >= 16 && v <= (int)A3_MAXLEN) ps.maxlen = (uint32_t)v; }
    if ((e = getenv("A3_ITERS"))) { int v = atoi(e); if (v >= 1 && v <= 16) ps.iters = (uint32_t)v; }
    if ((e = getenv("A3_DEPTH"))) { int v = atoi(e); if (v >= 1 && v <= 4096) ps.depth = (uint32_t)v; }
    if ((e = getenv("A3_NICE"))) { int v = atoi(e); if (v >= 4 && v <= 65535) ps.nice = (uint32_t)v; }
    if ((e = getenv("A3_TOKENPEN"))) { int v = atoi(e); if (v >= 0 && v <= 4096) ps.token_pen = (uint32_t)v; }
    if ((e = getenv("A3_FINDER"))) { int v = atoi(e); if (v >= 0 && v <= 1) ps.use_bt = v; }
    if (g_small46 && n <= (1u << 20)) ps.iters = 5;
    if (g_small27 && n <= (1u << 20)) { ps.iters = 5; ps.nice = 256; ps.depth = 48; }
    return compress_block(src, (uint32_t)n, dst, cap, limit, &ps, variant);
}
size_t aurora3_raw_compress_limit(const uint8_t *src, size_t n, uint8_t *dst, size_t cap, size_t limit) {
    return aurora3_raw_compress_limit_v(src, n, dst, cap, limit, 0);
}
size_t aurora3_raw_compress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    return aurora3_raw_compress_limit_v(src, n, dst, cap, 0, 0);
}
size_t aurora3_raw_compress_v(const uint8_t *src, size_t n, uint8_t *dst, size_t cap, int variant) {
    return aurora3_raw_compress_limit_v(src, n, dst, cap, 0, variant);
}
size_t aurora3_raw_compress_fast(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    g_fast = 1;
    size_t r = aurora3_raw_compress_limit(src, n, dst, cap, 0);
    g_fast = 0;
    return r;
}
size_t aurora3_raw_compress_small(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    g_fast = 1;
    g_small = 1;
    size_t r = aurora3_raw_compress_limit(src, n, dst, cap, 0);
    g_small = 0;
    g_fast = 0;
    return r;
}
size_t aurora3_raw_compress_small46(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    g_fast = 1;
    g_small = 1;
    g_small46 = 1;
    size_t r = aurora3_raw_compress_limit(src, n, dst, cap, 0);
    g_small46 = 0;
    g_small = 0;
    g_fast = 0;
    return r;
}
size_t aurora3_raw_compress_small27(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    g_fast = 1;
    g_small27 = 1;
    size_t r = aurora3_raw_compress_limit(src, n, dst, cap, 0);
    g_small27 = 0;
    g_fast = 0;
    return r;
}
size_t aurora3_raw_compress_small_cfg(const uint8_t *src, size_t n, uint8_t *dst, size_t cap, int cfgidx) {
    g_fast = 1;
    g_small = 1;
    g_small_force = cfgidx;
    size_t r = aurora3_raw_compress_limit(src, n, dst, cap, 0);
    g_small_force = -1;
    g_small = 0;
    g_fast = 0;
    return r;
}
size_t aurora3_raw_decompress(const uint8_t *src, size_t csize, uint8_t *dst, size_t usize) {
    return decompress_block(src, csize, dst, (uint32_t)usize, 0, NULL, 0);
}
size_t aurora3_raw_scratch_size(size_t csize) {
    return csize + (256u << 10);
}
size_t aurora3_raw_decompress_scratch(const uint8_t *src, size_t csize, uint8_t *dst, size_t usize,
                                      uint8_t *scratch, size_t scratch_cap) {
    return decompress_block(src, csize, dst, (uint32_t)usize, 0, scratch, scratch_cap);
}
static const uint8_t a3_warm_stream[] = { 107,168,56,12,0,0,132,79,52,21,16,96,1,33,0,138,59,83,56,55,240,151,210,171,139,253,242,117,246,143,147,157,65,185,9,80,61,144,224,63,190,197,147,203,107,150,44,92,31,17,255,191,253,247,247,247,223,223,251,255,255,255,255,251,255,255,255,255,127,255,223,189,215,157,123,59,159,49,19,219,145,0,0,0,0,0,128,24,0,104,1,0,17,0,0,0,1,0,0,16,2,0,0,96,49,0,0,32,0,0,0,192,192,216,0,0,0,0,16,6,96,0,0,0,0,2,0,0,0,0,0,16,0,0,0,0,0,0,240,95,74,19,0,191,10,67,23,59,0,82,96,97,10,13,43,76,165,143,167,139,115,5,218,2,228,251,245,74,68,226,139,143,99,0,69,178,203,206,68,60,44,45,96,133,223,224,86,23,105,142,109,168,6,22,99,147,197,166,32,156,244,172,148,70,193,203,220,32,110,174,210,166,169,150,78,117,115,46,29,57,117,181,53,219,116,115,109,229,18,115,106,106,219,178,165,115,217,176,36,84,77,81,219,164,166,186,109,45,205,185,172,194,172,77,219,44,91,85,213,182,170,182,189,221,111,254,63,61,1,17,64,224,28,28,114,168,122,1,224,41,135,156,112,116,0,50,100,223,3,128,199,193,193,193,1,4,212,98,224,34,214,136,193,129,226,62,6,255,187,239,62,238,253,165,79,63,222,223,40,58,32,147,99,184,113,118,172,216,224,187,255,31,226,66,220,114,193,225,66,28,78,38,153,136,35,206,164,194,239,240,175,145,9,103,188,119,52,84,60,112,16,8,112,126,153,241,209,135,136,107,175,70,36,98,26,14,53,201,132,134,202,12,90,189,10,90,228,65,10,45,66,118,186,144,66,128,240,116,56,144,238,130,100,196,174,205,191,194,134,141,191,199,59,17,234,185,248,180,53,46,238,160,166,31,181,99,233,27,61,31,245,197,214,27,41,60,87,117,85,241,44,236,46,105,39,146,101,108,66,157,130,16,163,223,144,78,73,155,220,31,112,165,68,56,225,8,99,130,84,135,61,89,5,138,234,73,25,235,114,39,203,168,216,143,74,131,146,133,144,157,60,157,204,170,0,33,194,203,14,8,252,35,90,151,8,35,41,64,4,58,143,145,28,115,129,73,34,236,69,136,212,230,171,21,73,92,107,244,46,204,211,188,165,84,170,228,75,129,90,99,157,206,103,222,117,8,47,67,2,232,47,128,117,54,102,190,183,212,84,242,11,152,137,183,196,74,233,113,44,7,212,17,10,172,4,222,116,211,81,6,232,115,171,87,149,22,169,214,169,138,129,134,3,79,6,224,46,0,54,218,152,4,227,61,162,58,130,55,164,39,144,10,200,195,218,160,105,105,105,33,235,222,91,34,193,70,154,94,62,83,193,171,110,124,164,57,73,247,144,207,215,21,234,253,57,237,39,87,221,221,4,28,121,135,233,2,216,160,69,140,187,120,56,182,9,5,134,83,217,62,213,191,197,17,82,37,178,156,20,91,132,215,202,228,10,22,154,166,242,30,229,200,5,120,182,7,146,139,124,3,12,152,235,8,25,44,126,152,15,88,250,98,191,96,10,233,75,161,69,34,78,18,25,82,105,114,102,42,28,132,251,194,184,28,123,217,12,5,152,204,173,40,18,250,0,27,195,122,34,117,24,163,196,27,86,4,81,200,45,202,84,134,201,66,70,60,34,215,137,175,24,68,192,40,215,87,79,175,218,170,180,105,43,91,233,145,162,84,172,180,212,217,150,35,0,190,2,191,100,72,33,5,248,58,240,205,167,56,147,93,121,114,96,194,69,169,193,68,62,31,129,168,185,120,174,122,61,93,195,178,239,100,176,229,12,85,88,149,95,229,206,212,220,67,212,160,173,180,82,46,157,8,188,200,9,10,22,193,7,110,149,209,18,165,143,136,67,51,189,79,80,172,66,157,158,140,79,161,179,214,145,114,147,96,67,241,69,213,157,42,157,212,35,13,27,26,11,11,3,206,61,41,5,252,114,40,239,73,72,226,103,226,146,105,136,154,193,82,69,242,36,199,26,113,101,177,132,40,138,82,249,168,252,165,194,84,142,85,138,68,71,63,70,6,102,128,48,182,88,124,226,13,25,8,154,19,29,192,110,132,102,166,110,232,28,216,142,191,191,116,12,74,134,53,123,214,203,189,114,39,193,163,208,141,208,90,9,71,189,174,81,33,130,3,141,156,83,28,80,5,109,184,199,136,77,36,13,18,35,136,139,13,209,57,155,145,168,37,210,153,70,96,169,7,170,222,221,180,170,169,172,200,55,105,124,148,101,47,167,34,85,106,59,132,118,65,179,203,192,145,187,148,133,158,101,131,135,53,51,0,151,129,117,166,11,89,136,139,146,138,25,11,144,130,238,122,129,245,225,171,50,82,154,171,100,105,193,87,36,80,63,242,42,0,202,3,201,133,193,18,248,67,46,161,70,216,78,216,78,216,106,241,10,0,225,243,155,72,174,78,30,213,115,145,103,17,6,228,87,132,244,178,150,26,122,74,49,171,123,17,179,164,126,134,165,211,164,35,20,232,92,150,254,241,186,98,83,167,230,80,244,73,124,184,3,81,51,227,114,137,107,93,101,114,95,21,182,244,120,43,216,20,36,101,189,168,79,72,182,136,119,240,112,2,89,210,198,152,52,200,98,242,49,225,158,57,19,104,1,146,40,79,208,7,175,74,196,96,58,29,73,159,10,147,90,193,90,195,202,34,45,207,154,205,100,127,72,69,68,215,236,25,135,160,217,127,28,223,50,88,226,233,240,89,76,120,24,222,128,1,32,166,235,65,71,76,131,225,237,112,73,124,13,100,210,223,117,27,0 };
static const uint8_t a3_warm_stream2[] = { 11,9,1,16,0,7,16,4,0,4,0,4,0,10,121,1,0,64,192,156,236,148,254,122,167,128,255,127,255,1,0,0,0,0,0,200,77,19,0,57,237,134,110,2,0,14,7,32,238,109,158,230,109,251,233,127,98,87,0,128,1,8,32,4,0,0,0,0,0,32,0,0,0,0,0,0,0,0,0,2,0,2,0,0,128,0,0,0,128,0,170,0,36,3,235,15,172,94,95,190,109,194,122,139,251,51,222,182,183,253,199,38,172,239,120,167,24,69,59,236,44,207,241,203,149,181,171,162,88,253,120,121,253,186,9,235,29,100,19,214,87,124,95,109,194,254,240,123,119,59,93,239,167,203,25,151,35,142,219,219,251,225,134,203,246,23,158,158,176,61,227,116,222,157,246,135,243,61,252,73,172,56,146,141,108,184,80,15,31,101,224,216,160,36,70,155,77,217,28,249,129,36,142,49,215,146,130,79,198,20,81,100,24,80,18,47,152,217,24,179,148,36,10,82,84,149,113,202,86,72,11,162,120,33,109,25,249,17,146,56,152,204,27,36,113,240,194,142,153,141,97,28,107,203,17,37,163,77,162,189,55,32,141,136,242,159,173,19,237,194,108,162,253,192,14,154,38,38,227,8,203,85,35,74,226,177,1,127,22,214,40,218,161,78,89,145,196,67,155,171,22,86,210,150,49,72,207,40,137,97,180,56,68,65,176,26,101,100,45,100,11,188,231,210,38,228,71,40,137,97,226,162,29,188,234,115,120,19,199,46,153,120,17,82,40,141,140,153,28,63,233,175,9,15,13,72,35,178,98,206,214,139,118,33,210,226,72,132,37,87,237,48,146,34,63,224,185,106,196,191,26,187,145,181,52,96,242,37,140,185,72,86,111,48,89,158,216,16,141,221,27,144,70,116,12 };
static const uint8_t a3_warm_stream3[] = { 19,9,241,14,0,0,144,10,121,1,0,64,200,221,255,129,238,127,247,128,255,126,255,217,4,0,0,0,138,3,24,196,13,1,0,192,1,66,156,3,0,0,0,96,39,169,0,0,28,10,3,36,40,0,12,140,0,0,0,0,0,0,47,0,4,235,73,8,113,86,52,247,26,70,227,241,133,140,183,110,64,27,193,147,215,79,133,65,49,201,29,99,189,64,223,5,240,247,251,249,17,142,24,12,174,247,163,183,218,194,144,238,247,249,202,55,82,16,168,202,139,34,171,140,178,7,67,16,86,104,65,101,148,97,25,36,121,183,219,182,109,239,57,21,182,109,7,98,175,254,228,11,102,145,142,12,108,19,190,134,0,26,156,159,44,71,202,76,231,71,26,160,154,235,76,246,40,139,150,61,18,136,6,218,142,106,77,225,186,120,254,216,203,53,30,1,231,190,201,177,200,7,124,98,236,103,110,43,35,167,49,120,192,220,42,71,136,118,116,201,29,162,144,118,145,86,110,120,169,186,161,82,149,33,249,150,131,106,78,224,214,219,10,77,154,105,83,86,144,254,189,255,201,88,70,72,87,84,115,8,138,147,232,151,239,12,117,233,162,208,63,164,209,74,185,24,133,119,186,196,188,252,242,51,248,45,47,30,55,174,242,99,195,87,43,131,92,77,27,158,38,41,166,159,8,56,143,155,198,216,28,55,12,218,185,150,121,114,195,199,212,68,59,254,112,126,18,170,48,90,236,95,130,219,230,34,151,48,133,254,225,183,53,201,147,82,76,163,28,105,239,253,104,43,20,41,210,98,77,252,153,130,175,203,40,2,254,135,104,152,110,182,104,36,172,183,119,210,20,5 };
static const uint8_t a3_warm_stream4[] = { 11,9,1,91,1,0,16,10,121,1,0,64,193,253,63,137,239,124,207,174,255,254,255,177,187,141,0,0,95,146,46,237,118,187,5,254,151,63,201,168,94,15,0,232,118,160,107,147,36,121,121,201,1,0,0,0,0,200,77,219,0,58,146,97,55,176,101,27,205,218,150,53,33,166,173,161,178,252,194,143,252,114,245,111,0,0,0,163,192,118,52,56,24,133,152,121,99,109,18,242,125,239,89,199,75,162,157,156,192,150,8,36,107,213,65,100,173,90,237,254,26,151,145,67,62,121,124,203,165,121,114,246,250,253,105,202,68,18,179,165,240,238,48,202,189,9,54,102,75,107,58,203,112,103,210,249,214,195,114,237,46,209,193,206,5,148,168,206,0,128,229,191,164,111,189,236,170,103,110,105,187,95,146,2,218,14,49,102,3,145,105,224,228,229,160,82,167,252,216,42,73,84,179,118,22,226,229,41,255,133,182,31,142,187,18,177,137,3,8,79,29,177,200,150,61,147,9,203,17,154,128,133,23,180,97,64,0,85,249,46,188,76,4,41,156,42,33,126,166,135,97,155,88,211,220,251,191,112,34,26,119,109,225,249,93,201,17,120,49,5,137,205,245,28,20,104,39,196,190,168,94,244,44,56,129,187,169,52,128,63,29,51,228,131,70,126,168,237,12,16,101,54,47,241,109,105,9,211,18,255,0,124,134,31,102,202,191,184,91,248,149,120,239,116,76,160,157,9,122,81,106,34,163,25,249,125,68,253,146,80,152,145,100,242,108,58,237,68,152,128,144,235,72,232,69,34,157,41,179,182,46,238,92,70,129,236,255,194,245,138,193,86,246,92,233,112,9,69,58,29,8,1,14,36,168,44,27,131,161,231,118,98,30,87,184,221,209,207,98,169,151,48,117,84,37,68,228,115,63,39,199,9,21,100,89,7,49,76,248,2,120,180,86,27,62,11,1,77,59,61,116,235,26,59,245,254,43,126,124,124,255,210,96,245,63,14,11,84,127,84,144,146,99,116,117,243,21,175,31,191,125,118,55,95,78,138,67,133,110,230,212,195,75,15,186,81,152,141,16,242,56,38,22,82,196,146,71,168,121,233,125,233,193,50,205,214,252,124,125,219,53,219,198,213,47,112,237,161,122,154,138,221,142,104,15,21,181,148,99,165,86,142,220,22,154,146,15,148,218,209,223,170,227,81,160,8,131,47,187,169,228,112,168,100,78,137,114,108,55,174,221,180,27,22,163,226,131,241,133,54,23,42,93,86,186,177,109,54,185,42,179,84,28,43,26,39,187,43,103,25,40,77,71,215,182,44,108,236,211,60,146,216,167,207,205,127,239,219,221,126,251,246,234,246,3,203,236,19,38,127,34,215,231,0,27,8,95,94,191,3,57,186,250,229,29,117,33,223,43,150,232,41,241,200,70,61,186,59,186,228,229,172,120,184,14,28,6,4,47,232,200,77,37,27,133,43,219,128,62,207,93,34,228,2,101,57,37,194,239,57,27,169,71,231,195,89,147,215,225,81,232,186,116,174,222,186,135,158,162,159,147,129,21,31,58,150,15,20,134,252,136,44,99,46,4,227,145,212,203,221,197,156,82,190,214,192,75,22,248,66,224,147,228,66,125,237,234,29,203,201,102,253,215,213,18,221,19,56,130,13,58,135,64,212,171,91,173,255,4,71,176,92,114,240,134,85,181,90,63,187,213,250,47,240,250,249,153,21,103,78,9,202,39,241,201,173,214,127,7,47,146,13,29,161,204,226,86,235,127,98,158,165,119,43,205,35,33,219,64,5,84,74,46,200,33,204,37,178,171,155,6,111,141,171,247,187,197,18,135,234,105,225,182,145,19,137,55,42,35,139,55,248,96,84,192,162,150,35,186,187,187,14,108,164,147,15,180,132,13,58,81,96,159,240,64,23,42,119,167,48,127,38,65,226,148,238,143,53,240,137,213,119,9,36,80,43,44,167,37,92,161,196,103,170,129,239,74,113,78,184,14,36,35,159,6,115,33,139,121,22,0,163,47,103,93,34,23,210,26,216,71,150,222,29,170,169,176,216,19,242,52,149,220,207,129,84,103,54,196,92,96,185,167,122,225,26,50,88,198,33,110,15,241,189,6,182,209,41,188,194,23,82,99,221,198,60,178,25,245,133,88,221,137,47,36,75,93,252,90,44,220,110,30,71,95,238 };
static const uint8_t a3_warm_stream5[] = { 11,1,50,77,1,0,144,10,121,1,0,64,213,222,255,129,254,249,175,142,255,255,255,177,187,141,0,0,95,214,44,237,109,119,247,176,255,127,89,137,118,205,0,128,26,184,91,155,36,201,235,203,27,0,0,0,0,200,105,19,0,189,27,0,0,15,0,209,136,166,4,255,47,125,184,0,225,112,40,127,62,87,255,235,182,237,73,7,91,219,192,6,29,91,217,6,251,4,232,151,148,16,40,156,106,135,170,170,78,213,169,190,201,81,94,147,79,252,127,58,1,209,240,231,229,36,30,134,42,188,197,45,35,56,23,43,32,218,44,98,116,159,125,202,34,1,38,149,54,211,192,118,137,76,0,172,229,166,140,156,224,150,135,207,241,223,121,138,68,139,253,15,24,28,112,47,240,110,96,110,43,167,201,237,251,147,164,63,242,229,128,75,187,232,88,1,242,8,96,177,190,254,77,128,244,136,4,28,92,214,71,151,73,254,4,72,163,139,67,26,151,168,113,49,228,17,40,154,132,224,95,26,247,128,148,182,219,252,218,206,120,195,99,16,176,220,117,110,162,191,169,104,18,207,136,101,138,80,214,134,205,10,207,3,54,147,212,165,92,4,64,208,238,9,21,95,120,31,129,49,187,247,34,249,122,31,156,168,131,157,26,66,64,25,155,188,22,47,203,187,144,245,11,9,134,70,150,73,98,208,247,129,78,3,96,115,237,168,221,64,114,212,0,4,226,12,53,196,150,233,147,217,99,129,128,167,123,8,215,234,6,49,17,10,87,77,173,224,68,74,38,221,40,203,242,98,47,208,95,137,200,42,142,3,239,232,194,214,176,2,211,10,217,54,210,155,1,9,168,52,0,246,9,152,168,192,176,93,162,26,2,107,119,104,251,32,52,47,196,212,218,180,100,222,54,127,23,218,151,192,202,186,192,5,42,208,87,192,140,134,9,13,143,244,183,89,210,128,113,16,77,112,100,82,193,248,133,217,134,31,178,186,159,14,220,124,213,44,106,177,14,132,195,8,228,13,17,208,16,47,128,178,111,75,203,166,29,155,13,80,246,121,161,238,246,2,200,199,221,22,232,214,221,150,230,41,80,152,72,158,199,64,150,203,225,225,254,199,199,79,239,127,220,191,133,254,242,238,254,243,7,188,127,121,64,250,230,199,27,232,47,159,190,62,188,255,254,253,254,203,231,184,16,67,190,226,175,102,210,46,248,45,117,27,94,241,185,98,73,105,23,100,171,56,142,221,240,177,162,110,20,63,95,190,130,148,83,60,59,45,49,110,208,163,207,35,233,56,21,165,21,46,213,78,252,152,222,232,161,121,74,187,110,147,40,74,93,111,68,249,115,185,160,22,147,42,168,94,150,80,229,171,227,122,68,94,80,237,119,175,79,56,241,166,193,138,163,216,33,126,190,237,128,196,158,43,89,104,104,119,74,66,74,114,222,9,246,132,24,90,73,129,29,125,58,35,116,24,36,192,174,185,119,166,22,216,81,213,174,23,188,142,92,12,51,233,119,23,27,143,134,252,216,182,46,6,199,220,71,93,225,128,179,222,24,56,59,37,233,151,94,162,31,14,174,50,211,141,202,22,23,176,237,68,144,100,160,247,209,237,46,102,108,232,108,133,106,215,128,151,73,7,45,3,12,239,82,82,139,52,72,159,141,146,51,203,110,250,239,224,250,130,199,136,18,89,104,86,60,55,219,253,219,7,104,73,94,135,43,35,28,191,255,176,36,90,70,113,157,57,60,94,55,219,195,66,198,151,108,141,177,254,5,93,216,54,188,87,59,135,159,104,158,117,29,169,164,72,209,249,170,72,97,253,233,203,213,138,206,198,248,133,211,25,201,30,31,104,116,105,152,233,29,200,237,58,226,130,158,254,166,86,149,134,11,79,172,195,171,223,93,130,98,230,66,97,199,93,97,233,163,30,79,128,252,148,64,56,38,93,135,187,17,137,137,49,89,50,48,15,44,247,106,159,108,31,168,94,96,135,69,58,156,154,246,163,223,77,172,135,85,177,114,50,22,250,95,10,225,196,64,137,4,7,108,59,47,24,70,103,104,165,203,239,118,194,13,231,18,198,10,69,198,56,83,187,52,172,154,251,56,242,74,86,211,70,249,59,110,16,155,71,30,46,215,71,210,134,67,146,75,25,189,143,138,78,66,219,41,71,74,59,209,109,155,230,10,127,76,56,177,19,124,228,62,156,30,8,100,199,98,242,40,206,194,42,89,157,177,106,101,76,167,84,24,54,229,6,43,102,35,97,232,227,198,186,44,115,216,202,218,39,150,212,237,12,154,199,9,182,223,141,75,203,20,109,139,221,133,174,145,90,226,127,34,176,184,114,107,39,31,3,70,194,10,103,134,220,25,9,86,240,156,62,164,236,88,119,45,59,22,171,244,166,12 };
static const uint8_t a3_warm_stream6[] = { 19,1,241,76,1,0,144,10,121,1,0,64,213,222,255,129,254,249,175,142,255,255,255,65,185,173,0,0,239,154,52,201,218,109,135,255,222,101,33,186,223,12,0,168,129,255,215,38,73,114,189,220,0,0,0,0,168,55,105,38,0,167,145,195,5,145,8,20,136,0,0,0,0,0,0,62,0,172,154,197,0,235,98,137,191,22,6,211,206,53,21,121,246,46,119,166,104,61,106,40,232,130,199,226,13,242,65,49,75,214,250,135,233,26,51,152,134,22,132,249,221,242,156,74,146,234,159,17,168,122,31,247,167,112,165,39,71,159,74,230,206,237,238,238,238,122,16,103,239,160,229,218,186,255,164,85,16,4,80,64,171,160,5,241,43,180,148,182,205,182,109,110,171,155,115,110,186,185,80,193,110,8,20,225,1,80,0,128,124,0,0,208,182,240,94,146,182,77,146,36,73,242,0,214,240,231,114,98,15,67,9,111,226,230,17,156,197,50,136,54,65,140,156,179,167,44,28,96,82,210,166,27,216,150,200,24,192,90,54,101,248,4,55,63,252,29,255,201,35,18,5,251,15,24,12,184,11,188,19,152,211,202,209,100,251,126,146,244,35,159,15,184,180,69,199,20,32,71,0,197,122,253,235,0,233,97,9,56,24,214,135,46,149,252,14,144,70,139,67,52,86,163,38,67,142,64,161,137,9,190,165,225,30,32,165,57,109,190,182,83,222,112,25,4,88,206,117,78,162,223,84,84,137,199,138,101,20,161,232,13,14,43,248,61,192,102,36,181,148,11,3,8,218,222,80,241,194,123,11,172,217,221,77,242,120,30,56,161,14,58,53,152,128,50,154,188,52,47,229,93,144,245,133,4,69,35,97,18,27,204,125,64,167,6,176,185,116,212,54,144,140,26,0,129,112,134,18,98,147,233,35,179,135,5,2,60,57,67,24,221,13,196,132,80,112,213,168,21,56,145,36,19,211,40,150,197,131,61,129,126,37,34,86,49,14,60,175,46,180,134,10,76,17,178,53,210,235,1,9,72,105,0,216,59,96,163,2,197,182,68,213,4,214,206,75,219,131,208,92,136,201,104,83,200,188,54,127,22,218,75,96,201,90,224,2,42,144,87,192,88,13,19,52,92,210,159,195,146,4,140,65,52,129,35,149,10,202,47,76,27,190,200,202,253,116,192,205,171,102,145,17,107,67,56,140,194,112,132,231,23,244,93,28,14,157,216,17,186,23,238,251,11,34,31,131,127,223,219,18,228,194,249,243,112,184,149,104,243,234,116,182,10,40,44,214,27,184,134,8,181,204,18,40,184,45,234,148,108,240,27,100,104,144,207,83,69,219,121,81,63,60,58,30,72,87,100,236,192,58,218,118,26,110,8,189,148,184,191,126,163,150,37,81,147,86,8,7,168,205,117,21,3,253,165,180,198,109,84,226,205,250,102,164,214,77,227,149,51,162,238,250,38,186,67,236,16,153,116,193,48,45,84,59,143,215,149,181,83,77,255,75,226,91,147,29,45,217,37,113,215,5,102,159,171,141,143,135,164,37,197,124,18,136,130,24,38,41,1,251,92,193,76,117,131,36,16,90,231,100,105,3,123,87,123,237,44,94,155,97,21,227,17,243,15,67,51,142,99,138,193,179,78,239,79,21,204,250,102,98,14,74,49,118,39,233,60,128,46,171,188,119,142,220,197,227,134,74,49,225,194,39,159,98,198,1,107,79,141,170,137,40,139,1,90,37,128,24,210,74,155,12,200,92,131,82,153,237,52,253,119,241,121,194,62,222,180,121,138,195,250,15,21,129,168,248,242,80,166,94,191,255,176,21,38,102,11,93,229,145,223,231,127,10,59,182,134,213,198,147,116,231,195,99,14,149,30,55,190,246,68,77,37,210,200,58,22,47,54,222,179,171,53,93,131,249,139,253,159,197,153,166,24,67,6,50,99,194,6,227,229,185,19,25,242,238,42,3,63,222,40,30,61,158,33,73,219,107,147,39,182,185,194,251,245,137,88,146,208,107,49,212,195,123,22,18,115,177,85,34,59,182,164,201,119,12,128,221,178,2,94,77,231,53,31,101,191,172,139,181,155,185,89,8,65,225,79,201,2,18,60,238,29,245,201,212,206,144,223,227,134,247,224,246,252,169,248,50,172,210,41,3,69,235,244,171,22,178,155,225,237,111,56,32,182,174,186,66,94,31,164,121,64,10,173,249,156,222,97,37,117,220,114,149,140,27,246,56,180,158,154,165,224,197,110,224,170,211,131,145,80,114,98,53,249,144,96,112,39,123,0,69,59,115,5,165,195,112,40,15,176,152,121,193,48,252,205,190,253,229,246,132,206,196,86,122,220,170,117,221,128,253,30,220,38,150,232,216,246,41,12,205,210,150,255,11,202,22,202,99,220,252,72,24,73,107,92,149,247,241,146,236,192,90,225,210,78,148,83,219,137,213,58,99,40,19 };
static uint8_t a3_warm_out[2048];
static uint8_t a3_warm_scratch[64 * 1024];
void aurora3_raw_warm(void) {
    for (int i = 0; i < 2; i++) {
        (void)decompress_block(a3_warm_stream, sizeof a3_warm_stream, a3_warm_out, 2048, 0,
                               a3_warm_scratch, sizeof a3_warm_scratch);
        (void)decompress_block(a3_warm_stream2, sizeof a3_warm_stream2, a3_warm_out, 512, 0,
                               a3_warm_scratch, sizeof a3_warm_scratch);
        (void)decompress_block(a3_warm_stream3, sizeof a3_warm_stream3, a3_warm_out, 512, 0,
                               a3_warm_scratch, sizeof a3_warm_scratch);
        (void)decompress_block(a3_warm_stream4, sizeof a3_warm_stream4, a3_warm_out, 2048, 0,
                               a3_warm_scratch, sizeof a3_warm_scratch);
        (void)decompress_block(a3_warm_stream5, sizeof a3_warm_stream5, a3_warm_out, 2048, 0,
                               a3_warm_scratch, sizeof a3_warm_scratch);
        (void)decompress_block(a3_warm_stream6, sizeof a3_warm_stream6, a3_warm_out, 2048, 0,
                               a3_warm_scratch, sizeof a3_warm_scratch);
    }
}

size_t aurora3_decompress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    if (n < 16) return (size_t)-1;
    uint32_t magic, orig, block, nblocks;
    memcpy(&magic, src, 4);
    memcpy(&orig, src + 4, 4);
    memcpy(&block, src + 8, 4);
    memcpy(&nblocks, src + 12, 4);
    if (magic != A3_MAGIC) return (size_t)-1;
    if (block == 0 || block > (8u << 20)) return (size_t)-1;
    if (orig > cap) return (size_t)-1;
    uint64_t want = ((uint64_t)orig + block - 1) / block;
    if (nblocks != want) return (size_t)-1;
    size_t pos = 16, off = 0;
    for (uint32_t b = 0; b < nblocks; b++) {
        if (pos + 8 > n) return (size_t)-1;
        uint32_t csize, usize;
        memcpy(&csize, src + pos, 4);
        memcpy(&usize, src + pos + 4, 4);
        pos += 8;
        if (usize == 0 || usize > block) return (size_t)-1;
        if (off + usize > orig) return (size_t)-1;
        if (csize == 0) {
            if (pos + usize > n) return (size_t)-1;
            memcpy(dst + off, src + pos, usize);
            pos += usize;
        } else {
            if (pos + csize > n) return (size_t)-1;
            if (decompress_block(src + pos, csize, dst, usize, (uint32_t)off, NULL, 0) != usize) return (size_t)-1;
            pos += csize;
        }
        off += usize;
    }
    return orig;
}
