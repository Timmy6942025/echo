/* L1-resident adaptive order-0 byte coder for LZ literals.
 * Model: 256 uint16 counts (512 B) + 16 uint16 group sums (32 B) = 544 B.
 * Range coder emits bytes; no model table is stored on the wire.
 */
#include "adlit.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define HALF 0x80000000u
#define QUARTER 0x40000000u
#define THREE_Q 0xC0000000u
#define MAX_TOT 4096u

typedef struct {
    uint16_t cnt[256];
    uint16_t gs[16];
    uint32_t tot;
} Model;

static inline void model_init(Model *m) {
    for (int i = 0; i < 256; i++) m->cnt[i] = 1;
    for (int i = 0; i < 16; i++) m->gs[i] = 16;
    m->tot = 256;
}

static void model_rescale(Model *m) {
    /* (x+1)>>1 keeps every count >= 1 so no symbol becomes unencodable. */
    for (int i = 0; i < 256; i++) m->cnt[i] = (uint16_t)((m->cnt[i] + 1) >> 1);
    m->tot = 0;
    for (int g = 0; g < 16; g++) {
        uint32_t s = 0;
        for (int j = 0; j < 16; j++) s += m->cnt[g * 16 + j];
        m->gs[g] = (uint16_t)s;
        m->tot += s;
    }
}

static inline uint32_t cdf(const Model *m, unsigned s) {
    uint32_t v = 0;
    for (unsigned g = 0; g < (s >> 4); g++) v += m->gs[g];
    for (unsigned j = 0; j < (s & 15); j++) v += m->cnt[(s & ~15u) + j];
    return v;
}

/* ---------------- encoder ---------------- */
typedef struct {
    uint8_t *p, *end;
    uint32_t low, high, pending;
    uint32_t buf; int nbuf;
} Enc;
static inline void e_bit(Enc *e, int bit) {
    e->buf = (e->buf << 1) | (uint32_t)(bit & 1);
    if (++e->nbuf == 8) {
        if (e->p < e->end) *e->p++ = (uint8_t)e->buf;
        e->buf = 0; e->nbuf = 0;
    }
}
static inline void e_emit(Enc *e, int bit) {
    e_bit(e, bit);
    while (e->pending) { e_bit(e, !bit); e->pending--; }
}
static inline void e_norm(Enc *e) {
    for (;;) {
        if (e->high < HALF) e_emit(e, 0);
        else if (e->low >= HALF) { e_emit(e, 1); e->low -= HALF; e->high -= HALF; }
        else if (e->low >= QUARTER && e->high < THREE_Q) {
            e->pending++; e->low -= QUARTER; e->high -= QUARTER;
        } else break;
        e->low <<= 1; e->high = (e->high << 1) | 1;
    }
}
static void e_flush(Enc *e) {
    e->pending++;
    if (e->low < QUARTER) e_emit(e, 0); else e_emit(e, 1);
    if (e->nbuf > 0) {
        e->buf <<= (8 - e->nbuf);
        if (e->p < e->end) *e->p++ = (uint8_t)e->buf;
        e->nbuf = 0;
    }
}

size_t adlit_encode(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    if (cap < 8) return 0;
    Model m; model_init(&m);
    Enc e = { dst, dst + cap, 0, 0xFFFFFFFFu, 0, 0, 0 };
    for (size_t i = 0; i < n; i++) {
        unsigned s = src[i];
        uint32_t f = m.cnt[s], lo = cdf(&m, s);
        uint64_t range = (uint64_t)e.high - e.low + 1;
        uint32_t hi_s = lo + f;
        uint32_t a = (uint32_t)(e.low + ((range * lo) / m.tot));
        uint32_t b = (uint32_t)(e.low + ((range * hi_s) / m.tot));
        e.low = a; e.high = b - 1;
        e_norm(&e);
        if (m.tot + 1 <= MAX_TOT) {
            m.cnt[s]++; m.gs[s >> 4]++; m.tot++;
        } else {
            model_rescale(&m);
            m.cnt[s]++; m.gs[s >> 4]++; m.tot++;
        }
    }
    e_flush(&e);
    return (size_t)(e.p - dst);
}

/* ---------------- decoder ---------------- */
typedef struct {
    const uint8_t *p, *lim;
    uint32_t low, high, code;
    uint32_t byte; int nbits;
} Dec;
static inline int d_bit(Dec *d) {
    if (d->nbits == 0) {
        d->byte = d->p < d->lim ? *d->p++ : 0;
        d->nbits = 8;
    }
    return (int)((d->byte >> (--d->nbits)) & 1);
}
static inline void d_norm(Dec *d) {
    for (;;) {
        if (d->high < HALF) { /* nothing */ }
        else if (d->low >= HALF) {
            d->code -= HALF; d->low -= HALF; d->high -= HALF;
        } else if (d->low >= QUARTER && d->high < THREE_Q) {
            d->code -= QUARTER; d->low -= QUARTER; d->high -= QUARTER;
        } else break;
        d->low <<= 1; d->high = (d->high << 1) | 1;
        d->code = (d->code << 1) | (uint32_t)d_bit(d);
    }
}

size_t adlit_decode(const uint8_t *src, size_t srclen, uint8_t *dst, size_t n) {
    if (srclen < 8) return 0;
    Dec d = { src, src + srclen, 0, 0xFFFFFFFFu, 0, 0, 0 };
    for (int i = 0; i < 32; i++) d.code = (d.code << 1) | (uint32_t)d_bit(&d);
    Model m; model_init(&m);
    for (size_t i = 0; i < n; i++) {
        uint64_t range = (uint64_t)d.high - d.low + 1;
        /* Exact inverse of encoder's floor(range*cdf/tot): the +1/-1
         * compensates truncation so cum equals the encoded CDF exactly. */
        uint32_t cum = (uint32_t)((((uint64_t)(d.code - d.low) + 1) * m.tot - 1) / range);
        unsigned s = 0;
        /* find symbol: walk group sums then within group */
        uint32_t acc = 0;
        for (unsigned g = 0; g < 16; g++) {
            if (cum < acc + m.gs[g]) {
                for (unsigned j = 0; j < 16; j++) {
                    if (cum < acc + m.cnt[g * 16 + j]) { s = g * 16 + j; break; }
                    acc += m.cnt[g * 16 + j];
                }
                break;
            }
            acc += m.gs[g];
        }
        uint32_t f = m.cnt[s], lo = cdf(&m, s);
        uint32_t a = (uint32_t)(d.low + ((range * lo) / m.tot));
        uint32_t b = (uint32_t)(d.low + ((range * (lo + f)) / m.tot));
        d.low = a; d.high = b - 1;
        d_norm(&d);
        if (m.tot + 1 <= MAX_TOT) {
            m.cnt[s]++; m.gs[s >> 4]++; m.tot++;
        } else {
            model_rescale(&m);
            m.cnt[s]++; m.gs[s >> 4]++; m.tot++;
        }
        dst[i] = (uint8_t)s;
    }
    return n;
}
