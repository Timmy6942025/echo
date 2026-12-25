/* Aurora6: small-file LZ77 + static Huffman codec (profile 52 / block codec
 * 11).  Optimal DP parse with fractional prices, 4-stream context-modeled
 * literal Huffman, separate LL/ML/OF sequence tables with rep-rank symbols,
 * backward bitstreams.  Opt-in profile; decode >=200 MB/s on small files. */
#include "aurora6.h"
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>

#define A6_MAXLEN 65536u
#define A6_MAXWIN (1u << 23)
#define A6_LIT_BITS 10
#define A6_SEQ_BITS 10
#define A6_LIT_TAB (1u << A6_LIT_BITS)
#define A6_SEQ_TAB (1u << A6_SEQ_BITS)
#define A6_NLL 61
#define A6_NML 52
#define A6_NOF 96
#define A6_NREP 2
#define A6_DP_MAX (1u << 20)
#define A6_RING 131072u
#define A6_RING_MASK (A6_RING - 1u)
#define A6_INF 0xFFFFFFFFu

static _Thread_local const char *g_a6_error = "ok";
const char *aurora6_error(void) { return g_a6_error; }

/* ---- symbol base tables ---- */
static const uint32_t a6_ll_base[62] = {
    0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,
    16,18,20,22,24,28,32,40,48,64,96,128,192,256,384,512,768,
    1024,1536,2048,3072,4096,6144,8192,12288,16384,24576,32768,
    49152,65536,98304,131072,262144,524288,
    1048576,2097152,4194304,8388608,16777216,33554432,67108864,
    134217728,268435456,536870912,1073741824,2147483648u
};
static const uint32_t a6_ml_base[53] = {
    0,3,4,5,6,7,8,9,10,12,14,16,20,24,32,40,
    48,64,96,128,192,256,384,512,768,1024,1536,2048,3072,4096,
    6144,8192,12288,16384,24576,32768,49152,
    65536,131072,262144,524288,1048576,2097152,4194304,8388608,
    16777216,33554432,67108864,134217728,268435456,536870912,
    1073741824,2147483648u
};
static uint8_t a6_ll_eb[A6_NLL], a6_ml_eb[A6_NML];
static uint32_t a6_of_base_a3[A6_NOF], a6_of_base_e32[A6_NOF];
static uint8_t a6_of_eb_a3[A6_NOF], a6_of_eb_e32[A6_NOF];
static uint32_t a6_ll_base_2s[64], a6_ml_base_a3[64];
static uint8_t a6_ll_eb_2s[64], a6_ml_eb_a3[64];
static uint8_t a6_ctxmap[13][256];
static uint8_t a6_nctx[13] = { 1, 2,2,2,2,2,2,2,2, 4,4,4,4 };
static uint32_t a6_mask[33];
static uint8_t a6_pair_a[48], a6_pair_b[48];
static uint8_t a6_pair_len[49];
static uint16_t a6_pair_code[49];
static uint8_t a6_pair_idx[121];
static uint16_t a6_pair_dec[1024];
static uint8_t a6_single_len[11];
static uint16_t a6_single_code[11];
static uint16_t a6_single_dec[1024];
static int a6_inited = 0;

static inline int a6_is_alpha(int b) { int lo = b | 32; return lo >= 'a' && lo <= 'z'; }
static inline int a6_is_lower(int b) { return b >= 'a' && b <= 'z'; }
static inline int a6_is_vowel(int b) { int lo = b | 32; return lo == 'a' || lo == 'e' || lo == 'i' || lo == 'o' || lo == 'u'; }
static inline int a6_is_alnum(int b) { return a6_is_alpha(b) || (b >= '0' && b <= '9'); }
static inline int a6_is_print(int b) { return b >= 32 && b < 127; }
static inline int a6_is_space(int b) { return b == 32 || b == 10 || b == 9 || b == 13; }
static inline int a6_is_punct(int b) { return a6_is_print(b) && !a6_is_alnum(b); }

static void a6_codes(const uint8_t *len, int nsym, uint16_t *code) {
    uint16_t count[16] = {0}, next[16];
    int maxb = 0;
    for (int i = 0; i < nsym; i++) if (len[i]) { count[len[i]]++; if (len[i] > maxb) maxb = len[i]; }
    uint32_t c = 0;
    for (int b = 1; b <= maxb; b++) { next[b] = (uint16_t)c; c = (c + count[b]) << 1; }
    for (int i = 0; i < nsym; i++) code[i] = len[i] ? next[len[i]]++ : 0;
}
static void a6_dec_table(uint16_t *tab, const uint8_t *len, int nsym) {
    for (int i = 0; i < 1024; i++) tab[i] = 0;
    uint16_t code[128];
    a6_codes(len, nsym, code);
    for (int s = 0; s < nsym; s++) if (len[s]) {
        uint32_t l = len[s];
        uint32_t start = (uint32_t)code[s] << (10 - l);
        uint32_t n = 1u << (10 - l);
        uint16_t e = (uint16_t)((s << 4) | l);
        for (uint32_t i = 0; i < n; i++) tab[start + i] = e;
    }
}

static void a6_init(void) {
    if (__atomic_load_n(&a6_inited, __ATOMIC_ACQUIRE)) return;
    for (int s = 0; s < A6_NLL; s++) {
        uint32_t d = a6_ll_base[s + 1] - a6_ll_base[s];
        a6_ll_eb[s] = (uint8_t)(31 - __builtin_clz(d));
    }
    for (int s = 0; s < A6_NML; s++) {
        if (s == 0) { a6_ml_eb[s] = 0; continue; }
        uint32_t d = a6_ml_base[s + 1] - a6_ml_base[s];
        a6_ml_eb[s] = (uint8_t)(31 - __builtin_clz(d));
    }
    for (int s = 0; s < A6_NOF; s++) {
        a6_of_base_a3[s] = 0; a6_of_eb_a3[s] = 0;
        a6_of_base_e32[s] = 0; a6_of_eb_e32[s] = 0;
    }
    a6_of_base_a3[0] = 0; a6_of_base_a3[1] = 1;
    a6_of_base_e32[0] = 0; a6_of_base_e32[1] = 1;
    for (int d = 1; d <= 3; d++) { a6_of_base_a3[1 + d] = (uint32_t)(d + 2); a6_of_eb_a3[1 + d] = 0; }
    for (int s = 5; s <= 40 && s < A6_NOF; s++) {
        int k = 2 + ((s - 5) >> 1);
        int bit = (s - 5) & 1;
        a6_of_base_a3[s] = ((uint32_t)(2 | bit) << (k - 1)) + 2;
        a6_of_eb_a3[s] = (uint8_t)(k - 1);
    }
    for (int d = 1; d <= 32; d++) { a6_of_base_e32[1 + d] = (uint32_t)(d + 2); a6_of_eb_e32[1 + d] = 0; }
    for (int s = 34; s < A6_NOF; s++) {
        int k = 5 + ((s - 34) >> 2);
        int top = (s - 34) & 3;
        a6_of_base_e32[s] = ((uint32_t)(4 | top) << (k - 2)) + 2;
        a6_of_eb_e32[s] = (uint8_t)(k - 2);
    }
    for (int s = 0; s < 64; s++) { a6_ll_base_2s[s] = 0; a6_ll_eb_2s[s] = 0; a6_ml_base_a3[s] = 0; a6_ml_eb_a3[s] = 0; }
    for (int s = 0; s < 16; s++) { a6_ll_base_2s[s] = (uint32_t)s; a6_ll_eb_2s[s] = 0; }
    for (int s = 16; s < 64; s++) {
        int k = 4 + ((s - 16) >> 1);
        int bit = (s - 16) & 1;
        a6_ll_base_2s[s] = (uint32_t)(2 | bit) << (k - 1);
        a6_ll_eb_2s[s] = (uint8_t)(k - 1);
    }
    for (int s = 1; s <= 15; s++) { a6_ml_base_a3[s] = (uint32_t)(s + 2); a6_ml_eb_a3[s] = 0; }
    for (int s = 16; s < 64; s++) {
        int k = 4 + ((s - 16) >> 1);
        int bit = (s - 16) & 1;
        a6_ml_base_a3[s] = ((uint32_t)(2 | bit) << (k - 1)) + 2;
        a6_ml_eb_a3[s] = (uint8_t)(k - 1);
    }
    for (int i = 0; i < 256; i++) {
        a6_ctxmap[0][i] = 0;
        a6_ctxmap[1][i] = (uint8_t)a6_is_alpha(i);
        a6_ctxmap[2][i] = (uint8_t)a6_is_lower(i);
        a6_ctxmap[3][i] = (uint8_t)a6_is_vowel(i);
        a6_ctxmap[4][i] = (uint8_t)a6_is_alnum(i);
        a6_ctxmap[5][i] = (uint8_t)a6_is_print(i);
        a6_ctxmap[6][i] = (uint8_t)(i >= 128);
        a6_ctxmap[7][i] = (uint8_t)a6_is_space(i);
        a6_ctxmap[8][i] = (uint8_t)a6_is_punct(i);
        int c4a = a6_is_alpha(i) ? 0 : ((i >= '0' && i <= '9') ? 1 : (a6_is_space(i) ? 2 : 3));
        int c4p = a6_is_alpha(i) ? 0 : ((i >= '0' && i <= '9') ? 1 : (a6_is_print(i) ? 2 : 3));
        int c4v = a6_is_vowel(i) ? 0 : (a6_is_alpha(i) ? 1 : (a6_is_space(i) ? 2 : 3));
        a6_ctxmap[9][i] = (uint8_t)c4a;
        a6_ctxmap[10][i] = (uint8_t)c4p;
        a6_ctxmap[11][i] = (uint8_t)(i >> 6);
        a6_ctxmap[12][i] = (uint8_t)c4v;
    }
    for (int i = 0; i < 33; i++) a6_mask[i] = i == 0 ? 0u : (i >= 32 ? 0xFFFFFFFFu : ((1u << i) - 1u));
    static const uint8_t pairs[48][2] = {
        {9,10},{9,0},{8,8},{8,9},{9,9},{8,10},{10,10},{7,8},{10,0},{7,9},{8,0},{7,10},
        {8,7},{7,7},{9,8},{10,9},{6,6},{6,5},{6,9},{6,4},{6,7},{7,6},{6,8},{8,6},
        {9,7},{5,4},{7,0},{5,8},{6,10},{4,5},{0,10},{7,5},{8,5},{0,9},{10,8},{5,6},
        {9,6},{5,7},{5,5},{5,10},{4,4},{7,4},{6,3},{9,5},{6,0},{5,9},{10,7},{3,5}
    };
    static const uint8_t plen[49] = {
        4,4,4,4,4,4,4,5,5,5,5,5,5,5,5,6,6,6,6,6,6,6,6,6,6,6,6,6,7,7,7,7,
        7,7,7,7,7,8,8,8,8,9,9,8,9,9,9,9,7
    };
    static const uint8_t slen[11] = { 6,6,5,4,3,3,3,3,3,3,3 };
    for (int i = 0; i < 48; i++) { a6_pair_a[i] = pairs[i][0]; a6_pair_b[i] = pairs[i][1]; }
    for (int i = 0; i < 49; i++) a6_pair_len[i] = plen[i];
    for (int i = 0; i < 121; i++) a6_pair_idx[i] = 48;
    for (int i = 0; i < 48; i++) a6_pair_idx[pairs[i][0] * 11 + pairs[i][1]] = (uint8_t)i;
    a6_codes(a6_pair_len, 49, a6_pair_code);
    a6_dec_table(a6_pair_dec, a6_pair_len, 49);
    for (int i = 0; i < 11; i++) a6_single_len[i] = slen[i];
    a6_codes(a6_single_len, 11, a6_single_code);
    a6_dec_table(a6_single_dec, a6_single_len, 11);
    __atomic_store_n(&a6_inited, 1, __ATOMIC_RELEASE);
}
/* Fill the tables before main() so parallel block decode workers and the
 * first Aurora6 call never race on the lazy init. */
__attribute__((constructor)) static void aurora6_tables_ctor(void) { a6_init(); }

/* ---- varints ---- */
static inline uint8_t *a6_put_varint(uint8_t *p, uint64_t v) {
    while (v >= 128) { *p++ = (uint8_t)(v | 0x80); v >>= 7; }
    *p++ = (uint8_t)v;
    return p;
}
static inline int a6_get_varint(const uint8_t **pp, const uint8_t *end, uint64_t *out) {
    const uint8_t *p = *pp;
    uint64_t v = 0;
    int shift = 0;
    while (p < end && shift < 64) {
        uint8_t b = *p++;
        v |= (uint64_t)(b & 0x7F) << shift;
        if (!(b & 0x80)) { *pp = p; *out = v; return 0; }
        shift += 7;
    }
    return -1;
}
static inline size_t a6_varint_len(uint64_t v) {
    size_t n = 1;
    while (v >= 128) { v >>= 7; n++; }
    return n;
}

/* ---- bit reversal / backward bit writer ---- */
static inline uint32_t a6_rbit32(uint32_t v) {
#if defined(__aarch64__)
    uint32_t r;
    __asm__("rbit %w0, %w1" : "=r"(r) : "r"(v));
    return r;
#else
    v = ((v & 0x55555555u) << 1) | ((v >> 1) & 0x55555555u);
    v = ((v & 0x33333333u) << 2) | ((v >> 2) & 0x33333333u);
    v = ((v & 0x0F0F0F0Fu) << 4) | ((v >> 4) & 0x0F0F0F0Fu);
    v = ((v & 0x00FF00FFu) << 8) | ((v >> 8) & 0x00FF00FFu);
    return (v << 16) | (v >> 16);
#endif
}
static inline uint32_t a6_revbits(uint32_t v, int nb) {
    if (!nb) return 0;
    return a6_rbit32(v) >> (32 - nb);
}
typedef struct { uint8_t *p, *end; uint64_t buf; int n; } A6RW;
static inline void a6_rw_raw(A6RW *w, uint32_t v, int nb) {
    if (!nb) return;
    w->buf |= (uint64_t)(v & ((1u << nb) - 1u)) << w->n;
    w->n += nb;
    while (w->n >= 32 && w->p + 4 <= w->end) {
        uint32_t x = (uint32_t)w->buf;
        w->p[0] = (uint8_t)x; w->p[1] = (uint8_t)(x >> 8);
        w->p[2] = (uint8_t)(x >> 16); w->p[3] = (uint8_t)(x >> 24);
        w->p += 4; w->buf >>= 32; w->n -= 32;
    }
    while (w->n >= 8) {
        if (w->p < w->end) *w->p++ = (uint8_t)w->buf;
        w->buf >>= 8; w->n -= 8;
    }
}
static void a6_rw_flush(A6RW *w) {
    while (w->n > 0) {
        if (w->p < w->end) *w->p++ = (uint8_t)w->buf;
        w->buf >>= 8; w->n -= 8;
    }
}

/* ---- backward bit reader ---- */
typedef struct {
    const uint8_t *ptr;
    const uint8_t *end;
    uint64_t bits;
    int64_t avail;
    uint32_t consumed;
    int bad;
} A6BR;
static inline uint64_t a6_ld64(const uint8_t *p) {
    uint64_t v;
    memcpy(&v, p, 8);
    return v;
}
static inline uint64_t a6_ld64_left(const uint8_t *p, const uint8_t *end) {
    size_t n = (size_t)(end - p);
    if (n >= 8) return a6_ld64(p);
    uint64_t v = 0;
    for (size_t i = 0; i < n; i++) v |= (uint64_t)p[i] << (8 * i);
    return n ? v << (64 - 8 * n) : 0;
}
static inline void a6_br_init(A6BR *b, const uint8_t *p, size_t n) {
    b->end = p + n;
    b->bad = 0;
    uint64_t v;
    if (n >= 8) {
        b->ptr = p + n - 8;
        b->avail = (int64_t)(n - 8);
        v = a6_ld64(b->ptr);
    } else {
        b->ptr = p;
        b->avail = -1;
        v = 0;
        for (size_t i = 0; i < n; i++) v |= (uint64_t)p[i] << (8 * i);
        if (n) v <<= (64 - 8 * n);
    }
    uint8_t last = n ? p[n - 1] : 0;
    if (!last) { b->bad = 1; b->bits = 0; b->consumed = 64; return; }
    uint32_t hb = (uint32_t)(31 - __builtin_clz((unsigned)last));
    b->consumed = 8u - hb;
    b->bits = v << b->consumed;
}
static __attribute__((noinline)) void a6_br_reload_slow(A6BR *b) {
    if (b->avail > 0) {
        b->ptr -= b->avail;
        b->consumed -= (uint32_t)b->avail * 8u;
        b->avail = 0;
    }
    if (b->consumed >= 64) { b->bits = 0; b->consumed = 64; }
    else b->bits = a6_ld64_left(b->ptr, b->end) << b->consumed;
}
static inline void a6_br_reload(A6BR *b) {
    int64_t nb = (int64_t)(b->consumed >> 3);
    if (__builtin_expect(nb <= b->avail, 1)) {
        b->ptr -= nb;
        b->avail -= nb;
        b->consumed &= 7u;
        b->bits = a6_ld64(b->ptr) << b->consumed;
    } else a6_br_reload_slow(b);
}
static inline uint32_t a6_br_read(A6BR *b, uint32_t nb) {
    uint32_t v = (uint32_t)((b->bits >> 1) >> (63 - nb));
    b->bits <<= nb;
    b->consumed += nb;
    return v;
}

/* ---- header bit writer/reader (MSB-first) ---- */
typedef struct { uint8_t *p, *end; uint64_t buf; int n; } A6BW;
static inline void a6_bw_put(A6BW *w, uint32_t v, int nb) {
    if (!nb) return;
    w->buf = (w->buf << nb) | (v & ((1u << nb) - 1u));
    w->n += nb;
    while (w->n >= 8) {
        w->n -= 8;
        if (w->p < w->end) *w->p++ = (uint8_t)(w->buf >> w->n);
    }
    if (w->n) w->buf &= (1ull << w->n) - 1u;
}
static void a6_bw_flush(A6BW *w) {
    if (w->n > 0) {
        if (w->p < w->end) *w->p++ = (uint8_t)(w->buf << (8 - w->n));
        w->n = 0; w->buf = 0;
    }
}
typedef struct { const uint8_t *p, *end; uint64_t buf; int n; int bad; } A6BRH;
static inline void a6_brh_fill(A6BRH *r, int need) {
    if (r->n < need) {
        if (r->p + 4 <= r->end) {
            uint32_t v;
            memcpy(&v, r->p, 4);
            r->buf = (r->buf << 32) | __builtin_bswap32(v);
            r->n += 32;
            r->p += 4;
        } else {
            while (r->n < need) {
                uint32_t b = 0;
                if (r->p < r->end) b = *r->p++;
                else r->bad = 1;
                r->buf = (r->buf << 8) | b;
                r->n += 8;
            }
        }
    }
}
static inline uint32_t a6_brh_get(A6BRH *r, int nb) {
    if (!nb) return 0;
    a6_brh_fill(r, nb);
    uint32_t v = (uint32_t)((r->buf >> (r->n - nb)) & ((1u << nb) - 1u));
    r->n -= nb;
    if (r->n) r->buf &= (1ull << r->n) - 1u; else r->buf = 0;
    return v;
}
static inline void a6_brh_align(A6BRH *r) {
    int rem = r->n & 7;
    if (rem) { r->n -= rem; if (r->n) r->buf &= (1ull << r->n) - 1u; else r->buf = 0; }
}
static inline uint32_t a6_dec_sym(A6BRH *r, const uint16_t *dec) {
    a6_brh_fill(r, 10);
    uint32_t idx = (uint32_t)((r->buf >> (r->n - 10)) & 1023u);
    uint16_t e = dec[idx];
    uint32_t len = e & 15;
    if (!len) { r->bad = 1; return 0xFFFFu; }
    r->n -= (int)len;
    if (r->n) r->buf &= (1ull << r->n) - 1u; else r->buf = 0;
    return e >> 4;
}

/* ---- Huffman length builder (bias search) ---- */
typedef struct { uint32_t w; int a, b, sym; } A6HNode;
static void a6_huff_lengths(const uint32_t *freq, int nsym, uint8_t *len, int maxBits) {
    int ns = 0;
    for (int i = 0; i < nsym; i++) if (freq[i]) ns++;
    if (ns == 0) { memset(len, 0, (size_t)nsym); return; }
    if (ns == 1) { memset(len, 0, (size_t)nsym); for (int i = 0; i < nsym; i++) if (freq[i]) len[i] = 1; return; }
    int alo = 0, ahi = 16;
    while (alo < ahi) {
        int attempt = (alo + ahi) >> 1;
        uint32_t bias = attempt ? (1u << (attempt - 1)) : 0;
        A6HNode nodes[512]; int heap[512], hn = 0, next = 0;
        for (int i = 0; i < nsym; i++) if (freq[i]) {
            nodes[next].w = freq[i] + bias; nodes[next].a = nodes[next].b = -1; nodes[next].sym = i;
            heap[hn] = next; int k = hn++;
            while (k > 0) { int p = (k - 1) >> 1; if (nodes[heap[p]].w <= nodes[heap[k]].w) break; int t = heap[p]; heap[p] = heap[k]; heap[k] = t; k = p; }
            next++;
        }
        while (hn > 1) {
            int a = heap[0]; heap[0] = heap[--hn];
            { int k = 0; for (;;) { int l = 2 * k + 1; if (l >= hn) break; int r = l + 1; int m = (r < hn && nodes[heap[r]].w < nodes[heap[l]].w) ? r : l; if (nodes[heap[k]].w <= nodes[heap[m]].w) break; int t = heap[k]; heap[k] = heap[m]; heap[m] = t; k = m; } }
            int b = heap[0]; heap[0] = heap[--hn];
            { int k = 0; for (;;) { int l = 2 * k + 1; if (l >= hn) break; int r = l + 1; int m = (r < hn && nodes[heap[r]].w < nodes[heap[l]].w) ? r : l; if (nodes[heap[k]].w <= nodes[heap[m]].w) break; int t = heap[k]; heap[k] = heap[m]; heap[m] = t; k = m; } }
            nodes[next].w = nodes[a].w + nodes[b].w; nodes[next].a = a; nodes[next].b = b; nodes[next].sym = -1;
            heap[hn] = next; int k = hn++;
            while (k > 0) { int p = (k - 1) >> 1; if (nodes[heap[p]].w <= nodes[heap[k]].w) break; int t = heap[p]; heap[p] = heap[k]; heap[k] = t; k = p; }
            next++;
        }
        int stack[512], sp = 0, depth[512];
        stack[sp] = next - 1; depth[sp] = 0; sp++;
        int maxd = 0;
        while (sp) {
            sp--; int nd = stack[sp], d = depth[sp];
            if (nodes[nd].sym >= 0) { if (d > maxd) maxd = d; }
            else { stack[sp] = nodes[nd].a; depth[sp] = d + 1; sp++; stack[sp] = nodes[nd].b; depth[sp] = d + 1; sp++; }
        }
        if (maxd <= maxBits) ahi = attempt; else alo = attempt + 1;
    }
    uint32_t bias = alo ? (1u << (alo - 1)) : 0;
    A6HNode nodes[512]; int heap[512], hn = 0, next = 0;
    for (int i = 0; i < nsym; i++) if (freq[i]) {
        nodes[next].w = freq[i] + bias; nodes[next].a = nodes[next].b = -1; nodes[next].sym = i;
        heap[hn] = next; int k = hn++;
        while (k > 0) { int p = (k - 1) >> 1; if (nodes[heap[p]].w <= nodes[heap[k]].w) break; int t = heap[p]; heap[p] = heap[k]; heap[k] = t; k = p; }
        next++;
    }
    while (hn > 1) {
        int a = heap[0]; heap[0] = heap[--hn];
        { int k = 0; for (;;) { int l = 2 * k + 1; if (l >= hn) break; int r = l + 1; int m = (r < hn && nodes[heap[r]].w < nodes[heap[l]].w) ? r : l; if (nodes[heap[k]].w <= nodes[heap[m]].w) break; int t = heap[k]; heap[k] = heap[m]; heap[m] = t; k = m; } }
        int b = heap[0]; heap[0] = heap[--hn];
        { int k = 0; for (;;) { int l = 2 * k + 1; if (l >= hn) break; int r = l + 1; int m = (r < hn && nodes[heap[r]].w < nodes[heap[l]].w) ? r : l; if (nodes[heap[k]].w <= nodes[heap[m]].w) break; int t = heap[k]; heap[k] = heap[m]; heap[m] = t; k = m; } }
        nodes[next].w = nodes[a].w + nodes[b].w; nodes[next].a = a; nodes[next].b = b; nodes[next].sym = -1;
        heap[hn] = next; int k = hn++;
        while (k > 0) { int p = (k - 1) >> 1; if (nodes[heap[p]].w <= nodes[heap[k]].w) break; int t = heap[p]; heap[p] = heap[k]; heap[k] = t; k = p; }
        next++;
    }
    memset(len, 0, (size_t)nsym);
    int stack[512], sp = 0, depth[512];
    stack[sp] = next - 1; depth[sp] = 0; sp++;
    while (sp) {
        sp--; int nd = stack[sp], d = depth[sp];
        if (nodes[nd].sym >= 0) len[nodes[nd].sym] = (uint8_t)(d ? d : 1);
        else { stack[sp] = nodes[nd].a; depth[sp] = d + 1; sp++; stack[sp] = nodes[nd].b; depth[sp] = d + 1; sp++; }
    }
}

/* ---- decoder table builders ---- */
typedef uint16_t a6_v8u16 __attribute__((vector_size(16)));
typedef uint32_t a6_v4u32 __attribute__((vector_size(16)));
static void a6_fill_u16(uint16_t *tab, uint32_t start, uint32_t n, uint16_t e) {
    if (n >= 8) {
        a6_v8u16 v = { e, e, e, e, e, e, e, e };
        while ((start & 7u) && n) { tab[start++] = e; n--; }
        while (n >= 32) {
            *(a6_v8u16 *)(tab + start) = v;
            *(a6_v8u16 *)(tab + start + 8) = v;
            *(a6_v8u16 *)(tab + start + 16) = v;
            *(a6_v8u16 *)(tab + start + 24) = v;
            start += 32; n -= 32;
        }
        while (n >= 8) { *(a6_v8u16 *)(tab + start) = v; start += 8; n -= 8; }
    }
    while (n) { tab[start++] = e; n--; }
}
static void a6_fill_u32(uint32_t *tab, uint32_t start, uint32_t n, uint32_t e) {
    if (n >= 4) {
        a6_v4u32 v = { e, e, e, e };
        while ((start & 3u) && n) { tab[start++] = e; n--; }
        while (n >= 16) {
            *(a6_v4u32 *)(tab + start) = v;
            *(a6_v4u32 *)(tab + start + 4) = v;
            *(a6_v4u32 *)(tab + start + 8) = v;
            *(a6_v4u32 *)(tab + start + 12) = v;
            start += 16; n -= 16;
        }
        while (n >= 4) { *(a6_v4u32 *)(tab + start) = v; start += 4; n -= 4; }
    }
    while (n) { tab[start++] = e; n--; }
}
static int a6_lit_kraft_ok(const uint8_t *len, const uint8_t *bm) {
    int used = 0, one = 0;
    uint64_t kraft = 0;
    for (int w = 0; w < 4; w++) {
        uint64_t word;
        memcpy(&word, bm + w * 8, 8);
        while (word) {
            int s = w * 64 + __builtin_ctzll(word);
            word &= word - 1;
            uint8_t l = len[s];
            if (l) {
                if (l > A6_LIT_BITS) return 0;
                used++; one = l;
                kraft += 1ull << (A6_LIT_BITS - l);
            }
        }
    }
    if (used == 0) return 1;
    if (used == 1) return one == 1;
    return kraft == (1ull << A6_LIT_BITS);
}
static int a6_seq_kraft_ok(const uint8_t *len, int nsym) {
    int used = 0;
    uint64_t kraft = 0;
    for (int i = 0; i < nsym; i++) if (len[i]) {
        if (len[i] > A6_SEQ_BITS) return 0;
        used++;
        kraft += 1ull << (A6_SEQ_BITS - len[i]);
    }
    if (used < 2) return 0;
    return kraft == (1ull << A6_SEQ_BITS);
}
static void a6_lit_tab_init(uint16_t *tab, const uint8_t *len, const uint8_t *bm, const uint8_t *ctxmap) {
    uint16_t count[16] = {0}, next[16];
    int maxb = 0, used = 0;
    for (int w = 0; w < 4; w++) {
        uint64_t word;
        memcpy(&word, bm + w * 8, 8);
        while (word) {
            int s = w * 64 + __builtin_ctzll(word);
            word &= word - 1;
            uint8_t l = len[s];
            if (l) { count[l]++; used++; if (l > maxb) maxb = l; }
        }
    }
    if (used < 2) a6_fill_u16(tab, 0, A6_LIT_TAB, (uint16_t)(0xF000u));
    uint32_t code = 0;
    for (int b = 1; b <= maxb; b++) { next[b] = (uint16_t)code; code = (code + count[b]) << 1; }
    for (int w = 0; w < 4; w++) {
        uint64_t word;
        memcpy(&word, bm + w * 8, 8);
        while (word) {
            int s = w * 64 + __builtin_ctzll(word);
            word &= word - 1;
            uint8_t l = len[s];
            if (!l) continue;
            uint16_t c = next[l]++;
            uint32_t start = (uint32_t)c << (A6_LIT_BITS - l);
            uint32_t n = 1u << (A6_LIT_BITS - l);
            uint32_t nc = ctxmap ? ctxmap[s] : 0;
            a6_fill_u16(tab, start, n, (uint16_t)((l << 12) | (nc << 10) | (uint32_t)s));
        }
    }
}
static int a6_seq_tab_init(uint32_t *tab, const uint8_t *len, const uint32_t *base,
                           const uint8_t *eb, int nsym, int single) {
    if (single >= 0) {
        if (base[single] >= (1u << 23)) return -1;
        uint32_t e = (base[single] << 9) | ((uint32_t)eb[single] << 4);
        a6_fill_u32(tab, 0, A6_SEQ_TAB, e);
        return 0;
    }
    for (int s = 0; s < nsym; s++)
        if (len[s] && base[s] >= (1u << 23)) return -1;
    uint16_t count[16] = {0}, next[16];
    int maxb = 0;
    for (int i = 0; i < nsym; i++) if (len[i]) { count[len[i]]++; if (len[i] > maxb) maxb = len[i]; }
    uint32_t code = 0;
    for (int b = 1; b <= maxb; b++) { next[b] = (uint16_t)code; code = (code + count[b]) << 1; }
    for (int s = 0; s < nsym; s++) if (len[s]) {
        uint16_t c = next[len[s]]++;
        uint32_t l = len[s];
        uint32_t start = (uint32_t)c << (A6_SEQ_BITS - l);
        uint32_t n = 1u << (A6_SEQ_BITS - l);
        uint32_t e = (base[s] << 9) | ((uint32_t)eb[s] << 4) | l;
        a6_fill_u32(tab, start, n, e);
    }
    return 0;
}

/* ---- literal decode ---- */
static inline void a6_huf4_1(uint8_t **opp, A6BR *b, const uint16_t *ltab) {
    uint8_t *op = *opp;
    uint64_t bits = b->bits;
    uint32_t consumed = b->consumed;
    uint16_t e;
    e = ltab[bits >> 54]; op[0] = (uint8_t)e; bits <<= (e >> 12); consumed += (e >> 12);
    e = ltab[bits >> 54]; op[1] = (uint8_t)e; bits <<= (e >> 12); consumed += (e >> 12);
    e = ltab[bits >> 54]; op[2] = (uint8_t)e; bits <<= (e >> 12); consumed += (e >> 12);
    e = ltab[bits >> 54]; op[3] = (uint8_t)e; bits <<= (e >> 12); consumed += (e >> 12);
    *opp = op + 4;
    b->bits = bits;
    b->consumed = consumed;
}
static int a6_huf_finish_1(A6BR *b, uint8_t **opp, uint8_t *oend, const uint16_t *ltab) {
    uint8_t *op = *opp;
    while (op < oend) {
        if (b->consumed >= 64) {
            if (b->avail > 0) a6_br_reload(b);
            else { *opp = op; return -1; }
        }
        uint16_t e = ltab[b->bits >> 54];
        uint32_t len = e >> 12;
        if (len > 10) { *opp = op; return -1; }
        *op++ = (uint8_t)e;
        b->bits <<= len;
        b->consumed += len;
        if (b->consumed > 64) { *opp = op; return -1; }
    }
    *opp = op;
    return 0;
}
static int a6_lit_decode1(const uint8_t *lit, size_t litLen, uint8_t *out, size_t totlit, const uint16_t *ltab) {
    if (totlit == 0) return litLen == 0 ? 0 : -1;
    if (totlit < 6) {
        A6BR b; a6_br_init(&b, lit, litLen);
        if (b.bad) return -1;
        uint8_t *op = out;
        return a6_huf_finish_1(&b, &op, out + totlit, ltab) == 0 && op == out + totlit ? 0 : -1;
    }
    const uint8_t *p = lit, *pend = lit + litLen;
    uint64_t l1;
    if (a6_get_varint(&p, pend, &l1)) return -1;
    size_t hdr = (size_t)(p - lit);
    if (l1 > litLen - hdr) return -1;
    size_t l2 = litLen - hdr - l1;
    const uint8_t *s1 = p, *s2 = s1 + l1;
    size_t seg = (totlit + 1) / 2;
    uint8_t *o1 = out, *o2 = out + seg;
    uint8_t *e1 = o2, *e2 = out + totlit;
    A6BR b1, b2;
    a6_br_init(&b1, s1, (size_t)l1); a6_br_init(&b2, s2, l2);
    if (b1.bad || b2.bad) return -1;
    while (o2 + 4 <= e2) {
        a6_huf4_1(&o1, &b1, ltab);
        a6_huf4_1(&o2, &b2, ltab);
        if (__builtin_expect((b1.consumed > 64) | (b2.consumed > 64), 0)) return -1;
        a6_br_reload(&b1); a6_br_reload(&b2);
    }
    if (a6_huf_finish_1(&b1, &o1, e1, ltab)) return -1;
    if (a6_huf_finish_1(&b2, &o2, e2, ltab)) return -1;
    if (o1 != e1 || o2 != e2) return -1;
    return 0;
}
static inline void a6_huf4_ctx(uint8_t **opp, A6BR *b, const uint16_t *ltab, uint32_t *ctxp) {
    uint8_t *op = *opp;
    uint64_t bits = b->bits;
    uint32_t consumed = b->consumed;
    uint32_t ctx = *ctxp;
    uint16_t e;
    e = ltab[ctx + (bits >> 54)]; op[0] = (uint8_t)e; bits <<= (e >> 12); consumed += (e >> 12); ctx = e & 0xC00;
    e = ltab[ctx + (bits >> 54)]; op[1] = (uint8_t)e; bits <<= (e >> 12); consumed += (e >> 12); ctx = e & 0xC00;
    e = ltab[ctx + (bits >> 54)]; op[2] = (uint8_t)e; bits <<= (e >> 12); consumed += (e >> 12); ctx = e & 0xC00;
    e = ltab[ctx + (bits >> 54)]; op[3] = (uint8_t)e; bits <<= (e >> 12); consumed += (e >> 12); ctx = e & 0xC00;
    *opp = op + 4;
    b->bits = bits;
    b->consumed = consumed;
    *ctxp = ctx;
}
static int a6_huf_finish_ctx(A6BR *b, uint8_t **opp, uint8_t *oend, const uint16_t *ltab, uint32_t *ctxp) {
    uint8_t *op = *opp;
    uint32_t ctx = *ctxp;
    while (op < oend) {
        if (b->consumed >= 64) {
            if (b->avail > 0) a6_br_reload(b);
            else { *opp = op; *ctxp = ctx; return -1; }
        }
        uint16_t e = ltab[ctx + (b->bits >> 54)];
        uint32_t len = e >> 12;
        if (len > 10) { *opp = op; *ctxp = ctx; return -1; }
        *op++ = (uint8_t)e;
        ctx = e & 0xC00;
        b->bits <<= len;
        b->consumed += len;
        if (b->consumed > 64) { *opp = op; *ctxp = ctx; return -1; }
    }
    *opp = op; *ctxp = ctx;
    return 0;
}
static int a6_lit_decode_ctx(const uint8_t *lit, size_t litLen, uint8_t *out, size_t totlit,
                             const uint16_t *ltab, uint32_t initctx) {
    if (totlit == 0) return litLen == 0 ? 0 : -1;
    if (totlit < 6) {
        A6BR b; a6_br_init(&b, lit, litLen);
        if (b.bad) return -1;
        uint8_t *op = out; uint32_t ctx = initctx << 10;
        return a6_huf_finish_ctx(&b, &op, out + totlit, ltab, &ctx) == 0 && op == out + totlit ? 0 : -1;
    }
    const uint8_t *p = lit, *pend = lit + litLen;
    uint64_t l1;
    if (a6_get_varint(&p, pend, &l1)) return -1;
    size_t hdr = (size_t)(p - lit);
    if (l1 > litLen - hdr) return -1;
    size_t l2 = litLen - hdr - l1;
    const uint8_t *s1 = p, *s2 = s1 + l1;
    size_t seg = (totlit + 1) / 2;
    uint8_t *o1 = out, *o2 = out + seg;
    uint8_t *e1 = o2, *e2 = out + totlit;
    A6BR b1, b2;
    a6_br_init(&b1, s1, (size_t)l1); a6_br_init(&b2, s2, l2);
    if (b1.bad || b2.bad) return -1;
    uint32_t p1 = initctx << 10, p2 = initctx << 10;
    while (o2 + 4 <= e2) {
        a6_huf4_ctx(&o1, &b1, ltab, &p1);
        a6_huf4_ctx(&o2, &b2, ltab, &p2);
        if (__builtin_expect((b1.consumed > 64) | (b2.consumed > 64), 0)) return -1;
        a6_br_reload(&b1); a6_br_reload(&b2);
    }
    if (a6_huf_finish_ctx(&b1, &o1, e1, ltab, &p1)) return -1;
    if (a6_huf_finish_ctx(&b2, &o2, e2, ltab, &p2)) return -1;
    if (o1 != e1 || o2 != e2) return -1;
    return 0;
}

/* ---- sequence decode ---- */
static inline void a6_copy16(uint8_t *d, const uint8_t *s) {
    uint64_t a, b;
    memcpy(&a, s, 8); memcpy(&b, s + 8, 8);
    memcpy(d, &a, 8); memcpy(d + 8, &b, 8);
}
static inline void a6_wildcopy16(uint8_t *d, const uint8_t *s, size_t n) {
    a6_copy16(d, s);
    if (n <= 16) return;
    uint8_t *end = d + n;
    d += 16; s += 16;
    do {
        a6_copy16(d, s);
        a6_copy16(d + 16, s + 16);
        d += 32; s += 32;
    } while (d < end);
}
static inline void a6_overlap_copy8(uint8_t **opp, const uint8_t **ipp, size_t off) {
    static const uint32_t dec32table[8] = {0, 1, 2, 1, 4, 4, 4, 4};
    static const int dec64table[8] = {8, 8, 8, 7, 8, 9, 10, 11};
    uint8_t *op = *opp;
    const uint8_t *ip = *ipp;
    if (off < 8) {
        int sub2 = dec64table[off];
        op[0] = ip[0]; op[1] = ip[1]; op[2] = ip[2]; op[3] = ip[3];
        ip += dec32table[off];
        memcpy(op + 4, ip, 4);
        ip -= sub2;
    } else {
        memcpy(op, ip, 8);
    }
    ip += 8; op += 8;
    *opp = op; *ipp = ip;
}
static __attribute__((noinline)) void a6_copy_match_overlap(uint8_t *dst, const uint8_t *src, size_t ml, size_t off) {
    uint8_t *op = dst;
    const uint8_t *ip = src;
    a6_overlap_copy8(&op, &ip, off);
    if (ml > 8) {
        size_t rem = ml - 8;
        uint8_t *end = op + rem;
        do {
            memcpy(op, ip, 8);
            op += 8; ip += 8;
        } while (op < end);
    }
}
static inline void a6_copy_match(uint8_t *dst, const uint8_t *src, size_t ml, size_t off) {
    if (__builtin_expect(off >= 16, 1)) a6_wildcopy16(dst, src, ml);
    else a6_copy_match_overlap(dst, src, ml, off);
}
static __attribute__((noinline)) int a6_slow_seq(uint8_t *out, const uint8_t *lit,
                                                 uint32_t rawLen, uint32_t totlit,
                                                 uint32_t pos, uint32_t litpos,
                                                 uint32_t ll, uint32_t ml, uint32_t off,
                                                 uint32_t *newpos, uint32_t *newlitpos) {
    if (off == 0 || ll > rawLen - pos || off > pos + ll ||
        ml < 3 || ml > rawLen - pos - ll || (uint64_t)litpos + ll > totlit) return -1;
    memcpy(out + pos, lit + litpos, ll);
    uint8_t *dp = out + pos + ll;
    const uint8_t *sp = dp - off;
    if (off >= ml) {
        memcpy(dp, sp, ml);
    } else {
        size_t done = off;
        memcpy(dp, sp, done);
        while (done < ml) {
            size_t chunk = done;
            if (chunk > ml - done) chunk = ml - done;
            memcpy(dp + done, dp, chunk);
            done += chunk;
        }
    }
    *newpos = pos + ll + ml;
    *newlitpos = litpos + ll;
    return 0;
}
static size_t a6_decode_seq(const uint8_t *seqP, size_t seqLen, uint8_t *dst, size_t rawLen,
                            size_t totlit, size_t seqCount, const uint8_t *lit,
                            const uint32_t *lltab, const uint32_t *mltab, const uint32_t *oftab) {
    if (rawLen > 0x7FFFFFFFu || totlit > 0x7FFFFFFFu || seqCount > 0x7FFFFFFFu) { g_a6_error = "too large"; return 0; }
    A6BR b;
    a6_br_init(&b, seqP, seqLen);
    if (b.bad) { g_a6_error = "bad seq stream"; return 0; }
    uint32_t r0 = 1, r1 = 2;
    uint8_t *op = dst;
    const uint8_t *lp = lit;
    uint8_t *out_end = dst + (rawLen >= 32 ? rawLen - 32 : 0);
    const uint8_t *lit_end = lit + totlit;
    uint32_t rawLen32 = (uint32_t)rawLen, totlit32 = (uint32_t)totlit;
    uint32_t nseq = (uint32_t)seqCount;
    while (nseq--) {
        uint32_t e, len, llbase, llb, mlbase, mlb, ofbase, ofb;
        e = lltab[b.bits >> 54]; len = e & 15; llbase = e >> 9; llb = (e >> 4) & 31;
        b.bits <<= len; b.consumed += len;
        e = mltab[b.bits >> 54]; len = e & 15; mlbase = e >> 9; mlb = (e >> 4) & 31;
        b.bits <<= len; b.consumed += len;
        e = oftab[b.bits >> 54]; len = e & 15; ofbase = e >> 9; ofb = (e >> 4) & 31;
        b.bits <<= len; b.consumed += len;
        uint32_t tot = llb + mlb + ofb;
        uint32_t ll, ml, off;
        if (__builtin_expect(b.consumed + tot < 64, 1)) {
            uint64_t x = (b.bits >> 1) >> (63 - tot);
            b.bits <<= tot; b.consumed += tot;
            uint32_t ofx = (uint32_t)x & ((1u << ofb) - 1u);
            x >>= ofb;
            uint32_t mlx = (uint32_t)x & ((1u << mlb) - 1u);
            x >>= mlb;
            ll = llbase + (uint32_t)x;
            ml = mlbase + mlx;
            if (ofbase < 2) {
                if (ofbase == 0) off = r0;
                else { off = r1; r1 = r0; r0 = off; }
            } else {
                off = (ofbase - 2) + ofx;
                r1 = r0; r0 = off;
            }
        } else {
            if (b.consumed > 64) { g_a6_error = "seq overrun"; return 0; }
            if (b.consumed + llb > 64) a6_br_reload(&b);
            ll = llbase + a6_br_read(&b, llb);
            if (b.consumed + mlb > 64) a6_br_reload(&b);
            ml = mlbase + a6_br_read(&b, mlb);
            if (b.consumed + ofb > 64) a6_br_reload(&b);
            uint32_t ofx = a6_br_read(&b, ofb);
            if (ofbase < 2) {
                if (ofbase == 0) off = r0;
                else { off = r1; r1 = r0; r0 = off; }
            } else {
                off = (ofbase - 2) + ofx;
                r1 = r0; r0 = off;
            }
            if (b.consumed > 64) { g_a6_error = "seq overrun"; return 0; }
        }
        a6_br_reload(&b);
        uint8_t *dp = op + ll;
        const uint8_t *sp = dp - off;
        if (__builtin_expect(sp < dst || lp > lit_end || dp + ml > out_end || ml < 3, 0)) goto slow;
        a6_copy16(op, lp);
        if (ll > 16) {
            if (__builtin_expect(lp + ll > lit_end, 0)) goto slow;
            a6_wildcopy16(op + 16, lp + 16, ll - 16);
        }
        a6_copy_match(dp, sp, ml, off);
        op = dp + ml;
        lp += ll;
        continue;
    slow:;
        {
            uint32_t pos = (uint32_t)(op - dst), litpos = (uint32_t)(lp - lit);
            uint32_t np, nl;
            if (a6_slow_seq(dst, lit, rawLen32, totlit32, pos, litpos, ll, ml, off, &np, &nl)) {
                g_a6_error = "bad sequence"; return 0;
            }
            op = dst + np; lp = lit + nl;
        }
    }
    if (op > dst + rawLen32 || lp > lit_end) { g_a6_error = "bad tail"; return 0; }
    size_t rem = (size_t)(dst + rawLen32 - op);
    if ((size_t)(lp - lit) + rem != totlit) { g_a6_error = "bad tail"; return 0; }
    if (rem) memcpy(op, lp, rem);
    return rawLen;
}

/* ---- header parse helpers ---- */
static int a6_get_lens(A6BRH *br, uint8_t *lens, int nsym, int *single) {
    memset(lens, 0, (size_t)nsym);
    *single = -1;
    int mode = (int)a6_brh_get(br, 8);
    if (br->bad) return -1;
    if (mode == 0) {
        for (int i = 0; i < nsym; i++) {
            uint32_t l = a6_dec_sym(br, a6_single_dec);
            if (l > 10) return -1;
            lens[i] = (uint8_t)l;
        }
    } else if (mode == 1) {
        int bmbytes = (nsym + 7) / 8;
        uint8_t bm[16];
        for (int i = 0; i < bmbytes; i++) bm[i] = (uint8_t)a6_brh_get(br, 8);
        for (int i = 0; i < nsym; i++) if ((bm[i >> 3] >> (i & 7)) & 1) {
            uint32_t l = a6_dec_sym(br, a6_single_dec);
            if (l < 1 || l > 10) return -1;
            lens[i] = (uint8_t)l;
        }
    } else if (mode == 2) {
        int cnt = (int)a6_brh_get(br, 8);
        if (cnt < 1 || cnt > nsym) return -1;
        int prev = -1;
        for (int j = 0; j < cnt; j++) {
            int d = (int)a6_brh_get(br, 8);
            int s = prev + 1 + d;
            if (s >= nsym) return -1;
            uint32_t l = a6_dec_sym(br, a6_single_dec);
            if (l < 1 || l > 10) return -1;
            lens[s] = (uint8_t)l;
            prev = s;
        }
    } else if (mode == 3) {
        int s = (int)a6_brh_get(br, 8);
        if (s >= nsym) return -1;
        *single = s;
    } else return -1;
    if (br->bad) return -1;
    if (*single < 0 && !a6_seq_kraft_ok(lens, nsym)) return -1;
    return 0;
}

size_t aurora6_totlit(const uint8_t *src, size_t n) {
    if (!src || n < 4) return 0;
    uint8_t flags = src[0];
    if (flags & 0x80) return 0;
    if ((flags & 15) > 12) return 0;
    const uint8_t *p = src + 1, *end = src + n;
    uint64_t seqCount, totlit, litLen;
    if (a6_get_varint(&p, end, &seqCount) || a6_get_varint(&p, end, &totlit) || a6_get_varint(&p, end, &litLen)) return 0;
    if (totlit > (uint64_t)n * 1024u + 1024u) return 0;
    return (size_t)totlit;
}

size_t aurora6_scratch_need(const uint8_t *src, size_t n) {
    if (!src || n < 4) return 0;
    uint8_t flags = src[0];
    if (flags & 0x80) return 0;
    unsigned lit_mode = flags & 15;
    if (lit_mode > 12) return 0;
    const uint8_t *p = src + 1, *end = src + n;
    uint64_t seqCount, totlit, litLen;
    if (a6_get_varint(&p, end, &seqCount) || a6_get_varint(&p, end, &totlit) || a6_get_varint(&p, end, &litLen)) return 0;
    if (totlit > (uint64_t)n * 1024u + 1024u) return 0;
    size_t nctx = (size_t)a6_nctx[lit_mode];
    return (size_t)totlit + 32 + 16 + nctx * A6_LIT_TAB * sizeof(uint16_t) + 3 * A6_SEQ_TAB * sizeof(uint32_t);
}

size_t aurora6_decompress_scratch(const uint8_t *src, size_t n, uint8_t *dst, size_t cap,
                                  uint8_t *scratch, size_t scratch_cap) {
    g_a6_error = "ok";
    if (!src || !dst) { g_a6_error = "null"; return 0; }
    if (n < 4) { g_a6_error = "short"; return 0; }
    a6_init();
    const uint8_t *p = src, *end = src + n;
    uint8_t flags = *p++;
    if (flags & 0x80) { g_a6_error = "bad flags"; return 0; }
    unsigned lit_mode = flags & 15;
    unsigned seq_map = (flags >> 4) & 3;
    int high_bm = (flags >> 6) & 1;
    if (lit_mode > 12) { g_a6_error = "bad lit mode"; return 0; }
    uint64_t seqCount64, totlit64, litLen64;
    if (a6_get_varint(&p, end, &seqCount64) || a6_get_varint(&p, end, &totlit64) || a6_get_varint(&p, end, &litLen64)) {
        g_a6_error = "bad header"; return 0;
    }
    if (seqCount64 > cap || totlit64 > cap || litLen64 > (uint64_t)(end - p)) {
        g_a6_error = "bad sizes"; return 0;
    }
    size_t seqCount = (size_t)seqCount64, totlit = (size_t)totlit64, litLen = (size_t)litLen64;
    int nctx = a6_nctx[lit_mode];
    const uint8_t *ctxmap = a6_ctxmap[lit_mode];
    A6BRH br = { p, end, 0, 0, 0 };
    uint8_t bm[32];
    memset(bm, 0, sizeof bm);
    for (int i = 0; i < 16; i++) bm[i] = (uint8_t)a6_brh_get(&br, 8);
    if (high_bm) for (int i = 0; i < 16; i++) bm[16 + i] = (uint8_t)a6_brh_get(&br, 8);
    uint8_t litlen[4][256];
    memset(litlen, 0, sizeof litlen);
    for (int w = 0; w < 4; w++) {
        uint64_t word;
        memcpy(&word, bm + w * 8, 8);
        while (word) {
            int s = w * 64 + __builtin_ctzll(word);
            word &= word - 1;
            if (nctx == 1) {
                uint32_t sym = a6_dec_sym(&br, a6_single_dec);
                if (sym > 10) { g_a6_error = "bad lit len"; return 0; }
                litlen[0][s] = (uint8_t)sym;
            } else {
                for (int k = 0; k < nctx; k += 2) {
                    uint32_t sym = a6_dec_sym(&br, a6_pair_dec);
                    uint32_t a, b;
                    if (sym < 48) { a = a6_pair_a[sym]; b = a6_pair_b[sym]; }
                    else if (sym == 48) { uint32_t v = a6_brh_get(&br, 8); a = v & 15; b = v >> 4; }
                    else { g_a6_error = "bad pair"; return 0; }
                    if (a > 10 || b > 10) { g_a6_error = "bad lit len"; return 0; }
                    litlen[k][s] = (uint8_t)a;
                    if (k + 1 < nctx) litlen[k + 1][s] = (uint8_t)b;
                }
            }
            if (br.bad) { g_a6_error = "bad lit table"; return 0; }
        }
    }
    for (int c = 0; c < nctx; c++)
        if (!a6_lit_kraft_ok(litlen[c], bm)) { g_a6_error = "bad lit kraft"; return 0; }
    uint8_t lllen[64], mllen[64], oflen[96];
    int singleLL = -1, singleML = -1, singleOF = -1;
    if (a6_get_lens(&br, lllen, A6_NLL, &singleLL) ||
        a6_get_lens(&br, mllen, A6_NML, &singleML) ||
        a6_get_lens(&br, oflen, A6_NOF, &singleOF)) { g_a6_error = "bad seq lens"; return 0; }
    a6_brh_align(&br);
    if (br.bad) { g_a6_error = "bad header bits"; return 0; }
    const uint8_t *hdr_end = br.p - (br.n >> 3);
    if (hdr_end > end || (size_t)(end - hdr_end) < litLen) { g_a6_error = "truncated"; return 0; }
    const uint8_t *litP = hdr_end;
    const uint8_t *seqP = litP + litLen;
    size_t seqLen = (size_t)(end - seqP);
    size_t tab_bytes = (size_t)nctx * A6_LIT_TAB * sizeof(uint16_t) + 3 * A6_SEQ_TAB * sizeof(uint32_t);
    size_t need = totlit + 32 + 16 + tab_bytes;
    uint8_t *mem = scratch;
    int owned = 0;
    if (!scratch || scratch_cap < need) {
        mem = (uint8_t *)malloc(need);
        if (!mem) { g_a6_error = "oom"; return 0; }
        owned = 1;
    }
    uint8_t *litbuf = mem;
    uint8_t *tabmem = mem + ((totlit + 32 + 15) & ~(size_t)15);
    uint16_t *littab = (uint16_t *)tabmem;
    uint32_t *lltab = (uint32_t *)(tabmem + (size_t)nctx * A6_LIT_TAB * sizeof(uint16_t));
    uint32_t *mltab = lltab + A6_SEQ_TAB;
    uint32_t *oftab = mltab + A6_SEQ_TAB;
    for (int c = 0; c < nctx; c++) a6_lit_tab_init(littab + (size_t)c * A6_LIT_TAB, litlen[c], bm, nctx > 1 ? ctxmap : NULL);
    const uint32_t *llb = (seq_map == 1 || seq_map == 3) ? a6_ll_base_2s : a6_ll_base;
    const uint8_t *lle = (seq_map == 1 || seq_map == 3) ? a6_ll_eb_2s : a6_ll_eb;
    const uint32_t *mlb = (seq_map == 1 || seq_map == 3) ? a6_ml_base_a3 : a6_ml_base;
    const uint8_t *mle = (seq_map == 1 || seq_map == 3) ? a6_ml_eb_a3 : a6_ml_eb;
    const uint32_t *ofb = (seq_map >= 2) ? a6_of_base_e32 : a6_of_base_a3;
    const uint8_t *ofe = (seq_map >= 2) ? a6_of_eb_e32 : a6_of_eb_a3;
    if (a6_seq_tab_init(lltab, lllen, llb, lle, A6_NLL, singleLL) ||
        a6_seq_tab_init(mltab, mllen, mlb, mle, A6_NML, singleML) ||
        a6_seq_tab_init(oftab, oflen, ofb, ofe, A6_NOF, singleOF)) {
        if (owned) free(mem);
        g_a6_error = "bad seq table";
        return 0;
    }
    int lr;
    if (nctx == 1) lr = a6_lit_decode1(litP, litLen, litbuf, totlit, littab);
    else lr = a6_lit_decode_ctx(litP, litLen, litbuf, totlit, littab, ctxmap[0]);
    if (lr) { if (owned) free(mem); g_a6_error = "bad literals"; return 0; }
    if (totlit) memset(litbuf + totlit, 0, 32);
    size_t r = a6_decode_seq(seqP, seqLen, dst, cap, totlit, seqCount, litbuf, lltab, mltab, oftab);
    if (owned) free(mem);
    return r;
}

size_t aurora6_decompress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    return aurora6_decompress_scratch(src, n, dst, cap, NULL, 0);
}

/* ================= encoder ================= */
#define A6_NIL 0xFFFFFFFFu
typedef struct {
    uint32_t *head, *son;
    const uint8_t *src;
    uint32_t n, mask, depth, nice, maxlen;
} A6Bt;
static inline uint32_t a6_bhash(const A6Bt *f, const uint8_t *p) {
    uint32_t v; memcpy(&v, p, 4);
    uint32_t hb = (uint32_t)__builtin_ctz(f->mask + 1);
    return (v * 2654435761u) >> (32 - hb);
}
static inline uint32_t a6_match_len(const uint8_t *a, const uint8_t *b, uint32_t l, uint32_t lim) {
    while (l + 8 <= lim) {
        uint64_t x, y;
        memcpy(&x, a + l, 8); memcpy(&y, b + l, 8);
        uint64_t d = x ^ y;
        if (d) return l + (uint32_t)(__builtin_ctzll(d) >> 3);
        l += 8;
    }
    while (l < lim && a[l] == b[l]) l++;
    return l;
}
static int a6_bt_init(A6Bt *f, const uint8_t *src, uint32_t n, int hb, uint32_t depth, uint32_t nice, uint32_t maxlen) {
    f->src = src; f->n = n; f->mask = (1u << hb) - 1u;
    f->depth = depth; f->nice = nice; f->maxlen = maxlen;
    f->head = (uint32_t *)malloc(((size_t)f->mask + 1) * sizeof(uint32_t));
    f->son = (uint32_t *)malloc(((size_t)n * 2 + 2) * sizeof(uint32_t));
    if (!f->head || !f->son) { free(f->head); free(f->son); f->head = f->son = NULL; return -1; }
    memset(f->head, 0xFF, ((size_t)f->mask + 1) * sizeof(uint32_t));
    return 0;
}
static void a6_bt_free(A6Bt *f) { free(f->head); free(f->son); }
static int a6_bt_find_insert(A6Bt *f, uint32_t pos, uint32_t *lens, uint32_t *dists, int maxp) {
    uint32_t maxlen = f->n - pos;
    if (maxlen > f->maxlen) maxlen = f->maxlen;
    if (maxlen < 4 || pos + 4 > f->n) return 0;
    uint32_t h = a6_bhash(f, f->src + pos);
    uint32_t cur = f->head[h];
    f->head[h] = pos;
    uint32_t *son = f->son;
    uint32_t *ptrL = &son[2 * pos], *ptrR = &son[2 * pos + 1];
    uint32_t lenL = 0, lenR = 0, best = 0;
    int np = 0, record = 1;
    uint32_t depth = f->depth;
    const uint8_t *s = f->src;
    while (cur != A6_NIL && depth--) {
        uint32_t len = a6_match_len(s + cur, s + pos, lenL < lenR ? lenL : lenR, maxlen);
        if (len > best) {
            best = len;
            if (record) {
                if (np < maxp) { lens[np] = len; dists[np] = pos - cur; np++; }
                else if (len > lens[np - 1]) { lens[np - 1] = len; dists[np - 1] = pos - cur; }
                if (best >= f->nice) record = 0;
            }
        }
        if (len == maxlen) { *ptrL = son[2 * cur]; *ptrR = son[2 * cur + 1]; return np; }
        if (s[cur + len] < s[pos + len]) { *ptrL = cur; ptrL = &son[2 * cur + 1]; cur = *ptrL; lenL = len; }
        else { *ptrR = cur; ptrR = &son[2 * cur]; cur = *ptrR; lenR = len; }
    }
    *ptrL = A6_NIL; *ptrR = A6_NIL;
    return np;
}
typedef struct { uint32_t *head3, *prev3; uint32_t mask3, depth3; } A6F3;
static int a6_f3_init(A6F3 *f, uint32_t n, int hb, uint32_t depth) {
    f->mask3 = (1u << hb) - 1u; f->depth3 = depth;
    f->head3 = (uint32_t *)malloc(((size_t)f->mask3 + 1) * sizeof(uint32_t));
    f->prev3 = (uint32_t *)malloc(((size_t)n + 1) * sizeof(uint32_t));
    if (!f->head3 || !f->prev3) { free(f->head3); free(f->prev3); f->head3 = f->prev3 = NULL; return -1; }
    memset(f->head3, 0xFF, ((size_t)f->mask3 + 1) * sizeof(uint32_t));
    return 0;
}
static void a6_f3_free(A6F3 *f) { free(f->head3); free(f->prev3); }
static inline uint32_t a6_h3(const uint8_t *p) {
    uint32_t v = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);
    return (v * 2654435761u) >> 12;
}
static int a6_f3_find_insert(A6F3 *f, const uint8_t *src, uint32_t n, uint32_t pos, uint32_t *bl, uint32_t *bd) {
    *bl = 0; *bd = 0;
    if (pos + 3 > n) return 0;
    uint32_t h = a6_h3(src + pos);
    uint32_t cand = f->head3[h];
    f->prev3[pos] = cand;
    f->head3[h] = pos;
    uint32_t lim = n - pos; if (lim > A6_MAXLEN) lim = A6_MAXLEN;
    uint32_t best = 0, bd0 = 0, depth = f->depth3;
    while (cand != A6_NIL && depth--) {
        if (src[cand] == src[pos] && src[cand + 1] == src[pos + 1] && src[cand + 2] == src[pos + 2]) {
            uint32_t l = a6_match_len(src + cand, src + pos, 3, lim);
            if (l > best) { best = l; bd0 = pos - cand; if (best >= 128) break; }
        }
        cand = f->prev3[cand];
    }
    *bl = best; *bd = bd0;
    return best >= 3;
}
typedef struct { uint16_t len[8]; uint32_t dist[8]; uint8_t np; } A6MC;
typedef struct {
    uint32_t cost;
    uint32_t rep[A6_NREP];
    uint32_t dist;
    uint16_t len;
    uint16_t runlen;
    uint8_t type;
    uint8_t ridx;
} A6DpNode;
typedef struct {
    uint32_t lit[2][256];
    uint32_t ml[A6_MAXLEN + 1];
    uint32_t of[64];
    uint32_t rep[A6_NREP];
    uint32_t ll[65536];
    uint32_t token_pen;
} A6Prices;
typedef struct { uint32_t litrun, mlen, dist; } A6Token;

static inline uint32_t a6_freq_price(uint32_t f, uint32_t total, uint32_t eb) {
    if (!f || !total) return (11u + eb) << 4;
    double b = log2((double)total / (double)f);
    return (uint32_t)(b * 16.0 + 0.5) + (eb << 4);
}
static inline int a6_of_rep2_code(uint32_t d, uint32_t *eb) {
    if (d <= 3) { *eb = 0; return 1 + (int)d; }
    int k = 31 - __builtin_clz(d);
    uint32_t bit = (d >> (k - 1)) & 1u;
    *eb = (uint32_t)(k - 1);
    return 5 + 2 * (k - 2) + (int)bit;
}
static inline int a6_a3_litrun_sym(uint32_t run, uint32_t *eb) {
    if (run < 15) { *eb = 0; return (int)run; }
    if (run < 271) { *eb = 8; return 15; }
    if (run < 65807) { *eb = 16; return 16; }
    *eb = 24; return 17;
}
static inline int a6_zll_sym(uint32_t l) {
    int s = 0;
    while (s < A6_NLL - 1 && l >= a6_ll_base[s + 1]) s++;
    return s;
}
static inline int a6_zml_sym(uint32_t l) {
    int s = 1;
    while (s < A6_NML - 1 && l >= a6_ml_base[s + 1]) s++;
    return s;
}

static uint32_t a6_parse_dp(const uint8_t *src, uint32_t n, const A6Prices *pr, A6Token *toks, uint32_t cap,
                            const A6MC *mc, const A6MC *m3, uint32_t maxlen) {
    A6DpNode *dp = (A6DpNode *)malloc(A6_RING * sizeof(A6DpNode));
    uint32_t *rmeta = (uint32_t *)malloc(((size_t)n + 1) * sizeof(uint32_t));
    uint32_t *rdist = (uint32_t *)malloc(((size_t)n + 1) * sizeof(uint32_t));
    if (!dp || !rmeta || !rdist) { free(dp); free(rmeta); free(rdist); return 0; }
    for (uint32_t i = 0; i < A6_RING; i++) dp[i].cost = A6_INF;
    dp[0].cost = pr->ll[0];
    dp[0].rep[0] = 1; dp[0].rep[1] = 2;
    dp[0].len = 0; dp[0].type = 0; dp[0].runlen = 0;
    static const uint16_t lcands[] = {
        4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,26,28,30,32,36,40,44,48,56,
        64,72,80,96,112,128,144,160,192,224,256,288,320,384,448,480,512,576,640,768,896,1024,
        1152,1280,1536,1792,2048,2560,3072,3584,4096,5120,6144,8192,12288,16384,24576,32768,49152
    };
    for (uint32_t q = 0; q < n; q++) {
        A6DpNode *cq = &dp[q & A6_RING_MASK];
        uint32_t cost = cq->cost;
        if (q) { rmeta[q] = (uint32_t)cq->len | ((uint32_t)cq->type << 16) | ((uint32_t)cq->ridx << 18); rdist[q] = cq->dist; }
        if (cost == A6_INF) { cq->cost = A6_INF; continue; }
        uint32_t reps[A6_NREP];
        for (int r = 0; r < A6_NREP; r++) reps[r] = cq->rep[r];
        uint32_t runlen = cq->runlen;
        {
            uint32_t nrl = runlen + 1;
            if (nrl > 65535) nrl = 65535;
            uint32_t lctx = q ? (a6_is_lower(src[q - 1]) ? 1u : 0u) : 0u;
            uint32_t nc = cost + pr->lit[lctx][src[q]] + pr->ll[nrl] - pr->ll[runlen];
            A6DpNode *t = &dp[(q + 1) & A6_RING_MASK];
            if (nc < t->cost) {
                t->cost = nc; t->len = 1; t->dist = 0; t->type = 0; t->ridx = 0; t->runlen = (uint16_t)nrl;
                for (int r = 0; r < A6_NREP; r++) t->rep[r] = reps[r];
            }
        }
        uint32_t rlim = n - q; if (rlim > maxlen) rlim = maxlen;
        for (int r = 0; r < A6_NREP; r++) {
            uint32_t d = reps[r];
            if (d == 0 || d > q) continue;
            uint32_t l = a6_match_len(src + q - d, src + q, 0, rlim);
            if (l < 3) continue;
            uint32_t nr[A6_NREP];
            { uint32_t tmp = reps[r]; for (int z = r; z > 0; z--) nr[z] = reps[z - 1]; nr[0] = tmp; for (int z = r + 1; z < A6_NREP; z++) nr[z] = reps[z]; }
            uint32_t cands[3] = { l, l > 3 ? l - 1 : 0, l > 4 ? l - 2 : 0 };
            for (int j = 0; j < 3; j++) {
                uint32_t L = cands[j];
                if (L < 3 || L > maxlen) continue;
                uint32_t nc = cost + pr->ll[0] + pr->rep[r] + pr->ml[L] + pr->token_pen;
                A6DpNode *t = &dp[(q + L) & A6_RING_MASK];
                if (nc < t->cost) {
                    t->cost = nc; t->len = (uint16_t)L; t->dist = d; t->type = 2; t->ridx = (uint8_t)r; t->runlen = 0;
                    for (int z = 0; z < A6_NREP; z++) t->rep[z] = nr[z];
                }
            }
        }
        if (mc) {
            int np = mc[q].np;
            uint32_t nmax = 0;
            for (int i = 0; i < np; i++) if (mc[q].len[i] > nmax) nmax = mc[q].len[i];
            for (size_t ci = 0; ci < sizeof(lcands) / sizeof(lcands[0]); ci++) {
                uint32_t L = lcands[ci];
                if (L < 4 || L > nmax || L > maxlen) continue;
                uint32_t bestc = A6_INF; int bi = -1;
                for (int i = 0; i < np; i++) {
                    if (mc[q].len[i] < L) continue;
                    uint32_t d = mc[q].dist[i];
                    uint32_t eb; int code = a6_of_rep2_code(d, &eb);
                    uint32_t c2 = pr->of[code] + (eb << 4);
                    if (c2 < bestc) { bestc = c2; bi = i; }
                }
                if (bi < 0) continue;
                uint32_t d = mc[q].dist[bi];
                uint32_t nr[A6_NREP] = { d, reps[0] };
                uint32_t nc = cost + pr->ll[0] + bestc + pr->ml[L] + pr->token_pen;
                A6DpNode *t = &dp[(q + L) & A6_RING_MASK];
                if (nc < t->cost) {
                    t->cost = nc; t->len = (uint16_t)L; t->dist = d; t->type = 1; t->ridx = 0; t->runlen = 0;
                    for (int z = 0; z < A6_NREP; z++) t->rep[z] = nr[z];
                }
            }
            for (int i = 0; i < np; i++) {
                uint32_t L = mc[q].len[i], d = mc[q].dist[i];
                if (L < 4 || L > maxlen) continue;
                uint32_t eb; int code = a6_of_rep2_code(d, &eb);
                uint32_t nr[A6_NREP] = { d, reps[0] };
                uint32_t nc = cost + pr->ll[0] + pr->of[code] + (eb << 4) + pr->ml[L] + pr->token_pen;
                A6DpNode *t = &dp[(q + L) & A6_RING_MASK];
                if (nc < t->cost) {
                    t->cost = nc; t->len = (uint16_t)L; t->dist = d; t->type = 1; t->ridx = 0; t->runlen = 0;
                    for (int z = 0; z < A6_NREP; z++) t->rep[z] = nr[z];
                }
            }
        }
        if (m3 && m3[q].np) {
            uint32_t L = m3[q].len[0], d = m3[q].dist[0];
            if (L >= 3 && L <= maxlen && d > 0 && d <= q) {
                uint32_t eb; int code = a6_of_rep2_code(d, &eb);
                uint32_t nr[A6_NREP] = { d, reps[0] };
                uint32_t nc = cost + pr->ll[0] + pr->of[code] + (eb << 4) + pr->ml[L] + pr->token_pen;
                A6DpNode *t = &dp[(q + L) & A6_RING_MASK];
                if (nc < t->cost) {
                    t->cost = nc; t->len = (uint16_t)L; t->dist = d; t->type = 1; t->ridx = 0; t->runlen = 0;
                    for (int z = 0; z < A6_NREP; z++) t->rep[z] = nr[z];
                }
                if (L > 3) {
                    uint32_t nc3 = cost + pr->ll[0] + pr->of[code] + (eb << 4) + pr->ml[3] + pr->token_pen;
                    A6DpNode *t3 = &dp[(q + 3) & A6_RING_MASK];
                    if (nc3 < t3->cost) {
                        t3->cost = nc3; t3->len = 3; t3->dist = d; t3->type = 1; t3->ridx = 0; t3->runlen = 0;
                        for (int z = 0; z < A6_NREP; z++) t3->rep[z] = nr[z];
                    }
                }
            }
        }
        cq->cost = A6_INF;
    }
    { A6DpNode *t2 = &dp[n & A6_RING_MASK]; rmeta[n] = (uint32_t)t2->len | ((uint32_t)t2->type << 16) | ((uint32_t)t2->ridx << 18); rdist[n] = t2->dist; }
    uint32_t nt = 0, lit_after = 0, q = n;
    int bad = 0;
    while (q > 0) {
        uint32_t meta = rmeta[q];
        uint32_t len = meta & 0xFFFFu;
        uint8_t type = (uint8_t)((meta >> 16) & 3);
        if (!len || len > q) { bad = 1; break; }
        if (type == 0) { lit_after++; q -= 1; }
        else {
            if (nt == 0 && lit_after) {
                if (nt >= cap) { bad = 1; break; }
                toks[nt].litrun = lit_after; toks[nt].mlen = 0; toks[nt].dist = 0; nt++; lit_after = 0;
            } else if (lit_after) { toks[nt - 1].litrun = lit_after; lit_after = 0; }
            if (nt >= cap) { bad = 1; break; }
            toks[nt].litrun = 0; toks[nt].mlen = len; toks[nt].dist = rdist[q]; nt++;
            q -= len;
        }
    }
    if (!bad) {
        if (lit_after) {
            if (nt > 0) toks[nt - 1].litrun = lit_after;
            else { if (nt >= cap) bad = 1; else { toks[nt].litrun = lit_after; toks[nt].mlen = 0; toks[nt].dist = 0; nt++; } }
        }
        if (!bad) for (uint32_t i = 0; i < nt / 2; i++) { A6Token tmp = toks[i]; toks[i] = toks[nt - 1 - i]; toks[nt - 1 - i] = tmp; }
    }
    if (bad) nt = 0;
    free(dp); free(rmeta); free(rdist);
    return nt;
}

static void a6_build_prices(const uint8_t *src, uint32_t n, const A6Token *toks, uint32_t nt, A6Prices *pr) {
    uint32_t litf[2][256];
    memset(litf, 0, sizeof litf);
    uint32_t llf[61] = {0}, mlf[52] = {0}, off[64] = {0};
    uint32_t reps[A6_NREP] = {1, 2};
    uint32_t pos = 0;
    for (uint32_t i = 0; i < nt; i++) {
        uint32_t run = toks[i].litrun;
        for (uint32_t k = 0; k < run; k++) {
            uint32_t pp = pos + k;
            uint32_t lc = pp ? (a6_is_lower(src[pp - 1]) ? 1u : 0u) : 0u;
            litf[lc][src[pp]]++;
        }
        pos += run;
        uint32_t eb; int s = a6_a3_litrun_sym(run, &eb); llf[s]++;
        if (toks[i].mlen) {
            uint32_t ml = toks[i].mlen, d = toks[i].dist;
            int ms = a6_zml_sym(ml); mlf[ms]++;
            int r = -1;
            for (int k = 0; k < A6_NREP; k++) if (reps[k] == d) { r = k; break; }
            if (r >= 0) {
                off[r]++;
                uint32_t tmp = reps[r]; for (int z = r; z > 0; z--) reps[z] = reps[z - 1]; reps[0] = tmp;
            } else {
                uint32_t eb2; int code = a6_of_rep2_code(d, &eb2); off[code]++;
                for (int z = A6_NREP - 1; z > 0; z--) reps[z] = reps[z - 1];
                reps[0] = d;
            }
            pos += ml;
        }
    }
    uint32_t lit_tot[2] = {0, 0}, ll_tot = 0, ml_tot = 0, of_tot = 0;
    for (int c = 0; c < 2; c++) for (int i = 0; i < 256; i++) lit_tot[c] += litf[c][i];
    for (int i = 0; i < 61; i++) ll_tot += llf[i];
    for (int i = 0; i < 52; i++) ml_tot += mlf[i];
    for (int i = 0; i < 64; i++) of_tot += off[i];
    for (int c = 0; c < 2; c++) for (int i = 0; i < 256; i++)
        pr->lit[c][i] = a6_freq_price(litf[c][i], lit_tot[c], 0);
    for (uint32_t L = 0; L <= A6_MAXLEN; L++) {
        int s = a6_zml_sym(L);
        int eb = a6_ml_eb[s];
        pr->ml[L] = a6_freq_price(mlf[s], ml_tot, (uint32_t)eb);
    }
    for (int c = 0; c < 64; c++) pr->of[c] = a6_freq_price(off[c], of_tot, 0);
    for (int r = 0; r < A6_NREP; r++) pr->rep[r] = a6_freq_price(off[r], of_tot, 0);
    for (uint32_t run = 0; run < 65536; run++) {
        uint32_t eb; int s = a6_a3_litrun_sym(run, &eb);
        pr->ll[run] = a6_freq_price(llf[s], ll_tot, eb);
    }
    (void)n;
}

static uint32_t a6_parse_variant(const uint8_t *src, uint32_t n, const A6MC *mc, const A6MC *m3,
                                 int use_m3, uint32_t pen, int iters, A6Token *toks, uint32_t cap) {
    A6Prices *pr = (A6Prices *)malloc(sizeof(A6Prices));
    if (!pr) return 0;
    for (int c = 0; c < 2; c++) for (int i = 0; i < 256; i++) pr->lit[c][i] = 8 << 4;
    for (uint32_t L = 0; L <= A6_MAXLEN; L++) pr->ml[L] = (4 + (L > 16 ? 8 : 0)) << 4;
    for (int c = 0; c < 64; c++) pr->of[c] = 5 << 4;
    for (int r = 0; r < A6_NREP; r++) pr->rep[r] = 4 << 4;
    for (uint32_t r = 0; r < 65536; r++) pr->ll[r] = 4 << 4;
    pr->token_pen = pen;
    A6Token *toks2 = (A6Token *)malloc((size_t)cap * sizeof(A6Token));
    if (!toks2) { free(pr); return 0; }
    A6Token *orig = toks;
    uint32_t nt = a6_parse_dp(src, n, pr, toks, cap, mc, use_m3 ? m3 : NULL, A6_MAXLEN);
    for (int it = 1; it < iters && nt; it++) {
        a6_build_prices(src, n, toks, nt, pr);
        pr->token_pen = pen;
        uint32_t nt2 = a6_parse_dp(src, n, pr, toks2, cap, mc, use_m3 ? m3 : NULL, A6_MAXLEN);
        if (!nt2) break;
        A6Token *tmp = toks; toks = toks2; toks2 = tmp; nt = nt2;
    }
    if (toks != orig) {
        if (nt) memcpy(orig, toks, (size_t)nt * sizeof(A6Token));
        free(toks);
    } else {
        free(toks2);
    }
    free(pr);
    return nt;
}

/* ---- token encoding ---- */
typedef struct {
    int mode, nctx;
    uint8_t lens[4][256];
    uint16_t codes[4][256];
    size_t streamBytes[4];
    size_t jumpBytes;
    size_t litLen;
    size_t hdrBytes;
    size_t hdrBits;
    int high;
    uint8_t bm[32];
    size_t total;
} A6LitPlan;

static void a6_lit_plan(const uint8_t *litRaw, size_t totlit, int mode, uint8_t *ctxbuf, A6LitPlan *pl) {
    memset(pl, 0, sizeof *pl);
    pl->mode = mode;
    pl->nctx = a6_nctx[mode];
    const uint8_t *ctxmap = a6_ctxmap[mode];
    int nstreams = totlit >= 6 ? 2 : 1;
    size_t seg = (totlit + 1) / 2;
    uint32_t freq[4][256];
    memset(freq, 0, sizeof freq);
    for (int j = 0; j < nstreams; j++) {
        size_t s0 = (size_t)j * seg;
        size_t len = (j < 1 && nstreams == 2) ? seg : totlit - s0;
        if (nstreams == 1) { s0 = 0; len = totlit; }
        uint32_t prev = 0;
        for (size_t k = 0; k < len; k++) {
            uint32_t c = ctxmap[prev];
            uint8_t sym = litRaw[s0 + k];
            ctxbuf[s0 + k] = (uint8_t)c;
            freq[c][sym]++;
            prev = sym;
        }
    }
    for (int c = 0; c < pl->nctx; c++) {
        a6_huff_lengths(freq[c], 256, pl->lens[c], A6_LIT_BITS);
        a6_codes(pl->lens[c], 256, pl->codes[c]);
    }
    memset(pl->bm, 0, sizeof pl->bm);
    for (int s = 0; s < 256; s++) {
        int used = 0;
        for (int c = 0; c < pl->nctx; c++) if (pl->lens[c][s]) used = 1;
        if (used) pl->bm[s >> 3] |= (uint8_t)(1u << (s & 7));
        if (used && s >= 128) pl->high = 1;
    }
    size_t totalBits = 0;
    for (int j = 0; j < nstreams; j++) {
        size_t s0 = (size_t)j * seg;
        size_t len = (j < 1 && nstreams == 2) ? seg : totlit - s0;
        if (nstreams == 1) { s0 = 0; len = totlit; }
        size_t bits = 0;
        for (size_t k = 0; k < len; k++) {
            uint8_t c = ctxbuf[s0 + k];
            bits += pl->lens[c][litRaw[s0 + k]];
        }
        pl->streamBytes[j] = (bits + 1 + 7) / 8;
        totalBits += bits;
    }
    pl->jumpBytes = 0;
    if (nstreams == 2) pl->jumpBytes = a6_varint_len(pl->streamBytes[0]);
    pl->litLen = pl->jumpBytes + pl->streamBytes[0] + pl->streamBytes[1];
    if (nstreams == 1) pl->litLen = pl->streamBytes[0];
    size_t hdrBits = 0;
    for (int s = 0; s < 256; s++) if ((pl->bm[s >> 3] >> (s & 7)) & 1) {
        if (pl->nctx == 1) {
            hdrBits += a6_single_len[pl->lens[0][s]];
        } else {
            for (int k = 0; k < pl->nctx; k += 2) {
                uint32_t a = pl->lens[k][s];
                uint32_t b = (k + 1 < pl->nctx) ? pl->lens[k + 1][s] : 0;
                uint32_t idx = a6_pair_idx[a * 11 + b];
                hdrBits += a6_pair_len[idx];
                if (idx == 48) hdrBits += 8;
            }
        }
    }
    pl->hdrBits = hdrBits;
    pl->hdrBytes = 16 + (pl->high ? 16 : 0) + (hdrBits + 7) / 8;
    pl->total = pl->litLen + pl->hdrBytes;
}

typedef struct {
    int map;
    uint8_t lllen[64], mllen[64], oflen[112];
    uint16_t llcode[64], mlcode[64], ofcode[112];
    int singleLL, singleML, singleOF;
    uint8_t llmode, mlmode, ofmode;
    size_t llhdr, mlhdr, ofhdr;
    size_t seqBytes;
    size_t hdrBytes;
    size_t hdrBits;
    size_t total;
} A6SeqPlan;

static inline int a6_ll_map(int map, uint32_t l, uint32_t *eb, uint32_t *extra) {
    if (map == 0 || map == 2) {
        int s = a6_zll_sym(l);
        *eb = a6_ll_eb[s]; *extra = l - a6_ll_base[s];
        return s;
    }
    if (l < 16) { *eb = 0; *extra = 0; return (int)l; }
    int k = 31 - __builtin_clz(l);
    uint32_t bit = (l >> (k - 1)) & 1u;
    uint32_t base = (2u | bit) << (k - 1);
    *eb = (uint32_t)(k - 1); *extra = l - base;
    return 16 + 2 * (k - 4) + (int)bit;
}
static inline int a6_ml_map(int map, uint32_t l, uint32_t *eb, uint32_t *extra) {
    if (map == 0 || map == 2) {
        int s = a6_zml_sym(l);
        *eb = a6_ml_eb[s]; *extra = l - a6_ml_base[s];
        return s;
    }
    if (l <= 17) { *eb = 0; *extra = 0; return (int)l - 2; }
    uint32_t L2 = l - 2;
    int k = 31 - __builtin_clz(L2);
    uint32_t bit = (L2 >> (k - 1)) & 1u;
    uint32_t base = (2u | bit) << (k - 1);
    *eb = (uint32_t)(k - 1); *extra = L2 - base;
    return 16 + 2 * (k - 4) + (int)bit;
}
static inline int a6_of_map(int map, uint32_t d, uint32_t *eb, uint32_t *extra) {
    if (map < 2) {
        if (d <= 3) { *eb = 0; *extra = 0; return 1 + (int)d; }
        int k = 31 - __builtin_clz(d);
        uint32_t bit = (d >> (k - 1)) & 1u;
        uint32_t base = (2u | bit) << (k - 1);
        *eb = (uint32_t)(k - 1); *extra = d - base;
        return 5 + 2 * (k - 2) + (int)bit;
    }
    if (d <= 32) { *eb = 0; *extra = 0; return 1 + (int)d; }
    int k = 31 - __builtin_clz(d);
    uint32_t top = (d >> (k - 2)) & 3u;
    uint32_t base = (4u | top) << (k - 2);
    *eb = (uint32_t)(k - 2); *extra = d - base;
    return 34 + 4 * (k - 5) + (int)top;
}

static size_t a6_table_hdr_size(const uint8_t *len, int nsym, int single, uint8_t *mode_out,
                                size_t *bits_out, size_t *bytes_out) {
    if (single >= 0) { *mode_out = 3; *bits_out = 0; *bytes_out = 2; return 2; }
    int cnt = 0;
    size_t bits_all = 0, bits_used = 0;
    for (int i = 0; i < nsym; i++) if (len[i]) {
        cnt++;
        bits_all += a6_single_len[len[i]];
        bits_used += a6_single_len[len[i]];
    } else {
        bits_all += a6_single_len[0];
    }
    size_t c_dense = 1 + (bits_all + 7) / 8;
    size_t c_bm = 1 + (size_t)((nsym + 7) / 8) + (bits_used + 7) / 8;
    size_t c_sp = 1 + 1 + (size_t)cnt + (bits_used + 7) / 8;
    if (c_dense <= c_bm && c_dense <= c_sp) { *mode_out = 0; *bits_out = bits_all; *bytes_out = 1; return c_dense; }
    if (c_bm <= c_sp) { *mode_out = 1; *bits_out = bits_used; *bytes_out = 1 + (size_t)((nsym + 7) / 8); return c_bm; }
    *mode_out = 2; *bits_out = bits_used; *bytes_out = 1 + 1 + (size_t)cnt; return c_sp;
}

static void a6_seq_plan(const A6Token *toks, uint32_t nt, int map,
                        uint8_t *llsym, uint8_t *mlsym, uint8_t *ofsym,
                        uint8_t *lleb, uint8_t *mleb, uint8_t *ofeb,
                        uint32_t *llextra, uint32_t *mlextra, uint32_t *ofextra,
                        A6SeqPlan *pl) {
    memset(pl, 0, sizeof *pl);
    pl->map = map;
    uint32_t llf[64] = {0}, mlf[64] = {0}, offf[112] = {0};
    uint32_t reps[A6_NREP] = {1, 2};
    uint32_t ns = 0;
    for (uint32_t i = 0; i < nt; i++) {
        if (!toks[i].mlen) continue;
        uint32_t ll = toks[i].litrun, ml = toks[i].mlen, d = toks[i].dist;
        uint32_t eb, ex;
        int s = a6_ll_map(map, ll, &eb, &ex);
        llsym[ns] = (uint8_t)s; lleb[ns] = (uint8_t)eb; llextra[ns] = ex; llf[s]++;
        s = a6_ml_map(map, ml, &eb, &ex);
        mlsym[ns] = (uint8_t)s; mleb[ns] = (uint8_t)eb; mlextra[ns] = ex; mlf[s]++;
        int rk = -1;
        for (int r = 0; r < A6_NREP; r++) if (reps[r] == d) { rk = r; break; }
        if (rk >= 0) {
            ofsym[ns] = (uint8_t)rk; ofeb[ns] = 0; ofextra[ns] = 0; offf[rk]++;
            uint32_t tmp = reps[rk]; for (int z = rk; z > 0; z--) reps[z] = reps[z - 1]; reps[0] = tmp;
        } else {
            s = a6_of_map(map, d, &eb, &ex);
            ofsym[ns] = (uint8_t)s; ofeb[ns] = (uint8_t)eb; ofextra[ns] = ex; offf[s]++;
            for (int z = A6_NREP - 1; z > 0; z--) reps[z] = reps[z - 1];
                reps[0] = d;
        }
        ns++;
    }
    int cntLL = 0, cntML = 0, cntOF = 0, lastLL = 0, lastML = 0, lastOF = 0;
    for (int i = 0; i < A6_NLL; i++) if (llf[i]) { cntLL++; lastLL = i; }
    for (int i = 0; i < A6_NML; i++) if (mlf[i]) { cntML++; lastML = i; }
    for (int i = 0; i < A6_NOF; i++) if (offf[i]) { cntOF++; lastOF = i; }
    pl->singleLL = cntLL <= 1 ? (cntLL ? lastLL : 0) : -1;
    pl->singleML = cntML <= 1 ? (cntML ? lastML : 0) : -1;
    pl->singleOF = cntOF <= 1 ? (cntOF ? lastOF : 0) : -1;
    if (pl->singleLL < 0) { a6_huff_lengths(llf, A6_NLL, pl->lllen, A6_SEQ_BITS); a6_codes(pl->lllen, A6_NLL, pl->llcode); }
    if (pl->singleML < 0) { a6_huff_lengths(mlf, A6_NML, pl->mllen, A6_SEQ_BITS); a6_codes(pl->mllen, A6_NML, pl->mlcode); }
    if (pl->singleOF < 0) { a6_huff_lengths(offf, A6_NOF, pl->oflen, A6_SEQ_BITS); a6_codes(pl->oflen, A6_NOF, pl->ofcode); }
    size_t bits = 1;
    for (uint32_t i = 0; i < ns; i++) {
        bits += lleb[i] + mleb[i] + ofeb[i];
        if (pl->singleLL < 0) bits += pl->lllen[llsym[i]];
        if (pl->singleML < 0) bits += pl->mllen[mlsym[i]];
        if (pl->singleOF < 0) bits += pl->oflen[ofsym[i]];
    }
    pl->seqBytes = (bits + 7) / 8;
    size_t bll, bml, bof, yll, yml, yof;
    pl->llhdr = a6_table_hdr_size(pl->lllen, A6_NLL, pl->singleLL, &pl->llmode, &bll, &yll);
    pl->mlhdr = a6_table_hdr_size(pl->mllen, A6_NML, pl->singleML, &pl->mlmode, &bml, &yml);
    pl->ofhdr = a6_table_hdr_size(pl->oflen, A6_NOF, pl->singleOF, &pl->ofmode, &bof, &yof);
    pl->hdrBytes = pl->llhdr + pl->mlhdr + pl->ofhdr;
    pl->hdrBits = (yll + yml + yof) * 8 + bll + bml + bof;
    pl->total = pl->seqBytes + pl->hdrBytes;
}

static void a6_bw_put_table(A6BW *bw, const uint8_t *len, int nsym, int single, uint8_t mode) {
    if (single >= 0) {
        a6_bw_put(bw, 3, 8);
        a6_bw_put(bw, (uint32_t)single, 8);
        return;
    }
    a6_bw_put(bw, mode, 8);
    if (mode == 0) {
        for (int i = 0; i < nsym; i++) a6_bw_put(bw, a6_single_code[len[i]], a6_single_len[len[i]]);
    } else if (mode == 1) {
        int bmbytes = (nsym + 7) / 8;
        uint8_t bm[16];
        memset(bm, 0, sizeof bm);
        for (int i = 0; i < nsym; i++) if (len[i]) bm[i >> 3] |= (uint8_t)(1u << (i & 7));
        for (int i = 0; i < bmbytes; i++) a6_bw_put(bw, bm[i], 8);
        for (int i = 0; i < nsym; i++) if (len[i]) a6_bw_put(bw, a6_single_code[len[i]], a6_single_len[len[i]]);
    } else {
        int cnt = 0;
        for (int i = 0; i < nsym; i++) if (len[i]) cnt++;
        a6_bw_put(bw, (uint32_t)cnt, 8);
        int prev = -1;
        for (int i = 0; i < nsym; i++) if (len[i]) {
            a6_bw_put(bw, (uint32_t)(i - prev - 1), 8);
            a6_bw_put(bw, a6_single_code[len[i]], a6_single_len[len[i]]);
            prev = i;
        }
    }
}

static size_t a6_encode_tokens(const uint8_t *src, size_t n, const A6Token *toks, uint32_t nt,
                               uint8_t *dst, size_t cap) {
    size_t totlit = 0;
    for (uint32_t i = 0; i < nt; i++) totlit += toks[i].litrun;
    if (totlit > n) return 0;
    uint8_t *litRaw = (uint8_t *)malloc(totlit ? totlit : 1);
    uint8_t *ctxbuf = (uint8_t *)malloc(totlit ? totlit : 1);
    if (!litRaw || !ctxbuf) { free(litRaw); free(ctxbuf); return 0; }
    size_t pos = 0, litpos = 0;
    for (uint32_t i = 0; i < nt; i++) {
        size_t run = toks[i].litrun;
        if (pos + run > n) { free(litRaw); free(ctxbuf); return 0; }
        if (run) memcpy(litRaw + litpos, src + pos, run);
        pos += run; litpos += run;
        if (toks[i].mlen) {
            if (pos + toks[i].mlen > n) { free(litRaw); free(ctxbuf); return 0; }
            pos += toks[i].mlen;
        }
    }
    if (pos != n) { free(litRaw); free(ctxbuf); return 0; }

    A6LitPlan bestLit, pl;
    int haveLit = 0;
    for (int mode = 0; mode <= 12; mode++) {
        a6_lit_plan(litRaw, totlit, mode, ctxbuf, &pl);
        if (!haveLit || pl.total < bestLit.total) { bestLit = pl; haveLit = 1; }
    }
    a6_lit_plan(litRaw, totlit, bestLit.mode, ctxbuf, &bestLit);
    uint32_t ns = 0;
    for (uint32_t i = 0; i < nt; i++) if (toks[i].mlen) ns++;
    uint8_t *llsym = (uint8_t *)malloc(ns ? ns : 1), *mlsym = (uint8_t *)malloc(ns ? ns : 1), *ofsym = (uint8_t *)malloc(ns ? ns : 1);
    uint8_t *lleb = (uint8_t *)malloc(ns ? ns : 1), *mleb = (uint8_t *)malloc(ns ? ns : 1), *ofeb = (uint8_t *)malloc(ns ? ns : 1);
    uint32_t *llextra = (uint32_t *)malloc((ns ? ns : 1) * sizeof(uint32_t));
    uint32_t *mlextra = (uint32_t *)malloc((ns ? ns : 1) * sizeof(uint32_t));
    uint32_t *ofextra = (uint32_t *)malloc((ns ? ns : 1) * sizeof(uint32_t));
    if (!llsym || !mlsym || !ofsym || !lleb || !mleb || !ofeb || !llextra || !mlextra || !ofextra) {
        free(litRaw); free(ctxbuf); free(llsym); free(mlsym); free(ofsym);
        free(lleb); free(mleb); free(ofeb); free(llextra); free(mlextra); free(ofextra);
        return 0;
    }
    A6SeqPlan bestSeq, sp;
    int haveSeq = 0;
    for (int map = 0; map < 4; map++) {
        a6_seq_plan(toks, nt, map, llsym, mlsym, ofsym, lleb, mleb, ofeb, llextra, mlextra, ofextra, &sp);
        if (!haveSeq || sp.total < bestSeq.total) { bestSeq = sp; haveSeq = 1; }
    }
    a6_seq_plan(toks, nt, bestSeq.map, llsym, mlsym, ofsym, lleb, mleb, ofeb, llextra, mlextra, ofextra, &bestSeq);
    size_t hdrBytes = 16 + (bestLit.high ? 16 : 0) + (bestLit.hdrBits + bestSeq.hdrBits + 7) / 8;
    size_t hdrSize = 1 + a6_varint_len(ns) + a6_varint_len(totlit) + a6_varint_len(bestLit.litLen) + hdrBytes;
    size_t total = hdrSize + bestLit.litLen + bestSeq.seqBytes;
    if (total > cap) {
        free(litRaw); free(ctxbuf); free(llsym); free(mlsym); free(ofsym);
        free(lleb); free(mleb); free(ofeb); free(llextra); free(mlextra); free(ofextra);
        return 0;
    }
    uint8_t *op = dst;
    *op++ = (uint8_t)((bestLit.mode & 15) | ((bestSeq.map & 3) << 4) | (bestLit.high ? 0x40 : 0));
    op = a6_put_varint(op, ns);
    op = a6_put_varint(op, totlit);
    op = a6_put_varint(op, bestLit.litLen);
    A6BW bw = { op, dst + cap, 0, 0 };
    for (int i = 0; i < 16; i++) a6_bw_put(&bw, bestLit.bm[i], 8);
    if (bestLit.high) for (int i = 16; i < 32; i++) a6_bw_put(&bw, bestLit.bm[i], 8);
    for (int s = 0; s < 256; s++) if ((bestLit.bm[s >> 3] >> (s & 7)) & 1) {
        if (bestLit.nctx == 1) {
            uint32_t l = bestLit.lens[0][s];
            a6_bw_put(&bw, a6_single_code[l], a6_single_len[l]);
        } else {
            for (int k = 0; k < bestLit.nctx; k += 2) {
                uint32_t a = bestLit.lens[k][s];
                uint32_t b = (k + 1 < bestLit.nctx) ? bestLit.lens[k + 1][s] : 0;
                uint32_t idx = a6_pair_idx[a * 11 + b];
                a6_bw_put(&bw, a6_pair_code[idx], a6_pair_len[idx]);
                if (idx == 48) a6_bw_put(&bw, a | (b << 4), 8);
            }
        }
    }
    a6_bw_put_table(&bw, bestSeq.lllen, A6_NLL, bestSeq.singleLL, bestSeq.llmode);
    a6_bw_put_table(&bw, bestSeq.mllen, A6_NML, bestSeq.singleML, bestSeq.mlmode);
    a6_bw_put_table(&bw, bestSeq.oflen, A6_NOF, bestSeq.singleOF, bestSeq.ofmode);
    a6_bw_flush(&bw);
    op = bw.p;
    if ((size_t)(op - dst) != hdrSize) {
        free(litRaw); free(ctxbuf); free(llsym); free(mlsym); free(ofsym);
        free(lleb); free(mleb); free(ofeb); free(llextra); free(mlextra); free(ofextra);
        return 0;
    }
    int nstreams = totlit >= 6 ? 2 : 1;
    size_t seg = (totlit + 1) / 2;
    if (nstreams == 2) op = a6_put_varint(op, bestLit.streamBytes[0]);
    for (int j = 0; j < nstreams; j++) {
        size_t s0 = (size_t)j * seg;
        size_t len = (j < 1 && nstreams == 2) ? seg : totlit - s0;
        if (nstreams == 1) { s0 = 0; len = totlit; }
        A6RW w = { op, dst + cap, 0, 0 };
        for (size_t k = len; k-- > 0;) {
            uint8_t c = ctxbuf[s0 + k];
            uint8_t sym = litRaw[s0 + k];
            a6_rw_raw(&w, bestLit.codes[c][sym], bestLit.lens[c][sym]);
        }
        a6_rw_raw(&w, 1, 1);
        a6_rw_flush(&w);
        if ((size_t)(w.p - op) != bestLit.streamBytes[j]) {
            free(litRaw); free(ctxbuf); free(llsym); free(mlsym); free(ofsym);
            free(lleb); free(mleb); free(ofeb); free(llextra); free(mlextra); free(ofextra);
            return 0;
        }
        op += bestLit.streamBytes[j];
    }
    {
        A6RW w = { op, dst + cap, 0, 0 };
        for (uint32_t i = ns; i-- > 0;) {
            a6_rw_raw(&w, ofextra[i], ofeb[i]);
            a6_rw_raw(&w, mlextra[i], mleb[i]);
            a6_rw_raw(&w, llextra[i], lleb[i]);
            if (bestSeq.singleOF < 0) a6_rw_raw(&w, bestSeq.ofcode[ofsym[i]], bestSeq.oflen[ofsym[i]]);
            if (bestSeq.singleML < 0) a6_rw_raw(&w, bestSeq.mlcode[mlsym[i]], bestSeq.mllen[mlsym[i]]);
            if (bestSeq.singleLL < 0) a6_rw_raw(&w, bestSeq.llcode[llsym[i]], bestSeq.lllen[llsym[i]]);
        }
        a6_rw_raw(&w, 1, 1);
        a6_rw_flush(&w);
        if ((size_t)(w.p - op) != bestSeq.seqBytes) {
            free(litRaw); free(ctxbuf); free(llsym); free(mlsym); free(ofsym);
            free(lleb); free(mleb); free(ofeb); free(llextra); free(mlextra); free(ofextra);
            return 0;
        }
        op += bestSeq.seqBytes;
    }
    free(litRaw); free(ctxbuf); free(llsym); free(mlsym); free(ofsym);
    free(lleb); free(mleb); free(ofeb); free(llextra); free(mlextra); free(ofextra);
    return (size_t)(op - dst);
}

size_t aurora6_compressBound(size_t n) { return n + n / 2 + 65536; }

size_t aurora6_compress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    g_a6_error = "ok";
    if (!src || !dst || n == 0 || n > A6_DP_MAX) return 0;
    a6_init();
    uint32_t un = (uint32_t)n;
    uint32_t capTok = un / 2 + 16;
    A6Token *toks = (A6Token *)malloc((size_t)capTok * sizeof(A6Token));
    A6MC *mc = (A6MC *)malloc((size_t)un * sizeof(A6MC));
    A6MC *m3 = (A6MC *)malloc((size_t)un * sizeof(A6MC));
    if (!toks || !mc || !m3) { free(toks); free(mc); free(m3); return 0; }
    int hb = 16;
    while ((1u << hb) < un && hb < 20) hb++;
    A6Bt bf;
    if (a6_bt_init(&bf, src, un, hb, 128, 256, A6_MAXLEN)) { free(toks); free(mc); free(m3); return 0; }
    A6F3 f3;
    int have3 = (a6_f3_init(&f3, un, 20, 32) == 0);
    for (uint32_t q = 0; q < un; q++) {
        uint32_t lens[8], dists[8];
        int np = a6_bt_find_insert(&bf, q, lens, dists, 8);
        mc[q].np = (uint8_t)np;
        for (int i = 0; i < np; i++) { mc[q].len[i] = (uint16_t)lens[i]; mc[q].dist[i] = dists[i]; }
        m3[q].np = 0;
        if (have3) {
            uint32_t l3, d3;
            if (a6_f3_find_insert(&f3, src, un, q, &l3, &d3)) { m3[q].np = 1; m3[q].len[0] = (uint16_t)l3; m3[q].dist[0] = d3; }
        }
    }
    a6_bt_free(&bf);
    if (have3) a6_f3_free(&f3);
    size_t best = 0;
    uint8_t *tmp = (uint8_t *)malloc(cap);
    if (!tmp) { free(toks); free(mc); free(m3); return 0; }
    static const struct { int use_m3; uint32_t pen; } variants[] = {
        { 0, 0 }, { 0, 8 }, { 0, 16 }, { 0, 32 }, { 1, 0 }, { 1, 16 }
    };
    int nvar = (int)(sizeof(variants) / sizeof(variants[0]));
    int iters = 4;
    if (un > 131072u) { nvar = 2; iters = 2; }
    for (int vi = 0; vi < nvar; vi++) {
        uint32_t nt = a6_parse_variant(src, un, mc, m3, variants[vi].use_m3, variants[vi].pen, iters, toks, capTok);
        if (!nt) continue;
        size_t sz = a6_encode_tokens(src, n, toks, nt, tmp, cap);
        if (sz && (!best || sz < best)) {
            memcpy(dst, tmp, sz);
            best = sz;
        }
    }
    free(tmp); free(toks); free(mc); free(m3);
    return best;
}

/* ---- warmup ---- */
static const uint8_t a6_warm_stream1[] = {
    2,125,238,7,219,4,0,4,0,0,5,247,3,12,254,243,255,3,254,251,253,2,248,246,135,17,136,218,90,104,35,237,194,62,193,127,156,123,5,246,9,252,223,249,236,19,216,45,255,223,96,159,193,246,9,238,83,216,39,247,125,227,252,194,125,186,251,55,211,219,7,231,180,143,110,31,157,191,88,101,237,35,218,71,235,243,219,6,94,216,0,127,255,221,192,192,0,0,0,61,192,0,81,69,52,147,40,162,136,15,231,232,16,0,0,0,7,253,196,176,82,77,32,16,127,247,240,0,0,0,0,0,0,0,0,4,81,72,0,0,238,36,112,164,2,134,171,242,22,80,69,29,196,79,145,39,82,105,51,1,197,104,46,59,163,34,181,114,174,226,140,136,34,184,222,192,244,13,157,55,94,141,177,44,145,1,19,160,75,135,41,55,242,80,28,85,156,125,225,186,235,76,75,101,29,184,38,115,53,86,69,56,166,12,157,229,65,17,204,164,102,122,1,93,35,116,183,129,69,119,88,209,217,119,234,42,73,204,26,97,37,147,82,140,139,221,83,244,76,18,18,31,232,23,83,230,188,169,102,216,64,42,194,15,38,131,77,124,128,53,34,225,3,93,10,153,116,118,57,163,163,11,165,155,40,242,125,201,108,184,217,243,54,196,118,247,82,161,211,33,46,88,23,164,225,179,5,120,86,75,46,86,151,10,252,47,168,23,126,48,158,97,18,218,28,53,157,15,232,185,118,150,54,127,224,41,146,247,183,73,118,169,168,164,219,209,5,239,208,33,39,95,14,54,109,57,219,158,44,224,76,173,30,48,205,165,72,113,193,139,118,187,215,238,90,67,181,204,94,110,91,18,201,191,32,217,58,32,13,74,105,115,73,139,211,241,185,217,11,116,227,215,2,91,23,208,92,237,114,232,75,98,206,23,124,118,47,252,77,81,189,20,190,96,25,101,230,211,37,82,149,23,242,3,128,181,126,82,112,200,102,214,50,246,73,39,203,238,7,37,253,228,254,49,43,27,181,143,216,3,215,149,31,15,46,145,110,161,188,254,248,253,246,61,188,141,119,114,77,62,63,94,132,79,159,14,221,166,22,183,241,179,235,26,226,35,94,239,187,93,94,126,159,103,246,199,62,7,159,13,195,8,207,82,124,3,135,240,16,15,122,168,206,110,186,117,63,159,132,7,157,230,255,121,126,110,23,250,216,5,120,197,221,173,250,180,134,62,231,66,159,198,139,144,242,160,215,26,144,230,107,202,210,188,47,247,78,69,14,165,155,231,184,216,124,14,159,155,60,199,214,245,21,153,184,90,16,244,178,237,235,121,92,244,79,254,194,79,123,177,7,22,40,62,133,48,62,150,214,198,140,102,192,121,207,8,120,224,90,2,29,225,99,243,46,54,112,18,89,197,61,212,45,21,87,116,39,167,206,34,172,131,146,248,36,134,195,29,74,23,85,154,98,54,74,148,188,5,78,49,222,43,205,205,182,74,174,14,224,152,125,231,237,6,142,23,39,92,49,107,68,49,111,34,231,93,98,147,200,13,57,123,115,246,90,3,132,73,150,178,146,106,198,15,19,119,148,227,4,141,115,85,44,127,49,88,4,151,174,72,103,89,232,101,164,204,6,151,198,171,50,71,158,148,154,41,244,141,67,1,229,45,2,165,49,14,71,227,236,72,179,164,238,247,165,59,132,246,213,111,52,105,99,210,228,112,195,14,250,107,93,113,251,129,9,57,109,28,74,60,17,169,30,139,75,87,197,171,71,20,68,20,42,178,118,18,191,114,182,191,158,216,27,45,135,164,36,87,71,155,7,24,183,195,110,62,49,71,77,117,73,135,144,170,17,235,217,136,95,78,173,166,187,90,101,151,153,214,152,75,74,100,155,120,36,66,156,92,220,84,86,140,126,210,37,2,39,35,133,128,107,226,152,30,141,252,97,108,237,190,146,175,10,229,212,238,206,188,11,5,16,139,27,104,214,74,142,201,184,60,73,54,248,25,140,82,129,143,233,33,244,74,115,1,215,102,211,153,2,23,108,108,216,231,2,241,37,73,108,117,203,194,220,61,188,246,170,151,11,207,219,164,183,237,218,140,4,180,39,76,217,19,248,165,133,189,215,4,220,20,198,202,139,163,46,27,148,214,51,234,68,104,174,23,186,53,146,238,164,52,155,22,86,182,247,178,232,235,232,104,60,254,227,67,90,120,35,135,78,131,166,8,134,131,205,135,120,73,6,221,52,80,138,111,228,93,217,59,121,58
};
static const uint8_t a6_warm_stream2[] = {
    0,134,1,254,3,235,1,0,4,0,0,0,80,255,35,0,0,0,0,32,233,61,0,199,192,112,224,1,46,107,109,182,218,2,252,0,128,0,0,0,0,0,59,191,226,64,124,5,128,0,0,0,0,63,36,1,224,32,160,15,192,60,0,194,80,27,0,64,0,0,0,0,4,126,170,222,104,11,74,21,109,160,124,71,75,120,160,22,21,159,119,179,169,62,19,94,50,117,45,157,84,107,227,37,70,165,135,59,132,39,166,121,144,7,106,42,186,102,210,46,137,77,42,187,135,21,49,57,35,184,200,228,185,239,96,146,234,124,199,174,80,53,247,158,212,4,197,124,145,245,72,106,57,42,152,137,180,14,242,152,148,119,195,99,84,226,42,212,149,84,114,255,147,111,63,63,95,129,227,223,247,255,63,71,161,226,235,191,175,223,159,35,223,159,159,63,126,125,254,1,188,204,55,137,139,24,117,101,91,124,11,173,50,94,48,7,171,146,173,108,14,77,209,140,96,50,125,76,252,157,103,82,87,80,18,155,71,213,130,183,160,122,12,20,38,158,201,39,34,117,79,151,71,82,70,217,209,144,148,92,214,203,216,163,93,232,38,58,101,58,252,34,217,25,245,37,165,224,38,201,77,167,88,135,123,35,220,122,230,27,85,7,69,175,131,242,8,79,180,226,167,164,48,209,246,101,116,73,144,48,11,9,18,36,72,144,160,58,221,61,149,131,6,165,12,53,160,3,13,180,135,254,208,106,250,31,36,6,97,8,178,152,133,4,105,42,65,130,4,9,179,144,244,73,80,77,56,16,149,6,4,87,111,24,212,204,31,212,137,6,162,198,186,240,114,26,148,121,198,142,200,224,244,178,250,195,233,226,205,196,113,227,216,113,24,207,11,191,167,15,59,188,7,199,97,28,7,137,231,210,48,164,203,27,210,48,164,97,72,195,144,134,113,188,24,210,6,164,97,56,227,253
};
static const uint8_t a6_warm_stream3[] = {
    0,1,3,1,0,0,0,0,0,0,0,0,0,0,0,0,14,0,0,0,247,254,3,3,3,12,3,5,51,5
};
static uint8_t a6_warm_out[2048];
static uint8_t a6_warm_scratch[AURORA6_SCRATCH_TABLES + 4096];
void aurora6_warm(void) {
    a6_init();
    for (int i = 0; i < 2; i++) {
        (void)aurora6_decompress_scratch(a6_warm_stream1, sizeof a6_warm_stream1, a6_warm_out, 2048,
                                         a6_warm_scratch, sizeof a6_warm_scratch);
        (void)aurora6_decompress_scratch(a6_warm_stream2, sizeof a6_warm_stream2, a6_warm_out, 2048,
                                         a6_warm_scratch, sizeof a6_warm_scratch);
        (void)aurora6_decompress_scratch(a6_warm_stream3, sizeof a6_warm_stream3, a6_warm_out, 24,
                                         a6_warm_scratch, sizeof a6_warm_scratch);
    }
}
