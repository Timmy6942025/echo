/* Byte-level delta coder for smooth 16-bit little-endian numeric telemetry.
 * Adaptive hierarchical coding of delta in {0, +/-1, +/-2, escape}, with the
 * zero/nonzero bit conditioned on zero-run length and escapes coded as
 * adaptive magnitude bits.  Both endpoints derive statistics from decoded
 * values; zero model bytes. */
#include <stdlib.h>
#include "echo.h"
#include "numeric.h"

#define NUM_RUN_CTX 16  /* zero-run contexts for the zero/nonzero bit */

typedef struct {
    uint32_t zc[NUM_RUN_CTX], nzc[NUM_RUN_CTX]; /* zero vs nonzero, by run */
    uint32_t pos, neg;       /* sign of nonzero delta */
    uint32_t m1, m2, mo;     /* magnitude 1, 2, other */
    uint32_t esc1[16], esc0[16]; /* escape magnitude bits, per position */
    unsigned run;            /* consecutive zero deltas so far (this lane) */
    uint16_t prev;
} NumState;

static void ns_init(NumState *s) {
    for (int k = 0; k < NUM_RUN_CTX; k++) { s->zc[k] = 1; s->nzc[k] = 1; }
    s->pos = 1; s->neg = 1;
    s->m1 = 1; s->m2 = 1; s->mo = 1;
    for (int k = 0; k < 16; k++) { s->esc1[k] = 1; s->esc0[k] = 1; }
    s->run = 0;
    s->prev = 0;
}

static uint16_t prob16(uint32_t a, uint32_t b) {
    uint64_t t = (uint64_t)a + b;
    if (!t) return 32768;
    uint64_t v = ((uint64_t)a * 65536u) / t;
    if (v < 1) v = 1;
    if (v > 65535) v = 65535;
    return (uint16_t)v;
}

/* Code one delta: 0, +/-1, +/-2, or escape.  The zero/nonzero bit is
 * conditioned on the current zero-run length (held-value streams step at a
 * regular cadence, so P(step | run) is far from the global rate).  The
 * +/-2-vs-escape bit uses P(2 | not 1) = m2/(m2+mo).  Escapes code the
 * magnitude (sign already coded) bit-by-bit with a per-position adaptive
 * probability instead of 16 uniform bits: high bits of a typical escape
 * magnitude are almost always zero and cost almost nothing. */
static void code_delta(EchoEncoder *e, NumState *s, int d) {
    unsigned ctx = s->run > NUM_RUN_CTX - 1 ? NUM_RUN_CTX - 1 : s->run;
    int nz = (d != 0);
    echo_enc_bit(e, prob16(s->nzc[ctx], s->zc[ctx]), nz);
    if (!nz) { s->zc[ctx]++; s->run++; return; }
    s->nzc[ctx]++;
    s->run = 0;

    int p = (d > 0);
    echo_enc_bit(e, prob16(s->pos, s->neg), p);
    if (p) s->pos++; else s->neg++;

    int a = (d == 1 || d == -1) ? 1 : ((d == 2 || d == -2) ? 2 : 0);
    /* Decision tree identical on both sides. */
    echo_enc_bit(e, prob16(s->m1, s->m2 + s->mo), a == 1);
    if (a == 1) { s->m1++; return; }
    echo_enc_bit(e, prob16(s->m2, s->mo), a == 2);
    if (a == 2) { s->m2++; return; }
    s->mo++;
    uint32_t mag = (uint32_t)(d < 0 ? -d : d);
    for (int b = 15; b >= 0; b--) {
        int bit = (int)((mag >> b) & 1);
        echo_enc_bit(e, prob16(s->esc1[b], s->esc0[b]), bit);
        if (bit) s->esc1[b]++; else s->esc0[b]++;
    }
}

static int decode_delta(EchoDecoder *d, NumState *s) {
    unsigned ctx = s->run > NUM_RUN_CTX - 1 ? NUM_RUN_CTX - 1 : s->run;
    int nz = echo_dec_bit(d, prob16(s->nzc[ctx], s->zc[ctx]));
    if (!nz) { s->zc[ctx]++; s->run++; return 0; }
    s->nzc[ctx]++;
    s->run = 0;
    int p = echo_dec_bit(d, prob16(s->pos, s->neg));
    if (p) s->pos++; else s->neg++;
    int sign = p ? 1 : -1;

    int m1 = echo_dec_bit(d, prob16(s->m1, s->m2 + s->mo));
    if (m1) { s->m1++; return sign; }
    int m2 = echo_dec_bit(d, prob16(s->m2, s->mo));
    if (m2) { s->m2++; return 2 * sign; }
    s->mo++;
    uint32_t mag = 0;
    for (int b = 15; b >= 0; b--) {
        int bit = echo_dec_bit(d, prob16(s->esc1[b], s->esc0[b]));
        if (bit) { s->esc1[b]++; mag |= 1u << b; } else s->esc0[b]++;
    }
    return sign * (int)mag;
}

uint8_t *echo_encode_numeric_limit(const uint8_t *in, size_t inlen,
                                   size_t *outlen, unsigned lanes,
                                   size_t limit) {
    if (!lanes) lanes = 1;
    NumState st[4];
    for (unsigned k = 0; k < 4; k++) ns_init(&st[k]);
    EchoEncoder e; echo_enc_init(&e);
    NumState s; ns_init(&s);
    for (size_t i = 0; i + 1 < inlen; i += 2) {
        uint16_t v = (uint16_t)(in[i] | ((uint16_t)in[i+1] << 8));
        NumState *s = &st[(i / 2) % lanes];
        int d = (int)(int16_t)(v - s->prev);
        code_delta(&e, s, d);
        s->prev = v;
        if (limit && e.bw.len > limit) { echo_enc_free(&e); return NULL; }
    }
    echo_enc_flush(&e);
    if (inlen & 1) {
        /* Odd trailing byte is stored verbatim after the coded stream. */
        uint8_t *nd = realloc(e.bw.data, e.bw.len + 1);
        if (!nd) abort();
        e.bw.data = nd;
        e.bw.data[e.bw.len++] = in[inlen - 1];
    }
    *outlen = e.bw.len;
    uint8_t *out = e.bw.data; e.bw.data = NULL; echo_enc_free(&e);
    return out;
}

uint8_t *echo_decode_numeric(const uint8_t *in, size_t inlen, size_t *outlen,
                             size_t expected_len, unsigned lanes) {
    if (!lanes) lanes = 1;
    EchoDecoder d; echo_dec_init(&d, in, inlen);
    NumState st[4];
    for (unsigned k = 0; k < 4; k++) ns_init(&st[k]);
    uint8_t *out = malloc(expected_len ? expected_len : 1);
    size_t o = 0;
    size_t pairs = expected_len & 1 ? expected_len - 1 : expected_len;
    while (o + 1 < pairs) {
        NumState *s = &st[(o / 2) % lanes];
        int dd = decode_delta(&d, s);
        uint16_t v = (uint16_t)(s->prev + (uint16_t)(int16_t)dd);
        out[o++] = (uint8_t)v;
        out[o++] = (uint8_t)(v >> 8);
        s->prev = v;
    }
    if (expected_len & 1) {
        if (inlen == 0) { free(out); echo_dec_free(&d); return NULL; }
        out[o++] = in[inlen - 1];
    }
    *outlen = o;
    echo_dec_free(&d);
    return out;
}

uint8_t *echo_encode_numeric_auto(const uint8_t *in, size_t inlen,
                                  size_t *outlen, unsigned *lanes_out) {
    uint8_t *best = NULL;
    size_t best_len = 0;
    unsigned best_lanes = 1;
    const unsigned tries[3] = {1, 2, 4};
    for (int t = 0; t < 3; t++) {
        size_t len = 0;
        uint8_t *out = echo_encode_numeric(in, inlen, &len, tries[t]);
        if (!best || len < best_len) {
            free(best);
            best = out;
            best_len = len;
            best_lanes = tries[t];
        } else {
            free(out);
        }
    }
    *outlen = best_len;
    if (lanes_out) *lanes_out = best_lanes;
    return best;
}

uint8_t *echo_encode_numeric(const uint8_t *in, size_t inlen, size_t *outlen,
                             unsigned lanes) {
    return echo_encode_numeric_limit(in, inlen, outlen, lanes, 0);
}

uint8_t *echo_encode_numeric_auto_limit(const uint8_t *in, size_t inlen,
                                        size_t *outlen, unsigned *lanes_out,
                                        size_t limit) {
    uint8_t *best = NULL;
    size_t best_len = 0;
    unsigned best_lanes = 1;
    const unsigned tries[3] = {1, 2, 4};
    for (int t = 0; t < 3; t++) {
        size_t cur_limit = best ? best_len : limit;
        size_t len = 0;
        uint8_t *out = echo_encode_numeric_limit(in, inlen, &len, tries[t],
                                                 cur_limit);
        if (out && (!best || len < best_len)) {
            free(best);
            best = out;
            best_len = len;
            best_lanes = tries[t];
        }
    }
    *outlen = best_len;
    if (lanes_out) *lanes_out = best_lanes;
    return best;
}

size_t echo_numeric_size(const uint8_t *in, size_t inlen, unsigned lanes) {
    size_t len = 0;
    uint8_t *out = echo_encode_numeric(in, inlen, &len, lanes);
    free(out);
    return len;
}
