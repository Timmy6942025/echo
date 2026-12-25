/* elza.c - lab prototype: LZ77 + binary context-modeled arithmetic coding.
 *
 * Two encode modes:
 *   ELZA_OPT=0 : greedy parse with one-step lazy matching
 *   ELZA_OPT=1 : price-metered greedy pass, then a shortest-path DP parse
 *                over (literal | match lengths | rep matches), then the
 *                final encode of the chosen path.
 *
 * Decoder is a single forward pass; the format is identical for both
 * parses (the parse only chooses tokens).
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
#include <stdatomic.h>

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
    uint64_t low;
    uint32_t range;
    uint8_t cache;
    uint64_t cache_size;
    uint8_t *out;
    uint8_t *end;
    uint64_t price;     /* cost in 1/16 bit units */
} ElzEnc;

static uint16_t g_price0[2048];
static inline uint32_t price_bit(uint16_t prob, int bit) {
    return g_price0[bit ? (2048 - prob) : prob];
}

static inline void enc_shift_low(ElzEnc *e) {
    if ((uint32_t)(e->low >> 32) != 0 || (uint32_t)e->low < 0xFF000000u) {
        uint8_t carry = (uint8_t)(e->low >> 32);
        if (e->out < e->end) *e->out++ = (uint8_t)(e->cache + carry);
        for (uint64_t q = 1; q < e->cache_size; q++)
            if (e->out < e->end) *e->out++ = (uint8_t)(0xFF + carry);
        e->cache = (uint8_t)(e->low >> 24);
        e->cache_size = 1;
    } else {
        e->cache_size++;
    }
    e->low = (uint32_t)e->low << 8;
}

static inline void enc_init(ElzEnc *e, uint8_t *out, uint8_t *end) {
    e->low = 0; e->range = 0xFFFFFFFFu; e->cache = 0; e->cache_size = 1;
    e->out = out; e->end = end; e->price = 0;
}

static inline void enc_bit(ElzEnc *e, uint16_t *prob, int bit) {
    e->price += price_bit(*prob, bit);
    uint32_t bound = (e->range >> 11) * *prob;
    if (!bit) {
        e->range = bound;
        *prob = g_nxt[*prob];
    } else {
        e->low += bound;
        e->range -= bound;
        *prob = g_nxt[2048 + *prob];
    }
    while (e->range < (1u << 24)) {
        e->range <<= 8;
        enc_shift_low(e);
    }
}

static inline void enc_direct(ElzEnc *e, uint32_t value, int nbits) {
    for (int i = nbits - 1; i >= 0; i--) {
        e->range >>= 1;
        if ((value >> i) & 1) e->low += e->range;
        while (e->range < (1u << 24)) {
            e->range <<= 8;
            enc_shift_low(e);
        }
    }
    e->price += (uint64_t)nbits * 16;
}

static inline void enc_flush(ElzEnc *e) {
    for (int i = 0; i < 5; i++) enc_shift_low(e);
}

typedef struct {
    uint32_t range, code;
    const uint8_t *in;
    const uint8_t *end;
} ElzDec;

/* Range-coder byte read: a malformed stream can drive the decoder past
 * the input; return zeroes there (the same bytes the 16-byte padding
 * supplies) instead of reading out of bounds. */
static inline uint8_t dec_byte(const uint8_t **in, const uint8_t *end) {
    return *in < end ? *(*in)++ : 0;
}

static inline void dec_init(ElzDec *d, const uint8_t *in, const uint8_t *end) {
    d->in = in;
    d->end = end;
    d->range = 0xFFFFFFFFu; d->code = 0;
    for (int i = 0; i < 5; i++)
        d->code = (d->code << 8) | dec_byte(&d->in, end);
}

static __attribute__((always_inline)) inline int dec_bit(ElzDec *d, uint16_t *prob) {
    uint32_t range = d->range, code = d->code;
    uint32_t p = *prob;
    uint32_t bound = (range >> 11) * p;
    uint32_t bit = (uint32_t)(code >= bound);
    uint32_t mask = 0u - bit;
    code -= bound & mask;
    range = bound + ((range - bound - bound) & mask);
    *prob = g_nxt[p + (bit << 11)];
    if (__builtin_expect((range >> 24) == 0, 0)) {
        const uint8_t *in = d->in;
        range <<= 8;
        code = (code << 8) | dec_byte(&in, d->end);
        if ((range >> 24) == 0) {
            range <<= 8;
            code = (code << 8) | dec_byte(&in, d->end);
        }
        d->in = in;
    }
    d->range = range; d->code = code;
    return (int)bit;
}

static __attribute__((always_inline)) inline uint32_t dec_direct(ElzDec *d, int nbits) {
    uint32_t res = 0;
    uint32_t range = d->range, code = d->code;
    for (int i = 0; i < nbits; i++) {
        range >>= 1;
        uint32_t bit = (uint32_t)(code >= range);
        code -= range & (0u - bit);
        res = (res << 1) | bit;
        if (__builtin_expect((range >> 24) == 0, 0)) {
            const uint8_t *in = d->in;
            range <<= 8;
            code = (code << 8) | dec_byte(&in, d->end);
            d->in = in;
        }
    }
    d->range = range; d->code = code;
    return res;
}

/* MSB-first bit tree of 2^bits nodes, node index starts at 1. */
static inline void enc_tree(ElzEnc *e, uint16_t *probs, int bits, uint32_t sym) {
    uint32_t m = 1;
    for (int i = bits - 1; i >= 0; i--) {
        int b = (sym >> i) & 1;
        enc_bit(e, &probs[m], b);
        m = (m << 1) | (uint32_t)b;
    }
}

static __attribute__((always_inline)) inline uint32_t dec_tree(ElzDec *d, uint16_t *probs, int bits) {
    uint32_t m = 1;
    for (int i = 0; i < bits; i++) m = (m << 1) | (uint32_t)dec_bit(d, &probs[m]);
    return m - (1u << bits);
}

/* LSB-first bit tree (distances). */
static inline void enc_rtree(ElzEnc *e, uint16_t *probs, int bits, uint32_t sym) {
    uint32_t m = 1;
    for (int i = 0; i < bits; i++) {
        int b = (sym >> i) & 1;
        enc_bit(e, &probs[m], b);
        m = (m << 1) | (uint32_t)b;
    }
}

static __attribute__((always_inline)) inline uint32_t dec_rtree(ElzDec *d, uint16_t *probs, int bits) {
    uint32_t m = 1, sym = 0;
    for (int i = 0; i < bits; i++) {
        int b = dec_bit(d, &probs[m]);
        m = (m << 1) | (uint32_t)b;
        sym |= (uint32_t)b << i;
    }
    return sym;
}

/* Speculative bit-tree decoders: the pair (p[2m], p[2m+1]) is loaded
 * one step ahead so the next probability is a select, not a dependent
 * load.  `bits` is a compile-time constant at every call site. */
static __attribute__((always_inline)) inline uint32_t dec_tree_spec(ElzDec *d, uint16_t *p, int bits) {
    uint32_t range = d->range, code = d->code;
    const uint8_t *in = d->in;
    uint32_t m = 1;
    uint32_t prob = p[1];
    uint32_t pair;
    memcpy(&pair, p + 2, 4);
#pragma GCC unroll 8
    for (int i = 0; i < bits; i++) {
        uint32_t bound = (range >> 11) * prob;
        uint32_t bit = (uint32_t)(code >= bound);
        uint32_t mask = 0u - bit;
        code -= bound & mask;
        range = bound + ((range - bound - bound) & mask);
        uint32_t p_next = bit ? (pair >> 16) : (pair & 0xFFFFu);
        uint32_t m_next = (m << 1) | bit;
        if (i + 2 < bits) memcpy(&pair, p + (m_next << 1), 4);
        p[m] = g_nxt[prob + (bit << 11)];
        m = m_next;
        prob = p_next;
        if (__builtin_expect((range >> 24) == 0, 0)) {
            range <<= 8;
            code = (code << 8) | dec_byte(&in, d->end);
            if ((range >> 24) == 0) {
                range <<= 8;
                code = (code << 8) | dec_byte(&in, d->end);
            }
        }
    }
    d->range = range; d->code = code; d->in = in;
    return m - (1u << bits);
}

static __attribute__((always_inline)) inline uint32_t dec_rtree_spec(ElzDec *d, uint16_t *p, int bits) {
    uint32_t range = d->range, code = d->code;
    const uint8_t *in = d->in;
    uint32_t m = 1, sym = 0;
    uint32_t prob = p[1];
    uint32_t pair;
    memcpy(&pair, p + 2, 4);
#pragma GCC unroll 5
    for (int i = 0; i < bits; i++) {
        uint32_t bound = (range >> 11) * prob;
        uint32_t bit = (uint32_t)(code >= bound);
        uint32_t mask = 0u - bit;
        code -= bound & mask;
        range = bound + ((range - bound - bound) & mask);
        uint32_t p_next = bit ? (pair >> 16) : (pair & 0xFFFFu);
        uint32_t m_next = (m << 1) | bit;
        if (i + 2 < bits) memcpy(&pair, p + (m_next << 1), 4);
        p[m] = g_nxt[prob + (bit << 11)];
        m = m_next;
        prob = p_next;
        sym |= bit << i;
        if (__builtin_expect((range >> 24) == 0, 0)) {
            range <<= 8;
            code = (code << 8) | dec_byte(&in, d->end);
            if ((range >> 24) == 0) {
                range <<= 8;
                code = (code << 8) | dec_byte(&in, d->end);
            }
        }
    }
    d->range = range; d->code = code; d->in = in;
    return sym;
}

static __attribute__((always_inline)) inline uint32_t dec_tree3(ElzDec *d, uint16_t *p) {
    return dec_tree_spec(d, p, 3);
}
static __attribute__((always_inline)) inline uint32_t dec_tree6(ElzDec *d, uint16_t *p) {
    return dec_tree_spec(d, p, 6);
}
static __attribute__((always_inline)) inline uint32_t dec_tree8(ElzDec *d, uint16_t *p) {
    return dec_tree_spec(d, p, 8);
}
static __attribute__((always_inline)) inline uint32_t dec_rtree4(ElzDec *d, uint16_t *p) {
    return dec_rtree_spec(d, p, 4);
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
    /* Literal contexts first, padded to a 2 KiB stride so the context
     * pointer is m + (prev_byte & 0xF8) << 8. */
    uint16_t lit[ELZA_LIT_CTX][1024];
    uint16_t is_match[ELZA_STATES][ELZA_POS_STATES];
    uint16_t is_rep[ELZA_STATES];
    uint16_t is_rep_g0[ELZA_STATES];
    uint16_t is_rep_g1[ELZA_STATES];
    uint16_t is_rep_g2[ELZA_STATES];
    uint16_t is_rep0_long[ELZA_STATES][ELZA_POS_STATES];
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

static const uint8_t st_lit_tab[12] = {0,0,0,0,1,2,3,4,5,6,4,5};
static const uint8_t st_match_tab[12] = {7,7,7,7,7,7,7,10,10,10,10,10};
static const uint8_t st_rep_tab[12] = {8,8,8,8,8,8,8,11,11,11,11,11};
static inline int st_literal(int s) { return st_lit_tab[s]; }
static inline int st_match(int s) { return st_match_tab[s]; }
static inline int st_rep(int s) { return st_rep_tab[s]; }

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

static __attribute__((always_inline)) inline uint32_t decode_len(ElzDec *d, ElzModel *m, uint32_t ps) {
    if (!dec_bit(d, &m->len_choice[0]))
        return 2 + dec_tree3(d, m->len_low[ps]);
    if (!dec_bit(d, &m->len_choice[1]))
        return 2 + ELZA_LEN_LOW + dec_tree3(d, m->len_mid[ps]);
    return 2 + ELZA_LEN_LOW + ELZA_LEN_MID + dec_tree8(d, m->len_high);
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

static __attribute__((always_inline)) inline uint32_t decode_dist(ElzDec *d, ElzModel *m, uint32_t len) {
    uint32_t ds = (len - 2) < ELZA_DIST_STATES ? (len - 2) : ELZA_DIST_STATES - 1;
    uint32_t slot = dec_tree6(d, m->dist_slot[ds]);
    if (slot < 4) return slot;
    int bits = (int)(slot >> 1) - 1;
    uint32_t base = (2 | (slot & 1)) << bits;
    uint32_t rem;
    if (slot < 14) {
        rem = dec_rtree(d, m->dist_special + 114 + base - slot - 1, bits);
    } else {
        rem = dec_direct(d, bits - ELZA_ALIGN_BITS) << ELZA_ALIGN_BITS;
        rem |= dec_rtree4(d, m->align);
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
            for (int i = 7; i >= 0; i--) {
                int b = (sym >> i) & 1;
                enc_bit(e, &probs[mnode], b);
                mnode = (mnode << 1) | (uint32_t)b;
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
    static _Atomic int state = 0;   /* 0 = uninit, 1 = filling, 2 = done */
    if (atomic_load_explicit(&state, memory_order_acquire) == 2) return;
    int expected = 0;
    if (atomic_compare_exchange_strong_explicit(&state, &expected, 1,
            memory_order_acq_rel, memory_order_acquire)) {
        for (int i = 1; i < 2048; i++) {
            double bits = -log2((double)i / 2048.0);
            g_price0[i] = (uint16_t)(bits * 16.0 + 0.5);
        }
        g_price0[0] = 0xFFFF;
        atomic_store_explicit(&state, 2, memory_order_release);
    } else {
        while (atomic_load_explicit(&state, memory_order_acquire) != 2) { }
    }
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

size_t elza_encode_dict(const uint8_t *src, size_t n, const uint8_t *dict,
                        size_t dictlen, uint8_t *dst, size_t cap) {
    if (!n) return 0;
    price_init();
    size_t total = dictlen + n;
    uint8_t *buf = malloc(total ? total : 1);
    if (!buf) abort();
    if (dictlen) memcpy(buf, dict, dictlen);
    memcpy(buf + dictlen, src, n);
    Finder f;
    finder_init(&f, buf, total);
    for (uint32_t i = 0; i < dictlen; i++) finder_insert(&f, i);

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
    uint32_t pos = (uint32_t)dictlen;
    uint8_t prev_byte = dictlen ? buf[dictlen - 1] : 0;
    while (pos < total) {
        uint32_t lens[8], dists[8];
        int np = find_frontier(&f, pos, lens, dists, 8, ELZA_NICE);
        uint32_t blen = np ? lens[np - 1] : 0;
        uint32_t bdist = np ? dists[np - 1] : 0;
        uint32_t rep_len = 0, rep_idx = 0;
        for (uint32_t r = 0; r < 4; r++) {
            if (rep[r] < pos) {
                uint32_t lim = (uint32_t)(total - pos);
                if (lim > ELZA_MAXLEN) lim = ELZA_MAXLEN;
                uint32_t l = match_len(buf + pos - rep[r] - 1, buf + pos, lim);
                if (l >= 2 && l > rep_len) { rep_len = l; rep_idx = r; }
            }
        }
        int emit_lit = 0;
        finder_insert(&f, pos);
        if (blen >= ELZA_MINLEN || rep_len >= 2) {
            if (pos + 1 < total) {
                uint32_t l2 = 0, d2 = 0;
                uint32_t hl[1], hd[1];
                if (find_frontier(&f, pos + 1, hl, hd, 1, ELZA_NICE)) { l2 = hl[0]; d2 = hd[0]; }
                (void)d2;
                if (l2 > blen + 1 && l2 > rep_len + 1) emit_lit = 1;
            }
        }
        if (emit_lit || (blen < ELZA_MINLEN && rep_len < 2)) {
            code_token(&e, m, &state, rep, &prev_byte, buf, pos, TOK_LIT, 1, 0, 0, pm);
            pos++;
            continue;
        }
        if (rep_len >= 2 && rep_len >= blen) {
            code_token(&e, m, &state, rep, &prev_byte, buf, pos, TOK_REP, rep_len, 0, rep_idx, pm);
            for (uint32_t i = 1; i < rep_len; i++) finder_insert(&f, pos + i);
            pos += rep_len;
        } else {
            code_token(&e, m, &state, rep, &prev_byte, buf, pos, TOK_MATCH, blen, bdist, 0, pm);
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
    state = 0; pos = (uint32_t)dictlen; prev_byte = dictlen ? buf[dictlen - 1] : 0;
    finder_free(&f);
    finder_init(&f, buf, total);
    for (uint32_t i = 0; i < dictlen; i++) finder_insert(&f, i);
    while (pos < total) {
        uint32_t lens[8], dists[8];
        int np = find_frontier(&f, pos, lens, dists, 8, ELZA_NICE);
        uint32_t blen = np ? lens[np - 1] : 0;
        uint32_t bdist = np ? dists[np - 1] : 0;
        uint32_t rep_len = 0, rep_idx = 0;
        for (uint32_t r = 0; r < 4; r++) {
            if (rep[r] < pos) {
                uint32_t lim = (uint32_t)(total - pos);
                if (lim > ELZA_MAXLEN) lim = ELZA_MAXLEN;
                uint32_t l = 0;
                while (l < lim && buf[pos - rep[r] - 1 + l] == buf[pos + l]) l++;
                if (l >= 2 && l > rep_len) { rep_len = l; rep_idx = r; }
            }
        }
        int emit_lit = 0;
        finder_insert(&f, pos);
        if (blen >= ELZA_MINLEN || rep_len >= 2) {
            if (pos + 1 < total) {
                uint32_t hl[1], hd[1];
                if (find_frontier(&f, pos + 1, hl, hd, 1, ELZA_NICE)) {
                    if (hl[0] > blen + 1 && hl[0] > rep_len + 1) emit_lit = 1;
                }
            }
        }
        if (emit_lit || (blen < ELZA_MINLEN && rep_len < 2)) {
            code_token(&e, m, &state, rep, &prev_byte, buf, pos, TOK_LIT, 1, 0, 0, NULL);
            pos++;
            continue;
        }
        if (rep_len >= 2 && rep_len >= blen) {
            code_token(&e, m, &state, rep, &prev_byte, buf, pos, TOK_REP, rep_len, 0, rep_idx, NULL);
            for (uint32_t i = 1; i < rep_len; i++) finder_insert(&f, pos + i);
            pos += rep_len;
        } else {
            code_token(&e, m, &state, rep, &prev_byte, buf, pos, TOK_MATCH, blen, bdist, 0, NULL);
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
        DPN((uint32_t)dictlen)->cost = 0;
        DPN((uint32_t)dictlen)->state = 0;
        DPN((uint32_t)dictlen)->rep[0] = DPN((uint32_t)dictlen)->rep[1] = 0;
        DPN((uint32_t)dictlen)->rep[2] = DPN((uint32_t)dictlen)->rep[3] = 0;

        finder_free(&f);
        finder_init(&f, buf, total);
        for (uint32_t i = 0; i < dictlen; i++) finder_insert(&f, i);
        for (uint32_t q = (uint32_t)dictlen; q < total; q++) {
            DpNode *cq = DPN(q);
            if (cq->cost == 0xFFFFFFFFu) { finder_insert(&f, q); continue; }
            uint32_t cost = cq->cost;
            int st = cq->state;
            const uint32_t *rq = cq->rep;
            if (q > dictlen) {
                rdist[q - dictlen] = cq->dist;
                rmeta[q - dictlen] = (uint16_t)(cq->len | (cq->type << 9) | (cq->repidx << 11));
            }
            uint32_t ps = q & (ELZA_POS_STATES - 1);

            /* literal */
            {
                uint32_t nc = cost + pr.lit[st >= 7][q ? (uint32_t)(buf[q - 1] >> (8 - ELZA_LC)) : 0];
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
                uint32_t lim = (uint32_t)(total - q);
                if (lim > ELZA_MAXLEN) lim = ELZA_MAXLEN;
                uint32_t l = match_len(buf + q - rq[r] - 1, buf + q, lim);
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
            DpNode *t = DPN((uint32_t)total);
            rdist[n] = t->dist;
            rmeta[n] = (uint16_t)(t->len | (t->type << 9) | (t->repidx << 11));
        }

        /* backtrack into tend[0..nt) (token end positions, in order) */
        {
            uint32_t q = (uint32_t)total;
            nt = 0;
            while (q > dictlen) { q -= (rmeta[q - dictlen] & 511); nt++; }
            free(tend);
            tend = malloc((nt + 1) * sizeof(uint32_t));
            uint32_t k = nt;
            q = (uint32_t)total;
            while (q > dictlen) { tend[--k] = q; q -= (rmeta[q - dictlen] & 511); }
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
        uint8_t pv2 = dictlen ? buf[dictlen - 1] : 0;
        for (uint32_t i = 0; i < nt; i++) {
            uint32_t qe = tend[i];
            uint32_t qq = qe - (rmeta[qe - dictlen] & 511);
            code_token(&e2, m2, &st2, r2, &pv2, buf, qq,
                       (rmeta[qe - dictlen] >> 9) & 3, rmeta[qe - dictlen] & 511,
                       rdist[qe - dictlen], (rmeta[qe - dictlen] >> 11) & 3, pm2);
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
    free(buf);
    return best_sz;
#endif
    free(m);
    finder_free(&f);
    free(buf);
    return (size_t)(e.out - dst);
}

size_t elza_encode(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    return elza_encode_dict(src, n, NULL, 0, dst, cap);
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

/* Plain 8-bit literal tree with pipelined speculative child loads: the
 * pair (p[2m], p[2m+1]) is loaded one step ahead so the next probability
 * is a select instead of a dependent load. */
static __attribute__((always_inline)) inline uint32_t dec_lit8(ElzDec *d, uint16_t *probs) {
    uint32_t range = d->range, code = d->code;
    const uint8_t *in = d->in;
    uint32_t m = 1;
    uint32_t prob = probs[1];
    uint32_t pair;
    memcpy(&pair, (const uint8_t *)probs + 4, 4);
#define LIT8_STEP() do { \
        uint32_t bound = (range >> 11) * prob; \
        uint32_t bit = (uint32_t)(code >= bound); \
        uint32_t mask = 0u - bit; \
        code -= bound & mask; \
        range = bound + ((range - bound - bound) & mask); \
        uint32_t p_next = bit ? (pair >> 16) : (pair & 0xFFFFu); \
        uint32_t m_next = (m << 1) | bit; \
        memcpy(&pair, (const uint8_t *)probs + ((size_t)m_next << 2), 4); \
        probs[m] = g_nxt[prob + (bit << 11)]; \
        m = m_next; \
        prob = p_next; \
        if (__builtin_expect((range >> 24) == 0, 0)) { \
            range <<= 8; \
            code = (code << 8) | dec_byte(&in, d->end); \
            if ((range >> 24) == 0) { \
                range <<= 8; \
                code = (code << 8) | dec_byte(&in, d->end); \
            } \
        } \
    } while (0)
    LIT8_STEP(); LIT8_STEP(); LIT8_STEP(); LIT8_STEP();
    LIT8_STEP(); LIT8_STEP(); LIT8_STEP(); LIT8_STEP();
#undef LIT8_STEP
    d->range = range; d->code = code; d->in = in;
    return m - 256;
}

/* Matched-literal tree: the per-step probability base is determined by
 * the match byte alone (0x100 while its leading bits are zero, 0x200 on
 * the first one bit, 0 afterwards), so the child pair can be loaded one
 * step ahead exactly as in the plain literal tree. */
static const uint16_t litm_base[9][8] = {
    {0x200, 0, 0, 0, 0, 0, 0, 0},
    {0x100, 0x200, 0, 0, 0, 0, 0, 0},
    {0x100, 0x100, 0x200, 0, 0, 0, 0, 0},
    {0x100, 0x100, 0x100, 0x200, 0, 0, 0, 0},
    {0x100, 0x100, 0x100, 0x100, 0x200, 0, 0, 0},
    {0x100, 0x100, 0x100, 0x100, 0x100, 0x200, 0, 0},
    {0x100, 0x100, 0x100, 0x100, 0x100, 0x100, 0x200, 0},
    {0x100, 0x100, 0x100, 0x100, 0x100, 0x100, 0x100, 0x200},
    {0x100, 0x100, 0x100, 0x100, 0x100, 0x100, 0x100, 0x100},
};
static __attribute__((always_inline)) inline uint32_t dec_lit8_m(ElzDec *d, uint16_t *probs, uint32_t k) {
    uint32_t range = d->range, code = d->code;
    const uint8_t *in = d->in;
    const uint16_t *b = litm_base[k];
    uint32_t m = 1;
    uint32_t prob = probs[b[0] + 1];
    uint32_t pair;
    memcpy(&pair, probs + b[1] + 2, 4);
#define LITM_STEP(i, LOAD) do { \
        uint32_t bound = (range >> 11) * prob; \
        uint32_t bit = (uint32_t)(code >= bound); \
        uint32_t mask = 0u - bit; \
        code -= bound & mask; \
        range = bound + ((range - bound - bound) & mask); \
        uint32_t p_next = bit ? (pair >> 16) : (pair & 0xFFFFu); \
        uint32_t m_next = (m << 1) | bit; \
        if (LOAD) memcpy(&pair, probs + b[(i) + 2] + (m_next << 1), 4); \
        probs[b[i] + m] = g_nxt[prob + (bit << 11)]; \
        m = m_next; \
        prob = p_next; \
        if (__builtin_expect((range >> 24) == 0, 0)) { \
            range <<= 8; \
            code = (code << 8) | dec_byte(&in, d->end); \
            if ((range >> 24) == 0) { \
                range <<= 8; \
                code = (code << 8) | dec_byte(&in, d->end); \
            } \
        } \
    } while (0)
    LITM_STEP(0, 1); LITM_STEP(1, 1); LITM_STEP(2, 1); LITM_STEP(3, 1);
    LITM_STEP(4, 1); LITM_STEP(5, 1); LITM_STEP(6, 0); LITM_STEP(7, 0);
#undef LITM_STEP
    d->range = range; d->code = code; d->in = in;
    return m - 256;
}

size_t elza_decode(const uint8_t *src, size_t srclen, uint8_t *dst, size_t n) {
    if (!n) return 0;
    uint8_t *pin = malloc(srclen + 16);
    if (!pin) abort();
    if (srclen) memcpy(pin, src, srclen);
    memset(pin + srclen, 0, 16);
    ElzModel *m = malloc(sizeof *m);
    if (!m) abort();
    model_init(m);
    ElzDec d;
    dec_init(&d, pin, pin + srclen);
    uint32_t rep[4] = {0, 0, 0, 0};
    int state = 0;
    uint32_t pos = 0;
    uint8_t prev_byte = 0;
    while (pos < n) {
        uint32_t ps = pos & (ELZA_POS_STATES - 1);
        if (!dec_bit(&d, &m->is_match[state][ps])) {
            uint16_t *probs = (uint16_t *)((uint8_t *)m + ((size_t)(prev_byte & 0xF8) << 8));
            uint32_t mo;
            if (state >= 7 && rep[0] < pos) {
                uint32_t match_byte = dst[pos - rep[0] - 1];
                uint32_t k = match_byte ? (uint32_t)__builtin_clz(match_byte) - 24 : 8;
                mo = (dec_lit8_m(&d, probs, k) + 256) << 1;
            } else {
                mo = (dec_lit8(&d, probs) + 256) << 1;
            }
            uint8_t b = (uint8_t)((mo >> 1) - 256);
            dst[pos++] = b;
            prev_byte = b;
            state = st_literal(state);
            continue;
        }
        if (dec_bit(&d, &m->is_rep[state])) {
            uint32_t idx;
            if (!dec_bit(&d, &m->is_rep_g0[state])) {
                idx = 0;
                if (!dec_bit(&d, &m->is_rep0_long[state][ps])) {
                    if (rep[0] + 1 > pos) { free(pin); free(m); return (size_t)-1; }
                    dst[pos] = dst[pos - rep[0] - 1];
                    pos++;
                    prev_byte = dst[pos - 1];
                    state = st_rep(state);
                    continue;
                }
            } else {
                if (!dec_bit(&d, &m->is_rep_g1[state])) idx = 1;
                else if (!dec_bit(&d, &m->is_rep_g2[state])) idx = 2;
                else idx = 3;
            }
            uint32_t len = decode_len(&d, m, ps);
            uint32_t tmp = rep[idx];
            for (uint32_t r = idx; r > 0; r--) rep[r] = rep[r - 1];
            rep[0] = tmp;
            if (rep[0] + 1 > pos || pos + len > n) { free(pin); free(m); return (size_t)-1; }
            lz_copy(dst, pos, rep[0] + 1, len, (uint32_t)n);
            pos += len;
            prev_byte = dst[pos - 1];
            state = st_rep(state);
        } else {
            uint32_t len = decode_len(&d, m, ps);
            uint32_t dist = decode_dist(&d, m, len) + 1;
            if (dist > pos || pos + len > n) { free(pin); free(m); return (size_t)-1; }
            lz_copy(dst, pos, dist, len, (uint32_t)n);
            pos += len;
            prev_byte = dst[pos - 1];
            for (uint32_t r = 3; r > 0; r--) rep[r] = rep[r - 1];
            rep[0] = dist - 1;
            state = st_match(state);
        }
    }
    free(m);
    free(pin);
    return n;
}

size_t elza_decode_dict(const uint8_t *src, size_t srclen, const uint8_t *dict,
                        size_t dictlen, uint8_t *dst, size_t n) {
    if (!n) return 0;
    if (!dictlen) return elza_decode(src, srclen, dst, n);
    size_t total = dictlen + n;
    uint8_t *buf = malloc(total ? total : 1);
    if (!buf) abort();
    memcpy(buf, dict, dictlen);
    uint8_t *pin = malloc(srclen + 16);
    if (!pin) abort();
    if (srclen) memcpy(pin, src, srclen);
    memset(pin + srclen, 0, 16);
    ElzModel *m = malloc(sizeof *m);
    if (!m) abort();
    model_init(m);
    ElzDec d;
    dec_init(&d, pin, pin + srclen);
    uint32_t rep[4] = {0, 0, 0, 0};
    int state = 0;
    uint32_t pos = (uint32_t)dictlen;
    uint8_t prev_byte = buf[dictlen - 1];
    while (pos < total) {
        uint32_t ps = pos & (ELZA_POS_STATES - 1);
        if (!dec_bit(&d, &m->is_match[state][ps])) {
            uint16_t *probs = (uint16_t *)((uint8_t *)m + ((size_t)(prev_byte & 0xF8) << 8));
            uint32_t mo;
            if (state >= 7 && rep[0] < pos) {
                uint32_t match_byte = buf[pos - rep[0] - 1];
                uint32_t k = match_byte ? (uint32_t)__builtin_clz(match_byte) - 24 : 8;
                mo = (dec_lit8_m(&d, probs, k) + 256) << 1;
            } else {
                mo = (dec_lit8(&d, probs) + 256) << 1;
            }
            uint8_t b = (uint8_t)((mo >> 1) - 256);
            buf[pos++] = b;
            prev_byte = b;
            state = st_literal(state);
            continue;
        }
        if (dec_bit(&d, &m->is_rep[state])) {
            uint32_t idx;
            if (!dec_bit(&d, &m->is_rep_g0[state])) {
                idx = 0;
                if (!dec_bit(&d, &m->is_rep0_long[state][ps])) {
                    if (rep[0] + 1 > pos) { free(pin); free(buf); free(m); return (size_t)-1; }
                    buf[pos] = buf[pos - rep[0] - 1];
                    pos++;
                    prev_byte = buf[pos - 1];
                    state = st_rep(state);
                    continue;
                }
            } else {
                if (!dec_bit(&d, &m->is_rep_g1[state])) idx = 1;
                else if (!dec_bit(&d, &m->is_rep_g2[state])) idx = 2;
                else idx = 3;
            }
            uint32_t len = decode_len(&d, m, ps);
            uint32_t tmp = rep[idx];
            for (uint32_t r = idx; r > 0; r--) rep[r] = rep[r - 1];
            rep[0] = tmp;
            if (rep[0] + 1 > pos || pos + len > total) { free(pin); free(buf); free(m); return (size_t)-1; }
            lz_copy(buf, pos, rep[0] + 1, len, (uint32_t)total);
            pos += len;
            prev_byte = buf[pos - 1];
            state = st_rep(state);
        } else {
            uint32_t len = decode_len(&d, m, ps);
            uint32_t dist = decode_dist(&d, m, len) + 1;
            if (dist > pos || pos + len > total) { free(pin); free(buf); free(m); return (size_t)-1; }
            lz_copy(buf, pos, dist, len, (uint32_t)total);
            pos += len;
            prev_byte = buf[pos - 1];
            for (uint32_t r = 3; r > 0; r--) rep[r] = rep[r - 1];
            rep[0] = dist - 1;
            state = st_match(state);
        }
    }
    memcpy(dst, buf + dictlen, n);
    free(buf);
    free(pin);
    free(m);
    return n;
}
