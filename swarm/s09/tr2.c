/* rans4.c - independent 4-lane NEON byte-level rANS.
 *
 * Model: order-1 (or order-2) byte context, frequencies learned from the data
 * and normalised to 2^K (K=12).  All state arithmetic is 32-bit; the rANS
 * multiply by the total is a shift and renormalisation emits/consumes whole
 * bytes with shifts only.  Four independent states live in one 128-bit NEON
 * register and advance in lockstep.
 */
#include "rans4.h"
#include <arm_neon.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define K 12
#define M (1u << K)
#define MAXS (M << 8)          /* 2^(K+8): one-byte renormalisation ceiling */
#define NCTX 4096
#define NSYM 256

typedef struct {
    uint16_t cdf[NCTX][NSYM + 1]; /* cumulative frequencies; [256] == M */
    uint32_t recip[M + 1];        /* floor(2^32 / f), f in [1,M]          */
    int order;
} Model;

typedef struct {
    uint8_t *d;
    size_t len, cap;
} Buf;

static int put8(Buf *b, uint8_t v)
{
    if (b->len + 1 > b->cap) {
        size_t nc = b->cap ? b->cap * 2 : 4096;
        uint8_t *p = (uint8_t *)realloc(b->d, nc);
        if (!p) return 0;
        b->d = p; b->cap = nc;
    }
    b->d[b->len++] = v;
    return 1;
}

/* ---------- context ---------- */
static inline unsigned ctx_of(const uint8_t *s, size_t i, size_t n, int order)
{
    unsigned c1 = (i + 1 < n) ? s[i + 1] : 0u;
    if (order == 1) return c1;
    unsigned c2 = (i + 2 < n) ? s[i + 2] : 0u;
    return ((c1 << 8) | c2) & (NCTX - 1);
}

/* ---------- table construction ---------- */
static void model_build(Model *m, const uint8_t *src, size_t n, int order)
{
    static uint32_t cnt[NCTX][NSYM];
    memset(cnt, 0, sizeof(cnt));
    memset(m->cdf, 0, sizeof(m->cdf));
    m->order = order;

    for (size_t i = 0; i < n; i++) {
        unsigned c = ctx_of(src, i, n, order);
        cnt[c][src[i]]++;
    }

    for (unsigned c = 0; c < NCTX; c++) {
        uint32_t total = 0;
        for (int s = 0; s < NSYM; s++) total += cnt[c][s];
        if (!total) continue;              /* unused context: all-zero CDF */

        uint32_t f[NSYM], sum = 0;
        for (int s = 0; s < NSYM; s++) {
            uint32_t v = (uint32_t)(((uint64_t)cnt[c][s] * M) / total);
            if (cnt[c][s] && v < 2) v = 2;  /* keep every observed symbol */
            f[s] = v; sum += v;
        }
        /* Force the total to exactly M by adding/removing from the largest. */
        int big = 0;
        for (int s = 1; s < NSYM; s++) if (f[s] > f[big]) big = s;
        if (sum < M) f[big] += M - sum;
        else if (sum > M) {
            uint32_t ex = sum - M;
            uint32_t take = f[big] > ex + 2 ? ex : f[big] - 2;
            f[big] -= take;
            if (take < ex) {
                /* distribute the remainder to any other count >= 2 */
                for (int s = 0; s < NSYM && ex; s++) {
                    if (s == big || f[s] <= 2) continue;
                    uint32_t t = f[s] - 2 < ex ? f[s] - 2 : ex;
                    f[s] -= t; ex -= t;
                }
            }
        }
        uint32_t acc = 0;
        for (int s = 0; s < NSYM; s++) { m->cdf[c][s] = (uint16_t)acc; acc += f[s]; }
        m->cdf[c][NSYM] = (uint16_t)acc;
    }

    for (uint32_t f = 1; f <= M; f++)
        m->recip[f] = (uint32_t)(0x100000000ULL / f);
}

/* q = floor(x / f) via a 32-bit fixed-point reciprocal, with correction.
 * x < 2^20 here, so the estimate is at most one below the true quotient. */
static inline uint32_t qdiv(uint32_t x, uint32_t f, uint32_t r)
{
    uint32_t q = (uint32_t)(((uint64_t)x * r) >> 32);
    if ((uint32_t)(q * f) > x) q--;
    if ((uint32_t)((q + 1) * f) <= x) q++;
    return q;
}

size_t rans4_header_size(int order)
{
    (void)order;
    return 4 + 4 + 1 + 3 + 4 + 4 * 4; /* magic, n, order, pad, nctx, lane lens */
}

size_t rans4_max_compressed(size_t n)
{
    return rans4_header_size(1) + NCTX * (2 + 2) + NCTX * NSYM * 3
         + 4 * (n + 64);
}

/* ---------- encoder ---------- */
size_t rans4_compress(const uint8_t *src, size_t n, uint8_t *dst,
                      size_t dstcap, int order)
{
    if (!src || !dst || n > UINT32_MAX || (order != 1 && order != 2)) return 0;
    if (dstcap < rans4_header_size(order)) return 0;

    /* All lanes advance in groups of four: pad the input with zero bytes. */
    size_t np = (n + 3) & ~(size_t)3;
    const uint8_t *psrc = src;
    uint8_t *pad = NULL;
    if (np != n) {
        pad = (uint8_t *)calloc(np, 1);
        if (!pad) return 0;
        memcpy(pad, src, n);
        psrc = pad;
    }

    Model *m = (Model *)malloc(sizeof(Model));
    Buf out[4] = {{0}};
    if (!m) { free(pad); return 0; }
    model_build(m, psrc, np, order);

    size_t p = 0;
    memcpy(dst + p, "R4N1", 4); p += 4;
    dst[p++] = (uint8_t)(n); dst[p++] = (uint8_t)(n >> 8);
    dst[p++] = (uint8_t)(n >> 16); dst[p++] = (uint8_t)(n >> 24);
    dst[p++] = (uint8_t)order;
    dst[p++] = 0; dst[p++] = 0; dst[p++] = 0;

    uint32_t nused = 0;
    for (unsigned c = 0; c < NCTX; c++)
        if (m->cdf[c][NSYM]) nused++;
    memcpy(dst + p, &nused, 4); p += 4;

    for (unsigned c = 0; c < NCTX; c++) {
        if (!m->cdf[c][NSYM]) continue;
        uint16_t cc = (uint16_t)c, ns = 0;
        for (int s = 0; s < NSYM; s++)
            if (m->cdf[c][s + 1] > m->cdf[c][s]) ns++;
        if (p + 4 + 3u * ns > dstcap) goto fail;
        memcpy(dst + p, &cc, 2); p += 2;
        memcpy(dst + p, &ns, 2); p += 2;
        for (int s = 0; s < NSYM; s++) {
            uint16_t f = (uint16_t)(m->cdf[c][s + 1] - m->cdf[c][s]);
            if (!f) continue;
            dst[p++] = (uint8_t)s;
            memcpy(dst + p, &f, 2); p += 2;
        }
    }

    /* Four independent rANS states, packed in one NEON register. */
    uint32_t x[4] = {M, M, M, M};
    uint32x4_t vx = vld1q_u32(x);
    const uint32x4_t vM = vdupq_n_u32(M);
    const uint32x4_t vMAX = vdupq_n_u32(MAXS);

    for (size_t i = 0; i + 3 < n; i += 4) {
        uint8_t s[4] = {psrc[i], psrc[i + 1], psrc[i + 2], psrc[i + 3]};
        unsigned ctx[4] = {ctx_of(psrc, i, np, order), ctx_of(psrc, i + 1, np, order),
                           ctx_of(psrc, i + 2, np, order), ctx_of(psrc, i + 3, np, order)};
        uint32_t C[4], F[4], q[4], xa[4];
        vst1q_u32(xa, vx);
        for (int l = 0; l < 4; l++) {
            uint16_t cum = m->cdf[ctx[l]][s[l]];
            uint16_t frq = (uint16_t)(m->cdf[ctx[l]][s[l] + 1] - cum);
            if (!frq) goto fail;            /* symbol absent from trained table */
            C[l] = cum; F[l] = frq;
            q[l] = qdiv(xa[l], frq, m->recip[frq]);
        }
        uint32x4_t vq = vld1q_u32(q), vC = vld1q_u32(C), vF = vld1q_u32(F);
        /* x = q*M + C + (x - q*f) */
        vx = vaddq_u32(vaddq_u32(vmulq_u32(vq, vM), vC),
                       vsubq_u32(vld1q_u32(xa), vmulq_u32(vq, vF)));

        uint32x4_t mask = vcgeq_u32(vx, vMAX);
        while (vmaxvq_u32(mask)) {
            vst1q_u32(xa, vx);
            for (int l = 0; l < 4; l++)
                if (xa[l] >= MAXS && !put8(&out[l], (uint8_t)xa[l])) goto fail;
            vx = vbslq_u32(mask, vshrq_n_u32(vx, 8), vx);
            mask = vcgeq_u32(vx, vMAX);
        }
    }
    vst1q_u32(x, vx);
    /* flush: four big-endian bytes per lane */
    for (int l = 0; l < 4; l++)
        for (int k = 3; k >= 0; k--)
            if (!put8(&out[l], (uint8_t)(x[l] >> (8 * k)))) goto fail;

    if (p + 16 > dstcap) goto fail;
    for (int l = 0; l < 4; l++) {
        uint32_t z = (uint32_t)out[l].len;
        memcpy(dst + p, &z, 4); p += 4;
    }
    for (int l = 0; l < 4; l++) {
        if (p + out[l].len > dstcap) goto fail;
        memcpy(dst + p, out[l].d, out[l].len); p += out[l].len;
    }

    for (int l = 0; l < 4; l++) free(out[l].d);
    free(m);
    free(pad);
    return p;
fail:
    for (int l = 0; l < 4; l++) free(out[l].d);
    free(m);
    free(pad);
    return 0;
}

/* ---------- decoder ---------- */
static inline int cdf_find(const uint16_t *cdf, unsigned v)
{
    /* binary search for s with cdf[s] <= v < cdf[s+1] */
    int lo = 0, hi = NSYM - 1;
    while (lo < hi) {
        int mid = (lo + hi + 1) >> 1;
        if (cdf[mid] <= v) lo = mid; else hi = mid - 1;
    }
    return lo;
}

size_t rans4_decompress(const uint8_t *src, size_t srclen, uint8_t *dst,
                        size_t dstcap)
{
    if (!src || !dst || srclen < rans4_header_size(1)) return 0;
    size_t p = 0;
    if (memcmp(src, "R4N1", 4)) return 0;
    p += 4;
    uint32_t n = (uint32_t)src[p] | ((uint32_t)src[p + 1] << 8) |
                 ((uint32_t)src[p + 2] << 16) | ((uint32_t)src[p + 3] << 24);
    p += 4;
    int order = src[p++]; p += 3;
    if ((order != 1 && order != 2) || n > dstcap || n > UINT32_MAX) return 0;

    Model *m = (Model *)malloc(sizeof(Model));
    if (!m) return 0;
    memset(m->cdf, 0, sizeof(m->cdf));
    m->order = order;

    uint32_t nctx;
    if (p + 4 > srclen) do { fprintf(stderr, "DFAIL %d
", __LINE__); goto dfail; } while(0);
    memcpy(&nctx, src + p, 4); p += 4;
    if (nctx > NCTX) do { fprintf(stderr, "DFAIL %d
", __LINE__); goto dfail; } while(0);
    for (uint32_t k = 0; k < nctx; k++) {
        if (p + 4 > srclen) do { fprintf(stderr, "DFAIL %d
", __LINE__); goto dfail; } while(0);
        uint16_t c, ns;
        memcpy(&c, src + p, 2); p += 2;
        memcpy(&ns, src + p, 2); p += 2;
        if (c >= NCTX || p + 3u * ns > srclen) do { fprintf(stderr, "DFAIL %d
", __LINE__); goto dfail; } while(0);
        uint16_t freq[NSYM] = {0};
        for (unsigned j = 0; j < ns; j++) {
            unsigned s = src[p++];
            uint16_t f;
            memcpy(&f, src + p, 2); p += 2;
            if (s >= NSYM || !f || freq[s]) do { fprintf(stderr, "DFAIL %d
", __LINE__); goto dfail; } while(0);
            freq[s] = f;
        }
        uint32_t acc = 0;
        for (int s = 0; s < NSYM; s++) {
            m->cdf[c][s] = (uint16_t)acc;
            acc += freq[s];
        }
        m->cdf[c][NSYM] = (uint16_t)acc;
        if (acc != M) do { fprintf(stderr, "DFAIL %d
", __LINE__); goto dfail; } while(0);
    }

    uint32_t len[4];
    if (p + 16 > srclen) do { fprintf(stderr, "DFAIL %d
", __LINE__); goto dfail; } while(0);
    for (int l = 0; l < 4; l++) { memcpy(&len[l], src + p, 4); p += 4; }
    const uint8_t *S[4];
    for (int l = 0; l < 4; l++) {
        if (p + len[l] > srclen || len[l] < 4) do { fprintf(stderr, "DFAIL %d
", __LINE__); goto dfail; } while(0);
        S[l] = src + p; p += len[l];
    }

    uint32_t x[4];
    const uint8_t *cur[4];   /* next byte to consume, walking backwards */
    for (int l = 0; l < 4; l++) {
        const uint8_t *e = S[l] + len[l] - 4;
        x[l] = ((uint32_t)e[0] << 24) | ((uint32_t)e[1] << 16) |
               ((uint32_t)e[2] << 8) | (uint32_t)e[3];
        cur[l] = e;
        if (x[l] < M) do { fprintf(stderr, "DFAIL %d
", __LINE__); goto dfail; } while(0);
    }

    /* Decode in reverse of the encoder's group order: groups from the end,
     * lanes 3,2,1,0 (each lane's context is the next input byte, already
     * recovered at this point). */
    size_t npad = (n + 3) & ~(size_t)3;
    uint8_t *dec = (uint8_t *)calloc(npad ? npad : 1, 1);
    if (!dec) do { fprintf(stderr, "DFAIL %d
", __LINE__); goto dfail; } while(0);
    size_t ng = npad / 4;
    for (size_t g = ng; g > 0; g--) {
        size_t i = (g - 1) * 4;
        uint8_t s[4];
        for (int l = 3; l >= 0; l--) {
            /* Reverse the encoder's shift-only renormalisation first. */
            while (x[l] < MAXS) {
                if (cur[l] == S[l]) do { fprintf(stderr, "DFAIL2 %d
", __LINE__); goto dfail2; } while(0);
                x[l] = (x[l] << 8) | *(--cur[l]);
            }
            unsigned ctx = ctx_of(dec, i + (size_t)l, npad, order);
            uint32_t v = x[l] & (M - 1);
            int sym = cdf_find(m->cdf[ctx], v);
            while (sym < NSYM - 1 && m->cdf[ctx][sym + 1] <= v) sym++;
            uint32_t cum = m->cdf[ctx][sym];
            uint32_t frq = (uint32_t)(m->cdf[ctx][sym + 1] - cum);
            if (!frq) do { fprintf(stderr, "DFAIL2 %d
", __LINE__); goto dfail2; } while(0);
            x[l] = frq * (x[l] >> K) + (v - cum);
            s[l] = (uint8_t)sym;
        }
        for (int l = 0; l < 4; l++) dec[i + (size_t)l] = s[l];
    }

    memcpy(dst, dec, n);
    free(dec);
    free(m);
    return n;
dfail2:
    free(dec);
dfail:
    free(m);
    return 0;
}
