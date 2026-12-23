/* elza64.c - decode-optimised elza variant (block codec 4, CLI `elza64`).
 *
 * Same LZ77 token model and DP parse as elza.c, but a 64-bit range coder
 * (uint64_t range/code, 32-bit renormalisation, one 32-bit word per
 * renorm) and a 2-bit speculative tree/literal decoder: each tree step
 * decodes two bits from a pair of adjacent probabilities with one
 * renormalisation check.  The stream is a new format (codec 4 in the
 * block container); existing elza streams (codec 3) are untouched.
 */
#include "elza.h"
/* probability update table: exact same values as the arithmetic form */
static uint16_t g_nxt[4096];
__attribute__((constructor)) static void nxt_init(void) {
    for (int p = 0; p < 2048; p++) {
        g_nxt[p] = (uint16_t)(p + ((2048 - p) >> 5));
        g_nxt[2048 + p] = (uint16_t)(p - (p >> 5));
    }
}


#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#ifndef ELZA_MINLEN
#define ELZA_MINLEN 3
#endif
#define ELZA_MAXLEN 273
#ifndef ELZA_HASHBITS
#define ELZA_HASHBITS 20
#endif
#ifndef ELZA_DEPTH
#define ELZA_DEPTH 512
#endif
#ifndef ELZA_NICE
#define ELZA_NICE 273
#endif
#ifndef ELZA_PB
#define ELZA_PB 1
#endif
#define ELZA_POS_STATES (1 << ELZA_PB)
#ifndef ELZA_LC
#define ELZA_LC 5
#endif
#define ELZA_LIT_CTX (1 << ELZA_LC)
#define ELZA_LIT_PROBS 0x300
#ifndef ELZA_OPT
#define ELZA_OPT 1
#endif
#ifndef ELZA_DP_ITERS
#define ELZA_DP_ITERS 2
#endif
/* Runtime override of the DP pass count (0 = compile-time default).
 * The best parse over all passes is kept, so more passes never lose. */
unsigned elza_dp_iters = 0;
static int dp_iters(void) {
    int n = elza_dp_iters ? (int)elza_dp_iters : ELZA_DP_ITERS;
    return n < 1 ? 1 : (n > 16 ? 16 : n);
}

/* ------------------------------------------------------------------ */
/* Range coder                                                         */
/* ------------------------------------------------------------------ */

typedef struct {
    __uint128_t low;
    uint64_t range;
    uint32_t cache;
    uint64_t cache_size;
    uint8_t *out;
    uint8_t *end;
    uint64_t price;     /* cost in 1/16 bit units */
} ElzEnc;

static uint16_t g_price0[2048];
static inline uint32_t price_bit(uint16_t prob, int bit) {
    return g_price0[bit ? (2048 - prob) : prob];
}

static inline void enc_put32(ElzEnc *e, uint32_t v) {
    if (e->out + 4 <= e->end) {
        e->out[0] = (uint8_t)v; e->out[1] = (uint8_t)(v >> 8);
        e->out[2] = (uint8_t)(v >> 16); e->out[3] = (uint8_t)(v >> 24);
        e->out += 4;
    } else {
        for (int i = 0; i < 4; i++) if (e->out < e->end) *e->out++ = (uint8_t)(v >> (8 * i));
    }
}

static inline void enc_shift_low32(ElzEnc *e) {
    uint32_t carry = (uint32_t)(e->low >> 64);
    uint32_t top = (uint32_t)(e->low >> 32);
    if (carry || top < 0xFFFFFFFFu) {
        enc_put32(e, e->cache + carry);
        for (uint64_t q = 1; q < e->cache_size; q++) enc_put32(e, 0xFFFFFFFFu + carry);
        e->cache = top;
        e->cache_size = 1;
    } else {
        e->cache_size++;
    }
    e->low = (uint64_t)e->low << 32;
}

static inline void enc_init(ElzEnc *e, uint8_t *out, uint8_t *end) {
    e->low = 0; e->range = 0xFFFFFFFFFFFFFFFFull; e->cache = 0; e->cache_size = 1;
    e->out = out; e->end = end; e->price = 0;
}

static inline void enc_renorm(ElzEnc *e) {
    if (e->range < (1ull << 32)) {
        do {
            e->range <<= 32;
            enc_shift_low32(e);
        } while (e->range < (1ull << 32));
    }
}

static inline void enc_bit_raw(ElzEnc *e, uint16_t *prob, int bit) {
    e->price += price_bit(*prob, bit);
    uint64_t bound = (e->range >> 11) * *prob;
    if (!bit) {
        e->range = bound;
        *prob = g_nxt[*prob];
    } else {
        e->low += bound;
        e->range -= bound;
        *prob = g_nxt[2048 + *prob];
    }
}

static inline void enc_bit(ElzEnc *e, uint16_t *prob, int bit) {
    enc_bit_raw(e, prob, bit);
    enc_renorm(e);
}

static inline void enc_direct(ElzEnc *e, uint32_t value, int nbits) {
    for (int i = nbits - 1; i >= 0; i--) {
        e->range >>= 1;
        if ((value >> i) & 1) e->low += e->range;
        if (e->range < (1ull << 32)) {
            do {
                e->range <<= 32;
                enc_shift_low32(e);
            } while (e->range < (1ull << 32));
        }
    }
    e->price += (uint64_t)nbits * 16;
}

static inline void enc_flush(ElzEnc *e) {
    for (int i = 0; i < 3; i++) enc_shift_low32(e);
}

typedef struct {
    uint64_t range, code;
    const uint8_t *in, *end;
} ElzDec;

static inline uint32_t dec_get32(const uint8_t **pin, const uint8_t *end) {
    const uint8_t *in = *pin;
    uint32_t w;
    if (__builtin_expect(in + 4 <= end, 1)) {
        w = (uint32_t)in[0] | ((uint32_t)in[1] << 8) | ((uint32_t)in[2] << 16) | ((uint32_t)in[3] << 24);
        in += 4;
    } else {
        w = 0;
        for (int i = 0; i < 4; i++) if (in < end) w |= (uint32_t)(*in++) << (8 * i);
    }
    *pin = in;
    return w;
}

static inline void dec_init(ElzDec *d, const uint8_t *in, const uint8_t *end) {
    d->in = in; d->end = end;
    d->range = 0xFFFFFFFFFFFFFFFFull; d->code = 0;
    for (int i = 0; i < 3; i++) d->code = (d->code << 32) | dec_get32(&d->in, end);
}

static inline void dec_renorm(ElzDec *d) {
    if (__builtin_expect((d->range >> 32) == 0, 0)) {
        do {
            d->range <<= 32;
            d->code = (d->code << 32) | dec_get32(&d->in, d->end);
        } while ((d->range >> 32) == 0);
    }
}

static __attribute__((always_inline)) inline int dec_bit_raw(ElzDec *d, uint16_t *prob,
                                                             uint16_t *nxt0, uint16_t *nxt1) {
    uint64_t range = d->range, code = d->code;
    uint64_t bound = (range >> 11) * *prob;
    uint32_t bit = (uint32_t)(code >= bound);
    uint64_t mask = 0ull - bit;
    code -= bound & mask;
    range = bound + ((range - bound - bound) & mask);
    *prob = (bit ? nxt1 : nxt0)[*prob];
    d->range = range; d->code = code;
    return (int)bit;
}

static __attribute__((always_inline)) inline int dec_bit(ElzDec *d, uint16_t *prob,
                                                         uint16_t *nxt0, uint16_t *nxt1) {
    int b = dec_bit_raw(d, prob, nxt0, nxt1);
    dec_renorm(d);
    return b;
}

static __attribute__((always_inline)) inline uint32_t dec_direct(ElzDec *d, int nbits) {
    uint32_t res = 0;
    uint64_t range = d->range, code = d->code;
    while (nbits > 0) {
        int k = 64 - __builtin_clzll(range) - 32;
        if (k > nbits) k = nbits;
        nbits -= k;
        for (int i = 0; i < k; i++) {
            range >>= 1;
            uint32_t bit = (uint32_t)(code >= range);
            code -= range & (0ull - bit);
            res = (res << 1) | bit;
        }
        if (__builtin_expect((range >> 32) == 0, 0)) {
            do {
                range <<= 32;
                code = (code << 32) | dec_get32(&d->in, d->end);
            } while ((range >> 32) == 0);
        }
    }
    d->range = range; d->code = code;
    return res;
}

/* MSB-first bit tree of 2^bits nodes, node index starts at 1.  Bits are
 * coded in pairs with one renormalisation per pair. */
static inline void enc_tree(ElzEnc *e, uint16_t *probs, int bits, uint32_t sym) {
    uint32_t m = 1;
    int i = bits - 1;
    while (i >= 1) {
        int b1 = (sym >> i) & 1, b2 = (sym >> (i - 1)) & 1;
        enc_bit_raw(e, &probs[m], b1);
        m = (m << 1) | (uint32_t)b1;
        enc_bit_raw(e, &probs[m], b2);
        m = (m << 1) | (uint32_t)b2;
        enc_renorm(e);
        i -= 2;
    }
    if (i == 0) {
        int b = sym & 1;
        enc_bit_raw(e, &probs[m], b);
        m = (m << 1) | (uint32_t)b;
        enc_renorm(e);
    }
}

static __attribute__((always_inline)) inline uint32_t dec_tree2(ElzDec *d, uint16_t *p, uint32_t m,
                                                                uint16_t *nxt0, uint16_t *nxt1) {
    uint64_t range = d->range, code = d->code;
    uint32_t pr1 = p[m];
    uint32_t pair;
    memcpy(&pair, &p[m << 1], 4);
    uint64_t b1 = (range >> 11) * pr1;
    uint32_t bit1 = (uint32_t)(code >= b1);
    uint64_t mask1 = 0ull - bit1;
    uint64_t r1 = b1 + ((range - b1 - b1) & mask1);
    uint64_t c1 = code - (b1 & mask1);
    uint32_t prc = (pair >> (bit1 << 4)) & 0xFFFFu;
    uint64_t b2 = (r1 >> 11) * prc;
    uint32_t bit2 = (uint32_t)(c1 >= b2);
    uint64_t mask2 = 0ull - bit2;
    code = c1 - (b2 & mask2);
    range = b2 + ((r1 - b2 - b2) & mask2);
    p[m] = (bit1 ? nxt1 : nxt0)[pr1];
    p[(m << 1) + bit1] = (bit2 ? nxt1 : nxt0)[prc];
    d->range = range; d->code = code;
    dec_renorm(d);
    return (m << 2) | (bit1 << 1) | bit2;
}

static __attribute__((always_inline)) inline uint32_t dec_tree3(ElzDec *d, uint16_t *p,
                                                                uint16_t *nxt0, uint16_t *nxt1) {
    uint32_t m = dec_tree2(d, p, 1, nxt0, nxt1);
    m = (m << 1) | (uint32_t)dec_bit(d, &p[m], nxt0, nxt1);
    return m - 8;
}

static __attribute__((always_inline)) inline uint32_t dec_tree6(ElzDec *d, uint16_t *p,
                                                                uint16_t *nxt0, uint16_t *nxt1) {
    uint32_t m = dec_tree2(d, p, 1, nxt0, nxt1);
    m = dec_tree2(d, p, m, nxt0, nxt1);
    m = dec_tree2(d, p, m, nxt0, nxt1);
    return m - 64;
}

static __attribute__((always_inline)) inline uint32_t dec_tree8(ElzDec *d, uint16_t *p,
                                                                uint16_t *nxt0, uint16_t *nxt1) {
    uint32_t m = dec_tree2(d, p, 1, nxt0, nxt1);
    m = dec_tree2(d, p, m, nxt0, nxt1);
    m = dec_tree2(d, p, m, nxt0, nxt1);
    m = dec_tree2(d, p, m, nxt0, nxt1);
    return m - 256;
}

/* LSB-first bit tree (distances). */
static inline void enc_rtree(ElzEnc *e, uint16_t *probs, int bits, uint32_t sym) {
    uint32_t m = 1;
    int i = 0;
    while (i + 2 <= bits) {
        int b0 = (sym >> i) & 1, b1 = (sym >> (i + 1)) & 1;
        enc_bit_raw(e, &probs[m], b0);
        m = (m << 1) | (uint32_t)b0;
        enc_bit_raw(e, &probs[m], b1);
        m = (m << 1) | (uint32_t)b1;
        enc_renorm(e);
        i += 2;
    }
    if (i < bits) {
        int b = (sym >> i) & 1;
        enc_bit_raw(e, &probs[m], b);
        m = (m << 1) | (uint32_t)b;
        enc_renorm(e);
    }
}

static __attribute__((always_inline)) inline uint32_t dec_rtree(ElzDec *d, uint16_t *probs, int bits,
                                                                uint16_t *nxt0, uint16_t *nxt1) {
    uint32_t m = 1, sym = 0;
    int i = 0;
    while (i + 2 <= bits) {
        uint32_t m2 = dec_tree2(d, probs, m, nxt0, nxt1);
        sym |= (((m2 >> 1) & 1) << i) | ((m2 & 1) << (i + 1));
        m = m2;
        i += 2;
    }
    if (i < bits) {
        int b = dec_bit(d, &probs[m], nxt0, nxt1);
        m = (m << 1) | (uint32_t)b;
        sym |= (uint32_t)b << i;
    }
    return sym;
}

static __attribute__((always_inline)) inline uint32_t dec_rtree4(ElzDec *d, uint16_t *p,
                                                                 uint16_t *nxt0, uint16_t *nxt1) {
    uint32_t m2 = dec_tree2(d, p, 1, nxt0, nxt1);
    uint32_t sym = ((m2 >> 1) & 1) | ((m2 & 1) << 1);
    m2 = dec_tree2(d, p, m2, nxt0, nxt1);
    sym |= (((m2 >> 1) & 1) << 2) | ((m2 & 1) << 3);
    return sym;
}

/* ------------------------------------------------------------------ */
/* Models                                                              */
/* ------------------------------------------------------------------ */

#define ELZA_STATES 12
#define ELZA_LEN_LOW 8
#define ELZA_LEN_MID 8
#define ELZA_LEN_HIGH 256
#define ELZA_DIST_STATES 4
#define ELZA_DIST_SLOTS 64
#define ELZA_ALIGN_BITS 4
#define ELZA_ALIGN_SIZE (1u << ELZA_ALIGN_BITS)

typedef struct {
    uint16_t is_match[ELZA_STATES][ELZA_POS_STATES];
    uint16_t is_rep[ELZA_STATES];
    uint16_t is_rep_g0[ELZA_STATES];
    uint16_t is_rep_g1[ELZA_STATES];
    uint16_t is_rep_g2[ELZA_STATES];
    uint16_t is_rep0_long[ELZA_STATES][ELZA_POS_STATES];
    uint16_t lit[ELZA_LIT_CTX][ELZA_LIT_PROBS];
    uint16_t len_choice[2];
    uint16_t len_low[ELZA_POS_STATES][ELZA_LEN_LOW];
    uint16_t len_mid[ELZA_POS_STATES][ELZA_LEN_MID];
    uint16_t len_high[ELZA_LEN_HIGH];
    uint16_t dist_slot[ELZA_DIST_STATES][ELZA_DIST_SLOTS];
    uint16_t dist_special[256];
    uint16_t align[ELZA_ALIGN_SIZE];
} ElzModel;

static void model_init(ElzModel *m) {
    uint16_t *p = (uint16_t *)m;
    for (size_t i = 0; i < sizeof(*m) / sizeof(uint16_t); i++) p[i] = 1024;
}

static inline int st_literal(int s) { return s < 4 ? 0 : (s < 10 ? s - 3 : s - 6); }
static inline int st_match(int s) { return s < 7 ? 7 : 10; }
static inline int st_rep(int s) { return s < 7 ? 8 : 11; }

/* ------------------------------------------------------------------ */
/* Match finder: hash chains over 4-byte prefixes.                       */
/* ------------------------------------------------------------------ */

typedef struct {
    uint32_t *head;
    uint32_t *prev;
    uint32_t mask;
    const uint8_t *src;
    size_t n;
} Finder;

/* length of the common prefix of a and b, at most lim */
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

static inline uint32_t fh4(const uint8_t *p) {
    uint32_t v;
    memcpy(&v, p, 4);
    return (v * 2654435761u) >> (32 - ELZA_HASHBITS);
}

static void finder_init(Finder *f, const uint8_t *src, size_t n) {
    f->src = src; f->n = n;
    f->mask = (1u << ELZA_HASHBITS) - 1;
    f->head = malloc((size_t)(f->mask + 1) * sizeof(uint32_t));
    f->prev = malloc(n * sizeof(uint32_t));
    if (!f->head || !f->prev) abort();
    memset(f->head, 0xFF, (size_t)(f->mask + 1) * sizeof(uint32_t));
    memset(f->prev, 0xFF, n * sizeof(uint32_t));
}

static void finder_free(Finder *f) { free(f->head); free(f->prev); }

static inline void finder_insert(Finder *f, uint32_t pos) {
    if (pos + 4 > f->n) return;
    uint32_t h = fh4(f->src + pos);
    f->prev[pos] = f->head[h];
    f->head[h] = pos;
}

/* Pareto frontier of (length, distance): shorter matches are closer.
 * Returns the number of pairs written; lens increasing, dists increasing. */
static int find_frontier(Finder *f, uint32_t pos, uint32_t *lens,
                         uint32_t *dists, int maxp, uint32_t nice) {
    if (pos + 4 > f->n) return 0;
    uint32_t h = fh4(f->src + pos);
    uint32_t cand = f->head[h];
    uint32_t maxlen = (uint32_t)(f->n - pos);
    if (maxlen > ELZA_MAXLEN) maxlen = ELZA_MAXLEN;
    uint32_t stop = maxlen < nice ? maxlen : nice;
    uint32_t best = 0;
    int np = 0;
    int depth = ELZA_DEPTH;
    const uint8_t *s = f->src;
    while (cand != 0xFFFFFFFFu && depth-- > 0) {
        if (best == maxlen) break;
        if (s[cand + best] == s[pos + best]) {
            uint32_t lim = best >= stop ? best + 1 : stop;
            if (lim > maxlen) lim = maxlen;
            uint32_t l = match_len(s + cand, s + pos, lim);
            if (l > best) {
                best = l;
                if (np < maxp) {
                    lens[np] = l;
                    dists[np] = pos - cand;
                    np++;
                }
                if (best >= nice) break;
            }
        }
        cand = f->prev[cand];
    }
    return np;
}

/* ------------------------------------------------------------------ */
/* Token coding (shared by the greedy and DP parses).                    */
/* ------------------------------------------------------------------ */

typedef struct {
    /* literal prices split by whether matched-literal coding applies
     * (state >= 7): those literals are far cheaper, and one average
     * over both misprices the parse.  Measured -0.04..-0.13%. */
    uint64_t lit[2][ELZA_LIT_CTX], lit_n[2][ELZA_LIT_CTX];
    uint64_t mbase, m_n;
    uint64_t len[ELZA_POS_STATES][ELZA_MAXLEN + 2];
    uint32_t len_n[ELZA_POS_STATES][ELZA_MAXLEN + 2];
    uint64_t dist[ELZA_DIST_STATES][ELZA_DIST_SLOTS];
    uint32_t dist_n[ELZA_DIST_STATES][ELZA_DIST_SLOTS];
    uint64_t rbase[4], r_n[4];
    uint64_t rlen[ELZA_POS_STATES][ELZA_MAXLEN + 2];
    uint32_t rlen_n[ELZA_POS_STATES][ELZA_MAXLEN + 2];
} PriceMeter;

#define TOK_LIT 0
#define TOK_MATCH 1
#define TOK_REP 2

static inline uint32_t dist_slot_of(uint32_t d) {
    if (d < 4) return d;
    int bits = 31 - __builtin_clz(d);
    return (uint32_t)(bits * 2) + ((d >> (bits - 1)) & 1);
}

static void encode_len(ElzEnc *e, ElzModel *m, uint32_t len, uint32_t ps) {
    uint32_t l = len - 2;
    if (l < ELZA_LEN_LOW) {
        enc_bit(e, &m->len_choice[0], 0);
        enc_tree(e, m->len_low[ps], 3, l);
    } else {
        enc_bit(e, &m->len_choice[0], 1);
        l -= ELZA_LEN_LOW;
        if (l < ELZA_LEN_MID) {
            enc_bit(e, &m->len_choice[1], 0);
            enc_tree(e, m->len_mid[ps], 3, l);
        } else {
            enc_bit(e, &m->len_choice[1], 1);
            enc_tree(e, m->len_high, 8, l - ELZA_LEN_MID);
        }
    }
}

static __attribute__((always_inline)) inline uint32_t decode_len(ElzDec *d, ElzModel *m, uint32_t ps,
                                                                  uint16_t *nxt0, uint16_t *nxt1) {
    if (!dec_bit(d, &m->len_choice[0], nxt0, nxt1))
        return 2 + dec_tree3(d, m->len_low[ps], nxt0, nxt1);
    if (!dec_bit(d, &m->len_choice[1], nxt0, nxt1))
        return 2 + ELZA_LEN_LOW + dec_tree3(d, m->len_mid[ps], nxt0, nxt1);
    return 2 + ELZA_LEN_LOW + ELZA_LEN_MID + dec_tree8(d, m->len_high, nxt0, nxt1);
}

static void encode_dist(ElzEnc *e, ElzModel *m, uint32_t d, uint32_t len) {
    uint32_t slot = dist_slot_of(d);
    uint32_t ds = (len - 2) < ELZA_DIST_STATES ? (len - 2) : ELZA_DIST_STATES - 1;
    enc_tree(e, m->dist_slot[ds], 6, slot);
    if (slot >= 4) {
        int bits = (int)(slot >> 1) - 1;
        uint32_t base = (2 | (slot & 1)) << bits;
        uint32_t rem = d - base;
        if (slot < 14) {
            enc_rtree(e, m->dist_special + 114 + base - slot - 1, bits, rem);
        } else {
            enc_direct(e, rem >> ELZA_ALIGN_BITS, bits - ELZA_ALIGN_BITS);
            enc_rtree(e, m->align, ELZA_ALIGN_BITS, rem & (ELZA_ALIGN_SIZE - 1));
        }
    }
}

static __attribute__((always_inline)) inline uint32_t decode_dist(ElzDec *d, ElzModel *m, uint32_t len,
                                                                   uint16_t *nxt0, uint16_t *nxt1) {
    uint32_t ds = (len - 2) < ELZA_DIST_STATES ? (len - 2) : ELZA_DIST_STATES - 1;
    uint32_t slot = dec_tree6(d, m->dist_slot[ds], nxt0, nxt1);
    if (slot < 4) return slot;
    int bits = (int)(slot >> 1) - 1;
    uint32_t base = (2 | (slot & 1)) << bits;
    uint32_t rem;
    if (slot < 14) {
        rem = dec_rtree(d, m->dist_special + 114 + base - slot - 1, bits, nxt0, nxt1);
    } else {
        rem = dec_direct(d, bits - ELZA_ALIGN_BITS) << ELZA_ALIGN_BITS;
        rem |= dec_rtree4(d, m->align, nxt0, nxt1);
    }
    return base + rem;
}

/* Code one token.  rep holds the current repeat offsets (distance-1);
 * it is updated in place exactly as the decoder does. */
static void code_token(ElzEnc *e, ElzModel *m, int *state, uint32_t rep[4],
                       uint8_t *prev_byte, const uint8_t *src, uint32_t pos,
                       int type, uint32_t len, uint32_t dist, uint32_t rep_idx,
                       PriceMeter *pm) {
    uint32_t ps = pos & (ELZA_POS_STATES - 1);
    uint64_t p0 = e->price;
    if (type == TOK_LIT) {
        enc_bit(e, &m->is_match[*state][ps], 0);
        int lstate = *state;
        uint16_t *probs = m->lit[*prev_byte >> (8 - ELZA_LC)];
        uint32_t sym = src[pos];
        if (*state >= 7 && rep[0] < pos) {
            uint32_t match_byte = src[pos - rep[0] - 1];
            uint32_t offs = 0x100, mnode = 1;
            for (int i = 7; i >= 0; i--) {
                match_byte <<= 1;
                uint32_t mb = match_byte & offs;
                int b = (sym >> i) & 1;
                enc_bit(e, &probs[offs + mb + mnode], b);
                mnode = (mnode << 1) | (uint32_t)b;
                offs &= ~(match_byte ^ mnode);
            }
        } else {
            uint32_t mnode = 1;
            for (int i = 7; i >= 1; i -= 2) {
                int b1 = (sym >> i) & 1, b2 = (sym >> (i - 1)) & 1;
                enc_bit_raw(e, &probs[mnode], b1);
                mnode = (mnode << 1) | (uint32_t)b1;
                enc_bit_raw(e, &probs[mnode], b2);
                mnode = (mnode << 1) | (uint32_t)b2;
                enc_renorm(e);
            }
        }
        *prev_byte = src[pos];
        *state = st_literal(*state);
        if (pm) {
            uint32_t lc = *prev_byte >> (8 - ELZA_LC);
            int ls = lstate >= 7;
            pm->lit[ls][lc] += e->price - p0; pm->lit_n[ls][lc]++;
        }
        return;
    }
    enc_bit(e, &m->is_match[*state][ps], 1);
    if (type == TOK_REP) {
        enc_bit(e, &m->is_rep[*state], 1);
        if (rep_idx == 0) {
            enc_bit(e, &m->is_rep_g0[*state], 0);
            enc_bit(e, &m->is_rep0_long[*state][ps], 1);
        } else {
            enc_bit(e, &m->is_rep_g0[*state], 1);
            if (rep_idx == 1) {
                enc_bit(e, &m->is_rep_g1[*state], 0);
            } else {
                enc_bit(e, &m->is_rep_g1[*state], 1);
                enc_bit(e, &m->is_rep_g2[*state], rep_idx == 2 ? 0 : 1);
            }
        }
        uint64_t pl = e->price;
        encode_len(e, m, len, ps);
        uint64_t p2 = e->price;
        uint32_t tmp = rep[rep_idx];
        for (uint32_t r = rep_idx; r > 0; r--) rep[r] = rep[r - 1];
        rep[0] = tmp;
        *state = st_rep(*state);
        *prev_byte = src[pos + len - 1];
        if (pm) {
            pm->rbase[rep_idx] += pl - p0; pm->r_n[rep_idx]++;
            pm->rlen[ps][len] += p2 - pl; pm->rlen_n[ps][len]++;
        }
        return;
    }
    enc_bit(e, &m->is_rep[*state], 0);
    uint64_t pb = e->price;
    encode_len(e, m, len, ps);
    uint64_t pl = e->price;
    encode_dist(e, m, dist - 1, len);
    uint64_t p2 = e->price;
    for (uint32_t r = 3; r > 0; r--) rep[r] = rep[r - 1];
    rep[0] = dist - 1;
    *state = st_match(*state);
    *prev_byte = src[pos + len - 1];
    if (pm) {
        pm->mbase += pb - p0; pm->m_n++;
        pm->len[ps][len] += pl - pb; pm->len_n[ps][len]++;
        uint32_t slot = dist_slot_of(dist - 1);
        uint32_t ds = (len - 2) < ELZA_DIST_STATES ? (len - 2) : ELZA_DIST_STATES - 1;
        pm->dist[ds][slot] += p2 - pl; pm->dist_n[ds][slot]++;
    }
}

/* ------------------------------------------------------------------ */
/* Prices from the metered greedy pass                                  */
/* ------------------------------------------------------------------ */

typedef struct {
    uint32_t lit[2][ELZA_LIT_CTX];
    uint32_t mbase;
    uint32_t len[ELZA_POS_STATES][ELZA_MAXLEN + 2];
    uint32_t dist[ELZA_DIST_STATES][ELZA_DIST_SLOTS];
    uint32_t rbase[4];
    uint32_t rlen[ELZA_POS_STATES][ELZA_MAXLEN + 2];
} Prices;

static void prices_build(const PriceMeter *pm, Prices *pr) {
    memset(pr, 0, sizeof *pr);
    for (int k = 0; k < 2; k++)
        for (int c = 0; c < ELZA_LIT_CTX; c++)
            pr->lit[k][c] = pm->lit_n[k][c] ? (uint32_t)(pm->lit[k][c] / pm->lit_n[k][c]) : 0;
    uint32_t litsum = 0, litcnt = 0;
    for (int k = 0; k < 2; k++)
        for (int c = 0; c < ELZA_LIT_CTX; c++)
            if (pr->lit[k][c]) { litsum += pr->lit[k][c]; litcnt++; }
    if (!litcnt) { litsum = 64; litcnt = 1; }
    for (int k = 0; k < 2; k++)
        for (int c = 0; c < ELZA_LIT_CTX; c++)
            if (!pr->lit[k][c])
                pr->lit[k][c] = pr->lit[1 - k][c] ? pr->lit[1 - k][c] : litsum / litcnt;
    pr->mbase = pm->m_n ? (uint32_t)(pm->mbase / pm->m_n) : 40;
    for (int ps = 0; ps < ELZA_POS_STATES; ps++) {
        for (int l = 0; l <= ELZA_MAXLEN + 1; l++) {
            pr->len[ps][l] = pm->len_n[ps][l] ? (uint32_t)(pm->len[ps][l] / pm->len_n[ps][l]) : 0;
            pr->rlen[ps][l] = pm->rlen_n[ps][l] ? (uint32_t)(pm->rlen[ps][l] / pm->rlen_n[ps][l]) : 0;
        }
        for (int l = ELZA_MINLEN; l <= ELZA_MAXLEN; l++) {
            if (!pr->len[ps][l])
                for (int d = 1; d < 300; d++) {
                    if (l - d >= 0 && pr->len[ps][l - d]) { pr->len[ps][l] = pr->len[ps][l - d]; break; }
                    if (l + d <= ELZA_MAXLEN && pr->len[ps][l + d]) { pr->len[ps][l] = pr->len[ps][l + d]; break; }
                }
            if (!pr->rlen[ps][l])
                for (int d = 1; d < 300; d++) {
                    if (l - d >= 0 && pr->rlen[ps][l - d]) { pr->rlen[ps][l] = pr->rlen[ps][l - d]; break; }
                    if (l + d <= ELZA_MAXLEN && pr->rlen[ps][l + d]) { pr->rlen[ps][l] = pr->rlen[ps][l + d]; break; }
                }
        }
    }
    for (int ds = 0; ds < ELZA_DIST_STATES; ds++)
        for (int sl = 0; sl < ELZA_DIST_SLOTS; sl++) {
            pr->dist[ds][sl] = pm->dist_n[ds][sl] ? (uint32_t)(pm->dist[ds][sl] / pm->dist_n[ds][sl]) : 0;
            if (!pr->dist[ds][sl]) pr->dist[ds][sl] = (uint32_t)(16 * (6 + (sl >> 1)));
        }
    for (int r = 0; r < 4; r++)
        pr->rbase[r] = pm->r_n[r] ? (uint32_t)(pm->rbase[r] / pm->r_n[r]) : 40;
}

/* ------------------------------------------------------------------ */
/* Encoder                                                             */
/* ------------------------------------------------------------------ */

static uint16_t g_price0[2048];
static void price_init(void) {
    static int done = 0;
    if (done) return;
    done = 1;
    for (int i = 1; i < 2048; i++) {
        double bits = -log2((double)i / 2048.0);
        g_price0[i] = (uint16_t)(bits * 16.0 + 0.5);
    }
    g_price0[0] = 0xFFFF;
}

size_t elza_compress_bound(size_t n) { return n + n / 2 + 4096; }

typedef struct {
    uint32_t cost;
    uint32_t dist;      /* match distance; rep: index stored in repidx */
    uint32_t rep[4];
    uint16_t len;
    uint8_t type;
    uint8_t state;
    uint8_t repidx;
} DpNode;

/* The DP only ever looks ELZA_MAXLEN positions ahead, so a ring of
 * DP_RING nodes holds every live state; a compact record per position
 * keeps the chosen path for backtracking. */
#define DP_RING 512
typedef struct {
    uint32_t dist;
    uint16_t len;
    uint8_t type;
    uint8_t repidx;
} DpRec;

static inline uint32_t min_u32(uint32_t a, uint32_t b) { return a < b ? a : b; }

#define DPN(q) (&dp[(q) & (DP_RING - 1)])

size_t elza_encode(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    if (!n) return 0;
    price_init();
    Finder f;
    finder_init(&f, src, n);

    /* ---- pass 1: greedy parse with price metering (output discarded) --- */
    PriceMeter *pm = calloc(1, sizeof *pm);
    ElzModel *m = malloc(sizeof *m);
    if (!pm || !m) abort();
    model_init(m);
    ElzEnc e;
    uint8_t *scratch = malloc(n + n / 2 + 4096);
    if (!scratch) abort();
    enc_init(&e, scratch, scratch + n + n / 2 + 4096);

    uint32_t rep[4] = {0, 0, 0, 0};
    int state = 0;
    uint32_t pos = 0;
    uint8_t prev_byte = 0;
    while (pos < n) {
        uint32_t lens[8], dists[8];
        int np = find_frontier(&f, pos, lens, dists, 8, ELZA_NICE);
        uint32_t blen = np ? lens[np - 1] : 0;
        uint32_t bdist = np ? dists[np - 1] : 0;
        uint32_t rep_len = 0, rep_idx = 0;
        for (uint32_t r = 0; r < 4; r++) {
            if (rep[r] < pos) {
                uint32_t lim = (uint32_t)(n - pos);
                if (lim > ELZA_MAXLEN) lim = ELZA_MAXLEN;
                uint32_t l = match_len(src + pos - rep[r] - 1, src + pos, lim);
                if (l >= 2 && l > rep_len) { rep_len = l; rep_idx = r; }
            }
        }
        int emit_lit = 0;
        finder_insert(&f, pos);
        if (blen >= ELZA_MINLEN || rep_len >= 2) {
            if (pos + 1 < n) {
                uint32_t l2 = 0, d2 = 0;
                uint32_t hl[1], hd[1];
                if (find_frontier(&f, pos + 1, hl, hd, 1, ELZA_NICE)) { l2 = hl[0]; d2 = hd[0]; }
                (void)d2;
                if (l2 > blen + 1 && l2 > rep_len + 1) emit_lit = 1;
            }
        }
        if (emit_lit || (blen < ELZA_MINLEN && rep_len < 2)) {
            code_token(&e, m, &state, rep, &prev_byte, src, pos, TOK_LIT, 1, 0, 0, pm);
            pos++;
            continue;
        }
        if (rep_len >= 2 && rep_len >= blen) {
            code_token(&e, m, &state, rep, &prev_byte, src, pos, TOK_REP, rep_len, 0, rep_idx, pm);
            for (uint32_t i = 1; i < rep_len; i++) finder_insert(&f, pos + i);
            pos += rep_len;
        } else {
            code_token(&e, m, &state, rep, &prev_byte, src, pos, TOK_MATCH, blen, bdist, 0, pm);
            for (uint32_t i = 1; i < blen; i++) finder_insert(&f, pos + i);
            pos += blen;
        }
    }
    enc_flush(&e);

    Prices pr;
    prices_build(pm, &pr);
    free(pm);
    free(scratch);
    free(m);

#if !ELZA_OPT
    /* no DP: re-run the greedy parse for real */
    model_init(m = malloc(sizeof *m));
    enc_init(&e, dst, dst + cap);
    rep[0] = rep[1] = rep[2] = rep[3] = 0;
    state = 0; pos = 0; prev_byte = 0;
    finder_free(&f);
    finder_init(&f, src, n);
    while (pos < n) {
        uint32_t lens[8], dists[8];
        int np = find_frontier(&f, pos, lens, dists, 8, ELZA_NICE);
        uint32_t blen = np ? lens[np - 1] : 0;
        uint32_t bdist = np ? dists[np - 1] : 0;
        uint32_t rep_len = 0, rep_idx = 0;
        for (uint32_t r = 0; r < 4; r++) {
            if (rep[r] < pos) {
                uint32_t lim = (uint32_t)(n - pos);
                if (lim > ELZA_MAXLEN) lim = ELZA_MAXLEN;
                uint32_t l = 0;
                while (l < lim && src[pos - rep[r] - 1 + l] == src[pos + l]) l++;
                if (l >= 2 && l > rep_len) { rep_len = l; rep_idx = r; }
            }
        }
        int emit_lit = 0;
        finder_insert(&f, pos);
        if (blen >= ELZA_MINLEN || rep_len >= 2) {
            if (pos + 1 < n) {
                uint32_t hl[1], hd[1];
                if (find_frontier(&f, pos + 1, hl, hd, 1, ELZA_NICE)) {
                    if (hl[0] > blen + 1 && hl[0] > rep_len + 1) emit_lit = 1;
                }
            }
        }
        if (emit_lit || (blen < ELZA_MINLEN && rep_len < 2)) {
            code_token(&e, m, &state, rep, &prev_byte, src, pos, TOK_LIT, 1, 0, 0, NULL);
            pos++;
            continue;
        }
        if (rep_len >= 2 && rep_len >= blen) {
            code_token(&e, m, &state, rep, &prev_byte, src, pos, TOK_REP, rep_len, 0, rep_idx, NULL);
            for (uint32_t i = 1; i < rep_len; i++) finder_insert(&f, pos + i);
            pos += rep_len;
        } else {
            code_token(&e, m, &state, rep, &prev_byte, src, pos, TOK_MATCH, blen, bdist, 0, NULL);
            for (uint32_t i = 1; i < blen; i++) finder_insert(&f, pos + i);
            pos += blen;
        }
    }
    enc_flush(&e);
#else
    /* ---- pass 2: DP shortest path with the static prices --------------- */
    DpNode *dp = malloc(DP_RING * sizeof *dp);
    uint32_t *rdist = malloc((n + 1) * sizeof *rdist);
    uint16_t *rmeta = malloc((n + 1) * sizeof *rmeta);
    if (!dp || !rdist || !rmeta) abort();
    uint32_t *tend = NULL;
    uint32_t nt = 0;
    size_t best_sz = 0;
    int iters = dp_iters();
    for (int it = 0; it < iters; it++) {
        for (int i = 0; i < DP_RING; i++) dp[i].cost = 0xFFFFFFFFu;
        DPN(0)->cost = 0;
        DPN(0)->state = 0;
        DPN(0)->rep[0] = DPN(0)->rep[1] = DPN(0)->rep[2] = DPN(0)->rep[3] = 0;

        finder_free(&f);
        finder_init(&f, src, n);
        for (uint32_t q = 0; q < n; q++) {
            DpNode *cq = DPN(q);
            if (cq->cost == 0xFFFFFFFFu) { finder_insert(&f, q); continue; }
            uint32_t cost = cq->cost;
            int st = cq->state;
            const uint32_t *rq = cq->rep;
            if (q) {
                rdist[q] = cq->dist;
                rmeta[q] = (uint16_t)(cq->len | (cq->type << 9) | (cq->repidx << 11));
            }
            uint32_t ps = q & (ELZA_POS_STATES - 1);

            /* literal */
            {
                uint32_t nc = cost + pr.lit[st >= 7][q ? (uint32_t)(src[q - 1] >> (8 - ELZA_LC)) : 0];
                DpNode *t = DPN(q + 1);
                if (nc < t->cost) {
                    t->cost = nc; t->len = 1; t->dist = 0; t->type = TOK_LIT;
                    t->state = (uint8_t)st_literal(st);
                    memcpy(t->rep, rq, sizeof t->rep);
                }
            }
            /* rep matches */
            for (uint32_t r = 0; r < 4; r++) {
                if (rq[r] >= q) continue;
                uint32_t lim = (uint32_t)(n - q);
                if (lim > ELZA_MAXLEN) lim = ELZA_MAXLEN;
                uint32_t l = match_len(src + q - rq[r] - 1, src + q, lim);
                if (l < 2) continue;
                uint32_t maxl = min_u32(l, 32);
                for (uint32_t L = 2; L <= maxl + (l > maxl ? 1 : 0); L++) {
                    uint32_t LL = L <= maxl ? L : l;
                    uint32_t nc = cost + pr.rbase[r] + pr.rlen[ps][LL];
                    DpNode *t = DPN(q + LL);
                    if (nc < t->cost) {
                        t->cost = nc; t->len = (uint16_t)LL; t->dist = 0; t->type = TOK_REP;
                        t->repidx = (uint8_t)r;
                        t->state = (uint8_t)st_rep(st);
                        uint32_t tmp = rq[r];
                        for (uint32_t z = r; z > 0; z--) t->rep[z] = rq[z - 1];
                        t->rep[0] = tmp;
                        for (uint32_t z = r + 1; z < 4; z++) t->rep[z] = rq[z];
                    }
                }
            }
            /* normal matches from the frontier */
            {
                uint32_t lens[8], dists[8];
                int np = find_frontier(&f, q, lens, dists, 8, ELZA_NICE);
                for (int i = 0; i < np; i++) {
                    uint32_t L0 = lens[i], d = dists[i];
                    uint32_t slot = dist_slot_of(d - 1);
                    for (uint32_t L = ELZA_MINLEN; L <= L0; L++) {
                        if (i + 1 < np && L < lens[i]) {
                            if (L != lens[i] - 1 && L != lens[i] - 2 && L > 12) continue;
                        }
                        uint32_t ds = (L - 2) < ELZA_DIST_STATES ? (L - 2) : ELZA_DIST_STATES - 1;
                        uint32_t nc = cost + pr.mbase + pr.len[ps][L] + pr.dist[ds][slot];
                        DpNode *t = DPN(q + L);
                        if (nc < t->cost) {
                            t->cost = nc; t->len = (uint16_t)L; t->dist = d; t->type = TOK_MATCH;
                            t->state = (uint8_t)st_match(st);
                            t->rep[0] = d - 1; t->rep[1] = rq[0];
                            t->rep[2] = rq[1]; t->rep[3] = rq[2];
                        }
                    }
                }
            }
            cq->cost = 0xFFFFFFFFu;
            finder_insert(&f, q);
        }
        {
            DpNode *t = DPN((uint32_t)n);
            rdist[n] = t->dist;
            rmeta[n] = (uint16_t)(t->len | (t->type << 9) | (t->repidx << 11));
        }

        /* backtrack into tend[0..nt) (token end positions, in order) */
        {
            uint32_t q = (uint32_t)n;
            nt = 0;
            while (q > 0) { q -= (rmeta[q] & 511); nt++; }
            free(tend);
            tend = malloc((nt + 1) * sizeof(uint32_t));
            uint32_t k = nt;
            q = (uint32_t)n;
            while (q > 0) { tend[--k] = q; q -= (rmeta[q] & 511); }
        }

        /* Encode this path with the real model.  That gives its exact
         * size - so the best of all iterations is kept, never a worse
         * later parse - and, when another iteration follows, the prices
         * that iteration is metered with. */
        PriceMeter *pm2 = calloc(1, sizeof *pm2);
        ElzModel *m2 = malloc(sizeof *m2);
        uint8_t *scr = malloc(n + n / 2 + 4096);
        if (!pm2 || !m2 || !scr) abort();
        model_init(m2);
        ElzEnc e2;
        enc_init(&e2, scr, scr + n + n / 2 + 4096);
        uint32_t r2[4] = {0, 0, 0, 0};
        int st2 = 0;
        uint8_t pv2 = 0;
        for (uint32_t i = 0; i < nt; i++) {
            uint32_t qe = tend[i];
            uint32_t qq = qe - (rmeta[qe] & 511);
            code_token(&e2, m2, &st2, r2, &pv2, src, qq,
                       (rmeta[qe] >> 9) & 3, rmeta[qe] & 511, rdist[qe],
                       (rmeta[qe] >> 11) & 3, pm2);
        }
        enc_flush(&e2);
        size_t sz = (size_t)(e2.out - scr);
        if (best_sz == 0 || sz < best_sz) {
            best_sz = sz;
            memcpy(dst, scr, sz);
        }
        if (it + 1 < iters) prices_build(pm2, &pr);
        free(pm2); free(m2); free(scr);
    }
    free(tend);
    free(dp);
    free(rdist);
    free(rmeta);
    finder_free(&f);
    return best_sz;
#endif
    free(m);
    finder_free(&f);
    return (size_t)(e.out - dst);
}

/* LZ copy: non-overlapping volume is copied in 16-byte chunks; the last
 * chunk may over-copy up to 15 bytes, which a later token always rewrites
 * (guarded at the end of the buffer).  Overlapping copies take the exact
 * byte loop. */
static inline void lz_copy(uint8_t *base, uint32_t pos, uint32_t dist, uint32_t len, uint32_t n) {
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
        /* overlapping run: seed dist bytes, then double the filled region */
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

/* ------------------------------------------------------------------ */
/* Decoder                                                             */
/* ------------------------------------------------------------------ */

size_t elza_decode(const uint8_t *src, size_t srclen, uint8_t *dst, size_t n) {
    if (!n) return 0;
    ElzModel *m = malloc(sizeof *m);
    if (!m) abort();
    model_init(m);
    ElzDec d;
    dec_init(&d, src, src + srclen);
    uint16_t *const nxt0 = g_nxt, *const nxt1 = g_nxt + 2048;
    uint32_t rep[4] = {0, 0, 0, 0};
    int state = 0;
    uint32_t pos = 0;
    uint8_t prev_byte = 0;
    while (pos < n) {
        uint32_t ps = pos & (ELZA_POS_STATES - 1);
        if (!dec_bit(&d, &m->is_match[state][ps], nxt0, nxt1)) {
            uint16_t *probs = m->lit[prev_byte >> (8 - ELZA_LC)];
            uint32_t mnode = 1;
            if (state >= 7 && rep[0] < pos) {
                uint32_t match_byte = dst[pos - rep[0] - 1];
                uint32_t offs = 0x100;
#define LITM_STEP() do { \
                    match_byte <<= 1; \
                    uint32_t mb = match_byte & offs; \
                    uint32_t bit = (uint32_t)dec_bit(&d, &probs[offs + mb + mnode], nxt0, nxt1); \
                    mnode = (mnode << 1) | bit; \
                    offs &= ~(match_byte ^ mnode); \
                } while (0)
                LITM_STEP(); LITM_STEP(); LITM_STEP(); LITM_STEP();
                LITM_STEP(); LITM_STEP(); LITM_STEP(); LITM_STEP();
#undef LITM_STEP
            } else {
                mnode = dec_tree2(&d, probs, mnode, nxt0, nxt1);
                mnode = dec_tree2(&d, probs, mnode, nxt0, nxt1);
                mnode = dec_tree2(&d, probs, mnode, nxt0, nxt1);
                mnode = dec_tree2(&d, probs, mnode, nxt0, nxt1);
            }
            uint8_t b = (uint8_t)(mnode - 256);
            dst[pos++] = b;
            prev_byte = b;
            state = st_literal(state);
            continue;
        }
        if (dec_bit(&d, &m->is_rep[state], nxt0, nxt1)) {
            uint32_t idx;
            if (!dec_bit(&d, &m->is_rep_g0[state], nxt0, nxt1)) {
                idx = 0;
                if (!dec_bit(&d, &m->is_rep0_long[state][ps], nxt0, nxt1)) {
                    if (rep[0] + 1 > pos) return (size_t)-1;
                    dst[pos] = dst[pos - rep[0] - 1];
                    pos++;
                    prev_byte = dst[pos - 1];
                    state = st_rep(state);
                    continue;
                }
            } else {
                if (!dec_bit(&d, &m->is_rep_g1[state], nxt0, nxt1)) idx = 1;
                else if (!dec_bit(&d, &m->is_rep_g2[state], nxt0, nxt1)) idx = 2;
                else idx = 3;
            }
            uint32_t len = decode_len(&d, m, ps, nxt0, nxt1);
            uint32_t tmp = rep[idx];
            for (uint32_t r = idx; r > 0; r--) rep[r] = rep[r - 1];
            rep[0] = tmp;
            if (rep[0] + 1 > pos || pos + len > n) return (size_t)-1;
            lz_copy(dst, pos, rep[0] + 1, len, (uint32_t)n);
            pos += len;
            prev_byte = dst[pos - 1];
            state = st_rep(state);
        } else {
            uint32_t len = decode_len(&d, m, ps, nxt0, nxt1);
            uint32_t dist = decode_dist(&d, m, len, nxt0, nxt1) + 1;
            if (dist > pos || pos + len > n) return (size_t)-1;
            lz_copy(dst, pos, dist, len, (uint32_t)n);
            pos += len;
            prev_byte = dst[pos - 1];
            for (uint32_t r = 3; r > 0; r--) rep[r] = rep[r - 1];
            rep[0] = dist - 1;
            state = st_match(state);
        }
    }
    free(m);
    return n;
}
