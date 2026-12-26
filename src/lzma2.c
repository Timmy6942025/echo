/* lzma2.c - LZMA-family LZ77 + static rANS context-modeled entropy coder.
 *
 * Block codec 12, profile 54 (opt-in).  The token model is LZMA's: a
 * 12-state machine, four repeat distances with a short-rep code, length
 * (2..273) and distance-slot (0..63) coding, and literal contexts from
 * the previous two bytes (or the rep0 match byte after a match), with
 * the raw contexts clustered into a few rANS tables per block.  The
 * entropy layer is static rANS with per-block context tables (built by
 * the encoder from the final parse and transmitted in the block header)
 * plus a raw bit stream for the uniform high distance bits.  Lengths are
 * split into a short table (2..33 plus escape) and a long table (34..273)
 * to keep rANS quantization loss small; the type, slot and special tables
 * are per-segment so the model follows local statistics.  The encoder
 * parses with a shortest-path DP whose prices are the exact static-model
 * prices of the previous pass, iterating and keeping the smallest actual
 * encoded size; it tries a few configurations and keeps the smallest.
 */
#include "lzma2.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdatomic.h>

#define LZ2_MAXLEN 273
#define LZ2_MINLEN 2
#define LZ2_STATES 12
#define LZ2_NTOK 7
#define LZ2_SLOTS 64
#define LZ2_LEN1 32
#define LZ2_LEN1_SYMS 33
#define LZ2_LEN2_SYMS 240
#define LZ2_NSPECIAL 10
#define LZ2_RANS_L (1u << 23)

#ifndef SC_TYPE
#define SC_TYPE 8
#endif
#ifndef SC_LEN
#define SC_LEN 10
#endif
#ifndef SC_SLOT
#define SC_SLOT 10
#endif
#ifndef SC_SPECIAL
#define SC_SPECIAL 8
#endif
#ifndef SC_ALIGN
#define SC_ALIGN 8
#endif
#ifndef SC_LIT
#define SC_LIT 10
#endif

#define LZ2_MAX_PB 2
#define LZ2_MAX_LENCTX 8
#define LZ2_MAX_LITK 64
#define LZ2_MAX_SEG 4
#define LZ2_LIT_RAW_P 2048
#define LZ2_LIT_RAW_M 2048
#define LZ2_SLOT_CTX 8

static _Thread_local char g_err[64];
const char *lzma2_error(void) { return g_err; }
static void set_err(const char *s) {
    size_t i = 0;
    for (; s[i] && i + 1 < sizeof(g_err); i++) g_err[i] = s[i];
    g_err[i] = 0;
}

/* ------------------------------------------------------------------ */
/* rANS                                                                */
/* ------------------------------------------------------------------ */

typedef struct {
    uint8_t *ptr;
    uint8_t *start;
    uint32_t x;
    int err;
} RansEnc;

static inline void rans_enc_init(RansEnc *e, uint8_t *start, uint8_t *end) {
    e->start = start;
    e->ptr = end;
    e->x = LZ2_RANS_L;
    e->err = 0;
}

static inline void rans_enc_put(RansEnc *e, uint32_t start, uint32_t freq, int scale_bits) {
    uint32_t x = e->x;
    uint32_t xmax = ((LZ2_RANS_L >> scale_bits) << 8) * freq;
    while (x >= xmax) {
        if (e->ptr <= e->start) { e->err = 1; return; }
        *--e->ptr = (uint8_t)x;
        x >>= 8;
    }
    e->x = ((x / freq) << scale_bits) + (x % freq) + start;
}

static inline uint8_t *rans_enc_done(RansEnc *e) {
    uint32_t x = e->x;
    if (e->ptr - e->start < 4) { e->err = 1; return e->ptr; }
    e->ptr -= 4;
    e->ptr[0] = (uint8_t)x;
    e->ptr[1] = (uint8_t)(x >> 8);
    e->ptr[2] = (uint8_t)(x >> 16);
    e->ptr[3] = (uint8_t)(x >> 24);
    return e->ptr;
}

typedef struct {
    const uint8_t *p, *end;
    uint32_t x;
    int err;
} RansDec;

static inline void rans_dec_init(RansDec *d, const uint8_t *p, const uint8_t *end) {
    d->p = p;
    d->end = end;
    d->err = 0;
    d->x = 0;
    if (end - p < 4) { d->err = 1; return; }
    d->x = (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
    d->p = p + 4;
}

static inline __attribute__((always_inline)) uint32_t rans_dec_sym(RansDec *d,
        const uint32_t *tab, int scale_bits) {
    uint32_t x = d->x;
    uint32_t slot = x & ((1u << scale_bits) - 1u);
    uint32_t e = tab[slot];
    uint32_t sym = e >> 23;
    uint32_t f = (e >> 11) & 0xFFFu;
    uint32_t start = e & 0x7FFu;
    x = f * (x >> scale_bits) + slot - start;
    while (x < LZ2_RANS_L) {
        if (d->p >= d->end) { d->err = 1; return 0; }
        x = (x << 8) | *d->p++;
    }
    d->x = x;
    return sym;
}

/* ------------------------------------------------------------------ */
/* Adaptive binary range coder (LZMA-style) for token streams          */
/* ------------------------------------------------------------------ */

typedef struct {
    uint64_t low;
    uint32_t range;
    uint8_t cache;
    uint64_t cache_size;
    uint8_t *buf;
    size_t pos, cap;
    int err;
} RangeEnc;

static void re_init(RangeEnc *e, uint8_t *buf, size_t cap) {
    e->low = 0; e->range = 0xFFFFFFFFu; e->cache = 0; e->cache_size = 1;
    e->buf = buf; e->pos = 0; e->cap = cap; e->err = 0;
}
static inline void re_shift_low(RangeEnc *e) {
    if ((uint32_t)e->low < 0xFF000000u || (uint32_t)(e->low >> 32) != 0) {
        uint8_t temp = e->cache;
        do {
            if (e->pos >= e->cap) { e->err = 1; return; }
            e->buf[e->pos++] = (uint8_t)(temp + (uint8_t)(e->low >> 32));
            temp = 0xFF;
        } while (--e->cache_size != 0);
        e->cache = (uint8_t)((uint32_t)e->low >> 24);
    }
    e->cache_size++;
    e->low = (uint32_t)e->low << 8;
}
static inline void re_bit(RangeEnc *e, uint16_t *prob, int bit) {
    uint32_t bound = (e->range >> 11) * (*prob);
    if (!bit) {
        e->range = bound;
        *prob = (uint16_t)(*prob + ((2048 - *prob) >> 5));
    } else {
        e->low += bound;
        e->range -= bound;
        *prob = (uint16_t)(*prob - (*prob >> 5));
    }
    while (e->range < (1u << 24)) { e->range <<= 8; re_shift_low(e); }
}
static size_t re_finish(RangeEnc *e) {
    for (int i = 0; i < 5; i++) re_shift_low(e);
    return e->err ? 0 : e->pos;
}
static void re_tree(RangeEnc *e, uint16_t *probs, int nbits, uint32_t sym) {
    uint32_t m = 1;
    for (int i = nbits - 1; i >= 0; i--) {
        int bit = (int)((sym >> i) & 1u);
        re_bit(e, &probs[m], bit);
        m = (m << 1) | (uint32_t)bit;
    }
}

typedef struct {
    const uint8_t *p, *end;
    uint32_t range, code;
    int err;
} RangeDec;

static void rd_init(RangeDec *d, const uint8_t *p, const uint8_t *end) {
    d->p = p; d->end = end; d->range = 0xFFFFFFFFu; d->code = 0; d->err = 0;
    if (end - p < 5) { d->err = 1; return; }
    for (int i = 0; i < 5; i++) d->code = (d->code << 8) | *d->p++;
}
static inline __attribute__((always_inline)) int rd_bit(RangeDec *d, uint16_t *prob) {
    uint32_t bound = (d->range >> 11) * (*prob);
    int bit;
    if (d->code < bound) {
        d->range = bound;
        *prob = (uint16_t)(*prob + ((2048 - *prob) >> 5));
        bit = 0;
    } else {
        d->code -= bound;
        d->range -= bound;
        *prob = (uint16_t)(*prob - (*prob >> 5));
        bit = 1;
    }
    if (d->range < (1u << 24)) {
        d->range <<= 8;
        if (d->p < d->end) d->code = (d->code << 8) | *d->p++;
        else { d->code <<= 8; d->err = 1; }
    }
    return bit;
}
static inline __attribute__((always_inline)) uint32_t rd_tree(RangeDec *d, uint16_t *probs, int nbits) {
    uint32_t m = 1;
    for (int i = 0; i < nbits; i++) m = (m << 1) | (uint32_t)rd_bit(d, &probs[m]);
    return m - (1u << nbits);
}
static inline __attribute__((always_inline)) uint32_t rd_tree3(RangeDec *d, uint16_t *p) {
    uint32_t m = 1;
    m = (m << 1) | (uint32_t)rd_bit(d, &p[m]);
    m = (m << 1) | (uint32_t)rd_bit(d, &p[m]);
    m = (m << 1) | (uint32_t)rd_bit(d, &p[m]);
    return m - 8;
}
static inline __attribute__((always_inline)) uint32_t rd_tree6(RangeDec *d, uint16_t *p) {
    uint32_t m = 1;
    m = (m << 1) | (uint32_t)rd_bit(d, &p[m]);
    m = (m << 1) | (uint32_t)rd_bit(d, &p[m]);
    m = (m << 1) | (uint32_t)rd_bit(d, &p[m]);
    m = (m << 1) | (uint32_t)rd_bit(d, &p[m]);
    m = (m << 1) | (uint32_t)rd_bit(d, &p[m]);
    m = (m << 1) | (uint32_t)rd_bit(d, &p[m]);
    return m - 64;
}
static inline __attribute__((always_inline)) uint32_t rd_tree8(RangeDec *d, uint16_t *p) {
    uint32_t m = 1;
    m = (m << 1) | (uint32_t)rd_bit(d, &p[m]);
    m = (m << 1) | (uint32_t)rd_bit(d, &p[m]);
    m = (m << 1) | (uint32_t)rd_bit(d, &p[m]);
    m = (m << 1) | (uint32_t)rd_bit(d, &p[m]);
    m = (m << 1) | (uint32_t)rd_bit(d, &p[m]);
    m = (m << 1) | (uint32_t)rd_bit(d, &p[m]);
    m = (m << 1) | (uint32_t)rd_bit(d, &p[m]);
    m = (m << 1) | (uint32_t)rd_bit(d, &p[m]);
    return m - 256;
}
static inline __attribute__((always_inline)) uint32_t rd_rtree4(RangeDec *d, uint16_t *p) {
    uint32_t m = 1, sym = 0, b;
    b = (uint32_t)rd_bit(d, &p[m]); m = (m << 1) | b; sym |= b;
    b = (uint32_t)rd_bit(d, &p[m]); m = (m << 1) | b; sym |= b << 1;
    b = (uint32_t)rd_bit(d, &p[m]); m = (m << 1) | b; sym |= b << 2;
    b = (uint32_t)rd_bit(d, &p[m]); sym |= b << 3;
    return sym;
}

typedef struct {
    uint16_t isMatch[LZ2_STATES][4];
    uint16_t isRep[LZ2_STATES];
    uint16_t isRepG0[LZ2_STATES];
    uint16_t isRepG1[LZ2_STATES];
    uint16_t isRepG2[LZ2_STATES];
    uint16_t isRep0Long[LZ2_STATES][4];
} TypeModel;

static void tm_init(TypeModel *m) {
    for (int s = 0; s < LZ2_STATES; s++) {
        for (int p = 0; p < 4; p++) { m->isMatch[s][p] = 1024; m->isRep0Long[s][p] = 1024; }
        m->isRep[s] = m->isRepG0[s] = m->isRepG1[s] = m->isRepG2[s] = 1024;
    }
}
static void tm_encode(RangeEnc *e, TypeModel *m, int state, uint32_t ps, int type) {
    re_bit(e, &m->isMatch[state][ps], type != 0);
    if (type == 0) return;
    re_bit(e, &m->isRep[state], type != 6);
    if (type == 6) return;
    if (type <= 2) {
        re_bit(e, &m->isRepG0[state], 0);
        re_bit(e, &m->isRep0Long[state][ps], type == 2);
    } else {
        re_bit(e, &m->isRepG0[state], 1);
        if (type == 3) {
            re_bit(e, &m->isRepG1[state], 0);
        } else {
            re_bit(e, &m->isRepG1[state], 1);
            re_bit(e, &m->isRepG2[state], type == 5);
        }
    }
}
static inline __attribute__((always_inline)) int tm_decode(RangeDec *d, TypeModel *m, int state, uint32_t ps) {
    if (!rd_bit(d, &m->isMatch[state][ps])) return 0;
    if (!rd_bit(d, &m->isRep[state])) return 6;
    if (!rd_bit(d, &m->isRepG0[state])) {
        return rd_bit(d, &m->isRep0Long[state][ps]) ? 2 : 1;
    }
    if (!rd_bit(d, &m->isRepG1[state])) return 3;
    return rd_bit(d, &m->isRepG2[state]) ? 5 : 4;
}

typedef struct {
    uint16_t choice, choice2;
    uint16_t low[4][8], mid[4][8], high[256];
} LenModel;

static void lm_init(LenModel *m) {
    m->choice = m->choice2 = 1024;
    for (int p = 0; p < 4; p++)
        for (int i = 0; i < 8; i++) { m->low[p][i] = 1024; m->mid[p][i] = 1024; }
    for (int i = 0; i < 256; i++) m->high[i] = 1024;
}
static void lm_encode(RangeEnc *e, LenModel *m, uint32_t ps, uint32_t len) {
    uint32_t sym = len - 2;
    if (sym < 8) {
        re_bit(e, &m->choice, 0);
        re_tree(e, m->low[ps], 3, sym);
    } else if (sym < 16) {
        re_bit(e, &m->choice, 1);
        re_bit(e, &m->choice2, 0);
        re_tree(e, m->mid[ps], 3, sym - 8);
    } else {
        re_bit(e, &m->choice, 1);
        re_bit(e, &m->choice2, 1);
        re_tree(e, m->high, 8, sym - 16);
    }
}
static inline __attribute__((always_inline)) uint32_t lm_decode(RangeDec *d, LenModel *m, uint32_t ps) {
    if (!rd_bit(d, &m->choice)) return rd_tree3(d, m->low[ps]) + 2;
    if (!rd_bit(d, &m->choice2)) return rd_tree3(d, m->mid[ps]) + 8 + 2;
    return rd_tree8(d, m->high) + 16 + 2;
}

typedef struct {
    uint16_t slot[4][64];
    uint16_t spec[115];
    uint16_t align[16];
} DistModel;

static void dm_init(DistModel *m) {
    for (int i = 0; i < 4; i++) for (int j = 0; j < 64; j++) m->slot[i][j] = 1024;
    for (int i = 0; i < 115; i++) m->spec[i] = 1024;
    for (int i = 0; i < 16; i++) m->align[i] = 1024;
}
static void re_rtree(RangeEnc *e, uint16_t *probs, int nbits, uint32_t sym) {
    uint32_t m = 1;
    for (int i = 0; i < nbits; i++) {
        int bit = (int)((sym >> i) & 1u);
        re_bit(e, &probs[m], bit);
        m = (m << 1) | (uint32_t)bit;
    }
}
static inline __attribute__((always_inline)) uint32_t rd_rtree(RangeDec *d, uint16_t *probs, int nbits) {
    uint32_t m = 1, sym = 0;
    for (int i = 0; i < nbits; i++) {
        uint32_t bit = (uint32_t)rd_bit(d, &probs[m]);
        m = (m << 1) | bit;
        sym |= bit << i;
    }
    return sym;
}

/* ------------------------------------------------------------------ */
/* Tables                                                              */
/* ------------------------------------------------------------------ */

typedef struct {
    uint16_t freq[256];
    uint16_t start[256];
    uint32_t *tab;   /* decoder only: 1<<scale entries */
} RansTab;

static void rans_norm(const uint32_t *cnt, int n, uint16_t *freq, int scale_bits) {
    uint32_t M = 1u << scale_bits;
    memset(freq, 0, (size_t)n * sizeof(uint16_t));
    uint64_t total = 0;
    for (int i = 0; i < n; i++) total += cnt[i];
    if (!total) { freq[0] = (uint16_t)M; return; }
    uint32_t sum = 0;
    int best = -1;
    for (int i = 0; i < n; i++) {
        if (!cnt[i]) continue;
        uint32_t f = (uint32_t)(((uint64_t)cnt[i] * M + total / 2) / total);
        if (!f) f = 1;
        freq[i] = (uint16_t)f;
        sum += f;
        if (best < 0 || cnt[i] > cnt[best]) best = i;
    }
    while (sum < M) { freq[best]++; sum++; }
    while (sum > M) {
        int bi = -1;
        for (int i = 0; i < n; i++)
            if (freq[i] > 1 && (bi < 0 || freq[i] > freq[bi])) bi = i;
        if (bi < 0) break;
        freq[bi]--;
        sum--;
    }
}

static void rans_starts(RansTab *t, int n) {
    uint32_t s = 0;
    for (int i = 0; i < n; i++) {
        t->start[i] = (uint16_t)s;
        s += t->freq[i];
    }
}

static int rans_build_dec(RansTab *t, int n, int scale_bits) {
    uint32_t M = 1u << scale_bits;
    uint32_t s = 0;
    for (int i = 0; i < n; i++) {
        uint32_t f = t->freq[i];
        if (s + f > M) return -1;
        for (uint32_t k = 0; k < f; k++)
            t->tab[s + k] = ((uint32_t)i << 23) | (f << 11) | s;
        s += f;
    }
    if (s != M) return -1;
    return 0;
}

/* Fixed order-0 model for the serialized table blob (scale 11). */
static const uint16_t g_tabfreq[256] = {
    494, 277, 81, 55, 57, 39, 33, 33, 39, 23, 21, 21, 17, 16, 13, 19,
    20, 16, 12, 12, 17, 10, 8, 9, 8, 8, 7, 8, 8, 7, 8, 8,
    10, 8, 7, 6, 7, 5, 6, 4, 9, 6, 4, 3, 4, 4, 3, 5,
    6, 3, 4, 4, 5, 4, 3, 4, 7, 3, 4, 3, 4, 4, 3, 5,
    12, 4, 3, 3, 4, 6, 3, 3, 4, 4, 2, 3, 3, 3, 3, 2,
    5, 7, 2, 2, 4, 12, 1, 1, 3, 4, 2, 1, 3, 3, 2, 2,
    2, 2, 1, 1, 1, 3, 1, 2, 1, 8, 1, 1, 1, 1, 1, 1,
    1, 1, 2, 1, 1, 2, 1, 1, 2, 2, 1, 1, 1, 3, 3, 6,
    50, 19, 4, 2, 2, 2, 2, 1, 1, 1, 1, 2, 1, 1, 2, 1,
    2, 2, 2, 1, 2, 2, 2, 1, 1, 1, 6, 1, 1, 1, 1, 1,
    3, 1, 2, 2, 1, 2, 1, 2, 1, 1, 1, 1, 1, 1, 2, 2,
    1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 1, 1, 1, 1, 6, 3,
    7, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 1, 1, 1, 1,
    1, 1, 1, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2,
    1, 1, 2, 2, 1, 1, 1, 2, 1, 1, 2, 4, 1, 4, 10, 55,
};
static uint16_t g_tabstart[256];
static uint32_t g_tabtab[2048];
static _Atomic int g_tab_init = 0;

static void tab_model_init(void) {
    if (atomic_load_explicit(&g_tab_init, memory_order_acquire) == 2) return;
    int expected = 0;
    if (atomic_compare_exchange_strong_explicit(&g_tab_init, &expected, 1,
            memory_order_acq_rel, memory_order_acquire)) {
        uint32_t s = 0;
        for (int i = 0; i < 256; i++) {
            g_tabstart[i] = (uint16_t)s;
            uint32_t f = g_tabfreq[i];
            for (uint32_t k = 0; k < f; k++)
                g_tabtab[s + k] = ((uint32_t)i << 23) | (f << 11) | s;
            s += f;
        }
        atomic_store_explicit(&g_tab_init, 2, memory_order_release);
    } else {
        while (atomic_load_explicit(&g_tab_init, memory_order_acquire) != 2) { }
    }
}

static size_t tab_rans_encode(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    tab_model_init();
    RansEnc e;
    rans_enc_init(&e, dst, dst + cap);
    for (size_t i = n; i-- > 0;) {
        uint8_t b = src[i];
        rans_enc_put(&e, g_tabstart[b], g_tabfreq[b], 11);
    }
    uint8_t *p = rans_enc_done(&e);
    if (e.err) return 0;
    size_t len = (size_t)(dst + cap - p);
    memmove(dst, p, len);
    return len;
}

static int tab_rans_decode(const uint8_t *src, size_t clen, uint8_t *dst, size_t n) {
    tab_model_init();
    RansDec d;
    rans_dec_init(&d, src, src + clen);
    if (d.err) return -1;
    for (size_t i = 0; i < n; i++) {
        uint32_t sym = rans_dec_sym(&d, g_tabtab, 11);
        if (d.err) return -1;
        dst[i] = (uint8_t)sym;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Model geometry                                                      */
/* ------------------------------------------------------------------ */

typedef struct {
    int k;
    uint8_t map[LZ2_LIT_RAW_P];
    RansTab *tab;
} LitModel;

typedef struct {
    int lit_kp, lit_km, pb, nseg;
    int nlenctx;
    RansTab *type;      /* nseg * LZ2_STATES */
    RansTab *len_m1;    /* nlenctx */
    RansTab *len_m2;    /* nlenctx */
    RansTab *len_r1;    /* nlenctx */
    RansTab *len_r2;    /* nlenctx */
    RansTab *slot;      /* nseg * LZ2_SLOT_CTX */
    RansTab *special;   /* nseg * LZ2_NSPECIAL */
    RansTab *align;     /* nseg * 1 (16 symbols) */
    LitModel lit_p, lit_m;
} Lz2Tabs;

static int special_size(int slot) { return 1 << ((slot >> 1) - 1); }

static int tabs_alloc(Lz2Tabs *t, int kp, int km, int pb, int nseg, int with_dec) {
    memset(t, 0, sizeof(*t));
    t->lit_kp = kp; t->lit_km = km; t->pb = pb; t->nseg = nseg;
    t->nlenctx = (1 << pb) * 2;
    size_t ntype = (size_t)nseg * LZ2_STATES;
    size_t nslot = (size_t)nseg * LZ2_SLOT_CTX;
    size_t nspec = (size_t)nseg * LZ2_NSPECIAL;
    t->type = calloc(ntype, sizeof(RansTab));
    t->len_m1 = calloc((size_t)t->nlenctx, sizeof(RansTab));
    t->len_m2 = calloc((size_t)t->nlenctx, sizeof(RansTab));
    t->len_r1 = calloc((size_t)t->nlenctx, sizeof(RansTab));
    t->len_r2 = calloc((size_t)t->nlenctx, sizeof(RansTab));
    t->slot = calloc(nslot, sizeof(RansTab));
    t->special = calloc(nspec, sizeof(RansTab));
    t->align = calloc((size_t)nseg, sizeof(RansTab));
    t->lit_p.tab = calloc((size_t)kp, sizeof(RansTab));
    t->lit_m.tab = calloc((size_t)km, sizeof(RansTab));
    t->lit_p.k = kp; t->lit_m.k = km;
    if (!t->type || !t->len_m1 || !t->len_m2 || !t->len_r1 || !t->len_r2 ||
        !t->slot || !t->special || !t->align || !t->lit_p.tab || !t->lit_m.tab) return -1;
    if (with_dec) {
        int ok = 1;
        for (size_t i = 0; i < ntype; i++) { t->type[i].tab = malloc((1u << SC_TYPE) * 4); if (!t->type[i].tab) ok = 0; }
        for (int i = 0; i < t->nlenctx; i++) {
            t->len_m1[i].tab = malloc((1u << SC_LEN) * 4);
            t->len_m2[i].tab = malloc((1u << SC_LEN) * 4);
            t->len_r1[i].tab = malloc((1u << SC_LEN) * 4);
            t->len_r2[i].tab = malloc((1u << SC_LEN) * 4);
            if (!t->len_m1[i].tab || !t->len_m2[i].tab || !t->len_r1[i].tab || !t->len_r2[i].tab) ok = 0;
        }
        for (size_t i = 0; i < nslot; i++) { t->slot[i].tab = malloc((1u << SC_SLOT) * 4); if (!t->slot[i].tab) ok = 0; }
        for (size_t i = 0; i < nspec; i++) { t->special[i].tab = malloc((1u << SC_SPECIAL) * 4); if (!t->special[i].tab) ok = 0; }
        for (int i = 0; i < nseg; i++) { t->align[i].tab = malloc((1u << SC_ALIGN) * 4); if (!t->align[i].tab) ok = 0; }
        for (int i = 0; i < kp; i++) { t->lit_p.tab[i].tab = malloc((1u << SC_LIT) * 4); if (!t->lit_p.tab[i].tab) ok = 0; }
        for (int i = 0; i < km; i++) { t->lit_m.tab[i].tab = malloc((1u << SC_LIT) * 4); if (!t->lit_m.tab[i].tab) ok = 0; }
        if (!ok) return -1;
    }
    return 0;
}

static void tabs_free(Lz2Tabs *t) {
    if (t->type) {
        for (size_t i = 0; i < (size_t)t->nseg * LZ2_STATES; i++) free(t->type[i].tab);
        free(t->type);
    }
    if (t->len_m1) { for (int i = 0; i < t->nlenctx; i++) free(t->len_m1[i].tab); free(t->len_m1); }
    if (t->len_m2) { for (int i = 0; i < t->nlenctx; i++) free(t->len_m2[i].tab); free(t->len_m2); }
    if (t->len_r1) { for (int i = 0; i < t->nlenctx; i++) free(t->len_r1[i].tab); free(t->len_r1); }
    if (t->len_r2) { for (int i = 0; i < t->nlenctx; i++) free(t->len_r2[i].tab); free(t->len_r2); }
    if (t->slot) {
        for (size_t i = 0; i < (size_t)t->nseg * LZ2_SLOT_CTX; i++) free(t->slot[i].tab);
        free(t->slot);
    }
    if (t->special) {
        for (size_t i = 0; i < (size_t)t->nseg * LZ2_NSPECIAL; i++) free(t->special[i].tab);
        free(t->special);
    }
    if (t->align) { for (int i = 0; i < t->nseg; i++) free(t->align[i].tab); free(t->align); }
    if (t->lit_p.tab) { for (int i = 0; i < t->lit_p.k; i++) free(t->lit_p.tab[i].tab); free(t->lit_p.tab); }
    if (t->lit_m.tab) { for (int i = 0; i < t->lit_m.k; i++) free(t->lit_m.tab[i].tab); free(t->lit_m.tab); }
    memset(t, 0, sizeof(*t));
}

/* ------------------------------------------------------------------ */
/* State machine                                                       */
/* ------------------------------------------------------------------ */

static inline int st_literal(int s) { return s < 4 ? 0 : (s < 10 ? s - 3 : s - 6); }
static inline int st_match(int s) { return s < 7 ? 7 : 10; }
static inline int st_rep(int s) { return s < 7 ? 8 : 11; }
static inline int st_shortrep(int s) { return s < 7 ? 9 : 11; }

static inline uint32_t slot_of(uint32_t d) {
    if (d < 4) return d;
    int bits = 31 - __builtin_clz(d);
    return (uint32_t)(bits * 2) + ((d >> (bits - 1)) & 1);
}

static inline int lit_raw_plain(uint32_t p1, uint32_t p2) {
    return (int)((p1 << 3) | (p2 >> 5));
}
static inline int lit_raw_match(uint32_t mb, uint32_t p1) {
    return (int)(((mb >> 2) << 5) | (p1 >> 3));
}

static inline int seg_of(uint32_t pos, uint32_t n, int nseg) {
    if (nseg <= 1) return 0;
    return (int)(((uint64_t)pos * (uint64_t)nseg) / n);
}

/* ------------------------------------------------------------------ */
/* Prices                                                              */
/* ------------------------------------------------------------------ */

static uint16_t g_plog[4097];
static void price_init(void) {
    static _Atomic int state = 0;
    if (atomic_load_explicit(&state, memory_order_acquire) == 2) return;
    int expected = 0;
    if (atomic_compare_exchange_strong_explicit(&state, &expected, 1,
            memory_order_acq_rel, memory_order_acquire)) {
        g_plog[0] = 0;
        for (int i = 1; i <= 4096; i++)
            g_plog[i] = (uint16_t)(log2((double)i) * 16.0 + 0.5);
        atomic_store_explicit(&state, 2, memory_order_release);
    } else {
        while (atomic_load_explicit(&state, memory_order_acquire) != 2) { }
    }
}

static double g_xlogx[65537];
static void xlogx_init(void) {
    static _Atomic int state = 0;
    if (atomic_load_explicit(&state, memory_order_acquire) == 2) return;
    int expected = 0;
    if (atomic_compare_exchange_strong_explicit(&state, &expected, 1,
            memory_order_acq_rel, memory_order_acquire)) {
        g_xlogx[0] = 0;
        for (int i = 1; i <= 65536; i++) g_xlogx[i] = (double)i * log2((double)i);
        atomic_store_explicit(&state, 2, memory_order_release);
    } else {
        while (atomic_load_explicit(&state, memory_order_acquire) != 2) { }
    }
}
static inline double xlogx(uint32_t v) {
    return v <= 65536 ? g_xlogx[v] : (double)v * log2((double)v);
}

static inline uint32_t price_freq(uint16_t freq, int scale_bits) {
    if (!freq) return (uint32_t)scale_bits * 16u;
    return (uint32_t)scale_bits * 16u - g_plog[freq];
}

typedef struct {
    uint16_t type[LZ2_MAX_SEG][LZ2_STATES][LZ2_NTOK];
    uint16_t slot[LZ2_MAX_SEG][LZ2_SLOT_CTX][LZ2_SLOTS];
    uint16_t special[LZ2_MAX_SEG][LZ2_NSPECIAL][64];
    uint16_t align[LZ2_MAX_SEG][16];
    uint16_t len_m1[LZ2_MAX_LENCTX][LZ2_LEN1_SYMS];
    uint16_t len_m2[LZ2_MAX_LENCTX][LZ2_LEN2_SYMS];
    uint16_t len_r1[LZ2_MAX_LENCTX][LZ2_LEN1_SYMS];
    uint16_t len_r2[LZ2_MAX_LENCTX][LZ2_LEN2_SYMS];
    uint16_t *lit_p;
    uint16_t *lit_m;
    int lit_kp, lit_km, pb, nseg, nlenctx;
} Lz2Prices;

static void prices_free(Lz2Prices *p) {
    free(p->lit_p); free(p->lit_m);
    p->lit_p = p->lit_m = NULL;
}

static int prices_alloc(Lz2Prices *p, int kp, int km, int pb, int nseg) {
    memset(p, 0, sizeof(*p));
    p->lit_kp = kp; p->lit_km = km; p->pb = pb; p->nseg = nseg;
    p->nlenctx = (1 << pb) * 2;
    p->lit_p = malloc((size_t)LZ2_LIT_RAW_P * 256 * sizeof(uint16_t));
    p->lit_m = malloc((size_t)LZ2_LIT_RAW_M * 256 * sizeof(uint16_t));
    if (!p->lit_p || !p->lit_m) { prices_free(p); return -1; }
    return 0;
}

static void prices_default(Lz2Prices *p) {
    for (int g = 0; g < LZ2_MAX_SEG; g++) {
        for (int s = 0; s < LZ2_STATES; s++)
            for (int k = 0; k < LZ2_NTOK; k++) p->type[g][s][k] = 64;
        for (int c = 0; c < LZ2_SLOT_CTX; c++)
            for (int s = 0; s < LZ2_SLOTS; s++) p->slot[g][c][s] = 80;
        for (int sl = 0; sl < LZ2_NSPECIAL; sl++) {
            int bits = ((sl + 4) >> 1) - 1;
            for (int r = 0; r < 64; r++) p->special[g][sl][r] = (uint16_t)(bits * 16);
        }
        for (int r = 0; r < 16; r++) p->align[g][r] = 64;
    }
    for (int c = 0; c < LZ2_MAX_LENCTX; c++) {
        for (int l = 0; l < LZ2_LEN1_SYMS; l++) {
            p->len_m1[c][l] = 64; p->len_r1[c][l] = 64;
        }
        for (int l = 0; l < LZ2_LEN2_SYMS; l++) {
            p->len_m2[c][l] = 64; p->len_r2[c][l] = 64;
        }
    }
    for (int i = 0; i < LZ2_LIT_RAW_P * 256; i++) p->lit_p[i] = 128;
    for (int i = 0; i < LZ2_LIT_RAW_M * 256; i++) p->lit_m[i] = 128;
}

static void prices_from_tabs(Lz2Prices *p, const Lz2Tabs *t) {
    p->lit_kp = t->lit_kp; p->lit_km = t->lit_km; p->pb = t->pb;
    p->nseg = t->nseg; p->nlenctx = t->nlenctx;
    for (int g = 0; g < t->nseg; g++) {
        for (int s = 0; s < LZ2_STATES; s++)
            for (int k = 0; k < LZ2_NTOK; k++)
                p->type[g][s][k] = (uint16_t)price_freq(t->type[g * LZ2_STATES + s].freq[k], SC_TYPE);
        for (int c = 0; c < LZ2_SLOT_CTX; c++)
            for (int s = 0; s < LZ2_SLOTS; s++)
                p->slot[g][c][s] = (uint16_t)price_freq(t->slot[g * LZ2_SLOT_CTX + c].freq[s], SC_SLOT);
        for (int sl = 0; sl < LZ2_NSPECIAL; sl++) {
            int n = special_size(sl + 4);
            for (int r = 0; r < n; r++)
                p->special[g][sl][r] = (uint16_t)price_freq(t->special[g * LZ2_NSPECIAL + sl].freq[r], SC_SPECIAL);
        }
        for (int r = 0; r < 16; r++)
            p->align[g][r] = (uint16_t)price_freq(t->align[g].freq[r], SC_ALIGN);
    }
    for (int c = 0; c < p->nlenctx; c++) {
        for (int l = 0; l < LZ2_LEN1_SYMS; l++) {
            p->len_m1[c][l] = (uint16_t)price_freq(t->len_m1[c].freq[l], SC_LEN);
            p->len_r1[c][l] = (uint16_t)price_freq(t->len_r1[c].freq[l], SC_LEN);
        }
        for (int l = 0; l < LZ2_LEN2_SYMS; l++) {
            p->len_m2[c][l] = (uint16_t)price_freq(t->len_m2[c].freq[l], SC_LEN);
            p->len_r2[c][l] = (uint16_t)price_freq(t->len_r2[c].freq[l], SC_LEN);
        }
    }
    for (int r = 0; r < LZ2_LIT_RAW_P; r++) {
        int tp = t->lit_p.map[r];
        for (int b = 0; b < 256; b++)
            p->lit_p[r * 256 + b] = (uint16_t)price_freq(t->lit_p.tab[tp].freq[b], SC_LIT);
    }
    for (int r = 0; r < LZ2_LIT_RAW_M; r++) {
        int tm = t->lit_m.map[r];
        for (int b = 0; b < 256; b++)
            p->lit_m[r * 256 + b] = (uint16_t)price_freq(t->lit_m.tab[tm].freq[b], SC_LIT);
    }
}

/* ------------------------------------------------------------------ */
/* Match finder: binary tree over 4-byte prefixes (BT4) + short heads  */
/* ------------------------------------------------------------------ */

#define LZ2_HASH_MAX 23

typedef struct {
    uint32_t *son;
    uint32_t *head;
    uint32_t *head2;
    uint32_t *head3;
    const uint8_t *src;
    size_t n;
    int hb;
} Finder;

static inline uint32_t fh4(const uint8_t *p, int hb) {
    uint32_t v;
    memcpy(&v, p, 4);
    return (v * 2654435761u) >> (32 - hb);
}

static inline uint32_t match_len(const uint8_t *a, const uint8_t *b, uint32_t lim) {
    uint32_t l = 0;
    while (l + 8 <= lim) {
        uint64_t x, y;
        memcpy(&x, a + l, 8);
        memcpy(&y, b + l, 8);
        uint64_t diff = x ^ y;
        if (diff) return l + (uint32_t)(__builtin_ctzll(diff) >> 3);
        l += 8;
    }
    while (l < lim && a[l] == b[l]) l++;
    return l;
}

static int finder_init(Finder *f, const uint8_t *src, size_t n) {
    f->src = src; f->n = n;
    int hb = 20;
    while (hb < LZ2_HASH_MAX && ((size_t)1 << hb) < n) hb++;
    f->hb = hb;
    f->son = malloc((n ? 2 * n : 2) * sizeof(uint32_t));
    f->head = malloc(((size_t)1 << hb) * sizeof(uint32_t));
    f->head2 = malloc(65536 * sizeof(uint32_t));
    f->head3 = malloc(65536 * sizeof(uint32_t));
    if (!f->son || !f->head || !f->head2 || !f->head3) {
        free(f->son); free(f->head); free(f->head2); free(f->head3);
        f->son = f->head = f->head2 = f->head3 = NULL;
        return -1;
    }
    memset(f->head, 0xFF, ((size_t)1 << hb) * sizeof(uint32_t));
    memset(f->head2, 0xFF, 65536 * sizeof(uint32_t));
    memset(f->head3, 0xFF, 65536 * sizeof(uint32_t));
    return 0;
}

static void finder_free(Finder *f) {
    free(f->son); free(f->head); free(f->head2); free(f->head3);
    f->son = f->head = f->head2 = f->head3 = NULL;
}

static void finder_reset(Finder *f) {
    memset(f->head, 0xFF, ((size_t)1 << f->hb) * sizeof(uint32_t));
    memset(f->head2, 0xFF, 65536 * sizeof(uint32_t));
    memset(f->head3, 0xFF, 65536 * sizeof(uint32_t));
}

static int bt4_find(Finder *f, uint32_t pos, uint32_t *lens, uint32_t *dists,
                    int maxp, int depth, uint32_t nice) {
    if ((size_t)pos + 4 > f->n) return 0;
    uint32_t h = fh4(f->src + pos, f->hb);
    uint32_t cur = f->head[h];
    f->head[h] = pos;
    uint32_t *son = f->son;
    uint32_t *n0 = &son[2 * (size_t)pos];
    uint32_t *n1 = n0 + 1;
    *n0 = 0xFFFFFFFFu;
    *n1 = 0xFFFFFFFFu;
    uint32_t *ptr0 = n1;
    uint32_t *ptr1 = n0;
    uint32_t len0 = 0, len1 = 0;
    uint32_t maxlen = (uint32_t)(f->n - pos);
    if (maxlen > LZ2_MAXLEN) maxlen = LZ2_MAXLEN;
    (void)nice;
    const uint8_t *s = f->src;
    uint32_t best = 0;
    int np = 0;
    int linked = 0;
    while (cur != 0xFFFFFFFFu && depth-- > 0) {
        uint32_t len = len0 < len1 ? len0 : len1;
        while (len < maxlen && s[cur + len] == s[pos + len]) len++;
        if (len > best) {
            best = len;
            if (np < maxp) { lens[np] = len; dists[np] = pos - cur; np++; }
            else { lens[maxp - 1] = len; dists[maxp - 1] = pos - cur; }
        }
        if (len >= maxlen) {
            *ptr1 = son[2 * (size_t)cur];
            *ptr0 = son[2 * (size_t)cur + 1];
            linked = 1;
            break;
        }
        if (s[cur + len] < s[pos + len]) {
            *ptr1 = cur;
            ptr1 = &son[2 * (size_t)cur + 1];
            cur = *ptr1;
            len1 = len;
        } else {
            *ptr0 = cur;
            ptr0 = &son[2 * (size_t)cur];
            cur = *ptr0;
            len0 = len;
        }
    }
    if (!linked) { *ptr0 = 0xFFFFFFFFu; *ptr1 = 0xFFFFFFFFu; }
    {
        uint32_t h2 = ((uint32_t)s[pos] | ((uint32_t)s[pos + 1] << 8)) & 0xFFFFu;
        uint32_t c2 = f->head2[h2];
        f->head2[h2] = pos;
        if (c2 != 0xFFFFFFFFu) {
            uint32_t l = match_len(s + c2, s + pos, maxlen);
            if (l >= 2 && np < maxp - 2) { lens[np] = l; dists[np] = pos - c2; np++; }
        }
        uint32_t h3 = (((uint32_t)s[pos] | ((uint32_t)s[pos + 1] << 8) |
                        ((uint32_t)s[pos + 2] << 16)) * 2654435761u) >> 16;
        uint32_t c3 = f->head3[h3];
        f->head3[h3] = pos;
        if (c3 != 0xFFFFFFFFu) {
            uint32_t l = match_len(s + c3, s + pos, maxlen);
            if (l >= 3 && np < maxp - 2) { lens[np] = l; dists[np] = pos - c3; np++; }
        }
    }
    if (np > 1) {
        for (int i = 1; i < np; i++) {
            uint32_t l = lens[i], d = dists[i];
            int j = i - 1;
            while (j >= 0 && (lens[j] > l || (lens[j] == l && dists[j] < d))) {
                lens[j + 1] = lens[j]; dists[j + 1] = dists[j]; j--;
            }
            lens[j + 1] = l; dists[j + 1] = d;
        }
        uint32_t tl[64], td[64];
        uint32_t mind = 0xFFFFFFFFu;
        int k = 0;
        for (int i = np - 1; i >= 0; i--) {
            if (dists[i] < mind) {
                mind = dists[i];
                tl[k] = lens[i]; td[k] = dists[i]; k++;
            }
        }
        for (int i = 0; i < k; i++) {
            lens[i] = tl[k - 1 - i];
            dists[i] = td[k - 1 - i];
        }
        np = k;
    }
    return np;
}

static inline void finder_insert(Finder *f, uint32_t pos) {
    uint32_t l[4], d[4];
    bt4_find(f, pos, l, d, 4, 16, 16);
}

static inline int find_frontier(Finder *f, uint32_t pos, uint32_t *lens, uint32_t *dists,
                                int maxp, int depth, uint32_t nice) {
    return bt4_find(f, pos, lens, dists, maxp, depth, nice);
}

/* ------------------------------------------------------------------ */
/* Tokens and counts                                                   */
/* ------------------------------------------------------------------ */

typedef struct {
    uint32_t dist;
    uint16_t len;
    uint8_t type;
} Tok;

typedef struct {
    uint32_t type[LZ2_MAX_SEG][LZ2_STATES][LZ2_NTOK];
    uint32_t slot[LZ2_MAX_SEG][LZ2_SLOT_CTX][LZ2_SLOTS];
    uint32_t special[LZ2_MAX_SEG][LZ2_NSPECIAL][64];
    uint32_t align[LZ2_MAX_SEG][16];
    uint32_t len_m1[LZ2_MAX_LENCTX][LZ2_LEN1_SYMS];
    uint32_t len_m2[LZ2_MAX_LENCTX][LZ2_LEN2_SYMS];
    uint32_t len_r1[LZ2_MAX_LENCTX][LZ2_LEN1_SYMS];
    uint32_t len_r2[LZ2_MAX_LENCTX][LZ2_LEN2_SYMS];
    uint32_t *lit_p;
    uint32_t *lit_m;
    int lit_kp, lit_km, pb, nseg, nlenctx;
} Lz2Counts;

static int counts_alloc(Lz2Counts *c, int kp, int km, int pb, int nseg) {
    memset(c, 0, sizeof(*c));
    c->lit_kp = kp; c->lit_km = km; c->pb = pb; c->nseg = nseg;
    c->nlenctx = (1 << pb) * 2;
    c->lit_p = calloc((size_t)LZ2_LIT_RAW_P * 256, sizeof(uint32_t));
    c->lit_m = calloc((size_t)LZ2_LIT_RAW_M * 256, sizeof(uint32_t));
    if (!c->lit_p || !c->lit_m) { free(c->lit_p); free(c->lit_m); return -1; }
    return 0;
}

static void counts_free(Lz2Counts *c) { free(c->lit_p); free(c->lit_m); c->lit_p = c->lit_m = NULL; }

static void counts_zero(Lz2Counts *c) {
    memset(c->type, 0, sizeof(c->type));
    memset(c->slot, 0, sizeof(c->slot));
    memset(c->special, 0, sizeof(c->special));
    memset(c->align, 0, sizeof(c->align));
    memset(c->len_m1, 0, sizeof(c->len_m1));
    memset(c->len_m2, 0, sizeof(c->len_m2));
    memset(c->len_r1, 0, sizeof(c->len_r1));
    memset(c->len_r2, 0, sizeof(c->len_r2));
    memset(c->lit_p, 0, (size_t)LZ2_LIT_RAW_P * 256 * sizeof(uint32_t));
    memset(c->lit_m, 0, (size_t)LZ2_LIT_RAW_M * 256 * sizeof(uint32_t));
}

static void collect_counts(const uint8_t *src, const Tok *toks, size_t ntok,
                           Lz2Counts *c, uint32_t n) {
    uint32_t pos = 0;
    int state = 0;
    uint32_t rep[4] = {0, 0, 0, 0};
    int pb = c->pb, nseg = c->nseg;
    int seg = 0;
    for (size_t i = 0; i < ntok; i++) {
        const Tok *t = &toks[i];
        while (seg + 1 < nseg && pos >= (uint32_t)(((uint64_t)(seg + 1) * n) / nseg)) seg++;
        uint32_t ps = pos & ((1u << pb) - 1u);
        c->type[seg][state][t->type]++;
        if (t->type == 0) {
            uint32_t p1 = pos ? src[pos - 1] : 0;
            uint32_t p2 = pos > 1 ? src[pos - 2] : 0;
            int matched = (state >= 7 && rep[0] < pos);
            if (matched) {
                uint32_t mb = src[pos - rep[0] - 1];
                c->lit_m[lit_raw_match(mb, p1) * 256 + src[pos]]++;
            } else {
                c->lit_p[lit_raw_plain(p1, p2) * 256 + src[pos]]++;
            }
            pos++;
            state = st_literal(state);
        } else if (t->type == 1) {
            pos++;
            state = st_shortrep(state);
        } else if (t->type <= 5) {
            int r = t->type - 2;
            int lenctx = (int)ps * 2 + (state >= 7 ? 1 : 0);
            int l = t->len - 2;
            if (l < LZ2_LEN1) c->len_r1[lenctx][l]++;
            else { c->len_r1[lenctx][LZ2_LEN1]++; c->len_r2[lenctx][l - LZ2_LEN1]++; }
            uint32_t tmp = rep[r];
            for (int k = r; k > 0; k--) rep[k] = rep[k - 1];
            rep[0] = tmp;
            pos += t->len;
            state = st_rep(state);
        } else {
            int lenctx = (int)ps * 2 + (state >= 7 ? 1 : 0);
            int l = t->len - 2;
            if (l < LZ2_LEN1) c->len_m1[lenctx][l]++;
            else { c->len_m1[lenctx][LZ2_LEN1]++; c->len_m2[lenctx][l - LZ2_LEN1]++; }
            uint32_t d = t->dist - 1;
            uint32_t sl = slot_of(d);
            int lenb = l < LZ2_SLOT_CTX ? l : LZ2_SLOT_CTX - 1;
            c->slot[seg][lenb][sl]++;
            if (sl >= 4 && sl < 14) {
                int bits = (int)(sl >> 1) - 1;
                uint32_t base = (2u | (sl & 1u)) << bits;
                c->special[seg][sl - 4][d - base]++;
            } else if (sl >= 14) {
                int bits = (int)(sl >> 1) - 1;
                uint32_t base = (2u | (sl & 1u)) << bits;
                c->align[seg][(d - base) & 15]++;
            }
            for (int k = 3; k > 0; k--) rep[k] = rep[k - 1];
            rep[0] = d;
            pos += t->len;
            state = st_match(state);
        }
    }
}

/* ------------------------------------------------------------------ */
/* Literal context clustering                                          */
/* ------------------------------------------------------------------ */

static double ent_counts(const uint32_t *c, int n) {
    uint64_t T = 0;
    double s = 0;
    for (int i = 0; i < n; i++) {
        if (c[i]) { T += c[i]; s += xlogx(c[i]); }
    }
    return T ? xlogx((uint32_t)T) - s : 0.0;
}

typedef struct { uint16_t sym; uint32_t cnt; } Pair;

static void cluster_lits(const uint32_t *raw, int nraw, int k, uint8_t *map, uint32_t *out) {
    uint32_t tot[LZ2_LIT_RAW_P];
    int order[LZ2_LIT_RAW_P];
    int nz = 0;
    Pair *pairs = malloc((size_t)nraw * 256 * sizeof(Pair));
    uint16_t *npair = malloc((size_t)nraw * sizeof(uint16_t));
    if (!pairs || !npair) { free(pairs); free(npair); return; }
    for (int r = 0; r < nraw; r++) {
        uint64_t s = 0;
        int np = 0;
        const uint32_t *d = raw + (size_t)r * 256;
        for (int b = 0; b < 256; b++) {
            if (d[b]) {
                pairs[(size_t)r * 256 + np].sym = (uint16_t)b;
                pairs[(size_t)r * 256 + np].cnt = d[b];
                np++;
                s += d[b];
            }
        }
        npair[r] = (uint16_t)np;
        tot[r] = (uint32_t)s;
        if (s) order[nz++] = r;
    }
    for (int i = 1; i < nz; i++) {
        int v = order[i], j = i - 1;
        while (j >= 0 && tot[order[j]] < tot[v]) { order[j + 1] = order[j]; j--; }
        order[j + 1] = v;
    }
    memset(out, 0, (size_t)k * 256 * sizeof(uint32_t));
    double *S = calloc((size_t)k, sizeof(double));
    uint32_t *T = calloc((size_t)k, sizeof(uint32_t));
    if (!S || !T) { free(S); free(T); free(pairs); free(npair); return; }
    int ncl = 0;
    for (int i = 0; i < nz; i++) {
        int r = order[i];
        const Pair *pr = pairs + (size_t)r * 256;
        int np = npair[r];
        uint32_t Tr = tot[r];
        int best = -1;
        double bestd = 1e30;
        if (ncl < k) {
            best = ncl++;
        } else {
            for (int j = 0; j < ncl; j++) {
                uint32_t *c = out + j * 256;
                double ds = 0;
                for (int q = 0; q < np; q++) {
                    int b = pr[q].sym;
                    uint32_t d = pr[q].cnt;
                    ds += xlogx(c[b] + d) - xlogx(c[b]);
                }
                double delta = xlogx(T[j] + Tr) - xlogx(T[j]) - ds;
                if (delta < bestd) { bestd = delta; best = j; }
            }
        }
        uint32_t *c = out + best * 256;
        double ds = 0;
        for (int q = 0; q < np; q++) {
            int b = pr[q].sym;
            uint32_t d = pr[q].cnt;
            ds += xlogx(c[b] + d) - xlogx(c[b]);
            c[b] += d;
        }
        S[best] += ds;
        T[best] += Tr;
        map[r] = (uint8_t)best;
    }
    for (int r = 0; r < nraw; r++) if (!tot[r]) map[r] = 0;
    for (int it = 0; it < 3; it++) {
        int moved = 0;
        for (int oi = 0; oi < nz; oi++) {
            int r = order[oi];
            const Pair *pr = pairs + (size_t)r * 256;
            int np = npair[r];
            uint32_t Tr = tot[r];
            int cur = map[r];
            uint32_t *cc = out + cur * 256;
            double ds = 0;
            for (int q = 0; q < np; q++) {
                int b = pr[q].sym;
                uint32_t d = pr[q].cnt;
                ds += xlogx(cc[b]) - xlogx(cc[b] - d);
                cc[b] -= d;
            }
            S[cur] -= ds;
            T[cur] -= Tr;
            int best = cur;
            double bestd = 1e30;
            for (int j = 0; j < ncl; j++) {
                uint32_t *c = out + j * 256;
                double d2 = 0;
                for (int q = 0; q < np; q++) {
                    int b = pr[q].sym;
                    uint32_t d = pr[q].cnt;
                    d2 += xlogx(c[b] + d) - xlogx(c[b]);
                }
                double delta = xlogx(T[j] + Tr) - xlogx(T[j]) - d2;
                if (delta < bestd) { bestd = delta; best = j; }
            }
            uint32_t *bc = out + best * 256;
            double d3 = 0;
            for (int q = 0; q < np; q++) {
                int b = pr[q].sym;
                uint32_t d = pr[q].cnt;
                d3 += xlogx(bc[b] + d) - xlogx(bc[b]);
                bc[b] += d;
            }
            S[best] += d3;
            T[best] += Tr;
            if (best != cur) moved++;
            map[r] = (uint8_t)best;
        }
        if (!moved) break;
    }
    free(S); free(T); free(pairs); free(npair);
}

static void build_tabs(Lz2Tabs *t, const Lz2Counts *c) {
    for (int g = 0; g < t->nseg; g++) {
        for (int s = 0; s < LZ2_STATES; s++)
            rans_norm(c->type[g][s], LZ2_NTOK, t->type[g * LZ2_STATES + s].freq, SC_TYPE);
        for (int i = 0; i < LZ2_SLOT_CTX; i++)
            rans_norm(c->slot[g][i], LZ2_SLOTS, t->slot[g * LZ2_SLOT_CTX + i].freq, SC_SLOT);
        for (int sl = 0; sl < LZ2_NSPECIAL; sl++)
            rans_norm(c->special[g][sl], special_size(sl + 4),
                      t->special[g * LZ2_NSPECIAL + sl].freq, SC_SPECIAL);
        rans_norm(c->align[g], 16, t->align[g].freq, SC_ALIGN);
    }
    for (int i = 0; i < t->nlenctx; i++) {
        rans_norm(c->len_m1[i], LZ2_LEN1_SYMS, t->len_m1[i].freq, SC_LEN);
        rans_norm(c->len_m2[i], LZ2_LEN2_SYMS, t->len_m2[i].freq, SC_LEN);
        rans_norm(c->len_r1[i], LZ2_LEN1_SYMS, t->len_r1[i].freq, SC_LEN);
        rans_norm(c->len_r2[i], LZ2_LEN2_SYMS, t->len_r2[i].freq, SC_LEN);
    }
    uint32_t *cl = malloc((size_t)(t->lit_kp > t->lit_km ? t->lit_kp : t->lit_km) * 256 * sizeof(uint32_t));
    if (!cl) return;
    cluster_lits(c->lit_p, LZ2_LIT_RAW_P, t->lit_kp, t->lit_p.map, cl);
    for (int i = 0; i < t->lit_kp; i++)
        rans_norm(cl + (size_t)i * 256, 256, t->lit_p.tab[i].freq, SC_LIT);
    cluster_lits(c->lit_m, LZ2_LIT_RAW_M, t->lit_km, t->lit_m.map, cl);
    for (int i = 0; i < t->lit_km; i++)
        rans_norm(cl + (size_t)i * 256, 256, t->lit_m.tab[i].freq, SC_LIT);
    free(cl);
    for (int g = 0; g < t->nseg; g++) {
        for (int s = 0; s < LZ2_STATES; s++) rans_starts(&t->type[g * LZ2_STATES + s], LZ2_NTOK);
        for (int i = 0; i < LZ2_SLOT_CTX; i++) rans_starts(&t->slot[g * LZ2_SLOT_CTX + i], LZ2_SLOTS);
        for (int sl = 0; sl < LZ2_NSPECIAL; sl++)
            rans_starts(&t->special[g * LZ2_NSPECIAL + sl], special_size(sl + 4));
        rans_starts(&t->align[g], 16);
    }
    for (int i = 0; i < t->nlenctx; i++) {
        rans_starts(&t->len_m1[i], LZ2_LEN1_SYMS);
        rans_starts(&t->len_m2[i], LZ2_LEN2_SYMS);
        rans_starts(&t->len_r1[i], LZ2_LEN1_SYMS);
        rans_starts(&t->len_r2[i], LZ2_LEN2_SYMS);
    }
    for (int i = 0; i < t->lit_kp; i++) rans_starts(&t->lit_p.tab[i], 256);
    for (int i = 0; i < t->lit_km; i++) rans_starts(&t->lit_m.tab[i], 256);
}

/* ------------------------------------------------------------------ */
/* Raw bit stream                                                      */
/* ------------------------------------------------------------------ */

typedef struct {
    uint8_t *buf;
    size_t cap, len;
    uint64_t acc;
    int nbits;
    int err;
} BitW;

static void bw_init(BitW *w, uint8_t *buf, size_t cap) {
    w->buf = buf; w->cap = cap; w->len = 0; w->acc = 0; w->nbits = 0; w->err = 0;
}
static inline void bw_put(BitW *w, uint32_t v, int n) {
    if (n <= 0) return;
    w->acc = (w->acc << n) | (v & ((1u << n) - 1u));
    w->nbits += n;
    while (w->nbits >= 8) {
        w->nbits -= 8;
        if (w->len >= w->cap) { w->err = 1; return; }
        w->buf[w->len++] = (uint8_t)(w->acc >> w->nbits);
    }
}
static size_t bw_finish(BitW *w) {
    if (w->nbits > 0) {
        if (w->len >= w->cap) { w->err = 1; return w->len; }
        w->buf[w->len++] = (uint8_t)(w->acc << (8 - w->nbits));
        w->nbits = 0;
    }
    return w->len;
}

typedef struct {
    const uint8_t *p, *end;
    uint64_t acc;
    int nbits;
    int err;
} BitR;

static void br_init(BitR *r, const uint8_t *p, const uint8_t *end) {
    r->p = p; r->end = end; r->acc = 0; r->nbits = 0; r->err = 0;
}
static inline uint32_t br_get(BitR *r, int n) {
    if (n <= 0) return 0;
    if (r->nbits < n) {
        if (r->p + 4 <= r->end) {
            uint32_t v = ((uint32_t)r->p[0] << 24) | ((uint32_t)r->p[1] << 16) |
                         ((uint32_t)r->p[2] << 8) | (uint32_t)r->p[3];
            r->acc = (r->acc << 32) | v;
            r->p += 4;
            r->nbits += 32;
        } else {
            while (r->nbits < n) {
                if (r->p >= r->end) { r->err = 1; return 0; }
                r->acc = (r->acc << 8) | *r->p++;
                r->nbits += 8;
            }
        }
    }
    r->nbits -= n;
    return (uint32_t)((r->acc >> r->nbits) & ((1ull << n) - 1ull));
}

/* ------------------------------------------------------------------ */
/* Token encoding (rANS streams + raw bits)                            */
/* ------------------------------------------------------------------ */

typedef struct {
    RansEnc type, len_m1, len_m2, len_r1, len_r2, slot, special, align, lit;
    BitW raw;
} Lz2Streams;

typedef struct {
    uint8_t *buf[10];
    size_t cap[10];
    size_t len[10];
} TokScratch;

static int scratch_ensure(TokScratch *sc, size_t n, int grow) {
    static const size_t frac[10] = {2, 2, 1, 1, 1, 2, 1, 1, 3, 8};
    for (int i = 0; i < 10; i++) {
        size_t want;
        if (grow) want = sc->cap[i] * 2 + 4096;
        else if (sc->len[i]) want = sc->len[i] + sc->len[i] / 4 + 1024;
        else want = n * frac[i] / 10 + 4096;
        if (want > sc->cap[i]) {
            uint8_t *nb = realloc(sc->buf[i], want);
            if (!nb) return -1;
            sc->buf[i] = nb;
            sc->cap[i] = want;
        }
    }
    return 0;
}

static void scratch_free(TokScratch *sc) {
    for (int i = 0; i < 10; i++) { free(sc->buf[i]); sc->buf[i] = NULL; }
    memset(sc, 0, sizeof(*sc));
}

/* Returns 1 on success, 0 on stream overflow (retry with grow=1), -1 on OOM. */
static int encode_tokens(const uint8_t *src, const Tok *toks, size_t ntok,
                         const Lz2Tabs *t, uint8_t *out, size_t cap,
                         size_t *stream_len, uint32_t n, TokScratch *sc, int flags) {
    size_t cap_type = sc->cap[0];
    size_t cap_lm1 = sc->cap[1], cap_lm2 = sc->cap[2];
    size_t cap_lr1 = sc->cap[3], cap_lr2 = sc->cap[4];
    size_t cap_slot = sc->cap[5], cap_spec = sc->cap[6], cap_align = sc->cap[7];
    size_t cap_lit = sc->cap[8];
    size_t cap_raw = sc->cap[9];
    uint8_t *b_type = sc->buf[0];
    uint8_t *b_lm1 = sc->buf[1];
    uint8_t *b_lm2 = sc->buf[2];
    uint8_t *b_lr1 = sc->buf[3];
    uint8_t *b_lr2 = sc->buf[4];
    uint8_t *b_slot = sc->buf[5];
    uint8_t *b_spec = sc->buf[6];
    uint8_t *b_align = sc->buf[7];
    uint8_t *b_lit = sc->buf[8];
    uint8_t *b_raw = sc->buf[9];

    Lz2Streams s;
    rans_enc_init(&s.type, b_type, b_type + cap_type);
    rans_enc_init(&s.len_m1, b_lm1, b_lm1 + cap_lm1);
    rans_enc_init(&s.len_m2, b_lm2, b_lm2 + cap_lm2);
    rans_enc_init(&s.len_r1, b_lr1, b_lr1 + cap_lr1);
    rans_enc_init(&s.len_r2, b_lr2, b_lr2 + cap_lr2);
    rans_enc_init(&s.slot, b_slot, b_slot + cap_slot);
    rans_enc_init(&s.special, b_spec, b_spec + cap_spec);
    rans_enc_init(&s.align, b_align, b_align + cap_align);
    rans_enc_init(&s.lit, b_lit, b_lit + cap_lit);
    bw_init(&s.raw, b_raw, cap_raw);

    uint8_t *st_arr = malloc(ntok ? ntok : 1);
    uint32_t *rep0_arr = malloc((ntok ? ntok : 1) * sizeof(uint32_t));
    if (!st_arr || !rep0_arr) { free(st_arr); free(rep0_arr); return -1; }

    int pb = t->pb, nseg = t->nseg;
    RangeEnc re_type, re_lm, re_lr, re_slot, re_spec, re_align;
    TypeModel tm;
    LenModel lmm, lrm;
    DistModel dm;
    if (flags & 1) { re_init(&re_type, b_type, cap_type); tm_init(&tm); }
    if (flags & 2) {
        re_init(&re_lm, b_lm1, cap_lm1); re_init(&re_lr, b_lr1, cap_lr1);
        lm_init(&lmm); lm_init(&lrm);
    }
    if (flags & 4) re_init(&re_slot, b_slot, cap_slot);
    if (flags & 8) re_init(&re_spec, b_spec, cap_spec);
    if (flags & 16) re_init(&re_align, b_align, cap_align);
    if (flags & 28) dm_init(&dm);
    {
        uint32_t q = 0;
        int st = 0;
        uint32_t rp[4] = {0, 0, 0, 0};
        for (size_t i = 0; i < ntok; i++) {
            const Tok *tk = &toks[i];
            st_arr[i] = (uint8_t)st;
            rep0_arr[i] = rp[0];
            uint32_t ps0 = q & ((1u << pb) - 1u);
            if (flags & 1) tm_encode(&re_type, &tm, st, ps0, tk->type);
            if (flags & 2) {
                if (tk->type >= 2 && tk->type <= 5) lm_encode(&re_lr, &lrm, ps0, tk->len);
                else if (tk->type == 6) lm_encode(&re_lm, &lmm, ps0, tk->len);
            }
            if (tk->type == 0) {
                st = st_literal(st);
                q++;
            } else if (tk->type == 1) {
                st = st_shortrep(st);
                q++;
            } else if (tk->type <= 5) {
                int r = tk->type - 2;
                uint32_t tmp = rp[r];
                for (int k = r; k > 0; k--) rp[k] = rp[k - 1];
                rp[0] = tmp;
                st = st_rep(st);
                q += tk->len;
            } else {
                uint32_t d = tk->dist - 1;
                uint32_t sl = slot_of(d);
                if (flags & 4) {
                    int lps = tk->len < 6 ? (int)tk->len - 2 : 3;
                    re_tree(&re_slot, dm.slot[lps], 6, sl);
                }
                if (sl >= 4 && sl < 14) {
                    int bits = (int)(sl >> 1) - 1;
                    uint32_t base = (2u | (sl & 1u)) << bits;
                    if (flags & 8) {
                        int off = (int)(base - sl);
                        re_rtree(&re_spec, dm.spec + off, bits, d - base);
                    }
                } else if (sl >= 14) {
                    int bits = (int)(sl >> 1) - 1;
                    uint32_t base = (2u | (sl & 1u)) << bits;
                    bw_put(&s.raw, (d - base) >> 4, bits - 4);
                    if (flags & 16) re_rtree(&re_align, dm.align, 4, (d - base) & 15);
                }
                for (int k = 3; k > 0; k--) rp[k] = rp[k - 1];
                rp[0] = d;
                st = st_match(st);
                q += tk->len;
            }
        }
    }
    {
        uint32_t q = (uint32_t)n;
        int seg = nseg - 1;
        for (size_t i = ntok; i-- > 0;) {
            const Tok *tk = &toks[i];
            q -= tk->len;
            while (seg > 0 && q < (uint32_t)(((uint64_t)seg * n) / nseg)) seg--;
            int st = st_arr[i];
            uint32_t ps = q & ((1u << pb) - 1u);
            if (!(flags & 1))
                rans_enc_put(&s.type, t->type[seg * LZ2_STATES + st].start[tk->type],
                             t->type[seg * LZ2_STATES + st].freq[tk->type], SC_TYPE);
            if (tk->type == 0) {
                uint32_t p1 = q ? src[q - 1] : 0;
                uint32_t p2 = q > 1 ? src[q - 2] : 0;
                int matched = (st >= 7 && rep0_arr[i] < q);
                if (matched) {
                    uint32_t mb = src[q - rep0_arr[i] - 1];
                    int raw = lit_raw_match(mb, p1);
                    int ctx = t->lit_m.map[raw];
                    rans_enc_put(&s.lit, t->lit_m.tab[ctx].start[src[q]],
                                 t->lit_m.tab[ctx].freq[src[q]], SC_LIT);
                } else {
                    int raw = lit_raw_plain(p1, p2);
                    int ctx = t->lit_p.map[raw];
                    rans_enc_put(&s.lit, t->lit_p.tab[ctx].start[src[q]],
                                 t->lit_p.tab[ctx].freq[src[q]], SC_LIT);
                }
            } else if (tk->type == 1) {
                /* shortrep */
            } else if (tk->type <= 5) {
                int lenctx = (int)ps * 2 + (st >= 7 ? 1 : 0);
                int l = tk->len - 2;
                if (!(flags & 2)) {
                    if (l < LZ2_LEN1) {
                        rans_enc_put(&s.len_r1, t->len_r1[lenctx].start[l],
                                     t->len_r1[lenctx].freq[l], SC_LEN);
                    } else {
                        rans_enc_put(&s.len_r1, t->len_r1[lenctx].start[LZ2_LEN1],
                                     t->len_r1[lenctx].freq[LZ2_LEN1], SC_LEN);
                        rans_enc_put(&s.len_r2, t->len_r2[lenctx].start[l - LZ2_LEN1],
                                     t->len_r2[lenctx].freq[l - LZ2_LEN1], SC_LEN);
                    }
                }
            } else {
                int lenctx = (int)ps * 2 + (st >= 7 ? 1 : 0);
                int l = tk->len - 2;
                if (!(flags & 2)) {
                    if (l < LZ2_LEN1) {
                        rans_enc_put(&s.len_m1, t->len_m1[lenctx].start[l],
                                     t->len_m1[lenctx].freq[l], SC_LEN);
                    } else {
                        rans_enc_put(&s.len_m1, t->len_m1[lenctx].start[LZ2_LEN1],
                                     t->len_m1[lenctx].freq[LZ2_LEN1], SC_LEN);
                        rans_enc_put(&s.len_m2, t->len_m2[lenctx].start[l - LZ2_LEN1],
                                     t->len_m2[lenctx].freq[l - LZ2_LEN1], SC_LEN);
                    }
                }
                uint32_t d = tk->dist - 1;
                uint32_t sl = slot_of(d);
                int lenb = l < LZ2_SLOT_CTX ? l : LZ2_SLOT_CTX - 1;
                if (!(flags & 4))
                    rans_enc_put(&s.slot, t->slot[seg * LZ2_SLOT_CTX + lenb].start[sl],
                                 t->slot[seg * LZ2_SLOT_CTX + lenb].freq[sl], SC_SLOT);
                if (sl >= 4 && sl < 14) {
                    int bits = (int)(sl >> 1) - 1;
                    uint32_t base = (2u | (sl & 1u)) << bits;
                    uint32_t rem = d - base;
                    if (!(flags & 8))
                        rans_enc_put(&s.special, t->special[seg * LZ2_NSPECIAL + sl - 4].start[rem],
                                     t->special[seg * LZ2_NSPECIAL + sl - 4].freq[rem], SC_SPECIAL);
                } else if (sl >= 14) {
                    int bits = (int)(sl >> 1) - 1;
                    uint32_t base = (2u | (sl & 1u)) << bits;
                    uint32_t lo = (d - base) & 15;
                    if (!(flags & 16))
                        rans_enc_put(&s.align, t->align[seg].start[lo], t->align[seg].freq[lo], SC_ALIGN);
                }
            }
        }
    }
    free(st_arr); free(rep0_arr);

    uint8_t *p_type, *p_lm1, *p_lm2, *p_lr1, *p_lr2;
    size_t len_type, len_lm1, len_lm2, len_lr1, len_lr2;
    if (flags & 1) {
        len_type = re_finish(&re_type);
        if (re_type.err) return 0;
        p_type = b_type;
    } else {
        p_type = rans_enc_done(&s.type);
        len_type = (size_t)(b_type + cap_type - p_type);
    }
    if (flags & 2) {
        len_lm1 = re_finish(&re_lm);
        len_lr1 = re_finish(&re_lr);
        if (re_lm.err || re_lr.err) return 0;
        p_lm1 = b_lm1; p_lr1 = b_lr1;
        len_lm2 = 0; len_lr2 = 0;
        p_lm2 = b_lm2; p_lr2 = b_lr2;
    } else {
        p_lm1 = rans_enc_done(&s.len_m1);
        p_lm2 = rans_enc_done(&s.len_m2);
        p_lr1 = rans_enc_done(&s.len_r1);
        p_lr2 = rans_enc_done(&s.len_r2);
        len_lm1 = (size_t)(b_lm1 + cap_lm1 - p_lm1);
        len_lm2 = (size_t)(b_lm2 + cap_lm2 - p_lm2);
        len_lr1 = (size_t)(b_lr1 + cap_lr1 - p_lr1);
        len_lr2 = (size_t)(b_lr2 + cap_lr2 - p_lr2);
    }
    uint8_t *p_slot, *p_spec, *p_align;
    size_t len_slot, len_spec, len_align;
    if (flags & 4) { len_slot = re_finish(&re_slot); if (re_slot.err) return 0; p_slot = b_slot; }
    else { p_slot = rans_enc_done(&s.slot); len_slot = (size_t)(b_slot + cap_slot - p_slot); }
    if (flags & 8) { len_spec = re_finish(&re_spec); if (re_spec.err) return 0; p_spec = b_spec; }
    else { p_spec = rans_enc_done(&s.special); len_spec = (size_t)(b_spec + cap_spec - p_spec); }
    if (flags & 16) { len_align = re_finish(&re_align); if (re_align.err) return 0; p_align = b_align; }
    else { p_align = rans_enc_done(&s.align); len_align = (size_t)(b_align + cap_align - p_align); }
    uint8_t *p_lit = rans_enc_done(&s.lit);
    size_t raw_len = bw_finish(&s.raw);
    if (s.type.err || s.len_m1.err || s.len_m2.err || s.len_r1.err || s.len_r2.err ||
        s.slot.err || s.special.err || s.align.err || s.lit.err || s.raw.err) {
        return 0;
    }
    size_t lens[10];
    lens[0] = len_type;
    lens[1] = len_lm1;
    lens[2] = len_lm2;
    lens[3] = len_lr1;
    lens[4] = len_lr2;
    lens[5] = len_slot;
    lens[6] = len_spec;
    lens[7] = len_align;
    lens[8] = (size_t)(b_lit + cap_lit - p_lit);
    lens[9] = raw_len;
    size_t total = 0;
    for (int i = 0; i < 10; i++) total += lens[i];
    if (total > cap) return 0;
    uint8_t *o = out;
    memcpy(o, p_type, lens[0]); o += lens[0];
    memcpy(o, p_lm1, lens[1]); o += lens[1];
    memcpy(o, p_lm2, lens[2]); o += lens[2];
    memcpy(o, p_lr1, lens[3]); o += lens[3];
    memcpy(o, p_lr2, lens[4]); o += lens[4];
    memcpy(o, p_slot, lens[5]); o += lens[5];
    memcpy(o, p_spec, lens[6]); o += lens[6];
    memcpy(o, p_align, lens[7]); o += lens[7];
    memcpy(o, p_lit, lens[8]); o += lens[8];
    memcpy(o, b_raw, lens[9]); o += lens[9];
    for (int i = 0; i < 10; i++) { stream_len[i] = lens[i]; sc->len[i] = lens[i]; }
    return 1;
}

/* ------------------------------------------------------------------ */
/* Table serialization                                                 */
/* ------------------------------------------------------------------ */

static int put_tab(uint8_t *dst, size_t cap, size_t *pos, const RansTab *t, int nsym) {
    int nb = (nsym + 7) / 8;
    if (*pos + (size_t)nb > cap) return -1;
    uint8_t *bm = dst + *pos;
    memset(bm, 0, (size_t)nb);
    for (int i = 0; i < nsym; i++)
        if (t->freq[i]) bm[i >> 3] |= (uint8_t)(1u << (i & 7));
    *pos += (size_t)nb;
    for (int i = 0; i < nsym; i++) {
        uint32_t f = t->freq[i];
        if (!f) continue;
        if (f < 128) {
            if (*pos + 1 > cap) return -1;
            dst[(*pos)++] = (uint8_t)f;
        } else {
            if (*pos + 2 > cap) return -1;
            dst[(*pos)++] = (uint8_t)(0x80 | (f >> 8));
            dst[(*pos)++] = (uint8_t)(f & 0xFF);
        }
    }
    return 0;
}

static int get_tab(const uint8_t *src, size_t len, size_t *pos, RansTab *t,
                   int nsym, int scale_bits) {
    int nb = (nsym + 7) / 8;
    if (*pos + (size_t)nb > len) return -1;
    const uint8_t *bm = src + *pos;
    *pos += (size_t)nb;
    memset(t->freq, 0, (size_t)nsym * sizeof(uint16_t));
    uint32_t sum = 0;
    for (int i = 0; i < nsym; i++) {
        if (!(bm[i >> 3] & (1u << (i & 7)))) continue;
        if (*pos >= len) return -1;
        uint32_t b = src[(*pos)++];
        uint32_t f;
        if (b & 0x80) {
            if (*pos >= len) return -1;
            f = ((b & 0x7F) << 8) | src[(*pos)++];
        } else {
            f = b;
        }
        if (f == 0 || f > (1u << scale_bits)) return -1;
        t->freq[i] = (uint16_t)f;
        sum += f;
    }
    if (sum != (1u << scale_bits)) return -1;
    return 0;
}

static int put_map(uint8_t *dst, size_t cap, size_t *pos, const uint8_t *map, int nraw, int k) {
    int bits = k <= 16 ? 4 : 6;
    size_t bytes = (size_t)nraw * bits / 8;
    if (*pos + bytes > cap) return -1;
    uint8_t *o = dst + *pos;
    memset(o, 0, bytes);
    if (bits == 4) {
        for (int i = 0; i < nraw; i += 2)
            o[i / 2] = (uint8_t)((map[i] & 15) | ((map[i + 1] & 15) << 4));
    } else {
        for (int i = 0; i < nraw; i += 4) {
            uint32_t v = (uint32_t)(map[i] & 63) | ((uint32_t)(map[i + 1] & 63) << 6) |
                         ((uint32_t)(map[i + 2] & 63) << 12) | ((uint32_t)(map[i + 3] & 63) << 18);
            o[i / 4 * 3] = (uint8_t)v;
            o[i / 4 * 3 + 1] = (uint8_t)(v >> 8);
            o[i / 4 * 3 + 2] = (uint8_t)(v >> 16);
        }
    }
    *pos += bytes;
    return 0;
}

static int get_map(const uint8_t *src, size_t len, size_t *pos, uint8_t *map, int nraw, int k) {
    int bits = k <= 16 ? 4 : 6;
    size_t bytes = (size_t)nraw * bits / 8;
    if (*pos + bytes > len) return -1;
    const uint8_t *o = src + *pos;
    if (bits == 4) {
        for (int i = 0; i < nraw; i += 2) {
            uint8_t b = o[i / 2];
            map[i] = b & 15;
            map[i + 1] = b >> 4;
        }
    } else {
        for (int i = 0; i < nraw; i += 4) {
            uint32_t v = (uint32_t)o[i / 4 * 3] | ((uint32_t)o[i / 4 * 3 + 1] << 8) |
                         ((uint32_t)o[i / 4 * 3 + 2] << 16);
            map[i] = (uint8_t)(v & 63);
            map[i + 1] = (uint8_t)((v >> 6) & 63);
            map[i + 2] = (uint8_t)((v >> 12) & 63);
            map[i + 3] = (uint8_t)((v >> 18) & 63);
        }
    }
    *pos += bytes;
    for (int i = 0; i < nraw; i++) if (map[i] >= k) return -1;
    return 0;
}

/* ------------------------------------------------------------------ */
/* Encoder: greedy seed + DP parse                                     */
/* ------------------------------------------------------------------ */

typedef struct {
    int lit_kp, lit_km, pb, nseg;
    int depth, nice, iters;
} Lz2Cfg;

typedef struct {
    uint32_t cost;
    uint32_t dist;
    uint32_t rep[4];
    uint16_t len;
    uint8_t type;
    uint8_t state;
} DpNode;

#define DP_RING 512
#define DPN(q) (&dp[(q) & (DP_RING - 1)])
#define DP_INF 0xFFFFFFFFu

typedef struct {
    Tok *v;
    size_t n, cap;
} TokVec;

static int tokvec_push(TokVec *tv, uint32_t dist, uint16_t len, uint8_t type) {
    if (tv->n == tv->cap) {
        size_t nc = tv->cap ? tv->cap * 2 : 1024;
        Tok *nv = realloc(tv->v, nc * sizeof(Tok));
        if (!nv) return -1;
        tv->v = nv;
        tv->cap = nc;
    }
    tv->v[tv->n].dist = dist;
    tv->v[tv->n].len = len;
    tv->v[tv->n].type = type;
    tv->n++;
    return 0;
}

static size_t greedy_parse(const uint8_t *src, size_t n, const Lz2Cfg *cfg,
                           Finder *f, TokVec *tv) {
    finder_reset(f);
    uint32_t rep[4] = {0, 0, 0, 0};
    uint32_t pos = 0;
    tv->n = 0;
    while (pos < n) {
        uint32_t lens[32], dists[32];
        int np = find_frontier(f, pos, lens, dists, 32, cfg->depth, (uint32_t)cfg->nice);
        uint32_t blen = np ? lens[np - 1] : 0;
        uint32_t bdist = np ? dists[np - 1] : 0;
        uint32_t rep_len = 0;
        int rep_idx = 0;
        for (int r = 0; r < 4; r++) {
            if (rep[r] >= pos) continue;
            uint32_t lim = (uint32_t)(n - pos);
            if (lim > LZ2_MAXLEN) lim = LZ2_MAXLEN;
            uint32_t l = match_len(src + pos - rep[r] - 1, src + pos, lim);
            if (l >= 2 && l > rep_len) { rep_len = l; rep_idx = r; }
        }
        if (rep_len >= 2 && rep_len >= blen) {
            if (tokvec_push(tv, 0, (uint16_t)rep_len, (uint8_t)(2 + rep_idx))) return 0;
            uint32_t tmp = rep[rep_idx];
            for (int k = rep_idx; k > 0; k--) rep[k] = rep[k - 1];
            rep[0] = tmp;
            for (uint32_t i = 1; i < rep_len; i++) finder_insert(f, pos + i);
            pos += rep_len;
        } else if (blen >= 3) {
            if (tokvec_push(tv, bdist, (uint16_t)blen, 6)) return 0;
            for (int k = 3; k > 0; k--) rep[k] = rep[k - 1];
            rep[0] = bdist - 1;
            for (uint32_t i = 1; i < blen; i++) finder_insert(f, pos + i);
            pos += blen;
        } else {
            if (tokvec_push(tv, 0, 1, 0)) return 0;
            pos++;
        }
    }
    return tv->n;
}

static size_t dp_parse(const uint8_t *src, size_t n, const Lz2Cfg *cfg,
                       Finder *f, const Lz2Prices *pr, TokVec *tv,
                       uint32_t *rdist, uint16_t *rmeta) {
    DpNode *dp = malloc(DP_RING * sizeof(DpNode));
    if (!dp) return 0;
    for (int i = 0; i < DP_RING; i++) dp[i].cost = DP_INF;
    DPN(0)->cost = 0;
    DPN(0)->state = 0;
    DPN(0)->rep[0] = DPN(0)->rep[1] = DPN(0)->rep[2] = DPN(0)->rep[3] = 0;
    finder_reset(f);
    int pb = cfg->pb, nseg = cfg->nseg;
    int depth = cfg->depth;
    uint32_t nice = (uint32_t)cfg->nice;
    int seg = 0;
    for (uint32_t q = 0; q < n; q++) {
        while (seg + 1 < nseg && q >= (uint32_t)(((uint64_t)(seg + 1) * n) / nseg)) seg++;
        DpNode *cq = DPN(q);
        if (cq->cost == DP_INF) { finder_insert(f, q); continue; }
        uint32_t cost = cq->cost;
        int st = cq->state;
        uint32_t rq[4] = {cq->rep[0], cq->rep[1], cq->rep[2], cq->rep[3]};
        if (q) {
            rdist[q] = cq->dist;
            rmeta[q] = (uint16_t)(cq->len | ((uint16_t)cq->type << 9) |
                                  ((uint16_t)(cq->type >= 2 && cq->type <= 5 ? cq->type - 2 : 0) << 12));
        }
        uint32_t ps = q & ((1u << pb) - 1u);
        int lenctx = (int)ps * 2 + (st >= 7 ? 1 : 0);
        {
            uint32_t p1 = q ? src[q - 1] : 0;
            uint32_t p2 = q > 1 ? src[q - 2] : 0;
            int matched = (st >= 7 && rq[0] < q);
            uint32_t lp;
            if (matched) {
                uint32_t mb = src[q - rq[0] - 1];
                lp = pr->lit_m[lit_raw_match(mb, p1) * 256 + src[q]];
            } else {
                lp = pr->lit_p[lit_raw_plain(p1, p2) * 256 + src[q]];
            }
            uint32_t nc = cost + pr->type[seg][st][0] + lp;
            DpNode *t = DPN(q + 1);
            if (nc < t->cost) {
                t->cost = nc; t->dist = 0; t->len = 1; t->type = 0;
                t->state = (uint8_t)st_literal(st);
                t->rep[0] = rq[0]; t->rep[1] = rq[1]; t->rep[2] = rq[2]; t->rep[3] = rq[3];
            }
        }
        if (rq[0] < q && src[q - rq[0] - 1] == src[q]) {
            uint32_t nc = cost + pr->type[seg][st][1];
            DpNode *t = DPN(q + 1);
            if (nc < t->cost) {
                t->cost = nc; t->dist = 0; t->len = 1; t->type = 1;
                t->state = (uint8_t)st_shortrep(st);
                t->rep[0] = rq[0]; t->rep[1] = rq[1]; t->rep[2] = rq[2]; t->rep[3] = rq[3];
            }
        }
        for (int r = 0; r < 4; r++) {
            if (rq[r] >= q) continue;
            uint32_t lim = (uint32_t)(n - q);
            if (lim > LZ2_MAXLEN) lim = LZ2_MAXLEN;
            uint32_t l = match_len(src + q - rq[r] - 1, src + q, lim);
            if (l < 2) continue;
            uint32_t nrep[4];
            nrep[0] = rq[r];
            for (int k = 1; k <= r; k++) nrep[k] = rq[k - 1];
            for (int k = r + 1; k < 4; k++) nrep[k] = rq[k];
            uint32_t base = cost + pr->type[seg][st][2 + r];
            for (uint32_t L = 2; L <= l; L++) {
                int ll = (int)L - 2;
                uint32_t lc = pr->len_r1[lenctx][ll < LZ2_LEN1 ? ll : LZ2_LEN1];
                if (ll >= LZ2_LEN1) lc += pr->len_r2[lenctx][ll - LZ2_LEN1];
                uint32_t nc = base + lc;
                DpNode *t = DPN(q + L);
                if (nc < t->cost) {
                    t->cost = nc; t->dist = 0; t->len = (uint16_t)L;
                    t->type = (uint8_t)(2 + r);
                    t->state = (uint8_t)st_rep(st);
                    t->rep[0] = nrep[0]; t->rep[1] = nrep[1]; t->rep[2] = nrep[2]; t->rep[3] = nrep[3];
                }
            }
        }
        {
            uint32_t lens[64], dists[64];
            int np = find_frontier(f, q, lens, dists, 64, depth, nice);
            uint32_t prev = 1;
            for (int i = 0; i < np; i++) {
                uint32_t L0 = lens[i], d = dists[i];
                uint32_t dd = d - 1;
                uint32_t sl = slot_of(dd);
                uint32_t extra = 0;
                if (sl >= 4) {
                    int bits = (int)(sl >> 1) - 1;
                    uint32_t base = (2u | (sl & 1u)) << bits;
                    uint32_t rem = dd - base;
                    if (sl < 14) extra = pr->special[seg][sl - 4][rem];
                    else extra = pr->align[seg][rem & 15] + (uint32_t)(bits - 4) * 16u;
                }
                uint32_t nrep[4] = {dd, rq[0], rq[1], rq[2]};
                uint32_t base = cost + pr->type[seg][st][6] + extra;
                for (uint32_t L = prev + 1; L <= L0; L++) {
                    int ll = (int)L - 2;
                    int lenb = ll < LZ2_SLOT_CTX ? ll : LZ2_SLOT_CTX - 1;
                    uint32_t lc = pr->len_m1[lenctx][ll < LZ2_LEN1 ? ll : LZ2_LEN1];
                    if (ll >= LZ2_LEN1) lc += pr->len_m2[lenctx][ll - LZ2_LEN1];
                    uint32_t nc = base + lc + pr->slot[seg][lenb][sl];
                    DpNode *t = DPN(q + L);
                    if (nc < t->cost) {
                        t->cost = nc; t->dist = d; t->len = (uint16_t)L; t->type = 6;
                        t->state = (uint8_t)st_match(st);
                        t->rep[0] = nrep[0]; t->rep[1] = nrep[1]; t->rep[2] = nrep[2]; t->rep[3] = nrep[3];
                    }
                }
                prev = L0;
            }
        }
        cq->cost = DP_INF;
    }
    {
        DpNode *t = DPN((uint32_t)n);
        rdist[n] = t->dist;
        rmeta[n] = (uint16_t)(t->len | ((uint16_t)t->type << 9) |
                              ((uint16_t)(t->type >= 2 && t->type <= 5 ? t->type - 2 : 0) << 12));
    }
    size_t nt = 0;
    {
        uint32_t q = (uint32_t)n;
        while (q > 0) { q -= (rmeta[q] & 511); nt++; }
    }
    tv->n = 0;
    if (tv->cap < nt) {
        Tok *nv = realloc(tv->v, nt * sizeof(Tok));
        if (!nv) { free(dp); return 0; }
        tv->v = nv;
        tv->cap = nt;
    }
    {
        uint32_t q = (uint32_t)n;
        size_t k = nt;
        while (q > 0) {
            uint16_t m = rmeta[q];
            uint32_t len = m & 511;
            uint8_t type = (uint8_t)((m >> 9) & 7);
            uint32_t qq = q - len;
            Tok *tk = &tv->v[--k];
            tk->len = (uint16_t)len;
            tk->type = type;
            tk->dist = (type == 6) ? rdist[q] : 0;
            q = qq;
        }
    }
    tv->n = nt;
    free(dp);
    return nt;
}

/* ------------------------------------------------------------------ */
/* Block encode                                                        */
/* ------------------------------------------------------------------ */

static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int serialize_tables(uint8_t *tbuf, size_t *tpos_out, const Lz2Tabs *tabs, int flags) {
    size_t tpos = 0;
    int ok = 1;
    for (int g = 0; g < tabs->nseg && ok; g++) {
        if (!(flags & 1))
            for (int s = 0; s < LZ2_STATES && ok; s++)
                ok = put_tab(tbuf, 131072, &tpos, &tabs->type[g * LZ2_STATES + s], LZ2_NTOK) == 0;
        if (!(flags & 4))
            for (int i = 0; i < LZ2_SLOT_CTX && ok; i++)
                ok = put_tab(tbuf, 131072, &tpos, &tabs->slot[g * LZ2_SLOT_CTX + i], LZ2_SLOTS) == 0;
        if (!(flags & 8))
            for (int sl = 0; sl < LZ2_NSPECIAL && ok; sl++)
                ok = put_tab(tbuf, 131072, &tpos, &tabs->special[g * LZ2_NSPECIAL + sl], special_size(sl + 4)) == 0;
        if (!(flags & 16))
            ok = ok && put_tab(tbuf, 131072, &tpos, &tabs->align[g], 16) == 0;
    }
    if (!(flags & 2)) {
        for (int i = 0; i < tabs->nlenctx && ok; i++) {
            ok = put_tab(tbuf, 131072, &tpos, &tabs->len_m1[i], LZ2_LEN1_SYMS) == 0;
            ok = ok && put_tab(tbuf, 131072, &tpos, &tabs->len_m2[i], LZ2_LEN2_SYMS) == 0;
            ok = ok && put_tab(tbuf, 131072, &tpos, &tabs->len_r1[i], LZ2_LEN1_SYMS) == 0;
            ok = ok && put_tab(tbuf, 131072, &tpos, &tabs->len_r2[i], LZ2_LEN2_SYMS) == 0;
        }
    }
    if (ok) ok = put_map(tbuf, 131072, &tpos, tabs->lit_p.map, LZ2_LIT_RAW_P, tabs->lit_kp) == 0;
    if (ok) ok = put_map(tbuf, 131072, &tpos, tabs->lit_m.map, LZ2_LIT_RAW_M, tabs->lit_km) == 0;
    for (int i = 0; i < tabs->lit_kp && ok; i++)
        ok = put_tab(tbuf, 131072, &tpos, &tabs->lit_p.tab[i], 256) == 0;
    for (int i = 0; i < tabs->lit_km && ok; i++)
        ok = put_tab(tbuf, 131072, &tpos, &tabs->lit_m.tab[i], 256) == 0;
    if (!ok || tpos > 131072) return -1;
    *tpos_out = tpos;
    return 0;
}

static size_t encode_cfg(const uint8_t *src, size_t n, uint8_t *dst, size_t cap,
                         const Lz2Cfg *cfg) {
    Finder f;
    if (finder_init(&f, src, n) != 0) return 0;
    TokVec tv = {NULL, 0, 0};
    uint32_t *rdist = malloc((n + 1) * sizeof(uint32_t));
    uint16_t *rmeta = malloc((n + 1) * sizeof(uint16_t));
    Lz2Prices *pr = malloc(sizeof(Lz2Prices));
    Lz2Tabs tabs;
    Lz2Counts cnt;
    memset(&tabs, 0, sizeof(tabs));
    memset(&cnt, 0, sizeof(cnt));
    memset(pr, 0, sizeof(*pr));
    size_t best_sz = 0;
    uint8_t *scratch = NULL;
    size_t scratch_cap = 0;
    uint8_t *tbuf = NULL, *tcomp = NULL;
    uint8_t *tcomp_buf[5] = {NULL, NULL, NULL, NULL, NULL};
    TokScratch sc;
    memset(&sc, 0, sizeof(sc));
    if (!rdist || !rmeta || prices_alloc(pr, cfg->lit_kp, cfg->lit_km, cfg->pb, cfg->nseg) != 0 ||
        tabs_alloc(&tabs, cfg->lit_kp, cfg->lit_km, cfg->pb, cfg->nseg, 0) != 0 ||
        counts_alloc(&cnt, cfg->lit_kp, cfg->lit_km, cfg->pb, cfg->nseg) != 0) goto done;
    prices_default(pr);

    if (greedy_parse(src, n, cfg, &f, &tv) == 0) goto done;
    collect_counts(src, tv.v, tv.n, &cnt, (uint32_t)n);
    build_tabs(&tabs, &cnt);
    prices_from_tabs(pr, &tabs);

    for (int it = 0; it < cfg->iters; it++) {
        if (dp_parse(src, n, cfg, &f, pr, &tv, rdist, rmeta) == 0) goto done;
        counts_zero(&cnt);
        collect_counts(src, tv.v, tv.n, &cnt, (uint32_t)n);
        build_tabs(&tabs, &cnt);
        size_t hdr = 60;
        if (!tbuf) { tbuf = malloc(131072); if (!tbuf) goto done; }
        if (!tcomp) { tcomp = malloc(131072); if (!tcomp) goto done; }
        size_t tulen[8], tclen[8];
        int tflags[8];
        int nt = 0;
        for (int f = 0; f < 4; f++) {
            if (serialize_tables(tbuf, &tulen[nt], &tabs, f) != 0) goto done;
            if (!tcomp_buf[nt]) { tcomp_buf[nt] = malloc(131072); if (!tcomp_buf[nt]) goto done; }
            tclen[nt] = tab_rans_encode(tbuf, tulen[nt], tcomp_buf[nt], 131072);
            if (!tclen[nt]) goto done;
            tflags[nt] = f;
            nt++;
        }
        uint8_t *sbuf = dst + hdr;
        size_t scap = cap > hdr ? cap - hdr : 0;
        size_t best_total = 0;
        int best_flags = 0;
        int best_ti = 0;
        for (int ti = 0; ti < nt; ti++) {
            size_t slen[10];
            int enc_ok = 0;
            for (int attempt = 0; attempt < 6; attempt++) {
                if (scratch_ensure(&sc, n, attempt > 0) != 0) goto done;
                int r = encode_tokens(src, tv.v, tv.n, &tabs, sbuf, scap, slen, (uint32_t)n, &sc, tflags[ti]);
                if (r == 1) { enc_ok = 1; break; }
                if (r < 0) goto done;
            }
            if (!enc_ok) continue;
            size_t total = hdr + tclen[ti];
            for (int i = 0; i < 10; i++) total += slen[i];
            if (total > cap) continue;
            if (best_total == 0 || total < best_total) { best_total = total; best_flags = tflags[ti]; best_ti = ti; }
        }
        if (!best_total) goto done;
        {
            int f2 = best_flags | 28;
            size_t ulen2, clen2;
            if (serialize_tables(tbuf, &ulen2, &tabs, f2) != 0) goto done;
            if (!tcomp_buf[4]) { tcomp_buf[4] = malloc(131072); if (!tcomp_buf[4]) goto done; }
            clen2 = tab_rans_encode(tbuf, ulen2, tcomp_buf[4], 131072);
            if (!clen2) goto done;
            size_t slen[10];
            int enc_ok = 0;
            for (int attempt = 0; attempt < 6; attempt++) {
                if (scratch_ensure(&sc, n, attempt > 0) != 0) goto done;
                int r = encode_tokens(src, tv.v, tv.n, &tabs, sbuf, scap, slen, (uint32_t)n, &sc, f2);
                if (r == 1) { enc_ok = 1; break; }
                if (r < 0) goto done;
            }
            if (enc_ok) {
                size_t total = hdr + clen2;
                for (int i = 0; i < 10; i++) total += slen[i];
                if (total <= cap && total < best_total) {
                    best_total = total; best_flags = f2; best_ti = 4;
                    tulen[4] = ulen2; tclen[4] = clen2;
                }
            }
        }
        size_t table_ulen = tulen[best_ti];
        size_t table_clen = tclen[best_ti];
        size_t slen[10];
        int enc_ok = 0;
        for (int attempt = 0; attempt < 6; attempt++) {
            if (scratch_ensure(&sc, n, attempt > 0) != 0) goto done;
            int r = encode_tokens(src, tv.v, tv.n, &tabs, sbuf, scap, slen, (uint32_t)n, &sc, best_flags);
            if (r == 1) { enc_ok = 1; break; }
            if (r < 0) goto done;
        }
        if (!enc_ok) goto done;
        size_t total = hdr + table_clen;
        for (int i = 0; i < 10; i++) total += slen[i];
        if (total > cap) goto done;
        dst[0] = 5;
        dst[1] = (uint8_t)cfg->lit_kp;
        dst[2] = (uint8_t)cfg->lit_km;
        dst[3] = (uint8_t)(cfg->pb | ((best_flags & 3) << 2) | (cfg->nseg << 4) | ((best_flags & 4) ? 0x80 : 0));
        dst[4] = (uint8_t)(((best_flags & 8) ? 1 : 0) | ((best_flags & 16) ? 2 : 0));
        dst[5] = dst[6] = dst[7] = 0;
        put32(dst + 8, (uint32_t)n);
        put32(dst + 12, (uint32_t)table_ulen);
        put32(dst + 16, (uint32_t)table_clen);
        for (int i = 0; i < 10; i++) put32(dst + 20 + 4 * i, (uint32_t)slen[i]);
        memmove(dst + hdr + table_clen, sbuf, total - hdr - table_clen);
        memcpy(dst + hdr, tcomp_buf[best_ti], table_clen);
        if (getenv("LZ2_STATS")) {
            size_t nl=0, nml=0, nm=0, nr=0, ns=0;
            uint32_t qq=0; int st=0; uint32_t rp[4]={0,0,0,0};
            for (size_t i=0;i<tv.n;i++) {
                const Tok *tk=&tv.v[i];
                if (tk->type==0) { if (st>=7 && rp[0]<qq) nml++; else nl++; st=st_literal(st); qq++; }
                else if (tk->type==1) { ns++; st=st_shortrep(st); qq++; }
                else if (tk->type<=5) { int r=tk->type-2; uint32_t tmp=rp[r]; for(int k=r;k>0;k--) rp[k]=rp[k-1]; rp[0]=tmp; nr++; st=st_rep(st); qq+=tk->len; }
                else { for(int k=3;k>0;k--) rp[k]=rp[k-1]; rp[0]=tk->dist-1; nm++; st=st_match(st); qq+=tk->len; }
            }
            fprintf(stderr, "  cfg kp=%d km=%d pb=%d nseg=%d it=%d flags=%d ntok=%zu lit=%zu mlit=%zu match=%zu rep=%zu short=%zu total=%zu tables=%zu/%zu\n",
                    cfg->lit_kp,cfg->lit_km,cfg->pb,cfg->nseg,it,best_flags,tv.n,nl,nml,nm,nr,ns,total,table_clen,table_ulen);
            fprintf(stderr, "    streams: type=%zu lenm1=%zu lenm2=%zu lenr1=%zu lenr2=%zu slot=%zu spec=%zu align=%zu lit=%zu raw=%zu\n",
                    slen[0],slen[1],slen[2],slen[3],slen[4],slen[5],slen[6],slen[7],slen[8],slen[9]);
        }
        if (best_sz == 0 || total < best_sz) {
            best_sz = total;
            if (!scratch || scratch_cap < total) {
                uint8_t *ns = realloc(scratch, total);
                if (!ns) goto done;
                scratch = ns; scratch_cap = total;
            }
            memcpy(scratch, dst, total);
            const char *dp = getenv("LZ2_DUMP");
            if (dp) {
                FILE *df = fopen(dp, "wb");
                if (df) {
                    uint32_t nt32 = (uint32_t)tv.n;
                    fwrite(&nt32, 4, 1, df);
                    for (size_t i = 0; i < tv.n; i++) {
                        uint8_t ty = tv.v[i].type;
                        uint16_t ln = tv.v[i].len;
                        uint32_t ds = tv.v[i].dist;
                        fwrite(&ty, 1, 1, df);
                        fwrite(&ln, 2, 1, df);
                        fwrite(&ds, 4, 1, df);
                    }
                    fclose(df);
                }
            }
        }
        prices_from_tabs(pr, &tabs);
    }
    if (best_sz && scratch) memcpy(dst, scratch, best_sz);
done:
    free(scratch);
    scratch_free(&sc);
    free(tbuf); free(tcomp);
    for (int i = 0; i < 5; i++) free(tcomp_buf[i]);
    free(rdist); free(rmeta);
    free(tv.v);
    if (pr) { prices_free(pr); free(pr); }
    tabs_free(&tabs);
    counts_free(&cnt);
    finder_free(&f);
    return best_sz;
}

size_t lzma2_compress_bound(size_t n) { return n + n / 2 + 65536; }

size_t lzma2_encode(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    if (!n) return 0;
    price_init();
    xlogx_init();
    Lz2Cfg cfgs[2];
    int ncfg = 0;
    if (n <= 65536) {
        cfgs[ncfg++] = (Lz2Cfg){8, 8, 1, 1, 32, 64, 3};
        cfgs[ncfg++] = (Lz2Cfg){12, 12, 1, 1, 32, 64, 3};
    } else if (n <= (1u << 20)) {
        cfgs[ncfg++] = (Lz2Cfg){24, 16, 1, 2, 128, 128, 4};
        cfgs[ncfg++] = (Lz2Cfg){32, 24, 1, 2, 128, 128, 4};
    } else {
        cfgs[ncfg++] = (Lz2Cfg){48, 24, 1, 4, 256, 273, 5};
    }
    const char *env = getenv("LZ2_CFG");
    if (env) {
        int kp = 32, km = 24, pb = 1, nseg = 4, depth = 256, nice = 273, iters = 4;
        sscanf(env, "%d,%d,%d,%d,%d,%d,%d", &kp, &km, &pb, &nseg, &depth, &nice, &iters);
        if (kp < 1 || kp > LZ2_MAX_LITK || km < 1 || km > LZ2_MAX_LITK ||
            pb < 0 || pb > LZ2_MAX_PB || nseg < 1 || nseg > LZ2_MAX_SEG) return 0;
        cfgs[0] = (Lz2Cfg){kp, km, pb, nseg, depth, nice, iters};
        ncfg = 1;
    }
    size_t best = 0;
    uint8_t *tmp = NULL;
    for (int i = 0; i < ncfg; i++) {
        uint8_t *ob = dst;
        if (i > 0) {
            if (!tmp) { tmp = malloc(cap ? cap : 1); if (!tmp) break; }
            ob = tmp;
        }
        size_t sz = encode_cfg(src, n, ob, cap, &cfgs[i]);
        if (sz && (best == 0 || sz < best)) {
            if (i > 0) memcpy(dst, tmp, sz);
            best = sz;
        }
    }
    free(tmp);
    return best;
}

/* ------------------------------------------------------------------ */
/* Decoder                                                             */
/* ------------------------------------------------------------------ */

static inline __attribute__((always_inline)) void lz_copy(uint8_t *base, uint32_t pos, uint32_t dist,
                           uint32_t len, uint32_t n) {
    uint8_t *d = base + pos, *s = base + pos - dist;
    if (dist >= 16) {
        while (len > 16) { memcpy(d, s, 16); d += 16; s += 16; len -= 16; }
        if (d + 16 <= base + n) memcpy(d, s, 16);
        else while (len--) *d++ = *s++;
    } else if (dist >= len) {
        uint32_t rem = len;
        while (rem >= 8) { memcpy(d, s, 8); d += 8; s += 8; rem -= 8; }
        if (rem >= 4) { memcpy(d, s, 4); d += 4; s += 4; rem -= 4; }
        while (rem--) *d++ = *s++;
    } else {
        for (uint32_t i = 0; i < dist; i++) d[i] = s[i];
        uint32_t done = dist;
        while (done < len) {
            uint32_t c = len - done;
            if (c > done) c = done;
            memcpy(d + done, d, c);
            done += c;
        }
    }
}

__attribute__((optimize("O3"))) size_t lzma2_decode(const uint8_t *src, size_t srclen, uint8_t *dst, size_t n) {
    if (!n) return 0;
    if (srclen < 60) { set_err("short block"); return (size_t)-1; }
    if (src[0] != 5) { set_err("bad version"); return (size_t)-1; }
    if (src[5] || src[6] || src[7]) { set_err("bad header"); return (size_t)-1; }
    int lit_kp = src[1], lit_km = src[2];
    int pb = src[3] & 3, flags = (src[3] >> 2) & 3, nseg = (src[3] >> 4) & 7;
    if (src[3] & 0x80) flags |= 4;
    if (src[4] & 1) flags |= 8;
    if (src[4] & 2) flags |= 16;
    if (lit_kp < 1 || lit_kp > LZ2_MAX_LITK || lit_km < 1 || lit_km > LZ2_MAX_LITK ||
        pb > LZ2_MAX_PB || nseg < 1 || nseg > LZ2_MAX_SEG) {
        set_err("bad config"); return (size_t)-1;
    }
    uint32_t raw_len = get32(src + 8);
    if (raw_len != n) { set_err("length mismatch"); return (size_t)-1; }
    uint32_t table_ulen = get32(src + 12);
    uint32_t table_clen = get32(src + 16);
    if (table_ulen > (1u << 20) || table_clen > srclen - 60) {
        set_err("bad table length"); return (size_t)-1;
    }
    size_t slen[10];
    for (int i = 0; i < 10; i++) slen[i] = get32(src + 20 + 4 * i);
    uint8_t *tbuf = malloc(table_ulen ? table_ulen : 1);
    if (!tbuf) { set_err("oom"); return (size_t)-1; }
    if (tab_rans_decode(src + 60, table_clen, tbuf, table_ulen) != 0) {
        free(tbuf); set_err("bad table stream"); return (size_t)-1;
    }
    Lz2Tabs t;
    if (tabs_alloc(&t, lit_kp, lit_km, pb, nseg, 1) != 0) { free(tbuf); tabs_free(&t); set_err("oom"); return (size_t)-1; }
    size_t pos = 0;
    const uint8_t *tsrc = tbuf;
    size_t tlen = table_ulen;
    int ok = 1;
    for (int g = 0; g < nseg && ok; g++) {
        if (!(flags & 1))
            for (int s = 0; s < LZ2_STATES && ok; s++)
                ok = get_tab(tsrc, tlen, &pos, &t.type[g * LZ2_STATES + s], LZ2_NTOK, SC_TYPE) == 0;
        if (!(flags & 4))
            for (int i = 0; i < LZ2_SLOT_CTX && ok; i++)
                ok = get_tab(tsrc, tlen, &pos, &t.slot[g * LZ2_SLOT_CTX + i], LZ2_SLOTS, SC_SLOT) == 0;
        if (!(flags & 8))
            for (int sl = 0; sl < LZ2_NSPECIAL && ok; sl++)
                ok = get_tab(tsrc, tlen, &pos, &t.special[g * LZ2_NSPECIAL + sl], special_size(sl + 4), SC_SPECIAL) == 0;
        if (!(flags & 16))
            ok = ok && get_tab(tsrc, tlen, &pos, &t.align[g], 16, SC_ALIGN) == 0;
    }
    if (!(flags & 2)) {
        for (int i = 0; i < t.nlenctx && ok; i++) {
            ok = get_tab(tsrc, tlen, &pos, &t.len_m1[i], LZ2_LEN1_SYMS, SC_LEN) == 0;
            ok = ok && get_tab(tsrc, tlen, &pos, &t.len_m2[i], LZ2_LEN2_SYMS, SC_LEN) == 0;
            ok = ok && get_tab(tsrc, tlen, &pos, &t.len_r1[i], LZ2_LEN1_SYMS, SC_LEN) == 0;
            ok = ok && get_tab(tsrc, tlen, &pos, &t.len_r2[i], LZ2_LEN2_SYMS, SC_LEN) == 0;
        }
    }
    if (ok) ok = get_map(tsrc, tlen, &pos, t.lit_p.map, LZ2_LIT_RAW_P, lit_kp) == 0;
    if (ok) ok = get_map(tsrc, tlen, &pos, t.lit_m.map, LZ2_LIT_RAW_M, lit_km) == 0;
    for (int i = 0; i < lit_kp && ok; i++)
        ok = get_tab(tsrc, tlen, &pos, &t.lit_p.tab[i], 256, SC_LIT) == 0;
    for (int i = 0; i < lit_km && ok; i++)
        ok = get_tab(tsrc, tlen, &pos, &t.lit_m.tab[i], 256, SC_LIT) == 0;
    if (!ok || pos != tlen) { free(tbuf); tabs_free(&t); set_err("bad table"); return (size_t)-1; }
    free(tbuf);
    for (int g = 0; g < nseg && ok; g++) {
        if (!(flags & 1))
            for (int s = 0; s < LZ2_STATES && ok; s++)
                ok = rans_build_dec(&t.type[g * LZ2_STATES + s], LZ2_NTOK, SC_TYPE) == 0;
        if (!(flags & 4))
            for (int i = 0; i < LZ2_SLOT_CTX && ok; i++)
                ok = rans_build_dec(&t.slot[g * LZ2_SLOT_CTX + i], LZ2_SLOTS, SC_SLOT) == 0;
        if (!(flags & 8))
            for (int sl = 0; sl < LZ2_NSPECIAL && ok; sl++)
                ok = rans_build_dec(&t.special[g * LZ2_NSPECIAL + sl], special_size(sl + 4), SC_SPECIAL) == 0;
        if (!(flags & 16))
            ok = ok && rans_build_dec(&t.align[g], 16, SC_ALIGN) == 0;
    }
    if (!(flags & 2)) {
        for (int i = 0; i < t.nlenctx && ok; i++) {
            ok = rans_build_dec(&t.len_m1[i], LZ2_LEN1_SYMS, SC_LEN) == 0;
            ok = ok && rans_build_dec(&t.len_m2[i], LZ2_LEN2_SYMS, SC_LEN) == 0;
            ok = ok && rans_build_dec(&t.len_r1[i], LZ2_LEN1_SYMS, SC_LEN) == 0;
            ok = ok && rans_build_dec(&t.len_r2[i], LZ2_LEN2_SYMS, SC_LEN) == 0;
        }
    }
    for (int i = 0; i < lit_kp && ok; i++)
        ok = rans_build_dec(&t.lit_p.tab[i], 256, SC_LIT) == 0;
    for (int i = 0; i < lit_km && ok; i++)
        ok = rans_build_dec(&t.lit_m.tab[i], 256, SC_LIT) == 0;
    if (!ok) { tabs_free(&t); set_err("bad table sum"); return (size_t)-1; }
    size_t total_streams = 0;
    for (int i = 0; i < 10; i++) total_streams += slen[i];
    size_t stream_off = 60 + (size_t)table_clen;
    if (stream_off > srclen || total_streams != srclen - stream_off) {
        tabs_free(&t); set_err("bad stream lengths"); return (size_t)-1;
    }
    const uint8_t *sp = src + stream_off;
    RansDec d_type, d_lm1, d_lm2, d_lr1, d_lr2, d_slot, d_spec, d_align, d_lit;
    memset(&d_type, 0, sizeof(d_type)); memset(&d_lm1, 0, sizeof(d_lm1));
    memset(&d_lm2, 0, sizeof(d_lm2)); memset(&d_lr1, 0, sizeof(d_lr1));
    memset(&d_lr2, 0, sizeof(d_lr2));
    RangeDec rd_type, rd_lm, rd_lr, rd_slot, rd_spec, rd_align;
    TypeModel tm; LenModel lmm, lrm; DistModel dm;
    memset(&rd_type, 0, sizeof(rd_type)); memset(&rd_lm, 0, sizeof(rd_lm)); memset(&rd_lr, 0, sizeof(rd_lr));
    memset(&rd_slot, 0, sizeof(rd_slot)); memset(&rd_spec, 0, sizeof(rd_spec)); memset(&rd_align, 0, sizeof(rd_align));
    memset(&d_slot, 0, sizeof(d_slot)); memset(&d_spec, 0, sizeof(d_spec)); memset(&d_align, 0, sizeof(d_align));
    if (flags & 1) { rd_init(&rd_type, sp, sp + slen[0]); tm_init(&tm); }
    else rans_dec_init(&d_type, sp, sp + slen[0]);
    sp += slen[0];
    if (flags & 2) {
        rd_init(&rd_lm, sp, sp + slen[1]); lm_init(&lmm);
        rd_init(&rd_lr, sp + slen[1] + slen[2], sp + slen[1] + slen[2] + slen[3]); lm_init(&lrm);
    } else {
        rans_dec_init(&d_lm1, sp, sp + slen[1]);
        rans_dec_init(&d_lm2, sp + slen[1], sp + slen[1] + slen[2]);
        rans_dec_init(&d_lr1, sp + slen[1] + slen[2], sp + slen[1] + slen[2] + slen[3]);
        rans_dec_init(&d_lr2, sp + slen[1] + slen[2] + slen[3], sp + slen[1] + slen[2] + slen[3] + slen[4]);
    }
    sp += slen[1] + slen[2] + slen[3] + slen[4];
    if (flags & 4) rd_init(&rd_slot, sp, sp + slen[5]); else rans_dec_init(&d_slot, sp, sp + slen[5]);
    sp += slen[5];
    if (flags & 8) rd_init(&rd_spec, sp, sp + slen[6]); else rans_dec_init(&d_spec, sp, sp + slen[6]);
    sp += slen[6];
    if (flags & 16) rd_init(&rd_align, sp, sp + slen[7]); else rans_dec_init(&d_align, sp, sp + slen[7]);
    sp += slen[7];
    if (flags & 28) dm_init(&dm);
    rans_dec_init(&d_lit, sp, sp + slen[8]); sp += slen[8];
    BitR raw;
    br_init(&raw, sp, sp + slen[9]);
    if ((!(flags & 1) && d_type.err) || (!(flags & 2) && (d_lm1.err || d_lm2.err || d_lr1.err || d_lr2.err)) ||
        (!(flags & 4) && d_slot.err) || (!(flags & 8) && d_spec.err) || (!(flags & 16) && d_align.err) ||
        d_lit.err ||
        ((flags & 1) && rd_type.err) || ((flags & 2) && (rd_lm.err || rd_lr.err)) ||
        ((flags & 4) && rd_slot.err) || ((flags & 8) && rd_spec.err) || ((flags & 16) && rd_align.err)) {
        tabs_free(&t); set_err("short stream"); return (size_t)-1;
    }
    uint32_t rep[4] = {0, 0, 0, 0};
    int state = 0;
    uint32_t p = 0;
    uint32_t pbmask = (1u << pb) - 1u;
    int seg = 0;
    int need_seg = (flags & 29) != 29;
    uint32_t seg_end[LZ2_MAX_SEG];
    for (int g = 0; g + 1 < nseg; g++)
        seg_end[g] = (uint32_t)(((uint64_t)(g + 1) * n) / nseg);
    static const uint8_t st_lit_t[12] = {0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 4, 5};
    static const uint8_t st_mat_t[12] = {7, 7, 7, 7, 7, 7, 7, 10, 10, 10, 10, 10};
    static const uint8_t st_rep_t[12] = {8, 8, 8, 8, 8, 8, 8, 11, 11, 11, 11, 11};
    static const uint8_t st_sh_t[12] = {9, 9, 9, 9, 9, 9, 9, 11, 11, 11, 11, 11};
#define LZ2_DEC_LOOP(FT, FL, FS, FSP, FA) do { \
    while (p < n) { \
        if (need_seg) while (seg + 1 < nseg && p >= seg_end[seg]) seg++; \
        uint32_t ps = p & pbmask; \
        uint32_t type; \
        if (FT) type = (uint32_t)tm_decode(&rd_type, &tm, state, ps); \
        else type = rans_dec_sym(&d_type, t.type[seg * LZ2_STATES + state].tab, SC_TYPE); \
        if (type == 0) { \
            uint32_t p1 = p ? dst[p - 1] : 0; \
            uint32_t p2 = p > 1 ? dst[p - 2] : 0; \
            uint32_t b; \
            if (state >= 7) { \
                uint32_t mb = dst[p - rep[0] - 1]; \
                int rawc = lit_raw_match(mb, p1); \
                int ctx = t.lit_m.map[rawc]; \
                b = rans_dec_sym(&d_lit, t.lit_m.tab[ctx].tab, SC_LIT); \
            } else { \
                int rawc = lit_raw_plain(p1, p2); \
                int ctx = t.lit_p.map[rawc]; \
                b = rans_dec_sym(&d_lit, t.lit_p.tab[ctx].tab, SC_LIT); \
            } \
            if (b > 255) goto bad; \
            dst[p++] = (uint8_t)b; \
            state = st_lit_t[state]; \
        } else if (type == 1) { \
            if (rep[0] >= p) goto bad; \
            dst[p] = dst[p - rep[0] - 1]; \
            p++; \
            state = st_sh_t[state]; \
        } else if (type <= 5) { \
            int r = (int)type - 2; \
            int lenctx = (int)ps * 2 + (state >= 7 ? 1 : 0); \
            uint32_t len; \
            if (FL) { \
                len = lm_decode(&rd_lr, &lrm, ps); \
                if (len > LZ2_MAXLEN) goto bad; \
            } else { \
                uint32_t s1 = rans_dec_sym(&d_lr1, t.len_r1[lenctx].tab, SC_LEN); \
                if (s1 < LZ2_LEN1) len = s1 + 2; \
                else { \
                    uint32_t s2 = rans_dec_sym(&d_lr2, t.len_r2[lenctx].tab, SC_LEN); \
                    if (s2 >= LZ2_LEN2_SYMS) goto bad; \
                    len = s2 + LZ2_LEN1 + 2; \
                } \
            } \
            uint32_t dist = rep[r] + 1; \
            if (dist == 0 || dist > p || len > n - p) goto bad; \
            lz_copy(dst, p, dist, len, (uint32_t)n); \
            uint32_t tmp = rep[r]; \
            for (int k = r; k > 0; k--) rep[k] = rep[k - 1]; \
            rep[0] = tmp; \
            p += len; \
            state = st_rep_t[state]; \
        } else if (type == 6) { \
            int lenctx = (int)ps * 2 + (state >= 7 ? 1 : 0); \
            uint32_t len; \
            if (FL) { \
                len = lm_decode(&rd_lm, &lmm, ps); \
                if (len > LZ2_MAXLEN) goto bad; \
            } else { \
                uint32_t s1 = rans_dec_sym(&d_lm1, t.len_m1[lenctx].tab, SC_LEN); \
                if (s1 < LZ2_LEN1) len = s1 + 2; \
                else { \
                    uint32_t s2 = rans_dec_sym(&d_lm2, t.len_m2[lenctx].tab, SC_LEN); \
                    if (s2 >= LZ2_LEN2_SYMS) goto bad; \
                    len = s2 + LZ2_LEN1 + 2; \
                } \
            } \
            int lenb = (int)len - 2 < LZ2_SLOT_CTX ? (int)len - 2 : LZ2_SLOT_CTX - 1; \
            uint32_t sl; \
            if (FS) { \
                int lps = len < 6 ? (int)len - 2 : 3; \
                sl = rd_tree6(&rd_slot, dm.slot[lps]); \
                if (sl >= LZ2_SLOTS) goto bad; \
            } else { \
                sl = rans_dec_sym(&d_slot, t.slot[seg * LZ2_SLOT_CTX + lenb].tab, SC_SLOT); \
                if (sl >= LZ2_SLOTS) goto bad; \
            } \
            uint32_t dd; \
            if (sl < 4) { \
                dd = sl; \
            } else { \
                int bits = (int)(sl >> 1) - 1; \
                uint32_t base = (2u | (sl & 1u)) << bits; \
                uint32_t rem; \
                if (sl < 14) { \
                    if (FSP) { \
                        int off = (int)(base - sl); \
                        rem = rd_rtree(&rd_spec, dm.spec + off, bits); \
                    } else { \
                        rem = rans_dec_sym(&d_spec, t.special[seg * LZ2_NSPECIAL + sl - 4].tab, SC_SPECIAL); \
                    } \
                } else { \
                    uint32_t lo; \
                    if (FA) lo = rd_rtree4(&rd_align, dm.align); \
                    else lo = rans_dec_sym(&d_align, t.align[seg].tab, SC_ALIGN); \
                    uint32_t hi = br_get(&raw, bits - 4); \
                    rem = (hi << 4) | lo; \
                } \
                dd = base + rem; \
            } \
            uint32_t dist = dd + 1; \
            if (dist == 0 || dist > p || len > n - p) goto bad; \
            lz_copy(dst, p, dist, len, (uint32_t)n); \
            for (int k = 3; k > 0; k--) rep[k] = rep[k - 1]; \
            rep[0] = dd; \
            p += len; \
            state = st_mat_t[state]; \
        } else { \
            goto bad; \
        } \
    } \
} while (0)
    switch (flags) {
    case 0: LZ2_DEC_LOOP(0, 0, 0, 0, 0); break;
    case 1: LZ2_DEC_LOOP(1, 0, 0, 0, 0); break;
    case 2: LZ2_DEC_LOOP(0, 1, 0, 0, 0); break;
    case 29: LZ2_DEC_LOOP(1, 0, 1, 1, 1); break;
    case 31: LZ2_DEC_LOOP(1, 1, 1, 1, 1); break;
    default:
        LZ2_DEC_LOOP((flags & 1) != 0, (flags & 2) != 0, (flags & 4) != 0,
                     (flags & 8) != 0, (flags & 16) != 0);
        break;
    }
#undef LZ2_DEC_LOOP
    if ((!(flags & 1) && d_type.err) || (!(flags & 2) && (d_lm1.err || d_lm2.err || d_lr1.err || d_lr2.err)) ||
        (!(flags & 4) && d_slot.err) || (!(flags & 8) && d_spec.err) || (!(flags & 16) && d_align.err) ||
        d_lit.err ||
        ((flags & 1) && rd_type.err) || ((flags & 2) && (rd_lm.err || rd_lr.err)) ||
        ((flags & 4) && rd_slot.err) || ((flags & 8) && rd_spec.err) || ((flags & 16) && rd_align.err) ||
        raw.err) {
        goto bad;
    }
    tabs_free(&t);
    return n;
bad:
    tabs_free(&t);
    set_err("corrupt stream");
    return (size_t)-1;
}
