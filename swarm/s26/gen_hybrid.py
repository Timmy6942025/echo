#!/usr/bin/env python3
"""Generate hybrid.c from the reference fastlz.c: keep the LZ parser and
structural Huffman coding, and append a byte-CDF range coder section.  The
compress/decompress bodies are replaced by new ones that emit two streams:
a Huffman-coded structural stream and a byte-CDF-coded literal stream."""
import re, sys

src = open('fastlz.c').read()

# Rename public API.
src = src.replace('FLZParams', 'HZParams')
src = src.replace('FLZ_', 'HZ_')
src = src.replace('#include "fastlz.h"', '#include "hybrid.h"')
src = src.replace('size_t HZ_compressBound(size_t n) { return n + 4096; }',
                  'size_t HZ_compressBound(size_t n) { return n + n / 2 + 8192; }')

# Locate HZ_compress and cut everything from there to EOF; we will rewrite it.
idx = src.index('size_t HZ_compress(')
head = src[:idx]

# Byte-CDF range coder, adapted from fb.c (self-contained, prefixed hz_).
cdf = r'''
/* ==================================================================== */
/* Byte-CDF adaptive range coder (adapted from the fb byte coder).       */
/* Codes each literal byte against an adaptive 256-symbol CDF.           */
/* ==================================================================== */
#ifndef HZ_ORDER
#define HZ_ORDER 1
#endif
#ifndef HZ_HASHBITS
#define HZ_HASHBITS 12
#endif
#ifndef HZ_MAXTOT
#define HZ_MAXTOT 8192
#endif
#ifndef HZ_SEED
#define HZ_SEED 1
#endif
#ifndef HZ_LAST
#define HZ_LAST 1
#endif
#ifndef HZ_CFG_ID
#define HZ_CFG_ID 0
#endif

#if HZ_ORDER == 0
#define HZ_NCTX 1
#elif HZ_ORDER == 1
#define HZ_NCTX 256
#else
#define HZ_NCTX (1u << HZ_HASHBITS)
#endif

typedef uint32_t hz_ctxkey_t;
typedef struct {
    uint16_t cnt[HZ_NCTX][256];
    uint16_t gs[HZ_NCTX][16];
    uint16_t tot[HZ_NCTX];
    hz_ctxkey_t key[HZ_NCTX];
#if HZ_LAST
    uint16_t lasts[HZ_NCTX], lastlo[HZ_NCTX], lastf[HZ_NCTX];
#endif
#if HZ_SEED && HZ_ORDER >= 2
    uint16_t cnt1[256][256], gs1[256][16], tot1[256];
#endif
} HzModel;

static HzModel hzm;
static uint32_t hz_invt[HZ_MAXTOT + 1];
static uint32_t hz_invd[32768];
static int hz_invready = 0;

static inline void hz_init_ctx(unsigned c, hz_ctxkey_t k)
{
    hzm.key[c] = k;
    for (int i = 0; i < 256; i++) hzm.cnt[c][i] = 1;
    for (int g = 0; g < 16; g++) hzm.gs[c][g] = 16;
    hzm.tot[c] = 256;
#if HZ_LAST
    hzm.lasts[c] = 0xffff; hzm.lastlo[c] = 0; hzm.lastf[c] = 1;
#endif
}

#if HZ_SEED && HZ_ORDER >= 2
static inline void hz_seed(unsigned c, hz_ctxkey_t k, unsigned prev)
{
    hzm.key[c] = k;
    unsigned sum = 0;
    for (int g = 0; g < 16; g++) {
        unsigned s = 0;
        for (int j = 0; j < 16; j++) {
            unsigned v = 1 + (hzm.cnt1[prev][g * 16 + j] >> 1);
            hzm.cnt[c][g * 16 + j] = (uint16_t)v; s += v;
        }
        hzm.gs[c][g] = (uint16_t)s; sum += s;
    }
    hzm.tot[c] = (uint16_t)sum;
#if HZ_LAST
    hzm.lasts[c] = 0xffff;
#endif
}
static inline void hz_update1(unsigned prev, int g, int j)
{
    hzm.cnt1[prev][g * 16 + j]++;
    hzm.gs1[prev][g]++;
    unsigned t = ++hzm.tot1[prev];
    if (t >= HZ_MAXTOT) {
        unsigned sum = 0; uint16_t *cnt = hzm.cnt1[prev];
        for (int i = 0; i < 256; i++) cnt[i] = (uint16_t)((cnt[i] + 1) >> 1);
        for (int q = 0; q < 16; q++) {
            unsigned s = 0;
            for (int i = 0; i < 16; i++) s += cnt[q * 16 + i];
            hzm.gs1[prev][q] = (uint16_t)s; sum += s;
        }
        hzm.tot1[prev] = (uint16_t)sum;
    }
}
#endif

static void hz_reset(void)
{
    if (!hz_invready) {
        for (unsigned t = 1; t <= HZ_MAXTOT; t++)
            hz_invt[t] = (uint32_t)((1ULL << 32) / t);
        for (unsigned i = 32768; i < 65536; i++)
            hz_invd[i - 32768] = (uint32_t)((1ULL << 48) / ((uint64_t)i << 16));
        hz_invready = 1;
    }
#if HZ_ORDER == 0
    hz_init_ctx(0, 0);
#elif HZ_ORDER == 1
    for (unsigned c = 0; c < HZ_NCTX; c++) hz_init_ctx(c, (hz_ctxkey_t)c);
#else
    memset(hzm.key, 0xff, sizeof hzm.key);
#endif
#if HZ_SEED && HZ_ORDER >= 2
    for (unsigned c = 0; c < 256; c++) {
        for (int i = 0; i < 256; i++) hzm.cnt1[c][i] = 1;
        for (int g = 0; g < 16; g++) hzm.gs1[c][g] = 16;
        hzm.tot1[c] = 256;
    }
#endif
}

static inline unsigned hz_ctx_index(unsigned p2, unsigned p1)
{
#if HZ_ORDER == 0
    (void)p2; (void)p1; return 0;
#elif HZ_ORDER == 1
    (void)p2; return p1;
#elif HZ_ORDER == 2
    return (unsigned)(((p2 * 2654435761u + p1 * 2246822519u) >> (32 - HZ_HASHBITS)) & (HZ_NCTX - 1));
#else
    return (unsigned)(((p2 * 2654435761u + p1 * 668265263u) >> (32 - HZ_HASHBITS)) & (HZ_NCTX - 1));
#endif
}
static inline hz_ctxkey_t hz_ctx_key(unsigned p2, unsigned p1)
{
#if HZ_ORDER == 0
    (void)p2; (void)p1; return 0;
#elif HZ_ORDER == 1
    (void)p2; return (hz_ctxkey_t)p1;
#elif HZ_ORDER == 2
    return (hz_ctxkey_t)((p2 << 8) | p1);
#else
    return (hz_ctxkey_t)((p2 << 16) | p1);
#endif
}
static inline void hz_enter(unsigned c, hz_ctxkey_t k, unsigned prev)
{
#if HZ_ORDER >= 2
    if (hzm.key[c] != k) {
#if HZ_SEED
        hz_seed(c, k, prev);
#else
        hz_init_ctx(c, k);
#endif
    }
#else
    (void)c; (void)k; (void)prev;
#endif
}
static inline int hz_update(unsigned c, int g, int j)
{
    int rescaled = 0; uint16_t *cnt = hzm.cnt[c];
    cnt[g * 16 + j]++; hzm.gs[c][g]++;
    unsigned t = ++hzm.tot[c];
    if (t >= HZ_MAXTOT) {
        rescaled = 1; unsigned sum = 0;
        for (int i = 0; i < 256; i++) cnt[i] = (uint16_t)((cnt[i] + 1) >> 1);
        for (int q = 0; q < 16; q++) {
            unsigned s = 0;
            for (int i = 0; i < 16; i++) s += cnt[q * 16 + i];
            hzm.gs[c][q] = (uint16_t)s; sum += s;
        }
        hzm.tot[c] = (uint16_t)sum;
#if HZ_LAST
        hzm.lasts[c] = 0xffff;
#endif
    }
    return rescaled;
}

static inline uint32_t hz_rdiv(uint32_t range, unsigned t)
{
    return (uint32_t)(((uint64_t)range * hz_invt[t]) >> 32);
}
static inline unsigned hz_getv(uint32_t code, uint32_t rdiv, unsigned t)
{
    uint32_t v;
    if (rdiv >= (1u << 31)) {
        v = (uint32_t)(((__uint128_t)code * hz_invd[(rdiv >> 16) - 32768]) >> 48);
    } else {
        unsigned sh = (unsigned)__builtin_clz(rdiv);
        uint32_t dn = rdiv << sh;
        v = (uint32_t)(((__uint128_t)((uint64_t)code << sh) * hz_invd[(dn >> 16) - 32768]) >> 48);
    }
    return v < t ? v : t - 1;
}
static inline void hz_shift_low(uint64_t *low, uint8_t *cache, unsigned *cs, uint8_t **op)
{
    uint32_t lowhi = (uint32_t)(*low >> 32);
    if (lowhi != 0 || (uint32_t)(*low) < 0xff000000u) {
        *(*op)++ = (uint8_t)(*cache + lowhi);
        for (unsigned q = 0; q < *cs; q++) *(*op)++ = (uint8_t)(0xffu + lowhi);
        *cache = (uint8_t)(*low >> 24); *cs = 0;
    } else (*cs)++;
    *low = (uint32_t)(*low << 8);
}
static inline void hz_renorm(uint32_t *code, uint32_t *range, const uint8_t **ip, const uint8_t **endp)
{
    while (*range < (1u << 24)) {
        *code = (*code << 8) | (uint8_t)(*ip < *endp ? *(*ip)++ : 0);
        *range <<= 8;
    }
}

/* Encode nl literal bytes into dst (capacity cap); returns byte count. */
static size_t hz_enc_lits(const uint8_t *src, size_t nl, uint8_t *dst, size_t cap)
{
    hz_reset();
    uint8_t *op = dst, *end = dst + cap;
    uint64_t low = 0; uint32_t range = 0xffffffffu;
    uint8_t cache = 0; unsigned cs = 1;
    unsigned p1 = 0, p2 = 0;
    for (size_t i = 0; i < nl; i++) {
        unsigned s = src[i];
        unsigned c = hz_ctx_index(p2, p1), k = hz_ctx_key(p2, p1);
        hz_enter(c, (hz_ctxkey_t)k, p1);
        uint16_t *cnt = hzm.cnt[c], *gs = hzm.gs[c];
        unsigned g = s >> 4, j = s & 15;
        uint16_t lo; unsigned f;
#if HZ_LAST
        if (hzm.lasts[c] == s) { lo = hzm.lastlo[c]; f = hzm.lastf[c]; }
        else
#endif
        {
            lo = 0;
            for (unsigned q = 0; q < g; q++) lo += gs[q];
            for (unsigned q = 0; q < j; q++) lo += cnt[g * 16 + q];
            f = cnt[g * 16 + j];
        }
        unsigned t = hzm.tot[c];
        uint32_t rdiv = hz_rdiv(range, t);
        low += (uint64_t)rdiv * lo;
        range = rdiv * f;
        while (range < (1u << 24)) { hz_shift_low(&low, &cache, &cs, &op); range <<= 8; }
        int rescaled = hz_update(c, (int)g, (int)j);
#if HZ_LAST
        if (!rescaled) {
            hzm.lasts[c] = (uint16_t)s; hzm.lastlo[c] = lo;
            hzm.lastf[c] = (uint16_t)cnt[g * 16 + j];
        }
#endif
#if HZ_SEED && HZ_ORDER >= 2
        hz_update1(p1, (int)g, (int)j);
#endif
        p2 = p1; p1 = s;
        if (op + 8 > end) return 0;   /* safety */
    }
    for (int i = 0; i < 5; i++) hz_shift_low(&low, &cache, &cs, &op);
    return (size_t)(op - dst);
}

/* Decode into dst.  The caller supplies the exact number of literals nl. */
static int hz_dec_lits(const uint8_t *src, size_t srclen, uint8_t *dst, size_t nl)
{
    if (srclen < 6) return -1;
    hz_reset();
    const uint8_t *ip = src + 2, *end = src + srclen;
    uint32_t code = 0;
    for (int q = 0; q < 4; q++) code = (code << 8) | (uint8_t)(ip < end ? *ip++ : 0);
    uint32_t range = 0xffffffffu;
    unsigned p1 = 0, p2 = 0;
    for (size_t i = 0; i < nl; i++) {
        unsigned c = hz_ctx_index(p2, p1), k = hz_ctx_key(p2, p1);
        hz_enter(c, (hz_ctxkey_t)k, p1);
        uint16_t *cnt = hzm.cnt[c], *gs = hzm.gs[c];
        unsigned t = hzm.tot[c];
        uint32_t rdiv = hz_rdiv(range, t);
        unsigned g, lo, j, f, s;
#if HZ_LAST
        if (hzm.lasts[c] != 0xffff) {
            uint16_t sl = hzm.lastlo[c], sf = hzm.lastf[c];
            uint32_t b0 = rdiv * (unsigned)sl;
            if (code >= b0 && code - b0 < rdiv * (unsigned)sf) {
                s = hzm.lasts[c]; lo = sl; f = sf; g = s >> 4; j = s & 15;
                goto found;
            }
        }
#endif
        {
            /* Exact boundary comparison (fb's SCANV path): no reciprocal
             * approximation, deterministic on every corpus. */
            unsigned cum = 0;
            for (g = 0; g < 16; g++) {
                if ((uint64_t)code < (uint64_t)rdiv * (cum + gs[g])) break;
                cum += gs[g];
            }
            if (g == 16) { g = 15; cum = t - gs[15]; }
            lo = cum;
            for (j = 0; j < 16; j++) {
                if ((uint64_t)code < (uint64_t)rdiv * (lo + cnt[g * 16 + j])) break;
                lo += cnt[g * 16 + j];
            }
            if (j == 16) j = 15;
            f = cnt[g * 16 + j];
            s = g * 16 + j;
        }
#if HZ_LAST
found: ;
#endif
        code -= rdiv * lo;
        range = rdiv * f;
        hz_renorm(&code, &range, &ip, &end);
        dst[i] = (uint8_t)s;
        int rescaled = hz_update(c, (int)g, (int)j);
#if HZ_LAST
        if (!rescaled) {
            hzm.lasts[c] = (uint16_t)s; hzm.lastlo[c] = lo;
            hzm.lastf[c] = (uint16_t)cnt[g * 16 + j];
        }
#endif
#if HZ_SEED && HZ_ORDER >= 2
        hz_update1(p1, (int)g, (int)j);
#endif
        p2 = p1; p1 = s;
    }
    return (ip <= end) ? 0 : -1;
}

/* ==================================================================== */
/* Public compress / decompress: two streams.                            */
/* ==================================================================== */

size_t HZ_compress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap,
                   const HZParams *p)
{
    g_error = "ok";
    HZParams local;
    if (!p) { HZ_defaults(&local); p = &local; }
    if (cap < 64 || n == 0) { g_error = "small buffer"; return 0; }
    uint8_t *lits = (uint8_t *)malloc(n + 1);
    if (!lits) { g_error = "oom lits"; return 0; }
    size_t nl = 0;
    Freqs fr;
    Seq *seq = parse(src, n, p, lits, &fr, &nl);
    if (!seq) { free(lits); return 0; }

    uint8_t lll[64] = {0}, mml[64] = {0}, ofl[256] = {0};
    huff_lengths(fr.ll, NLL, lll, SMALL_MAXBITS);
    huff_lengths(fr.ml, NML, mml, SMALL_MAXBITS);
    huff_lengths(fr.of, 256, ofl, SMALL_MAXBITS);
    HuffEnc ell, eml, eof;
    huff_enc_init(&ell, lll, NLL);
    huff_enc_init(&eml, mml, NML);
    huff_enc_init(&eof, ofl, 256);

    uint8_t *h = dst;
    memset(h, 0, 16);
    h[0] = 'H'; h[1] = 'Z'; h[2] = '0'; h[3] = '1';
    st32(h + 4, (uint32_t)n);
    h[8] = (uint8_t)HZ_CFG_ID;
    h[9] = (uint8_t)p->reps;
    h[10] = (uint8_t)((p->ofExact & 3) << 1) | (uint8_t)((p->nearRep ? 1 : 0) << 3);
    /* h[11] reserved; h[12..15] lit stream length; h[16..19] literal count */
    uint8_t *q = h + 20;
    if (q + 2048 > dst + cap) { free(seq); free(lits); g_error = "header space"; return 0; }
    q += put_table(q, lll, NLL);
    q += put_table(q, mml, NML);
    q += put_table(q, ofl, 256);

    BitW bw = { q, dst + cap, 0, 0 };
    size_t litpos = 0;   /* not used for output, kept for clarity */
    (void)litpos;
    for (uint64_t i = 0; i < fr.nseq; i++) {
        const Seq *s = &seq[i];
        int lc = ll_code(s->litlen);
        bw_sym(&bw, &ell, lc);
        bw_put(&bw, s->litlen - LL_BASE[lc], LL_BITS[lc]);
        /* literals are coded into the separate byte-CDF stream */
        if (s->ml == 0) { bw_sym(&bw, &eml, 0); continue; }
        int mc = ml_code(s->ml);
        bw_sym(&bw, &eml, mc);
        bw_put(&bw, s->ml - ML_BASE[mc], ML_BITS[mc]);
        bw_sym(&bw, &eof, s->code);
        if (s->rep == 255) {
            if (s->delta) bw_put(&bw, (uint32_t)(s->delta + 16) & 31u, 5);
            else {
                int nb = of_nbits(s->code, p->reps, p->ofExact, p->nearRep);
                if (nb) bw_put(&bw, (s->off - 1) & ((1u << nb) - 1u), nb);
            }
        }
    }
    bw_flush(&bw);
    size_t struct_len = (size_t)(bw.p - h);

    /* Append the byte-CDF literal stream. */
    size_t litlen = hz_enc_lits(lits, nl, bw.p, cap - struct_len);
    if (!litlen) { free(seq); free(lits); g_error = "lit coder overflow"; return 0; }
    st32(h + 12, (uint32_t)litlen);
    st32(h + 16, (uint32_t)nl);
    free(seq); free(lits);
    return struct_len + litlen;
}

size_t HZ_decompress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap)
{
    g_error = "ok";
    init_tables();
    if (n < 28 || src[0] != 'H' || src[1] != 'Z' || src[2] != '0' || src[3] != '1') {
        g_error = "bad magic"; return 0;
    }
    uint32_t raw = (uint32_t)(src[4] | (src[5] << 8) | (src[6] << 16) | ((uint32_t)src[7] << 24));
    if (raw > cap) { g_error = "dst too small"; return 0; }
    if (src[8] != HZ_CFG_ID) { g_error = "cfg mismatch"; return 0; }
    int reps = src[9];
    if (reps < 0 || reps > MAX_REPS) { g_error = "bad reps"; return 0; }
    int ofmode = (src[10] >> 1) & 3;
    int nearRep = (src[10] >> 3) & 1;
    uint32_t litlen = (uint32_t)(src[12] | (src[13] << 8) | (src[14] << 16) | ((uint32_t)src[15] << 24));
    if (litlen > n - 20) { g_error = "bad litlen"; return 0; }
    uint32_t nlit = (uint32_t)(src[16] | (src[17] << 8) | (src[18] << 16) | ((uint32_t)src[19] << 24));
    if (nlit > raw) { g_error = "bad nlit"; return 0; }
    const uint8_t *litbuf = src + (n - litlen);
    const uint8_t *structlim = litbuf;

    /* Tables are at the start of the structural stream. */
    uint8_t lll[64] = {0}, mml[64] = {0}, ofl[256] = {0};
    const uint8_t *q = src + 20;
    size_t remain = (size_t)(structlim - q);
    size_t r;
    r = get_table(q, lll, NLL, remain); if (r == (size_t)-1) return 0; q += r; remain -= r;
    r = get_table(q, mml, NML, remain); if (r == (size_t)-1) return 0; q += r; remain -= r;
    r = get_table(q, ofl, 256, remain); if (r == (size_t)-1) return 0; q += r; remain -= r;

    HuffDec dll, dml, dof;
    huff_dec_init(&dll, lll, NLL, ST_BITS);
    huff_dec_init(&dml, mml, NML, ST_BITS);
    huff_dec_init(&dof, ofl, 256, ST_BITS);

    BitR br = { q, structlim, 0, 0 };
    uint8_t *lits = (uint8_t *)malloc(raw + 1);
    if (!lits) { g_error = "oom lits"; return 0; }
    if (hz_dec_lits(litbuf, litlen, lits, nlit)) {
        free(lits); g_error = "lit decode"; return 0;
    }
    size_t litpos = 0;
    uint32_t repv[MAX_REPS];
    for (int i = 0; i < MAX_REPS; i++) repv[i] = (uint32_t)(i ? (1u << (i > 20 ? 20 : i)) : 1u);
    size_t out = 0;
    int ctx = 0;
    while (out < raw) {
        int lc = br_sym(&br, &dll);
        if (lc >= NLL) { g_error = "bad LL"; free(lits); return 0; }
        uint32_t litlen_tok = LL_BASE[lc] + br_get(&br, LL_BITS[lc]);
        if (litlen_tok > raw - out) { g_error = "lit overflow"; free(lits); return 0; }
        /* copy literals from the decoded literal array (context is implicit) */
        memcpy(dst + out, lits + litpos, litlen_tok);
        litpos += litlen_tok; out += litlen_tok;
        if (out == raw) break;
        int mc = br_sym(&br, &dml);
        if (mc >= NML) { g_error = "bad ML"; free(lits); return 0; }
        if (mc == 0) {
            if (litlen_tok == 0) { g_error = "empty seq"; free(lits); return 0; }
            ctx = 0; continue;
        }
        uint32_t ml = ML_BASE[mc] + br_get(&br, ML_BITS[mc]);
        if (ml == 0 || ml > raw - out) { g_error = "ml overflow"; free(lits); return 0; }
        int code = br_sym(&br, &dof);
        uint32_t d;
        if (code < reps) {
            d = repv[code]; uint32_t v = d;
            for (int r = code; r > 0; r--) repv[r] = repv[r - 1];
            repv[0] = v;
        } else if (nearRep && code < reps + 4) {
            uint32_t v = br_get(&br, 5);
            int k = code - reps;
            int nd = (int)repv[k] + (int)v - 16;
            d = nd > 0 ? (uint32_t)nd : 1;
            for (int r = reps - 1; r > 0; r--) repv[r] = repv[r - 1];
            repv[0] = d;
        } else {
            int shift = nearRep ? 4 : 0;
            if (code < reps + shift + of_base(ofmode)) {
                int nb = of_nbits(code, reps, ofmode, nearRep);
                uint32_t v = br_get(&br, nb);
                if (ofmode == 1) d = (uint32_t)(code - reps - shift + 1);
                else d = ((uint32_t)(code - reps - shift) << (ofmode == 2 ? 2 : 3)) + v + 1;
                for (int r = reps - 1; r > 0; r--) repv[r] = repv[r - 1];
                repv[0] = d;
            } else {
                int nb = code - reps - shift - of_base(ofmode);
                if (nb < 0 || nb > 31) { g_error = "bad OF"; free(lits); return 0; }
                uint32_t v = br_get(&br, nb);
                d = (1u << nb) + v + 1;
                for (int r = reps - 1; r > 0; r--) repv[r] = repv[r - 1];
                repv[0] = d;
            }
        }
        if (d == 0 || d > out) { g_error = "bad distance"; free(lits); return 0; }
        for (uint32_t k = 0; k < ml; k++) dst[out + k] = dst[out + k - d];
        out += ml; ctx = 1;
    }
    free(lits);
    return out;
}
'''

# Remove the stats-related #ifdef blocks cleanly (they reference HZ_stats).
# Keep them: they compile only when -DHZ_STATS is set.  Rename already applied.
out = head + cdf
open('hybrid.c', 'w').write(out)
print('wrote hybrid.c', len(out), 'bytes')
