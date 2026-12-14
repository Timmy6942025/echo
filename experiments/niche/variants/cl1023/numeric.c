/* Byte-level delta coder for smooth 16-bit little-endian numeric telemetry.
 * Adaptive hierarchical coding of delta in {0, +/-1, +/-2, other}.
 * Both endpoints derive statistics from decoded values; zero model bytes. */
#include <stdlib.h>
#include "echo.h"
#include "numeric.h"

typedef struct {
    uint32_t z, nz;          /* zero vs nonzero delta */
    uint32_t pos, neg;       /* sign of nonzero delta */
    uint32_t m1, m2, mo;     /* magnitude 1, 2, other */
    uint16_t prev;
} NumState;

static void ns_init(NumState *s) {
    s->z = 1; s->nz = 1;
    s->pos = 1; s->neg = 1;
    s->m1 = 1; s->m2 = 1; s->mo = 1;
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

/* Code one delta: 0, +/-1, +/-2, or escape with 16 raw value bits. */
static void code_delta(EchoEncoder *e, NumState *s, int d) {
    int nz = (d != 0);
    echo_enc_bit(e, prob16(s->nz, s->z), nz);
    if (!nz) { s->z++; return; }
    s->nz++;

    int p = (d > 0);
    echo_enc_bit(e, prob16(s->pos, s->neg), p);
    if (p) s->pos++; else s->neg++;

    int a = (d == 1 || d == -1) ? 1 : ((d == 2 || d == -2) ? 2 : 0);
    /* Decision tree identical on both sides. */
    echo_enc_bit(e, prob16(s->m1, s->m2 + s->mo), a == 1);
    if (a == 1) { s->m1++; return; }
    echo_enc_bit(e, prob16(s->m2, s->m1 + s->mo), a == 2);
    if (a == 2) { s->m2++; return; }
    s->mo++;
    uint32_t raw = (uint32_t)(uint16_t)((int)s->prev + d);
    for (int b = 15; b >= 0; b--)
        echo_enc_bit(e, 32768, (int)((raw >> b) & 1));
}

static int decode_delta(EchoDecoder *d, NumState *s) {
    int nz = echo_dec_bit(d, prob16(s->nz, s->z));
    if (!nz) { s->z++; return 0; }
    s->nz++;
    int p = echo_dec_bit(d, prob16(s->pos, s->neg));
    if (p) s->pos++; else s->neg++;
    int sign = p ? 1 : -1;

    int m1 = echo_dec_bit(d, prob16(s->m1, s->m2 + s->mo));
    if (m1) { s->m1++; return sign; }
    int m2 = echo_dec_bit(d, prob16(s->m2, s->m1 + s->mo));
    if (m2) { s->m2++; return 2 * sign; }
    s->mo++;
    uint32_t raw = 0;
    for (int b = 15; b >= 0; b--) raw = (raw << 1) | (uint32_t)echo_dec_bit(d, 32768);
    return (int)(int16_t)((uint16_t)raw - s->prev);
}

uint8_t *echo_encode_numeric(const uint8_t *in, size_t inlen, size_t *outlen,
                             unsigned lanes) {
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

size_t echo_numeric_size(const uint8_t *in, size_t inlen, unsigned lanes) {
    size_t len = 0;
    uint8_t *out = echo_encode_numeric(in, inlen, &len, lanes);
    free(out);
    return len;
}
