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
static uint8_t a6_pair_ab[48];
static uint8_t a6_pair_len_v[3][49];
static uint16_t a6_pair_code_v[3][49];
static uint8_t a6_pair_idx[121];
static uint16_t a6_pair_dec_v[3][1024];
static uint8_t a6_single_len[11];
static uint16_t a6_single_code[11];
static uint16_t a6_single_dec[1024];
static int a6_inited = 0;
static const uint16_t a6_lcands[] = {
    4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,26,28,30,32,36,40,44,48,56,
    64,72,80,96,112,128,144,160,192,224,256,288,320,384,448,480,512,576,640,768,896,1024,
    1152,1280,1536,1792,2048,2560,3072,3584,4096,5120,6144,8192,12288,16384,24576,32768,49152
};
#define A6_NLCANDS ((int)(sizeof(a6_lcands) / sizeof(a6_lcands[0])))
static uint8_t a6_lcand_ci[65537];
static int a6_lcand_ready = 0;
static void a6_lcand_init(void) {
    if (__atomic_load_n(&a6_lcand_ready, __ATOMIC_ACQUIRE)) return;
    int ci = -1;
    for (int L = 0; L <= 65536; L++) {
        while (ci + 1 < A6_NLCANDS && a6_lcands[ci + 1] <= L) ci++;
        a6_lcand_ci[L] = (uint8_t)(ci + 1);
    }
    __atomic_store_n(&a6_lcand_ready, 1, __ATOMIC_RELEASE);
}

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
    static const uint8_t plen0[49] = {
        4,4,4,4,4,4,4,5,5,5,5,5,5,5,5,6,6,6,6,6,6,6,6,6,6,6,6,6,7,7,7,7,
        7,7,7,7,7,8,8,8,8,9,9,8,9,9,9,9,7
    };
    static const uint8_t plen1[49] = {
        3,2,4,4,5,4,6,5,5,6,4,6,5,7,6,9,10,10,8,10,5,10,10,8,6,10,6,10,
        10,10,10,8,5,10,8,10,6,10,7,10,10,8,10,7,8,10,8,10,7
    };
    static const uint8_t plen2[49] = {
        5,4,6,5,7,4,6,7,6,5,4,4,6,6,6,9,5,5,5,5,6,7,9,6,7,6,4,5,4,7,6,6,
        7,6,7,6,7,9,10,5,8,6,10,10,6,10,10,10,5
    };
    static const uint8_t slen[11] = { 6,6,5,4,3,3,3,3,3,3,3 };
    for (int i = 0; i < 48; i++) a6_pair_ab[i] = (uint8_t)(pairs[i][0] | (pairs[i][1] << 4));
    for (int i = 0; i < 49; i++) {
        a6_pair_len_v[0][i] = plen0[i];
        a6_pair_len_v[1][i] = plen1[i];
        a6_pair_len_v[2][i] = plen2[i];
    }
    for (int i = 0; i < 121; i++) a6_pair_idx[i] = 48;
    for (int i = 0; i < 48; i++) a6_pair_idx[pairs[i][0] * 11 + pairs[i][1]] = (uint8_t)i;
    for (int v = 0; v < 3; v++) {
        a6_codes(a6_pair_len_v[v], 49, a6_pair_code_v[v]);
        a6_dec_table(a6_pair_dec_v[v], a6_pair_len_v[v], 49);
    }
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
typedef struct { const uint8_t *p, *end; uint64_t bits; uint32_t consumed; int bad; } A6BRH;
static __attribute__((noinline)) void a6_brh_reload_slow(A6BRH *r) {
    uint32_t nb = r->consumed >> 3;
    r->p += nb;
    r->consumed &= 7;
    if (r->p >= r->end) { r->bits = 0; r->bad = 1; return; }
    size_t n = (size_t)(r->end - r->p);
    uint64_t v = 0;
    if (n >= 8) v = __builtin_bswap64(a6_ld64(r->p));
    else for (size_t i = 0; i < n; i++) v |= (uint64_t)r->p[i] << (56 - 8 * i);
    r->bits = v << r->consumed;
}
static inline void a6_brh_reload(A6BRH *r) {
    uint32_t nb = r->consumed >> 3;
    const uint8_t *np = r->p + nb;
    if (__builtin_expect(np <= r->end && (size_t)(r->end - np) >= 8, 1)) {
        r->p = np;
        r->consumed &= 7;
        r->bits = __builtin_bswap64(a6_ld64(np)) << r->consumed;
    } else a6_brh_reload_slow(r);
}
static inline void a6_brh_init(A6BRH *r, const uint8_t *p, const uint8_t *end) {
    r->p = p; r->end = end; r->consumed = 0; r->bad = 0;
    if (p <= end && (size_t)(end - p) >= 8) r->bits = __builtin_bswap64(a6_ld64(p));
    else {
        uint64_t v = 0;
        size_t n = (p < end) ? (size_t)(end - p) : 0;
        for (size_t i = 0; i < n; i++) v |= (uint64_t)p[i] << (56 - 8 * i);
        r->bits = v;
    }
}
static inline uint32_t a6_brh_get(A6BRH *r, int nb) {
    if (!nb) return 0;
    if (r->consumed > 54) a6_brh_reload(r);
    uint32_t v = (uint32_t)(r->bits >> (64 - nb));
    r->bits <<= nb;
    r->consumed += (uint32_t)nb;
    return v;
}
static inline void a6_brh_align(A6BRH *r) {
    uint32_t rem = r->consumed & 7;
    if (rem) r->consumed += 8 - rem;
}
static inline uint32_t a6_dec_sym(A6BRH *r, const uint16_t *dec) {
    if (r->consumed > 54) a6_brh_reload(r);
    uint16_t e = dec[r->bits >> 54];
    uint32_t len = e & 15;
    if (!len) { r->bad = 1; return 0xFFFFu; }
    r->bits <<= len;
    r->consumed += len;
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
/* start is a multiple of n and n is a power of two, so every fill is
 * naturally aligned for its width. */
static inline void a6_fill_u16(uint16_t *tab, uint32_t start, uint32_t n, uint16_t e) {
    if (n == 1) { tab[start] = e; return; }
    if (n == 2) { uint32_t v = (uint32_t)e | ((uint32_t)e << 16); memcpy(tab + start, &v, 4); return; }
    if (n == 4) { uint64_t v = (uint64_t)e * 0x0001000100010001ull; memcpy(tab + start, &v, 8); return; }
    a6_v8u16 v = { e, e, e, e, e, e, e, e };
    if (n == 8) { memcpy(tab + start, &v, 16); return; }
    uint32_t i = 0;
    do {
        memcpy(tab + start + i, &v, 16);
        memcpy(tab + start + i + 8, &v, 16);
        i += 16;
    } while (i < n);
}
static inline void a6_fill_u32(uint32_t *tab, uint32_t start, uint32_t n, uint32_t e) {
    if (n == 1) { tab[start] = e; return; }
    if (n == 2) { uint64_t v = (uint64_t)e | ((uint64_t)e << 32); memcpy(tab + start, &v, 8); return; }
    a6_v4u32 v = { e, e, e, e };
    if (n == 4) { memcpy(tab + start, &v, 16); return; }
    if (n == 8) {
        memcpy(tab + start, &v, 16);
        memcpy(tab + start + 4, &v, 16);
        return;
    }
    uint32_t i = 0;
    do {
        memcpy(tab + start + i, &v, 16);
        memcpy(tab + start + i + 4, &v, 16);
        memcpy(tab + start + i + 8, &v, 16);
        memcpy(tab + start + i + 12, &v, 16);
        i += 16;
    } while (i < n);
}
/* Builds all nctx literal tables in one pass over the symbol bitmap.
 * The canonical-code accumulator doubles as the Kraft check: a complete
 * code ends at 2 << maxb (used >= 2); a single symbol is valid only at
 * length 1; an empty table (totlit == 0) is allowed.  Symbols are
 * counting-sorted by code length so each length's fill width is fixed
 * and the common lengths (10..7) use direct 2/4/8/16-byte stores. */
static __attribute__((noinline)) int a6_lit_tabs_init(uint16_t *tabs, int nctx, const uint8_t len[4][256],
                            const uint8_t *bm, const uint8_t *ctxmap) {
    static const uint8_t zero_map[256];
    uint8_t syms[256];
    int ns = 0;
    for (int w = 0; w < 4; w++) {
        uint64_t word;
        memcpy(&word, bm + w * 8, 8);
        while (word) {
            int s = w * 64 + __builtin_ctzll(word);
            word &= word - 1;
            syms[ns++] = (uint8_t)s;
        }
    }
    const uint8_t *cm = ctxmap ? ctxmap : zero_map;
    for (int c = 0; c < nctx; c++) {
        uint16_t *tab = tabs + (size_t)c * A6_LIT_TAB;
        const uint8_t *lens = len[c];
        uint32_t count[16] = {0}, next[16];
        for (int i = 0; i < ns; i++) count[lens[syms[i]]]++;
        int used = ns - (int)count[0];
        if (used < 2) a6_fill_u16(tab, 0, A6_LIT_TAB, (uint16_t)(0xF000u));
        uint32_t code = 0;
        for (int b = 1; b <= 10; b++) { next[b] = code; code = (code + count[b]) << 1; }
        if (used && code != (used == 1 ? (1u << 10) : (2u << 10))) return -1;
        uint32_t pos[12], cur[12];
        pos[0] = 0;
        for (int l = 0; l <= 10; l++) pos[l + 1] = pos[l] + count[l];
        for (int l = 0; l <= 10; l++) cur[l] = pos[l];
        uint8_t sorted[256];
        for (int i = 0; i < ns; i++) {
            uint8_t l = lens[syms[i]];
            sorted[cur[l]++] = syms[i];
        }
        for (int l = 1; l <= 10; l++) {
            int cnt = count[l];
            if (!cnt) continue;
            uint32_t cc = next[l];
            const uint8_t *bs = sorted + pos[l];
            uint32_t lbase = (uint32_t)l << 12;
            if (l == 10) {
                for (int i = 0; i < cnt; i++) {
                    uint32_t s = bs[i];
                    tab[cc++] = (uint16_t)(lbase | (cm[s] << 10) | s);
                }
            } else if (l == 9) {
                for (int i = 0; i < cnt; i++) {
                    uint32_t s = bs[i];
                    uint32_t e = lbase | (cm[s] << 10) | s;
                    uint32_t v = e | (e << 16);
                    memcpy(tab + (cc++ << 1), &v, 4);
                }
            } else if (l == 8) {
                for (int i = 0; i < cnt; i++) {
                    uint32_t s = bs[i];
                    uint32_t e = lbase | (cm[s] << 10) | s;
                    uint64_t v = (uint64_t)e * 0x0001000100010001ull;
                    memcpy(tab + (cc++ << 2), &v, 8);
                }
            } else if (l == 7) {
                for (int i = 0; i < cnt; i++) {
                    uint32_t s = bs[i];
                    uint32_t e = lbase | (cm[s] << 10) | s;
                    a6_v8u16 v = { e, e, e, e, e, e, e, e };
                    memcpy(tab + (cc++ << 3), &v, 16);
                }
            } else {
                uint32_t n = 1u << (A6_LIT_BITS - l);
                for (int i = 0; i < cnt; i++) {
                    uint32_t s = bs[i];
                    uint32_t e = lbase | (cm[s] << 10) | s;
                    a6_fill_u16(tab, cc++ << (A6_LIT_BITS - l), n, (uint16_t)e);
                }
            }
        }
    }
    return 0;
}
static int a6_seq_tab_init(uint32_t *tab, const uint8_t *len, const uint8_t *syms, int nsyms,
                           const uint32_t *base, const uint8_t *eb, int single, int adj) {
    if (single >= 0) {
        uint32_t b = base[single];
        if (b >= (1u << 23)) return -1;
        if (adj) b = (b >= 2) ? b - 2 : (0x7FFFFEu + b);
        uint32_t e = (b << 9) | ((uint32_t)eb[single] << 4);
        a6_fill_u32(tab, 0, A6_SEQ_TAB, e);
        return 0;
    }
    uint16_t count[16] = {0}, next[16];
    for (int i = 0; i < nsyms; i++) {
        int s = syms[i];
        if (base[s] >= (1u << 23)) return -1;
        count[len[s]]++;
    }
    if (nsyms < 2) return -1;
    uint32_t code = 0;
    for (int b = 1; b <= 10; b++) { next[b] = (uint16_t)code; code = (code + count[b]) << 1; }
    if (code != (2u << 10)) return -1;
    for (int i = 0; i < nsyms; i++) {
        int s = syms[i];
        uint32_t l = len[s];
        uint16_t c = next[l]++;
        uint32_t start = (uint32_t)c << (A6_SEQ_BITS - l);
        uint32_t n = 1u << (A6_SEQ_BITS - l);
        uint32_t b = base[s];
        if (adj) b = (b >= 2) ? b - 2 : (0x7FFFFEu + b);
        uint32_t e = (b << 9) | ((uint32_t)eb[s] << 4) | l;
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
static __attribute__((noinline)) int a6_lit_decode1(const uint8_t *lit, size_t litLen, uint8_t *out, size_t totlit, const uint16_t *ltab) {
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
        uint64_t bits1 = b1.bits, bits2 = b2.bits;
        uint32_t c1 = b1.consumed, c2 = b2.consumed;
        uint16_t e1, e2v;
        e1 = ltab[bits1 >> 54]; o1[0] = (uint8_t)e1; bits1 <<= (e1 >> 12); c1 += (e1 >> 12);
        e2v = ltab[bits2 >> 54]; o2[0] = (uint8_t)e2v; bits2 <<= (e2v >> 12); c2 += (e2v >> 12);
        e1 = ltab[bits1 >> 54]; o1[1] = (uint8_t)e1; bits1 <<= (e1 >> 12); c1 += (e1 >> 12);
        e2v = ltab[bits2 >> 54]; o2[1] = (uint8_t)e2v; bits2 <<= (e2v >> 12); c2 += (e2v >> 12);
        e1 = ltab[bits1 >> 54]; o1[2] = (uint8_t)e1; bits1 <<= (e1 >> 12); c1 += (e1 >> 12);
        e2v = ltab[bits2 >> 54]; o2[2] = (uint8_t)e2v; bits2 <<= (e2v >> 12); c2 += (e2v >> 12);
        e1 = ltab[bits1 >> 54]; o1[3] = (uint8_t)e1; bits1 <<= (e1 >> 12); c1 += (e1 >> 12);
        e2v = ltab[bits2 >> 54]; o2[3] = (uint8_t)e2v; bits2 <<= (e2v >> 12); c2 += (e2v >> 12);
        o1 += 4; o2 += 4;
        b1.bits = bits1; b1.consumed = c1; b2.bits = bits2; b2.consumed = c2;
        if (__builtin_expect((c1 > 64) | (c2 > 64), 0)) return -1;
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
static __attribute__((noinline)) int a6_lit_decode_ctx(const uint8_t *lit, size_t litLen, uint8_t *out, size_t totlit,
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
        uint64_t bits1 = b1.bits, bits2 = b2.bits;
        uint32_t c1 = b1.consumed, c2 = b2.consumed;
        uint16_t e1, e2v;
        e1 = ltab[p1 + (bits1 >> 54)]; o1[0] = (uint8_t)e1; bits1 <<= (e1 >> 12); c1 += (e1 >> 12); p1 = e1 & 0xC00;
        e2v = ltab[p2 + (bits2 >> 54)]; o2[0] = (uint8_t)e2v; bits2 <<= (e2v >> 12); c2 += (e2v >> 12); p2 = e2v & 0xC00;
        e1 = ltab[p1 + (bits1 >> 54)]; o1[1] = (uint8_t)e1; bits1 <<= (e1 >> 12); c1 += (e1 >> 12); p1 = e1 & 0xC00;
        e2v = ltab[p2 + (bits2 >> 54)]; o2[1] = (uint8_t)e2v; bits2 <<= (e2v >> 12); c2 += (e2v >> 12); p2 = e2v & 0xC00;
        e1 = ltab[p1 + (bits1 >> 54)]; o1[2] = (uint8_t)e1; bits1 <<= (e1 >> 12); c1 += (e1 >> 12); p1 = e1 & 0xC00;
        e2v = ltab[p2 + (bits2 >> 54)]; o2[2] = (uint8_t)e2v; bits2 <<= (e2v >> 12); c2 += (e2v >> 12); p2 = e2v & 0xC00;
        e1 = ltab[p1 + (bits1 >> 54)]; o1[3] = (uint8_t)e1; bits1 <<= (e1 >> 12); c1 += (e1 >> 12); p1 = e1 & 0xC00;
        e2v = ltab[p2 + (bits2 >> 54)]; o2[3] = (uint8_t)e2v; bits2 <<= (e2v >> 12); c2 += (e2v >> 12); p2 = e2v & 0xC00;
        o1 += 4; o2 += 4;
        b1.bits = bits1; b1.consumed = c1; b2.bits = bits2; b2.consumed = c2;
        if (__builtin_expect((c1 > 64) | (c2 > 64), 0)) return -1;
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
static inline void a6_seq_reload(const uint8_t **pp, uint64_t *bits, uint32_t *consumed, const uint8_t *pmin) {
    uint32_t nb = *consumed >> 3;
    const uint8_t *p = *pp - nb;
    if (p < pmin) p = pmin;
    *pp = p;
    *consumed &= 7u;
    *bits = a6_ld64(p) << *consumed;
}
static inline uint32_t a6_seq_read(uint64_t *bits, uint32_t *consumed, uint32_t nb) {
    uint32_t v = (uint32_t)((*bits >> 1) >> (63 - nb));
    *bits <<= nb;
    *consumed += nb;
    return v;
}
static __attribute__((noinline)) size_t a6_decode_seq(const uint8_t *seqP, size_t seqLen, uint8_t *dst, size_t rawLen,
                            size_t totlit, size_t seqCount, const uint8_t *lit,
                            const uint32_t *lltab, const uint32_t *mltab, const uint32_t *oftab) {
    if (rawLen > 0x7FFFFFFFu || totlit > 0x7FFFFFFFu || seqCount > 0x7FFFFFFFu) { g_a6_error = "too large"; return 0; }
    uint8_t last = seqLen ? seqP[seqLen - 1] : 0;
    if (!last) { g_a6_error = "bad seq stream"; return 0; }
    uint32_t hb = 31 - __builtin_clz((unsigned)last);
    uint32_t consumed = 8u - hb;
    const uint8_t *ptr = seqP + seqLen - 8;
    const uint8_t *pmin = seqP - 9;
    uint64_t bits = a6_ld64(ptr) << consumed;
    uint64_t r0 = 1, r1 = 2;
    uint8_t *op = dst;
    const uint8_t *lp = lit;
    uint8_t *out_end = dst + (rawLen >= 32 ? rawLen - 32 : 0);
    const uint8_t *lit_end = lit + totlit;
    uint32_t rawLen32 = (uint32_t)rawLen, totlit32 = (uint32_t)totlit;
    uint32_t nseq = (uint32_t)seqCount;
    while (nseq--) {
        uint32_t e, len, llb, mlb, ofb;
        uint64_t llbase, mlbase, ofbase;
        e = lltab[bits >> 54]; len = e & 15; llbase = e >> 9; llb = (e >> 4) & 31;
        bits <<= len; consumed += len;
        e = mltab[bits >> 54]; len = e & 15; mlbase = e >> 9; mlb = (e >> 4) & 31;
        bits <<= len; consumed += len;
        e = oftab[bits >> 54]; len = e & 15; ofbase = e >> 9; ofb = (e >> 4) & 31;
        bits <<= len; consumed += len;
        uint32_t tot = llb + mlb + ofb;
        uint64_t ll, ml, off;
        if (__builtin_expect(consumed + tot < 64, 1)) {
            uint64_t x = (bits >> 1) >> (63 - tot);
            bits <<= tot; consumed += tot;
            uint64_t ofx = x & ~((~0ull) << ofb);
            x >>= ofb;
            uint64_t mlx = x & ~((~0ull) << mlb);
            x >>= mlb;
            ll = llbase + x;
            ml = mlbase + mlx;
            if (ofbase >= 0x7FFFFEu) {
                if (ofbase == 0x7FFFFEu) off = r0;
                else { off = r1; r1 = r0; r0 = off; }
            } else {
                off = ofbase + ofx;
                r1 = r0; r0 = off;
            }
        } else {
            if (consumed > 64) { g_a6_error = "seq overrun"; return 0; }
            if (consumed + llb > 64) a6_seq_reload(&ptr, &bits, &consumed, pmin);
            ll = llbase + a6_seq_read(&bits, &consumed, llb);
            if (consumed + mlb > 64) a6_seq_reload(&ptr, &bits, &consumed, pmin);
            ml = mlbase + a6_seq_read(&bits, &consumed, mlb);
            if (consumed + ofb > 64) a6_seq_reload(&ptr, &bits, &consumed, pmin);
            uint32_t ofx = a6_seq_read(&bits, &consumed, ofb);
            if (ofbase >= 0x7FFFFEu) {
                if (ofbase == 0x7FFFFEu) off = r0;
                else { off = r1; r1 = r0; r0 = off; }
            } else {
                off = ofbase + ofx;
                r1 = r0; r0 = off;
            }
            if (consumed > 64) { g_a6_error = "seq overrun"; return 0; }
        }
        a6_seq_reload(&ptr, &bits, &consumed, pmin);
        uint8_t *dp = op + ll;
        const uint8_t *sp = dp - off;
        uint8_t *dp2 = dp + ml;
        const uint8_t *lp2 = lp + ll;
        uintptr_t bad = ((uintptr_t)sp - (uintptr_t)dst) |
                        ((uintptr_t)out_end - (uintptr_t)dp2) |
                        ((uintptr_t)lit_end - (uintptr_t)lp2);
        if (__builtin_expect((intptr_t)bad < 0, 0)) goto slow;
        a6_copy16(op, lp);
        if (ll > 16) a6_wildcopy16(op + 16, lp + 16, ll - 16);
        a6_copy_match(dp, sp, ml, off);
        op = dp2;
        lp = lp2;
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
    if (ptr < seqP - 8) { g_a6_error = "seq overrun"; return 0; }
    if (op > dst + rawLen32 || lp > lit_end) { g_a6_error = "bad tail"; return 0; }
    size_t rem = (size_t)(dst + rawLen32 - op);
    if ((size_t)(lp - lit) + rem != totlit) { g_a6_error = "bad tail"; return 0; }
    if (rem) memcpy(op, lp, rem);
    return rawLen;
}

/* ---- header parse helpers ---- */
static int a6_get_lens(A6BRH *br, uint8_t *lens, int nsym, int *single, uint8_t *syms, int *nsyms) {
    memset(lens, 0, (size_t)nsym);
    *single = -1;
    int cnt = 0;
    int mode = (int)a6_brh_get(br, 8);
    if (br->bad) return -1;
    if (mode == 0) {
        for (int i = 0; i < nsym; i++) {
            uint32_t l = a6_dec_sym(br, a6_single_dec);
            if (l > 10) return -1;
            lens[i] = (uint8_t)l;
            if (l) syms[cnt++] = (uint8_t)i;
        }
    } else if (mode == 1) {
        int bmbytes = (nsym + 7) / 8;
        uint8_t bm[16];
        memset(bm, 0, sizeof bm);
        for (int i = 0; i < bmbytes; i++) bm[i] = (uint8_t)a6_brh_get(br, 8);
        for (int w = 0; w < (bmbytes + 7) / 8; w++) {
            uint64_t word;
            memcpy(&word, bm + w * 8, 8);
            while (word) {
                int i = w * 64 + __builtin_ctzll(word);
                word &= word - 1;
                if (i >= nsym) break;
                uint32_t l = a6_dec_sym(br, a6_single_dec);
                if (l < 1 || l > 10) return -1;
                lens[i] = (uint8_t)l;
                syms[cnt++] = (uint8_t)i;
            }
        }
    } else if (mode == 2) {
        int n = (int)a6_brh_get(br, 8);
        if (n < 1 || n > nsym) return -1;
        int prev = -1;
        for (int j = 0; j < n; j++) {
            int d = (int)a6_brh_get(br, 8);
            int s = prev + 1 + d;
            if (s >= nsym) return -1;
            uint32_t l = a6_dec_sym(br, a6_single_dec);
            if (l < 1 || l > 10) return -1;
            lens[s] = (uint8_t)l;
            syms[cnt++] = (uint8_t)s;
            prev = s;
        }
    } else if (mode == 3) {
        int s = (int)a6_brh_get(br, 8);
        if (s >= nsym) return -1;
        *single = s;
        syms[0] = (uint8_t)s;
        cnt = 1;
    } else return -1;
    if (br->bad) return -1;
    *nsyms = cnt;
    return 0;
}

size_t aurora6_totlit(const uint8_t *src, size_t n) {
    if (!src || n < 4) return 0;
    uint8_t flags = src[0];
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
    int ext = (flags >> 7) & 1;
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
    int bm_mode = high_bm ? 1 : 0;
    int pair_var = 0;
    if (ext) {
        if (p >= end) { g_a6_error = "bad header"; return 0; }
        uint8_t lf = *p++;
        if (lf & 0xF0) { g_a6_error = "bad flags"; return 0; }
        bm_mode = lf & 3;
        pair_var = (lf >> 2) & 3;
        if (bm_mode == 3 || pair_var == 3) { g_a6_error = "bad flags"; return 0; }
    }
    uint8_t bm[32];
    memset(bm, 0, sizeof bm);
    if (bm_mode == 2) {
        memset(bm, 0xFF, sizeof bm);
    } else {
        size_t bmlen = bm_mode ? 32 : 16;
        if ((size_t)(end - p) < bmlen) { g_a6_error = "bad header"; return 0; }
        memcpy(bm, p, bmlen);
        p += bmlen;
    }
    A6BRH br;
    a6_brh_init(&br, p, end);
    const uint16_t *pdec = a6_pair_dec_v[pair_var];
    uint8_t litlen[4][256];
    memset(litlen, 0, sizeof litlen);
    if (nctx == 1) {
        for (int w = 0; w < 4; w++) {
            uint64_t word;
            memcpy(&word, bm + w * 8, 8);
            while (word) {
                int s = w * 64 + __builtin_ctzll(word);
                word &= word - 1;
                uint32_t sym = a6_dec_sym(&br, a6_single_dec);
                if (sym > 10) { g_a6_error = "bad lit len"; return 0; }
                litlen[0][s] = (uint8_t)sym;
            }
        }
    } else if (nctx == 2) {
        for (int w = 0; w < 4; w++) {
            uint64_t word;
            memcpy(&word, bm + w * 8, 8);
            while (word) {
                int s = w * 64 + __builtin_ctzll(word);
                word &= word - 1;
                uint32_t sym = a6_dec_sym(&br, pdec);
                uint32_t a, b;
                if (sym < 48) { uint32_t ab = a6_pair_ab[sym]; a = ab & 15; b = ab >> 4; }
                else if (sym == 48) {
                    uint32_t v = a6_brh_get(&br, 8); a = v & 15; b = v >> 4;
                    if (a > 10 || b > 10) { g_a6_error = "bad lit len"; return 0; }
                } else { g_a6_error = "bad pair"; return 0; }
                litlen[0][s] = (uint8_t)a;
                litlen[1][s] = (uint8_t)b;
            }
        }
    } else {
        for (int w = 0; w < 4; w++) {
            uint64_t word;
            memcpy(&word, bm + w * 8, 8);
            while (word) {
                int s = w * 64 + __builtin_ctzll(word);
                word &= word - 1;
                for (int k = 0; k < 4; k += 2) {
                    uint32_t sym = a6_dec_sym(&br, pdec);
                    uint32_t a, b;
                    if (sym < 48) { uint32_t ab = a6_pair_ab[sym]; a = ab & 15; b = ab >> 4; }
                    else if (sym == 48) {
                        uint32_t v = a6_brh_get(&br, 8); a = v & 15; b = v >> 4;
                        if (a > 10 || b > 10) { g_a6_error = "bad lit len"; return 0; }
                    } else { g_a6_error = "bad pair"; return 0; }
                    litlen[k][s] = (uint8_t)a;
                    litlen[k + 1][s] = (uint8_t)b;
                }
            }
        }
    }
    uint8_t lllen[64], mllen[64], oflen[96];
    uint8_t llsym[64], mlsym[64], ofsym[96];
    int singleLL = -1, singleML = -1, singleOF = -1;
    int nLL = 0, nML = 0, nOF = 0;
    if (a6_get_lens(&br, lllen, A6_NLL, &singleLL, llsym, &nLL) ||
        a6_get_lens(&br, mllen, A6_NML, &singleML, mlsym, &nML) ||
        a6_get_lens(&br, oflen, A6_NOF, &singleOF, ofsym, &nOF)) { g_a6_error = "bad seq lens"; return 0; }
    a6_brh_align(&br);
    if (br.bad) { g_a6_error = "bad header bits"; return 0; }
    const uint8_t *hdr_end = br.p + (br.consumed >> 3);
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
    if (a6_lit_tabs_init(littab, nctx, litlen, bm, nctx > 1 ? ctxmap : NULL)) {
        if (owned) free(mem);
        g_a6_error = "bad lit kraft";
        return 0;
    }
    const uint32_t *llb = (seq_map == 1 || seq_map == 3) ? a6_ll_base_2s : a6_ll_base;
    const uint8_t *lle = (seq_map == 1 || seq_map == 3) ? a6_ll_eb_2s : a6_ll_eb;
    const uint32_t *mlb = (seq_map == 1 || seq_map == 3) ? a6_ml_base_a3 : a6_ml_base;
    const uint8_t *mle = (seq_map == 1 || seq_map == 3) ? a6_ml_eb_a3 : a6_ml_eb;
    const uint32_t *ofb = (seq_map >= 2) ? a6_of_base_e32 : a6_of_base_a3;
    const uint8_t *ofe = (seq_map >= 2) ? a6_of_eb_e32 : a6_of_eb_a3;
    if ((seqCount && singleML == 0) || mllen[0] ||
        a6_seq_tab_init(lltab, lllen, llsym, nLL, llb, lle, singleLL, 0) ||
        a6_seq_tab_init(mltab, mllen, mlsym, nML, mlb, mle, singleML, 0) ||
        a6_seq_tab_init(oftab, oflen, ofsym, nOF, ofb, ofe, singleOF, 1)) {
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
    uint32_t key = (uint32_t)src[pos] | ((uint32_t)src[pos + 1] << 8) | ((uint32_t)src[pos + 2] << 16);
    while (cand != A6_NIL && depth--) {
        uint32_t v;
        memcpy(&v, src + cand, 4);
        if ((v & 0xFFFFFFu) == key) {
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
    uint32_t rep[A6_NREP];
    uint32_t dist;
    uint16_t len;
    uint16_t runlen;
    uint8_t type;
    uint8_t ridx;
} A6DpMeta;
typedef struct {
    uint32_t lit[2][256];
    uint32_t ml[A6_MAXLEN + 1];
    uint32_t mlcand[A6_NLCANDS];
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
                            const A6MC *mc, const A6MC *m3, uint32_t maxlen,
                            uint32_t *dpcost, A6DpMeta *dpmeta, uint32_t *rmeta, uint32_t *rdist) {
    uint32_t initn = n + 1 < A6_RING ? n + 1 : A6_RING;
    for (uint32_t i = 0; i < initn; i++) dpcost[i] = A6_INF;
    dpcost[0] = pr->ll[0];
    dpmeta[0].rep[0] = 1; dpmeta[0].rep[1] = 2;
    dpmeta[0].len = 0; dpmeta[0].type = 0; dpmeta[0].runlen = 0;
    typedef struct { uint32_t d, pos, len; } A6RepCache;
    A6RepCache rcache[32];
    for (int i = 0; i < 32; i++) { rcache[i].d = 0; rcache[i].pos = 0xFFFFFFFFu; rcache[i].len = 0; }
    const uint16_t *lcands = a6_lcands;
    for (uint32_t q = 0; q < n; q++) {
        uint32_t qi = q & A6_RING_MASK;
        uint32_t cost = dpcost[qi];
        A6DpMeta *cq = &dpmeta[qi];
        if (q) { rmeta[q] = (uint32_t)cq->len | ((uint32_t)cq->type << 16) | ((uint32_t)cq->ridx << 18); rdist[q] = cq->dist; }
        if (cost == A6_INF) continue;
        uint32_t reps[A6_NREP];
        for (int r = 0; r < A6_NREP; r++) reps[r] = cq->rep[r];
        uint32_t runlen = cq->runlen;
        {
            uint32_t nrl = runlen + 1;
            if (nrl > 65535) nrl = 65535;
            uint32_t lctx = q ? (a6_is_lower(src[q - 1]) ? 1u : 0u) : 0u;
            uint32_t nc = cost + pr->lit[lctx][src[q]] + pr->ll[nrl] - pr->ll[runlen];
            uint32_t ti = (q + 1) & A6_RING_MASK;
            if (nc < dpcost[ti]) {
                dpcost[ti] = nc;
                A6DpMeta *t = &dpmeta[ti];
                t->len = 1; t->dist = 0; t->type = 0; t->ridx = 0; t->runlen = (uint16_t)nrl;
                for (int r = 0; r < A6_NREP; r++) t->rep[r] = reps[r];
            }
        }
        uint32_t rlim = n - q; if (rlim > maxlen) rlim = maxlen;
        for (int r = 0; r < A6_NREP; r++) {
            uint32_t d = reps[r];
            if (d == 0 || d > q) continue;
            A6RepCache *ce = &rcache[(d ^ (d >> 5)) & 31u];
            uint32_t hit = (ce->len >= 2 && ce->d == d && ce->pos == q - 1);
            uint32_t l0 = hit ? ce->len - 1 : 0;
            if (l0 > rlim) l0 = rlim;
            uint32_t l = a6_match_len(src + q - d, src + q, l0, rlim);
            ce->d = d; ce->pos = q; ce->len = l;
            if (l < 3) continue;
            uint32_t nr[A6_NREP];
            { uint32_t tmp = reps[r]; for (int z = r; z > 0; z--) nr[z] = reps[z - 1]; nr[0] = tmp; for (int z = r + 1; z < A6_NREP; z++) nr[z] = reps[z]; }
            uint32_t cands[3] = { l, l > 3 ? l - 1 : 0, l > 4 ? l - 2 : 0 };
            for (int j = 0; j < 3; j++) {
                uint32_t L = cands[j];
                if (L < 3 || L > maxlen) continue;
                uint32_t nc = cost + pr->ll[0] + pr->rep[r] + pr->ml[L] + pr->token_pen;
                uint32_t ti = (q + L) & A6_RING_MASK;
                if (nc < dpcost[ti]) {
                    dpcost[ti] = nc;
                    A6DpMeta *t = &dpmeta[ti];
                    t->len = (uint16_t)L; t->dist = d; t->type = 2; t->ridx = (uint8_t)r; t->runlen = 0;
                    for (int z = 0; z < A6_NREP; z++) t->rep[z] = nr[z];
                }
            }
        }
        if (mc) {
            int np = mc[q].np;
            uint32_t clens[8], ccost[8], cdists[8];
            uint32_t nmax = 0;
            for (int i = 0; i < np; i++) {
                uint32_t d = mc[q].dist[i];
                uint32_t eb; int code = a6_of_rep2_code(d, &eb);
                clens[i] = mc[q].len[i];
                cdists[i] = d;
                ccost[i] = pr->of[code] + (eb << 4);
                if (clens[i] > nmax) nmax = clens[i];
            }
            uint32_t base = cost + pr->ll[0] + pr->token_pen;
            int ci = (int)a6_lcand_ci[nmax] - 1;
            int ord[8];
            for (int i = 0; i < np; i++) ord[i] = i;
            for (int i = 1; i < np; i++) {
                int v = ord[i], j = i - 1;
                while (j >= 0 && clens[ord[j]] < clens[v]) { ord[j + 1] = ord[j]; j--; }
                ord[j + 1] = v;
            }
            int p = 0, bi = -1;
            uint32_t bestc = A6_INF, bd = 0;
            for (; ci >= 0 && p < np; ci--) {
                uint32_t L = lcands[ci];
                while (p < np && clens[ord[p]] >= L) {
                    int i = ord[p++];
                    if (bi < 0 || ccost[i] < bestc || (ccost[i] == bestc && i < bi)) { bestc = ccost[i]; bi = i; bd = cdists[i]; }
                }
                uint32_t nc = base + bestc + pr->mlcand[ci];
                uint32_t ti = (q + L) & A6_RING_MASK;
                if (nc < dpcost[ti]) {
                    dpcost[ti] = nc;
                    A6DpMeta *t = &dpmeta[ti];
                    t->len = (uint16_t)L; t->dist = bd; t->type = 1; t->ridx = 0; t->runlen = 0;
                    t->rep[0] = bd; t->rep[1] = reps[0];
                }
            }
            for (; ci >= 0; ci--) {
                uint32_t L = lcands[ci];
                uint32_t nc = base + bestc + pr->mlcand[ci];
                uint32_t ti = (q + L) & A6_RING_MASK;
                if (nc < dpcost[ti]) {
                    dpcost[ti] = nc;
                    A6DpMeta *t = &dpmeta[ti];
                    t->len = (uint16_t)L; t->dist = bd; t->type = 1; t->ridx = 0; t->runlen = 0;
                    t->rep[0] = bd; t->rep[1] = reps[0];
                }
            }
            for (int i = 0; i < np; i++) {
                uint32_t L = clens[i], d = cdists[i];
                if (L < 4 || L > maxlen) continue;
                uint32_t nc = base + ccost[i] + pr->ml[L];
                uint32_t ti = (q + L) & A6_RING_MASK;
                if (nc < dpcost[ti]) {
                    dpcost[ti] = nc;
                    A6DpMeta *t = &dpmeta[ti];
                    t->len = (uint16_t)L; t->dist = d; t->type = 1; t->ridx = 0; t->runlen = 0;
                    t->rep[0] = d; t->rep[1] = reps[0];
                }
            }
        }
        if (m3 && m3[q].np) {
            uint32_t L = m3[q].len[0], d = m3[q].dist[0];
            if (L >= 3 && L <= maxlen && d > 0 && d <= q) {
                uint32_t eb; int code = a6_of_rep2_code(d, &eb);
                uint32_t nr[A6_NREP] = { d, reps[0] };
                uint32_t nc = cost + pr->ll[0] + pr->of[code] + (eb << 4) + pr->ml[L] + pr->token_pen;
                uint32_t ti = (q + L) & A6_RING_MASK;
                if (nc < dpcost[ti]) {
                    dpcost[ti] = nc;
                    A6DpMeta *t = &dpmeta[ti];
                    t->len = (uint16_t)L; t->dist = d; t->type = 1; t->ridx = 0; t->runlen = 0;
                    for (int z = 0; z < A6_NREP; z++) t->rep[z] = nr[z];
                }
                if (L > 3) {
                    uint32_t nc3 = cost + pr->ll[0] + pr->of[code] + (eb << 4) + pr->ml[3] + pr->token_pen;
                    uint32_t t3i = (q + 3) & A6_RING_MASK;
                    if (nc3 < dpcost[t3i]) {
                        dpcost[t3i] = nc3;
                        A6DpMeta *t3 = &dpmeta[t3i];
                        t3->len = 3; t3->dist = d; t3->type = 1; t3->ridx = 0; t3->runlen = 0;
                        for (int z = 0; z < A6_NREP; z++) t3->rep[z] = nr[z];
                    }
                }
            }
        }
        dpcost[qi] = A6_INF;
    }
    { uint32_t ni = n & A6_RING_MASK; A6DpMeta *t2 = &dpmeta[ni]; rmeta[n] = (uint32_t)t2->len | ((uint32_t)t2->type << 16) | ((uint32_t)t2->ridx << 18); rdist[n] = t2->dist; }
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
    for (int s = 1; s < A6_NML; s++) {
        uint32_t price = a6_freq_price(mlf[s], ml_tot, 0) + ((uint32_t)a6_ml_eb[s] << 4);
        uint32_t lo = s == 1 ? 0u : a6_ml_base[s];
        uint32_t hi = (s + 1 < A6_NML) ? a6_ml_base[s + 1] : (A6_MAXLEN + 1);
        if (lo > A6_MAXLEN) break;
        if (hi > A6_MAXLEN + 1) hi = A6_MAXLEN + 1;
        for (uint32_t L = lo; L < hi; L++) pr->ml[L] = price;
    }
    for (int ci = 0; ci < A6_NLCANDS; ci++) pr->mlcand[ci] = pr->ml[a6_lcands[ci]];
    for (int c = 0; c < 64; c++) pr->of[c] = a6_freq_price(off[c], of_tot, 0);
    for (int r = 0; r < A6_NREP; r++) pr->rep[r] = a6_freq_price(off[r], of_tot, 0);
    for (int s = 0; s < 18; s++) {
        uint32_t eb = s < 15 ? 0u : (s == 15 ? 8u : (s == 16 ? 16u : 24u));
        uint32_t price = a6_freq_price(llf[s], ll_tot, 0) + (eb << 4);
        uint32_t lo = s < 15 ? (uint32_t)s : (s == 15 ? 15u : (s == 16 ? 271u : 65807u));
        uint32_t hi = s < 15 ? (uint32_t)s + 1 : (s == 15 ? 271u : (s == 16 ? 65807u : 65536u));
        if (hi > 65536u) hi = 65536u;
        for (uint32_t run = lo; run < hi; run++) pr->ll[run] = price;
    }
    (void)n;
}

static uint32_t a6_parse_variant(const uint8_t *src, uint32_t n, const A6MC *mc, const A6MC *m3,
                                 int use_m3, uint32_t pen, int iters, A6Token *toks, uint32_t cap,
                                 A6Prices *pr, A6Token *toks2, uint32_t *dpcost, A6DpMeta *dpmeta, uint32_t *rmeta, uint32_t *rdist) {
    for (int c = 0; c < 2; c++) for (int i = 0; i < 256; i++) pr->lit[c][i] = 8 << 4;
    for (uint32_t L = 0; L <= 16; L++) pr->ml[L] = 4 << 4;
    for (uint32_t L = 17; L <= A6_MAXLEN; L++) pr->ml[L] = 12 << 4;
    for (int ci = 0; ci < A6_NLCANDS; ci++) pr->mlcand[ci] = pr->ml[a6_lcands[ci]];
    for (int c = 0; c < 64; c++) pr->of[c] = 5 << 4;
    for (int r = 0; r < A6_NREP; r++) pr->rep[r] = 4 << 4;
    for (uint32_t r = 0; r < 65536; r++) pr->ll[r] = 4 << 4;
    pr->token_pen = pen;
    A6Token *orig = toks;
    uint32_t nt = a6_parse_dp(src, n, pr, toks, cap, mc, use_m3 ? m3 : NULL, A6_MAXLEN, dpcost, dpmeta, rmeta, rdist);
    for (int it = 1; it < iters && nt; it++) {
        a6_build_prices(src, n, toks, nt, pr);
        pr->token_pen = pen;
        uint32_t nt2 = a6_parse_dp(src, n, pr, toks2, cap, mc, use_m3 ? m3 : NULL, A6_MAXLEN, dpcost, dpmeta, rmeta, rdist);
        if (!nt2) break;
        int same = nt2 == nt && memcmp(toks, toks2, (size_t)nt * sizeof(A6Token)) == 0;
        A6Token *tmp = toks; toks = toks2; toks2 = tmp; nt = nt2;
        if (same) break;
    }
    if (toks != orig) {
        if (nt) memcpy(orig, toks, (size_t)nt * sizeof(A6Token));
    }
    return nt;
}

/* ---- token encoding ---- */
typedef struct {
    int mode, nctx;
    int pair_var, bm_mode;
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

static size_t a6_lit_hdr_bits(const A6LitPlan *pl, int pair_var) {
    const uint8_t *plen = a6_pair_len_v[pair_var];
    size_t hdrBits = 0;
    for (int s = 0; s < 256; s++) if ((pl->bm[s >> 3] >> (s & 7)) & 1) {
        if (pl->nctx == 1) {
            hdrBits += a6_single_len[pl->lens[0][s]];
        } else {
            for (int k = 0; k < pl->nctx; k += 2) {
                uint32_t a = pl->lens[k][s];
                uint32_t b = (k + 1 < pl->nctx) ? pl->lens[k + 1][s] : 0;
                uint32_t idx = a6_pair_idx[a * 11 + b];
                hdrBits += plen[idx];
                if (idx == 48) hdrBits += 8;
            }
        }
    }
    return hdrBits;
}
static void a6_lit_plan(const uint8_t *litRaw, size_t totlit, int mode, uint8_t *ctxbuf,
                        int ext, A6LitPlan *pl) {
    memset(pl, 0, sizeof *pl);
    pl->mode = mode;
    pl->nctx = a6_nctx[mode];
    pl->pair_var = 0;
    const uint8_t *ctxmap = a6_ctxmap[mode];
    int nstreams = totlit >= 6 ? 2 : 1;
    size_t seg = (totlit + (size_t)nstreams - 1) / (size_t)nstreams;
    uint32_t freq[4][256];
    memset(freq, 0, sizeof freq);
    for (int j = 0; j < nstreams; j++) {
        size_t s0 = (size_t)j * seg;
        size_t len = (j < nstreams - 1) ? seg : totlit - s0;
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
    int nused = 0;
    for (int s = 0; s < 256; s++) {
        int used = 0;
        for (int c = 0; c < pl->nctx; c++) if (pl->lens[c][s]) used = 1;
        if (used) { pl->bm[s >> 3] |= (uint8_t)(1u << (s & 7)); nused++; }
        if (used && s >= 128) pl->high = 1;
    }
    pl->bm_mode = ext ? (nused == 256 ? 2 : (pl->high ? 1 : 0)) : (pl->high ? 1 : 0);
    for (int j = 0; j < nstreams; j++) {
        size_t s0 = (size_t)j * seg;
        size_t len = (j < nstreams - 1) ? seg : totlit - s0;
        size_t bits = 0;
        for (size_t k = 0; k < len; k++) {
            uint8_t c = ctxbuf[s0 + k];
            bits += pl->lens[c][litRaw[s0 + k]];
        }
        pl->streamBytes[j] = (bits + 1 + 7) / 8;
    }
    pl->jumpBytes = 0;
    for (int j = 0; j < nstreams - 1; j++) pl->jumpBytes += a6_varint_len(pl->streamBytes[j]);
    pl->litLen = pl->jumpBytes;
    for (int j = 0; j < nstreams; j++) pl->litLen += pl->streamBytes[j];
    pl->hdrBits = 0;
    pl->hdrBytes = 0;
    pl->total = pl->litLen;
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
                               uint8_t *dst, size_t cap, int ext) {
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
        a6_lit_plan(litRaw, totlit, mode, ctxbuf, ext, &pl);
        int npv = ext ? 3 : 1;
        size_t bmbytes = pl.bm_mode == 0 ? 16 : (pl.bm_mode == 1 ? 32 : 0);
        for (int pv = 0; pv < npv; pv++) {
            size_t hb = a6_lit_hdr_bits(&pl, pv);
            size_t hbytes = bmbytes + (hb + 7) / 8;
            size_t total = pl.litLen + hbytes;
            if (!haveLit || total < bestLit.total) {
                bestLit = pl;
                bestLit.pair_var = ext ? pv : 0;
                bestLit.hdrBits = hb;
                bestLit.hdrBytes = hbytes;
                bestLit.total = total;
                haveLit = 1;
            }
        }
    }
    {
        int best_pv = bestLit.pair_var;
        a6_lit_plan(litRaw, totlit, bestLit.mode, ctxbuf, ext, &bestLit);
        size_t hb = a6_lit_hdr_bits(&bestLit, best_pv);
        size_t bmbytes = bestLit.bm_mode == 0 ? 16 : (bestLit.bm_mode == 1 ? 32 : 0);
        bestLit.pair_var = best_pv;
        bestLit.hdrBits = hb;
        bestLit.hdrBytes = bmbytes + (hb + 7) / 8;
        bestLit.total = bestLit.litLen + bestLit.hdrBytes;
    }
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
    size_t bmbytes = bestLit.bm_mode == 0 ? 16 : (bestLit.bm_mode == 1 ? 32 : 0);
    size_t hdrBytes = bmbytes + (bestLit.hdrBits + bestSeq.hdrBits + 7) / 8;
    size_t hdrSize = 1 + (ext ? 1 : 0) + a6_varint_len(ns) + a6_varint_len(totlit) + a6_varint_len(bestLit.litLen) + hdrBytes;
    size_t total = hdrSize + bestLit.litLen + bestSeq.seqBytes;
    if (total > cap) {
        free(litRaw); free(ctxbuf); free(llsym); free(mlsym); free(ofsym);
        free(lleb); free(mleb); free(ofeb); free(llextra); free(mlextra); free(ofextra);
        return 0;
    }
    uint8_t *op = dst;
    *op++ = (uint8_t)((bestLit.mode & 15) | ((bestSeq.map & 3) << 4) |
                      (ext ? 0x80 : (bestLit.high ? 0x40 : 0)));
    op = a6_put_varint(op, ns);
    op = a6_put_varint(op, totlit);
    op = a6_put_varint(op, bestLit.litLen);
    if (ext) *op++ = (uint8_t)(bestLit.bm_mode | (bestLit.pair_var << 2));
    A6BW bw = { op, dst + cap, 0, 0 };
    for (size_t i = 0; i < bmbytes; i++) a6_bw_put(&bw, bestLit.bm[i], 8);
    const uint16_t *pcode = a6_pair_code_v[bestLit.pair_var];
    const uint8_t *plen = a6_pair_len_v[bestLit.pair_var];
    for (int s = 0; s < 256; s++) if ((bestLit.bm[s >> 3] >> (s & 7)) & 1) {
        if (bestLit.nctx == 1) {
            uint32_t l = bestLit.lens[0][s];
            a6_bw_put(&bw, a6_single_code[l], a6_single_len[l]);
        } else {
            for (int k = 0; k < bestLit.nctx; k += 2) {
                uint32_t a = bestLit.lens[k][s];
                uint32_t b = (k + 1 < bestLit.nctx) ? bestLit.lens[k + 1][s] : 0;
                uint32_t idx = a6_pair_idx[a * 11 + b];
                a6_bw_put(&bw, pcode[idx], plen[idx]);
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
    size_t seg = (totlit + (size_t)nstreams - 1) / (size_t)nstreams;
    for (int j = 0; j < nstreams - 1; j++) op = a6_put_varint(op, bestLit.streamBytes[j]);
    for (int j = 0; j < nstreams; j++) {
        size_t s0 = (size_t)j * seg;
        size_t len = (j < nstreams - 1) ? seg : totlit - s0;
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

static size_t a6_compress_impl(const uint8_t *src, size_t n, uint8_t *dst, size_t cap, int ext) {
    g_a6_error = "ok";
    if (!src || !dst || n == 0 || n > A6_DP_MAX) return 0;
    a6_init();
    a6_lcand_init();
    uint32_t un = (uint32_t)n;
    uint32_t capTok = un / 2 + 16;
    static const struct { int use_m3; uint32_t pen; } variants[] = {
        { 0, 0 }, { 0, 8 }, { 0, 16 }, { 0, 32 }, { 1, 0 }, { 1, 16 }
    };
    int nvar = (int)(sizeof(variants) / sizeof(variants[0]));
    int iters = 4;
    if (un > 131072u) { nvar = 2; iters = 2; }
    int need_m3 = nvar > 4;
    A6Token *toks = (A6Token *)malloc((size_t)capTok * sizeof(A6Token));
    A6MC *mc = (A6MC *)malloc((size_t)un * sizeof(A6MC));
    A6MC *m3 = need_m3 ? (A6MC *)malloc((size_t)un * sizeof(A6MC)) : NULL;
    A6Prices *pr = (A6Prices *)malloc(sizeof(A6Prices));
    A6Token *toks2 = (A6Token *)malloc((size_t)capTok * sizeof(A6Token));
    uint32_t *dpcost = (uint32_t *)malloc(A6_RING * sizeof(uint32_t));
    A6DpMeta *dpmeta = (A6DpMeta *)malloc(A6_RING * sizeof(A6DpMeta));
    uint32_t *rmeta = (uint32_t *)malloc(((size_t)un + 1) * sizeof(uint32_t));
    uint32_t *rdist = (uint32_t *)malloc(((size_t)un + 1) * sizeof(uint32_t));
    if (!toks || !mc || (need_m3 && !m3) || !pr || !toks2 || !dpcost || !dpmeta || !rmeta || !rdist) {
        free(toks); free(mc); free(m3); free(pr); free(toks2); free(dpcost); free(dpmeta); free(rmeta); free(rdist);
        return 0;
    }
    int hb = 16;
    while ((1u << hb) < un && hb < 20) hb++;
    A6Bt bf;
    if (a6_bt_init(&bf, src, un, hb, 128, 256, A6_MAXLEN)) {
        free(toks); free(mc); free(m3); free(pr); free(toks2); free(dpcost); free(dpmeta); free(rmeta); free(rdist);
        return 0;
    }
    A6F3 f3;
    int have3 = need_m3 && (a6_f3_init(&f3, un, 20, 32) == 0);
    for (uint32_t q = 0; q < un; q++) {
        uint32_t lens[8], dists[8];
        int np = a6_bt_find_insert(&bf, q, lens, dists, 8);
        mc[q].np = (uint8_t)np;
        for (int i = 0; i < np; i++) { mc[q].len[i] = (uint16_t)lens[i]; mc[q].dist[i] = dists[i]; }
        if (need_m3) {
            m3[q].np = 0;
            if (have3) {
                uint32_t l3, d3;
                if (a6_f3_find_insert(&f3, src, un, q, &l3, &d3)) { m3[q].np = 1; m3[q].len[0] = (uint16_t)l3; m3[q].dist[0] = d3; }
            }
        }
    }
    a6_bt_free(&bf);
    if (have3) a6_f3_free(&f3);
    size_t best = 0;
    uint32_t best_nt = 0;
    uint8_t *tmp = (uint8_t *)malloc(cap);
    if (!tmp) {
        free(toks); free(mc); free(m3); free(pr); free(toks2); free(dpcost); free(dpmeta); free(rmeta); free(rdist);
        return 0;
    }
    for (int vi = 0; vi < nvar; vi++) {
        uint32_t nt = a6_parse_variant(src, un, mc, m3, variants[vi].use_m3, variants[vi].pen, iters, toks, capTok,
                                       pr, toks2, dpcost, dpmeta, rmeta, rdist);
        if (!nt) continue;
        size_t sz = a6_encode_tokens(src, n, toks, nt, tmp, cap, ext);
        if (sz && (!best || sz < best || (ext && sz == best && nt < best_nt))) {
            memcpy(dst, tmp, sz);
            best = sz;
            best_nt = nt;
        }
    }
    free(tmp); free(toks); free(mc); free(m3); free(pr); free(toks2); free(dpcost); free(dpmeta); free(rmeta); free(rdist);
    return best;
}

size_t aurora6_compress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    return a6_compress_impl(src, n, dst, cap, 0);
}
size_t aurora6_compress_x(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    return a6_compress_impl(src, n, dst, cap, 1);
}

/* ---- warmup ---- */
static const uint8_t a6_warm_stream1[] = {
    2,227,2,204,7,236,4,0,6,0,0,223,255,255,255,254,251,253,188,254,251,255,47,227,143,102,99,15,228,4,239,207,
    234,57,95,167,247,216,39,247,251,202,251,247,222,59,255,121,15,240,59,143,116,24,146,15,240,127,131,8,199,120,12,68,
    70,163,187,174,165,215,126,238,245,110,222,220,58,246,195,173,190,224,48,219,245,214,103,58,251,128,172,64,127,215,199,193,
    128,0,0,0,63,224,9,37,36,155,137,201,24,15,225,248,136,0,0,0,7,187,128,28,128,49,192,29,63,255,240,0,
    0,0,0,0,0,0,0,2,162,112,4,56,112,0,0,144,182,2,181,77,181,176,74,254,223,173,49,81,116,238,17,154,
    237,172,230,157,19,95,18,210,123,146,194,150,200,148,124,59,191,97,193,34,12,195,183,54,191,160,132,103,116,72,133,100,
    75,152,172,180,62,63,247,73,123,52,56,94,57,136,179,252,124,202,55,234,32,89,255,100,43,229,81,150,49,49,82,197,
    148,0,105,233,255,12,155,5,37,61,93,110,172,28,22,73,139,95,172,34,23,59,212,91,251,18,182,62,50,244,74,105,
    73,34,125,91,218,22,245,213,231,154,62,219,93,237,150,143,190,227,217,129,86,138,89,45,62,69,112,247,135,88,185,68,
    140,195,97,229,198,102,81,230,169,125,181,152,140,108,9,48,214,183,96,174,52,9,163,214,101,60,114,203,65,87,248,226,
    200,68,197,100,1,228,25,225,168,187,223,54,185,247,243,72,150,228,18,13,195,48,220,130,190,20,97,198,49,236,34,67,
    7,252,184,193,243,207,6,150,227,50,43,150,154,24,214,166,168,113,80,138,129,172,254,194,116,68,103,215,237,237,56,90,
    6,194,65,233,180,87,162,197,122,167,36,151,129,211,179,163,86,156,254,64,139,236,188,24,41,56,75,82,146,198,116,90,
    1,173,174,32,79,171,245,81,27,106,97,127,61,203,100,0,56,38,218,240,235,25,127,234,26,38,111,21,147,80,162,107,
    199,34,56,106,104,213,230,5,52,47,50,151,173,204,41,209,5,97,8,111,139,74,151,221,127,223,135,238,21,219,69,114,
    178,121,89,249,195,250,247,87,67,205,74,234,205,169,55,233,245,57,203,154,83,2,48,7,116,255,242,71,111,43,132,128,
    153,110,206,127,246,128,57,52,183,247,183,255,112,24,155,238,249,186,26,74,2,19,38,204,1,81,20,94,13,243,67,91,
    130,0,97,2,43,102,243,252,161,39,7,248,95,151,183,200,98,23,127,205,114,11,30,217,137,235,45,242,155,95,220,124,
    137,190,68,226,0,216,157,157,114,249,44,56,165,73,55,190,1,16,219,74,99,0,224,124,167,94,145,55,230,173,149,25,
    43,116,22,120,249,198,189,15,212,22,107,229,188,149,130,198,231,192,134,185,140,189,65,91,106,205,242,162,10,157,236,138,
    11,87,108,44,222,148,224,135,178,96,157,69,9,245,208,106,236,118,207,20,213,172,222,153,207,134,111,191,209,174,192,151,
    34,19,242,144,75,79,160,132,82,22,76,216,116,53,199,124,226,247,88,165,132,233,88,158,159,61,203,199,225,46,19,27,
    230,56,248,191,103,181,119,208,103,18,143,101,156,89,210,160,156,248,166,184,216,90,224,70,154,71,154,74,16,164,15,171,
    1,198,24,115,232,187,100,179,2,209,177,212,2,129,29,61,219,191,15,239,160,50,177,65,144,31,246,110,248,73,10,123,
    122,225,110,103,12,39,231,185,5,149,52,47,152,102,15,110,79,225,110,35,116,208,148,194,44,56,230,89,238,128,161,225,
    84,51,54,43,9,48,139,106,52,26,101,182,58,104,201,237,161,13,147,77,174,88,149,135,18,77,250,152,239,194,220,32,
    225,246,27,168,79,189,147,204,6,209,187,126,195,51,244,63,254,157,110,61,223,145,3,18,137,90,176,152,99,21,185,137,
    209,111,28,123,18,4,70,107,29,89,196,0,96,251,134,240,188,224,147,222,90,137,77,253,38,1,237,176,39,54,228,130,
    207,72,138,109,6,52,15,44,176,103,6,34,199,49,252,153,95,37,78,94,28,180,53,164,254,162,160,67,198,82,87,154,
    37,86,207,137,233,196,194,238,162,104,91,147,167,27,146,156,213,112,20,138,141,10,188,74,222,38,225,173,195,171,183,51,
    196,162,57,166,62,214,136,165,18,221,101,249,218,17,87,74,188,36,171,2,175,187,84,180,53,34,86,100,160,247,142,58,
    126,252,151,157,93,78,198,75,110,42,136,219,249,174,102,107,221,44,138,76,226,126,143,137,9,162,121,94,88,69,2,49,
    204,42,4,210,218,227,188,80,137,191,77,67,81,197,224,213,82,136,61,139,219,69,180,117,170,101,12,147,72,209,31,235,
    145,14,134,181,204,189,58,52,247,122,169,219,32,129,104,44,1,139,5,241,205,144,57,210,179,104,232,98,18,49,54,115,
    23,28,92,245,12,82,220,144,134,101,91,241,120,116,124,151,3,89,10,121,61,242,234,93,17,227,210,145,237,43,8,91,
    151,148,76,120,178,178,0,64,50,187,90,214,55,96,149,176,0,47,93,188,204,25,192,150,248,165,74,127,186,156,185,210,
    6,85,105,121,204,246,195,181,38,112,136,44,170,55,66,249,107,46,167,192,210,179,78,105,247,147,82,74,237,49,25,158,
    37,215,107,190,81,118,145,253,50,65,181,141,98,194,183,192,171,160,36,196,2,94,45,128,70,51,206,150,41,88,217,187,
    171,219,141,65,168,200,2,12,87,75,221,100,128,243,228,40,183,6,97,77,191,238,20,199,43,117,190,186,54,177,78,40,
    138,57,224,162,251,171,142,5,147,224,112,14,253,90,89,218,82,27,231,27,94,41,183,140,111,45,8,208,164,74,46,60,
    57,104,128,138,235,39,151,29,131,3,98,21,191,115,168,161,92,149,97,253,67,133,25,235,165,163,204,52,145,38,103,16,
    25,93,88,156,138,95,211,50,62,228,77,228,141,14,235,133,255,53,62,192,208,166,55,61,184,152,40,212,16,182,180,211,
    43,251,209,143,43,30,59,143,175,95,56,98,71,29,73,60,76,212,39,145,79,48,101,179,187,232,156,187,103,145,147,209,
    224,254,130,217,59,110,89,190,164,136,215,193,11,11,44,154,128,17,166,40,95,67,223,45,138,85,217,99,103,243,7,199,
    73,247,185,190,64,255,17,41,97,194,14,178,194,235,220,251,68,115,241,186,243,71,136,138,8,145,133,50,0,130,4,187,
    140,182,87,77,241,23,132,115,238,57,41,221,251,115,238,57,89,76,235,202,128,255,230,97,49,21,136,130,111,66,184,9,
    150,17,126,63
};
static const uint8_t a6_warm_stream2[] = {
    3,185,3,228,10,175,6,0,4,0,0,157,127,143,11,234,243,156,56,254,251,255,3,243,237,14,35,9,239,13,223,139,
    241,19,139,236,123,223,189,143,78,227,17,138,32,156,82,47,143,59,112,195,255,214,223,96,190,217,39,181,223,190,126,79,
    217,175,222,222,123,91,237,131,16,31,255,245,176,16,0,0,0,15,248,0,138,45,166,212,110,91,0,127,130,192,0,0,
    0,0,31,253,192,132,24,12,15,255,248,8,0,0,0,0,0,0,0,3,145,34,64,225,195,128,1,0,137,3,104,118,
    173,118,230,150,248,200,154,106,59,17,8,151,255,253,74,67,101,208,233,225,123,240,40,185,102,212,191,215,187,35,53,75,
    63,253,188,180,7,222,53,81,98,52,108,29,35,241,138,81,116,194,90,55,178,42,199,226,34,92,66,95,162,182,209,9,
    208,181,241,134,214,189,210,1,61,206,181,184,39,58,251,146,184,61,54,9,111,234,221,71,57,139,54,240,94,147,65,20,
    73,76,163,92,59,25,153,123,228,144,30,10,91,245,102,216,37,88,163,93,52,5,248,129,55,184,178,174,234,58,180,137,
    27,73,16,91,140,179,234,192,26,36,58,86,175,115,146,162,141,195,194,71,22,5,91,140,219,33,143,10,158,82,149,35,
    195,195,2,158,122,56,66,213,129,87,94,63,95,255,253,221,225,222,161,145,253,211,3,183,75,142,12,177,100,221,34,172,
    225,14,166,4,153,137,30,135,250,100,161,225,145,51,234,136,200,42,10,190,22,3,222,81,107,149,111,163,245,138,200,8,
    30,25,5,223,195,77,115,140,147,104,88,99,226,60,94,27,133,25,85,109,197,195,13,203,19,158,165,191,89,150,88,61,
    160,6,166,100,138,136,85,209,134,39,143,16,179,108,204,176,163,181,104,133,33,175,108,100,33,73,146,184,88,8,200,223,
    59,116,152,74,141,180,250,190,137,255,15,11,110,170,184,137,174,170,88,73,245,16,156,91,76,219,253,56,240,94,204,104,
    100,179,15,197,203,70,245,9,32,120,203,163,22,109,28,192,5,97,73,90,101,135,5,185,174,176,24,177,236,33,22,13,
    44,249,78,37,118,162,144,168,31,206,249,66,188,117,79,77,137,21,181,202,66,39,89,133,5,45,37,132,171,200,77,54,
    26,116,136,106,104,172,48,153,195,60,205,237,23,116,111,98,45,113,173,72,27,74,118,18,98,209,216,184,48,197,115,96,
    193,58,105,128,242,3,239,45,45,73,67,93,221,234,195,132,7,94,224,15,221,15,30,238,29,137,28,76,241,242,55,52,
    145,14,76,70,246,54,207,182,163,85,214,10,245,82,150,198,202,134,139,22,116,82,103,220,166,215,13,61,189,22,62,159,
    104,220,176,130,114,46,52,193,107,236,41,69,18,183,25,59,113,75,24,82,46,44,133,143,192,74,221,134,172,150,215,177,
    85,62,220,121,124,46,31,46,222,98,5,159,57,239,42,183,47,91,15,174,60,178,225,202,110,50,131,228,56,218,219,93,
    185,127,252,246,229,225,206,247,167,211,135,59,95,95,63,124,126,184,243,249,253,183,31,71,90,109,148,8,240,246,243,135,
    159,199,79,7,255,152,228,85,151,49,68,141,252,221,253,254,56,224,59,94,187,232,215,69,99,140,197,102,151,39,146,241,
    20,38,23,211,96,28,70,55,121,86,135,223,99,142,9,135,223,195,126,76,56,109,192,101,177,26,216,44,136,137,81,237,
    255,92,82,183,37,3,126,79,223,194,39,188,230,237,142,14,103,253,66,125,172,48,115,90,115,249,100,3,171,205,240,178,
    228,140,118,110,52,30,18,110,225,139,73,193,149,236,145,247,85,136,102,193,180,214,173,182,135,69,189,27,12,251,34,9,
    19,1,233,93,248,16,84,116,188,72,54,48,49,91,109,214,201,51,10,67,190,220,226,165,173,88,26,179,162,136,137,77,
    154,58,142,86,89,26,99,70,101,33,115,195,220,170,89,53,66,219,68,235,48,139,218,252,216,212,206,32,121,215,51,54,
    111,161,102,199,160,50,55,90,91,121,118,196,123,225,11,163,192,52,165,221,7,222,59,174,168,177,10,43,168,158,197,80,
    25,179,19,250,64,180,66,44,228,14,20,201,130,68,148,22,57,238,47,147,200,88,20,105,87,56,250,34,254,167,8,68,
    70,110,137,158,123,166,247,132,144,122,42,26,81,19,57,201,91,49,214,101,89,63,85,171,60,199,24,36,233,251,156,47,
    51,197,103,206,162,85,178,215,35,234,189,144,156,144,80,2,120,241,108,214,1,153,160,55,72,155,19,218,235,23,62,207,
    173,70,62,13,194,186,204,235,18,82,116,53,231,155,162,148,67,137,185,114,102,121,141,126,179,242,205,109,219,74,225,184,
    177,71,174,64,11,8,127,237,103,254,243,146,73,24,184,46,7,126,227,111,206,107,238,255,83,94,13,11,98,182,233,40,
    198,119,246,211,168,196,119,165,87,146,152,13,155,82,4,178,200,183,195,238,118,126,160,82,37,22,166,222,163,31,109,14,
    108,145,8,141,105,245,75,62,180,184,72,251,111,229,203,201,223,150,186,100,69,50,141,228,102,165,170,163,37,79,224,29,
    242,127,99,32,113,12,243,151,200,229,150,8,150,179,76,123,180,43,25,150,124,12,254,160,208,217,62,126,145,174,94,91,
    153,70,53,114,241,88,45,186,236,222,21,172,182,54,207,237,205,105,169,114,215,156,20,187,93,50,197,205,205,100,209,254,
    126,63,179,215,252,74,213,191,188,62,146,129,248,147,49,63,158,113,154,88,47,137,203,192,228,127,193,141,141,150,122,249,
    170,37,52,129,26,35,42,201,186,118,165,170,246,89,116,33,87,242,166,253,15,44,221,28,64,181,38,43,255,5,33,21,
    127,170,191,124,161,107,210,34,76,203,64,103,230,230,83,74,131,34,171,84,48,186,236,51,169,138,42,177,122,127,31,224,
    114,70,191,159,92,10,129,109,92,36,23,166,211,74,124,54,19,166,134,22,92,182,33,91,230,130,151,220,193,111,100,91,
    45,218,115,148,190,14,45,215,128,60,189,76,210,204,7,76,86,34,159,78,62,31,180,113,4,152,29,120,61,52,227,45,
    221,157,103,81,220,85,134,214,75,163,101,231,0,140,135,195,67,48,21,119,164,89,55,43,57,16,175,212,0,84,189,199,
    254,220,63,126,129,109,0,102,126,16,23,191,147,121,39,4,171,179,237,102,163,247,189,183,204,211,52,137,145,149,147,198,
    152,93,218,114,65,102,11,151,249,112,247,137,150,105,203,20,194,224,122,179,184,186,10,85,18,147,96,27,65,205,151,23,
    208,233,201,94,0,111,11,83,34,118,56,61,128,137,191,106,177,72,157,176,37,142,158,119,15,88,119,58,49,139,104,166,
    68,113,105,71,91,55,93,91,1,0,82,96,222,197,246,143,213,52,123,177,81,9,27,121,153,208,4,148,112,114,155,244,
    167,165,97,82,9,53,199,94,91,134,41,129,29,127,30,21,149,145,148,14,67,243,122,52,224,35,180,123,11,62,179,53,
    147,117,38,227,151,88,73,16,181,24,168,0,60,78,120,241,116,168,123,246,87,161,211,139,149,216,36,113,225,118,222,203,
    59,106,168,162,152,35,218,98,177,183,50,222,181,238,32,179,194,59,135,203,209,189,149,214,157,156,75,254,220,193,174,195,
    55,134,139,109,29,150,10,109,207,139,129,187,21,126,46,156,132,238,188,55,80,245,241,216,96,205,77,233,221,249,206,252,
    211,124,117,95,158,4,94,152,140,67,236,146,231,159,36,179,181,94,209,99,104,112,74,229,110,231,22,107,11,124,44,190,
    234,107,109,246,152,112,70,95,201,230,82,250,138,92,61,124,150,101,92,118,179,32,215,242,45,224,243,25,77,136,253,226,
    29,65,136,137,125,110,220,196,144,197,224,136,16,68,242,44,168,147,144,235,243,246,164,36,94,193,235,110,122,30,156,224,
    177,157,187,142,174,250,99,51,70,18,116,31,233,59,176,109,18,101,138,155,196,121,200,143,51,35,213,154,120,234,65,50,
    65,201,251,44,212,76,146,52,40,236,127,222,99,218,241,70,127,225,2,189,254,25,232,227,192,253,67,236,69,125,3,89,
    193,76,162,231,167,39,129,225,95,80,125,15,250,213,49,161,43,141,92,158,252,115,172,31,199,162,177,31,24,115,112,234,
    59,184,251,7
};
static const uint8_t a6_warm_stream3[] = {
    64,129,2,175,9,129,8,127,255,127,255,255,189,251,251,255,255,255,253,119,251,219,249,159,219,119,249,195,125,159,215,255,
    255,255,231,243,249,245,253,9,181,35,147,59,171,45,185,165,182,219,157,146,107,101,182,90,174,218,237,118,149,189,35,150,
    201,51,144,39,102,118,219,181,206,89,165,214,215,102,182,201,172,150,109,174,215,74,164,182,197,173,177,199,54,204,205,117,
    154,219,46,178,105,110,218,221,181,46,215,45,215,21,165,146,71,93,198,217,157,217,219,16,15,254,190,248,24,0,0,0,
    0,247,143,18,18,112,180,156,114,54,3,252,126,0,2,0,0,1,238,238,4,148,121,150,3,135,254,126,0,0,0,0,
    0,0,0,0,1,251,33,16,72,40,162,154,247,3,220,227,83,23,199,67,223,101,107,29,229,146,188,150,83,173,60,229,
    76,135,62,222,170,123,197,92,46,224,247,64,222,162,156,192,225,200,244,86,150,36,115,145,152,204,129,70,96,48,106,210,
    8,163,249,166,128,239,3,173,79,231,239,6,246,239,156,157,154,126,185,79,206,99,183,38,221,147,0,84,239,235,57,77,
    111,198,253,188,86,147,7,48,29,141,166,166,172,117,114,71,58,113,226,246,107,170,227,70,124,57,226,11,192,239,23,97,
    191,9,64,173,54,146,154,160,186,168,174,87,149,246,170,226,209,126,121,171,184,202,245,72,210,72,72,134,51,103,90,44,
    188,87,9,19,161,61,184,211,100,171,239,157,161,105,87,200,42,88,28,201,210,210,113,165,226,117,136,91,7,160,7,107,
    157,229,111,152,106,153,216,117,60,50,0,163,186,168,214,92,22,79,13,153,56,225,253,208,130,176,142,196,163,106,160,203,
    203,178,136,36,69,102,89,148,88,35,179,188,132,9,235,72,146,255,247,234,250,42,44,173,254,219,126,130,27,217,138,199,
    141,173,232,251,141,170,210,106,42,214,108,131,104,110,199,3,224,44,75,229,6,0,158,85,60,1,188,246,162,230,114,27,
    202,66,171,63,201,180,103,194,89,111,86,155,217,206,178,207,68,51,209,25,104,246,217,19,34,59,192,233,221,156,7,185,
    156,211,207,107,156,198,83,235,55,205,60,215,34,234,38,251,199,214,185,159,123,202,204,77,51,190,158,111,109,45,34,76,
    39,93,30,74,4,239,175,209,44,64,106,248,59,137,208,44,17,161,41,73,195,33,60,21,200,197,32,151,228,98,146,75,
    152,56,206,91,42,77,41,75,208,6,71,195,0,142,102,35,56,12,194,206,194,78,71,89,216,27,49,40,17,117,71,80,
    54,56,29,211,71,177,0,170,71,17,173,137,59,29,105,123,160,99,58,138,31,159,68,79,212,253,109,115,14,221,150,47,
    0,85,104,132,249,6,72,205,139,48,9,57,5,0,32,13,3,192,54,70,82,51,14,0,207,59,170,53,1,98,231,143,
    194,216,104,143,105,160,167,233,129,44,159,203,61,158,130,195,196,45,184,57,209,22,108,114,219,138,225,19,123,0,28,0,
    244,0,64,114,62,65,50,13,79,228,59,117,113,12,32,58,118,182,245,214,113,69,63,33,146,136,149,255,154,255,140,164,
    125,169,223,243,223,252,212,179,33,21,250,227,127,59,17,10,37,98,207,80,28,112,242,6,44,108,3,78,214,14,19,0,
    174,235,91,65,28,59,227,16,94,168,8,153,166,59,240,69,136,4,95,74,27,161,100,112,70,128,31,134,204,205,40,108,
    67,37,142,176,155,49,137,51,38,109,70,225,201,152,20,250,154,44,203,102,145,212,4,168,118,22,248,68,225,209,135,71,
    24,244,82,64,253,126,213,242,85,123,141,9,78,117,24,96,52,110,119,140,170,119,213,239,60,219,8,115,77,64,53,188,
    108,105,123,217,165,172,187,199,158,190,126,93,109,29,114,154,244,137,98,247,149,106,175,254,233,232,62,221,105,235,246,169,
    247,125,182,78,39,58,162,254,91,7,250,216,192,187,209,230,205,168,189,117,147,173,243,249,16,92,82,27,170,53,123,200,
    214,193,5,152,77,63,186,0,80,51,177,91,103,215,27,159,82,150,246,156,91,7,116,47,203,254,87,141,160,121,123,149,
    53,53,22,37,7,72,13,31,73,6,32,181,55,162,49,159,175,14,175,26,143,194,70,24,141,125,10,86,145,171,202,54,
    231,230,29,235,174,56,201,80,107,145,147,226,192,125,73,174,142,119,102,139,219,209,66,39,89,109,109,235,4,186,110,218,
    209,222,78,200,215,165,30,117,158,67,185,206,245,78,214,50,221,122,89,206,112,114,251,187,46,43,247,229,199,51,23,94,
    11,54,142,194,236,32,126,10,224,215,139,130,153,101,230,165,31,146,101,153,142,23,0,43,249,86,104,181,145,214,34,76,
    162,181,222,90,121,230,141,7,111,125,93,22,163,76,178,27,85,203,209,2,25,93,39,61,191,91,142,104,162,36,200,58,
    41,144,152,14,2,9,32,90,170,91,78,104,152,80,22,252,69,201,178,40,139,33,77,66,183,24,221,162,92,174,138,119,
    29,65,19,246,120,61,194,166,55,166,118,190,172,19,138,106,62,194,128,153,138,221,98,118,203,114,185,50,92,42,167,44,
    81,92,181,54,81,81,175,66,89,62,171,155,210,146,203,133,190,117,112,231,120,201,133,55,185,12,125,187,183,185,229,162,
    124,153,44,119,130,134,197,92,120,153,75,48,35,191,188,191,61,130,68,236,203,33,224,48,4,218,132,83,211,229,59,9,
    203,217,194,190,100,58,44,254,222,233,233,218,4,13,102,233,225,145,218,19,255,70,88,76,139,87,163,77,41,4,28,102,
    139,169,125,200,47,241,200,123,105,126,225,81,65,12,228,154,66,23,240,165,89,148,213,227,167,42,245,194,147,210,37,48,
    64,174,161,128,79,197,50,48,175,160,40,104,159,47,237,121,165,228,90,61,240,249,246,36,221,125,129,238,179,32,93,209,
    221,30,2,14,227,241,195,49,181,56,148,97,237,120,17,1,166,76,70,8,252,132,75,64,29,46,120,20,164,163,1,8,
    128,137,17,14,155,40,111,47,251,1,33,144,127,17,132,96,66,16,65,46,59,217,148,180,114,28,102,26,167,102,74,223,
    12,235,9,127,186,161,57,61,16,127,52,100,175,75,166,19,30,169,104,9,94,85,107,113,126,121,112,31,210,227,125,247,
    231,206,21,193,122,152,5,47,140,6,142,81,147,246,99,90,115,30,38,254,208,174,161,146,208,108,192,144,55,47,46,184,
    171,45,231,57,202,50,21,126,201,90,113,240,168,3,223,196,152,187,222,16,112,24,138,111,49,181,56,134,97,165,112,237,
    57,206,210,43,140,134,236,106,101,95,135,59,254,147,250,57,72,42,155,51,255,3,221,96,102,163,67,19,237,12,185,236,
    192,90,150,28,179,73,143,195,91,24,2,14,179,0,147,43,94,168,171,243,77,210,79,162,109,12,58,96,99,56,183,166,
    49,236,0,157,97,7,108,140,39,43,180,201,54,198,146,89,116,47,211,82,202,176,133,172,170,68,15,84,219,138,16,179,
    55,217,88,233,15,201,12,138,143,47,251,121,255,124
};
static const uint8_t a6_warm_stream4[] = {
    0,1,12,7,0,4,0,0,1,0,0,0,0,0,0,0,48,145,132,0,3,187,189,192,1,131,1,132,129,131,0,3,
    93,24,3,44,188,31,4
};
static const uint8_t a6_warm_stream5[] = {
    130,185,3,228,10,178,6,8,0,4,0,0,157,127,143,11,234,243,156,56,254,251,255,3,254,170,134,105,135,239,168,244,
    89,19,201,200,66,69,173,65,80,140,147,164,106,34,117,210,25,39,230,95,212,42,106,255,16,210,248,66,90,112,114,252,
    210,23,241,87,12,192,127,255,214,192,64,0,0,0,63,224,2,40,182,155,81,185,108,1,254,11,0,0,0,0,0,127,
    247,2,16,96,48,63,255,224,32,0,0,0,0,0,0,0,14,68,137,3,135,14,0,4,142,3,104,122,166,158,216,95,
    126,96,253,60,81,166,68,198,126,127,12,206,198,169,142,236,161,35,224,211,29,118,182,125,127,33,147,209,253,207,243,244,
    23,221,245,34,56,203,165,111,4,206,169,22,157,163,165,55,177,180,103,181,138,224,33,231,57,220,206,73,77,214,55,227,
    178,191,18,96,27,178,221,189,80,236,233,21,220,155,189,52,35,113,31,1,182,11,1,59,155,173,145,229,112,179,9,178,
    161,45,228,125,216,27,29,178,220,148,136,151,101,161,121,113,130,5,177,28,176,207,40,9,147,158,16,205,201,94,56,160,
    217,173,73,173,32,128,147,207,238,226,35,231,66,65,100,252,192,117,206,236,42,81,48,30,133,10,42,241,193,82,68,38,
    57,114,4,79,81,11,156,164,157,254,30,127,141,252,126,131,183,93,151,220,48,248,96,41,146,213,205,149,187,201,126,54,
    135,194,29,105,68,54,146,208,114,96,188,104,68,196,178,72,159,77,129,34,30,109,137,79,118,119,22,108,33,135,45,134,
    108,44,26,252,214,28,152,22,194,85,97,235,197,4,47,202,155,238,200,174,183,142,98,155,236,36,139,179,28,41,96,21,
    240,199,149,91,233,66,138,24,139,220,36,40,120,25,30,208,229,42,24,19,148,100,114,200,121,5,111,70,0,105,239,55,
    136,168,136,37,173,246,188,70,126,177,40,154,44,154,92,41,145,114,114,228,76,155,162,45,62,2,54,134,53,88,248,182,
    63,225,111,173,232,23,41,161,59,198,163,113,30,165,140,33,177,200,161,106,136,76,108,101,153,146,91,245,200,173,179,196,
    130,79,168,56,157,23,21,92,58,205,221,137,96,103,31,177,224,62,201,74,22,231,196,158,88,224,44,56,17,204,66,6,
    223,96,201,39,2,220,125,40,171,68,121,41,247,51,148,207,56,109,81,179,2,223,144,197,240,165,72,119,186,86,27,85,
    10,50,154,57,44,37,115,192,222,177,69,14,228,188,222,222,244,161,192,137,122,180,127,232,200,176,229,96,207,100,159,180,
    111,224,82,148,217,194,222,114,196,13,15,85,109,153,36,30,221,3,75,16,121,156,37,31,18,47,50,157,50,14,117,16,
    127,31,88,254,105,214,240,129,113,135,28,232,23,212,193,185,229,167,157,236,184,154,28,203,151,29,241,107,209,138,251,94,
    98,177,254,58,253,210,48,203,177,76,195,228,183,91,23,63,242,124,127,250,247,85,231,32,143,241,64,228,217,252,1,175,
    97,71,136,162,73,210,229,240,20,166,154,38,55,76,245,173,143,206,97,170,238,124,248,40,105,122,147,69,64,39,46,71,
    213,118,2,255,136,211,116,99,69,11,139,100,175,231,71,32,54,108,156,245,175,167,171,8,11,136,78,101,94,254,50,61,
    224,77,91,5,17,186,97,108,45,30,143,82,156,26,143,135,188,56,53,181,50,178,176,64,233,100,20,81,11,250,127,224,
    225,190,137,5,30,143,159,241,14,255,242,134,111,162,121,124,34,27,150,16,121,126,183,252,62,80,16,118,167,152,132,243,
    139,107,187,139,56,185,214,227,205,57,163,67,31,120,199,116,115,73,250,43,221,106,95,179,84,223,86,217,215,193,171,136,
    224,16,249,211,26,149,96,227,64,65,156,221,208,73,136,177,221,42,22,107,187,152,186,226,30,88,171,115,17,167,115,208,
    10,30,170,250,148,224,69,201,36,181,33,50,101,82,21,50,62,215,210,164,211,119,224,163,241,26,188,87,126,150,103,38,
    177,254,136,162,212,118,250,57,69,203,157,19,217,213,4,43,157,108,113,192,222,235,147,60,123,52,107,18,107,196,225,51,
    253,144,177,230,30,69,42,32,150,4,201,130,68,148,22,57,238,47,147,200,88,20,105,87,56,250,34,254,167,8,68,70,
    110,137,158,123,166,247,132,144,122,42,26,81,19,57,201,91,49,214,101,89,63,85,171,60,199,24,36,233,251,156,47,51,
    197,103,206,162,85,178,215,35,234,189,144,156,144,80,2,120,241,108,214,1,153,160,55,72,155,19,218,235,23,62,207,173,
    70,62,13,194,186,204,235,18,82,116,53,231,155,162,148,67,137,185,114,102,121,141,126,179,242,205,109,219,74,225,184,177,
    71,174,64,11,8,127,237,103,254,243,146,73,24,184,46,7,126,227,111,206,107,238,255,83,94,13,11,98,182,233,40,198,
    119,246,211,168,196,119,165,87,146,152,13,155,82,4,178,200,183,195,238,118,126,160,82,37,22,166,222,163,31,109,14,108,
    145,8,141,105,245,75,62,180,184,72,251,111,229,203,201,223,150,186,100,69,50,141,228,102,165,170,163,37,79,224,29,242,
    127,99,32,113,12,243,151,200,229,150,8,150,179,76,123,180,43,25,150,124,12,254,160,208,217,62,126,145,174,94,91,153,
    70,53,114,241,88,45,186,236,222,21,172,182,54,207,237,205,105,169,114,215,156,20,187,93,50,197,205,205,100,209,254,126,
    63,179,215,252,74,213,191,188,62,146,129,248,147,49,63,158,113,154,88,47,137,203,192,228,127,193,141,141,150,122,249,170,
    37,52,129,26,35,42,201,186,118,165,170,246,89,116,33,87,242,166,253,15,44,221,28,64,181,38,43,255,5,33,21,127,
    170,191,124,161,107,210,34,76,203,64,103,230,230,83,74,131,34,171,84,48,186,236,51,169,138,42,177,122,127,31,224,114,
    70,191,159,92,10,129,109,92,36,23,166,211,74,124,54,19,166,134,22,92,182,33,91,230,130,151,220,193,111,100,91,45,
    218,115,148,190,14,45,215,128,60,189,76,210,204,7,76,86,34,159,78,62,31,180,113,4,152,29,120,61,52,227,45,221,
    157,103,81,220,85,134,214,75,163,101,231,0,140,135,195,67,48,21,119,164,89,55,43,57,16,175,212,0,84,189,199,254,
    220,63,126,129,109,0,102,126,16,23,191,147,121,39,4,171,179,237,102,163,247,189,183,204,211,52,137,145,149,147,198,152,
    93,218,114,65,102,11,151,249,112,247,137,150,105,203,20,194,224,122,179,184,186,10,85,18,147,96,27,65,205,151,23,208,
    233,201,94,0,111,11,83,34,118,56,61,128,137,191,106,177,72,157,176,37,142,158,119,15,88,119,58,49,139,104,166,68,
    113,105,71,91,55,93,91,1,0,82,96,222,197,246,143,213,52,123,177,81,9,27,121,153,208,4,148,112,114,155,244,167,
    165,97,82,9,53,199,94,91,134,41,129,29,127,30,21,149,145,148,14,67,243,122,52,224,35,180,123,11,62,179,53,147,
    117,38,227,151,88,73,16,181,24,168,0,60,78,120,241,116,168,123,246,87,161,211,139,149,216,36,113,225,118,222,203,59,
    106,168,162,152,35,218,98,177,183,50,222,181,238,32,179,194,59,135,203,209,189,149,214,157,156,75,254,220,193,174,195,55,
    134,139,109,29,150,10,109,207,139,129,187,21,126,46,156,132,238,188,55,80,245,241,216,96,205,77,233,221,249,206,252,211,
    124,117,95,158,4,94,152,140,67,236,146,231,159,36,179,181,94,209,99,104,112,74,229,110,231,22,107,11,124,44,190,234,
    107,109,246,152,112,70,95,201,230,82,250,138,92,61,124,150,101,92,118,179,32,215,242,45,224,243,25,77,136,253,226,29,
    65,136,137,125,110,220,196,144,197,224,136,16,68,242,44,168,147,144,235,243,246,164,36,94,193,235,110,122,30,156,224,177,
    157,187,142,174,250,99,51,70,18,116,31,233,59,176,109,18,101,138,155,196,121,200,143,51,35,213,154,120,234,65,50,65,
    201,251,44,212,76,146,52,40,236,127,222,99,218,241,70,127,225,2,189,254,25,232,227,192,253,67,236,69,125,3,89,193,
    76,162,231,167,39,129,225,95,80,125,15,250,213,49,161,43,141,92,158,252,115,172,31,199,162,177,31,24,115,112,234,59,
    184,251,7,
};
static const uint8_t a6_warm_stream6[] = {
    146,232,2,148,19,239,16,6,239,243,243,249,124,215,158,127,41,230,126,103,121,231,28,213,187,5,234,19,36,251,90,197,
    189,194,75,78,252,110,118,168,123,218,199,213,141,192,180,239,114,193,102,189,172,110,91,191,63,53,175,110,121,252,171,243,
    200,77,167,61,120,241,229,35,235,175,45,94,55,245,241,229,171,219,62,47,229,39,199,143,30,90,188,176,113,229,171,203,
    135,152,0,155,5,164,222,196,219,121,189,142,220,129,188,133,237,54,181,185,39,114,214,155,88,177,207,63,149,109,98,109,
    96,177,109,247,144,57,158,102,75,90,73,176,77,190,238,79,122,205,102,193,99,153,158,121,2,214,45,239,105,177,111,186,
    64,98,78,64,230,179,248,128,255,255,135,128,128,0,0,0,119,184,0,73,68,182,153,38,64,31,239,112,16,0,0,0,
    15,252,2,72,171,91,140,7,191,255,252,4,0,0,0,0,0,0,0,3,154,109,18,64,60,1,4,132,194,171,8,200,
    86,43,172,88,155,206,219,45,209,219,18,254,191,101,156,110,7,28,46,178,120,244,111,80,30,202,19,177,197,111,2,188,
    123,226,96,206,156,136,133,94,52,215,94,36,151,45,186,239,128,44,144,45,134,51,183,85,184,133,213,87,153,108,154,236,
    88,232,51,139,90,109,181,190,16,196,154,235,113,91,179,194,242,24,169,37,252,16,213,18,115,213,186,106,79,200,252,235,
    0,71,27,157,4,9,114,115,149,189,35,252,58,207,82,60,174,221,16,20,237,14,192,198,66,12,125,70,230,176,217,196,
    240,29,182,123,251,133,67,20,215,238,66,228,146,78,14,212,185,245,85,251,85,113,10,166,171,153,10,186,11,240,215,9,
    189,231,48,205,33,204,200,124,246,43,23,202,25,202,127,157,32,248,117,52,177,139,46,131,46,0,36,209,139,208,232,8,
    141,252,211,40,36,82,184,59,228,217,186,212,126,181,172,192,128,72,225,163,113,188,248,240,69,240,193,223,129,189,119,231,
    254,11,253,191,221,127,223,254,249,223,95,187,254,249,103,199,126,157,56,236,229,21,90,199,191,58,245,251,119,131,186,64,
    251,167,255,158,250,115,165,71,167,31,23,250,237,252,242,63,183,173,245,209,246,156,55,103,62,187,92,121,252,201,225,71,
    126,252,125,247,101,141,183,207,62,207,217,233,138,175,79,92,253,244,99,209,63,127,184,112,216,224,57,243,203,39,255,117,
    124,87,224,191,91,125,247,230,189,27,119,211,45,62,235,106,238,240,85,113,131,127,219,118,234,247,181,105,123,143,58,91,
    118,188,122,77,171,105,132,47,208,174,49,116,157,240,202,44,207,144,16,57,42,138,125,40,233,209,181,134,198,204,100,49,
    216,107,113,133,235,69,135,6,109,125,245,160,159,212,127,246,60,125,103,79,206,157,210,111,214,156,25,243,229,232,161,183,
    252,188,243,205,87,166,220,98,77,150,28,25,50,39,243,143,55,29,55,6,202,51,78,30,249,149,230,226,76,76,197,137,
    85,151,136,15,167,44,81,39,197,84,105,152,50,153,44,73,34,164,145,232,48,10,130,115,182,121,196,159,86,91,155,96,
    161,52,251,165,64,209,129,232,144,29,235,45,55,0,73,14,209,9,75,137,206,32,86,162,14,221,242,87,119,212,188,20,
    152,232,86,170,135,146,232,76,170,163,19,146,93,250,3,151,250,151,170,80,15,93,160,44,82,2,241,136,0,40,109,170,
    192,67,189,148,0,36,46,65,36,98,234,4,64,245,195,91,237,119,232,16,221,147,232,16,85,237,10,162,3,224,49,102,
    168,51,23,40,117,174,189,137,174,32,94,234,38,186,67,53,243,132,232,38,121,193,77,136,88,1,159,232,70,195,227,72,
    116,251,35,210,75,73,113,209,112,120,162,237,2,32,185,138,186,234,218,8,19,69,116,21,71,171,172,72,62,142,96,116,
    30,250,53,147,157,209,249,25,157,96,245,83,209,217,93,165,5,159,84,196,180,17,74,190,38,69,199,121,133,117,66,118,
    186,70,7,216,152,66,17,223,247,138,15,156,114,103,139,117,49,211,112,58,164,11,57,1,92,151,117,74,88,171,203,236,
    12,199,1,76,147,194,72,0,84,161,130,91,225,99,224,76,203,202,142,41,140,168,109,157,3,82,242,64,200,0,141,101,
    168,117,82,230,186,124,78,91,248,189,214,186,51,121,105,210,207,100,125,145,132,44,154,174,135,138,104,136,19,181,213,228,
    4,138,177,166,222,83,104,144,6,98,186,152,101,108,12,30,64,52,148,45,101,34,18,141,44,141,146,225,65,163,101,95,
    16,196,246,76,74,214,86,151,214,94,23,248,212,234,82,182,78,143,148,14,82,41,36,211,213,245,147,65,201,90,199,116,
    65,1,190,213,117,73,0,93,140,0,104,3,37,239,1,106,225,214,104,16,65,168,211,5,150,202,190,152,40,186,46,1,
    76,53,45,208,84,52,96,149,104,209,90,136,219,156,253,241,215,144,84,230,185,149,9,192,228,228,184,157,55,122,143,231,
    186,86,171,102,64,103,102,30,0,201,151,194,192,214,163,203,18,7,32,50,44,56,18,63,80,47,193,89,19,6,161,106,
    141,115,38,48,212,91,156,150,66,216,8,53,81,205,113,28,34,0,3,117,62,1,6,61,149,151,44,8,128,241,81,232,
    87,219,132,120,19,96,161,4,34,87,148,192,138,136,1,128,17,112,200,24,143,58,58,161,165,61,213,79,204,170,43,45,
    60,57,70,216,8,39,149,32,234,42,202,4,31,197,131,225,40,254,84,138,171,222,69,94,105,106,199,238,169,4,128,50,
    58,84,140,63,118,66,100,39,164,84,204,104,123,244,216,5,31,176,65,215,1,251,4,100,247,88,170,144,217,93,112,132,
    69,116,1,96,113,242,246,244,210,4,0,121,203,141,232,128,6,170,55,0,133,98,3,68,31,88,212,150,51,27,189,27,
    34,23,28,190,42,218,80,237,87,51,245,12,39,74,13,128,74,89,64,80,180,240,3,192,88,14,60,80,137,206,246,173,
    119,229,212,101,84,231,169,8,127,195,117,53,12,14,97,168,69,66,209,152,223,124,169,129,188,81,94,158,38,124,14,167,
    86,74,106,243,52,132,173,27,187,101,252,86,62,185,219,183,184,109,74,243,232,110,154,218,219,169,116,236,126,163,203,112,
    232,126,161,161,61,150,55,158,137,142,68,60,218,135,120,17,39,215,209,190,169,138,80,68,253,168,0,152,102,161,182,106,
    133,118,4,35,157,94,70,136,116,0,238,22,67,123,104,192,144,232,136,97,13,129,46,121,76,15,144,207,219,122,118,219,
    151,111,97,129,244,18,102,200,140,145,207,30,129,59,71,74,71,85,82,175,129,146,98,125,33,227,142,95,46,252,63,13,
    111,166,252,29,191,244,113,85,125,238,101,222,7,227,238,158,217,211,176,70,78,156,243,185,61,108,243,1,112,126,40,134,
    94,51,60,187,10,221,188,19,80,143,217,249,22,120,174,68,237,165,33,207,87,30,228,35,113,134,94,196,215,178,73,235,
    178,133,122,164,211,130,249,11,136,65,141,90,70,249,119,135,137,188,191,144,158,65,167,141,5,70,4,203,232,58,233,114,
    209,125,133,134,80,97,192,224,205,26,16,0,240,148,0,20,37,188,85,194,51,169,30,42,96,62,149,84,41,69,167,119,
    124,109,186,127,229,67,193,77,60,4,200,182,175,15,158,2,144,162,137,39,25,194,199,66,12,102,94,143,134,14,47,146,
    189,197,228,139,17,219,211,165,84,230,242,91,150,220,162,179,60,75,176,176,140,153,83,240,61,107,1,0,216,222,228,95,
    114,192,214,151,19,169,22,204,182,11,237,225,185,37,134,144,32,200,249,29,51,183,30,89,130,224,177,53,107,200,241,141,
    228,108,33,37,35,215,45,25,221,234,13,146,29,105,220,40,108,181,54,8,49,22,44,80,229,164,187,199,163,196,176,119,
    39,141,228,208,36,28,203,218,180,12,134,143,165,50,104,133,105,91,69,135,120,128,29,102,247,184,124,203,24,187,98,61,
    66,30,13,93,50,150,20,120,107,43,198,182,2,216,33,106,101,174,167,177,73,115,131,12,133,53,67,4,81,187,152,121,
    192,116,22,67,98,130,128,247,193,73,38,157,222,16,21,202,99,47,38,60,97,241,141,206,239,204,169,82,12,195,48,225,
    167,228,166,74,198,25,141,36,246,3,9,55,29,70,95,52,26,54,139,178,224,11,50,89,248,105,42,169,44,156,200,50,
    20,157,103,22,76,141,140,19,65,14,255,51,32,187,237,113,197,100,181,38,225,172,250,81,217,216,52,189,105,217,238,91,
    170,129,123,177,132,231,88,194,131,191,160,224,46,19,47,103,226,117,66,142,106,152,33,217,177,193,39,68,132,226,44,88,
    116,130,154,50,224,157,49,166,137,55,235,182,41,161,24,102,74,237,76,83,115,246,155,1,139,75,217,236,153,49,69,135,
    150,240,101,49,35,160,194,48,185,212,47,25,214,135,87,161,209,114,27,36,186,254,151,52,214,135,242,56,194,109,138,91,
    6,120,84,90,13,113,203,60,176,159,155,221,181,255,228,149,84,104,15,44,232,230,247,212,160,188,147,205,113,123,34,53,
    96,120,188,220,106,144,219,99,103,171,49,221,30,63,183,154,213,237,17,116,139,246,237,214,77,221,194,20,185,116,63,161,
    179,158,17,151,229,10,101,109,179,69,20,64,14,13,190,89,120,92,194,101,133,51,148,133,133,59,146,110,33,166,255,210,
    45,195,210,186,114,123,193,249,42,70,95,150,8,6,28,118,51,143,137,89,52,198,103,217,116,124,204,162,5,31,19,124,
    146,169,48,123,44,149,197,116,52,197,16,179,49,134,171,84,160,49,181,76,236,37,163,117,233,158,213,130,230,140,120,20,
    144,143,170,143,202,54,153,197,103,168,22,210,190,101,21,251,153,115,9,93,179,94,227,20,35,243,201,102,62,25,67,60,
    51,254,211,21,137,72,242,158,114,226,68,205,65,60,157,102,186,8,111,114,133,25,225,109,111,109,37,232,103,193,2,108,
    43,177,134,7,68,241,73,175,173,4,30,34,86,135,89,251,109,37,132,87,90,33,247,182,210,185,173,20,194,155,213,154,
    4,132,187,225,210,188,167,44,220,172,96,79,3,46,48,55,220,97,98,223,112,167,211,241,250,17,216,198,157,46,152,221,
    50,26,209,240,224,77,178,208,73,125,203,100,35,185,47,50,192,93,30,53,103,156,43,188,22,40,176,62,177,163,231,2,
    202,94,185,184,80,142,212,140,136,207,143,103,193,124,46,149,25,16,202,189,140,103,89,252,16,142,91,174,229,137,185,216,
    210,1,92,94,88,31,163,33,134,129,121,2,53,36,53,181,197,171,138,161,14,170,189,178,144,145,242,188,228,195,75,14,
    91,76,196,42,61,20,69,237,252,162,27,218,16,181,231,171,66,226,6,52,178,116,228,149,245,2,82,9,74,221,49,102,
    167,195,107,78,220,72,50,110,8,66,20,160,34,167,189,136,158,170,39,33,143,162,73,198,15,80,171,134,185,70,179,12,
    84,89,75,121,132,211,80,249,132,84,167,166,98,166,166,142,37,117,104,144,233,0,166,100,145,20,174,173,156,50,47,169,
    181,96,30,101,177,226,96,234,112,235,217,201,127,119,142,202,112,23,169,174,194,109,252,245,48,93,234,21,78,89,200,245,
    122,167,238,239,40,217,48,97,98,123,58,235,87,26,155,156,225,44,172,5,245,227,40,139,190,129,106,17,201,50,81,233,
    123,17,134,33,124,34,4,177,176,224,126,253,174,92,33,93,94,28,54,233,103,246,145,98,119,235,86,80,204,1,8,101,
    20,159,160,172,211,84,211,116,170,237,134,248,157,100,113,232,210,115,252,3,205,5,250,103,176,75,32,32,68,255,205,32,
    251,33,243,59,193,91,133,85,9,82,184,174,120,128,202,146,36,111,199,237,176,173,183,157,73,189,192,211,222,166,223,81,
    86,79,72,194,47,2,102,203,56,207,70,98,218,59,32,243,44,59,172,126,151,112,52,158,66,45,49,157,55,141,81,79,
    76,191,20,187,43,181,100,174,6,146,182,227,138,34,97,21,135,110,164,16,101,151,207,58,1,135,5,52,179,181,23,158,
    253,17,206,239,220,38,244,216,167,111,189,144,47,12,149,248,72,222,2,230,10,227,45,68,112,190,63,83,111,201,245,232,
    1,233,133,37,52,223,149,253,3,195,229,51,230,99,135,224,251,197,69,253,62,218,33,48,236,115,145,157,191,52,243,129,
    211,227,134,222,92,215,58,237,111,151,29,46,156,90,118,143,133,251,135,225,253,90,62,101,69,142,183,235,24,0,68,42,
    231,10,147,157,35,250,248,184,105,91,135,147,49,13,120,168,216,6,30,193,220,205,166,154,176,127,22,15,23,29,145,104,
    7,188,124,17,157,208,192,240,253,9,188,28,211,3,136,62,50,145,255,38,47,38,97,112,2,58,196,105,197,137,127,155,
    157,58,5,251,71,18,74,198,101,95,75,182,165,113,208,132,244,105,229,141,11,184,91,200,233,253,221,142,117,27,121,206,
    58,102,135,146,216,42,175,23,73,63,142,206,175,25,107,90,78,163,216,211,151,56,250,253,191,24,246,12,199,2,53,127,
    253,145,169,177,122,6,156,214,120,87,41,22,187,93,129,227,5,99,126,163,69,176,160,121,204,237,201,149,16,169,93,167,
    113,141,222,172,115,206,166,11,43,11,39,68,186,136,231,73,180,176,54,150,0,0,0,0,0,0,0,0,40,0,0,0,
    0,0,0,0,0,0,0,10,0,0,0,240,187,192,213,158,16,99,78,160,11,193,194,39,172,74,204,102,44,152,6,51,
    159,83,36,182,75,185,120,236,164,21,126,138,43,35,81,168,88,103,192,85,248,22,101,43,238,176,15,
};
static uint8_t a6_warm_out[4096];
static uint8_t a6_warm_scratch[AURORA6_SCRATCH_TABLES + 4096];
static void a6_warm_run(uint8_t *out, size_t outcap, uint8_t *scratch, size_t scratchcap) {
    static const struct { const uint8_t *s; size_t n; size_t raw; } ws[6] = {
        { a6_warm_stream4, sizeof a6_warm_stream4, 24 },
        { a6_warm_stream2, sizeof a6_warm_stream2, 4096 },
        { a6_warm_stream3, sizeof a6_warm_stream3, 4096 },
        { a6_warm_stream1, sizeof a6_warm_stream1, 4096 },
        { a6_warm_stream5, sizeof a6_warm_stream5, 4096 },
        { a6_warm_stream6, sizeof a6_warm_stream6, 4096 },
    };
    for (int i = 0; i < 2; i++) {
        for (int j = 0; j < 6; j++) {
            size_t need = aurora6_scratch_need(ws[j].s, ws[j].n);
            if (out && scratch && outcap >= ws[j].raw && scratchcap >= need) {
                (void)aurora6_decompress_scratch(ws[j].s, ws[j].n, out, ws[j].raw, scratch, scratchcap);
            } else {
                (void)aurora6_decompress_scratch(ws[j].s, ws[j].n, a6_warm_out, ws[j].raw,
                                                 a6_warm_scratch, sizeof a6_warm_scratch);
            }
        }
    }
}
void aurora6_warm(void) {
    a6_init();
    a6_warm_run(NULL, 0, NULL, 0);
}
void aurora6_warm_bufs(uint8_t *out, size_t outcap, uint8_t *scratch, size_t scratchcap) {
    a6_init();
    a6_warm_run(out, outcap, scratch, scratchcap);
}
