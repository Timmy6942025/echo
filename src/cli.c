#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE
#include "echo.h"
#include "proto.h"
#include "session.h"
#include "numeric.h"
#include "fb.h"
#include "fastlz.h"
#include "turbo.h"
#include "zfast.h"
#include "zfca.h"
#include "zf5.h"
#include "zf6.h"
#include "zf7.h"
#include "cmfast.h"
#include "cmfast2.h"
#include "pturbo.h"
#include "plz.h"
#include "pecho.h"
#include "ranku.h"
#include "bcj.h"
#include "ppm_lite.h"
#include "elza.h"
#include "prism.h"
#include "aurora2.h"
#include "aurora3.h"
#include "aurora6.h"
#include "lzma2.h"
#include "fppm.h"

/* Text-tuned predictor (separate compiled model). */
extern uint8_t *txt_encode_buf(const uint8_t *, size_t, size_t *);
extern uint8_t *txt_encode_buf_limit(const uint8_t *, size_t, size_t *, size_t);
extern uint8_t *txt_decode_buf(const uint8_t *, size_t, size_t *, size_t);
extern uint8_t *txt_encode_buf_long(const uint8_t *, size_t, size_t *, size_t);
extern uint8_t *txt_decode_buf_long(const uint8_t *, size_t, size_t *, size_t);
extern uint8_t *nn_encode_buf(const uint8_t *, size_t, size_t *);
extern uint8_t *nn_decode_buf(const uint8_t *, size_t, size_t *, size_t);
extern EchoEncCont *txt_cont_begin(const uint8_t *, size_t, size_t, size_t *);
extern uint8_t *txt_cont_finish(EchoEncCont *, const uint8_t *, size_t, size_t *, size_t);
extern void txt_cont_abandon(EchoEncCont *);
/* Small-input tuned predictor (separate compiled model, auto trial <=4 KiB). */
extern uint8_t *sm_encode_buf(const uint8_t *, size_t, size_t *);
extern uint8_t *sm_encode_buf_limit(const uint8_t *, size_t, size_t *, size_t);
extern uint8_t *sm_decode_buf(const uint8_t *, size_t, size_t *, size_t);
extern size_t AD_compress(const uint8_t *, size_t, uint8_t *, size_t, const FLZParams *);
extern size_t AD_decompress(const uint8_t *, size_t, uint8_t *, size_t);
extern size_t AD_compressBound(size_t);
extern void AD_defaults(FLZParams *);

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <time.h>
#include <fcntl.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <stdint.h>

static void bcj_warm(int filter) {
    uint8_t buf[4096];
    uint32_t s = 0x12345678u;
    for (int i = 0; i < (int)sizeof(buf); i++) {
        s = s * 1664525u + 1013904223u;
        buf[i] = (i % 17 == 0) ? 0xEF : (uint8_t)(s >> 24);
    }
    bcj_decode(filter, buf, sizeof(buf));
}

static uint8_t *read_file(const char *path, size_t *len) {
    int fd = open(path, O_RDONLY);
    if (fd < 0) { perror("open"); exit(1); }
    struct stat st;
    if (fstat(fd, &st) != 0) { perror("fstat"); exit(1); }
    size_t n = (size_t)st.st_size;
    uint8_t *buf = malloc(n ? n : 1);
    if (!buf) abort();
    size_t done = 0;
    while (done < n) {
        ssize_t r = read(fd, buf + done, n - done);
        if (r <= 0) { perror("read"); exit(1); }
        done += (size_t)r;
    }
    close(fd);
    *len = n;
    return buf;
}

static void write_file(const char *path, const uint8_t *buf, size_t len) {
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0) { perror("open"); exit(1); }
    size_t done = 0;
    while (done < len) {
        ssize_t r = write(fd, buf + done, len - done);
        if (r <= 0) { perror("write"); exit(1); }
        done += (size_t)r;
    }
    close(fd);
}

/* Fixed-point log2 (Q12) for entropy sampling.  Keeping this in integers
 * removes the only libm import and makes the auto-profile decision
 * bit-identical on every platform. */
static const uint16_t log2_q12[128] = {
       0,   46,   92,  137,  182,  226,  271,  315,
     358,  402,  445,  487,  530,  572,  613,  655,
     696,  737,  778,  818,  858,  898,  937,  977,
    1016, 1054, 1093, 1131, 1169, 1207, 1244, 1282,
    1319, 1355, 1392, 1428, 1465, 1500, 1536, 1572,
    1607, 1642, 1677, 1712, 1746, 1780, 1814, 1848,
    1882, 1915, 1949, 1982, 2015, 2047, 2080, 2112,
    2145, 2177, 2208, 2240, 2272, 2303, 2334, 2365,
    2396, 2427, 2457, 2488, 2518, 2548, 2578, 2608,
    2637, 2667, 2696, 2725, 2754, 2783, 2812, 2841,
    2869, 2897, 2926, 2954, 2982, 3009, 3037, 3065,
    3092, 3119, 3146, 3174, 3200, 3227, 3254, 3280,
    3307, 3333, 3359, 3386, 3412, 3437, 3463, 3489,
    3514, 3540, 3565, 3590, 3615, 3640, 3665, 3690,
    3715, 3739, 3764, 3788, 3812, 3836, 3861, 3885,
    3908, 3932, 3956, 3979, 4003, 4026, 4050, 4073,
};

static unsigned ilog2_q12(uint32_t x) {
    unsigned e = 31u - (unsigned)__builtin_clz(x);
    unsigned m = (unsigned)(((uint64_t)x << (31 - e)) >> 24);
    return (e << 12) + log2_q12[m - 128];
}

static size_t put_varint(uint8_t *p, uint64_t v) {
    size_t n = 0;
    while (v >= 0x80) { p[n++] = (uint8_t)(v | 0x80); v >>= 7; }
    p[n++] = (uint8_t)v;
    return n;
}

static int get_varint(const uint8_t *p, size_t len, uint64_t *v, size_t *used) {
    uint64_t x = 0;
    unsigned shift = 0;
    for (size_t i = 0; i < len && i < 10; i++) {
        uint8_t b = p[i];
        if (shift >= 64 || (shift == 63 && (b & 0x7E))) return -1;
        x |= (uint64_t)(b & 0x7F) << shift;
        if (!(b & 0x80)) { *v = x; *used = i + 1; return 0; }
        shift += 7;
    }
    return -1;
}

/* 16-bit little-endian delta transform.  The transformed stream is coded by
 * the normal MAX predictor; it captures smooth numeric signals whose deltas
 * are too large for the specialised numeric coder (e.g. noisy sine waves). */
static uint8_t *delta_transform(const uint8_t *in, size_t n) {
    uint8_t *out = malloc(n ? n : 1);
    uint16_t prev = 0;
    size_t i = 0;
    for (; i + 1 < n; i += 2) {
        uint16_t v = (uint16_t)(in[i] | ((uint16_t)in[i + 1] << 8));
        uint16_t d = (uint16_t)(v - prev);
        out[i] = (uint8_t)d;
        out[i + 1] = (uint8_t)(d >> 8);
        prev = v;
    }
    if (i < n) out[i] = in[i];
    return out;
}

static void delta_untransform(uint8_t *buf, size_t n) {
    uint16_t prev = 0;
    for (size_t i = 0; i + 1 < n; i += 2) {
        uint16_t d = (uint16_t)(buf[i] | ((uint16_t)buf[i + 1] << 8));
        uint16_t v = (uint16_t)(prev + d);
        buf[i] = (uint8_t)v;
        buf[i + 1] = (uint8_t)(v >> 8);
        prev = v;
    }
}

static uint8_t *delta_max_encode(const uint8_t *in, size_t inlen, size_t *outlen) {
    uint8_t *dbuf = delta_transform(in, inlen);
    EchoPredictor dp;
    echo_predictor_init(&dp);
    uint8_t *out = echo_encode(dbuf, inlen, outlen, &dp);
    echo_predictor_free(&dp);
    free(dbuf);
    return out;
}

/* Bounded variants for auto trials: encode with limit best-1 so a
 * completed result is exactly the strict-< admission set
 * (echo_encode_limit aborts iff output exceeds the limit, and
 * completions are byte-identical to the unbounded helpers). */
static uint8_t *delta_max_encode_limit(const uint8_t *in, size_t inlen,
                                       size_t *outlen, size_t best) {
    if (!best) { *outlen = 0; return NULL; }
    uint8_t *dbuf = delta_transform(in, inlen);
    EchoPredictor dp;
    echo_predictor_init(&dp);
    uint8_t *out = echo_encode_limit(dbuf, inlen, outlen, &dp, best - 1);
    echo_predictor_free(&dp);
    free(dbuf);
    return out;
}

/* Zigzag varint transform of 16-bit little-endian deltas.  Small deltas
 * cost one byte instead of two, which the MAX predictor compresses well on
 * +/-1..2 walks and staircases.  The transformed length is carried as a
 * varint prefix because it is not derivable from the original length. */
static uint8_t *varint_transform(const uint8_t *in, size_t n, size_t *outlen) {
    size_t pairs = n / 2;
    uint8_t *out = malloc(3 * pairs + (n & 1) + 1);
    size_t o = 0;
    uint16_t prev = 0;
    size_t i = 0;
    for (; i + 1 < n; i += 2) {
        uint16_t v = (uint16_t)(in[i] | ((uint16_t)in[i + 1] << 8));
        int32_t d = (int32_t)(int16_t)(uint16_t)(v - prev);
        uint32_t z = ((uint32_t)d << 1) ^ (uint32_t)(d >> 31);
        while (z >= 0x80) { out[o++] = (uint8_t)((z & 0x7F) | 0x80); z >>= 7; }
        out[o++] = (uint8_t)z;
        prev = v;
    }
    if (i < n) out[o++] = in[i];
    *outlen = o;
    return out;
}

static int varint_untransform(const uint8_t *buf, size_t blen, size_t orig,
                              uint8_t *out) {
    size_t pairs = orig / 2;
    size_t p = 0;
    uint16_t prev = 0;
    for (size_t k = 0; k < pairs; k++) {
        uint32_t z = 0;
        unsigned shift = 0;
        for (;;) {
            if (p >= blen || shift > 21) return -1;
            uint8_t b = buf[p++];
            z |= (uint32_t)(b & 0x7F) << shift;
            if (!(b & 0x80)) break;
            shift += 7;
        }
        int32_t d = (int32_t)(z >> 1) ^ -(int32_t)(z & 1);
        uint16_t v = (uint16_t)(prev + (uint16_t)d);
        out[2 * k] = (uint8_t)v;
        out[2 * k + 1] = (uint8_t)(v >> 8);
        prev = v;
    }
    if (orig & 1) {
        if (p >= blen) return -1;
        out[orig - 1] = buf[p];
    }
    return 0;
}

static uint8_t *varint_max_encode_limit(const uint8_t *in, size_t inlen,
                                        size_t *outlen, size_t best) {
    size_t vl = 0;
    uint8_t *vb = varint_transform(in, inlen, &vl);
    uint8_t vh[10];
    size_t vn = put_varint(vh, (uint64_t)vl);
    if (vn + 1 >= best) { free(vb); *outlen = 0; return NULL; }
    EchoPredictor vp;
    echo_predictor_init(&vp);
    size_t cl = 0;
    uint8_t *cb = echo_encode_limit(vb, vl, &cl, &vp, best - 1 - vn);
    echo_predictor_free(&vp);
    free(vb);
    if (!cb) { *outlen = 0; return NULL; }
    uint8_t *out = malloc(vn + cl);
    if (!out) abort();
    memcpy(out, vh, vn);
    memcpy(out + vn, cb, cl);
    free(cb);
    *outlen = vn + cl;
    return out;
}

static uint8_t *varint_max_encode(const uint8_t *in, size_t inlen, size_t *outlen) {
    size_t vl = 0;
    uint8_t *vb = varint_transform(in, inlen, &vl);
    EchoPredictor vp;
    echo_predictor_init(&vp);
    size_t cl = 0;
    uint8_t *cb = echo_encode(vb, vl, &cl, &vp);
    echo_predictor_free(&vp);
    free(vb);
    uint8_t vh[10];
    size_t vn = put_varint(vh, (uint64_t)vl);
    uint8_t *out = malloc(vn + cl);
    if (!out) abort();
    memcpy(out, vh, vn);
    memcpy(out + vn, cb, cl);
    free(cb);
    *outlen = vn + cl;
    return out;
}

/* ------------------------------------------------------------------ */
/* Fixed-width lane delta transform (profile 36, `fwdelta`).           */
/*                                                                     */
/* Fixed-width binary columns (timestamps, counters, telemetry         */
/* records) have a sample width w in {2,4,8} and L interleaved lanes.  */
/* Per-lane first- or second-order deltas are zigzag-varint coded in   */
/* lane-major order, optionally byte-plane transposed when every      */
/* varint has the same length k, then coded by the MAX or text-tuned  */
/* CM predictor.  Payload:                                            */
/*   u8 cfg0: bits 0-1 wcode (0=2,1=4,2=8), bits 2-5 L-1,             */
/*            bit 6 order-1 (0=first,1=second), bit 7 backend (0=MAX,1=TEXT) */
/*   u8 cfg1: transpose stride k (0 = none, 2..10 = byte-plane)        */
/*   varint transformed length                                         */
/*   coded transformed bytes                                           */
/* The transform is lossless for any input (trailing bytes < stride   */
/* are stored verbatim); auto admits it only when strictly smaller.    */
#define FWDELTA_MAX_LANES 16u
#define FWDELTA_MAX_STRIDE 64u
#define FWDELTA_MIN_IN 4096u
#define FWDELTA_SAMPLE 16384u
#define FWDELTA_PREFIX 65536u

static uint64_t fw_mask(unsigned w) {
    return w == 8 ? ~(uint64_t)0 : (((uint64_t)1 << (8 * w)) - 1);
}

static int64_t fw_sign(uint64_t x, unsigned w) {
    uint64_t m = fw_mask(w);
    x &= m;
    if (w == 8) return (int64_t)x;
    uint64_t sb = (uint64_t)1 << (8 * w - 1);
    return (x & sb) ? (int64_t)(x | ~m) : (int64_t)x;
}

static uint64_t fw_load(const uint8_t *p, unsigned w) {
    uint64_t v = 0;
    for (unsigned i = 0; i < w; i++) v |= (uint64_t)p[i] << (8 * i);
    return v;
}

static void fw_store(uint8_t *p, uint64_t v, unsigned w) {
    for (unsigned i = 0; i < w; i++) p[i] = (uint8_t)(v >> (8 * i));
}

static uint64_t fw_zigzag(int64_t d) {
    return ((uint64_t)d << 1) ^ (uint64_t)(d >> 63);
}

static int64_t fw_unzigzag(uint64_t z) {
    return (int64_t)(z >> 1) ^ -(int64_t)(z & 1);
}

static size_t fw_varint_len(uint64_t z) {
    size_t n = 1;
    while (z >= 0x80) { z >>= 7; n++; }
    return n;
}

static size_t fw_put_varint(uint8_t *p, uint64_t z) {
    size_t n = 0;
    while (z >= 0x80) { p[n++] = (uint8_t)((z & 0x7F) | 0x80); z >>= 7; }
    p[n++] = (uint8_t)z;
    return n;
}

/* Two-pass transform: pass 1 computes the varint length (and whether all
 * varints have the requested uniform length k), pass 2 writes lane-major
 * varints, byte-plane transposed when k >= 2 and uniform.  Returns NULL
 * when the transformed length would exceed cap. */
static uint8_t *fwdelta_transform(const uint8_t *in, size_t n, unsigned w,
                                  unsigned L, unsigned order, unsigned k,
                                  size_t cap, size_t *outlen, unsigned *k_out) {
    unsigned s = w * L;
    size_t nrec = n / s;
    size_t nfull = nrec * s;
    size_t rem = n - nfull;
    if (nrec == 0) {
        if (n > cap) return NULL;
        uint8_t *out = malloc(n ? n : 1);
        if (!out) return NULL;
        if (n) memcpy(out, in, n);
        *outlen = n;
        if (k_out) *k_out = 0;
        return out;
    }
    size_t nvalues = (nrec - 1) * L;
    uint64_t mask = fw_mask(w);
    uint64_t prev[FWDELTA_MAX_LANES], prevd[FWDELTA_MAX_LANES];
    size_t vlen = 0;
    unsigned uniform = (k >= 2 && nvalues) ? k : 0;
    for (unsigned lane = 0; lane < L; lane++) {
        prev[lane] = fw_load(in + lane * w, w);
        prevd[lane] = 0;
    }
    for (unsigned lane = 0; lane < L; lane++) {
        for (size_t r = 1; r < nrec; r++) {
            const uint8_t *p = in + r * s + lane * w;
            uint64_t v = fw_load(p, w);
            uint64_t d = (v - prev[lane]) & mask;
            prev[lane] = v;
            int64_t sd;
            if (order == 2) {
                uint64_t dd = (d - prevd[lane]) & mask;
                prevd[lane] = d;
                sd = fw_sign(dd, w);
            } else {
                sd = fw_sign(d, w);
            }
            size_t vl = fw_varint_len(fw_zigzag(sd));
            if (uniform && vl != uniform) uniform = 0;
            if (vl > cap || vlen > cap - vl) return NULL;
            vlen += vl;
        }
    }
    if (s > cap || vlen > cap - s || rem > cap - s - vlen) return NULL;
    size_t total = s + vlen + rem;
    uint8_t *out = malloc(total ? total : 1);
    if (!out) return NULL;
    memcpy(out, in, s);
    for (unsigned lane = 0; lane < L; lane++) {
        prev[lane] = fw_load(in + lane * w, w);
        prevd[lane] = 0;
    }
    size_t pos = 0, idx = 0;
    for (unsigned lane = 0; lane < L; lane++) {
        for (size_t r = 1; r < nrec; r++, idx++) {
            const uint8_t *p = in + r * s + lane * w;
            uint64_t v = fw_load(p, w);
            uint64_t d = (v - prev[lane]) & mask;
            prev[lane] = v;
            int64_t sd;
            if (order == 2) {
                uint64_t dd = (d - prevd[lane]) & mask;
                prevd[lane] = d;
                sd = fw_sign(dd, w);
            } else {
                sd = fw_sign(d, w);
            }
            uint8_t vb[10];
            size_t vl = fw_put_varint(vb, fw_zigzag(sd));
            if (uniform) {
                for (size_t j = 0; j < vl; j++)
                    out[s + j * nvalues + idx] = vb[j];
            } else {
                memcpy(out + s + pos, vb, vl);
                pos += vl;
            }
        }
    }
    if (rem) memcpy(out + s + vlen, in + nfull, rem);
    *outlen = total;
    if (k_out) *k_out = uniform;
    return out;
}

static int fwdelta_untransform(const uint8_t *buf, size_t blen, size_t orig,
                               unsigned w, unsigned L, unsigned order,
                               unsigned k, uint8_t *out) {
    unsigned s = w * L;
    size_t nrec = orig / s;
    size_t nfull = nrec * s;
    size_t rem = orig - nfull;
    if (nrec == 0) {
        if (blen != orig) return -1;
        if (orig) memcpy(out, buf, orig);
        return 0;
    }
    if (blen < s + rem) return -1;
    size_t nvalues = (nrec - 1) * L;
    size_t vlen = blen - s - rem;
    if (k >= 2) {
        if (k > 10) return -1;
        if ((uint64_t)nvalues * k != (uint64_t)vlen) return -1;
    }
    uint64_t mask = fw_mask(w);
    uint64_t prev[FWDELTA_MAX_LANES], prevd[FWDELTA_MAX_LANES];
    memcpy(out, buf, s);
    for (unsigned lane = 0; lane < L; lane++) {
        prev[lane] = fw_load(buf + lane * w, w);
        prevd[lane] = 0;
    }
    const uint8_t *vbuf = buf + s;
    size_t pos = 0, idx = 0;
    for (unsigned lane = 0; lane < L; lane++) {
        for (size_t r = 1; r < nrec; r++, idx++) {
            uint64_t z = 0;
            if (k >= 2) {
                unsigned shift = 0;
                for (unsigned j = 0; j < k; j++) {
                    uint8_t b = vbuf[(size_t)j * nvalues + idx];
                    if (j + 1 < k) {
                        if (!(b & 0x80)) return -1;
                        z |= (uint64_t)(b & 0x7F) << shift;
                        shift += 7;
                    } else {
                        if (b & 0x80) return -1;
                        if (shift == 63 && (b & 0x7E)) return -1;
                        z |= (uint64_t)b << shift;
                    }
                }
            } else {
                unsigned shift = 0;
                int done = 0;
                for (unsigned j = 0; j < 10; j++) {
                    if (pos >= vlen) return -1;
                    uint8_t b = vbuf[pos++];
                    if (shift >= 64 || (shift == 63 && (b & 0x7E))) return -1;
                    z |= (uint64_t)(b & 0x7F) << shift;
                    if (!(b & 0x80)) { done = 1; break; }
                    shift += 7;
                }
                if (!done) return -1;
            }
            if (w < 8 && z > mask) return -1;
            int64_t sd = fw_unzigzag(z);
            uint64_t d_bits;
            if (order == 2) {
                d_bits = (prevd[lane] + (uint64_t)sd) & mask;
                prevd[lane] = d_bits;
            } else {
                d_bits = (uint64_t)sd & mask;
            }
            uint64_t v = (prev[lane] + d_bits) & mask;
            prev[lane] = v;
            fw_store(out + r * s + lane * w, v, w);
        }
    }
    if (k < 2 && pos != vlen) return -1;
    if (rem) memcpy(out + nfull, buf + s + vlen, rem);
    return 0;
}

typedef struct {
    unsigned w, L;
    double score, avg1, avg2;
    unsigned k1, k2;
} FwCand;

/* Sample the input for fixed-width lanes whose per-lane deltas are mostly
 * no wider than the sample width (zigzag varint <= w bytes).  The smallest
 * passing record stride is the primitive record size; every width that
 * divides it (w in {2,4,8}, L = stride/w <= 16) is returned so the prefix
 * trial can pick the best lane decomposition. */
static int fwdelta_detect(const uint8_t *in, size_t inlen, FwCand *out, int maxout) {
    size_t samp = inlen < FWDELTA_SAMPLE ? inlen : FWDELTA_SAMPLE;
    for (unsigned s = 2; s <= FWDELTA_MAX_STRIDE; s += 2) {
        int n = 0;
        for (unsigned w = 2; w <= 8; w <<= 1) {
            if (s % w) continue;
            unsigned L = s / w;
            if (L < 1 || L > FWDELTA_MAX_LANES) continue;
            size_t nrec = samp / s;
            if (nrec < 8) continue;
            size_t nvalues = (nrec - 1) * L;
            uint64_t mask = fw_mask(w);
            uint64_t prev[FWDELTA_MAX_LANES], prevd[FWDELTA_MAX_LANES];
            for (unsigned lane = 0; lane < L; lane++) {
                prev[lane] = fw_load(in + lane * w, w);
                prevd[lane] = 0;
            }
            size_t small = 0, sum1 = 0, sum2 = 0;
            unsigned k1 = 0, k2 = 0;
            int u1 = 1, u2 = 1;
            uint32_t h1[128] = {0}, h2[128] = {0};
            for (unsigned lane = 0; lane < L; lane++) {
                for (size_t r = 1; r < nrec; r++) {
                    const uint8_t *p = in + r * s + lane * w;
                    uint64_t v = fw_load(p, w);
                    uint64_t d = (v - prev[lane]) & mask;
                    prev[lane] = v;
                    uint64_t z1 = fw_zigzag(fw_sign(d, w));
                    size_t vl1 = fw_varint_len(z1);
                    if (vl1 <= w) small++;
                    sum1 += vl1;
                    h1[z1 & 0x7F]++;
                    if (u1) { if (!k1) k1 = (unsigned)vl1; else if (k1 != vl1) u1 = 0; }
                    uint64_t dd = (d - prevd[lane]) & mask;
                    prevd[lane] = d;
                    uint64_t z2 = fw_zigzag(fw_sign(dd, w));
                    size_t vl2 = fw_varint_len(z2);
                    sum2 += vl2;
                    h2[z2 & 0x7F]++;
                    if (u2) { if (!k2) k2 = (unsigned)vl2; else if (k2 != vl2) u2 = 0; }
                }
            }
            double score = (double)small / (double)nvalues;
            if (score < 0.90) continue;
            if (n >= maxout) continue;
            FwCand c;
            c.w = w; c.L = L; c.score = score;
            c.avg1 = (double)sum1 / (double)nvalues;
            c.avg2 = (double)sum2 / (double)nvalues;
            c.k1 = 0; c.k2 = 0;
            unsigned ls = ilog2_q12((uint32_t)nvalues);
            if (u1 && k1 >= 2) {
                uint64_t hs = 0;
                for (int i = 0; i < 128; i++) if (h1[i])
                    hs += (uint64_t)h1[i] * (ls - ilog2_q12(h1[i]));
                if ((unsigned)(hs / nvalues) >= 4096) c.k1 = k1;
            }
            if (u2 && k2 >= 2) {
                uint64_t hs = 0;
                for (int i = 0; i < 128; i++) if (h2[i])
                    hs += (uint64_t)h2[i] * (ls - ilog2_q12(h2[i]));
                if ((unsigned)(hs / nvalues) >= 4096) c.k2 = k2;
            }
            out[n++] = c;
        }
        if (n) return n;
    }
    return 0;
}

static uint8_t *fwdelta_backend_encode(const uint8_t *t, size_t tlen,
                                       unsigned backend, size_t limit,
                                       size_t *clen) {
    if (backend == 0) {
        EchoPredictor p;
        echo_predictor_init(&p);
        echo_predictor_set_profile(&p, ECHO_PROFILE_MAX);
        uint8_t *c = echo_encode_limit(t, tlen, clen, &p, limit);
        echo_predictor_free(&p);
        return c;
    }
    return txt_encode_buf_limit(t, tlen, clen, limit);
}

static uint8_t *fwdelta_make_payload(unsigned w, unsigned L, unsigned order,
                                     unsigned k, const uint8_t *t, size_t tlen,
                                     size_t cur_len, size_t *outlen) {
    size_t vn = fw_varint_len((uint64_t)tlen);
    size_t hdr = 2 + vn;
    if (hdr + 1 >= cur_len) return NULL;
    size_t best_len = cur_len;
    uint8_t *best = NULL;
    for (unsigned be = 0; be < 2; be++) {
        size_t limit = best_len - 1 - hdr;
        size_t cl = 0;
        uint8_t *c = fwdelta_backend_encode(t, tlen, be, limit, &cl);
        if (!c) continue;
        if (hdr + cl >= best_len) { free(c); continue; }
        uint8_t *pay = malloc(hdr + cl);
        if (!pay) { free(c); return NULL; }
        unsigned wc = 0;
        while ((2u << wc) != w) wc++;
        pay[0] = (uint8_t)(wc | ((L - 1) << 2) | ((order - 1) << 6) | (be << 7));
        pay[1] = (uint8_t)k;
        uint8_t vh[10];
        size_t vn2 = fw_put_varint(vh, (uint64_t)tlen);
        memcpy(pay + 2, vh, vn2);
        memcpy(pay + 2 + vn2, c, cl);
        free(c);
        free(best);
        best = pay;
        best_len = hdr + cl;
    }
    if (!best) return NULL;
    *outlen = best_len;
    return best;
}

/* Try the fixed-width lane delta transform.  Returns a payload strictly
 * smaller than cur_len, or NULL.  Used by both the explicit profile and
 * the auto trial (strict-< admission). */
static uint8_t *fwdelta_encode_best(const uint8_t *in, size_t inlen,
                                    size_t cur_len, size_t *outlen) {
    if (inlen < 64 || cur_len < 8) return NULL;
    FwCand cand[4];
    int nc = fwdelta_detect(in, inlen, cand, 4);
    if (!nc) return NULL;
    size_t P = inlen < FWDELTA_PREFIX ? inlen : FWDELTA_PREFIX;
    size_t best_pref = (size_t)-1;
    unsigned bw = 0, bL = 0, border = 0, bk = 0;
    for (int ci = 0; ci < nc; ci++) {
        unsigned w = cand[ci].w, L = cand[ci].L;
        unsigned s = w * L;
        size_t Pc = (P / s) * s;
        if (Pc < (size_t)s * 4) continue;
        int try2 = (cand[ci].avg1 > 1.05 &&
                    cand[ci].avg2 * 5.0 < cand[ci].avg1 * 4.0);
        for (unsigned order = 1; order <= 2; order++) {
            if (order == 2 && !try2) continue;
            unsigned k = order == 1 ? cand[ci].k1 : cand[ci].k2;
            size_t tl = 0;
            unsigned kused = 0;
            size_t cap = 2 * Pc + 1024;
            uint8_t *t = fwdelta_transform(in, Pc, w, L, order, k, cap,
                                           &tl, &kused);
            if (!t) continue;
            size_t cl = 0;
            uint8_t *c = fwdelta_backend_encode(t, tl, 0, Pc, &cl);
            free(t);
            if (!c) continue;
            size_t total = 2 + fw_varint_len((uint64_t)tl) + cl;
            free(c);
            if (total < best_pref) {
                best_pref = total;
                bw = w; bL = L; border = order; bk = kused;
            }
        }
    }
    if (!bw) return NULL;
    size_t cap = inlen + inlen / 2 + 1024;
    size_t tl = 0;
    unsigned kused = 0;
    uint8_t *t = fwdelta_transform(in, inlen, bw, bL, border, bk, cap,
                                   &tl, &kused);
    if (!t) return NULL;
    uint8_t *pay = fwdelta_make_payload(bw, bL, border, kused, t, tl,
                                        cur_len, outlen);
    free(t);
    return pay;
}

static uint8_t *fwdelta_decode_payload(const uint8_t *pay, size_t plen,
                                       size_t orig, size_t *outlen) {
    if (plen < 3) return NULL;
    uint8_t cfg0 = pay[0], cfg1 = pay[1];
    unsigned wcode = cfg0 & 3;
    if (wcode > 2) return NULL;
    unsigned w = 2u << wcode;
    unsigned L = ((cfg0 >> 2) & 15) + 1;
    unsigned order = ((cfg0 >> 6) & 1) ? 2 : 1;
    unsigned backend = (cfg0 >> 7) & 1;
    unsigned k = cfg1;
    if (k == 1 || k > 10) return NULL;
    unsigned s = w * L;
    if (s > FWDELTA_MAX_STRIDE) return NULL;
    uint64_t tlen64 = 0;
    size_t vn = 0;
    if (get_varint(pay + 2, plen - 2, &tlen64, &vn) != 0) return NULL;
    size_t nrec = orig / s;
    size_t rem = orig - nrec * s;
    uint64_t max_tlen = 10ULL * (orig / w) + 2 * (uint64_t)s + 16;
    if (tlen64 > max_tlen) return NULL;
    size_t tlen = (size_t)tlen64;
    if (nrec == 0) {
        if (tlen != orig || k != 0) return NULL;
    } else {
        if (tlen < s + rem) return NULL;
        if (k >= 2) {
            size_t nvalues = (nrec - 1) * L;
            if ((uint64_t)nvalues * k != (uint64_t)(tlen - s - rem)) return NULL;
        }
    }
    const uint8_t *coded = pay + 2 + vn;
    size_t clen = plen - 2 - vn;
    uint8_t *t = NULL;
    if (tlen == 0) {
        t = malloc(1);
        if (!t) return NULL;
    } else if (backend == 0) {
        EchoPredictor p;
        echo_predictor_init(&p);
        echo_predictor_set_profile(&p, ECHO_PROFILE_MAX);
        size_t tl = 0;
        t = echo_decode(coded, clen, &tl, &p, tlen);
        echo_predictor_free(&p);
        if (!t || tl != tlen) { free(t); return NULL; }
    } else {
        size_t tl = 0;
        t = txt_decode_buf(coded, clen, &tl, tlen);
        if (!t || tl != tlen) { free(t); return NULL; }
    }
    uint8_t *out = malloc(orig ? orig : 1);
    if (!out) { free(t); return NULL; }
    if (fwdelta_untransform(t, tlen, orig, w, L, order, k, out) != 0) {
        free(t); free(out); return NULL;
    }
    free(t);
    *outlen = orig;
    return out;
}

/* 8-byte big-endian header: bits 59-63 = profile, bits 57-58 = lanes,
 * bits 0-56 = original length.  The profile field grew from 4 to 5 bits
 * when the turbo profile (16) was added; streams are not compatible with
 * the old 4-bit layout. */
static void put_u64be(uint8_t *p, uint64_t v) {
    for (int i = 0; i < 8; i++) p[7 - i] = (uint8_t)(v >> (i * 8));
}
static uint64_t get_u64be(const uint8_t *p) {
    uint64_t v = 0;
    for (int i = 0; i < 8; i++) v = (v << 8) | p[i];
    return v;
}

/* Encode the `local` profile and keep the smaller of the block-order-0 and
 * alphabet-rank representations.  The first payload byte is the subtype. */
static uint8_t *local_encode_best(const uint8_t *in, size_t inlen, size_t *outlen)
{
    size_t al = 0, bl = 0;
    uint8_t *a = malloc(inlen + (inlen >> 3) + 1024);
    if (a) {
        a[0] = 0;
        if (fb_encode_local(in, inlen, a + 1, &al) != 0) { free(a); a = NULL; }
        else al += 1;
    }
    uint8_t *b = malloc(2 * inlen + 1024);
    if (b) {
        b[0] = 1;
        if (ranku_encode(in, inlen, b + 1, &bl) != 0) { free(b); b = NULL; }
        else bl += 1;
    }
    uint8_t *best;
    size_t bestlen;
    if (a && (!b || al <= bl)) { best = a; bestlen = al; free(b); }
    else if (b) { best = b; bestlen = bl; free(a); }
    else { free(a); *outlen = 0; return NULL; }
    *outlen = bestlen;
    return best;
}

/* PPM-lite prose candidate (lab): hashed order-6 PPM, 2^20 context
 * entries (16 MB) + 8 MB symbol pool, zero model bytes on the wire.
 * Bounded by `limit`: returns NULL unless the payload is strictly
 * smaller, so the caller's current best can never regress. */
/* Construct the PPM for a profile.  ppmv2 scales with the declared
 * original size (which the decoder reads from the frame header, so both
 * sides agree): the shipped geometry below 16 MiB (same memory as ppm),
 * a larger table and pool above it, and the long-profile geometry above
 * 128 MiB, where the pool is what limits the model. */
#define PPM_V2_BIG  ((size_t)16 << 20)
#define PPM_V2_HUGE ((size_t)128 << 20)
static Ppm *ppm_profile_new(unsigned profile, size_t orig) {
    if (profile == ECHO_PROFILE_PPM)
        return ppm_new(PPM_LITE_ORDER, PPM_LITE_HASHBITS,
                       (size_t)PPM_LITE_POOL_MB << 20, 0);
    int big = orig >= PPM_V2_BIG;
    int huge = orig >= PPM_V2_HUGE;
    int hb = huge ? PPM_V2_HUGE_HASHBITS : (big ? PPM_V2_HASHBITS : PPM_LITE_HASHBITS);
    int pool = huge ? PPM_V2_HUGE_MB : (big ? PPM_V2_POOL_MB : PPM_LITE_POOL_MB);
    int order = huge ? PPM_V2_ORDER_HUGE : (big ? PPM_V2_ORDER_BIG : PPM_LITE_ORDER);
    Ppm *p = ppm_new(order, hb, (size_t)pool << 20, 0);
    if (p) ppm_set_model(p, 1, PPM_V2_MAXTOT, 1);
    return p;
}

static uint8_t *ppm_auto_try(const uint8_t *in, size_t inlen, size_t limit,
                            size_t *outlen) {
    if (limit == 0 || inlen == 0) return NULL;
    Ppm *p = ppm_profile_new(ECHO_PROFILE_PPMV2, inlen);
    if (!p) return NULL;
    size_t l = 0;
    uint8_t *out = ppm_encode_limit(p, in, inlen, limit, &l);
    ppm_free(p);
    if (!out || l >= limit) { free(out); return NULL; }
    *outlen = l;
    return out;
}

/* ------------------------------------------------------------------ */
/* Stride-transpose codec (profile 26, `stride`).                      */
/*                                                                     */
/* Structured data (bitmap images, fixed-record streams) often has a   */
/* strong period: the byte s positions back predicts the current one.  */
/* Transposing to column-major order groups each record field together */
/* so the byte-context models see the same field of neighbouring       */
/* records as adjacent bytes.  The stride travels in the payload (the  */
/* decoder never sees the original), and auto keeps the result only    */
/* when it is strictly smaller, so every other file stays byte-identical. */
#define STRIDE_MAX 2048u    /* shipped 1-D detector bound */
#define STRIDE_MAX2 4096u   /* 2-D tile detector bound */
#define STRIDE_MIN_IN 65536u

/* Equality profile of a mid-file window: e[s] = P(byte i == byte i-s).
 * The window starts away from the file head because the leading bytes of
 * sparse records are often all zero, which makes every lag look equal. */
static unsigned stride_profile(const uint8_t *in, size_t n, double *e) {
    size_t samp = n < 65536 ? n : 65536;
    const uint8_t *w = in + (n > samp ? (n / 4 < n - samp ? n / 4 : n - samp) : 0);
    unsigned maxs = (unsigned)(samp / 4);
    if (maxs > STRIDE_MAX2) maxs = STRIDE_MAX2;
    if (maxs < 4 || samp < 1024) return 0;
    for (unsigned s = 1; s <= maxs + 1; s++) {
        size_t eq = 0;
        for (size_t i = s; i < samp; i++) eq += (w[i] == w[i - s]);
        e[s] = (double)eq / (double)(samp - s);
    }
    return maxs;
}

/* Shipped detector: strongest local peak with >= 50% equality and a 5
 * percentage-point margin over its neighbours.  Unchanged behaviour. */
static unsigned stride_detect_e(const double *e, unsigned maxs) {
    if (maxs > STRIDE_MAX) maxs = STRIDE_MAX;
    double best = 0.0;
    unsigned best_s = 0;
    for (unsigned s = 2; s <= maxs; s++) {
        double nb = e[s - 1] > e[s + 1] ? e[s - 1] : e[s + 1];
        if (e[s] >= 0.5 && e[s] - nb >= 0.05 && e[s] > best) { best = e[s]; best_s = s; }
    }
    return best_s;
}

/* 2-D detector: for an element width w, the strongest row-stride peak
 * (multiple of w, at least four elements per row) with >= 30% equality
 * and a 1 point margin.  Deliberately looser than the 1-D detector: the
 * prefix trial downstream rejects false positives, and the point is to
 * find row strides (e.g. 3800-byte image rows) the 1-D bound misses. */
static unsigned stride_detect_tile(const double *e, unsigned maxs, unsigned w) {
    double best = 0.0;
    unsigned best_s = 0;
    for (unsigned s = 4 * w; s <= maxs; s += w) {
        double nb = e[s - 1] > e[s + 1] ? e[s - 1] : e[s + 1];
        if (e[s] >= 0.30 && e[s] - nb >= 0.01 && e[s] > best) { best = e[s]; best_s = s; }
    }
    return best_s;
}

/* 2-D tile transpose: s is the row stride in bytes and w the element
 * (pixel/sample) width.  Order: element e, row r, byte lane b -- the w
 * bytes of one element stay adjacent while rows run on, so the context
 * sees the same field of neighbouring rows.  w == 1 is exactly the
 * shipped column-major transpose; (s == w) is the 1-D transpose at the
 * element width. */
static void stride_tile_transpose(const uint8_t *in, size_t n, unsigned s,
                                  unsigned w, uint8_t *out) {
    unsigned cols = s / w;
    size_t o = 0;
    for (unsigned e = 0; e < cols; e++)
        for (size_t r = 0; r * s < n; r++)
            for (unsigned b = 0; b < w; b++) {
                size_t i = r * s + e * w + b;
                if (i < n) out[o++] = in[i];
            }
}

static void stride_tile_untranspose(const uint8_t *in, size_t n, unsigned s,
                                    unsigned w, uint8_t *out) {
    unsigned cols = s / w;
    size_t o = 0;
    for (unsigned e = 0; e < cols; e++)
        for (size_t r = 0; r * s < n; r++)
            for (unsigned b = 0; b < w; b++) {
                size_t i = r * s + e * w + b;
                if (i < n) out[i] = in[o++];
            }
}

/* Encode `in` tile-transposed at stride s / element width w with the MAX
 * predictor, bounded by `bound` coded bytes.  Returns varint((log2(w) <<
 * 13) | s) + CM payload, or NULL. */
static uint8_t *stride_encode_at(const uint8_t *in, size_t inlen, unsigned s,
                                unsigned w, size_t *plen, size_t bound) {
    uint8_t *t = malloc(inlen ? inlen : 1);
    if (!t) return NULL;
    stride_tile_transpose(in, inlen, s, w, t);
    EchoPredictor sp;
    echo_predictor_init(&sp);
    size_t cl = 0;
    uint8_t *c = echo_encode_limit(t, inlen, &cl, &sp, bound);
    echo_predictor_free(&sp);
    free(t);
    if (!c) return NULL;
    unsigned wc = 0;
    while ((1u << wc) != w) wc++;
    uint8_t vh[10];
    /* w == 1 keeps the shipped varint(stride) payload byte-for-byte; the
     * element width rides in the high bits only when it is > 1. */
    size_t vn = put_varint(vh, ((size_t)wc << 13) | s);
    uint8_t *pay = malloc(vn + cl);
    if (!pay) { free(c); return NULL; }
    memcpy(pay, vh, vn);
    memcpy(pay + vn, c, cl);
    free(c);
    *plen = vn + cl;
    return pay;
}

/* Auto trial.  The shipped 1-D trial is kept exactly: 64 KiB prefix test,
 * then a full trial bounded by the current best.  The 2-D extension adds
 * tile candidates (row stride s, element width w in {2,4,8}, plus the
 * 1-D transpose at the element width); every candidate must clear the
 * same 2% prefix gate and is full-tested only bounded by the best
 * encoding so far, so the trial can only replace with something smaller. */
#define STRIDE_TILE_FULL_MAX 1

typedef struct { unsigned s, w; size_t plen; } StrideCand;

static uint8_t *stride_auto_try(const uint8_t *in, size_t inlen,
                               size_t cur_len, size_t *plen) {
    if (inlen < STRIDE_MIN_IN) return NULL;
    static double e[STRIDE_MAX2 + 2];
    unsigned maxs = stride_profile(in, inlen, e);
    if (!maxs) return NULL;
    unsigned s1 = stride_detect_e(e, maxs);
    size_t pn = inlen < 65536 ? inlen : 65536;
    StrideCand cand[7];
    unsigned nc = 0;
    if (s1) { cand[nc].s = s1; cand[nc].w = 1; cand[nc].plen = 0; nc++; }
    for (unsigned w = 2; w <= 8; w <<= 1) {
        unsigned s = stride_detect_tile(e, maxs, w);
        if (!s) continue;
        if (s != w) { cand[nc].s = s; cand[nc].w = w; cand[nc].plen = 0; nc++; }
        /* 1-D transpose at the element width (a tile row of one element
         * is the identity, so this is the order-D variant). */
        cand[nc].s = w; cand[nc].w = 1; cand[nc].plen = 0; nc++;
    }
    /* No candidate from the detector: the probe below could not lead to
     * an encoding anyway, so skip it. */
    if (!nc) return NULL;
    size_t al = 0;
    EchoPredictor ap;
    echo_predictor_init(&ap);
    uint8_t *a = echo_encode(in, pn, &al, &ap);
    echo_predictor_free(&ap);
    if (!a) return NULL;
    free(a);
    uint8_t *pt = malloc(pn);
    if (!pt) return NULL;
    unsigned nt = 0;
    size_t plim = al;   /* best prefix that passed the 2%% gate so far */
    for (unsigned i = 0; i < nc; i++) {
        stride_tile_transpose(in, pn, cand[i].s, cand[i].w, pt);
        EchoPredictor bp;
        echo_predictor_init(&bp);
        size_t bl = 0;
        uint8_t *b = echo_encode_limit(pt, pn, &bl, &bp, plim);
        echo_predictor_free(&bp);
        if (!b) continue;
        free(b);
        if (bl * 50 >= al * 49) continue;   /* need >= 2% on the prefix */
        cand[i].plen = bl;
        nt++;
        if (bl < plim) plim = bl;
    }
    free(pt);
    uint8_t *best = NULL;
    size_t best_len = cur_len;
    /* The shipped trial runs first, unbounded by tile results, so the
     * tiles can only ever improve on what the shipped profile gets. */
    if (nc && cand[0].plen) {
        size_t l = 0;
        uint8_t *p = stride_encode_at(in, inlen, cand[0].s, cand[0].w, &l, cur_len);
        if (p && l < best_len) { best = p; best_len = l; }
        else free(p);
        cand[0].plen = 0;
    }
    /* Tile candidates in prefix order, at most STRIDE_TILE_FULL_MAX full
     * trials, each bounded by the best encoding so far. */
    for (unsigned pass = 0; pass < STRIDE_TILE_FULL_MAX && nt; pass++) {
        unsigned bi = nc;
        for (unsigned i = 1; i < nc; i++) {
            if (!cand[i].plen) continue;
            if (bi == nc || cand[i].plen < cand[bi].plen) bi = i;
        }
        if (bi == nc) break;
        size_t l = 0;
        uint8_t *p = stride_encode_at(in, inlen, cand[bi].s, cand[bi].w, &l, best_len);
        if (p && l < best_len) { free(best); best = p; best_len = l; }
        else free(p);
        cand[bi].plen = 0;   /* done */
    }
    if (!best) return NULL;
    *plen = best_len;
    return best;
}

/* ------------------------------------------------------------------ */
/* Block container: per-block codec switching (opt-in profile 22).     */
/*                                                                     */
/* Payload after the CLI header:                                       */
/*   u8  version (1)                                                   */
/*   u32 block_size                                                    */
/*   u32 nblocks                                                       */
/*   nblocks x { u8 codec, u32 enc_len }                                */
/*   block payloads in order                                           */
/* codec: 0 = raw, 1 = zfast (ZF1), 2 = CM predictor (MAX profile).     */
/* The CM predictor is shared across a run of CM blocks (the range      */
/* coder still restarts per block, so blocks stay independently         */
/* decodable); after a skipped block it is reset on both sides.  The    */
/* encoder picks codecs in an analysis pass over the all-CM path, then  */
/* emits them, so no trial ever runs on the predictor that produces     */
/* the stream.                                                         */
#define BLK_CODEC_RAW   0
#define BLK_CODEC_ZFAST 1
#define BLK_CODEC_CM    2
#define BLK_CODEC_ELZA  3
#define BLK_CODEC_ELZA64 4
#define BLK_CODEC_AURORA 5
#define BLK_CODEC_ZF5   6
#define BLK_CODEC_ZF6   7
#define BLK_CODEC_AURORA3 8
#define BLK_CODEC_FPPM  9
#define BLK_CODEC_ZF7   10
#define BLK_CODEC_AURORA6 11
#define BLK_CODEC_LZMA2 12
#define BLK_VERSION     1

static void blk_put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static uint32_t blk_get32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

typedef struct { uint8_t codec; uint32_t enc_len; } BlkEnt;

/* Encode one block with the CM predictor.  In independent mode (v2) every
 * block gets a fresh predictor so blocks decode in any order / in parallel;
 * legacy mode (v1) carries the predictor across a run of CM blocks. */
static uint8_t *blk_cm_encode(const uint8_t *in, size_t n, size_t *outlen,
                             EchoPredictor *shared, int indep) {
    if (!indep) return echo_encode(in, n, outlen, shared);
    EchoPredictor p;
    echo_predictor_init(&p);
    echo_predictor_set_profile(&p, ECHO_PROFILE_MAX);
    uint8_t *r = echo_encode(in, n, outlen, &p);
    echo_predictor_free(&p);
    return r;
}

typedef struct {
    const uint8_t *in;
    size_t inlen;
    uint32_t bsize, nblk;
    BlkEnt *ent;
    uint8_t **pay;
    size_t next;
    int fast;
    int e64;
} ElzJob;

/* Fast-encode elza build (same stream format; see Makefile elza_fast.o). */
size_t elzaf_compress_bound(size_t n);
size_t elzaf_encode(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
extern unsigned elzaf_dp_iters;

static void *elz_enc_worker(void *arg) {
    ElzJob *j = (ElzJob *)arg;
    for (;;) {
        size_t b = __atomic_fetch_add(&j->next, 1, __ATOMIC_RELAXED);
        if (b >= j->nblk) break;
        size_t off = b * (size_t)j->bsize;
        if (off > j->inlen) break;
        size_t n = j->inlen - off;
        if (n > j->bsize) n = j->bsize;
        size_t cap = j->fast ? elzaf_compress_bound(n)
                   : (j->e64 ? elza64_compress_bound(n) : elza_compress_bound(n));
        uint8_t *c = malloc(cap ? cap : 1);
        if (!c) abort();
        size_t cl = j->fast ? elzaf_encode(j->in + off, n, c, cap)
                  : (j->e64 ? elza64_encode(j->in + off, n, c, cap)
                            : elza_encode(j->in + off, n, c, cap));
        if (!cl || cl > n) {
            free(c);
            c = malloc(n ? n : 1);
            if (!c) abort();
            if (n) memcpy(c, j->in + off, n);
            cl = n;
            j->ent[b].codec = BLK_CODEC_RAW;
        } else {
            j->ent[b].codec = j->e64 ? BLK_CODEC_ELZA64 : BLK_CODEC_ELZA;
        }
        j->ent[b].enc_len = (uint32_t)cl;
        j->pay[b] = c;
    }
    return NULL;
}

typedef struct {
    const uint8_t *in;
    size_t inlen;
    uint32_t bsize, nblk;
    BlkEnt *ent;
    uint8_t **pay;
    size_t next;
} Lz2Job;

static void *lz2_enc_worker(void *arg) {
    Lz2Job *j = (Lz2Job *)arg;
    for (;;) {
        size_t b = __atomic_fetch_add(&j->next, 1, __ATOMIC_RELAXED);
        if (b >= j->nblk) break;
        size_t off = b * (size_t)j->bsize;
        if (off > j->inlen) break;
        size_t n = j->inlen - off;
        if (n > j->bsize) n = j->bsize;
        size_t cap = lzma2_compress_bound(n);
        uint8_t *c = malloc(cap ? cap : 1);
        if (!c) abort();
        size_t cl = lzma2_encode(j->in + off, n, c, cap);
        if (!cl || cl > n) {
            free(c);
            c = malloc(n ? n : 1);
            if (!c) abort();
            if (n) memcpy(c, j->in + off, n);
            cl = n;
            j->ent[b].codec = BLK_CODEC_RAW;
        } else {
            j->ent[b].codec = BLK_CODEC_LZMA2;
        }
        j->ent[b].enc_len = (uint32_t)cl;
        j->pay[b] = c;
    }
    return NULL;
}

static uint8_t *block_encode(const uint8_t *in, size_t inlen, size_t *outlen,
                             unsigned bsize, unsigned gain, int indep, int force_elza,
                             size_t limit) {
    if (bsize < 4096) bsize = 4096;
    if (gain > 100) gain = 100;
    size_t nblk = inlen ? (inlen + bsize - 1) / bsize : 0;
    BlkEnt *ent = calloc(nblk ? nblk : 1, sizeof(*ent));
    uint8_t **pay = calloc(nblk ? nblk : 1, sizeof(*pay));
    if (!ent || !pay) abort();
    int stats = getenv("ECHO_BLK_STATS") != NULL;
    size_t total = 0;

    if (force_elza == 11) {
        /* LZMA2 blocks: self-contained per block (v2 container), raw
         * fallback when the coded block is not smaller than the input. */
        int t = 1;
        long ncpu = sysconf(_SC_NPROCESSORS_ONLN);
        if (ncpu > 0) t = (int)ncpu;
        if (t > 4) t = 4;
        size_t cap_blocks = (32u << 20) / bsize;
        if (cap_blocks < 1) cap_blocks = 1;
        if ((size_t)t > cap_blocks) t = (int)cap_blocks;
        if (bsize >= (8u << 20) && t > 2) t = 2;
        if ((size_t)t > nblk) t = (int)(nblk ? nblk : 1);
        Lz2Job job = { in, inlen, bsize, (uint32_t)nblk, ent, pay, 0 };
        if (t > 1) {
            pthread_t th[4];
            int nt = 0;
            for (int i = 0; i < t; i++)
                if (pthread_create(&th[i], NULL, lz2_enc_worker, &job) == 0) nt++;
            for (int i = 0; i < nt; i++) pthread_join(th[i], NULL);
        } else {
            lz2_enc_worker(&job);
        }
        for (size_t b = 0; b < nblk; b++) {
            total += ent[b].enc_len;
            if (stats)
                fprintf(stderr, "blk %zu lzma2=%zu pick=%u\n",
                        b, ent[b].enc_len, ent[b].codec);
        }
        indep = 1;
        goto assemble;
    }

    if (force_elza == 4) {
        /* Aurora blocks: self-contained per block (v2 container).  Encode
         * sequentially: each 8 MB block's DP state is ~300 MB.  With a
         * limit (auto trial), abort as soon as the output cannot beat it. */
        size_t off = 0;
        for (size_t b = 0; b < nblk; b++) {
            size_t n = inlen - off;
            if (n > bsize) n = bsize;
            size_t cap = aurora2_compress_bound(n);
            uint8_t *c = malloc(cap ? cap : 1);
            if (!c) abort();
            size_t blim = 0;
            if (limit) {
                if (total + 8 >= limit) { free(c); goto aurora_abort; }
                blim = limit - total - 8;
            }
            size_t cl = aurora2_compress_limit(in + off, n, c, cap, blim);
            if (limit && (cl == 0 || cl > blim)) { free(c); goto aurora_abort; }
            if (!cl || cl > n) {
                free(c);
                c = malloc(n ? n : 1);
                if (!c) abort();
                if (n) memcpy(c, in + off, n);
                cl = n;
                ent[b].codec = BLK_CODEC_RAW;
            } else {
                ent[b].codec = BLK_CODEC_AURORA;
            }
            ent[b].enc_len = (uint32_t)cl;
            pay[b] = c;
            total += cl;
            if (stats)
                fprintf(stderr, "blk %zu aurora=%zu pick=%u\n", b, cl, ent[b].codec);
            off += n;
        }
        indep = 1;
        goto assemble;
    aurora_abort:
        for (size_t b = 0; b < nblk; b++) free(pay[b]);
        free(pay); free(ent);
        return NULL;
    }

    if (force_elza == 5) {
        /* ZF5 blocks: self-contained per block (v2 container), raw fallback
         * when the coded block is not smaller than the input. */
        size_t off = 0;
        for (size_t b = 0; b < nblk; b++) {
            size_t n = inlen - off;
            if (n > bsize) n = bsize;
            size_t cap = ZF5_compressBound(n);
            uint8_t *c = malloc(cap ? cap : 1);
            if (!c) abort();
            size_t cl = ZF5_compress(in + off, n, c, cap);
            if (!cl || cl > n) {
                free(c);
                c = malloc(n ? n : 1);
                if (!c) abort();
                if (n) memcpy(c, in + off, n);
                cl = n;
                ent[b].codec = BLK_CODEC_RAW;
            } else {
                ent[b].codec = BLK_CODEC_ZF5;
            }
            ent[b].enc_len = (uint32_t)cl;
            pay[b] = c;
            total += cl;
            if (stats)
                fprintf(stderr, "blk %zu zf5=%zu pick=%u\n", b, cl, ent[b].codec);
            off += n;
        }
        indep = 1;
        goto assemble;
    }

    if (force_elza == 10) {
        /* ZF7 blocks: self-contained per block (v2 container), raw fallback
         * when the coded block is not smaller than the input. */
        size_t off = 0;
        for (size_t b = 0; b < nblk; b++) {
            size_t n = inlen - off;
            if (n > bsize) n = bsize;
            size_t cap = ZF7_compressBound(n);
            uint8_t *c = malloc(cap ? cap : 1);
            if (!c) abort();
            size_t cl = ZF7_compress(in + off, n, c, cap);
            if (!cl || cl > n) {
                free(c);
                c = malloc(n ? n : 1);
                if (!c) abort();
                if (n) memcpy(c, in + off, n);
                cl = n;
                ent[b].codec = BLK_CODEC_RAW;
            } else {
                ent[b].codec = BLK_CODEC_ZF7;
            }
            ent[b].enc_len = (uint32_t)cl;
            pay[b] = c;
            total += cl;
            if (stats)
                fprintf(stderr, "blk %zu zf7=%zu pick=%u\n", b, cl, ent[b].codec);
            off += n;
        }
        indep = 1;
        goto assemble;
    }

    if (force_elza == 6) {
        /* ZF6 blocks: self-contained per block (v2 container), raw fallback
         * when the coded block is not smaller than the input. */
        size_t off = 0;
        for (size_t b = 0; b < nblk; b++) {
            size_t n = inlen - off;
            if (n > bsize) n = bsize;
            size_t cap = ZF6_compressBound(n);
            uint8_t *c = malloc(cap ? cap : 1);
            if (!c) abort();
            size_t cl = ZF6_compress(in + off, n, c, cap);
            if (!cl || cl > n) {
                free(c);
                c = malloc(n ? n : 1);
                if (!c) abort();
                if (n) memcpy(c, in + off, n);
                cl = n;
                ent[b].codec = BLK_CODEC_RAW;
            } else {
                ent[b].codec = BLK_CODEC_ZF6;
            }
            ent[b].enc_len = (uint32_t)cl;
            pay[b] = c;
            total += cl;
            if (stats)
                fprintf(stderr, "blk %zu zf6=%zu pick=%u\n", b, cl, ent[b].codec);
            off += n;
        }
        indep = 1;
        goto assemble;
    }

    if (force_elza == 8) {
        /* Aurora6 blocks: self-contained per block (v2 container), raw
         * fallback when the coded block is not smaller than the input. */
        size_t off = 0;
        for (size_t b = 0; b < nblk; b++) {
            size_t n = inlen - off;
            if (n > bsize) n = bsize;
            size_t cap = aurora6_compressBound(n);
            uint8_t *c = malloc(cap ? cap : 1);
            if (!c) abort();
            size_t cl = aurora6_compress(in + off, n, c, cap);
            if (!cl || cl > n) {
                free(c);
                c = malloc(n ? n : 1);
                if (!c) abort();
                if (n) memcpy(c, in + off, n);
                cl = n;
                ent[b].codec = BLK_CODEC_RAW;
            } else {
                ent[b].codec = BLK_CODEC_AURORA6;
            }
            ent[b].enc_len = (uint32_t)cl;
            pay[b] = c;
            total += cl;
            if (stats)
                fprintf(stderr, "blk %zu aurora6=%zu pick=%u\n", b, cl, ent[b].codec);
            off += n;
        }
        indep = 1;
        goto assemble;
    }

    if (force_elza == 7) {
        /* Aurora3 blocks: self-contained per block (v2 container), raw
         * fallback when the coded block is not smaller than the input. */
        size_t off = 0;
        for (size_t b = 0; b < nblk; b++) {
            size_t n = inlen - off;
            if (n > bsize) n = bsize;
            size_t cap = aurora3_raw_bound(n);
            uint8_t *c = malloc(cap ? cap : 1);
            if (!c) abort();
            size_t cl = aurora3_raw_compress(in + off, n, c, cap);
            if (!cl || cl > n) {
                free(c);
                c = malloc(n ? n : 1);
                if (!c) abort();
                if (n) memcpy(c, in + off, n);
                cl = n;
                ent[b].codec = BLK_CODEC_RAW;
            } else {
                ent[b].codec = BLK_CODEC_AURORA3;
            }
            ent[b].enc_len = (uint32_t)cl;
            pay[b] = c;
            total += cl;
            if (stats)
                fprintf(stderr, "blk %zu aurora3=%zu pick=%u\n", b, cl, ent[b].codec);
            off += n;
        }
        indep = 1;
        goto assemble;
    }

    if (force_elza == 9) {
        /* FPPM blocks: self-contained per block (v2 container), raw
         * fallback when the coded block is not smaller than the input. */
        size_t off = 0;
        for (size_t b = 0; b < nblk; b++) {
            size_t n = inlen - off;
            if (n > bsize) n = bsize;
            size_t cap = FPPM_compressBound(n);
            uint8_t *c = cap ? malloc(cap) : NULL;
            if (!c) abort();
            size_t cl = FPPM_compress(in + off, n, c, cap);
            if (!cl || cl > n) {
                free(c);
                c = malloc(n ? n : 1);
                if (!c) abort();
                if (n) memcpy(c, in + off, n);
                cl = n;
                ent[b].codec = BLK_CODEC_RAW;
            } else {
                ent[b].codec = BLK_CODEC_FPPM;
            }
            ent[b].enc_len = (uint32_t)cl;
            pay[b] = c;
            total += cl;
            if (stats)
                fprintf(stderr, "blk %zu fppm=%zu pick=%u\n", b, cl, ent[b].codec);
            off += n;
        }
        indep = 1;
        goto assemble;
    }

    if (force_elza) {
        /* elza blocks: self-contained per block (v2 container), so both
         * encode and decode are fully parallel.  No analysis pass is
         * needed - every block is elza, falling back to raw only if the
         * coded block would not be smaller than the input.  Worker count
         * is capped so threads x block <= 8 MB of DP state (~256 MB). */
        int t = 1;
        long ncpu = sysconf(_SC_NPROCESSORS_ONLN);
        if (ncpu > 0) t = (int)ncpu;
        if (t > 4) t = 4;
        size_t cap_blocks = (8u << 20) / bsize;
        if (cap_blocks < 1) cap_blocks = 1;
        if ((size_t)t > cap_blocks) t = (int)cap_blocks;
        if ((size_t)t > nblk) t = (int)(nblk ? nblk : 1);
        ElzJob job = { in, inlen, bsize, (uint32_t)nblk, ent, pay, 0,
                       force_elza == 2, force_elza == 3 };
        if (t > 1) {
            pthread_t th[4];
            int nt = 0;
            for (int i = 0; i < t; i++)
                if (pthread_create(&th[i], NULL, elz_enc_worker, &job) == 0) nt++;
            for (int i = 0; i < nt; i++) pthread_join(th[i], NULL);
        } else {
            elz_enc_worker(&job);
        }
        for (size_t b = 0; b < nblk; b++) {
            total += ent[b].enc_len;
            if (stats)
                fprintf(stderr, "blk %zu elza=%zu pick=%u\n",
                        b, ent[b].enc_len, ent[b].codec);
        }
        indep = 1;   /* v2 container: blocks independently decodable */
        goto assemble;
    }

    /* Pass 1 (analysis): run the CM over the whole input exactly as if every
     * block were CM (the all-CM path) and compare each block against zfast.
     * These lengths choose the codecs; the analysis predictor is then
     * thrown away, so its state can never leak into the emitted stream.
     * Cost is one CM pass, which the encoder pays anyway. */
    {
        EchoPredictor a;
        echo_predictor_init(&a);
        echo_predictor_set_profile(&a, ECHO_PROFILE_MAX);
        size_t off = 0;
        for (size_t b = 0; b < nblk; b++) {
            size_t n = inlen - off;
            if (n > bsize) n = bsize;
            size_t zcap = ZF_compressBound(n);
            uint8_t *zc = malloc(zcap ? zcap : 1);
            if (!zc) abort();
            size_t zl = ZF_compress(in + off, n, zc, zcap);
            free(zc);
            size_t cl = 0;
            uint8_t *cc = blk_cm_encode(in + off, n, &cl, &a, indep);
            size_t base = n;
            if (zl && zl < base) base = zl;
            if (cl * 100 < base * (size_t)(100 - gain)) {
                ent[b].codec = BLK_CODEC_CM;
                /* Independent blocks: the analysis encode used exactly the
                 * predictor the emit pass would, so keep it instead of
                 * coding the block twice.  Output bytes are unchanged. */
                if (indep && cc) {
                    pay[b] = cc;
                    ent[b].enc_len = (uint32_t)cl;
                    cc = NULL;
                }
            }
            else if (zl && zl <= n)
                ent[b].codec = BLK_CODEC_ZFAST;
            else
                ent[b].codec = BLK_CODEC_RAW;
            if (stats)
                fprintf(stderr, "blk %zu raw=%zu zf=%zu cm=%zu pick=%u\n",
                        b, n, zl, cl, ent[b].codec);
            free(cc);
            off += n;
        }
        echo_predictor_free(&a);
    }

    /* Pass 2 (emit): code each block with its chosen codec.  The CM
     * predictor carries across a run of CM blocks; after a skipped block
     * it is reset (a push-through of the skipped bytes was measured to
     * cost ~4 s of decode to save ~38 KB, a bad decode-time trade). */
    {
        EchoPredictor p;
        echo_predictor_init(&p);
        echo_predictor_set_profile(&p, ECHO_PROFILE_MAX);
        size_t off = 0;
        for (size_t b = 0; b < nblk; b++) {
            size_t n = inlen - off;
            if (n > bsize) n = bsize;
            uint8_t *chosen = NULL;
            size_t chosen_len = 0;
            if (ent[b].codec == BLK_CODEC_CM) {
                if (indep && pay[b]) {
                    chosen = pay[b];
                    chosen_len = ent[b].enc_len;
                } else {
                    chosen = blk_cm_encode(in + off, n, &chosen_len, &p, indep);
                }
            } else if (ent[b].codec == BLK_CODEC_ZFAST) {
                size_t zcap = ZF_compressBound(n);
                chosen = malloc(zcap ? zcap : 1);
                if (!chosen) abort();
                chosen_len = ZF_compress(in + off, n, chosen, zcap);
                if (!chosen_len || chosen_len > n) { free(chosen); chosen = NULL; }
            }
            if (!chosen) {
                ent[b].codec = BLK_CODEC_RAW;
                chosen = malloc(n ? n : 1);
                if (!chosen) abort();
                if (n) memcpy(chosen, in + off, n);
                chosen_len = n;
            }
            ent[b].enc_len = (uint32_t)chosen_len;
            pay[b] = chosen;
            total += chosen_len;
            if (!indep && ent[b].codec != BLK_CODEC_CM)
                echo_predictor_reset(&p);
            off += n;
        }
        echo_predictor_free(&p);
    }
assemble:;
    /* The block profile's compact header marker (0xB0|lanes-1) collides with
     * the 8-byte header form, and at one exact total length also with the
     * compact raw marker - the decoder cannot disambiguate either.  Never
     * emit that length: re-code the last block (see below). */
    {
        uint8_t vh[10];
        size_t vn = put_varint(vh, (uint64_t)inlen);
        if (9 + 5 * nblk + total == 18 - (1 + vn + 1) && nblk) {
            /* The compact marker length collides with the raw marker at
             * this exact size.  Re-code the last block with zfast: the
             * block grid is unchanged, only the payload length moves. */
            size_t b = nblk - 1;
            size_t off = b * (size_t)bsize;
            size_t n = inlen - off;
            if (n > bsize) n = bsize;
            size_t zcap = ZF_compressBound(n);
            uint8_t *zc = malloc(zcap ? zcap : 1);
            if (!zc) abort();
            size_t zl = ZF_compress(in + off, n, zc, zcap);
            if (zl && zl != ent[b].enc_len) {
                total -= ent[b].enc_len;
                free(pay[b]);
                pay[b] = zc;
                ent[b].enc_len = (uint32_t)zl;
                ent[b].codec = BLK_CODEC_ZFAST;
                total += zl;
            } else {
                free(zc);
            }
        }
    }
    size_t hdr = 9 + 5 * nblk;
    uint8_t *out = malloc(hdr + total ? hdr + total : 1);
    if (!out) abort();
    out[0] = indep ? 2 : BLK_VERSION;
    blk_put32(out + 1, bsize);
    blk_put32(out + 5, (uint32_t)nblk);
    size_t o = hdr;
    for (size_t b = 0; b < nblk; b++) {
        out[9 + 5 * b] = ent[b].codec;
        blk_put32(out + 10 + 5 * b, ent[b].enc_len);
        memcpy(out + o, pay[b], ent[b].enc_len);
        o += ent[b].enc_len;
        free(pay[b]);
    }
    free(pay); free(ent);
    *outlen = o;
    return out;
}

/* Decode one block using v2 semantics: a fresh CM predictor per CM block,
 * so blocks are independent and may be decoded in any order. */
static int blk_decode_fresh(const uint8_t *src, size_t cl, uint8_t codec,
                            uint8_t *dst, size_t n) {
    if (codec == BLK_CODEC_CM) {
        EchoPredictor p;
        echo_predictor_init(&p);
        echo_predictor_set_profile(&p, ECHO_PROFILE_MAX);
        size_t ol = 0;
        uint8_t *d = echo_decode(src, cl, &ol, &p, n);
        int ok = d && ol == n;
        if (ok && n) memcpy(dst, d, n);
        free(d);
        echo_predictor_free(&p);
        return ok;
    }
    if (codec == BLK_CODEC_ZFAST)
        return ZF_decompress(src, cl, dst, n) == n;
    if (codec == BLK_CODEC_ELZA)
        return elza_decode(src, cl, dst, n) == n;
    if (codec == BLK_CODEC_ELZA64)
        return elza64_decode(src, cl, dst, n) == n;
    if (codec == BLK_CODEC_AURORA)
        return aurora2_decompress(src, cl, dst, n) == n;
    if (codec == BLK_CODEC_ZF5)
        return ZF5_decompress(src, cl, dst, n) == n;
    if (codec == BLK_CODEC_ZF6)
        return ZF6_decompress(src, cl, dst, n) == n;
    if (codec == BLK_CODEC_ZF7)
        return ZF7_decompress(src, cl, dst, n) == n;
    if (codec == BLK_CODEC_AURORA3)
        return aurora3_raw_decompress(src, cl, dst, n) == n;
    if (codec == BLK_CODEC_AURORA6)
        return aurora6_decompress(src, cl, dst, n) == n;
    if (codec == BLK_CODEC_LZMA2)
        return lzma2_decode(src, cl, dst, n) == n;
    if (codec == BLK_CODEC_FPPM)
        return FPPM_decompress(src, cl, dst, n) == n;
    if (cl != n) return 0;
    if (n) memcpy(dst, src, n);
    return 1;
}

typedef struct {
    const uint8_t *in;
    uint8_t *out;
    const uint8_t *ent;
    const size_t *ioff;
    size_t orig;
    uint32_t bsize, nblk;
    size_t next;
    int rc;
} BlkJob;

static void *blk_worker(void *arg) {
    BlkJob *j = (BlkJob *)arg;
    for (;;) {
        size_t b = __atomic_fetch_add(&j->next, 1, __ATOMIC_RELAXED);
        if (b >= j->nblk) break;
        size_t ro = b * (size_t)j->bsize;
        if (ro > j->orig) { __atomic_store_n(&j->rc, 1, __ATOMIC_RELAXED); break; }
        size_t n = j->orig - ro;
        if (n > j->bsize) n = j->bsize;
        uint8_t codec = j->ent[5 * b];
        size_t cl = blk_get32(j->ent + 5 * b + 1);
        if (!blk_decode_fresh(j->in + j->ioff[b], cl, codec, j->out + ro, n)) {
            __atomic_store_n(&j->rc, 1, __ATOMIC_RELAXED);
            break;
        }
    }
    return NULL;
}

/* ------------------------------------------------------------------ */
/* Helix v5 block container (version 5, opt-in `helix:KB[:codec[:D]]`) */
/*                                                                     */
/* Payload after the CLI header:                                       */
/*   u8  version (5)                                                   */
/*   u8  flags        bit0 has_dict, bit1 has_seed, bit2 dict_zf4      */
/*   u8  entropy      0 = codec-native range coder, 1 = static table   */
/*   u8  reserved (0)                                                  */
/*   u32 block_size                                                    */
/*   u32 nblocks                                                       */
/*   u32 dict_len     (raw dictionary bytes)                           */
/*   u32 seed_len     (model seed bytes; 0 = none)                     */
/*   manifest: nblocks x { u8 codec, u8 bflags, varint enc_len,        */
/*                         varint raw_len }                            */
/*   dictionary store (if has_dict): varint enc_len (if dict_zf4) +    */
/*                     raw or ZF4-compressed dictionary bytes          */
/*   model seed (seed_len bytes)                                       */
/*   sub-block payloads in manifest order                              */
/*                                                                     */
/* Sub-blocks are independently decodable.  Codec 1 (ZF4) is the       */
/* static-entropy fast tier; codec 3 (elza) and codec 2 (CM) are       */
/* range-coded and may reference the shared dictionary (bflags bit0).  */
/* The dictionary is a prefix of the original data stored once; the    */
/* sub-blocks cover the remaining bytes, so the dictionary is not      */
/* duplicated.  v1/v2 block containers and zfblk v1 are untouched.     */
#define BLK_VERSION_V5 5
#define V5_CODEC_RAW  0
#define V5_CODEC_ZF4  1
#define V5_CODEC_CM   2
#define V5_CODEC_ELZA 3
#define V5_F_HAS_DICT 1
#define V5_F_HAS_SEED 2
#define V5_F_DICT_ZF4 4
#define V5_ENTROPY_RANGE  0
#define V5_ENTROPY_STATIC 1

size_t elzaf_encode_dict(const uint8_t *src, size_t n, const uint8_t *dict,
                         size_t dictlen, uint8_t *dst, size_t cap);

typedef struct {
    uint8_t codec;
    uint8_t bflags;
    uint32_t enc_len;
    uint32_t raw_len;
    uint32_t raw_off;
    uint8_t *pay;
} V5Ent;

/* Push warm-up bytes through a predictor exactly as encode_byte would,
 * minus the range coder: the model sees every bit and commits every byte,
 * so the state after n bytes equals the state a serial encode/decode of
 * those bytes would leave.  No output is produced. */
static void blk_warm_up(EchoPredictor *p, const uint8_t *in, size_t n) {
    for (size_t i = 0; i < n; i++) {
        uint8_t b = in[i], cur = 0;
        const uint32_t dm = p->drop_mask | ECHO_DROP;
        echo_predictor_begin_byte(p);
        for (int j = 0; j < 8; j++) {
            int x = (b >> (7 - j)) & 1;
            int32_t pmix;
            (void)echo_predictor_predict(p, j, cur, &pmix, dm);
            echo_predictor_update(p, j, x, pmix, dm);
            cur = (uint8_t)((cur << 1) | x);
        }
        echo_predictor_end_byte(p, b);
        echo_predictor_push_byte(p, b);
    }
}

static uint8_t *v5_cm_encode(const uint8_t *in, size_t n, const uint8_t *dict,
                             size_t dictlen, size_t *outlen) {
    EchoPredictor p;
    echo_predictor_init(&p);
    echo_predictor_set_profile(&p, ECHO_PROFILE_MAX);
    if (dictlen) {
        echo_predictor_scale_tables(&p, n);
        blk_warm_up(&p, dict, dictlen);
    }
    uint8_t *r = echo_encode(in, n, outlen, &p);
    echo_predictor_free(&p);
    return r;
}

static int v5_cm_decode(const uint8_t *src, size_t cl, const uint8_t *dict,
                        size_t dictlen, uint8_t *dst, size_t n) {
    EchoPredictor p;
    echo_predictor_init(&p);
    echo_predictor_set_profile(&p, ECHO_PROFILE_MAX);
    if (dictlen) {
        echo_predictor_scale_tables(&p, n);
        blk_warm_up(&p, dict, dictlen);
    }
    size_t ol = 0;
    uint8_t *d = echo_decode(src, cl, &ol, &p, n);
    int ok = d && ol == n;
    if (ok && n) memcpy(dst, d, n);
    free(d);
    echo_predictor_free(&p);
    return ok;
}

typedef struct {
    const uint8_t *in;
    V5Ent *ent;
    size_t nblk;
    size_t next;
    const uint8_t *dict;
    size_t dictlen;
    int codec;
} V5EncJob;

static void *v5_enc_worker(void *arg) {
    V5EncJob *j = (V5EncJob *)arg;
    for (;;) {
        size_t b = __atomic_fetch_add(&j->next, 1, __ATOMIC_RELAXED);
        if (b >= j->nblk) break;
        V5Ent *e = &j->ent[b];
        const uint8_t *src = j->in + e->raw_off;
        size_t n = e->raw_len;
        if (j->codec == V5_CODEC_ELZA) {
            size_t cap = elzaf_compress_bound(n);
            uint8_t *c = malloc(cap ? cap : 1);
            if (!c) abort();
            size_t cl = elzaf_encode_dict(src, n, j->dict, j->dictlen, c, cap);
            if (!cl || cl > n) {
                free(c);
                c = malloc(n ? n : 1);
                if (!c) abort();
                if (n) memcpy(c, src, n);
                cl = n;
                e->codec = V5_CODEC_RAW;
                e->bflags = 0;
            } else {
                e->codec = V5_CODEC_ELZA;
                e->bflags = j->dictlen ? V5_F_HAS_DICT : 0;
            }
            e->pay = c;
            e->enc_len = (uint32_t)cl;
        } else if (j->codec == V5_CODEC_CM) {
            size_t cl = 0;
            uint8_t *c = v5_cm_encode(src, n, j->dict, j->dictlen, &cl);
            if (!c || cl > n) {
                free(c);
                c = malloc(n ? n : 1);
                if (!c) abort();
                if (n) memcpy(c, src, n);
                cl = n;
                e->codec = V5_CODEC_RAW;
                e->bflags = 0;
            } else {
                e->codec = V5_CODEC_CM;
                e->bflags = j->dictlen ? V5_F_HAS_DICT : 0;
            }
            e->pay = c;
            e->enc_len = (uint32_t)cl;
        } else {
            size_t cap = ZF_compressBound(n);
            uint8_t *c = malloc(cap ? cap : 1);
            if (!c) abort();
            size_t cl = ZF_compress_fmt(src, n, c, cap, 4);
            if (!cl || cl > n) {
                free(c);
                c = malloc(n ? n : 1);
                if (!c) abort();
                if (n) memcpy(c, src, n);
                cl = n;
                e->codec = V5_CODEC_RAW;
                e->bflags = 0;
            } else {
                e->codec = V5_CODEC_ZF4;
                e->bflags = 0;
            }
            e->pay = c;
            e->enc_len = (uint32_t)cl;
        }
    }
    return NULL;
}

static uint8_t *v5_encode(const uint8_t *in, size_t inlen, size_t *outlen,
                          unsigned bsize, int codec, unsigned dict_kb,
                          int dict_zf4) {
    if (inlen > 0xFFFFFFFFu) return NULL;
    if (bsize < 4096) bsize = 4096;
    size_t dictlen = 0;
    if ((codec == V5_CODEC_ELZA || codec == V5_CODEC_CM) && dict_kb && inlen > bsize) {
        dictlen = (size_t)dict_kb * 1024;
        if (dictlen >= inlen) dictlen = inlen - 1;
    }
    size_t start = dictlen;
    size_t nblk = start < inlen ? (inlen - start + bsize - 1) / bsize : 0;
    V5Ent *ent = calloc(nblk ? nblk : 1, sizeof(*ent));
    if (!ent) abort();
    for (size_t b = 0; b < nblk; b++) {
        size_t o = start + b * bsize;
        size_t n = inlen - o;
        if (n > bsize) n = bsize;
        ent[b].raw_off = (uint32_t)o;
        ent[b].raw_len = (uint32_t)n;
    }
    if (codec == V5_CODEC_CM) echo_init_tables();
    if (codec == V5_CODEC_ZF4) ZF_init();
    V5EncJob job = { in, ent, nblk, 0, in, dictlen, codec };
    int nt = 4;
    if (nblk < (size_t)nt) nt = (int)nblk;
    if (nt > 1) {
        pthread_t th[4];
        int made = 0;
        for (int t = 0; t < nt; t++)
            if (pthread_create(&th[made], NULL, v5_enc_worker, &job) == 0) made++;
        for (int t = 0; t < made; t++) pthread_join(th[t], NULL);
        if (made == 0) v5_enc_worker(&job);
    } else {
        v5_enc_worker(&job);
    }
    uint8_t *dstore = NULL;
    size_t dstore_len = 0;
    if (dictlen) {
        if (dict_zf4) {
            size_t cap = ZF_compressBound(dictlen);
            uint8_t *c = malloc(cap ? cap : 1);
            if (!c) abort();
            size_t cl = ZF_compress_fmt(in, dictlen, c, cap, 4);
            if (cl && cl < dictlen) {
                dstore = c;
                dstore_len = cl;
            } else {
                free(c);
                dstore = malloc(dictlen);
                if (!dstore) abort();
                memcpy(dstore, in, dictlen);
                dstore_len = dictlen;
                dict_zf4 = 0;
            }
        } else {
            dstore = malloc(dictlen);
            if (!dstore) abort();
            memcpy(dstore, in, dictlen);
            dstore_len = dictlen;
        }
    }
    size_t mcap = nblk * 16 + 16;
    uint8_t *man = malloc(mcap);
    if (!man) abort();
    size_t mlen = 0;
    for (size_t b = 0; b < nblk; b++) {
        man[mlen++] = ent[b].codec;
        man[mlen++] = ent[b].bflags;
        mlen += put_varint(man + mlen, ent[b].enc_len);
        mlen += put_varint(man + mlen, ent[b].raw_len);
    }
    size_t hdr = 20;
    size_t total = hdr + mlen + (dstore ? dstore_len + 8 : 0);
    for (size_t b = 0; b < nblk; b++) total += ent[b].enc_len;
    uint8_t *out = malloc(total ? total : 1);
    if (!out) abort();
    out[0] = BLK_VERSION_V5;
    out[1] = (uint8_t)(dictlen ? (V5_F_HAS_DICT | (dict_zf4 ? V5_F_DICT_ZF4 : 0)) : 0);
    out[2] = (codec == V5_CODEC_ZF4) ? V5_ENTROPY_STATIC : V5_ENTROPY_RANGE;
    out[3] = 0;
    blk_put32(out + 4, bsize);
    blk_put32(out + 8, (uint32_t)nblk);
    blk_put32(out + 12, (uint32_t)dictlen);
    blk_put32(out + 16, 0);
    size_t o = hdr;
    memcpy(out + o, man, mlen);
    o += mlen;
    if (dstore) {
        if (dict_zf4) o += put_varint(out + o, dstore_len);
        memcpy(out + o, dstore, dstore_len);
        o += dstore_len;
    }
    for (size_t b = 0; b < nblk; b++) {
        memcpy(out + o, ent[b].pay, ent[b].enc_len);
        o += ent[b].enc_len;
        free(ent[b].pay);
    }
    free(dstore);
    free(man);
    free(ent);
    *outlen = o;
    return out;
}

typedef struct {
    const uint8_t *in;
    uint8_t *out;
    V5Ent *ent;
    const size_t *ioff;
    const uint8_t *dict;
    size_t dictlen;
    size_t nblk;
    size_t next;
    int rc;
} V5DecJob;

static void *v5_dec_worker(void *arg) {
    V5DecJob *j = (V5DecJob *)arg;
    for (;;) {
        size_t b = __atomic_fetch_add(&j->next, 1, __ATOMIC_RELAXED);
        if (b >= j->nblk) break;
        V5Ent *e = &j->ent[b];
        const uint8_t *src = j->in + j->ioff[b];
        uint8_t *dst = j->out + e->raw_off;
        int ok = 0;
        if (e->codec == V5_CODEC_ZF4) {
            ok = ZF_decompress(src, e->enc_len, dst, e->raw_len) == e->raw_len;
        } else if (e->codec == V5_CODEC_ELZA) {
            const uint8_t *d = (e->bflags & V5_F_HAS_DICT) ? j->dict : NULL;
            size_t dl = (e->bflags & V5_F_HAS_DICT) ? j->dictlen : 0;
            ok = elza_decode_dict(src, e->enc_len, d, dl, dst, e->raw_len) == e->raw_len;
        } else if (e->codec == V5_CODEC_CM) {
            const uint8_t *d = (e->bflags & V5_F_HAS_DICT) ? j->dict : NULL;
            size_t dl = (e->bflags & V5_F_HAS_DICT) ? j->dictlen : 0;
            ok = v5_cm_decode(src, e->enc_len, d, dl, dst, e->raw_len);
        } else if (e->codec == V5_CODEC_RAW) {
            if (e->enc_len == e->raw_len) {
                if (e->raw_len) memcpy(dst, src, e->raw_len);
                ok = 1;
            }
        }
        if (!ok) {
            __atomic_store_n(&j->rc, 1, __ATOMIC_RELAXED);
            break;
        }
    }
    return NULL;
}

static uint8_t *v5_decode(const uint8_t *in, size_t inlen, size_t *outlen,
                          size_t orig, int threads) {
    if (inlen < 20 || in[0] != BLK_VERSION_V5) return NULL;
    uint8_t flags = in[1];
    uint8_t entropy = in[2];
    uint32_t bsize = blk_get32(in + 4);
    uint32_t nblk = blk_get32(in + 8);
    uint32_t dictlen = blk_get32(in + 12);
    uint32_t seedlen = blk_get32(in + 16);
    if (bsize < 4096 || seedlen != 0) return NULL;
    if (orig > 0xFFFFFFFFu) return NULL;
    if (flags & ~(V5_F_HAS_DICT | V5_F_HAS_SEED | V5_F_DICT_ZF4)) return NULL;
    if (flags & V5_F_HAS_SEED) return NULL;
    if ((flags & V5_F_DICT_ZF4) && !(flags & V5_F_HAS_DICT)) return NULL;
    if (entropy > V5_ENTROPY_STATIC) return NULL;
    if ((uint64_t)nblk * 4 > inlen - 20) return NULL;
    if ((uint64_t)nblk > ((uint64_t)orig + bsize - 1) / bsize) return NULL;
    if ((flags & V5_F_HAS_DICT) && (dictlen == 0 || dictlen > orig)) return NULL;
    if (!(flags & V5_F_HAS_DICT) && dictlen != 0) return NULL;
    size_t p = 20;
    V5Ent *ent = calloc(nblk ? nblk : 1, sizeof(*ent));
    if (!ent) abort();
    uint64_t rawsum = 0, encsum = 0;
    for (size_t b = 0; b < nblk; b++) {
        if (p + 2 > inlen) { free(ent); return NULL; }
        ent[b].codec = in[p++];
        ent[b].bflags = in[p++];
        if (ent[b].codec > V5_CODEC_ELZA) { free(ent); return NULL; }
        if (ent[b].bflags & ~(V5_F_HAS_DICT | V5_F_HAS_SEED)) { free(ent); return NULL; }
        if (ent[b].bflags & V5_F_HAS_SEED) { free(ent); return NULL; }
        if ((ent[b].bflags & V5_F_HAS_DICT) &&
            !(ent[b].codec == V5_CODEC_ELZA || ent[b].codec == V5_CODEC_CM)) {
            free(ent); return NULL;
        }
        uint64_t v = 0;
        size_t used = 0;
        if (get_varint(in + p, inlen - p, &v, &used) != 0 || v > 0xFFFFFFFFu) { free(ent); return NULL; }
        p += used;
        ent[b].enc_len = (uint32_t)v;
        if (get_varint(in + p, inlen - p, &v, &used) != 0 || v > 0xFFFFFFFFu) { free(ent); return NULL; }
        p += used;
        ent[b].raw_len = (uint32_t)v;
        if (ent[b].raw_len == 0 || ent[b].raw_len > bsize) { free(ent); return NULL; }
        if (b + 1 < nblk && ent[b].raw_len != bsize) { free(ent); return NULL; }
        rawsum += ent[b].raw_len;
        encsum += ent[b].enc_len;
    }
    if (rawsum + (flags & V5_F_HAS_DICT ? dictlen : 0) != orig) { free(ent); return NULL; }
    if (nblk == 0 && orig != (flags & V5_F_HAS_DICT ? dictlen : 0)) { free(ent); return NULL; }
    uint8_t *dict = NULL;
    if (flags & V5_F_HAS_DICT) {
        dict = malloc(dictlen);
        if (!dict) abort();
        if (flags & V5_F_DICT_ZF4) {
            uint64_t v = 0;
            size_t used = 0;
            if (get_varint(in + p, inlen - p, &v, &used) != 0 ||
                v > (uint64_t)(inlen - p - used)) {
                free(dict); free(ent); return NULL;
            }
            p += used;
            ZF_init();
            if (ZF_decompress(in + p, (size_t)v, dict, dictlen) != dictlen) {
                free(dict); free(ent); return NULL;
            }
            p += (size_t)v;
        } else {
            if (dictlen > inlen - p) { free(dict); free(ent); return NULL; }
            memcpy(dict, in + p, dictlen);
            p += dictlen;
        }
    }
    size_t *ioff = malloc((nblk + 1) * sizeof(*ioff));
    if (!ioff) abort();
    size_t io = p;
    for (size_t b = 0; b < nblk; b++) {
        ioff[b] = io;
        if (ent[b].enc_len > inlen - io) { free(ioff); free(dict); free(ent); return NULL; }
        io += ent[b].enc_len;
    }
    ioff[nblk] = io;
    if (io != inlen && !(io + 1 == inlen && in[io] == 0)) {
        free(ioff); free(dict); free(ent); return NULL;
    }
    uint8_t *out = malloc(orig ? orig : 1);
    if (!out) abort();
    size_t ro = 0;
    if (flags & V5_F_HAS_DICT) {
        memcpy(out, dict, dictlen);
        ro = dictlen;
    }
    for (size_t b = 0; b < nblk; b++) {
        ent[b].raw_off = (uint32_t)ro;
        ro += ent[b].raw_len;
    }
    if (ro != orig) { free(out); free(ioff); free(dict); free(ent); return NULL; }
    int need_cm = 0, need_zf = 0;
    for (size_t b = 0; b < nblk; b++) {
        if (ent[b].codec == V5_CODEC_CM) need_cm = 1;
        if (ent[b].codec == V5_CODEC_ZF4) need_zf = 1;
    }
    if (need_cm) echo_init_tables();
    if (need_zf) ZF_init();
    V5DecJob job;
    memset(&job, 0, sizeof job);
    job.in = in; job.out = out; job.ent = ent; job.ioff = ioff;
    job.dict = dict; job.dictlen = dictlen; job.nblk = nblk;
    int t = threads;
    if (t > (int)nblk) t = (int)nblk;
    if (t < 1) t = 1;
    if (t > 1) {
        pthread_t th[64];
        int made = 0;
        for (int i = 0; i < t && i < 64; i++)
            if (pthread_create(&th[made], NULL, v5_dec_worker, &job) == 0) made++;
        for (int i = 0; i < made; i++) pthread_join(th[i], NULL);
        if (made == 0) v5_dec_worker(&job);
    } else {
        v5_dec_worker(&job);
    }
    int rc = job.rc;
    free(ioff); free(dict); free(ent);
    if (rc) { free(out); return NULL; }
    *outlen = orig;
    return out;
}

static uint8_t *block_decode(const uint8_t *in, size_t inlen, size_t *outlen,
                             size_t orig, int threads) {
    if (inlen >= 1 && in[0] == BLK_VERSION_V5)
        return v5_decode(in, inlen, outlen, orig, threads);
    if (inlen < 9 || (in[0] != BLK_VERSION && in[0] != 2)) return NULL;
    int indep = in[0] >= 2;
    uint32_t bsize = blk_get32(in + 1);
    uint32_t nblk = blk_get32(in + 5);
    if (bsize < 1) return NULL;
    size_t hdr = 9 + 5 * (size_t)nblk;
    if (hdr > inlen) return NULL;
    size_t total = 0;
    for (size_t b = 0; b < nblk; b++) {
        uint8_t codec = in[9 + 5 * b];
        if (codec > BLK_CODEC_LZMA2) return NULL;
        total += blk_get32(in + 10 + 5 * b);
    }
    if (total != inlen - hdr) return NULL;
    uint8_t *out = malloc(orig ? orig : 1);
    if (!out) abort();
    if (!indep) {
        /* v1: one predictor shared across a run of CM blocks. */
        EchoPredictor p;
        echo_predictor_init(&p);
        echo_predictor_set_profile(&p, ECHO_PROFILE_MAX);
        size_t ro = 0, io = hdr;
        for (size_t b = 0; b < nblk; b++) {
            uint8_t codec = in[9 + 5 * b];
            size_t cl = blk_get32(in + 10 + 5 * b);
            size_t n = orig - ro;
            if (n > bsize) n = bsize;
            if (codec == BLK_CODEC_CM) {
                size_t ol = 0;
                uint8_t *d = echo_decode(in + io, cl, &ol, &p, n);
                if (!d || ol != n) { free(d); free(out); echo_predictor_free(&p); return NULL; }
                memcpy(out + ro, d, n);
                free(d);
            } else if (codec == BLK_CODEC_ZFAST) {
                if (ZF_decompress(in + io, cl, out + ro, n) != n) {
                    free(out); echo_predictor_free(&p); return NULL;
                }
                echo_predictor_reset(&p);
            } else if (codec == BLK_CODEC_ELZA) {
                if (elza_decode(in + io, cl, out + ro, n) != n) {
                    free(out); echo_predictor_free(&p); return NULL;
                }
                echo_predictor_reset(&p);
            } else if (codec == BLK_CODEC_ELZA64) {
                if (elza64_decode(in + io, cl, out + ro, n) != n) {
                    free(out); echo_predictor_free(&p); return NULL;
                }
                echo_predictor_reset(&p);
            } else if (codec == BLK_CODEC_AURORA) {
                if (aurora2_decompress(in + io, cl, out + ro, n) != n) {
                    free(out); echo_predictor_free(&p); return NULL;
                }
                echo_predictor_reset(&p);
            } else if (codec == BLK_CODEC_ZF5) {
                if (ZF5_decompress(in + io, cl, out + ro, n) != n) {
                    free(out); echo_predictor_free(&p); return NULL;
                }
                echo_predictor_reset(&p);
            } else if (codec == BLK_CODEC_ZF6) {
                if (ZF6_decompress(in + io, cl, out + ro, n) != n) {
                    free(out); echo_predictor_free(&p); return NULL;
                }
                echo_predictor_reset(&p);
            } else if (codec == BLK_CODEC_ZF7) {
                if (ZF7_decompress(in + io, cl, out + ro, n) != n) {
                    free(out); echo_predictor_free(&p); return NULL;
                }
                echo_predictor_reset(&p);
            } else if (codec == BLK_CODEC_AURORA3) {
                if (aurora3_raw_decompress(in + io, cl, out + ro, n) != n) {
                    free(out); echo_predictor_free(&p); return NULL;
                }
                echo_predictor_reset(&p);
            } else if (codec == BLK_CODEC_AURORA6) {
                if (aurora6_decompress(in + io, cl, out + ro, n) != n) {
                    free(out); echo_predictor_free(&p); return NULL;
                }
                echo_predictor_reset(&p);
            } else if (codec == BLK_CODEC_FPPM) {
                if (FPPM_decompress(in + io, cl, out + ro, n) != n) {
                    free(out); echo_predictor_free(&p); return NULL;
                }
                echo_predictor_reset(&p);
            } else if (codec == BLK_CODEC_LZMA2) {
                if (lzma2_decode(in + io, cl, out + ro, n) != n) {
                    free(out); echo_predictor_free(&p); return NULL;
                }
                echo_predictor_reset(&p);
            } else {
                if (cl != n) { free(out); echo_predictor_free(&p); return NULL; }
                memcpy(out + ro, in + io, n);
                echo_predictor_reset(&p);
            }
            ro += n; io += cl;
        }
        echo_predictor_free(&p);
        if (ro != orig) { free(out); return NULL; }
        *outlen = orig;
        return out;
    }
    /* v2: independent blocks.  Payload offsets for out-of-order decode. */
    size_t *ioff = malloc((nblk + 1) * sizeof(*ioff));
    if (!ioff) abort();
    size_t io = hdr;
    for (size_t b = 0; b < nblk; b++) {
        ioff[b] = io;
        io += blk_get32(in + 10 + 5 * b);
    }
    ioff[nblk] = io;
    int t = threads;
    if (t > (int)nblk) t = (int)nblk;
    if (t > 64) t = 64;
    if (t > 1) {
        echo_init_tables();   /* globals before any worker runs */
        BlkJob job;
        memset(&job, 0, sizeof(job));
        job.in = in; job.out = out; job.ent = in + 9; job.ioff = ioff;
        job.orig = orig; job.bsize = bsize; job.nblk = nblk;
        pthread_t th[64];
        int nt = 0;
        for (int i = 0; i < t; i++)
            if (pthread_create(&th[nt], NULL, blk_worker, &job) == 0) nt++;
        for (int i = 0; i < nt; i++) pthread_join(th[i], NULL);
        int rc = job.rc || nt == 0;
        free(ioff);
        if (rc) { free(out); return NULL; }
        *outlen = orig;
        return out;
    }
    for (size_t b = 0; b < nblk; b++) {
        size_t ro = b * (size_t)bsize;
        if (ro > orig) { free(ioff); free(out); return NULL; }
        size_t n = orig - ro;
        if (n > bsize) n = bsize;
        if (!blk_decode_fresh(in + ioff[b], blk_get32(in + 10 + 5 * b),
                              in[9 + 5 * b], out + ro, n)) {
            free(ioff); free(out); return NULL;
        }
    }
    free(ioff);
    *outlen = orig;
    return out;
}

/* ------------------------------------------------------------------ */
/* zfast block container (opt-in profile 23, `zfblk:KB`).              */
/*                                                                     */
/* Every block is an independent ZF4 frame (own tANS tables, rANS      */
/* states and literals), so blocks decode in any order and in         */
/* parallel.  Payload after the CLI header:                            */
/*   u8  version (1)                                                   */
/*   u32 block_size                                                    */
/*   u32 nblocks                                                       */
/*   nblocks x { u8 codec, u32 enc_len }                                */
/*   block payloads in order                                           */
/* codec: 0 = raw, 1 = ZF4.                                             */
#define ZFB_VERSION   1
#define ZFB_CODEC_RAW 0
#define ZFB_CODEC_ZF4 1

static uint8_t *zfblk_encode(const uint8_t *in, size_t inlen, size_t *outlen,
                             unsigned bsize) {
    if (bsize < 4096) bsize = 4096;
    size_t nblk = inlen ? (inlen + bsize - 1) / bsize : 0;
    BlkEnt *ent = calloc(nblk ? nblk : 1, sizeof(*ent));
    uint8_t **pay = calloc(nblk ? nblk : 1, sizeof(*pay));
    if (!ent || !pay) abort();
    size_t total = 0, off = 0;
    for (size_t b = 0; b < nblk; b++) {
        size_t n = inlen - off;
        if (n > bsize) n = bsize;
        size_t cap = ZF_compressBound(n);
        uint8_t *zc = malloc(cap ? cap : 1);
        if (!zc) abort();
        size_t zl = ZF_compress_fmt(in + off, n, zc, cap, 4);
        if (zl && zl <= n) {
            ent[b].codec = ZFB_CODEC_ZF4;
            ent[b].enc_len = (uint32_t)zl;
            pay[b] = zc;
        } else {
            free(zc);
            ent[b].codec = ZFB_CODEC_RAW;
            ent[b].enc_len = (uint32_t)n;
            pay[b] = malloc(n ? n : 1);
            if (!pay[b]) abort();
            if (n) memcpy(pay[b], in + off, n);
        }
        total += ent[b].enc_len;
        off += n;
    }
    size_t hdr = 9 + 5 * nblk;
    uint8_t *out = malloc(hdr + total ? hdr + total : 1);
    if (!out) abort();
    out[0] = ZFB_VERSION;
    blk_put32(out + 1, bsize);
    blk_put32(out + 5, (uint32_t)nblk);
    size_t o = hdr;
    for (size_t b = 0; b < nblk; b++) {
        out[9 + 5 * b] = ent[b].codec;
        blk_put32(out + 10 + 5 * b, ent[b].enc_len);
        memcpy(out + o, pay[b], ent[b].enc_len);
        o += ent[b].enc_len;
        free(pay[b]);
    }
    free(pay); free(ent);
    *outlen = o;
    return out;
}

typedef struct {
    const uint8_t *in;
    uint8_t *out;
    const uint8_t *ent;
    const size_t *ioff;
    size_t orig;
    uint32_t bsize, nblk;
    size_t next;
    int rc;
} ZfbJob;

static void *zfb_worker(void *arg) {
    ZfbJob *j = (ZfbJob *)arg;
    for (;;) {
        size_t b = __atomic_fetch_add(&j->next, 1, __ATOMIC_RELAXED);
        if (b >= j->nblk) break;
        size_t ro = b * (size_t)j->bsize;
        if (ro > j->orig) { __atomic_store_n(&j->rc, 1, __ATOMIC_RELAXED); break; }
        size_t n = j->orig - ro;
        if (n > j->bsize) n = j->bsize;
        uint8_t codec = j->ent[5 * b];
        size_t cl = blk_get32(j->ent + 5 * b + 1);
        const uint8_t *src = j->in + j->ioff[b];
        int ok = 0;
        if (codec == ZFB_CODEC_ZF4) ok = ZF_decompress(src, cl, j->out + ro, n) == n;
        else if (codec == ZFB_CODEC_RAW && cl == n) {
            if (n) memcpy(j->out + ro, src, n);
            ok = 1;
        }
        if (!ok) { __atomic_store_n(&j->rc, 1, __ATOMIC_RELAXED); break; }
    }
    return NULL;
}

static uint8_t *zfblk_decode(const uint8_t *in, size_t inlen, size_t *outlen,
                             size_t orig, int threads) {
    if (inlen < 9 || in[0] != ZFB_VERSION) return NULL;
    uint32_t bsize = blk_get32(in + 1);
    uint32_t nblk = blk_get32(in + 5);
    if (bsize < 1) return NULL;
    size_t hdr = 9 + 5 * (size_t)nblk;
    if (hdr > inlen) return NULL;
    /* The CLI header carries the original size; the block grid must match it
     * so a damaged container cannot leave uninitialised output bytes. */
    if ((size_t)nblk != (orig ? (orig + bsize - 1) / bsize : 0)) return NULL;
    size_t total = 0;
    for (size_t b = 0; b < nblk; b++) {
        uint8_t codec = in[9 + 5 * b];
        if (codec > ZFB_CODEC_ZF4) return NULL;
        total += blk_get32(in + 10 + 5 * b);
    }
    if (total != inlen - hdr) return NULL;
    uint8_t *out = malloc(orig ? orig : 1);
    if (!out) abort();
    size_t *ioff = malloc((nblk + 1) * sizeof(*ioff));
    if (!ioff) abort();
    size_t io = hdr;
    for (size_t b = 0; b < nblk; b++) {
        ioff[b] = io;
        io += blk_get32(in + 10 + 5 * b);
    }
    ioff[nblk] = io;
    int t = threads;
    if (t > (int)nblk) t = (int)nblk;
    if (t > 64) t = 64;
    if (t > 1) {
        ZfbJob job;
        memset(&job, 0, sizeof(job));
        job.in = in; job.out = out; job.ent = in + 9; job.ioff = ioff;
        job.orig = orig; job.bsize = bsize; job.nblk = nblk;
        pthread_t th[64];
        int nt = 0;
        for (int i = 0; i < t; i++)
            if (pthread_create(&th[nt], NULL, zfb_worker, &job) == 0) nt++;
        for (int i = 0; i < nt; i++) pthread_join(th[i], NULL);
        int rc = job.rc || nt == 0;
        free(ioff);
        if (rc) { free(out); return NULL; }
        *outlen = orig;
        return out;
    }
    for (size_t b = 0; b < nblk; b++) {
        size_t ro = b * (size_t)bsize;
        if (ro > orig) { free(ioff); free(out); return NULL; }
        size_t n = orig - ro;
        if (n > bsize) n = bsize;
        uint8_t codec = in[9 + 5 * b];
        size_t cl = blk_get32(in + 10 + 5 * b);
        int ok = 0;
        if (codec == ZFB_CODEC_ZF4) ok = ZF_decompress(in + ioff[b], cl, out + ro, n) == n;
        else if (codec == ZFB_CODEC_RAW && cl == n) {
            if (n) memcpy(out + ro, in + ioff[b], n);
            ok = 1;
        }
        if (!ok) { free(ioff); free(out); return NULL; }
    }
    free(ioff);
    *outlen = orig;
    return out;
}

/* Candidate trials for `auto`: each returns a malloc'd payload strictly
 * smaller than the raw input, or NULL.  FLZ uses the autofast parameters
 * (hash15, 2 candidates, lazy, 32 insertion steps) and is emitted under
 * ECHO_PROFILE_LZ exactly like the autofast branch. */
static uint8_t *flz_autofast_trial(const uint8_t *in, size_t inlen,
                                   size_t *outlen) {
    FLZParams fp; FLZ_defaults(&fp);
    fp.hashBits = 15; fp.candidates = 2; fp.minMatch = 4;
    fp.lazy = 1; fp.reps = 4; fp.insLimit = 32; fp.hashBytes = 4;
    fp.ofExact = 0;
    /* Overlapping matches (len > offset) are a pure encoder win here:
     * periodic data (period-255 sources, zero runs) was capped at
     * len<=offset tokens.  Trial-only: explicit profiles keep the
     * legacy cap and bit-identical output. */
    fp.overlap = 1; fp.maxMatch = 65535;
    size_t bound = FLZ_compressBound(inlen);
    uint8_t *dst = malloc(bound);
    if (!dst) return NULL;
    size_t dl = FLZ_compress(in, inlen, dst, bound, &fp);
    if (!dl || dl >= inlen) { free(dst); return NULL; }
    *outlen = dl;
    return dst;
}

/* FAST (drop-mask) predictor gate: on some structured streams the
 * high-order sparse models (O5..O10, POS4) hurt more than they help,
 * and the FAST profile beats MAX/TEXT outright (smooth16: -8.4% of
 * the auto size).  A cold-start 8 KiB prefix comparison predicts the
 * full-stream winner well enough: the full FAST trial runs only
 * when its prefix beats the main predictor's prefix by >0.5%
 * (main prefix encode bounded at FAST_prefix*1.005 aborts iff FAST
 * is better by that margin).  The trial itself is bounded by the
 * current best length and admitted only when strictly smaller, so
 * auto sizes can never regress. */
static int fast_prefix_better(const uint8_t *in, size_t inlen, int use_text) {
    size_t P = inlen < 8192 ? inlen : 8192;
    EchoPredictor fp;
    echo_predictor_init(&fp);
    echo_predictor_set_profile(&fp, ECHO_PROFILE_FAST);
    size_t fl = 0;
    uint8_t *fc = echo_encode(in, P, &fl, &fp);
    echo_predictor_free(&fp);
    if (!fc) return 0;
    free(fc);
    size_t bound = fl + fl / 200 + 1;   /* ~0.5% above the FAST prefix */
    uint8_t *mc;
    size_t ml = 0;
    if (use_text) {
        mc = txt_encode_buf_limit(in, P, &ml, bound);
    } else {
        EchoPredictor tp;
        echo_predictor_init(&tp);
        echo_predictor_set_profile(&tp, ECHO_PROFILE_MAX);
        mc = echo_encode_limit(in, P, &ml, &tp, bound);
        echo_predictor_free(&tp);
    }
    if (mc) { free(mc); return 0; }
    return 1;
}

static uint8_t *turbo_trial(const uint8_t *in, size_t inlen, size_t *outlen) {
    size_t bound = TURBO_compressBound(inlen);
    uint8_t *dst = malloc(bound);
    if (!dst) return NULL;
    size_t dl = TURBO_compress(in, inlen, dst, bound);
    if (!dl || dl >= inlen) { free(dst); return NULL; }
    *outlen = dl;
    return dst;
}

/* Empirical H(next bit | previous byte, bit position) of a sample, in
 * Q12 bits/byte.  Byte entropy alone misclassifies bit-correlated data
 * (bitstream.bin: 7.96 bits/B byte entropy but 3.05 bits/B here, and the
 * MAX predictor codes it to 39% of raw).  Integer-only via the shared
 * log2 table, so the auto decision is platform-identical. */
static unsigned bitcond_q12(const uint8_t *in, size_t n) {
    static uint32_t cnt[256][8][2];
    memset(cnt, 0, sizeof(cnt));
    size_t samp = n < 65536 ? n : 65536;
    if (samp < 2) return 32768u;
    for (size_t i = 1; i < samp; i++) {
        uint8_t pb = in[i - 1], b = in[i];
        for (int pos = 0; pos < 8; pos++)
            cnt[pb][pos][(b >> (7 - pos)) & 1]++;
    }
    uint64_t bits = 0;
    for (int pb = 0; pb < 256; pb++)
        for (int pos = 0; pos < 8; pos++) {
            uint32_t c0 = cnt[pb][pos][0], c1 = cnt[pb][pos][1];
            uint32_t nn = c0 + c1;
            if (!nn) continue;
            unsigned ln = ilog2_q12(nn);
            if (c0) bits += (uint64_t)c0 * (ln - ilog2_q12(c0));
            if (c1) bits += (uint64_t)c1 * (ln - ilog2_q12(c1));
        }
    return (unsigned)(bits / (samp - 1));
}

/* ---- auto trial pruning ------------------------------------------------
 * Derived from the 500-sample winner study: a trial is skipped for a
 * (size bucket, content class) cell only when it never produced the final
 * encoding in that cell, and the cell has at least 20 samples.  Pruning
 * only removes trials that would have lost, so the emitted bytes are
 * unchanged (verified 500/500 byte-identical on the study corpus).
 * Classes use detectors already computed here: use_text (printable > 65%
 * of the 16 KiB sample), H (Q12 byte entropy of that sample).
 */
#define APR_FAST      (1u << 0)   /* FAST drop-mask tail trial            */
#define APR_MAIN_FULL (1u << 1)   /* unbounded main predictor fallback    */
#define APR_NUM_AUTO  (1u << 2)   /* numeric auto-lanes trial             */
#define APR_FLZ_LATE  (1u << 3)   /* late FLZ trial (first FLZ absent)     */
#define APR_NUM_TRANS (1u << 4)   /* early delta/varint numeric trials    */

static unsigned auto_prune_mask(size_t inlen, int use_text, unsigned H) {
    unsigned m = APR_FLZ_LATE | APR_NUM_TRANS;
    if (inlen <= 4096) {
        /* text: FAST tail, unbounded main and numeric auto never won */
        if (use_text) m |= APR_FAST | APR_MAIN_FULL | APR_NUM_AUTO;
    } else if (inlen <= 16384) {
        /* ordinary text (H >= 17000): FAST tail never won; the single
         * FAST win is structured numeric data at H = 14551 */
        if (use_text && H >= 17000) m |= APR_FAST;
    }
    return m;
}

/* Record-grammar gate for the NCI trial.  The NCI profile re-keys five
 * contexts to (previous line length, column, previous lines' same-column
 * bytes); its signal is exactly "the byte at this column repeats from the
 * previous line".  Measure that agreement over 8 small windows spread
 * across the input (a single leading window misreads archives whose
 * record part starts later: Silesia samba scores 0.08 in the first
 * 16 KiB and 0.35 over the file).  Line-oriented records score 0.37-0.87
 * (logs 0.37, tele2 0.44, csv 0.55, json 0.68, telemetry 0.75, numeric
 * 0.79); wrapped prose also aligns spaces at similar line lengths and
 * scores ~0.28 (text.txt 0.283, source.txt 0.288, and up to 0.331 on a
 * 64 KiB text.txt slice), where the NCI trial wins only ~0.1% while
 * costing ~20 MB of peak RSS.  The 34% gate keeps records (and samba,
 * ~0.35) in and prose out.  A minimum number of compared positions keeps
 * binary data with a few newlines out. */
static int record_like(const uint8_t *in, size_t inlen) {
    enum { NW = 8, WL = 2048 };
    size_t agree = 0, tot = 0;
    for (int w = 0; w < NW; w++) {
        size_t off = 0, len = inlen;
        if (inlen > (size_t)NW * WL) {
            off = (size_t)w * (inlen - WL) / (NW - 1);
            len = WL;
        } else if (w) break;
        size_t line = 0, prev_start = 0, prev_len = 0;
        int have_prev = 0;
        for (size_t i = 0; i < len; i++) {
            if (in[off + i] != '\n') continue;
            size_t l = i - line;
            if (have_prev) {
                size_t m = l < prev_len ? l : prev_len;
                for (size_t c = 0; c < m && c < 256; c++) {
                    tot++;
                    agree += in[off + line + c] == in[off + prev_start + c];
                }
            }
            prev_start = line;
            prev_len = l;
            line = i + 1;
            have_prev = 1;
        }
    }
    return tot >= 4096 && agree * 50 >= tot * 17;   /* >= 34% column agreement */
}

/* MDL molfile/SDF chemical-record gate for the aurora5 fast path.  nci
 * is 8,964 SDF records: "V2000" counts lines, 69-column atom lines,
 * 21-column bond lines, "M  END" and "$$$$" record separators.  Sample
 * 8 windows spread across the input and require the record markers plus
 * fixed-width atom/bond lines; only nci matches among the standard
 * corpora (mozilla has 68 "$$$$" but no V2000/M  END; enwik8 has 2
 * "V2000" and no separators). */
static int mdl_like(const uint8_t *in, size_t inlen) {
    enum { NW = 8, WL = 2048 };
    if (inlen < 4096) return 0;
    unsigned v2000 = 0, sep = 0, mend = 0, atom = 0, bond = 0;
    for (int w = 0; w < NW; w++) {
        size_t off = 0, len = inlen;
        if (inlen > (size_t)NW * WL) {
            off = (size_t)w * (inlen - WL) / (NW - 1);
            len = WL;
        } else if (w) break;
        size_t line = 0;
        for (size_t i = 0; i <= len; i++) {
            if (i < len && in[off + i] != '\n') continue;
            size_t l = i - line;
            const uint8_t *p = in + off + line;
            if (l >= 5 && memcmp(p + l - 5, "V2000", 5) == 0) v2000++;
            else if (l == 4 && memcmp(p, "$$$$", 4) == 0) sep++;
            else if (l == 6 && memcmp(p, "M  END", 6) == 0) mend++;
            if (l == 69) atom++;
            else if (l == 21) bond++;
            line = i + 1;
        }
    }
    return v2000 >= 2 && sep >= 2 && mend >= 2 && atom >= 16 && bond >= 16;
}

static double now_s(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

/* Prefault a decode output/workspace buffer before the timed codec call:
 * the benchmark convention (and zstd's in-process timing) measures codec
 * time with warm buffers, while a fresh CLI process otherwise pays 4-10 us
 * of minor-fault CPU per 4 KiB page inside the decode call. */
#if defined(__linux__) && !defined(MADV_POPULATE_WRITE)
#define MADV_POPULATE_WRITE 23
#endif

static void prefault_write(void *p, size_t n) {
    if (!n) return;
#if defined(__linux__) && defined(MADV_POPULATE_WRITE)
    uintptr_t a = (uintptr_t)p & ~(uintptr_t)4095u;
    uintptr_t b = ((uintptr_t)p + n + 4095u) & ~(uintptr_t)4095u;
    if (madvise((void *)a, (size_t)(b - a), MADV_POPULATE_WRITE) == 0) return;
#endif
    memset(p, 0, n);
}

/* Available memory (bytes), or 0 when unknown.  A corrupt frame header
 * carries an untrusted output length; the ratio guard alone allows
 * (inlen << 20) bytes (64 GiB for a 64 KiB frame), and allocating or
 * prefaulting that would OOM-kill the process. */
static uint64_t mem_available_bytes(void) {
#if defined(__linux__)
    FILE *f = fopen("/proc/meminfo", "r");
    if (f) {
        char line[128];
        while (fgets(line, sizeof line, f)) {
            unsigned long long kb = 0;
            if (sscanf(line, "MemAvailable: %llu kB", &kb) == 1) {
                fclose(f);
                return (uint64_t)kb << 10;
            }
        }
        fclose(f);
    }
#endif
#if defined(_SC_AVPHYS_PAGES) && defined(_SC_PAGESIZE)
    long pages = sysconf(_SC_AVPHYS_PAGES);
    long psz = sysconf(_SC_PAGESIZE);
    if (pages > 0 && psz > 0) return (uint64_t)pages * (uint64_t)psz;
#endif
    return 0;
}

/* Prism structured-data transform (profile 35): the transform turns
 * CSV / key=value log / JSONL records into a columnar PZ2 stream, which
 * is then coded by the NCI_SG backend.  Payload layout:
 *   [u8 kind][u8 mode][varint tlen][payload]
 * mode 0 = raw transformed stream, mode 1 = NCI_SG-coded transformed
 * stream.  Returns NULL when the transform does not apply or (with a
 * non-zero limit) when the payload cannot beat it. */
static uint8_t *prism_try_encode(const uint8_t *in, size_t inlen,
                                 size_t *out_len, size_t limit) {
    size_t tlen = 0;
    uint8_t *t = prism_transform_encode(in, inlen, &tlen);
    if (!t) return NULL;
    EchoPredictor bp;
    echo_predictor_init(&bp);
    echo_predictor_set_profile(&bp, ECHO_PROFILE_NCI_SG);
    size_t blen = 0;
    uint8_t *b = NULL;
    if (limit) {
        if (limit <= 16) { echo_predictor_free(&bp); free(t); return NULL; }
        b = echo_encode_limit(t, tlen, &blen, &bp, limit - 16);
    } else {
        b = echo_encode(t, tlen, &blen, &bp);
    }
    echo_predictor_free(&bp);
    uint8_t mode = 1;
    if (!b || blen >= tlen) {
        free(b);
        b = malloc(tlen ? tlen : 1);
        if (!b) { free(t); return NULL; }
        if (tlen) memcpy(b, t, tlen);
        blen = tlen;
        mode = 0;
    }
    uint8_t vh[10];
    size_t vn = put_varint(vh, (uint64_t)tlen);
    size_t plen = 2 + vn + blen;
    uint8_t *p = malloc(plen);
    if (!p) { free(b); free(t); return NULL; }
    p[0] = t[3];
    p[1] = mode;
    memcpy(p + 2, vh, vn);
    memcpy(p + 2 + vn, b, blen);
    free(b);
    free(t);
    *out_len = plen;
    return p;
}

/* Decode a prism payload into the original bytes (malloc'd), or NULL. */
static uint8_t *prism_decode_payload(const uint8_t *p, size_t plen,
                                     size_t orig, size_t *outlen) {
    if (plen < 3) return NULL;
    unsigned mode = p[1];
    uint64_t tlen = 0;
    size_t vn = 0;
    if (get_varint(p + 2, plen - 2, &tlen, &vn) != 0) return NULL;
    if (tlen > ((uint64_t)orig << 20) + (1u << 20)) return NULL;
    size_t blen = plen - 2 - vn;
    uint8_t *t = NULL;
    if (mode == 0) {
        if (blen != (size_t)tlen) return NULL;
        t = malloc(blen ? blen : 1);
        if (!t) return NULL;
        if (blen) memcpy(t, p + 2 + vn, blen);
    } else if (mode == 1) {
        EchoPredictor bp;
        echo_predictor_init(&bp);
        echo_predictor_set_profile(&bp, ECHO_PROFILE_NCI_SG);
        size_t tl = (size_t)tlen;
        t = echo_decode(p + 2 + vn, blen, &tl, &bp, (size_t)tlen);
        echo_predictor_free(&bp);
        if (!t || tl != (size_t)tlen) { free(t); return NULL; }
    } else {
        return NULL;
    }
    uint8_t *out = prism_transform_decode(t, (size_t)tlen, orig, outlen);
    free(t);
    return out;
}

int main(int argc, char **argv) {
    if (argc >= 4 && argc <= 5 && strcmp(argv[1], "enc") == 0) {
        unsigned profile = ECHO_PROFILE_AUTO, lanes = 1;
        unsigned blk_bsize = 1u << 20, blk_gain = 0;
        int blk_indep = 0;   /* blocki: independent CM blocks (parallel decodable) */
        int blk_force = 0;   /* 1 elzai, 2 elzaf, 3 elza64: every block coded with it */
        int blk_v5 = 0;      /* helix: v5 container with shared context */
        int v5_codec = V5_CODEC_ZF4;
        unsigned v5_dict_kb = 0;
        int v5_dict_zf4 = 0;
        unsigned zfb_bsize = 1u << 20;   /* zfblk: ZF4 block size */
        unsigned zf5_win = 0;            /* zf5:W match window override (0 = default) */
        /* Executable (BCJ) filter opt-in.  0 = off, 1 = auto token
         * (`bcj`: non-executables keep the auto profile), 2 = explicit
         * base profile (`maxbcj` / `zfastbcj`).  The filter itself is
         * always gated by bcj_detect(), so non-executables are untouched. */
        int bcj_mode = 0;
        int bcj_vax2 = 0;
        int a3_cfg = -1;
        if (argc == 5) {
            if (strcmp(argv[4], "fast") == 0) profile = ECHO_PROFILE_FAST;
            else if (strcmp(argv[4], "lite") == 0) profile = ECHO_PROFILE_LITE;
            else if (strcmp(argv[4], "max") == 0) profile = ECHO_PROFILE_MAX;
            else if (strcmp(argv[4], "numeric") == 0) profile = ECHO_PROFILE_NUMERIC;
            else if (strcmp(argv[4], "raw") == 0) profile = ECHO_PROFILE_RAW;
            else if (strcmp(argv[4], "auto") == 0) profile = ECHO_PROFILE_AUTO;
            else if (strcmp(argv[4], "byte") == 0) profile = ECHO_PROFILE_BYTE;
            else if (strcmp(argv[4], "lz") == 0) profile = ECHO_PROFILE_LZ;
            else if (strcmp(argv[4], "autofast") == 0) profile = ECHO_PROFILE_AUTOFAST;
            else if (strcmp(argv[4], "lzs") == 0) profile = ECHO_PROFILE_LZS;
            else if (strcmp(argv[4], "o5") == 0) profile = ECHO_PROFILE_O5;
            else if (strcmp(argv[4], "lzsf") == 0) profile = ECHO_PROFILE_LZSF;
            else if (strcmp(argv[4], "text") == 0) profile = ECHO_PROFILE_TEXT;
            else if (strcmp(argv[4], "neural") == 0) profile = ECHO_PROFILE_NEURAL;
            else if (strcmp(argv[4], "long") == 0) profile = ECHO_PROFILE_LONG;
            else if (strcmp(argv[4], "nci") == 0) profile = ECHO_PROFILE_NCI;
            else if (strcmp(argv[4], "fastrec") == 0) profile = ECHO_PROFILE_FASTREC;
            else if (strcmp(argv[4], "fastrec2") == 0) profile = ECHO_PROFILE_FASTREC2;
            else if (strcmp(argv[4], "ncisg") == 0) profile = ECHO_PROFILE_NCI_SG;
            else if (strcmp(argv[4], "prism") == 0) profile = ECHO_PROFILE_PRISM;
            else if (strcmp(argv[4], "small") == 0) profile = ECHO_PROFILE_SMALL;
            else if (strcmp(argv[4], "adlz") == 0) profile = ECHO_PROFILE_ADLZ;
            else if (strcmp(argv[4], "fastx") == 0) profile = 14u;
            else if (strcmp(argv[4], "inl") == 0) profile = 15u;
            else if (strcmp(argv[4], "turbo") == 0) profile = 16u;
            else if (strcmp(argv[4], "zfast") == 0) profile = ECHO_PROFILE_ZFAST;
            else if (strcmp(argv[4], "zfca") == 0) profile = ECHO_PROFILE_ZFCA;
            else if (strcmp(argv[4], "zf5") == 0) profile = ECHO_PROFILE_ZF5;
            else if (strncmp(argv[4], "zf5:", 4) == 0) {
                profile = ECHO_PROFILE_ZF5;
                unsigned w = 0;
                if (sscanf(argv[4] + 4, "%u", &w) == 1 && w >= 4096u) zf5_win = w;
            }
            else if (strcmp(argv[4], "zf5bcj") == 0) { profile = ECHO_PROFILE_ZF5; bcj_mode = 2; }
            else if (strcmp(argv[4], "zf5bcj2") == 0) { profile = ECHO_PROFILE_ZF5; bcj_mode = 2; bcj_vax2 = 1; }
            else if (strncmp(argv[4], "zf5blk", 6) == 0) {
                profile = ECHO_PROFILE_BLOCK;
                blk_indep = 1;
                blk_force = 5;
                blk_bsize = 8u << 20;
                const char *opt = argv[4] + 6;
                unsigned kb = 0;
                if (opt[0] == ':' && sscanf(opt + 1, "%u", &kb) == 1 && kb)
                    blk_bsize = kb * 1024u;
            }
            else if (strcmp(argv[4], "zf6") == 0) profile = ECHO_PROFILE_ZF6;
            else if (strcmp(argv[4], "zf7") == 0) profile = ECHO_PROFILE_ZF7;
            else if (strcmp(argv[4], "aurora3") == 0) profile = ECHO_PROFILE_AURORA3;
            else if (strcmp(argv[4], "aurora3f") == 0) profile = ECHO_PROFILE_AURORA3_FAST;
            else if (strcmp(argv[4], "aurora3s") == 0) profile = ECHO_PROFILE_AURORA3_SMALL;
            else if (strcmp(argv[4], "aurora3s46") == 0) profile = ECHO_PROFILE_AURORA3_SMALL46;
            else if (strcmp(argv[4], "aurora3s27") == 0) profile = ECHO_PROFILE_AURORA3_SMALL27;
            else if (strcmp(argv[4], "aurora3s16") == 0) { profile = ECHO_PROFILE_AURORA3_SMALL; a3_cfg = 16; }
            else if (strcmp(argv[4], "aurora4") == 0) profile = ECHO_PROFILE_AURORA4;
            else if (strcmp(argv[4], "aurora5") == 0) profile = ECHO_PROFILE_AURORA5;
            else if (strcmp(argv[4], "aurora6") == 0) profile = ECHO_PROFILE_AURORA6;
            else if (strcmp(argv[4], "aurora6x") == 0) profile = ECHO_PROFILE_AURORA6X;
            else if (strcmp(argv[4], "aurora6bcj") == 0) { profile = ECHO_PROFILE_AURORA6; bcj_mode = 3; }
            else if (strncmp(argv[4], "aurora3blk", 10) == 0) {
                profile = ECHO_PROFILE_BLOCK;
                blk_indep = 1;
                blk_force = 7;
                blk_bsize = 8u << 20;
                const char *opt = argv[4] + 10;
                unsigned kb = 0;
                if (opt[0] == ':' && sscanf(opt + 1, "%u", &kb) == 1 && kb)
                    blk_bsize = kb * 1024u;
            }
            else if (strncmp(argv[4], "aurora6blk", 10) == 0) {
                profile = ECHO_PROFILE_BLOCK;
                blk_indep = 1;
                blk_force = 8;
                blk_bsize = 8u << 20;
                const char *opt = argv[4] + 10;
                unsigned kb = 0;
                if (opt[0] == ':' && sscanf(opt + 1, "%u", &kb) == 1 && kb)
                    blk_bsize = kb * 1024u;
            }
            else if (strcmp(argv[4], "lzma2") == 0) profile = ECHO_PROFILE_LZMA2;
            else if (strncmp(argv[4], "lzma2blk", 8) == 0) {
                profile = ECHO_PROFILE_BLOCK;
                blk_indep = 1;
                blk_force = 11;
                blk_bsize = 16u << 20;
                const char *opt = argv[4] + 8;
                unsigned kb = 0;
                if (opt[0] == ':' && sscanf(opt + 1, "%u", &kb) == 1 && kb)
                    blk_bsize = kb * 1024u;
            }
            else if (strcmp(argv[4], "cmfast") == 0) profile = ECHO_PROFILE_CMFAST;
            else if (strcmp(argv[4], "cmfast2") == 0) profile = ECHO_PROFILE_CMFAST2;
            else if (strcmp(argv[4], "fppm") == 0) profile = ECHO_PROFILE_FPPM;
            else if (strncmp(argv[4], "fppmblk", 7) == 0) {
                profile = ECHO_PROFILE_BLOCK;
                blk_indep = 1;
                blk_force = 9;
                blk_bsize = 8u << 20;
                const char *opt = argv[4] + 7;
                unsigned kb = 0;
                if (opt[0] == ':' && sscanf(opt + 1, "%u", &kb) == 1 && kb)
                    blk_bsize = kb * 1024u;
            }
            else if (strncmp(argv[4], "zf6blk", 6) == 0) {
                profile = ECHO_PROFILE_BLOCK;
                blk_indep = 1;
                blk_force = 6;
                blk_bsize = 8u << 20;
                const char *opt = argv[4] + 6;
                unsigned kb = 0;
                if (opt[0] == ':' && sscanf(opt + 1, "%u", &kb) == 1 && kb)
                    blk_bsize = kb * 1024u;
            }
            else if (strncmp(argv[4], "zf7blk", 6) == 0) {
                profile = ECHO_PROFILE_BLOCK;
                blk_indep = 1;
                blk_force = 10;
                blk_bsize = 8u << 20;
                const char *opt = argv[4] + 6;
                unsigned kb = 0;
                if (opt[0] == ':' && sscanf(opt + 1, "%u", &kb) == 1 && kb)
                    blk_bsize = kb * 1024u;
            }
            else if (strcmp(argv[4], "ppm") == 0) profile = ECHO_PROFILE_PPM;
            else if (strcmp(argv[4], "ppmv2") == 0) profile = ECHO_PROFILE_PPMV2;
            else if (strcmp(argv[4], "bcj") == 0) { profile = ECHO_PROFILE_AUTO; bcj_mode = 1; }
            else if (strcmp(argv[4], "bin") == 0) { profile = ECHO_PROFILE_BIN; bcj_mode = 2; }
            else if (strcmp(argv[4], "maxbcj") == 0) { profile = ECHO_PROFILE_MAX; bcj_mode = 2; }
            else if (strcmp(argv[4], "zfastbcj") == 0) { profile = ECHO_PROFILE_ZFAST; bcj_mode = 2; }
            else if (strcmp(argv[4], "zf4") == 0) profile = ECHO_PROFILE_ZF4;
            else if (strcmp(argv[4], "delta") == 0) profile = ECHO_PROFILE_DELTA;
            else if (strcmp(argv[4], "varint") == 0) profile = ECHO_PROFILE_VARINT;
            else if (strcmp(argv[4], "fwdelta") == 0) profile = ECHO_PROFILE_FWDELTA;
            else if (strcmp(argv[4], "local") == 0) profile = ECHO_PROFILE_LOCAL;
            else if (strncmp(argv[4], "zfblk", 5) == 0) {
                profile = ECHO_PROFILE_ZFBLK;
                const char *opt = argv[4] + 5;
                unsigned kb = 0;
                if (opt[0] == ':' && sscanf(opt + 1, "%u", &kb) == 1 && kb)
                    zfb_bsize = kb * 1024u;
            }
            else if (strncmp(argv[4], "elza64", 6) == 0) {
                profile = ECHO_PROFILE_BLOCK;
                blk_indep = 1;
                blk_force = 3;
                const char *opt = argv[4] + 6;
                unsigned kb = 0, dit = 0;
                if (opt[0] == ':' && sscanf(opt + 1, "%u:%u", &kb, &dit) >= 1) {
                    if (kb) blk_bsize = kb * 1024u;
                    if (dit) elza64_dp_iters = dit;
                }
            }
            else if (strncmp(argv[4], "elzaf", 5) == 0) {
                profile = ECHO_PROFILE_BLOCK;
                blk_indep = 1;
                blk_force = 2;
                const char *opt = argv[4] + 5;
                unsigned kb = 0, dit = 0;
                if (opt[0] == ':' && sscanf(opt + 1, "%u:%u", &kb, &dit) >= 1) {
                    if (kb) blk_bsize = kb * 1024u;
                    if (dit) elzaf_dp_iters = dit;
                }
            }
            else if (strncmp(argv[4], "elzaib", 6) == 0) {
                /* elza blocks + the executable filter (same stream format
                 * as elzai under the BCJ wrapper container). */
                profile = ECHO_PROFILE_BLOCK;
                blk_indep = 1;
                blk_force = 1;
                bcj_mode = 2;
                const char *opt = argv[4] + 6;
                unsigned kb = 0, dit = 0;
                if (opt[0] == ':' && sscanf(opt + 1, "%u:%u", &kb, &dit) >= 1) {
                    if (kb) blk_bsize = kb * 1024u;
                    if (dit) elza_dp_iters = dit;
                }
            }
            else if (strncmp(argv[4], "helix", 5) == 0) {
                profile = ECHO_PROFILE_BLOCK;
                blk_v5 = 1;
                const char *opt = argv[4] + 5;
                unsigned kb = 1024, dkb = 0;
                char cname[16] = "", ztok[8] = "";
                if (opt[0] == ':') {
                    int n = sscanf(opt + 1, "%u:%15[^:]:%u:%7[^:]", &kb, cname, &dkb, ztok);
                    if (n >= 1 && kb) blk_bsize = kb * 1024u;
                    if (n >= 2) {
                        if (strcmp(cname, "elza") == 0) v5_codec = V5_CODEC_ELZA;
                        else if (strcmp(cname, "cm") == 0) v5_codec = V5_CODEC_CM;
                        else v5_codec = V5_CODEC_ZF4;
                    }
                    if (n >= 3) v5_dict_kb = dkb;
                    if (n >= 4)
                        v5_dict_zf4 = (ztok[0] == 'z' || ztok[0] == 'Z' ||
                                       atoi(ztok) != 0) ? 1 : 0;
                }
            }
            else if (strncmp(argv[4], "elzai", 5) == 0) {
                profile = ECHO_PROFILE_BLOCK;
                blk_indep = 1;
                blk_force = 1;
                const char *opt = argv[4] + 5;
                unsigned kb = 0, dit = 0;
                if (opt[0] == ':' && sscanf(opt + 1, "%u:%u", &kb, &dit) >= 1) {
                    if (kb) blk_bsize = kb * 1024u;
                    if (dit) elza_dp_iters = dit;
                }
            }
            else if (strncmp(argv[4], "aurora", 6) == 0) {
                profile = ECHO_PROFILE_BLOCK;
                blk_indep = 1;
                blk_force = 4;
                blk_bsize = 8u << 20;
                const char *opt = argv[4] + 6;
                while (opt[0] == ':') {
                    opt++;
                    if (strncmp(opt, "fast", 4) == 0) {
                        aurora2_set_fast(1);
                        opt += 4;
                    } else {
                        unsigned kb = 0;
                        if (sscanf(opt, "%u", &kb) == 1 && kb)
                            blk_bsize = kb * 1024u;
                        while (*opt && *opt != ':') opt++;
                    }
                }
            }
            else if (strncmp(argv[4], "block", 5) == 0) {
                profile = ECHO_PROFILE_BLOCK;
                unsigned kb = 1024, g = 0;
                const char *opt = argv[4] + 5;
                if (opt[0] == 'i') { blk_indep = 1; opt++; }
                if (opt[0] == ':' && sscanf(opt + 1, "%u:%u", &kb, &g) >= 1) {
                    if (kb) blk_bsize = kb * 1024u;
                    blk_gain = g;
                }
            }
            else profile = (unsigned)strtoul(argv[4], NULL, 10);
        }
        size_t inlen;
        uint8_t *in = read_file(argv[2], &inlen);
        if (blk_v5 && inlen > 0xFFFFFFFFu) {
            fprintf(stderr, "helix: input too large (max 4294967295 bytes)\n");
            free(in);
            return 1;
        }
#if defined(__GLIBC__)
        /* Small inputs run several trial predictors whose table sets stack
         * on the retained heap once glibc has raised the mmap threshold.
         * Pin it at the initial value only for this size class so freed
         * trial tables are returned to the OS (measured true-HWM RSS at
         * 512 B auto: -664 KiB, 4 KiB: -1004 KiB); larger inputs keep
         * glibc's dynamic behaviour (measured neutral-to-worse when
         * pinned).  The same pin pays off up to 64 KiB once the trial
         * predictors use sparse tables: it keeps freed trial arenas from
         * being retained between trials.  Output is unaffected. */
        if (inlen <= 65536) mallopt(M_MMAP_THRESHOLD, 16 * 1024);
#endif
        /* Executable filter: detect on the original bytes, then hand the
         * codec a filtered copy.  bcj_detect() is the gate, so a
         * non-executable never takes this path and stays byte-identical.
         * The filter id and base profile travel in the frame payload. */
        int bcj_filter = 0;
        uint8_t *bcj_orig = NULL;
        /* `auto` (the default) filters executables too: measured on ELF
         * inputs BCJ+MAX never loses to the unfiltered auto trials
         * (binary.bin -9.7%, zstd -8.7%, bash -6.1%, python3 -5.0%,
         * qemu -5.5%, perl -3.8%, ls -2.4%, gcc -2.5%).  An explicit
         * profile keeps its meaning; bcj_detect() still gates the path,
         * so non-executables stay byte-identical. */
        int bcj_auto = (bcj_mode == 0 && profile == ECHO_PROFILE_AUTO);
        if (bcj_mode == 3) {
            /* Opt-in SPARC BCJ token: only SPARC ELF inputs are filtered;
             * other inputs stay byte-identical to the base profile. */
            bcj_filter = bcj_detect_sparc(in, inlen);
            if (bcj_filter != BCJ_FILTER_NONE) {
                bcj_orig = in;
                in = malloc(inlen ? inlen : 1);
                if (!in) { fprintf(stderr, "oom\n"); return 1; }
                if (inlen) memcpy(in, bcj_orig, inlen);
                bcj_encode(bcj_filter, in, inlen);
            }
        } else if (bcj_mode || bcj_auto) {
            bcj_filter = bcj_detect(in, inlen);
            if (bcj_vax2 && bcj_filter == BCJ_FILTER_VAX) bcj_filter = BCJ_FILTER_VAX2;
            if (bcj_filter != BCJ_FILTER_NONE) {
                /* auto picks the binary-tuned context set on executables:
                 * same model set as MAX, but alignment-aware M_WORD/
                 * M_SPARSE/M_RUN contexts and a wider M_RUN table.  It was
                 * 1.2-1.9% smaller than MAX+BCJ on every ELF measured
                 * (13/13, aarch64 and x86-64), never larger.  The explicit
                 * `bcj` token keeps its documented MAX base. */
                if (bcj_auto) profile = ECHO_PROFILE_BIN;
                else if (bcj_mode == 1) profile = ECHO_PROFILE_MAX;
                bcj_orig = in;
                in = malloc(inlen ? inlen : 1);
                if (!in) { fprintf(stderr, "oom\n"); return 1; }
                if (inlen) memcpy(in, bcj_orig, inlen);
                bcj_encode(bcj_filter, in, inlen);
            }
        }
        echo_dbg:;
        EchoPredictor p;
        memset(&p, 0, sizeof(p));
        int need_predictor = !(profile == ECHO_PROFILE_NUMERIC || profile == ECHO_PROFILE_RAW ||
            profile == ECHO_PROFILE_BYTE || profile == ECHO_PROFILE_LZ ||
            profile == ECHO_PROFILE_LZS || profile == ECHO_PROFILE_LZSF ||
            profile == ECHO_PROFILE_ADLZ || profile == 14u || profile == 15u ||
            profile == 16u || profile == ECHO_PROFILE_ZFAST || profile == ECHO_PROFILE_ZF4 ||
            profile == ECHO_PROFILE_ZFCA || profile == ECHO_PROFILE_ZF5 ||
            profile == ECHO_PROFILE_ZF6 || profile == ECHO_PROFILE_ZF7 || profile == ECHO_PROFILE_CMFAST ||
            profile == ECHO_PROFILE_CMFAST2 || profile == ECHO_PROFILE_FPPM ||
            profile == ECHO_PROFILE_AURORA3 || profile == ECHO_PROFILE_AURORA3_FAST ||
            profile == ECHO_PROFILE_AURORA3_SMALL || profile == ECHO_PROFILE_AURORA3_SMALL46 || profile == ECHO_PROFILE_AURORA3_SMALL27 ||
            profile == ECHO_PROFILE_AURORA4 || profile == ECHO_PROFILE_AURORA5 ||
            profile == ECHO_PROFILE_AURORA6 || profile == ECHO_PROFILE_AURORA6X ||
            profile == ECHO_PROFILE_LZMA2 ||
            profile == ECHO_PROFILE_O5 || profile == ECHO_PROFILE_AUTO ||
            profile == ECHO_PROFILE_SMALL || profile == ECHO_PROFILE_LONG ||
            profile == ECHO_PROFILE_AUTOFAST || profile == ECHO_PROFILE_LOCAL ||
            profile == ECHO_PROFILE_BLOCK || profile == ECHO_PROFILE_ZFBLK ||
            profile == ECHO_PROFILE_PPM || profile == ECHO_PROFILE_PPMV2 ||
            profile == ECHO_PROFILE_PRISM || profile == ECHO_PROFILE_NEURAL ||
            profile == ECHO_PROFILE_FWDELTA);
        int predictor_ready = 0;
        if (need_predictor) { echo_predictor_init(&p); predictor_ready = 1; }
        if (profile != ECHO_PROFILE_NUMERIC && profile != ECHO_PROFILE_RAW &&
            profile != ECHO_PROFILE_AUTO && profile != ECHO_PROFILE_BYTE &&
            profile != ECHO_PROFILE_LZ && profile != ECHO_PROFILE_LZS && profile != ECHO_PROFILE_AUTOFAST &&
            profile != ECHO_PROFILE_LZS && profile != ECHO_PROFILE_O5 &&
            profile != ECHO_PROFILE_LZSF &&
            profile != ECHO_PROFILE_TEXT &&
            profile != ECHO_PROFILE_NEURAL &&
            profile != ECHO_PROFILE_LONG &&
            profile != ECHO_PROFILE_SMALL &&
            profile != ECHO_PROFILE_ADLZ &&
            profile != ECHO_PROFILE_DELTA &&
            profile != ECHO_PROFILE_VARINT &&
            profile != ECHO_PROFILE_FWDELTA &&
            profile != ECHO_PROFILE_LOCAL &&
            profile != 14u &&
            profile != 15u &&
            profile != 16u &&
            profile != ECHO_PROFILE_ZFAST && profile != ECHO_PROFILE_ZF4 &&
            profile != ECHO_PROFILE_ZFCA && profile != ECHO_PROFILE_ZF5 &&
            profile != ECHO_PROFILE_ZF6 && profile != ECHO_PROFILE_ZF7 && profile != ECHO_PROFILE_CMFAST &&
            profile != ECHO_PROFILE_CMFAST2 && profile != ECHO_PROFILE_FPPM &&
            profile != ECHO_PROFILE_AURORA3 && profile != ECHO_PROFILE_AURORA3_FAST &&
            profile != ECHO_PROFILE_AURORA3_SMALL && profile != ECHO_PROFILE_AURORA3_SMALL46 && profile != ECHO_PROFILE_AURORA3_SMALL27 &&
            profile != ECHO_PROFILE_AURORA4 && profile != ECHO_PROFILE_AURORA5 &&
            profile != ECHO_PROFILE_AURORA6 && profile != ECHO_PROFILE_AURORA6X &&
            profile != ECHO_PROFILE_LZMA2 &&
            profile != ECHO_PROFILE_BLOCK && profile != ECHO_PROFILE_ZFBLK &&
            profile != ECHO_PROFILE_PPM && profile != ECHO_PROFILE_PPMV2 &&
            profile != ECHO_PROFILE_PRISM &&
            echo_predictor_set_profile(&p, profile) != 0) {
            fprintf(stderr, "unknown profile %u\n", profile);
            return 1;
        }
        struct timespec ec0, ec1;
        clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ec0);
        double t0 = now_s();
        size_t enc_len = 0;
        uint8_t *enc = NULL;
        /* LZ match finders reject tiny inputs; fall back to verbatim bytes. */
        #define LZ_OR_RAW(dl, dst) do { \
            if (!(dl) || (dl) >= inlen) { \
                free(dst); \
                enc = malloc(inlen ? inlen : 1); \
                if (inlen) memcpy(enc, in, inlen); \
                enc_len = inlen; profile = ECHO_PROFILE_RAW; \
            } else { enc = dst; enc_len = dl; } \
        } while (0)
        int turbo_inplace = 0;
        if (profile == 16u) {
            size_t bound = TURBO_compressBound(inlen);
            /* Leave 8 bytes of headroom so the CLI header can be written in
             * front of the payload, avoiding a second output buffer. */
            uint8_t *dst = malloc(bound + 8);
            size_t dl = dst ? TURBO_compress(in, inlen, dst + 8, bound) : 0;
            if (dl && dl < inlen) {
                enc = dst + 8; enc_len = dl; turbo_inplace = 1;
            } else {
                free(dst);
                enc = malloc(inlen ? inlen : 1);
                if (inlen) memcpy(enc, in, inlen);
                enc_len = inlen; profile = ECHO_PROFILE_RAW;
            }
        } else if (profile == 15u) {
            FLZParams fp; FLZ_defaults(&fp);
            fp.hashBits = 13; fp.candidates = 1; fp.minMatch = 4;
            fp.lazy = 0; fp.reps = 4; fp.insLimit = 8; fp.hashBytes = 4;
            fp.ofExact = 0; fp.accel = 0; fp.litCtx = 1;
            uint8_t *dst = malloc(FLZ_compressBound(inlen));
            size_t dl = FLZ_compress(in, inlen, dst, FLZ_compressBound(inlen), &fp);
            LZ_OR_RAW(dl, dst);
        } else if (profile == 14u) {
            FLZParams fp; FLZ_defaults(&fp);
            fp.hashBits = 13; fp.candidates = 2; fp.minMatch = 4;
            fp.lazy = 1; fp.reps = 4; fp.insLimit = 4; fp.hashBytes = 4;
            fp.ofExact = 0; fp.accel = 0; fp.litCtx = 1;
            /* Overlapping matches: audited 20 corpora vs legacy — size
             * never regresses (periodic classes improve up to 100x) and
             * encode speed is equal or better.  Other FLZ profiles keep
             * the legacy cap (single-corpus +55..135 B regressions). */
            fp.overlap = 1; fp.maxMatch = 65535;
            uint8_t *dst = malloc(FLZ_compressBound(inlen));
            size_t dl = FLZ_compress(in, inlen, dst, FLZ_compressBound(inlen), &fp);
            LZ_OR_RAW(dl, dst);
        } else if (profile == ECHO_PROFILE_ZFAST) {
            uint8_t *dst = malloc(ZF_compressBound(inlen));
            size_t dl = ZF_compress(in, inlen, dst, ZF_compressBound(inlen));
            LZ_OR_RAW(dl, dst);
        } else if (profile == ECHO_PROFILE_ZF4) {
            uint8_t *dst = malloc(ZF_compressBound(inlen));
            size_t dl = ZF_compress_fmt(in, inlen, dst, ZF_compressBound(inlen), 4);
            LZ_OR_RAW(dl, dst);
        } else if (profile == ECHO_PROFILE_ZFCA) {
            /* ca256: cache-aware MAXDEC match finder + ZF4 entropy layer. */
            uint8_t *dst = malloc(ZFCA_compressBound(inlen));
            size_t dl = ZFCA_compress_fmt(in, inlen, dst,
                                         ZFCA_compressBound(inlen), 4);
            LZ_OR_RAW(dl, dst);
        } else if (profile == ECHO_PROFILE_ZF5) {
            /* ZF5: 32 KiB-window LZ77 + 4-stream static Huffman; the
             * `zf5:W` token widens the encoder match window. */
            uint8_t *dst = malloc(ZF5_compressBound(inlen));
            size_t dl = zf5_win ? ZF5_compress_win(in, inlen, dst, ZF5_compressBound(inlen), zf5_win)
                                : ZF5_compress(in, inlen, dst, ZF5_compressBound(inlen));
            LZ_OR_RAW(dl, dst);
        } else if (profile == ECHO_PROFILE_ZF6) {
            /* ZF6: 64 KiB-window LZ77 + 4-stream token Huffman. */
            uint8_t *dst = malloc(ZF6_compressBound(inlen));
            size_t dl = ZF6_compress(in, inlen, dst, ZF6_compressBound(inlen));
            LZ_OR_RAW(dl, dst);
        } else if (profile == ECHO_PROFILE_ZF7) {
            /* ZF7: 64 KiB-window LZ77 + 4-stream token Huffman, direct
             * offsets and header-selected rk3 fast loop. */
            uint8_t *dst = malloc(ZF7_compressBound(inlen));
            size_t dl = ZF7_compress(in, inlen, dst, ZF7_compressBound(inlen));
            LZ_OR_RAW(dl, dst);
        } else if (profile == ECHO_PROFILE_AURORA3) {
            size_t cap = aurora3_raw_bound(inlen);
            uint8_t *dst = malloc(cap ? cap : 1);
            if (!dst) abort();
            size_t dl = aurora3_raw_compress(in, inlen, dst, cap);
            LZ_OR_RAW(dl, dst);
        } else if (profile == ECHO_PROFILE_AURORA3_FAST) {
            size_t cap = aurora3_raw_bound(inlen);
            uint8_t *dst = malloc(cap ? cap : 1);
            if (!dst) abort();
            size_t dl = aurora3_raw_compress_fast(in, inlen, dst, cap);
            LZ_OR_RAW(dl, dst);
        } else if (profile == ECHO_PROFILE_AURORA3_SMALL) {
            size_t cap = aurora3_raw_bound(inlen);
            uint8_t *dst = malloc(cap ? cap : 1);
            if (!dst) abort();
            size_t dl = a3_cfg >= 0 ? aurora3_raw_compress_small_cfg(in, inlen, dst, cap, a3_cfg)
                                    : aurora3_raw_compress_small(in, inlen, dst, cap);
            LZ_OR_RAW(dl, dst);
        } else if (profile == ECHO_PROFILE_AURORA3_SMALL46) {
            size_t cap = aurora3_raw_bound(inlen);
            uint8_t *dst = malloc(cap ? cap : 1);
            if (!dst) abort();
            size_t dl = aurora3_raw_compress_small46(in, inlen, dst, cap);
            LZ_OR_RAW(dl, dst);
        } else if (profile == ECHO_PROFILE_AURORA3_SMALL27) {
            size_t cap = aurora3_raw_bound(inlen);
            uint8_t *dst = malloc(cap ? cap : 1);
            if (!dst) abort();
            size_t dl = aurora3_raw_compress_small27(in, inlen, dst, cap);
            LZ_OR_RAW(dl, dst);
        } else if (profile == ECHO_PROFILE_AURORA4) {
            size_t cap = aurora3_raw_bound(inlen);
            uint8_t *dst = malloc(cap ? cap : 1);
            if (!dst) abort();
            size_t dl = aurora3_raw_compress_v(in, inlen, dst, cap, 1);
            LZ_OR_RAW(dl, dst);
        } else if (profile == ECHO_PROFILE_AURORA5) {
            size_t cap = aurora3_raw_bound(inlen);
            uint8_t *dst = malloc(cap ? cap : 1);
            if (!dst) abort();
            size_t dl = aurora3_raw_compress_v(in, inlen, dst, cap, 2);
            LZ_OR_RAW(dl, dst);
        } else if (profile == ECHO_PROFILE_AURORA6) {
            size_t cap = aurora6_compressBound(inlen);
            uint8_t *dst = malloc(cap ? cap : 1);
            if (!dst) abort();
            size_t dl = aurora6_compress(in, inlen, dst, cap);
            LZ_OR_RAW(dl, dst);
        } else if (profile == ECHO_PROFILE_AURORA6X) {
            size_t cap = aurora6_compressBound(inlen);
            uint8_t *dst = malloc(cap ? cap : 1);
            if (!dst) abort();
            size_t dl = aurora6_compress_x(in, inlen, dst, cap);
            LZ_OR_RAW(dl, dst);
        } else if (profile == ECHO_PROFILE_LZMA2) {
            size_t cap = lzma2_compress_bound(inlen);
            uint8_t *dst = malloc(cap ? cap : 1);
            if (!dst) abort();
            size_t dl = lzma2_encode(in, inlen, dst, cap);
            LZ_OR_RAW(dl, dst);
        } else if (profile == ECHO_PROFILE_CMFAST) {
            /* CMFAST: fast PPM with streak match, record/column contexts
             * and executable BCJ filter (opt-in profile 40). */
            size_t bound = CMFAST_compressBound(inlen);
            uint8_t *dst = bound ? malloc(bound) : NULL;
            size_t dl = dst ? CMFAST_compress(in, inlen, dst, bound) : 0;
            LZ_OR_RAW(dl, dst);
        } else if (profile == ECHO_PROFILE_CMFAST2) {
            /* CMFAST2: faster PPM variant with direct order-2 table,
             * sorted bitmap lists and per-mode decoder loops (profile 43). */
            size_t bound = CMFAST2_compressBound(inlen);
            uint8_t *dst = bound ? malloc(bound) : NULL;
            size_t dl = dst ? CMFAST2_compress(in, inlen, dst, bound) : 0;
            LZ_OR_RAW(dl, dst);
        } else if (profile == ECHO_PROFILE_FPPM) {
            /* FPPM: fast PPM (mode 0) / LZ77 + matched-literal (mode 1)
             * codec, mode chosen by a middle-sample trial (profile 49). */
            size_t bound = FPPM_compressBound(inlen);
            uint8_t *dst = bound ? malloc(bound) : NULL;
            size_t dl = dst ? FPPM_compress(in, inlen, dst, bound) : 0;
            LZ_OR_RAW(dl, dst);
        } else if (profile == ECHO_PROFILE_ADLZ) {
            FLZParams prm;
            AD_defaults(&prm);
            prm.hashBits = 15; prm.candidates = 2; prm.minMatch = 4;
            prm.lazy = 1; prm.reps = 4; prm.insLimit = 32; prm.hashBytes = 4;
            prm.ofExact = 0;
            uint8_t *dst = malloc(AD_compressBound(inlen));
            size_t dl = AD_compress(in, inlen, dst, AD_compressBound(inlen), &prm);
            LZ_OR_RAW(dl, dst);
        } else if (profile == ECHO_PROFILE_LZSF) {
            FLZParams fp; FLZ_defaults(&fp);
            fp.hashBits = 13; fp.candidates = 2; fp.minMatch = 4;
            fp.lazy = 1; fp.reps = 4; fp.insLimit = 4; fp.hashBytes = 4;
            fp.ofExact = 0; fp.accel = 8;
            uint8_t *dst = malloc(FLZ_compressBound(inlen));
            size_t dl = FLZ_compress(in, inlen, dst, FLZ_compressBound(inlen), &fp);
            LZ_OR_RAW(dl, dst);
        } else if (profile == ECHO_PROFILE_O5) {
            /* fb_encode_o5 cannot represent a zero-length message; an empty
             * input falls back to an empty raw frame like every other
             * profile. */
            if (inlen == 0) { enc = malloc(1); enc_len = 0; profile = ECHO_PROFILE_RAW; }
            else {
            uint8_t *dst = malloc(inlen + 16);
            size_t dl = 0;
            int rc = fb_encode_o5(in, inlen, dst, &dl);
            if (rc) { fprintf(stderr, "o5 encode failed\n"); return 1; }
            enc = dst; enc_len = dl;
            }
        } else if (profile == ECHO_PROFILE_LZS) {
            FLZParams fp; FLZ_defaults(&fp);
            fp.hashBits = 15; fp.candidates = 2; fp.minMatch = 4;
            fp.lazy = 1; fp.reps = 4; fp.insLimit = 32; fp.hashBytes = 4;
            fp.ofExact = 0;
            uint8_t *dst = malloc(FLZ_compressBound(inlen));
            size_t dl = FLZ_compress(in, inlen, dst, FLZ_compressBound(inlen), &fp);
            LZ_OR_RAW(dl, dst);
        } else if (profile == ECHO_PROFILE_LZ) {
            FLZParams fp;
            FLZ_defaults(&fp);
            fp.hashBits = 11; fp.candidates = 4; fp.minMatch = 5;
            fp.lazy = 2; fp.reps = 8; fp.insLimit = 4; fp.hashBytes = 8;
            fp.ofExact = 2;
            uint8_t *dst = malloc(FLZ_compressBound(inlen));
            size_t dl = FLZ_compress(in, inlen, dst, FLZ_compressBound(inlen), &fp);
            LZ_OR_RAW(dl, dst);
        } else if (profile == ECHO_PROFILE_BYTE) {
            /* fb_encode rejects zero-length input; use an empty raw frame. */
            if (inlen == 0) { enc = malloc(1); enc_len = 0; profile = ECHO_PROFILE_RAW; }
            else {
            uint8_t *dst = malloc(inlen + 16);
            size_t dl = 0;
            if (!dst || fb_encode(in, inlen, dst, &dl) != 0) {
                fprintf(stderr, "byte encode failed\n");
                return 1;
            }
            enc = dst; enc_len = dl;
            }
        } else if (profile == ECHO_PROFILE_LOCAL) {
            size_t dl = 0;
            uint8_t *dst = local_encode_best(in, inlen, &dl);
            if (!dst || dl + 8 >= inlen) {
                free(dst);
                enc_len = inlen;
                enc = malloc(inlen ? inlen : 1);
                if (inlen) memcpy(enc, in, inlen);
                profile = ECHO_PROFILE_RAW;
            } else {
                enc = dst; enc_len = dl;
            }
        } else if (profile == ECHO_PROFILE_BLOCK) {
            if (blk_v5) {
                enc = v5_encode(in, inlen, &enc_len, blk_bsize, v5_codec,
                                v5_dict_kb, v5_dict_zf4);
                if (!enc) {
                    fprintf(stderr, "helix: encode failed\n");
                    free(in);
                    return 1;
                }
            } else
                enc = block_encode(in, inlen, &enc_len, blk_bsize, blk_gain, blk_indep, blk_force, 0);
        } else if (profile == ECHO_PROFILE_ZFBLK) {
            enc = zfblk_encode(in, inlen, &enc_len, zfb_bsize);
        } else if (profile == ECHO_PROFILE_RAW) {
            enc_len = inlen;
            enc = malloc(inlen ? inlen : 1);
            if (inlen) memcpy(enc, in, inlen);
        } else if (profile == ECHO_PROFILE_DELTA) {
            uint8_t *dbuf = delta_transform(in, inlen);
            enc = echo_encode(dbuf, inlen, &enc_len, &p);
            free(dbuf);
        } else if (profile == ECHO_PROFILE_VARINT) {
            enc = varint_max_encode(in, inlen, &enc_len);
        } else if (profile == ECHO_PROFILE_FWDELTA) {
            enc = fwdelta_encode_best(in, inlen, inlen, &enc_len);
            if (!enc || enc_len >= inlen) {
                free(enc);
                enc = malloc(inlen ? inlen : 1);
                if (inlen) memcpy(enc, in, inlen);
                enc_len = inlen;
                profile = ECHO_PROFILE_RAW;
            }
        } else if (profile == ECHO_PROFILE_AUTO || profile == ECHO_PROFILE_AUTOFAST) {
            int autofast = (profile == ECHO_PROFILE_AUTOFAST);
            int fw_text = 0;
            int mdl_fast = 0;
            /* early prunes; refined once H/use_text exist */
            unsigned aprm = APR_FLZ_LATE | APR_NUM_TRANS;
            /* Cheap sample entropy decides whether to skip the costly modes.
             * Above 7.5 bits/B no predictor can beat storing bytes verbatim. */
            if (inlen < 96) {
                /* Keep sub-96 B messages on the raw fast path: predictor
                 * setup dominates their latency (the 64 B tiny-message case
                 * still round-trips in ~4 ms).  Above that the text model
                 * pays for itself even on a few hundred bytes. */
                enc_len = inlen;
                enc = malloc(inlen ? inlen : 1);
                if (inlen) memcpy(enc, in, inlen);
                profile = ECHO_PROFILE_RAW;
                goto have_encoding;
            }
            uint32_t hist[256] = {0};
            size_t samp = inlen < 16384 ? inlen : 16384;
            for (size_t i = 0; i < samp; i++) hist[in[i]]++;
            /* Shannon entropy of the sample in Q12 bits/byte.  The
             * previous bit-length approximation overestimated rare symbols
             * by ~0.5 bit/B and misclassified structured text as raw. */
            unsigned ls = ilog2_q12((uint32_t)samp);
            uint64_t hsum = 0;
            for (int i = 0; i < 256; i++) if (hist[i])
                hsum += (uint64_t)hist[i] * (ls - ilog2_q12(hist[i]));
            unsigned H = (unsigned)(hsum / samp);   /* Q12 */
            if (H > 31539) {                         /* 7.7 bits/byte */
                /* Near-uniform data can still have block-local alphabet
                 * bias (segments.bin is the motivating case).  Estimate the
                 * mean symbols per 96-byte block from the sample; random
                 * data has ~60 and skips the two local encodes entirely,
                 * preserving the raw fast path. */
                unsigned nb = 0, ndist = 0;
                for (size_t boff = 0; boff < samp; boff += 96) {
                    size_t blen = samp - boff < 96 ? samp - boff : 96;
                    uint8_t seen[256] = {0};
                    for (size_t q = 0; q < blen; q++) seen[in[boff + q]] = 1;
                    unsigned d = 0;
                    for (int q = 0; q < 256; q++) d += seen[q];
                    ndist += d;
                    nb++;
                }
                double mean_symbols = nb ? (double)ndist / nb : 0.0;
                /* High sample byte entropy does not imply incompressible:
                 * block-local alphabets (segments), bit-correlated streams
                 * (bitstream: order-1 bit entropy 3.05 bits/B, predictor
                 * reaches 39% of raw) and long-period repeats
                 * (longperiod: zstd 1,957 B on 20 MB) all live here.
                 * Trial the cheap candidates first (turbo is ~memcpy on
                 * random data, so a losing trial costs ~nothing); run the
                 * bounded predictor last, only when the bit-conditional
                 * entropy estimate predicts it beats the best so far. */
                uint8_t *best = NULL;
                size_t best_len = inlen;
                unsigned best_prof = ECHO_PROFILE_RAW;
                int lz_friendly = 0;
                if (mean_symbols < 48.0) {
                    size_t dl = 0;
                    uint8_t *dst = local_encode_best(in, inlen, &dl);
                    if (dst && dl + 8 < inlen) {
                        best = dst; best_len = dl;
                        best_prof = ECHO_PROFILE_LOCAL; lz_friendly = 1;
                    } else free(dst);
                }
                {
                    size_t tl = 0;
                    uint8_t *tc = turbo_trial(in, inlen, &tl);
                    if (tc && tl < best_len) {
                        free(best); best = tc; best_len = tl;
                        best_prof = 16u; lz_friendly = 1;
                    } else free(tc);
                }
                if (lz_friendly) {
                    size_t fl = 0;
                    uint8_t *fc = flz_autofast_trial(in, inlen, &fl);
                    if (fc && fl < best_len) {
                        free(best); best = fc; best_len = fl;
                        best_prof = ECHO_PROFILE_LZ;
                    } else free(fc);
                }
                if (!autofast) {
                    unsigned bh = bitcond_q12(in, inlen);
                    size_t est = (size_t)(((uint64_t)inlen * bh * 5) / 131072)
                                 + 8192;
                    if (est < best_len) {
                        EchoPredictor tp;
                        echo_predictor_init(&tp);
                        echo_predictor_set_profile(&tp, ECHO_PROFILE_MAX);
                        size_t pl = 0;
                        uint8_t *pc = echo_encode_limit(in, inlen, &pl, &tp,
                                                        best_len);
                        echo_predictor_free(&tp);
                        if (pc && pl < best_len) {
                            free(best); best = pc; best_len = pl;
                            best_prof = ECHO_PROFILE_MAX;
                        } else free(pc);
                    }
                }
                /* Aurora trial: fast LZ77 + static Huffman codec.  The
                 * high-entropy path skips the CM, so long-period repeats
                 * (random halves, repeated blocks) are where Aurora beats
                 * the fast LZ candidates.  Strict-< admission, so other
                 * files keep their exact bytes. */
                if (!autofast && inlen >= 65536 && inlen <= (8u << 20) &&
                    best_len > inlen / 4) {
                    size_t nblk = (inlen + (8u << 20) - 1) / (8u << 20);
                    size_t ovh = 9 + 5 * nblk;
                    if (best_len > ovh) {
                        size_t al = 0;
                        uint8_t *ac = block_encode(in, inlen, &al, 8u << 20, 0, 1, 4,
                                                   best_len - ovh);
                        if (ac && al < best_len) {
                            free(best); best = ac; best_len = al;
                            best_prof = ECHO_PROFILE_BLOCK;
                        } else free(ac);
                    }
                }
                if (best) {
                    enc = best; enc_len = best_len; profile = best_prof;
                } else {
                    enc_len = inlen;
                    enc = malloc(inlen ? inlen : 1);
                    if (inlen) memcpy(enc, in, inlen);
                    profile = ECHO_PROFILE_RAW;
                }
            } else {
                /* AUTO only reaches this point when the input is worth
                 * modelling; tiny and high-entropy messages returned above.
                 * Deferring the ~10 MB predictor setup is a large latency win
                 * for short messages.  AUTOFAST deliberately runs without a
                 * predictor (its decoder mirrors that). */
                /* Printable-text decision (computed before any predictor is
                 * created): the text path uses its own predictor object, so
                 * the main one is only allocated when it can be used. */
                int use_text = 0;
                if (inlen >= 16) {
                    size_t printable = 0;
                    for (size_t i = 0; i < samp; i++) {
                        uint8_t b = in[i];
                        if ((b >= 32 && b < 127) || b == 9 || b == 10 || b == 13)
                            printable++;
                    }
                    use_text = printable * 100 > samp * 65;
                }
                fw_text = use_text;
                /* MDL/SDF chemical-record fast path: fixed-column molfile
                 * records (Silesia nci) are compressed far better by the
                 * aurora5 large-file codec than by the text CM or the
                 * NCI_SG column model, at ~250 MB/s decode.  Gated by a
                 * content feature (mdl_like) that only nci matches among
                 * the standard corpora; bounded by inlen, so an
                 * incompressible input falls through to the normal auto
                 * path.  Inputs <= 4 MiB keep the normal path: prism's
                 * columnar transform (4 MiB cap) beats aurora5 there
                 * (nci 4 MiB slice: prism 190,054 B vs aurora5 229,233). */
                if (!autofast && inlen > (4u << 20) && mdl_like(in, inlen)) {
                    size_t cap = aurora3_raw_bound(inlen);
                    uint8_t *dst = malloc(cap ? cap : 1);
                    if (dst) {
                        size_t dl = aurora3_raw_compress_limit_v(in, inlen, dst, cap, inlen, 2);
                        if (dl && dl < inlen) {
                            enc = dst; enc_len = dl;
                            profile = ECHO_PROFILE_AURORA5; lanes = 1;
                            mdl_fast = 1;
                            goto have_encoding;
                        }
                        free(dst);
                    }
                }
                if (!autofast && !use_text) {
                    echo_predictor_init(&p);
                    predictor_ready = 1;
                }
                /* Detect smooth 16-bit LE streams: mostly small deltas. */
                unsigned best_lanes = 0;
                unsigned numeric_like = 0;
                if (inlen >= 4 && (inlen & 1) == 0) {
                    size_t lim = inlen < 8192 ? inlen : 8192;
                    const unsigned strides[3] = {1, 2, 4};
                    double best_score = 0.0;
                    for (int t = 0; t < 3; t++) {
                        unsigned st = strides[t];
                        size_t step = (size_t)st * 2;
                        int small = 0, total = 0;
                        for (size_t i = step; i + 1 < lim; i += 2) {
                            if (((i / 2) % st) == 0) {
                                int pv = in[i-step] | (in[i-step+1] << 8);
                                int cv = in[i] | (in[i+1] << 8);
                                int d = cv - pv;
                                if (d > 32767) d -= 65536;
                                if (d < -32768) d += 65536;
                                if (d >= -2 && d <= 2) small++;
                                total++;
                            }
                        }
                        double score = total ? (double)small / total : 0.0;
                        if (score > best_score) { best_score = score; best_lanes = st; }
                    }
                    if (best_score < 0.9) best_lanes = 0;
                    /* Broader test for the delta+MAX candidate: a smooth
                     * sensor stream can have deltas far beyond +/-2. */
                    size_t blim = inlen < 8192 ? inlen : 8192;
                    int near = 0, ntot = 0;
                    for (size_t i = 2; i + 1 < blim; i += 2) {
                        int pv = in[i-2] | (in[i-1] << 8);
                        int cv = in[i] | (in[i+1] << 8);
                        int d = cv - pv;
                        if (d > 32767) d -= 65536;
                        if (d < -32768) d += 65536;
                        if (d >= -255 && d <= 255) near++;
                        ntot++;
                    }
                    numeric_like = ntot && near * 100 > ntot * 90;
                }
                if (autofast && !best_lanes) {
                    /* Use the long-window LZ config: the larger hash table and
                     * 32-step insertion limit find distant matches that the
                     * small fast config misses, with little extra cost. */
                    FLZParams fp; FLZ_defaults(&fp);
                    fp.hashBits = 15; fp.candidates = 2; fp.minMatch = 4;
                    fp.lazy = 1; fp.reps = 4; fp.insLimit = 32; fp.hashBytes = 4;
                    fp.ofExact = 0;
                    uint8_t *dst = malloc(FLZ_compressBound(inlen));
                    size_t dl = FLZ_compress(in, inlen, dst,
                                             FLZ_compressBound(inlen), &fp);
                    if (dl && dl < inlen) {
                        enc = dst; enc_len = dl; profile = ECHO_PROFILE_LZ;
                        goto have_encoding;
                    }
                    free(dst);
                }
                if (best_lanes) {
                    size_t nl = 0;
                    uint8_t *nc = echo_encode_numeric(in, inlen, &nl, best_lanes);
                    if (nc && nl < inlen) {
                        /* Smooth streams still need a predictor comparison:
                         * staircases can be far smaller under the mixer. */
                        size_t pl = 0;
                        EchoPredictor sp;
                        echo_predictor_init(&sp);
                        echo_predictor_set_profile(&sp, ECHO_PROFILE_MAX);
                        /* Bounded by the numeric length: an aborted
                         * predictor provably loses to numeric, so the
                         * comparison outcome is unchanged. */
                        uint8_t *pc = echo_encode_limit(in, inlen, &pl, &sp, nl);
                        echo_predictor_free(&sp);
                        size_t bl;
                        uint8_t *bc;
                        unsigned bprof, blanes;
                        if (pl && pl < nl) {
                            bc = pc; bl = pl; bprof = ECHO_PROFILE_MAX; blanes = 1;
                            free(nc); nc = NULL;
                        } else {
                            free(pc);
                            bc = nc; bl = nl; bprof = ECHO_PROFILE_NUMERIC; blanes = best_lanes;
                            nc = NULL;
                        }
                        if (numeric_like && !(aprm & APR_NUM_TRANS)) {
                            size_t dl = 0;
                            uint8_t *dc = delta_max_encode_limit(in, inlen, &dl, bl);
                            if (dl && dl < bl) {
                                free(bc); bc = dc; bl = dl;
                                bprof = ECHO_PROFILE_DELTA; blanes = 1;
                            } else free(dc);
                            size_t vl = 0;
                            uint8_t *vc = varint_max_encode_limit(in, inlen, &vl, bl);
                            if (vl && vl < bl) {
                                free(bc); bc = vc; bl = vl;
                                bprof = ECHO_PROFILE_VARINT; blanes = 1;
                            } else free(vc);
                        }
                        enc = bc; enc_len = bl; profile = bprof; lanes = blanes;
                        goto have_encoding;
                    }
                    free(nc);
                }
                /* Pick the predictor variant from the already-computed
                 * 16 KB sample: printable text favours the text-tuned model,
                 * binary/structured data favours the default model. Encoding
                 * both variants would halve throughput for a ~1% gain. */
                aprm = auto_prune_mask(inlen, use_text, H);
                /* FLZ-first bounded path: when the overlap-LZ trial already
                 * compresses below 5% of raw, the predictor almost surely
                 * loses; run it bounded by the FLZ length so a losing
                 * predictor aborts instead of burning its full encode.
                 * A completed bounded encode is byte-identical to the
                 * unbounded one, so the chosen encoding never changes.
                 * Skipped for numeric-like streams, where delta/varint
                 * candidates are in play and FLZ essentially never wins. */
                uint8_t *fc0 = NULL; size_t fl0 = 0;
                int fl_consumed = 0;
                if (!autofast && !numeric_like)
                    fc0 = flz_autofast_trial(in, inlen, &fl0);
                /* PPM-lite prose candidate (lab): hashed order-6 PPM,
                 * 2^20 context entries + 8 MB pool, zero model bytes on
                 * the wire.  Trialled only on printable text, bounded by
                 * the best cheap candidate; the predictor encode below is
                 * bounded by it too, so a PPM win also caps the wasted
                 * predictor work (a completed bounded encode is
                 * byte-identical, and on abort PPM is provably smaller).
                 * Admission is strict-<: no corpus can regress. */
                uint8_t *ppm_enc = NULL; size_t ppm_len = 0;
                if (!autofast && use_text && inlen > 0) {
                    size_t pb = (fc0 && fl0 < inlen) ? fl0 : inlen;
                    size_t pl = 0;
                    uint8_t *pc = ppm_auto_try(in, inlen, pb, &pl);
                    if (pc) { ppm_enc = pc; ppm_len = pl; }
                }
                size_t hard_bound = ppm_len ? ppm_len : (size_t)-1;
                size_t l = 0;
                uint8_t *c = NULL;
                int bounded_done = 0;
                /* FAST-first cascade (lab): when the prefix gate
                 * predicts FAST beats the main predictor, run FAST
                 * first bounded by fl0/inlen and bound the main
                 * encode by min(fl0, fast_len) so a losing main
                 * aborts at fast_len instead of running to its full
                 * length after FAST already paid a full pass (the
                 * shipped order).  Completed bounded encodes are
                 * byte-identical, and candidate selection is the
                 * length minimum with shipped tie preferences
                 * (MAIN > FAST > fc0), so sizes cannot regress.
                 * The gate runs here once; step 9 below reuses the
                 * cached FAST payload instead of re-encoding. */
                uint8_t *fastc = NULL; size_t fastl = 0;
                int fast_done = 0, fast_gate_done = 0;
                if (!autofast && inlen > 16384) {
                    fast_gate_done = 1;
                    /* Continuation gate: MAIN prefix state is kept
                     * alive and finished below on gate-fail instead
                     * of re-encoding it in full (the FAST prefix
                     * encode is still discarded, as before).
                     * Prefix lengths are exact flushed lengths, so
                     * the verdict matches fast_prefix_better. */
                    size_t P = 8192, flen = 0, mlen = 0;
                    /* When the FLZ trial already crushes (<1% of
                     * input), the FAST prefix verdict cannot win
                     * (measured: FAST loses to FLZ by 1.4-12x on
                     * every such landscape file); skip its encode
                     * and take the gate-fail path directly. */
                    int skip_gate = (fc0 && fl0 * 100 < inlen);
                    if (!skip_gate) {
                        EchoPredictor fp;
                        echo_predictor_init(&fp);
                        echo_predictor_set_profile(&fp, ECHO_PROFILE_FAST);
                        uint8_t *ftmp = echo_encode(in, P, &flen, &fp);
                        free(ftmp);
                        echo_predictor_free(&fp);
                    }
                    EchoEncCont *mcont = NULL;
                    EchoPredictor tp;
                    int have_tp = 0;
                    if (use_text) {
                        mcont = txt_cont_begin(in, P, inlen, &mlen);
                    } else {
                        echo_predictor_init(&tp); have_tp = 1;
                        mcont = echo_encode_cont_begin(in, P, inlen, &tp, &mlen);
                    }
                    if (!skip_gate && mlen > flen + flen / 200 + 1) {
                        if (use_text) txt_cont_abandon(mcont);
                        else { echo_encode_cont_abandon(mcont); echo_predictor_free(&tp); }
                        if (predictor_ready) { echo_predictor_free(&p); predictor_ready = 0; }
                        size_t fast_bound = fc0 ? fl0 : inlen;
                        if (fast_bound > hard_bound) fast_bound = hard_bound;
                        EchoPredictor fp;
                        echo_predictor_init(&fp);
                        echo_predictor_set_profile(&fp, ECHO_PROFILE_FAST);
                        fastc = echo_encode_limit(in, inlen, &fastl, &fp, fast_bound);
                        echo_predictor_free(&fp);
                        if (fastc) fast_done = 1;
                        size_t main_bound = fast_bound;
                        if (fast_done && fastl < main_bound) main_bound = fastl;
                        if (main_bound > hard_bound) main_bound = hard_bound;
                        if (!use_text) { echo_predictor_init(&p); predictor_ready = 1; }
                        if (use_text) c = txt_encode_buf_limit(in, inlen, &l, main_bound);
                        else c = echo_encode_limit(in, inlen, &l, &p, main_bound);
                        if (c && l <= main_bound) {
                            if (fast_done && fastl < l) {
                                free(c);
                                enc = fastc; enc_len = fastl;
                                profile = ECHO_PROFILE_FAST; lanes = 1;
                                fastc = NULL;
                            } else {
                                enc = c; enc_len = l;
                                profile = use_text ? ECHO_PROFILE_TEXT : ECHO_PROFILE_MAX;
                            }
                            bounded_done = 1;
                        } else {
                            free(c); c = NULL;
                            if (fast_done && (!fc0 || fastl < fl0)) {
                                enc = fastc; enc_len = fastl;
                                profile = ECHO_PROFILE_FAST; lanes = 1;
                                fastc = NULL;
                                bounded_done = 1;
                            } else if (fc0) {
                                enc = fc0; enc_len = fl0;
                                profile = ECHO_PROFILE_LZ; lanes = 1;
                                fc0 = NULL; fl_consumed = 1;
                                bounded_done = 1;
                            }
                            /* else fall through: unbounded main below.
                             * The bounded encode left `p` partially advanced
                             * and the decoder always starts the frame fresh,
                             * so discard that prefix state first. */
                            if (!use_text) echo_predictor_reset(&p);
                        }
                    } else {
                        size_t clim = (fc0 && fl0 < inlen / 20) ? fl0 : (size_t)-1;
                        if (clim > hard_bound) clim = hard_bound;
                        if (use_text) c = txt_cont_finish(mcont, in + P, inlen - P, &l, clim);
                        else { c = echo_encode_cont_finish(mcont, in + P, inlen - P, &l, clim); echo_predictor_free(&tp); }
                        if (fc0 && fl0 < inlen / 20) {
                            if (c && l <= fl0) {
                                enc = c; enc_len = l;
                                profile = use_text ? ECHO_PROFILE_TEXT : ECHO_PROFILE_MAX;
                            } else {
                                free(c); c = NULL;
                                enc = fc0; enc_len = fl0;
                                profile = ECHO_PROFILE_LZ; lanes = 1;
                                fc0 = NULL; fl_consumed = 1;
                            }
                            bounded_done = 1;
                        } else if (!c && ppm_enc) {
                            /* The predictor could not beat the PPM trial:
                             * keep PPM (provably strictly smaller). */
                            enc = ppm_enc; enc_len = ppm_len;
                            profile = ECHO_PROFILE_PPMV2; lanes = 1;
                            ppm_enc = NULL;
                            bounded_done = 1;
                        } else {
                            enc = c; enc_len = l;
                            profile = use_text ? ECHO_PROFILE_TEXT : ECHO_PROFILE_MAX;
                            bounded_done = 1;
                        }
                    }
                }
                if (!bounded_done && fc0 && fl0 < inlen / 20) {
                    size_t lim = fl0 < hard_bound ? fl0 : hard_bound;
                    if (use_text) c = txt_encode_buf_limit(in, inlen, &l, lim);
                    else c = echo_encode_limit(in, inlen, &l, &p, lim);
                    if (c && l <= lim) {
                        enc = c; enc_len = l;
                        profile = use_text ? ECHO_PROFILE_TEXT : ECHO_PROFILE_MAX;
                    } else {
                        free(c); c = NULL;
                        enc = fc0; enc_len = fl0;
                        profile = ECHO_PROFILE_LZ; lanes = 1;
                        fc0 = NULL; fl_consumed = 1;
                    }
                    bounded_done = 1;
                }
                if (!bounded_done && (aprm & APR_MAIN_FULL) && enc) {
                    /* pruned: keep the encoding already admitted */
                } else if (!bounded_done) {
                    if (hard_bound != (size_t)-1) {
                        if (use_text) c = txt_encode_buf_limit(in, inlen, &l, hard_bound);
                        else c = echo_encode_limit(in, inlen, &l, &p, hard_bound);
                        if (c) {
                            enc = c; enc_len = l;
                            profile = use_text ? ECHO_PROFILE_TEXT : ECHO_PROFILE_MAX;
                        } else if (ppm_enc) {
                            enc = ppm_enc; enc_len = ppm_len;
                            profile = ECHO_PROFILE_PPMV2; lanes = 1;
                            ppm_enc = NULL;
                        }
                    } else {
                        if (use_text) { c = txt_encode_buf(in, inlen, &l); profile = ECHO_PROFILE_TEXT; }
                        else { c = echo_encode(in, inlen, &l, &p); profile = ECHO_PROFILE_MAX; }
                        enc = c; enc_len = l;
                    }
                }
                /* Unified PPM admission: strict-< only, so the chosen
                 * encoding can only shrink and ties keep the old one. */
                if (ppm_enc && ppm_len < enc_len) {
                    free(enc); enc = ppm_enc; enc_len = ppm_len;
                    profile = ECHO_PROFILE_PPMV2; lanes = 1;
                    ppm_enc = NULL;
                }
                free(ppm_enc);
                size_t nl = 0; unsigned nlanes = 1;
                /* Lane trials that exceed the predictor length abort early;
                 * the chosen encoding is unchanged. */
                uint8_t *n = (aprm & APR_NUM_AUTO) ? NULL
                    : echo_encode_numeric_auto_limit(in, inlen, &nl, &nlanes, enc_len);
                if (n && nl < enc_len) { free(enc); enc = n; enc_len = nl;
                                    profile = ECHO_PROFILE_NUMERIC; lanes = nlanes; }
                else free(n);
                if (numeric_like) {
                    size_t dl = 0;
                    uint8_t *dc = delta_max_encode_limit(in, inlen, &dl, enc_len);
                    if (dl && dl < enc_len) {
                        free(enc); enc = dc; enc_len = dl;
                        profile = ECHO_PROFILE_DELTA; lanes = 1;
                    } else free(dc);
                    size_t vl = 0;
                    uint8_t *vc = varint_max_encode_limit(in, inlen, &vl, enc_len);
                    if (vl && vl < enc_len) {
                        free(enc); enc = vc; enc_len = vl;
                        profile = ECHO_PROFILE_VARINT; lanes = 1;
                    } else free(vc);
                }
                /* LZ trial: the predictor wins on structured text, but on
                 * repetitive/grammar data a long-window LZ match beats
                 * the per-bit match model (tinydelim, source repeated).
                 * FLZ encode is ~100x faster than the predictor pass
                 * already paid for, so the trial is ~free. */
                if (!autofast && !fl_consumed) {
                    if (!fc0 && !(aprm & APR_FLZ_LATE)) fc0 = flz_autofast_trial(in, inlen, &fl0);
                    if (fc0 && fl0 < enc_len) {
                        free(enc); enc = fc0; enc_len = fl0;
                        profile = ECHO_PROFILE_LZ; lanes = 1;
                    } else free(fc0);
                    fc0 = NULL;
                } else free(fc0);
                if (inlen < enc_len) {
                    free(enc); enc = malloc(inlen ? inlen : 1);
                    if (inlen) memcpy(enc, in, inlen);
                    enc_len = inlen; profile = ECHO_PROFILE_RAW;
                }
                /* Small-input specialist (<=4 KiB): tuned cold start +
                 * faster mixer/flat adaptation.  Bounded by the current
                 * best length, so it can only replace the encoding when
                 * strictly smaller; otherwise byte-identical. */
                if (!autofast && inlen <= 4096) {
                    size_t sl = 0;
                    uint8_t *sc = sm_encode_buf_limit(in, inlen, &sl, enc_len);
                    if (sc && sl < enc_len) {
                        free(enc); enc = sc; enc_len = sl;
                        profile = ECHO_PROFILE_SMALL; lanes = 1;
                    } else free(sc);
                }
                /* FAST drop-mask trial (see fast_prefix_better):
                 * direct for <=16 KiB, prefix-gated above that (the
                 * cascade above already ran the gate for >16 KiB).
                 * Bounded by the current best length and admitted
                 * only when strictly smaller.  The main predictor
                 * is dead at this point (enc holds its output), so
                 * free it first: trial/gate predictors then reuse
                 * the same RSS instead of peaking alongside it. */
                if (!autofast && enc_len > 0 && fastc && fastl < enc_len) {
                    free(enc); enc = fastc; enc_len = fastl;
                    profile = ECHO_PROFILE_FAST; lanes = 1;
                    fastc = NULL;
                }
                if (!autofast && enc_len > 0 && !fast_done && !fast_gate_done &&
                    !(aprm & APR_FAST) &&
                    (inlen <= 16384 || fast_prefix_better(in, inlen, use_text))) {
                    if (predictor_ready) {
                        echo_predictor_free(&p);
                        predictor_ready = 0;
                    }
                    EchoPredictor fp;
                    echo_predictor_init(&fp);
                    echo_predictor_set_profile(&fp, ECHO_PROFILE_FAST);
                    size_t fl2 = 0;
                    uint8_t *fc2 = echo_encode_limit(in, inlen, &fl2, &fp, enc_len);
                    echo_predictor_free(&fp);
                    if (fc2 && fl2 < enc_len) {
                        free(enc); enc = fc2; enc_len = fl2;
                        profile = ECHO_PROFILE_FAST; lanes = 1;
                    } else free(fc2);
                }
                /* Record-grammar trial: the NCI profile re-keys five
                 * contexts to (previous line length, column, previous
                 * lines' same-column bytes).  Gated by a content feature
                 * (record_like: column agreement on the sample) and
                 * bounded by the current best, so it can only replace the
                 * encoding when strictly smaller; other files keep their
                 * exact bytes. */
                if (!autofast && enc_len > 0 && use_text &&
                    record_like(in, inlen)) {
                    if (predictor_ready) {
                        echo_predictor_free(&p);
                        predictor_ready = 0;
                    }
                    EchoPredictor np;
                    echo_predictor_init(&np);
                    echo_predictor_set_profile(&np, ECHO_PROFILE_NCI_SG);
                    size_t ncl = 0;
                    uint8_t *ncc = echo_encode_limit(in, inlen, &ncl, &np, enc_len);
                    echo_predictor_free(&np);
                    if (ncc && ncl < enc_len) {
                        free(enc); enc = ncc; enc_len = ncl;
                        profile = ECHO_PROFILE_NCI_SG; lanes = 1;
                    } else free(ncc);
                }
                /* Prism structured-data trial: reversible columnar
                 * transform of CSV / key=value log / JSONL records,
                 * coded by the NCI_SG backend.  Gated like the NCI trial
                 * and bounded by the current best; strict-< admission
                 * keeps every other file's bytes unchanged. */
                if (!autofast && enc_len > 0 && use_text &&
                    record_like(in, inlen)) {
                    size_t pl = 0;
                    uint8_t *pp = prism_try_encode(in, inlen, &pl, enc_len);
                    if (pp && pl + 8 < enc_len) {
                        free(enc); enc = pp; enc_len = pl;
                        profile = ECHO_PROFILE_PRISM; lanes = 1;
                    } else free(pp);
                }
                /* Cross-family text trial: the text CM is a different
                 * context set from MAX, and on some binary containers
                 * (Canterbury kennedy.xls, 17.6% printable - below random)
                 * it wins outright even though the file is not text-like,
                 * so no content gate can separate it from noise.  Gate on
                 * demonstrated compressibility instead, and admit
                 * strict-< only, so bytes can only improve. */
                if (!autofast && enc_len > 0 && !use_text &&
                    enc_len < inlen / 20) {
                    size_t tl = 0;
                    uint8_t *tc = txt_encode_buf_limit(in, inlen, &tl, enc_len);
                    if (tc && tl < enc_len) {
                        free(enc); enc = tc; enc_len = tl;
                        profile = ECHO_PROFILE_TEXT; lanes = 1;
                    } else free(tc);
                }
                /* Medium binary LZ trial: elzaf (fast-encode elza, same
                 * block codec 3 stream) can beat the CM on binary code
                 * with long cross-block repeats (Calgary obj2: 66,281 vs
                 * 71,737 B).  Gated to non-text, non-numeric inputs in
                 * [128 KiB, 512 KiB] whose zfast length is within 25% of
                 * the current best (LZ-friendly structure); strict-<
                 * admission keeps every other file byte-identical. */
                if (!autofast && !use_text && !numeric_like && enc_len > 0 &&
                    inlen >= 128u * 1024u && inlen <= 512u * 1024u) {
                    size_t zcap = ZF_compressBound(inlen);
                    uint8_t *zb = malloc(zcap ? zcap : 1);
                    size_t zl = zb ? ZF_compress(in, inlen, zb, zcap) : 0;
                    free(zb);
                    if (zl && zl <= enc_len + enc_len / 4) {
                        if (predictor_ready) {
                            echo_predictor_free(&p);
                            predictor_ready = 0;
                        }
                        size_t el = 0;
                        uint8_t *ec = block_encode(in, inlen, &el, 1u << 20,
                                                   0, 1, 2, 0);
                        if (ec && el < enc_len) {
                            free(enc); enc = ec; enc_len = el;
                            profile = ECHO_PROFILE_BLOCK; lanes = 1;
                        } else free(ec);
                    }
                }
                free(fastc);
            }
        have_encoding: ;
            /* Fixed-width lane delta trial: gated by the sample detector
             * and bounded by the current best, so it can only replace the
             * encoding when strictly smaller; other files stay byte-identical. */
            if (!autofast && !fw_text && enc && inlen >= FWDELTA_MIN_IN) {
                size_t fl = 0;
                uint8_t *fp = fwdelta_encode_best(in, inlen, enc_len, &fl);
                if (fp && fl < enc_len) {
                    free(enc); enc = fp; enc_len = fl;
                    profile = ECHO_PROFILE_FWDELTA; lanes = 1;
                } else free(fp);
            }
            /* Stride-transpose trial: only replaces the current best when
             * strictly smaller, so other files stay byte-identical. */
            if (!autofast && !mdl_fast && enc && inlen >= STRIDE_MIN_IN &&
                profile != ECHO_PROFILE_RAW) {
                size_t sl = 0;
                uint8_t *sp = stride_auto_try(in, inlen, enc_len, &sl);
                if (sp && sl < enc_len) {
                    free(enc); enc = sp; enc_len = sl;
                    profile = ECHO_PROFILE_STRIDE; lanes = 1;
                } else free(sp);
            }
            /* ZF5 trial: zstd -1-class LZ77 + static Huffman at >=200 MB/s
             * decode.  Only when the current best is a fast LZ / raw /
             * block candidate (the CM did not win) and the best is still
             * above inlen/4 (high-entropy-ish); bounded by the current
             * best, so strict-< admission keeps every other file
             * byte-identical. */
            if (!autofast && enc && inlen >= 65536 && inlen <= (16u << 20) &&
                enc_len > inlen / 4 &&
                (profile == ECHO_PROFILE_RAW || profile == ECHO_PROFILE_BLOCK ||
                 profile == ECHO_PROFILE_ZFAST || profile == ECHO_PROFILE_ZF4 ||
                 profile == ECHO_PROFILE_ZFCA || profile == 16u ||
                 profile == ECHO_PROFILE_LZ || profile == ECHO_PROFILE_LZS ||
                 profile == ECHO_PROFILE_LZSF || profile == ECHO_PROFILE_ADLZ ||
                 profile == ECHO_PROFILE_LOCAL)) {
                size_t zcap = ZF5_compressBound(inlen);
                uint8_t *zc = malloc(zcap ? zcap : 1);
                size_t zl = zc ? ZF5_compress(in, inlen, zc, zcap) : 0;
                if (zc && zl && zl < enc_len) {
                    free(enc); enc = zc; enc_len = zl;
                    profile = ECHO_PROFILE_ZF5; lanes = 1;
                } else free(zc);
            }
        } else if (profile == ECHO_PROFILE_NUMERIC) {
            enc = echo_encode_numeric_auto(in, inlen, &enc_len, &lanes);
        } else if (profile == ECHO_PROFILE_TEXT) {
            enc = txt_encode_buf(in, inlen, &enc_len);
        } else if (profile == ECHO_PROFILE_NEURAL) {
            enc = nn_encode_buf(in, inlen, &enc_len);
        } else if (profile == ECHO_PROFILE_LONG) {
            /* Long-range profile: PPM-lite and the long-range text CM
             * race; the smaller payload wins and the header lanes field
             * records which decoder to use (1 = long CM, 2 = PPM).  The
             * CM is bounded by the PPM length: a completed bounded encode
             * is byte-identical, and on abort PPM is provably smaller. */
            if (inlen == 0) { enc = malloc(1); enc_len = 0; profile = ECHO_PROFILE_RAW; }
            else {
                Ppm *pp = ppm_new(PPM_LITE_ORDER, ECHO_LONG_PPM_HASHBITS,
                                  (size_t)ECHO_LONG_PPM_POOL_MB << 20, 0);
                if (!pp) { fprintf(stderr, "ppm init failed\n"); return 1; }
                enc = ppm_encode(pp, in, inlen, &enc_len);
                ppm_free(pp);
                lanes = 2;
                size_t cl = 0;
                uint8_t *c = txt_encode_buf_long(in, inlen, &cl, enc_len);
                if (c && cl < enc_len) { free(enc); enc = c; enc_len = cl; lanes = 1; }
                else free(c);
            }
        } else if (profile == ECHO_PROFILE_SMALL) {
            enc = sm_encode_buf(in, inlen, &enc_len);
        } else if (profile == ECHO_PROFILE_PPM || profile == ECHO_PROFILE_PPMV2) {
            if (inlen == 0) { enc = malloc(1); enc_len = 0; profile = ECHO_PROFILE_RAW; }
            else {
                Ppm *pp = ppm_profile_new(profile, inlen);
                if (!pp) { fprintf(stderr, "ppm init failed\n"); return 1; }
                enc = ppm_encode(pp, in, inlen, &enc_len);
                ppm_free(pp);
            }
        } else if (profile == ECHO_PROFILE_PRISM) {
            size_t pl = 0;
            uint8_t *pp = prism_try_encode(in, inlen, &pl, 0);
            if (!pp && inlen >= 64) {
                /* Transform not applicable (binary, NUL bytes, or above
                 * the transform size cap): fall back to the NCI_SG
                 * backend directly instead of storing raw. */
                EchoPredictor bp;
                echo_predictor_init(&bp);
                echo_predictor_set_profile(&bp, ECHO_PROFILE_NCI_SG);
                enc = echo_encode(in, inlen, &enc_len, &bp);
                echo_predictor_free(&bp);
                profile = ECHO_PROFILE_NCI_SG;
                lanes = 1;
            } else if (!pp || pl + 16 >= inlen) {
                free(pp);
                enc = malloc(inlen ? inlen : 1);
                if (inlen) memcpy(enc, in, inlen);
                enc_len = inlen;
                profile = ECHO_PROFILE_RAW;
            } else {
                enc = pp;
                enc_len = pl;
                lanes = 1;
            }
        } else {
            enc = echo_encode(in, inlen, &enc_len, &p);
        }
        /* Incompressible guard for the plain predictor-family profiles.
         * The auto path already falls back to raw, but an explicit profile
         * could otherwise EXPAND the input (measured: max on 10 MiB of
         * urandom gives +28,497 B after 38 s).  Only these profiles own a
         * plain malloc'd enc buffer at this point; lanes stay 1. */
        if ((profile == ECHO_PROFILE_MAX || profile == ECHO_PROFILE_FAST ||
             profile == ECHO_PROFILE_LITE || profile == ECHO_PROFILE_TEXT ||
             profile == ECHO_PROFILE_NEURAL ||
             profile == ECHO_PROFILE_SMALL || profile == ECHO_PROFILE_LONG ||
             profile == ECHO_PROFILE_NCI ||
             profile == ECHO_PROFILE_NCI_SG ||
             profile == ECHO_PROFILE_FASTREC ||
             profile == ECHO_PROFILE_FASTREC2 ||
             profile == ECHO_PROFILE_BIN) && inlen < enc_len) {
            free(enc);
            enc = malloc(inlen ? inlen : 1);
            if (inlen) memcpy(enc, in, inlen);
            enc_len = inlen;
            profile = ECHO_PROFILE_RAW;
        }
        /* Executable-filter container: [filter id][base profile][payload].
         * Only payloads whose decoder the filter can invert are wrapped;
         * a raw fallback keeps the original unfiltered bytes. */
        if (bcj_filter != BCJ_FILTER_NONE) {
            if (profile == ECHO_PROFILE_MAX || profile == ECHO_PROFILE_FAST ||
                profile == ECHO_PROFILE_LITE || profile == ECHO_PROFILE_ZFAST ||
                profile == ECHO_PROFILE_BIN || profile == ECHO_PROFILE_BLOCK ||
                profile == ECHO_PROFILE_ZF5 ||
                profile == ECHO_PROFILE_AURORA6 || profile == ECHO_PROFILE_AURORA6X) {
                uint8_t *w = malloc(enc_len + 2);
                if (!w) { fprintf(stderr, "oom\n"); return 1; }
                w[0] = (uint8_t)bcj_filter;
                w[1] = (uint8_t)profile;
                memcpy(w + 2, enc, enc_len);
                free(enc);
                enc = w;
                enc_len += 2;
                profile = ECHO_PROFILE_BCJ;
            } else if (profile == ECHO_PROFILE_RAW && bcj_orig) {
                free(enc);
                enc = malloc(inlen ? inlen : 1);
                if (inlen) memcpy(enc, bcj_orig, inlen);
                enc_len = inlen;
            }
        }
        double secs = now_s() - t0;
        clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ec1);
        double ecpu = (ec1.tv_sec - ec0.tv_sec) + (ec1.tv_nsec - ec0.tv_nsec) * 1e-9;
        uint8_t *out;
        size_t out_len;
        if (profile == ECHO_PROFILE_RAW) {
            /* Compact raw frames.  Profiles 20..31 are reserved, so
             * 0xA0..0xFF are distinguished from 8-byte headers by
             * embedded-length consistency (see decoder):
             *   0xA0..0xFE  payload length 1..95, bytes follow immediately
             *   0xFF        LEB128 length, then payload
             * Saves 7 bytes on the smallest messages and 4 on incompressible
             * data. */
            if (inlen >= 1 && inlen <= 95) {
                out_len = 1 + inlen;
                out = malloc(out_len);
                out[0] = (uint8_t)(0x9F + inlen);
                memcpy(out + 1, enc, inlen);
            } else {
                uint8_t vh[10];
                size_t vn = put_varint(vh, (uint64_t)inlen);
                out_len = 1 + vn + enc_len;
                out = malloc(out_len ? out_len : 1);
                out[0] = 0xFF;
                memcpy(out + 1, vh, vn);
                if (enc_len) memcpy(out + 1 + vn, enc, enc_len);
            }
        } else if (turbo_inplace) {
            /* compact header when it is smaller (and unambiguous) */
            uint8_t vh0[10];
            size_t vn0 = put_varint(vh0, (uint64_t)inlen);
            size_t chdr = 1 + vn0 + 1;
            uint8_t marker = (uint8_t)(0xB0u | (uint8_t)(lanes - 1));
            if (chdr < 8 && chdr + enc_len != (size_t)(marker - 0x9Eu)) {
                out = enc - chdr;
                out_len = enc_len + chdr;
                out[0] = marker;
                memcpy(out + 1, vh0, vn0);
                out[1 + vn0] = (uint8_t)profile;
            } else {
                out = enc - 8;
                out_len = enc_len + 8;
                put_u64be(out, (uint64_t)inlen | ((uint64_t)(profile & 31) << 59) |
                              ((uint64_t)(lanes - 1) << 57));
            }
        } else {
            uint8_t vh0[10];
            size_t vn0 = put_varint(vh0, (uint64_t)inlen);
            size_t chdr = 1 + vn0 + 1;
            uint8_t marker = (uint8_t)(0xB0u | (uint8_t)(lanes - 1));
            /* The block profile must always use the compact container: an
             * 8-byte header with profile 22 starts with 0xB0..0xB7, which
             * the decoder recognises as a compact-container marker. */
            int must_compact = profile > 31;
            int ambig = chdr + enc_len == (size_t)(marker - 0x9Eu);
            if ((must_compact || ((chdr < 8 || profile == ECHO_PROFILE_BLOCK ||
                 profile == ECHO_PROFILE_ZFBLK) && !ambig))) {
                /* A compact stream whose total length equals marker-0x9E+1
                 * would be read as a raw frame, so pad it by one byte
                 * (the decoder never consumes the trailing zero). */
                size_t pad = ambig ? 1 : 0;
                out_len = enc_len + chdr + pad;
                out = malloc(out_len);
                out[0] = marker;
                memcpy(out + 1, vh0, vn0);
                out[1 + vn0] = (uint8_t)profile;
                memcpy(out + chdr, enc, enc_len);
                if (pad) out[out_len - 1] = 0;
            } else {
                out_len = enc_len + 8;
                out = malloc(out_len);
                put_u64be(out, (uint64_t)inlen | ((uint64_t)(profile & 31) << 59) |
                              ((uint64_t)(lanes - 1) << 57));
                memcpy(out + 8, enc, enc_len);
            }
        }
        write_file(argv[3], out, out_len);
        fprintf(stderr, "in=%zu enc=%zu ratio=%.3f time=%.3fs (%.2f MB/s)\n",
                inlen, out_len,
                inlen ? (double)out_len / inlen : 0.0,
                secs, inlen && secs ? inlen / secs / 1e6 : 0.0);
        if (getenv("ECHO_CPU_TIME"))
            fprintf(stderr, "wall=%.6fs cpu=%.6fs\n", secs, ecpu);
        if (turbo_inplace) free(enc - 8);
        else { free(out); free(enc); }
        free(in);
        free(bcj_orig);
        if (predictor_ready) echo_predictor_free(&p);
        return 0;
    }

    /* ---- Streaming protocol demo: split stdin into messages. ---- */
    if (argc >= 2 && strcmp(argv[1], "senc") == 0) {
        size_t msgsize = (argc >= 3) ? (size_t)strtoul(argv[2], NULL, 10) : 1024;
        EchoProfile prof = ECHO_PROFILE_COMPACT;
        uint32_t sync = 0;
        for (int i = 3; i < argc; i++) {
            if (strcmp(argv[i], "robust") == 0) prof = ECHO_PROFILE_ROBUST;
            else if (strcmp(argv[i], "sync") == 0 && i + 1 < argc)
                sync = (uint32_t)strtoul(argv[++i], NULL, 10);
        }
        if (msgsize == 0) msgsize = 1024;

        EchoBuf in; echo_buf_init(&in);
        uint8_t tmp[65536];
        size_t n;
        while ((n = fread(tmp, 1, sizeof(tmp), stdin)) > 0) echo_buf_append(&in, tmp, n);

        EchoStreamEncoder enc;
        echo_stream_enc_init(&enc, prof, sync);
        EchoBuf out; echo_buf_init(&out);
        double t0 = now_s();
        if (in.len == 0) {
            echo_stream_encode(&enc, (const uint8_t *)"", 0, &out);
        } else {
            for (size_t off = 0; off < in.len; off += msgsize) {
                size_t m = in.len - off;
                if (m > msgsize) m = msgsize;
                echo_stream_encode(&enc, in.data + off, m, &out);
            }
        }
        double secs = now_s() - t0;
        if (out.len) fwrite(out.data, 1, out.len, stdout);
        fprintf(stderr, "stream: %zu bytes in %u frames -> %zu bytes "
                "(%.3f) time=%.3fs\n", in.len, enc.frames, out.len,
                in.len ? (double)out.len / in.len : 0.0, secs);
        echo_buf_free(&in); echo_buf_free(&out);
        echo_stream_enc_free(&enc);
        return 0;
    }

    if (argc >= 2 && strcmp(argv[1], "sdec") == 0) {
        EchoProfile prof = ECHO_PROFILE_COMPACT;
        for (int i = 2; i < argc; i++)
            if (strcmp(argv[i], "robust") == 0) prof = ECHO_PROFILE_ROBUST;

        EchoBuf in; echo_buf_init(&in);
        uint8_t tmp[65536];
        size_t n;
        while ((n = fread(tmp, 1, sizeof(tmp), stdin)) > 0) echo_buf_append(&in, tmp, n);

        EchoStreamDecoder dec;
        echo_stream_dec_init(&dec, prof);
        EchoBuf out; echo_buf_init(&out);
        size_t off = 0;
        unsigned ok = 0, bad = 0;
        double t0 = now_s();
        while (off < in.len) {
            size_t flen = 0;
            EchoStatus st = echo_frame_length(in.data + off, in.len - off, prof, &flen);
            if (st != ECHO_OK || flen == 0) { bad++; break; }
            size_t used = 0;
            st = echo_stream_decode(&dec, in.data + off, flen, &out, &used);
            if (st == ECHO_OK) ok++; else bad++;
            off += flen;
        }
        double secs = now_s() - t0;
        if (out.len) fwrite(out.data, 1, out.len, stdout);
        fprintf(stderr, "stream: %u frames ok, %u bad -> %zu bytes time=%.3fs\n",
                ok, bad, out.len, secs);
        echo_buf_free(&in); echo_buf_free(&out);
        echo_stream_dec_free(&dec);
        return 0;
    }

    /* ---- Parallel block Echo (threads) ---- */
    if (argc >= 4 && strcmp(argv[1], "encecho") == 0) {
        int threads = argc >= 5 ? (int)strtoul(argv[4], NULL, 10) : 4;
        unsigned ep = argc >= 6 ? (unsigned)strtoul(argv[5], NULL, 10) : ECHO_PROFILE_LITE;
        if (ep > 255) { fprintf(stderr, "pecho profile out of range\n"); return 1; }
        g_pecho_profile = ep;
        size_t inlen;
        uint8_t *in = read_file(argv[2], &inlen);
        size_t ol = 0;
        uint8_t *out = pecho_encode(in, inlen, &ol, threads);
        if (!out) { fprintf(stderr, "pecho encode failed\n"); return 1; }
        write_file(argv[3], out, ol);
        fprintf(stderr, "in=%zu enc=%zu threads=%d ratio=%.3f\n",
                inlen, ol, threads, inlen ? (double)ol / inlen : 0.0);
        free(out); free(in);
        return 0;
    }
    if (argc == 4 && strcmp(argv[1], "dececho") == 0) {
        size_t inlen;
        uint8_t *f = read_file(argv[2], &inlen);
        size_t ol = 0;
        uint8_t *out = pecho_decode(f, inlen, &ol);
        if (!out) { fprintf(stderr, "pecho decode failed\n"); return 1; }
        write_file(argv[3], out, ol);
        fprintf(stderr, "out=%zu\n", ol);
        free(out); free(f);
        return 0;
    }

    /* ---- Parallel stateless LZ (threads) ---- */
    if (argc >= 4 && strcmp(argv[1], "encplz") == 0) {
        int threads = argc >= 5 ? (int)strtoul(argv[4], NULL, 10) : 4;
        size_t inlen;
        uint8_t *in = read_file(argv[2], &inlen);
        size_t ol = 0;
        uint8_t *out = plz_encode(in, inlen, &ol, threads);
        if (!out) { fprintf(stderr, "plz encode failed\n"); return 1; }
        uint8_t *f = malloc(ol + 1);
        f[0] = (uint8_t)threads;
        memcpy(f + 1, out, ol);
        write_file(argv[3], f, ol + 1);
        fprintf(stderr, "in=%zu enc=%zu threads=%d ratio=%.3f\n",
                inlen, ol + 1, threads, inlen ? (double)(ol+1)/inlen : 0.0);
        free(f); free(out); free(in);
        return 0;
    }
    if (argc == 4 && strcmp(argv[1], "decplz") == 0) {
        size_t inlen;
        uint8_t *f = read_file(argv[2], &inlen);
        if (inlen < 2) { fprintf(stderr, "too short\n"); return 1; }
        size_t ol = 0;
        uint8_t *out = plz_decode(f + 1, inlen - 1, &ol);
        if (!out) { fprintf(stderr, "plz decode failed\n"); return 1; }
        write_file(argv[3], out, ol);
        fprintf(stderr, "out=%zu\n", ol);
        free(out); free(f);
        return 0;
    }

    /* ---- Parallel turbo (threads) ---- */
    if (argc >= 4 && strcmp(argv[1], "encpt") == 0) {
        int threads = argc >= 5 ? (int)strtoul(argv[4], NULL, 10) : 4;
        size_t inlen;
        uint8_t *in = read_file(argv[2], &inlen);
        size_t ol = 0;
        uint8_t *out = pturbo_encode(in, inlen, &ol, threads);
        if (!out) { fprintf(stderr, "pturbo encode failed\n"); return 1; }
        write_file(argv[3], out, ol);
        fprintf(stderr, "in=%zu enc=%zu threads=%d ratio=%.3f\n",
                inlen, ol, threads, inlen ? (double)ol / inlen : 0.0);
        free(out); free(in);
        return 0;
    }
    if (argc == 4 && strcmp(argv[1], "decpt") == 0) {
        size_t inlen;
        uint8_t *in = read_file(argv[2], &inlen);
        size_t ol = 0;
        uint8_t *out = pturbo_decode(in, inlen, &ol);
        if (!out) { fprintf(stderr, "pturbo decode failed\n"); return 1; }
        write_file(argv[3], out, ol);
        fprintf(stderr, "out=%zu\n", ol);
        free(out); free(in);
        return 0;
    }

    /* ---- ESP/2 multi-stream session demo. ---- */
    if (argc >= 2 && (strcmp(argv[1], "senc2") == 0 ||
                      strcmp(argv[1], "senc3") == 0)) {
        size_t msgsize = (argc >= 3) ? (size_t)strtoul(argv[2], NULL, 10) : 512;
        if (!msgsize) msgsize = 512;
        unsigned profile = ECHO_PROFILE_MAX;
        uint32_t sync = 0, digest = 0, fec = 0, fec_compact = 0, fec_q = 0;
        uint32_t fecma_pm = 0; int fecma = 0, chdr = 0, smart = 0;
        int v5 = (argv[1][4] == '3');
        int nstreams = 4;
        for (int i = 3; i < argc; i++) {
            if (strcmp(argv[i], "fast") == 0) profile = ECHO_PROFILE_FAST;
            else if (strcmp(argv[i], "fastrec") == 0) profile = ECHO_PROFILE_FASTREC;
            else if (strcmp(argv[i], "fastrec2") == 0) profile = ECHO_PROFILE_FASTREC2;
            else if (strcmp(argv[i], "lite") == 0) profile = ECHO_PROFILE_LITE;
            else if (strcmp(argv[i], "numeric") == 0) profile = ECHO_PROFILE_NUMERIC;
            else if (strcmp(argv[i], "byte") == 0) profile = ECHO_PROFILE_BYTE;
            else if (strcmp(argv[i], "smart") == 0) smart = 1;
            else if (strcmp(argv[i], "sync") == 0 && i + 1 < argc)
                sync = (uint32_t)strtoul(argv[++i], NULL, 10);
            else if (strcmp(argv[i], "digest") == 0 && i + 1 < argc)
                digest = (uint32_t)strtoul(argv[++i], NULL, 10);
            else if (strcmp(argv[i], "streams") == 0 && i + 1 < argc)
                nstreams = (int)strtoul(argv[++i], NULL, 10);
            else if (strcmp(argv[i], "fec") == 0 && i + 1 < argc)
                fec = (uint32_t)strtoul(argv[++i], NULL, 10);
            else if (strcmp(argv[i], "fecm") == 0 && i + 1 < argc)
                fec = (uint32_t)strtoul(argv[++i], NULL, 10), fec_compact = 1;
            else if (strcmp(argv[i], "fecq") == 0 && i + 1 < argc)
                fec = (uint32_t)strtoul(argv[++i], NULL, 10), fec_q = 1;
            else if (strcmp(argv[i], "fecma") == 0 && i + 1 < argc)
                fecma = 1, fecma_pm = (uint32_t)strtoul(argv[++i], NULL, 10);
            else if (strcmp(argv[i], "chdr") == 0) {
                chdr = 1;
                v5 = 0;
            } else if (strcmp(argv[i], "chdr4") == 0) {
                chdr = 2;
                v5 = 0;
            } else if (strcmp(argv[i], "chdr5") == 0 || strcmp(argv[i], "v5") == 0)
                v5 = 1;
        }
        /* Adaptive FEC: expected loss (permille) -> (mode, group).
         * Base mapping from the sync-50 seg-eff sweep (seeds 1-25):
         * <=10 fecm16, 11-24 fecm12, 25-34 fecm8, >=35 fecq8.
         * Generalized by the msgsize x sync sweep (64/512/4096 x
         * 10/50/200, seeds 1-15 + 25-seed confirmations): exact
         * measured (msgsize,sync) cells override the base mapping
         * only where paired-seed seg-eff gains are significant
         * (see SPEC.md); all other combos keep the base mapping.
         * Explicit fec/fecm/fecq tokens take precedence. */
        if (fecma && !fec && !fec_compact && !fec_q) {
            /* sync==0 cells (seeds 16-100 sweep): no sync frames
             * to resync from, so two-loss repair (fecq) dominates
             * at far lower rates than the sync>=10 bands. */
            if (sync == 0 && msgsize == 512 && fecma_pm >= 30) { fec = 8; fec_q = 1; }
            else if (sync == 0 && msgsize == 512 && fecma_pm >= 10) { fec = 16; fec_q = 1; }
            else if (sync == 0 && msgsize == 4096 && fecma_pm >= 20 && fecma_pm < 30) { fec = 16; fec_q = 1; }
            else if (sync == 0 && msgsize == 64 && fecma_pm >= 5 && fecma_pm < 20) { fec = 16; fec_q = 1; }
            else if (sync == 0 && msgsize == 128 && fecma_pm >= 20) { fec = 8; fec_q = 1; }
            else if (sync == 0 && msgsize == 128 && fecma_pm >= 5) { fec = 16; fec_q = 1; }
            else if (sync == 0 && msgsize == 256 && fecma_pm >= 30) { fec = 8; fec_q = 1; }
            else if (sync == 0 && msgsize == 256 && fecma_pm >= 10) { fec = 16; fec_q = 1; }
            else if (sync == 0 && msgsize == 1024 && fecma_pm >= 20 && fecma_pm < 35) { fec = 16; fec_q = 1; }
            else if (sync == 0 && msgsize == 2048 && fecma_pm >= 20 && fecma_pm < 35) { fec = 16; fec_q = 1; }
            else if (msgsize == 64 && sync == 10 && fecma_pm >= 20) { fec = 4; fec_compact = 1; }
            else if ((msgsize == 128 || msgsize == 256 || msgsize == 512 || msgsize == 1024 || msgsize == 2048) && sync == 10 && fecma_pm >= 35) { fec = 4; fec_compact = 1; }
            else if (msgsize == 64 && fecma_pm >= 20) { fec = 8; fec_q = 1; }
            else if (msgsize == 64 && sync == 10 && fecma_pm >= 10) { fec = 8; fec_compact = 1; }
            else if (msgsize == 64 && sync == 50 && fecma_pm >= 10) { fec = 8; fec_compact = 1; }
            else if (msgsize == 512 && sync == 200 && fecma_pm >= 30) { fec = 8; fec_q = 1; }
            else if (msgsize == 512 && sync == 200 && fecma_pm >= 20) { fec = 16; fec_q = 1; }
            else if ((msgsize == 128 || msgsize == 256 || msgsize == 1024 || msgsize == 2048) && sync == 200 && fecma_pm >= 20 && fecma_pm < 35) { fec = 16; fec_q = 1; }
            else if (msgsize == 4096 && sync == 50 && fecma_pm >= 25 && fecma_pm < 35) { fec = 16; fec_q = 1; }
            else if (msgsize == 4096 && sync == 200 && fecma_pm >= 20 && fecma_pm < 30) { fec = 16; fec_q = 1; }
            else if (msgsize == 4096 && sync == 10 && fecma_pm >= 25) { fec = 8; fec_compact = 1; }
            else if (msgsize == 4096 && sync == 10 && fecma_pm >= 11) { fec = 16; fec_compact = 1; }
            else if (fecma_pm >= 35) { fec = 8; fec_q = 1; }
            else if (fecma_pm >= 25) { fec = 8; fec_compact = 1; }
            else if (fecma_pm >= 11) { fec = 12; fec_compact = 1; }
            else { fec = 16; fec_compact = 1; }
        }
        if (nstreams < 1 || nstreams > 65535) nstreams = 4;

        EchoSessionEncoder s;
        echo_session_enc_init(&s, ECHO_PROFILE_COMPACT, profile, sync, digest);
        echo_session_enc_set_fec(&s, fec);
        echo_session_enc_set_fec_compact(&s, (int)fec_compact);
        echo_session_enc_set_fec_q(&s, (int)fec_q);
        if (v5) echo_session_enc_set_v5(&s, (uint32_t)nstreams);
        else echo_session_enc_set_compact_hdr(&s, chdr);
        echo_session_enc_set_perframe(&s, smart);
        EchoBuf out; echo_buf_init(&out);
        uint8_t *msg = malloc(msgsize);
        if (!msg) { fprintf(stderr, "out of memory\n"); return 1; }
        double t0 = now_s();
        size_t total_in = 0, total_out = 0;
        uint32_t i = 0;
        for (;;) {
            size_t m = 0;
            while (m < msgsize) {
                size_t n = fread(msg + m, 1, msgsize - m, stdin);
                if (n == 0) break;
                m += n;
            }
            if (m == 0) {
                if (total_in == 0) {
                    echo_session_send(&s, 0, (const uint8_t *)"", 0, &out);
                    if (out.len) {
                        fwrite(out.data, 1, out.len, stdout);
                        fflush(stdout);
                        total_out += out.len;
                        echo_buf_clear(&out);
                    }
                }
                break;
            }
            total_in += m;
            size_t before = out.len;
            echo_session_send(&s, (uint16_t)(i % (unsigned)nstreams), msg, m, &out);
            i++;
            if (out.len > before) {
                fwrite(out.data + before, 1, out.len - before, stdout);
                fflush(stdout);
                total_out += out.len - before;
            }
            echo_buf_clear(&out);
            if (m < msgsize) break;
        }
        echo_session_enc_flush_parity(&s, &out);
        if (out.len) {
            fwrite(out.data, 1, out.len, stdout);
            fflush(stdout);
            total_out += out.len;
        }
        double secs = now_s() - t0;
        fprintf(stderr, "session: %zu bytes in %u frames / %d streams -> %zu "
                "(%.3f) profile=%u fec=%u time=%.3fs\n",
                total_in, s.frames, nstreams, total_out,
                total_in ? (double)total_out / total_in : 0.0, profile, fec, secs);
        if (smart)
            fprintf(stderr, "perframe: cm=%u zfast=%u raw=%u cm-regret=%llu\n",
                    s.pf_cm, s.pf_zf, s.pf_raw,
                    (unsigned long long)s.pf_regret);
        free(msg); echo_buf_free(&out); echo_session_enc_free(&s);
        return 0;
    }

    if (argc >= 2 && (strcmp(argv[1], "sdec2") == 0 ||
                      strcmp(argv[1], "sdec3") == 0)) {
        EchoSessionDecoder s;
        echo_session_dec_init(&s, ECHO_PROFILE_COMPACT);
        EchoBuf out; echo_buf_init(&out);
        EchoBuf in; echo_buf_init(&in);
        uint8_t rbuf[65536];
        size_t off = 0, total_out = 0;
        unsigned ok = 0, bad = 0;
        int eof = 0, stop = 0;
        double t0 = now_s();
        while (!eof && !stop) {
            size_t n = fread(rbuf, 1, sizeof(rbuf), stdin);
            if (n > 0) echo_buf_append(&in, rbuf, n);
            if (n < sizeof(rbuf)) eof = 1;
            for (;;) {
                size_t avail = in.len - off;
                if (avail == 0) break;
                size_t flen = 0;
                EchoStatus st = echo_session_frame_length(in.data + off, avail, &flen);
                if (st == ECHO_ERR_TRUNCATED) {
                    if (!eof) break;
                    bad++;
                    off = in.len;
                    break;
                }
                if (st != ECHO_OK || flen == 0) { bad++; stop = 1; break; }
                if (avail < flen) {
                    if (!eof) break;
                    bad++;
                    off = in.len;
                    break;
                }
                size_t before = out.len;
                st = echo_session_recv(&s, in.data + off, flen, &out, NULL);
                if (st == ECHO_OK) ok++; else bad++;
                EchoStatus fs;
                while ((fs = echo_session_flush(&s, &out, NULL)) == ECHO_OK) ok++;
                if (fs != ECHO_OK && fs != ECHO_ERR_WAIT) bad++;
                if (out.len > before) {
                    fwrite(out.data + before, 1, out.len - before, stdout);
                    fflush(stdout);
                    total_out += out.len - before;
                }
                echo_buf_clear(&out);
                off += flen;
            }
            if (off > 0) {
                if (off == in.len) { in.len = 0; off = 0; }
                else {
                    memmove(in.data, in.data + off, in.len - off);
                    in.len -= off;
                    off = 0;
                }
            }
        }
        double secs = now_s() - t0;
        fprintf(stderr, "session: %u frames ok, %u bad -> %zu bytes time=%.3fs\n",
                ok, bad, total_out, secs);
        echo_buf_free(&in); echo_buf_free(&out); echo_session_dec_free(&s);
        return 0;
    }

    if (argc >= 4 && argc <= 5 && strcmp(argv[1], "dec") == 0) {
        size_t inlen;
        uint8_t *in = read_file(argv[2], &inlen);
        if (inlen < 1) { fprintf(stderr, "file too short\n"); return 1; }
        /* Pad the input with zeroes: a corrupted/truncated payload must not
         * make a decoder read past the allocation (the format has no
         * checksum for every profile; a 1-byte CM payload segfaulted the
         * range-coder init).  Reads beyond inlen now see zeroes. */
        {
            uint8_t *pin = realloc(in, inlen + 64);
            if (!pin) { free(in); fprintf(stderr, "out of memory\n"); return 1; }
            memset(pin + inlen, 0, 64);
            in = pin;
        }
        /* Optional 5th argument: decode threads for the independent-block
         * container (v2).  Ignored by every other profile; default 1 keeps
         * the sequential path. */
        int dec_threads = 1;
        if (argc == 5) {
            dec_threads = (int)strtoul(argv[4], NULL, 10);
            if (dec_threads < 1) dec_threads = 1;
            if (dec_threads > 64) dec_threads = 64;
        }
        /* Compact raw frames are recognised by embedded-length
         * consistency: a genuine compact frame is exactly 1+len bytes,
         * while an 8-byte-header frame with profile >= 20 (top byte
         * >= 0xA0, e.g. SMALL=20) is always longer.  Inconsistent
         * >=0xA0 files that are not profile-20 headers keep the old
         * bad-frame error. */
        int compact_raw = 0;
        int compact_container = 0;
        if (inlen >= 4 && in[0] >= 0xB0 && in[0] <= 0xB3 &&
            (uint64_t)(in[0] - 0x9F) != (uint64_t)(inlen - 1))
            compact_container = 1;
        else if (in[0] == 0xFF) compact_raw = 1;
        else if (in[0] >= 0xA0 &&
                 (uint64_t)(in[0] - 0x9F) == (uint64_t)(inlen - 1))
            compact_raw = 1;
        /* Any remaining byte >= 0xA0 is an 8-byte header: the compact
         * container is skipped when its total length would collide with
         * the raw marker length (18 = 0xB0 - 0x9E), and profiles 20..31
         * all start the big-endian header with (profile << 3) | top
         * length bits.  Validating the parsed header below (length
         * bound, per-profile payload checks) rejects corrupt files. */
        if (compact_raw) {
            /* Compact raw frame (see encoder). */
            uint64_t orig;
            size_t vn;
            if (in[0] == 0xFF) {
                if (get_varint(in + 1, inlen - 1, &orig, &vn) != 0 ||
                    orig != (uint64_t)(inlen - 1 - vn)) {
                    fprintf(stderr, "bad raw frame\n");
                    return 1;
                }
                vn += 1;   /* marker byte */
            } else {
                orig = (uint64_t)(in[0] - 0x9F);
                vn = 1;
                if (orig != (uint64_t)(inlen - vn)) {
                    fprintf(stderr, "bad raw frame\n");
                    return 1;
                }
            }
            double t0 = now_s();
            size_t outlen = (size_t)orig;
            uint8_t *out = malloc(outlen ? outlen : 1);
            if (outlen) memcpy(out, in + vn, outlen);
            double secs = now_s() - t0;
            write_file(argv[3], out, outlen);
            fprintf(stderr, "out=%zu time=%.3fs (%.2f MB/s)\n",
                    outlen, secs, outlen && secs ? outlen / secs / 1e6 : 0.0);
            free(out); free(in);
            return 0;
        }
        if (!compact_container && inlen < 8) { fprintf(stderr, "file too short\n"); return 1; }
        uint64_t orig;
        unsigned profile, lanes;
        size_t hdr_len;
        if (compact_container) {
            size_t vn = 0;
            if (get_varint(in + 1, inlen - 1, &orig, &vn)) { fprintf(stderr, "bad compact header\n"); return 1; }
            if (1 + vn >= inlen) { fprintf(stderr, "bad compact header\n"); return 1; }
            profile = in[1 + vn];
            lanes = (unsigned)(in[0] & 3) + 1;
            hdr_len = 1 + vn + 1;
        } else {
            uint64_t hdr = get_u64be(in);
            orig = hdr & ((1ULL << 57) - 1);
            profile = (unsigned)((hdr >> 59) & 31);
            lanes = (unsigned)((hdr >> 57) & 3) + 1;
            hdr_len = 8;
        }
        /* Executable-filter container: [filter id][base profile] prefix. */
        int bcj_filter = 0;
        if (profile == ECHO_PROFILE_BCJ) {
            if (inlen < hdr_len + 2) { fprintf(stderr, "bad bcj frame\n"); return 1; }
            bcj_filter = in[hdr_len];
            profile = in[hdr_len + 1];
            hdr_len += 2;
            if (bcj_filter < BCJ_FILTER_X86 || bcj_filter > BCJ_FILTER_MAX ||
                !(profile == ECHO_PROFILE_MAX || profile == ECHO_PROFILE_FAST ||
                  profile == ECHO_PROFILE_LITE || profile == ECHO_PROFILE_ZFAST ||
                  profile == ECHO_PROFILE_BIN || profile == ECHO_PROFILE_BLOCK ||
                  profile == ECHO_PROFILE_ZF5 ||
                  profile == ECHO_PROFILE_AURORA6 || profile == ECHO_PROFILE_AURORA6X)) {
                fprintf(stderr, "bad bcj frame\n");
                return 1;
            }
        }
        /* A corrupted header must not drive a huge allocation: no real
         * frame expands by more than ~2^20x (the most repetitive corpus is
         * ~2.2e4x), so reject anything beyond that instead of paying a
         * failed multi-TB malloc (which aborted before this check). */
        if (orig > ((uint64_t)inlen << 20) + (1u << 20)) {
            fprintf(stderr, "bad frame length\n");
            return 1;
        }
        if (orig > (64u << 20)) {
            uint64_t avail = mem_available_bytes();
            if (avail && orig > (avail >> 1)) {
                fprintf(stderr, "frame too large for memory\n");
                return 1;
            }
        }
#if defined(__GLIBC__)
        /* Same small-input allocator pin as the encode branch: without it
         * glibc raises its mmap threshold after the first freed dense
         * table and later trial tables come from the heap and stay
         * resident.  Output is unaffected. */
        if (orig <= 65536) mallopt(M_MMAP_THRESHOLD, 16 * 1024);
#endif
        int need_predictor = !(profile == ECHO_PROFILE_NUMERIC || profile == ECHO_PROFILE_RAW ||
            profile == ECHO_PROFILE_BYTE || profile == ECHO_PROFILE_LZ ||
            profile == ECHO_PROFILE_LZS || profile == ECHO_PROFILE_LZSF ||
            profile == ECHO_PROFILE_ADLZ || profile == ECHO_PROFILE_TEXT ||
            profile == ECHO_PROFILE_NEURAL ||
            profile == ECHO_PROFILE_SMALL || profile == ECHO_PROFILE_LONG ||
            profile == ECHO_PROFILE_O5 ||
            profile == ECHO_PROFILE_LOCAL ||
            profile == 14u || profile == 15u || profile == 16u ||
            profile == ECHO_PROFILE_ZFAST || profile == ECHO_PROFILE_ZF4 ||
            profile == ECHO_PROFILE_ZFCA || profile == ECHO_PROFILE_ZF5 ||
            profile == ECHO_PROFILE_ZF6 || profile == ECHO_PROFILE_ZF7 || profile == ECHO_PROFILE_CMFAST ||
            profile == ECHO_PROFILE_CMFAST2 || profile == ECHO_PROFILE_FPPM ||
            profile == ECHO_PROFILE_AURORA3 || profile == ECHO_PROFILE_AURORA3_FAST ||
            profile == ECHO_PROFILE_AURORA3_SMALL || profile == ECHO_PROFILE_AURORA3_SMALL46 || profile == ECHO_PROFILE_AURORA3_SMALL27 ||
            profile == ECHO_PROFILE_AURORA4 || profile == ECHO_PROFILE_AURORA5 ||
            profile == ECHO_PROFILE_AURORA6 || profile == ECHO_PROFILE_AURORA6X ||
            profile == ECHO_PROFILE_LZMA2 ||
            profile == ECHO_PROFILE_BLOCK || profile == ECHO_PROFILE_ZFBLK ||
            profile == ECHO_PROFILE_PPM || profile == ECHO_PROFILE_PPMV2 ||
            profile == ECHO_PROFILE_PRISM || profile == ECHO_PROFILE_FWDELTA);
        EchoPredictor p;
        if (need_predictor) echo_predictor_init(&p);
        if (profile != ECHO_PROFILE_STRIDE &&
            profile != ECHO_PROFILE_NUMERIC && profile != ECHO_PROFILE_RAW &&
            profile != ECHO_PROFILE_AUTO && profile != ECHO_PROFILE_BYTE &&
            profile != ECHO_PROFILE_LZ && profile != ECHO_PROFILE_LZS && profile != ECHO_PROFILE_AUTOFAST &&
            profile != ECHO_PROFILE_LZS && profile != ECHO_PROFILE_O5 &&
            profile != ECHO_PROFILE_LZSF &&
            profile != ECHO_PROFILE_TEXT &&
            profile != ECHO_PROFILE_NEURAL &&
            profile != ECHO_PROFILE_LONG &&
            profile != ECHO_PROFILE_SMALL &&
            profile != ECHO_PROFILE_ADLZ &&
            profile != ECHO_PROFILE_DELTA &&
            profile != ECHO_PROFILE_VARINT &&
            profile != ECHO_PROFILE_FWDELTA &&
            profile != ECHO_PROFILE_LOCAL &&
            profile != 14u &&
            profile != 15u &&
            profile != 16u &&
            profile != ECHO_PROFILE_ZFAST && profile != ECHO_PROFILE_ZF4 &&
            profile != ECHO_PROFILE_ZFCA && profile != ECHO_PROFILE_ZF5 &&
            profile != ECHO_PROFILE_ZF6 && profile != ECHO_PROFILE_ZF7 && profile != ECHO_PROFILE_CMFAST &&
            profile != ECHO_PROFILE_CMFAST2 && profile != ECHO_PROFILE_FPPM &&
            profile != ECHO_PROFILE_AURORA3 && profile != ECHO_PROFILE_AURORA3_FAST &&
            profile != ECHO_PROFILE_AURORA3_SMALL && profile != ECHO_PROFILE_AURORA3_SMALL46 && profile != ECHO_PROFILE_AURORA3_SMALL27 &&
            profile != ECHO_PROFILE_AURORA4 && profile != ECHO_PROFILE_AURORA5 &&
            profile != ECHO_PROFILE_AURORA6 && profile != ECHO_PROFILE_AURORA6X &&
            profile != ECHO_PROFILE_LZMA2 &&
            profile != ECHO_PROFILE_BLOCK && profile != ECHO_PROFILE_ZFBLK &&
            profile != ECHO_PROFILE_PPM && profile != ECHO_PROFILE_PPMV2 &&
            profile != ECHO_PROFILE_PRISM &&
            echo_predictor_set_profile(&p, profile) != 0) {
            fprintf(stderr, "unknown profile %u\n", profile);
            return 1;
        }
        int flat_out = (profile == ECHO_PROFILE_O5 || profile == ECHO_PROFILE_ADLZ ||
                        profile == 16u || profile == ECHO_PROFILE_ZFAST ||
                        profile == ECHO_PROFILE_ZF4 || profile == ECHO_PROFILE_ZFCA ||
                        profile == ECHO_PROFILE_ZF5 || profile == ECHO_PROFILE_ZF6 || profile == ECHO_PROFILE_ZF7 ||
                        profile == ECHO_PROFILE_CMFAST || profile == ECHO_PROFILE_CMFAST2 ||
                        profile == ECHO_PROFILE_FPPM ||
                        profile == ECHO_PROFILE_AURORA3 || profile == ECHO_PROFILE_AURORA3_FAST ||
                        profile == ECHO_PROFILE_AURORA3_SMALL || profile == ECHO_PROFILE_AURORA3_SMALL46 || profile == ECHO_PROFILE_AURORA3_SMALL27 ||
                        profile == ECHO_PROFILE_AURORA4 || profile == ECHO_PROFILE_AURORA5 ||
                        profile == ECHO_PROFILE_AURORA6 || profile == ECHO_PROFILE_AURORA6X ||
                        profile == ECHO_PROFILE_LZMA2 ||
                        profile == 14u || profile == 15u ||
                        profile == ECHO_PROFILE_LZ || profile == ECHO_PROFILE_LZS ||
                        profile == ECHO_PROFILE_LZSF || profile == ECHO_PROFILE_BYTE ||
                        profile == ECHO_PROFILE_LOCAL || profile == ECHO_PROFILE_STRIDE ||
                        profile == ECHO_PROFILE_RAW || profile == ECHO_PROFILE_VARINT);
        size_t outlen = 0;
        uint8_t *out = NULL;
        uint8_t *zf5_scratch = NULL;
        size_t zf5_scratch_cap = 0;
        uint8_t *a3_scratch = NULL;
        size_t a3_scratch_cap = 0;
        uint8_t *a6_scratch = NULL;
        size_t a6_scratch_cap = 0;
        if (flat_out) {
            outlen = (size_t)orig;
            out = malloc(outlen ? outlen : 1);
            if (!out) { fprintf(stderr, "out of memory\n"); return 1; }
            if (outlen <= (64u << 20)) prefault_write(out, outlen);
        }
        if (profile == ECHO_PROFILE_ZF5) {
            size_t tl = ZF5_totlit(in + hdr_len, inlen - hdr_len);
            if (tl > (size_t)orig) tl = (size_t)orig;
            zf5_scratch_cap = tl + 32 + ZF5_SCRATCH_TABLES;
            zf5_scratch = malloc(zf5_scratch_cap);
            if (!zf5_scratch) { fprintf(stderr, "out of memory\n"); return 1; }
            if (zf5_scratch_cap <= (64u << 20)) prefault_write(zf5_scratch, zf5_scratch_cap);
            ZF5_warm();
            if (inlen <= 262144) {
                if (outlen <= (64u << 20))
                    for (volatile uint8_t *q = out; q < out + outlen; q += 64) *q = 0;
                if (zf5_scratch_cap <= (64u << 20))
                    for (volatile uint8_t *q = zf5_scratch; q < zf5_scratch + zf5_scratch_cap; q += 64) *q = 0;
                for (volatile const uint8_t *q = in + hdr_len; q < in + inlen; q += 64) (void)*q;
            }
        }
        if (profile == ECHO_PROFILE_AURORA3 || profile == ECHO_PROFILE_AURORA3_FAST ||
            profile == ECHO_PROFILE_AURORA3_SMALL || profile == ECHO_PROFILE_AURORA3_SMALL46 || profile == ECHO_PROFILE_AURORA3_SMALL27 || profile == ECHO_PROFILE_AURORA4 || profile == ECHO_PROFILE_AURORA5) {
            size_t csz = inlen - hdr_len;
            a3_scratch_cap = aurora3_raw_scratch_size(csz);
            a3_scratch = malloc(a3_scratch_cap ? a3_scratch_cap : 1);
            if (!a3_scratch) { fprintf(stderr, "out of memory\n"); return 1; }
            if (a3_scratch_cap <= (64u << 20)) {
                prefault_write(a3_scratch, a3_scratch_cap);
                for (volatile uint8_t *q = a3_scratch; q < a3_scratch + a3_scratch_cap; q += 64) *q = 0;
            }
            if (outlen <= (64u << 20))
                for (volatile uint8_t *q = out; q < out + outlen; q += 64) *q = 0;
            aurora3_raw_warm();
        }
        if (profile == ECHO_PROFILE_AURORA6 || profile == ECHO_PROFILE_AURORA6X) {
            a6_scratch_cap = aurora6_scratch_need(in + hdr_len, inlen - hdr_len);
            if (a6_scratch_cap == 0) a6_scratch_cap = 1;
            a6_scratch = malloc(a6_scratch_cap);
            if (!a6_scratch) { fprintf(stderr, "out of memory\n"); return 1; }
            if (a6_scratch_cap <= (64u << 20)) {
                prefault_write(a6_scratch, a6_scratch_cap);
                for (volatile uint8_t *q = a6_scratch; q < a6_scratch + a6_scratch_cap; q += 64) *q = 0;
            }
            if (outlen <= (64u << 20))
                for (volatile uint8_t *q = out; q < out + outlen; q += 64) *q = 0;
            for (volatile const uint8_t *q = in + hdr_len; q < in + inlen; q += 64) (void)*q;
            aurora6_warm_bufs(out, outlen, a6_scratch, a6_scratch_cap);
        }
        if (bcj_filter != 0) bcj_warm(bcj_filter);
        struct timespec dc0, dc1;
        clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &dc0);
        double t0 = now_s();
        if (profile == ECHO_PROFILE_O5) {
            outlen = (size_t)orig;
            if (fb_decode_o5(in + hdr_len, inlen - hdr_len, out, outlen)) {
                fprintf(stderr, "o5 decode failed\n"); return 1;
            }
        } else if (profile == ECHO_PROFILE_ADLZ) {
            outlen = (size_t)orig;
            if (AD_decompress(in + hdr_len, inlen - hdr_len, out, outlen) != outlen) {
                fprintf(stderr, "adlz decode failed\n"); return 1;
            }
        } else if (profile == 16u) {
            outlen = (size_t)orig;
            if (TURBO_decompress(in + hdr_len, inlen - hdr_len, out, outlen) != outlen) {
                fprintf(stderr, "turbo decode failed: %s\n", TURBO_error());
                return 1;
            }
        } else if (profile == ECHO_PROFILE_ZFAST || profile == ECHO_PROFILE_ZF4) {
            outlen = (size_t)orig;
            if (ZF_decompress(in + hdr_len, inlen - hdr_len, out, outlen) != outlen) {
                fprintf(stderr, "zfast decode failed: %s\n", ZF_error());
                return 1;
            }
        } else if (profile == ECHO_PROFILE_ZFCA) {
            outlen = (size_t)orig;
            if (ZFCA_decompress(in + hdr_len, inlen - hdr_len, out, outlen) != outlen) {
                fprintf(stderr, "zfca decode failed: %s\n", ZFCA_error());
                return 1;
            }
        } else if (profile == ECHO_PROFILE_ZF5) {
            outlen = (size_t)orig;
            if (ZF5_decompress_scratch(in + hdr_len, inlen - hdr_len, out, outlen,
                                       zf5_scratch, zf5_scratch_cap) != outlen) {
                fprintf(stderr, "zf5 decode failed: %s\n", ZF5_error());
                free(zf5_scratch);
                return 1;
            }
        } else if (profile == ECHO_PROFILE_ZF6) {
            outlen = (size_t)orig;
            if (ZF6_decompress(in + hdr_len, inlen - hdr_len, out, outlen) != outlen) {
                fprintf(stderr, "zf6 decode failed: %s\n", ZF6_error());
                return 1;
            }
        } else if (profile == ECHO_PROFILE_ZF7) {
            outlen = (size_t)orig;
            if (ZF7_decompress(in + hdr_len, inlen - hdr_len, out, outlen) != outlen) {
                fprintf(stderr, "zf7 decode failed: %s\n", ZF7_error());
                return 1;
            }
        } else if (profile == ECHO_PROFILE_AURORA3 || profile == ECHO_PROFILE_AURORA3_FAST ||
                   profile == ECHO_PROFILE_AURORA3_SMALL || profile == ECHO_PROFILE_AURORA3_SMALL46 || profile == ECHO_PROFILE_AURORA3_SMALL27 || profile == ECHO_PROFILE_AURORA4 || profile == ECHO_PROFILE_AURORA5) {
            outlen = (size_t)orig;
            if (aurora3_raw_decompress_scratch(in + hdr_len, inlen - hdr_len, out, outlen,
                                               a3_scratch, a3_scratch_cap) != outlen) {
                fprintf(stderr, "aurora3 decode failed\n");
                free(a3_scratch);
                return 1;
            }
        } else if (profile == ECHO_PROFILE_AURORA6 || profile == ECHO_PROFILE_AURORA6X) {
            outlen = (size_t)orig;
            if (aurora6_decompress_scratch(in + hdr_len, inlen - hdr_len, out, outlen,
                                           a6_scratch, a6_scratch_cap) != outlen) {
                fprintf(stderr, "aurora6 decode failed: %s\n", aurora6_error());
                free(a6_scratch);
                return 1;
            }
        } else if (profile == ECHO_PROFILE_LZMA2) {
            outlen = (size_t)orig;
            if (lzma2_decode(in + hdr_len, inlen - hdr_len, out, outlen) != outlen) {
                fprintf(stderr, "lzma2 decode failed: %s\n", lzma2_error());
                return 1;
            }
        } else if (profile == ECHO_PROFILE_CMFAST) {
            outlen = (size_t)orig;
            if (CMFAST_decompress(in + hdr_len, inlen - hdr_len, out, outlen) != outlen) {
                fprintf(stderr, "cmfast decode failed: %s\n", CMFAST_error());
                return 1;
            }
        } else if (profile == ECHO_PROFILE_CMFAST2) {
            outlen = (size_t)orig;
            if (CMFAST2_decompress(in + hdr_len, inlen - hdr_len, out, outlen) != outlen) {
                fprintf(stderr, "cmfast2 decode failed: %s\n", CMFAST2_error());
                return 1;
            }
        } else if (profile == ECHO_PROFILE_FPPM) {
            outlen = (size_t)orig;
            if (FPPM_decompress(in + hdr_len, inlen - hdr_len, out, outlen) != outlen) {
                fprintf(stderr, "fppm decode failed: %s\n", FPPM_error());
                return 1;
            }
        } else if (profile == 14u || profile == 15u || profile == ECHO_PROFILE_LZ || profile == ECHO_PROFILE_LZS ||
                   profile == ECHO_PROFILE_LZSF) {
            outlen = (size_t)orig;
            if (FLZ_decompress(in + hdr_len, inlen - hdr_len, out, outlen) != outlen) {
                fprintf(stderr, "lz decode failed: %s\n", FLZ_error());
                return 1;
            }
        } else if (profile == ECHO_PROFILE_BYTE) {
            outlen = (size_t)orig;
            if (fb_decode(in + hdr_len, inlen - hdr_len, out, outlen) != 0) {
                fprintf(stderr, "byte decode failed\n");
                return 1;
            }
        } else if (profile == ECHO_PROFILE_LOCAL) {
            outlen = (size_t)orig;
            if (inlen < hdr_len + 2) { fprintf(stderr, "bad local frame\n"); return 1; }
            unsigned sub = in[hdr_len];
            int rc = sub == 0
                ? fb_decode_local(in + hdr_len + 1, inlen - hdr_len - 1, out, outlen)
                : sub == 1
                  ? ranku_decode(in + hdr_len + 1, inlen - hdr_len - 1, out, outlen)
                  : -1;
            if (rc != 0) {
                fprintf(stderr, "local decode failed\n");
                return 1;
            }
        } else if (profile == ECHO_PROFILE_LONG) {
            outlen = (size_t)orig;
            if (lanes == 2) {
                Ppm *pp = ppm_new(PPM_LITE_ORDER, ECHO_LONG_PPM_HASHBITS,
                                  (size_t)ECHO_LONG_PPM_POOL_MB << 20, 0);
                if (!pp) { fprintf(stderr, "ppm init failed\n"); return 1; }
                out = ppm_decode(pp, in + hdr_len, inlen - hdr_len,
                                 (size_t)orig, &outlen);
                ppm_free(pp);
            } else {
                out = txt_decode_buf_long(in + hdr_len, inlen - hdr_len,
                                          &outlen, outlen);
            }
            if (!out) { fprintf(stderr, "long decode failed\n"); return 1; }
        } else if (profile == ECHO_PROFILE_TEXT) {
            outlen = (size_t)orig;
            out = txt_decode_buf(in + hdr_len, inlen - hdr_len, &outlen, outlen);
            if (!out) { fprintf(stderr, "text decode failed\n"); return 1; }
        } else if (profile == ECHO_PROFILE_NEURAL) {
            outlen = (size_t)orig;
            out = nn_decode_buf(in + hdr_len, inlen - hdr_len, &outlen, outlen);
            if (!out) { fprintf(stderr, "neural decode failed\n"); return 1; }
        } else if (profile == ECHO_PROFILE_SMALL) {
            outlen = (size_t)orig;
            out = sm_decode_buf(in + hdr_len, inlen - hdr_len, &outlen, outlen);
            if (!out) { fprintf(stderr, "small decode failed\n"); return 1; }
        } else if (profile == ECHO_PROFILE_PPM || profile == ECHO_PROFILE_PPMV2) {
            Ppm *pp = ppm_profile_new(profile, (size_t)orig);
            if (!pp) { fprintf(stderr, "ppm init failed\n"); return 1; }
            out = ppm_decode(pp, in + hdr_len, inlen - hdr_len, (size_t)orig,
                             &outlen);
            ppm_free(pp);
        } else if (profile == ECHO_PROFILE_STRIDE) {
            uint64_t sv = 0;
            size_t sn = 0;
            if (get_varint(in + hdr_len, inlen - hdr_len, &sv, &sn) != 0) {
                fprintf(stderr, "bad stride frame\n");
                return 1;
            }
            unsigned wc = (unsigned)(sv >> 13);
            if (wc > 3) {
                fprintf(stderr, "bad stride frame\n");
                return 1;
            }
            unsigned sw = 1u << wc;
            uint64_t ss = sv & 0x1FFFu;
            if (ss < 2 || ss > STRIDE_MAX2 || ss > orig || ss % sw) {
                fprintf(stderr, "bad stride frame\n");
                return 1;
            }
            size_t tl = (size_t)orig;
            uint8_t *t = echo_decode(in + hdr_len + sn, inlen - hdr_len - sn,
                                     &tl, &p, (size_t)orig);
            if (!t || tl != (size_t)orig) {
                free(t);
                fprintf(stderr, "stride decode failed\n");
                return 1;
            }
            outlen = (size_t)orig;
            stride_tile_untranspose(t, outlen, (unsigned)ss, sw, out);
            free(t);
        } else if (profile == ECHO_PROFILE_RAW) {
            outlen = (size_t)orig;
            if (outlen + hdr_len != inlen) {
                fprintf(stderr, "bad raw frame\n");
                return 1;
            }
            if (outlen) memcpy(out, in + hdr_len, outlen);
        } else if (profile == ECHO_PROFILE_NUMERIC) {
            out = echo_decode_numeric(in + hdr_len, inlen - hdr_len, &outlen, (size_t)orig, lanes);
        } else if (profile == ECHO_PROFILE_DELTA) {
            outlen = (size_t)orig;
            out = echo_decode(in + hdr_len, inlen - hdr_len, &outlen, &p, (size_t)orig);
            delta_untransform(out, outlen);
        } else if (profile == ECHO_PROFILE_VARINT) {
            uint64_t vl = 0;
            size_t pn = 0;
            if (get_varint(in + hdr_len, inlen - hdr_len, &vl, &pn) != 0 ||
                vl > 3 * ((orig + 1) / 2)) {
                fprintf(stderr, "bad varint frame\n");
                return 1;
            }
            size_t tlen = 0;
            uint8_t *t = echo_decode(in + hdr_len + pn, inlen - hdr_len - pn, &tlen, &p,
                                     (size_t)vl);
            if (!t || tlen != (size_t)vl) {
                fprintf(stderr, "varint decode failed\n");
                free(t);
                return 1;
            }
            outlen = (size_t)orig;
            if (varint_untransform(t, (size_t)vl, (size_t)orig, out) != 0) {
                fprintf(stderr, "bad varint payload\n");
                free(t); free(out);
                return 1;
            }
            free(t);
        } else if (profile == ECHO_PROFILE_FWDELTA) {
            out = fwdelta_decode_payload(in + hdr_len, inlen - hdr_len,
                                         (size_t)orig, &outlen);
            if (!out) { fprintf(stderr, "fwdelta decode failed\n"); return 1; }
        } else if (profile == ECHO_PROFILE_BLOCK) {
            outlen = (size_t)orig;
            out = block_decode(in + hdr_len, inlen - hdr_len, &outlen, (size_t)orig,
                               dec_threads);
            if (!out) { fprintf(stderr, "block decode failed\n"); return 1; }
        } else if (profile == ECHO_PROFILE_ZFBLK) {
            outlen = (size_t)orig;
            out = zfblk_decode(in + hdr_len, inlen - hdr_len, &outlen, (size_t)orig,
                               dec_threads);
            if (!out) { fprintf(stderr, "zfblk decode failed\n"); return 1; }
        } else if (profile == ECHO_PROFILE_PRISM) {
            out = prism_decode_payload(in + hdr_len, inlen - hdr_len,
                                       (size_t)orig, &outlen);
            if (!out || outlen != (size_t)orig) {
                free(out);
                fprintf(stderr, "prism decode failed\n");
                return 1;
            }
        } else {
            out = echo_decode(in + hdr_len, inlen - hdr_len, &outlen, &p, (size_t)orig);
            /* Corrupted payloads can fail before producing any output; the
             * old code wrote the NULL through write_file and crashed. */
            if (!out) { fprintf(stderr, "predictor decode failed\n"); return 1; }
        }
        /* Every branch above either produced output or reported an error;
         * guard the remaining ones (numeric etc.) against a NULL result
         * reaching write_file on corrupted input. */
        if (!out) { fprintf(stderr, "decode failed\n"); return 1; }
        if (bcj_filter != 0) {
            if (outlen != (size_t)orig || bcj_decode(bcj_filter, out, outlen) != 0) {
                fprintf(stderr, "bcj decode failed\n");
                free(out); free(in);
                return 1;
            }
        }
        double secs = now_s() - t0;
        clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &dc1);
        double dcpu = (dc1.tv_sec - dc0.tv_sec) + (dc1.tv_nsec - dc0.tv_nsec) * 1e-9;
        write_file(argv[3], out, outlen);
        fprintf(stderr, "out=%zu time=%.3fs (%.2f MB/s)\n",
                outlen, secs, outlen && secs ? outlen / secs / 1e6 : 0.0);
        if (getenv("ECHO_CPU_TIME"))
            fprintf(stderr, "wall=%.6fs cpu=%.6fs\n", secs, dcpu);
        free(zf5_scratch);
        free(a3_scratch);
        free(a6_scratch);
        free(out); free(in);
        if (need_predictor) echo_predictor_free(&p);
        return 0;
    }

    fprintf(stderr, "usage: %s enc <input> <output>\n       %s dec <input> <output>\n",
            argv[0], argv[0]);
    return 1;
}
