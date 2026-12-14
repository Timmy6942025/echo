/* Fast byte-level adaptive range coder.
 *
 * One whole input byte is coded per step against a 256-symbol adaptive CDF.
 * Contexts: order 0 (single), order 1 (previous byte), order 2/3 (hashed
 * previous bytes).  Counts are kept per symbol plus 16 group sums so that a
 * CDF walk is at most 16 + 16 adds (no Fenwick-tree log(256) random probes).
 * Each context rescales independently when its total hits MAXTOT.
 *
 * Compile-time knobs: ORDER, HASHBITS, MAXTOT, RECIP, INITCOUNT, CFG_ID.
 */
#include "fb.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#ifndef ORDER
#define ORDER 1
#endif
#ifndef HASHBITS
#define HASHBITS 12
#endif
#ifndef MAXTOT
#define MAXTOT 2048
#endif
#ifndef RECIP
#define RECIP 0
#endif
#ifndef INITCOUNT
#define INITCOUNT 1
#endif
#ifndef SEED
#define SEED 1
#endif
/* 0 = raw bytes, 1 = subtract previous byte, 2 = xor previous byte */
#ifndef XFORM
#define XFORM 0
#endif
/* 1 = find the CDF bucket by comparing against rdiv*cumulative instead of
 * dividing code/rdiv. */
#ifndef SCANV
#define SCANV 0
#endif
#ifndef CG
#define CG 0
#endif
#ifndef HASH
#define HASH 1
#endif
/* Cache the last (symbol, prefix, freq) triple per context: repeated contexts
 * avoid the CDF walk entirely on both sides. */
#ifndef LAST
#define LAST 1
#endif
#ifndef CFG_ID
#define CFG_ID 0
#endif

#if ORDER == 0
#define NCTX 1
#elif ORDER == 1
#define NCTX 256
#else
#define NCTX (1u << HASHBITS)
#endif

/* 32-bit keys keep 0xffffffff a safe "unused" sentinel for every order. */
typedef uint32_t ctxkey_t;

typedef struct {
    uint16_t cnt[NCTX][256];
    uint16_t gs[NCTX][16];
#if CG
    uint16_t cg[NCTX][17];       /* cumulative group sums, cg[0]=0 */
#endif
    uint16_t tot[NCTX];
    ctxkey_t key[NCTX];
#if LAST
    uint16_t lasts[NCTX];
    uint16_t lastlo[NCTX];
    uint16_t lastf[NCTX];
#endif
#if SEED == 1
    uint16_t cnt1[256][256];   /* order-1 fallback model, used to seed new contexts */
    uint16_t gs1[256][16];
    uint16_t tot1[256];
#endif
} Model;

static Model model;
static uint32_t invt[MAXTOT + 1];      /* 2^32 / t  (for rdiv) */
static uint32_t invd[32768];           /* 2^48 / (i << 16), i in 32768..65535 */
static int invt_ready = 0;

static inline void model_init_ctx(unsigned c, ctxkey_t k)
{
    model.key[c] = k;
    for (int i = 0; i < 256; i++)
        model.cnt[c][i] = INITCOUNT;
    for (int g = 0; g < 16; g++)
        model.gs[c][g] = (uint16_t)(16 * INITCOUNT);
#if CG
    for (int g = 0; g <= 16; g++)
        model.cg[c][g] = (uint16_t)(g * 16 * INITCOUNT);
#endif
    model.tot[c] = (uint16_t)(256 * INITCOUNT);
#if LAST
    model.lasts[c] = 0xffff;
    model.lastlo[c] = 0;
    model.lastf[c] = INITCOUNT;
#endif
}

#if SEED == 2
/* Cheaper seeding: copy the most recently used context's distribution. */
static inline void model_seed(unsigned c, ctxkey_t k, unsigned prev)
{
    (void)prev;
    model.key[c] = k;
    static unsigned last = 0;
    static int have = 0;
    if (have && last != c) {
        memcpy(model.cnt[c], model.cnt[last], sizeof model.cnt[c]);
        memcpy(model.gs[c], model.gs[last], sizeof model.gs[c]);
#if CG
        memcpy(model.cg[c], model.cg[last], sizeof model.cg[c]);
#endif
        model.tot[c] = model.tot[last];
#if LAST
        model.lasts[c] = 0xffff;
#endif
    } else {
        for (int i = 0; i < 256; i++) model.cnt[c][i] = INITCOUNT;
        for (int g = 0; g < 16; g++) model.gs[c][g] = 16 * INITCOUNT;
#if CG
        for (int g = 0; g <= 16; g++) model.cg[c][g] = g * 16 * INITCOUNT;
#endif
        model.tot[c] = 256 * INITCOUNT;
    }
    have = 1;
    last = c;
}
#elif SEED
/* Copy the order-1 distribution of the preceding byte into a fresh higher-
 * order context.  Both sides do this at exactly the same point, so it costs
 * no bits to transmit and removes the 256-symbol cold-start penalty. */
static inline void model_seed(unsigned c, ctxkey_t k, unsigned prev)
{
    model.key[c] = k;
    unsigned sum = 0;
    for (int g = 0; g < 16; g++) {
        unsigned s = 0;
        for (int j = 0; j < 16; j++) {
            unsigned v = 1 + (model.cnt1[prev][g * 16 + j] >> 1);
            model.cnt[c][g * 16 + j] = (uint16_t)v;
            s += v;
        }
        model.gs[c][g] = (uint16_t)s;
#if CG
        model.cg[c][g + 1] = (uint16_t)(sum + s);
#endif
        sum += s;
    }
    model.tot[c] = (uint16_t)sum;
#if LAST
    model.lasts[c] = 0xffff;
#endif
}

static inline void model_update1(unsigned prev, int g, int j)
{
    model.cnt1[prev][g * 16 + j]++;
    model.gs1[prev][g]++;
    unsigned t = ++model.tot1[prev];
    if (t >= MAXTOT) {
        unsigned sum = 0;
        uint16_t *cnt = model.cnt1[prev];
        for (int i = 0; i < 256; i++)
            cnt[i] = (uint16_t)((cnt[i] + 1) >> 1);
        for (int q = 0; q < 16; q++) {
            unsigned s = 0;
            for (int i = 0; i < 16; i++) s += cnt[q * 16 + i];
            model.gs1[prev][q] = (uint16_t)s;
            sum += s;
        }
        model.tot1[prev] = (uint16_t)sum;
    }
}
#endif

static void model_reset(void)
{
    if (!invt_ready) {
        for (unsigned t = 1; t <= MAXTOT; t++)
            invt[t] = (uint32_t)((1ULL << 32) / t);
        for (unsigned i = 32768; i < 65536; i++)
            invd[i - 32768] = (uint32_t)((1ULL << 48) / ((uint64_t)i << 16));
        invt_ready = 1;
    }
#if ORDER == 0
    model_init_ctx(0, 0);
#elif ORDER == 1
    for (unsigned c = 0; c < NCTX; c++)
        model_init_ctx(c, (ctxkey_t)c);
#else
    memset(model.key, 0xff, sizeof model.key);
#endif
#if SEED == 1
    for (unsigned c = 0; c < 256; c++) {
        for (int i = 0; i < 256; i++) model.cnt1[c][i] = INITCOUNT;
        for (int g = 0; g < 16; g++) model.gs1[c][g] = 16 * INITCOUNT;
        model.tot1[c] = 256 * INITCOUNT;
    }
#endif
}

static inline unsigned ctx_index(unsigned p2, unsigned p1)
{
#if ORDER == 0
    (void)p2; (void)p1;
    return 0;
#elif ORDER == 1
    (void)p2;
    return p1;
#elif ORDER == 2
    return (unsigned)(((p2 * 2654435761u + p1 * 2246822519u) >> (32 - HASHBITS)) & (NCTX - 1));
#elif HASH
    return (unsigned)(((p2 * 2654435761u + p1 * 668265263u) >> (32 - HASHBITS)) & (NCTX - 1));
#else
    return (unsigned)((((p2 << 8) | p1) + ((p2 << 3) ^ p1)) & (NCTX - 1));
#endif
}

static inline ctxkey_t ctx_key(unsigned p2, unsigned p1)
{
#if ORDER == 0
    (void)p2; (void)p1;
    return 0;
#elif ORDER == 1
    (void)p2;
    return (ctxkey_t)p1;
#elif ORDER == 2
    return (ctxkey_t)((p2 << 8) | p1);
#else
    return (ctxkey_t)((p2 << 16) | p1);
#endif
}

static inline void ctx_enter(unsigned c, ctxkey_t k, unsigned prev)
{
#if ORDER >= 2
    if (model.key[c] != k) {
#if SEED == 1
        model_seed(c, k, prev);
#else
        model_init_ctx(c, k);
#endif
    }
#else
    (void)c; (void)k; (void)prev;
#endif
}

static inline int model_update(unsigned c, int g, int j)
{
    int rescaled = 0;
    uint16_t *cnt = model.cnt[c];
    cnt[g * 16 + j]++;
    model.gs[c][g]++;
#if CG
    for (int q = g + 1; q <= 16; q++) model.cg[c][q]++;
#endif
    unsigned t = ++model.tot[c];
    if (t >= MAXTOT) {
        rescaled = 1;
        unsigned sum = 0;
        for (int i = 0; i < 256; i++) {
            unsigned v = (cnt[i] + 1) >> 1;
            cnt[i] = (uint16_t)v;
        }
        for (int q = 0; q < 16; q++) {
            unsigned s = 0;
            for (int i = 0; i < 16; i++)
                s += cnt[q * 16 + i];
            model.gs[c][q] = (uint16_t)s;
            sum += s;
#if CG
            model.cg[c][q + 1] = (uint16_t)sum;
#endif
        }
        model.tot[c] = (uint16_t)sum;
#if LAST
        model.lasts[c] = 0xffff;
#endif
    }
    return rescaled;
}

/* LZMA-style 32-bit range coder with carry propagation.
 * Sub-interval boundaries are multiples of rdiv = floor(range / total), which
 * makes decoding an exact integer division (code / rdiv) with no CDF binary
 * search.  The encoder keeps a 64-bit accumulator so carries into the emitted
 * byte stream are detected and propagated through cached 0xFF runs. */
static inline uint32_t get_rdiv(uint32_t range, unsigned t)
{
#if RECIP
    return (uint32_t)(((uint64_t)range * invt[t]) >> 32);
#else
    return range / t;
#endif
}

/* Approximate code / rdiv; corrected against exact boundaries by the caller. */
static inline unsigned get_v(uint32_t code, uint32_t rdiv, unsigned t)
{
#ifdef EXACTV
    uint32_t v = code / rdiv;
    return v < t ? v : t - 1;
#elif RECIP
    /* 48-bit fixed-point reciprocal with a 16-bit normalised index.  The
     * relative error is < 2^-31, so v is exact or one CDF count off; the
     * caller's boundary check fixes that. */
    uint32_t v;
    if (rdiv >= (1u << 31)) {
        v = (uint32_t)(((__uint128_t)code * invd[(rdiv >> 16) - 32768]) >> 48);
    } else {
        unsigned sh = (unsigned)__builtin_clz(rdiv);
        uint32_t dn = rdiv << sh;
        v = (uint32_t)(((__uint128_t)((uint64_t)code << sh) *
                        invd[(dn >> 16) - 32768]) >> 48);
    }
    return v < t ? v : t - 1;
#else
    uint32_t v = code / rdiv;
    return v < t ? v : t - 1;
#endif
}

static inline void shift_low(uint64_t *low, uint8_t *cache, unsigned *cache_size,
                             uint8_t **op)
{
    uint32_t lowhi = (uint32_t)(*low >> 32);
    if (lowhi != 0 || (uint32_t)(*low) < 0xff000000u) {
        *(*op)++ = (uint8_t)(*cache + lowhi);
        for (unsigned q = 0; q < *cache_size; q++)
            *(*op)++ = (uint8_t)(0xffu + lowhi);
        *cache = (uint8_t)(*low >> 24);
        *cache_size = 0;
    } else {
        (*cache_size)++;
    }
    *low = (uint32_t)(*low << 8);
}

static inline void renorm_dec(uint32_t *code, uint32_t *range, const uint8_t **ip,
                              const uint8_t **endp)
{
    while (*range < (1u << 24)) {
        *code = (*code << 8) | (uint8_t)(*ip < *endp ? *(*ip)++ : 0);
        *range <<= 8;
    }
}

int fb_encode(const uint8_t *src, size_t n, uint8_t *dst, size_t *dstlen)
{
    if (!n) { *dstlen = 0; return -1; }
    model_reset();
    uint8_t *op = dst + 1;
    uint64_t low = 0;
    uint32_t range = 0xffffffffu;
    uint8_t cache = 0;
    unsigned cache_size = 1;
    unsigned p1 = 0, p2 = 0, prev = 0;

    for (size_t i = 0; i < n; i++) {
#if XFORM == 1
        unsigned s = (src[i] - prev) & 255u;
#elif XFORM == 2
        unsigned s = src[i] ^ prev;
#else
        unsigned s = src[i];
#endif
        prev = src[i];
        unsigned c = ctx_index(p2, p1);
        ctxkey_t k = ctx_key(p2, p1);
        ctx_enter(c, k, p1);

        uint16_t *cnt = model.cnt[c];
        uint16_t *gs = model.gs[c];
        unsigned g = s >> 4, j = s & 15;
        uint16_t lo;
        unsigned f;
#if LAST
        if (model.lasts[c] == s) {
            lo = model.lastlo[c];
            f = model.lastf[c];
        } else
#endif
        {
            lo = 0;
            for (unsigned q = 0; q < g; q++) lo += gs[q];
            for (unsigned q = 0; q < j; q++) lo += cnt[g * 16 + q];
            f = cnt[g * 16 + j];
        }
        unsigned t = model.tot[c];

        uint32_t rdiv = get_rdiv(range, t);
        low += (uint64_t)rdiv * lo;
        range = rdiv * f;
#ifdef FB_DEBUG
        if (i < 30) fprintf(stderr, "ENC i=%zu s=%u c=%u lo=%u f=%u t=%u R=%u low=%08llx\n",
                            i, s, c, lo, f, t, range, (unsigned long long)low);
#endif
#ifdef FB_DEBUG
        if (range == 0) { fprintf(stderr, "ZERO RANGE at i=%zu s=%u c=%u lo=%u f=%u t=%u\n", i, s, c, lo, f, t); abort(); }
#endif
        while (range < (1u << 24)) {
            shift_low(&low, &cache, &cache_size, &op);
            range <<= 8;
#ifdef FB_DEBUG
            if ((size_t)(op - dst) > 100000000) { fprintf(stderr, "OVERFLOW at i=%zu\n", i); abort(); }
#endif
        }
        int rescaled = model_update(c, (int)g, (int)j);
#if LAST
        if (!rescaled) {
            model.lasts[c] = (uint16_t)s;
            model.lastlo[c] = lo;
            model.lastf[c] = (uint16_t)cnt[g * 16 + j];
        }
#endif
#if SEED == 1 && ORDER >= 2
        model_update1(p1, (int)g, (int)j);
#endif
        p2 = p1;
        p1 = s;
    }
    for (int i = 0; i < 5; i++)
        shift_low(&low, &cache, &cache_size, &op);
    dst[0] = (uint8_t)CFG_ID;
    *dstlen = (size_t)(op - dst);
    return 0;
}

int fb_decode(const uint8_t *src, size_t srclen, uint8_t *dst, size_t n)
{
    if (!n || srclen < 6 || src[0] != CFG_ID) return -1;
    model_reset();
    /* The encoder's first ShiftLow emits two placeholder bytes (initial
     * cache = 0 and one cached 0xFF) before the interval's top byte. */
    const uint8_t *ip = src + 3;
    const uint8_t *end = src + srclen;
    uint32_t code = 0;
    for (int q = 0; q < 4; q++)
        code = (code << 8) | (uint8_t)(ip < end ? *ip++ : 0);
    uint32_t range = 0xffffffffu;
    unsigned p1 = 0, p2 = 0, prev = 0;

    for (size_t i = 0; i < n; i++) {
#ifdef FB_DEBUG
        if (i % 10000 == 0) fprintf(stderr, "DEC progress i=%zu code=%08x range=%08x\n", i, code, range);
#endif
        unsigned c = ctx_index(p2, p1);
        ctxkey_t k = ctx_key(p2, p1);
        ctx_enter(c, k, p1);

        uint16_t *cnt = model.cnt[c];
        uint16_t *gs = model.gs[c];
        unsigned t = model.tot[c];
        uint32_t rdiv = get_rdiv(range, t);
        unsigned g, lo, j, f, s;
#if SCANV
#if LAST
        /* Fast path: previous symbol in this context still predicts it. */
        if (model.lasts[c] != 0xffff) {
            uint16_t sl = model.lastlo[c], sf = model.lastf[c];
            uint32_t b0 = rdiv * (unsigned)sl;
            if (code >= b0 && code - b0 < rdiv * (unsigned)sf) {
                s = model.lasts[c];
                lo = sl; f = sf;
                g = s >> 4; j = s & 15;
                goto found;
            }
        }
#endif
        /* Compare the code against exact sub-interval boundaries; no integer
         * division is needed anywhere in the decode hot loop. */
#if CG
        unsigned a = 0, b = 16;
        while (a + 1 < b) {
            unsigned mid = (a + b) >> 1;
            if (code >= rdiv * (unsigned)model.cg[c][mid]) a = mid;
            else b = mid;
        }
        g = a;
        lo = model.cg[c][g];
#else
        unsigned cum = 0;
        for (g = 0; g < 16; g++) {
            if (code < rdiv * (cum + gs[g])) break;
            cum += gs[g];
        }
        if (g == 16) { g = 15; cum = t - gs[15]; }
        lo = cum;
#endif
        for (j = 0; j < 16; j++) {
            if (code < rdiv * (lo + cnt[g * 16 + j])) break;
            lo += cnt[g * 16 + j];
        }
        if (j == 16) j = 15;
        f = cnt[g * 16 + j];
        s = g * 16 + j;
#else
        unsigned v = get_v(code, rdiv, t);   /* CDF bucket (RECIP: approximate) */
        g = 0; lo = 0;
        while (g < 16 && v >= gs[g]) { v -= gs[g]; lo += gs[g]; g++; }
        j = 0;
        while (j < 16 && v >= cnt[g * 16 + j]) {
            v -= cnt[g * 16 + j]; lo += cnt[g * 16 + j]; j++;
        }
        f = cnt[g * 16 + j];
        s = g * 16 + j;
#if RECIP
        /* The approximate bucket can be off by one counted symbol. */
        uint64_t b0 = (uint64_t)rdiv * lo, b1 = b0 + (uint64_t)rdiv * f;
#ifdef CORRSTAT
        extern unsigned long long fb_corr_fwd, fb_corr_bwd, fb_corr_syms;
        if (code >= b1) fb_corr_fwd++;
        if (code < b0) fb_corr_bwd++;
        fb_corr_syms += s;
#endif
        while (code >= b1 && s < 255) {
            lo += f; f = cnt[s + 1]; b0 = b1; b1 += (uint64_t)rdiv * f; s++;
        }
        while (code < b0 && s > 0) {
            f = cnt[s]; s--; f = cnt[s]; b1 = b0; b0 -= (uint64_t)rdiv * f;
        }
        g = s >> 4; j = s & 15; f = cnt[s];
#endif
#endif
#if LAST
found: ;
#endif
        code -= rdiv * lo;
        range = rdiv * f;
#ifdef FB_DEBUG
        if (i < 30) fprintf(stderr, "DEC i=%zu s=%u c=%u lo=%u f=%u t=%u R=%u code=%08x\n",
                            i, s, c, lo, f, t, range, code);
#endif
        renorm_dec(&code, &range, &ip, &end);
#if XFORM == 1
        dst[i] = (uint8_t)((prev + s) & 255u);
#elif XFORM == 2
        dst[i] = (uint8_t)(prev ^ s);
#else
        dst[i] = (uint8_t)s;
#endif
        prev = dst[i];
        int rescaled = model_update(c, (int)g, (int)j);
#if LAST
        if (!rescaled) {
            model.lasts[c] = (uint16_t)s;
            model.lastlo[c] = lo;
            model.lastf[c] = (uint16_t)cnt[g * 16 + j];
        }
#endif
#if SEED == 1 && ORDER >= 2
        model_update1(p1, (int)g, (int)j);
#endif
        p2 = p1;
        p1 = s;
    }
    return (ip <= end) ? 0 : -1;
}

const char *fb_config_name(void)
{
    static char buf[64];
    snprintf(buf, sizeof buf, "o%d/h%d/t%d/%s/i%d", ORDER, HASHBITS, MAXTOT,
             RECIP ? "recip" : "div", INITCOUNT);
    return buf;
}

/* =====================================================================
 * s35 addition: persistent-state chunked streaming API for the byte coder.
 *
 * The range coder in fb.c is *already* incremental: carries are held back in
 * `cache`/`cache_size` instead of being written immediately, and the decoder
 * renormalises from a sequential byte stream.  We therefore do not need to
 * flush at a chunk boundary at all.  Keeping (low, range, cache, cache_size,
 * p1, p2, prev) plus the global Model alive across calls makes the
 * concatenation of all chunk payloads byte-identical to fb_encode() called
 * once on the whole input.  Only the model reset moves to begin().
 *
 * Encoder: fb_enc_init -> fb_enc_chunk* -> fb_enc_finish
 * Decoder: fb_dec_init(fp) -> fb_dec_chunk*, where fp is positioned at the
 *          first compressed payload byte (the 1-byte CFG id lives in the
 *          chunk container header, not in the payload).
 * ===================================================================== */

typedef struct {
    uint64_t low;
    uint32_t range;
    uint8_t cache;
    unsigned cache_size;
    unsigned p1, p2, prev;
    uint8_t *op;                  /* output cursor of the current chunk */
} FBEncStream;

typedef struct {
    uint32_t code, range;
    unsigned p1, p2, prev;
    FILE *f;                      /* compressed stream after the config byte */
    uint8_t buf[65536];           /* bounded read buffer: no whole-file buffer */
    size_t pos, len;
    int eof;
} FBDecStream;

uint8_t fb_config_id(void) { return (uint8_t)CFG_ID; }

void fb_enc_init(FBEncStream *s)
{
    model_reset();
    s->low = 0;
    s->range = 0xffffffffu;
    s->cache = 0;
    s->cache_size = 1;
    s->p1 = s->p2 = s->prev = 0;
    s->op = NULL;
}

int fb_enc_chunk(FBEncStream *s, const uint8_t *src, size_t n,
                 uint8_t *dst, size_t *dstlen)
{
    if (!s) return -1;
    s->op = dst;
    uint8_t **op = &s->op;
    for (size_t i = 0; i < n; i++) {
#if XFORM == 1
        unsigned sv = (src[i] - s->prev) & 255u;
#elif XFORM == 2
        unsigned sv = src[i] ^ s->prev;
#else
        unsigned sv = src[i];
#endif
        s->prev = src[i];
        unsigned c = ctx_index(s->p2, s->p1);
        ctxkey_t k = ctx_key(s->p2, s->p1);
        ctx_enter(c, k, s->p1);

        uint16_t *cnt = model.cnt[c];
        uint16_t *gs = model.gs[c];
        unsigned g = sv >> 4, j = sv & 15;
        uint16_t lo;
        unsigned f;
#if LAST
        if (model.lasts[c] == sv) {
            lo = model.lastlo[c];
            f = model.lastf[c];
        } else
#endif
        {
            lo = 0;
            for (unsigned q = 0; q < g; q++) lo += gs[q];
            for (unsigned q = 0; q < j; q++) lo += cnt[g * 16 + q];
            f = cnt[g * 16 + j];
        }
        unsigned t = model.tot[c];

        uint32_t rdiv = get_rdiv(s->range, t);
        s->low += (uint64_t)rdiv * lo;
        s->range = rdiv * f;
        while (s->range < (1u << 24)) {
            shift_low(&s->low, &s->cache, &s->cache_size, op);
            s->range <<= 8;
        }
        int rescaled = model_update(c, (int)g, (int)j);
#if LAST
        if (!rescaled) {
            model.lasts[c] = (uint16_t)sv;
            model.lastlo[c] = lo;
            model.lastf[c] = (uint16_t)cnt[g * 16 + j];
        }
#endif
#if SEED == 1 && ORDER >= 2
        model_update1(s->p1, (int)g, (int)j);
#endif
        s->p2 = s->p1;
        s->p1 = sv;
    }
    *dstlen = (size_t)(s->op - dst);
    return 0;
}

int fb_enc_finish(FBEncStream *s, uint8_t *dst, size_t *dstlen)
{
    /* dst is a fresh buffer for the LZMA-style flush bytes only.  Reset the
     * cursor here: leaving it at the last chunk's end would re-emit that
     * chunk (the bug found by the first byte-equivalence run). */
    s->op = dst;
    uint8_t **op = &s->op;
    for (int i = 0; i < 5; i++)
        shift_low(&s->low, &s->cache, &s->cache_size, op);
    *dstlen = (size_t)(s->op - dst);
    return 0;
}

static inline uint8_t fb_rd(FBDecStream *s)
{
    if (s->pos == s->len) {
        if (s->eof) return 0;
        s->len = fread(s->buf, 1, sizeof s->buf, s->f);
        s->pos = 0;
        if (!s->len) { s->eof = 1; return 0; }
    }
    return s->buf[s->pos++];
}

static inline void fb_renorm(FBDecStream *s)
{
    while (s->range < (1u << 24)) {
        s->code = (s->code << 8) | fb_rd(s);
        s->range <<= 8;
    }
}

int fb_dec_init(FBDecStream *s, FILE *fp)
{
    if (!fp) return -1;
    model_reset();
    s->f = fp;
    s->pos = s->len = 0;
    s->eof = 0;
    s->p1 = s->p2 = s->prev = 0;
    /* The encoder holds back two placeholder bytes before the interval's top
     * byte; the reference decoder starts at src+3, i.e. skips payload[0..1]. */
    (void)fb_rd(s);
    (void)fb_rd(s);
    s->code = 0;
    for (int q = 0; q < 4; q++)
        s->code = (s->code << 8) | fb_rd(s);
    s->range = 0xffffffffu;
    return 0;
}

int fb_dec_chunk(FBDecStream *s, uint8_t *dst, size_t n)
{
    if (!s) return -1;
    for (size_t i = 0; i < n; i++) {
        unsigned c = ctx_index(s->p2, s->p1);
        ctxkey_t k = ctx_key(s->p2, s->p1);
        ctx_enter(c, k, s->p1);

        uint16_t *cnt = model.cnt[c];
        uint16_t *gs = model.gs[c];
        unsigned t = model.tot[c];
        uint32_t rdiv = get_rdiv(s->range, t);
        unsigned g, lo, j, f, sv;
#if SCANV
#if LAST
        /* Fast path: previous symbol in this context still predicts it. */
        if (model.lasts[c] != 0xffff) {
            uint16_t sl = model.lastlo[c], sf = model.lastf[c];
            uint32_t b0 = rdiv * (unsigned)sl;
            if (s->code >= b0 && s->code - b0 < rdiv * (unsigned)sf) {
                sv = model.lasts[c];
                lo = sl; f = sf;
                g = sv >> 4; j = sv & 15;
                goto found_s;
            }
        }
#endif
        unsigned cum = 0;
        for (g = 0; g < 16; g++) {
            if (s->code < rdiv * (cum + gs[g])) break;
            cum += gs[g];
        }
        if (g == 16) { g = 15; cum = t - gs[15]; }
        lo = cum;
        for (j = 0; j < 16; j++) {
            if (s->code < rdiv * (lo + cnt[g * 16 + j])) break;
            lo += cnt[g * 16 + j];
        }
        if (j == 16) j = 15;
        f = cnt[g * 16 + j];
        sv = g * 16 + j;
#else
        unsigned v = get_v(s->code, rdiv, t);
        g = 0; lo = 0;
        while (g < 16 && v >= gs[g]) { v -= gs[g]; lo += gs[g]; g++; }
        j = 0;
        while (j < 16 && v >= cnt[g * 16 + j]) {
            v -= cnt[g * 16 + j]; lo += cnt[g * 16 + j]; j++;
        }
        f = cnt[g * 16 + j];
        sv = g * 16 + j;
#if RECIP
        uint64_t b0 = (uint64_t)rdiv * lo, b1 = b0 + (uint64_t)rdiv * f;
        while (s->code >= b1 && sv < 255) {
            lo += f; f = cnt[sv + 1]; b0 = b1; b1 += (uint64_t)rdiv * f; sv++;
        }
        while (s->code < b0 && sv > 0) {
            f = cnt[sv]; sv--; f = cnt[sv]; b1 = b0; b0 -= (uint64_t)rdiv * f;
        }
        g = sv >> 4; j = sv & 15; f = cnt[sv];
#endif
#endif
#if LAST
found_s: ;
#endif
        s->code -= rdiv * lo;
        s->range = rdiv * f;
        fb_renorm(s);
#if XFORM == 1
        dst[i] = (uint8_t)((s->prev + sv) & 255u);
#elif XFORM == 2
        dst[i] = (uint8_t)(s->prev ^ sv);
#else
        dst[i] = (uint8_t)sv;
#endif
        s->prev = dst[i];
        int rescaled = model_update(c, (int)g, (int)j);
#if LAST
        if (!rescaled) {
            model.lasts[c] = (uint16_t)sv;
            model.lastlo[c] = lo;
            model.lastf[c] = (uint16_t)cnt[g * 16 + j];
        }
#endif
#if SEED == 1 && ORDER >= 2
        model_update1(s->p1, (int)g, (int)j);
#endif
        s->p2 = s->p1;
        s->p1 = sv;
    }
    return 0;
}

size_t fb_model_bytes(void)
{
    return sizeof model + sizeof invt + sizeof invd;
}
