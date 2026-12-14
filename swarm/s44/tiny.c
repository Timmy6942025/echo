/* tiny.c -- the tiny-packet fast path.
 *
 * Static, shared, pre-trained byte-level Huffman code (tinycode.h).  There is
 * no frequency counting, no table construction and no model training at encode
 * time: each byte is looked up in TC_LEN/TC_CODE and shifted into the bit
 * accumulator.  Decode uses a 15-bit canonical lookup table built once by
 * tiny_init().  Both endpoints hold the identical frozen table, so the wire
 * carries zero model bytes.
 */
#include "tiny.h"
#include "tinycode.h"

#include <string.h>

typedef struct {
    unsigned short sym;
    unsigned char len;
} TCEnt;

static TCEnt tc_table[1u << TC_MAXBITS];
static int tc_ready = 0;

void tiny_init(void)
{
    int s, l;
    if (tc_ready) return;
    memset(tc_table, 0, sizeof tc_table);
    for (s = 0; s < 256; ++s) {
        int sh = TC_MAXBITS - (int)TC_LEN[s];
        int base = (int)TC_CODE[s] << sh;
        int cnt = 1 << sh;
        int i;
        for (i = 0; i < cnt; ++i) {
            tc_table[base + i].sym = (unsigned short)s;
            tc_table[base + i].len = (unsigned char)TC_LEN[s];
        }
    }
    /* A complete canonical code fills the table exactly once. */
    for (l = 0; l < (1 << TC_MAXBITS); ++l)
        if (tc_table[l].len == 0) tc_table[l] = tc_table[0];
    tc_ready = 1;
}

/* ---- MSB-first bit writer (acc never exceeds 7+15 = 22 bits) ---- */
typedef struct { uint32_t acc; int nb; unsigned char *out; } BW;

static inline void bw_put(BW *bw, unsigned code, int len)
{
    bw->acc = (bw->acc << len) | code;
    bw->nb += len;
    while (bw->nb >= 8) {
        bw->nb -= 8;
        *bw->out++ = (unsigned char)(bw->acc >> bw->nb);
        bw->acc &= (uint32_t)((1u << bw->nb) - 1u);
    }
}

/* ---- 15-bit lookahead bit reader ---- */
typedef struct {
    uint32_t acc;
    int nb;
    const unsigned char *p;
    const unsigned char *end;
} BR;

static inline unsigned br_peek(BR *br)
{
    while (br->nb < TC_MAXBITS && br->p < br->end) {
        br->acc = (br->acc << 8) | *br->p++;
        br->nb += 8;
    }
    if (br->nb >= TC_MAXBITS)
        return br->acc >> (br->nb - TC_MAXBITS);
    return br->acc << (TC_MAXBITS - br->nb);  /* pad with zero bits */
}

static inline void br_drop(BR *br, int len)
{
    br->nb -= len;
    br->acc &= (uint32_t)((1u << br->nb) - 1u);
}

size_t tiny_encode(const unsigned char *msg, size_t n, unsigned char *out)
{
    size_t bits = 0, i;
    BW bw;
    if (n > TINY_MAXMSG) return 0;

    out[0] = 2;              /* EMPTY tag, overwritten below for n > 0 */
    out[1] = 0;
    if (n == 0) return 2;

    for (i = 0; i < n; ++i) bits += TC_LEN[msg[i]];
    if (bits + 7u < 8u * n) {           /* HUFF payload strictly smaller */
        out[0] = 1;
        out[1] = (unsigned char)(n - 1);
        bw.acc = 0; bw.nb = 0; bw.out = out + 2;
        for (i = 0; i < n; ++i)
            bw_put(&bw, TC_CODE[msg[i]], TC_LEN[msg[i]]);
        if (bw.nb) *bw.out++ = (unsigned char)(bw.acc << (8 - bw.nb));
        return (size_t)(bw.out - out);
    }
    out[0] = 0;                          /* RAW fallback */
    out[1] = (unsigned char)(n - 1);
    memcpy(out + 2, msg, n);
    return n + 2;
}

int tiny_decode(const unsigned char *frame, size_t flen,
                unsigned char *out, size_t *n)
{
    size_t m;
    if (flen < 2) return 0;
    m = (size_t)frame[1] + 1;
    if (frame[0] == 2) {
        *n = 0;
        return 1;
    }
    if (frame[0] == 0) {
        if (flen - 2 < m) return 0;
        memcpy(out, frame + 2, m);
        *n = m;
        return 1;
    }
    if (frame[0] == 1) {
        BR br;
        size_t i;
        long avail = (long)(flen - 2) * 8;
        if (m == 0 || m > TINY_MAXMSG) return 0;
        br.acc = 0; br.nb = 0; br.p = frame + 2; br.end = frame + flen;
        for (i = 0; i < m; ++i) {
            TCEnt e = tc_table[br_peek(&br)];
            if (e.len == 0 || (long)e.len > avail) return 0;
            avail -= e.len;
            br_drop(&br, e.len);
            out[i] = (unsigned char)e.sym;
        }
        *n = m;
        return 1;
    }
    return 0;
}
