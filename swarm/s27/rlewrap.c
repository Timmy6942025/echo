#include "rlewrap.h"
#include "fastlz.h"

#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* helpers                                                             */
/* ------------------------------------------------------------------ */

static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);  p[3] = (uint8_t)v;
}
static uint32_t get32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}
static size_t vlen(uint32_t v) {
    size_t k = 1;
    while (v >= 128) { v >>= 7; k++; }
    return k;
}
static size_t putv(uint8_t *p, uint32_t v) {
    size_t k = 0;
    while (v >= 128) { p[k++] = (uint8_t)(v & 127) | 0x80; v >>= 7; }
    p[k++] = (uint8_t)v;
    return k;
}
static size_t getv(const uint8_t *p, uint32_t *v) {
    uint32_t r = 0; size_t k = 0, sh = 0;
    for (;;) {
        uint8_t b = p[k++];
        r |= (uint32_t)(b & 127) << sh;
        if (!(b & 128)) break;
        sh += 7;
        if (sh > 28) break;
    }
    *v = r; return k;
}

static const char *g_err = "ok";
const char *rz_error(void) { return g_err; }

static int g_mode = 0, g_prof = 0;
static size_t g_pn = 0;
void rz_last(int *mode, int *profile, size_t *pn) {
    if (mode) *mode = g_mode;
    if (profile) *profile = g_prof;
    if (pn) *pn = g_pn;
}

size_t rz_compress_bound(size_t n) {
    return FLZ_compressBound(n) + 8192 + (n >> 1);
}

/* profile 0 == core `lz`, profile 1 == core `lzs` */
static void lz_params(FLZParams *p, int prof) {
    FLZ_defaults(p);
    if (prof == 0) {
        p->hashBits = 11; p->candidates = 4; p->minMatch = 5;
        p->lazy = 2; p->reps = 8; p->insLimit = 4; p->hashBytes = 8;
        p->ofExact = 2;
    } else {
        p->hashBits = 15; p->candidates = 2; p->minMatch = 4;
        p->lazy = 1; p->reps = 4; p->insLimit = 32; p->hashBytes = 4;
        p->ofExact = 0;
    }
}

/* FLZ_compressBound reserves only 4096 bytes for Huffman tables; tiny
 * inputs need a little more scratch room. Wire frame is unaffected. */
static size_t flz_encode(const uint8_t *src, size_t n, int prof,
                         uint8_t *dst, size_t cap) {
    FLZParams p; lz_params(&p, prof);
    return FLZ_compress(src, n, dst, cap, &p);
}

/* ------------------------------------------------------------------ */
/* prefilters                                                          */
/* ------------------------------------------------------------------ */

/* Least frequent byte outside the set of legal period codes {1,2,4,8},
 * so the token grammar is unambiguous. */
static unsigned pick_esc(const uint8_t *in, size_t n) {
    size_t freq[256];
    memset(freq, 0, sizeof(freq));
    for (size_t i = 0; i < n; i++) freq[in[i]]++;
    unsigned best = 0;
    size_t bf = (size_t)-1;
    for (unsigned b = 0; b < 256; b++) {
        if (b == 1 || b == 2 || b == 4 || b == 8) continue;
        if (freq[b] < bf) { bf = freq[b]; best = b; }
    }
    return best;
}

/* Inline periodic RLE. A maximal run of a repeated 1/2/4/8-byte pattern
 * with >=4 repetitions and positive savings becomes
 *     ESC, period, varint(reps), pattern bytes
 * A literal ESC byte becomes ESC ESC. */
static uint8_t *rle_filter(const uint8_t *in, size_t n, size_t *pn,
                           unsigned *esc, size_t *nruns) {
    unsigned E = pick_esc(in, n);
    uint8_t *P = (uint8_t *)malloc(2 * n + 64);
    if (!P) { g_err = "rle malloc"; return NULL; }
    size_t q = 0, i = 0, runs = 0;
    static const unsigned periods[4] = {1, 2, 4, 8};

    while (i < n) {
        if (in[i] == E) { P[q++] = E; P[q++] = E; i++; continue; }
        int bestp = 0;
        size_t bestr = 0, bestsave = 0;
        for (int pi = 0; pi < 4; pi++) {
            unsigned p = periods[pi];
            if (p > n - i) break;
            if (i >= p && in[i - p] == in[i]) continue; /* mid-run phase */
            unsigned m;
            for (m = 1; m < p; m++) if (in[i + m] != in[i]) break;
            if (m != p) continue;
            size_t r = 1;
            for (;;) {
                size_t pos = i + r * p;
                if (pos > n || p > n - pos) break;
                unsigned j;
                for (j = 0; j < p; j++) if (in[pos + j] != in[i + j]) break;
                if (j != p) break;
                r++;
            }
            if (r < 4) continue;
            size_t tok = 2 + (size_t)p + vlen((uint32_t)r);
            size_t lit = (size_t)p * r;
            if (lit > tok) {
                size_t save = lit - tok;
                if (save > bestsave) {
                    bestsave = save; bestp = (int)p; bestr = r;
                }
            }
        }
        if (bestp) {
            P[q++] = E;
            P[q++] = (uint8_t)bestp;
            q += putv(P + q, (uint32_t)bestr);
            for (int m = 0; m < bestp; m++) P[q++] = in[i + m];
            i += (size_t)bestp * bestr;
            runs++;
        } else {
            P[q++] = in[i++];
        }
    }
    *pn = q; *esc = E; *nruns = runs;
    return P;
}

static int rle_inverse(const uint8_t *P, size_t pn, uint8_t *out,
                       size_t outlen, unsigned E) {
    size_t ip = 0, oq = 0;
    while (oq < outlen) {
        if (ip >= pn) { g_err = "rle truncated"; return -1; }
        uint8_t c = P[ip++];
        if (c != (uint8_t)E) { out[oq++] = c; continue; }
        if (ip >= pn) { g_err = "rle truncated"; return -1; }
        uint8_t nx = P[ip++];
        if (nx == (uint8_t)E) { out[oq++] = (uint8_t)E; continue; }
        unsigned p = nx;
        if (p != 1 && p != 2 && p != 4 && p != 8) { g_err = "bad period"; return -1; }
        uint32_t r = 0;
        ip += getv(P + ip, &r);
        if (ip + p > pn) { g_err = "bad token"; return -1; }
        if ((size_t)r > (outlen - oq) / p) { g_err = "run overflow"; return -1; }
        for (uint32_t j = 0; j < r; j++)
            for (unsigned m = 0; m < p; m++) out[oq++] = P[ip + m];
        ip += p;
    }
    if (ip != pn) { g_err = "trailing rle bytes"; return -1; }
    return 0;
}

static void d2_forward(const uint8_t *in, size_t n, uint8_t *out) {
    for (size_t i = 0; i < n; i++)
        out[i] = (uint8_t)(in[i] - (i >= 2 ? in[i - 2] : 0));
}
static void d2_inverse(const uint8_t *P, size_t n, uint8_t *out) {
    for (size_t i = 0; i < n; i++)
        out[i] = (uint8_t)(P[i] + (i >= 2 ? out[i - 2] : 0));
}

/* O(n) heuristics: which prefilters could possibly pay off? */
static void stats(const uint8_t *in, size_t n,
                  int *binaryish, int *has_runs, int *want_d2) {
    size_t zeros = 0, ctrl = 0, d2z = 0, runbytes = 0;
    for (size_t i = 0; i < n; i++) {
        if (in[i] == 0) zeros++;
        if (in[i] < 32) ctrl++;
    }
    for (size_t i = 0; i < n; i++)
        if ((uint8_t)(in[i] - (i >= 2 ? in[i - 2] : 0)) == 0) d2z++;
    for (size_t i = 0; i < n;) {
        if (in[i] != 0) { i++; continue; }
        size_t j = i + 1;
        while (j < n && in[j] == 0) j++;
        if (j - i >= 4) runbytes += j - i;
        i = j;
    }
    *binaryish = (n && (zeros * 100 > n || ctrl * 100 > n * 15));
    *has_runs = (runbytes * 2000 >= n);
    *want_d2 = (n && d2z * 100 > n * 30);
}

/* ------------------------------------------------------------------ */
/* encode                                                              */
/* ------------------------------------------------------------------ */

typedef struct {
    int mode, prof, esc, has_rle;
    const uint8_t *src;
    size_t srclen;
    uint8_t *frame;
    size_t flen;
    uint8_t *owned; /* buffer to free */
} Cand;

size_t rz_encode(const uint8_t *in, size_t n, uint8_t *out, size_t cap) {
    g_err = "ok"; g_mode = 0; g_prof = 0; g_pn = n;
    if (cap < 6) { g_err = "cap"; return 0; }

    int binaryish, has_runs, want_d2;
    stats(in, n, &binaryish, &has_runs, &want_d2);

    uint8_t *rle_buf = NULL, *d2_buf = NULL, *d2rle_buf = NULL;
    size_t rle_len = 0, d2rle_len = 0, nruns = 0;
    unsigned rle_esc = 0, d2rle_esc = 0;

    Cand c[8];
    int nc = 0;
    uint8_t *scratch = malloc(FLZ_compressBound(2 * n + 64) + 8192 + 128);

#define ADD(M, P, S, L, E, OWN) do {                                        \
    Cand *x = &c[nc++];                                                     \
    x->mode = (M); x->prof = (P); x->src = (S); x->srclen = (L);            \
    x->esc = (E); x->has_rle = ((M) == 2 || (M) == 3 || (M) == 6 || (M) == 7); \
    x->owned = (OWN); x->flen = 0; x->frame = NULL;                         \
} while (0)

    ADD(0, 0, in, n, 0, NULL);
    if (binaryish) ADD(1, 1, in, n, 0, NULL);

    if (has_runs) {
        rle_buf = rle_filter(in, n, &rle_len, &rle_esc, &nruns);
        if (!rle_buf) goto fail;
        ADD(2, 0, rle_buf, rle_len, (int)rle_esc, NULL);
        if (binaryish) ADD(3, 1, rle_buf, rle_len, (int)rle_esc, NULL);
    }
    if (want_d2) {
        d2_buf = (uint8_t *)malloc(n ? n : 1);
        if (!d2_buf) goto fail;
        d2_forward(in, n, d2_buf);
        ADD(4, 0, d2_buf, n, 0, NULL);
        ADD(5, 1, d2_buf, n, 0, NULL);
        /* The delta stream is where held values become long zero runs, so
         * decide on the delta stream, not on the raw input. */
        size_t zr = 0;
        for (size_t i = 0; i < n;) {
            if (d2_buf[i] != 0) { i++; continue; }
            size_t j = i + 1;
            while (j < n && d2_buf[j] == 0) j++;
            if (j - i >= 4) zr += j - i;
            i = j;
        }
        if (zr * 2000 >= n) {
            size_t nr2 = 0;
            d2rle_buf = rle_filter(d2_buf, n, &d2rle_len, &d2rle_esc, &nr2);
            if (!d2rle_buf) goto fail;
            ADD(6, 0, d2rle_buf, d2rle_len, (int)d2rle_esc, NULL);
            ADD(7, 1, d2rle_buf, d2rle_len, (int)d2rle_esc, NULL);
        }
    }

    if (!scratch) { g_err = "scratch malloc"; goto fail; }

    for (int k = 0; k < nc; k++) {
        size_t cl = flz_encode(c[k].src, c[k].srclen, c[k].prof,
                               scratch, FLZ_compressBound(c[k].srclen) + 8192 + 128);
        if (!cl) { g_err = FLZ_error(); goto fail; }
        c[k].flen = cl;
        c[k].frame = (uint8_t *)malloc(cl);
        if (!c[k].frame) { g_err = "frame malloc"; goto fail; }
        memcpy(c[k].frame, scratch, cl);
    }

    int best = 0;
    size_t bestcost = c[0].flen + 6;
    for (int k = 1; k < nc; k++) {
        size_t cost = c[k].flen + 6 + (c[k].has_rle ? 1 : 0);
        if (cost < bestcost) { bestcost = cost; best = k; }
    }
    if (bestcost > cap) { g_err = "cap"; goto fail; }

    Cand *w = &c[best];
    out[0] = (uint8_t)w->mode;
    out[1] = (uint8_t)w->prof;
    put32(out + 2, (uint32_t)w->flen);
    memcpy(out + 6, w->frame, w->flen);
    size_t total = 6 + w->flen;
    if (w->has_rle) { out[total++] = (uint8_t)w->esc; }

    g_mode = w->mode; g_prof = w->prof;
    g_pn = w->srclen;

    for (int k = 0; k < nc; k++) free(c[k].frame);
    free(scratch); free(rle_buf); free(d2_buf); free(d2rle_buf);
    return total;

fail:
    for (int k = 0; k < nc; k++) free(c[k].frame);
    free(scratch); free(rle_buf); free(d2_buf); free(d2rle_buf);
    return 0;
}

/* ------------------------------------------------------------------ */
/* decode                                                              */
/* ------------------------------------------------------------------ */

int rz_decode(const uint8_t *enc, size_t enclen, uint8_t *out, size_t outlen) {
    g_err = "ok";
    if (enclen < 6) { g_err = "short"; return -1; }
    unsigned mode = enc[0], prof = enc[1];
    size_t flz_len = get32(enc + 2);
    if (flz_len > enclen - 6) { g_err = "bad flz_len"; return -1; }
    int has_rle = (mode == 2 || mode == 3 || mode == 6 || mode == 7);
    int has_d2 = (mode == 4 || mode == 5 || mode == 6 || mode == 7);
    if (mode > 7 || (prof != 0 && prof != 1)) { g_err = "bad mode"; return -1; }
    if (has_rle && enclen < 7 + flz_len) { g_err = "missing ESC"; return -1; }
    if (outlen == 0) return 0;

    size_t cap = has_rle ? 2 * outlen + 64 : outlen;
    uint8_t *P = (uint8_t *)malloc(cap ? cap : 1);
    if (!P) { g_err = "malloc"; return -1; }
    size_t pn = FLZ_decompress(enc + 6, flz_len, P, cap);
    if (pn == 0 || pn > cap) { g_err = FLZ_error(); free(P); return -1; }

    if (!has_d2 && !has_rle) {
        if (pn != outlen) { g_err = "length mismatch"; free(P); return -1; }
        memcpy(out, P, outlen);
        free(P); return 0;
    }

    uint8_t *tmp = (uint8_t *)malloc(outlen ? outlen : 1);
    if (!tmp) { g_err = "malloc"; free(P); return -1; }
    if (has_rle) {
        unsigned E = enc[6 + flz_len];
        if (rle_inverse(P, pn, tmp, outlen, E)) { free(tmp); free(P); return -1; }
    } else {
        if (pn != outlen) { g_err = "length mismatch"; free(tmp); free(P); return -1; }
        memcpy(tmp, P, outlen);
    }
    if (has_d2) d2_inverse(tmp, outlen, out);
    else memcpy(out, tmp, outlen);
    free(tmp); free(P);
    return 0;
}
