/*
 * hybrid.c -- per-block Echo mode selector and fair zstd -1 comparison.
 *
 * Build (from this directory; the core sources are only read, never modified):
 *   gcc -O3 -march=native -std=c11 -I../.. hybrid.c ../../echo.c ../../numeric.c \
 *       -lm -l:libzstd.so.1 -o hybrid
 *
 * Usage:
 *   ./hybrid run STRATEGY FILE BLOCK REPS [budget-factor]
 *   ./hybrid classify FILE BLOCK
 *
 * Frame format (identical wrapper for both codecs):
 *   4-byte big-endian payload length, then the payload.
 *   Echo payload = CLI-compatible 8-byte header + coded bytes.
 *   zstd  payload = one ZSTD_compressCCtx(level=1) frame for that block.
 * Both sides pay exactly 4 bytes/block of framing. Explicit CCtx/DCtx objects
 * are used because this libzstd build's one-shot helpers share a static
 * context that can alias a workspace freed by compression.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include "echo.h"
#include "numeric.h"

/* Minimal zstd 1.5 API declarations (no zstd.h on this host). */
typedef struct ZSTD_CCtx_s ZSTD_CCtx;
typedef struct ZSTD_DCtx_s ZSTD_DCtx;
extern ZSTD_CCtx *ZSTD_createCCtx(void);
extern size_t ZSTD_freeCCtx(ZSTD_CCtx *);
extern size_t ZSTD_compressCCtx(ZSTD_CCtx *, void *, size_t, const void *,
                                size_t, int);
extern ZSTD_DCtx *ZSTD_createDCtx(void);
extern size_t ZSTD_freeDCtx(ZSTD_DCtx *);
extern size_t ZSTD_decompressDCtx(ZSTD_DCtx *, void *, size_t, const void *,
                                  size_t);
extern size_t ZSTD_compressBound(size_t);
extern unsigned ZSTD_isError(size_t);
extern const char *ZSTD_getErrorName(size_t);

#define PROF_MAX   0u
#define PROF_FAST  1u
#define PROF_LITE  2u
#define PROF_NUM   3u
#define PROF_RAW   4u

/* Echo modes, slowest-first list is MODE_ORDER reversed; this array is in
 * increasing measured speed order: raw > numeric > lite > fast > max. */
static const unsigned MODE_ORDER[] = { PROF_RAW, PROF_NUM, PROF_LITE,
                                       PROF_FAST, PROF_MAX };
#define NMODES 5

typedef enum { C_INCOMPRESSIBLE, C_SMOOTH16, C_TEXT, C_MIXED, NCLASS } Class;

typedef struct {
    Class cls;
    double ent;        /* CLI-style entropy estimate, bits/B */
    double smooth;     /* best 1/2/4-lane fraction of deltas in [-2,+2] */
    unsigned lanes;
    double printable;
    double structural;
} Feature;

typedef struct {
    double enc_s, dec_s;
    size_t size;
    unsigned modes[NMODES];
    unsigned classes[NCLASS];
    int ok;
} Result;

static void put32be(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);  p[3] = (uint8_t)v;
}
static uint32_t get32be(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | p[3];
}
static void put64be(uint8_t *p, uint64_t v) {
    for (int i = 0; i < 8; i++) p[7 - i] = (uint8_t)(v >> (i * 8));
}
static uint64_t get64be(const uint8_t *p) {
    uint64_t v = 0;
    for (int i = 0; i < 8; i++) v = (v << 8) | p[i];
    return v;
}
static double now_s(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC_RAW, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

/* Cheap per-block analysis: at most 2048 bytes sampled for entropy/text,
 * at most 4096 for the 16-bit stride test. No codec is invoked. */
static Feature classify(const uint8_t *in, size_t len) {
    Feature f;
    memset(&f, 0, sizeof(f));
    size_t n = len < 512 ? len : 512;
    uint32_t hist[256] = {0};
    for (size_t i = 0; i < n; i++) hist[in[i]]++;
    int sample_bits = 0;
    for (uint32_t v = (uint32_t)n; v > 1; v >>= 1) sample_bits += 16;
    uint64_t ent = 0;
    for (int i = 0; i < 256; i++) if (hist[i]) {
        int lc = 0;
        for (uint32_t v = hist[i]; v > 1; v >>= 1) lc += 16;
        ent += (uint64_t)hist[i] * (uint64_t)(sample_bits - lc + 8);
    }
    f.ent = n ? (double)ent / (double)n / 16.0 : 0.0;
    /* Incompressible blocks go straight to raw: no text or stride scan. */
    if (f.ent > 7.5) {
        f.cls = C_INCOMPRESSIBLE;
        f.lanes = 1;
        return f;
    }
    size_t printable = 0, structural = 0;
    for (size_t i = 0; i < n; i++) {
        uint8_t b = in[i];
        if ((b >= 32 && b < 127) || b == 9 || b == 10 || b == 13) printable++;
        if (b == ',' || b == ':' || b == '{' || b == '}' || b == '[' ||
            b == ']' || b == '"' || b == ' ' || b == '\n' || b == '\t')
            structural++;
    }
    f.printable = n ? (double)printable / n : 0.0;
    f.structural = n ? (double)structural / n : 0.0;

    double best = 0.0;
    unsigned best_lanes = 1;
    if (len >= 4 && (len & 1) == 0) {
        size_t lim = len < 4096 ? len : 4096;
        const unsigned strides[3] = {1, 2, 4};
        size_t nv = lim / 2;
        for (int t = 0; t < 3; t++) {
            unsigned st = strides[t];
            unsigned small = 0, total = 0;
            /* Walk value indices with a stride; no divisions in the loop. */
            for (size_t j = st; j < nv; j += st) {
                int pv = in[2 * (j - st)] | (in[2 * (j - st) + 1] << 8);
                int cv = in[2 * j] | (in[2 * j + 1] << 8);
                int d = cv - pv;
                if (d > 32767) d -= 65536;
                if (d < -32768) d += 65536;
                if (d >= -2 && d <= 2) small++;
                total++;
            }
            double score = total ? (double)small / total : 0.0;
            if (score > best) { best = score; best_lanes = st; }
        }
    }
    f.smooth = best;
    f.lanes = best_lanes;

    if (f.ent > 7.5) f.cls = C_INCOMPRESSIBLE;
    else if (f.smooth >= 0.90) f.cls = C_SMOOTH16;
    else if (f.printable >= 0.90 && f.structural >= 0.05) f.cls = C_TEXT;
    else f.cls = C_MIXED;
    return f;
}

/* -------------------- Echo block codec -------------------- */

static EchoPredictor *new_pred(void) {
    EchoPredictor *p = malloc(sizeof(*p));
    if (!p) abort();
    echo_predictor_init(p);
    return p;
}

static void set_profile_if_changed(EchoPredictor *p, unsigned *current,
                                   unsigned want) {
    if (*current == want) return;
    if (echo_predictor_set_profile(p, want) != 0) abort();
    *current = want;
}

/* out must have room for 2*len+64 bytes. Writes 8-byte header + payload. */
static size_t echo_encode_block(const uint8_t *in, size_t len, unsigned prof,
                                unsigned lanes, EchoPredictor *p,
                                unsigned *curprof, uint8_t *out) {
    put64be(out, (uint64_t)len | ((uint64_t)prof << 61) |
                  ((uint64_t)(lanes - 1) << 59));
    if (prof == PROF_RAW) {
        if (len) memcpy(out + 8, in, len);
        return len + 8;
    }
    if (prof == PROF_NUM) {
        size_t pay = 0;
        uint8_t *enc = echo_encode_numeric(in, len, &pay, lanes);
        memcpy(out + 8, enc, pay);
        free(enc);
        return pay + 8;
    }
    set_profile_if_changed(p, curprof, prof);
    size_t pay = 0;
    uint8_t *enc = echo_encode(in, len, &pay, p);
    memcpy(out + 8, enc, pay);
    free(enc);
    return pay + 8;
}

static void echo_decode_block(const uint8_t *data, size_t datalen,
                              uint8_t *out, EchoPredictor *p,
                              unsigned *curprof) {
    uint64_t hdr = get64be(data);
    size_t len = (size_t)(hdr & ((1ULL << 59) - 1));
    unsigned prof = (unsigned)(hdr >> 61);
    unsigned lanes = (unsigned)((hdr >> 59) & 3u) + 1;
    const uint8_t *pay = data + 8;
    size_t paylen = datalen - 8;
    if (prof == PROF_RAW) { if (len) memcpy(out, pay, len); return; }
    if (prof == PROF_NUM) {
        size_t got = 0;
        uint8_t *dec = echo_decode_numeric(pay, paylen, &got, len, lanes);
        if (!dec || got != len) { fprintf(stderr, "numeric decode failed\n"); exit(2); }
        memcpy(out, dec, len);
        free(dec);
        return;
    }
    set_profile_if_changed(p, curprof, prof);
    size_t got = 0;
    uint8_t *dec = echo_decode(pay, paylen, &got, p, len);
    if (got != len) { fprintf(stderr, "echo decode failed\n"); exit(2); }
    memcpy(out, dec, len);
    free(dec);
}

/* -------------------- mode selection -------------------- */

/* Entropy-derived budget: factor * estimated Shannon size + 16 B slack. */
static size_t target_for(const Feature *f, size_t len, double factor) {
    double t = f->ent * (double)len / 8.0 * factor + 16.0;
    if (t > (double)len + 16.0) t = (double)len + 16.0;
    if (t < 1.0) t = 1.0;
    return (size_t)t;
}

/* First (fastest) mode whose encoded payload fits the target. General-mode
 * trials use a separate predictor: rejected candidates must not advance the
 * real encoder state, which the decoder never sees. */
static unsigned pick_mode(const uint8_t *blk, size_t len, const Feature *f,
                          size_t target, EchoPredictor *tp, unsigned *tcur,
                          uint8_t *scratch, unsigned *chosen_lanes,
                          const unsigned *oracle_size) {
    for (int i = 0; i < NMODES; i++) {
        unsigned m = MODE_ORDER[i];
        unsigned lanes = (m == PROF_NUM) ? f->lanes : 1;
        size_t sz;
        if (oracle_size) sz = oracle_size[i];
        else {
            if (m == PROF_NUM && f->cls != C_SMOOTH16) continue;
            if (m != PROF_RAW && m != PROF_NUM && f->cls == C_INCOMPRESSIBLE) continue;
            sz = echo_encode_block(blk, len, m, lanes, tp, tcur, scratch);
        }
        if (sz <= target) { *chosen_lanes = lanes; return m; }
    }
    *chosen_lanes = 1;
    return PROF_RAW;
}

/* -------------------- measured runs -------------------- */

static uint8_t *read_file(const char *path, size_t *len) {
    FILE *fp = fopen(path, "rb");
    if (!fp) { perror(path); exit(1); }
    fseek(fp, 0, SEEK_END);
    long n = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)n ? (size_t)n : 1);
    if (!b) abort();
    if (n && fread(b, 1, (size_t)n, fp) != (size_t)n) { perror("fread"); exit(1); }
    fclose(fp);
    *len = (size_t)n;
    return b;
}

static void run_echo(const uint8_t *in, size_t inlen, size_t bs,
                     const char *strategy, double factor, int reps, Result *r) {
    size_t nblocks = (inlen + bs - 1) / bs;
    size_t outcap = nblocks * (4 + 2 * bs + 128) + 16;
    uint8_t *stream = malloc(outcap);
    uint8_t *dec = malloc(inlen ? inlen : 1);
    uint8_t *scratch = malloc(2 * bs + 128);
    uint8_t *trial = malloc(2 * bs + 128);
    if (!stream || !dec || !scratch || !trial) abort();

    EchoPredictor *ep = new_pred(), *dp = new_pred(), *tp = new_pred();
    unsigned ecur = PROF_MAX, dcur = PROF_MAX, tcur = PROF_MAX;
    memset(r->modes, 0, sizeof(r->modes));
    memset(r->classes, 0, sizeof(r->classes));
    r->size = 0;
    r->ok = 1;

    /* Oracle prepass (not timed): zstd frame size and all Echo mode sizes
     * per block; used only by strategy=oracle. */
    unsigned *zsize = NULL, *oracle = NULL;
    if (strcmp(strategy, "oracle") == 0) {
        zsize = calloc(nblocks, sizeof(unsigned));
        oracle = calloc(nblocks * NMODES, sizeof(unsigned));
        uint8_t *zbuf = malloc(ZSTD_compressBound(bs) + 64);
        ZSTD_CCtx *cc = ZSTD_createCCtx();
        for (size_t bi = 0; bi < nblocks; bi++) {
            size_t off = bi * bs, len = inlen - off < bs ? inlen - off : bs;
            size_t zlen = ZSTD_compressCCtx(cc, zbuf, ZSTD_compressBound(bs) + 64,
                                            in + off, len, 1);
            if (ZSTD_isError(zlen)) { fprintf(stderr, "zstd prepass: %s\n",
                                              ZSTD_getErrorName(zlen)); exit(2); }
            zsize[bi] = (unsigned)zlen;
            Feature f = classify(in + off, len);
            for (int m = 0; m < NMODES; m++) {
                unsigned prof = MODE_ORDER[m];
                unsigned lanes = (prof == PROF_NUM) ? f.lanes : 1;
                size_t sz = echo_encode_block(in + off, len, prof, lanes, tp,
                                              &tcur, trial);
                oracle[bi * NMODES + m] = (unsigned)sz;
            }
        }
        ZSTD_freeCCtx(cc); free(zbuf);
    }

    double best_enc = 1e100, best_dec = 1e100;
    for (int rep = 0; rep < reps; rep++) {
        /* Every repetition starts from a fresh model: a warm predictor would
         * make later passes unrealistically small and fast. */
        if (rep) {
            echo_predictor_free(ep); echo_predictor_init(ep);
            echo_predictor_free(dp); echo_predictor_init(dp);
            echo_predictor_free(tp); echo_predictor_init(tp);
            ecur = dcur = tcur = PROF_MAX;
        }
        memset(r->modes, 0, sizeof(r->modes));
        memset(r->classes, 0, sizeof(r->classes));
        uint8_t *p = stream;
        double t0 = now_s();
        for (size_t bi = 0; bi < nblocks; bi++) {
            size_t off = bi * bs, len = inlen - off < bs ? inlen - off : bs;
            Feature f = classify(in + off, len);
            r->classes[f.cls]++;
            unsigned m, lanes = 1;
            if (strcmp(strategy, "strict") == 0) {
                m = (f.cls == C_INCOMPRESSIBLE) ? PROF_RAW :
                    (f.cls == C_SMOOTH16) ? PROF_NUM : PROF_MAX;
                lanes = (m == PROF_NUM) ? f.lanes : 1;
            } else {
                size_t target = oracle ? zsize[bi] : target_for(&f, len, factor);
                m = pick_mode(in + off, len, &f, target, tp, &tcur, trial,
                              &lanes, oracle ? &oracle[bi * NMODES] : NULL);
            }
            size_t sz = echo_encode_block(in + off, len, m, lanes, ep, &ecur,
                                          trial);
            if (getenv("HYBRID_VERBOSE"))
                fprintf(stderr, "blk=%zu len=%zu mode=%u sz=%zu pred=%p\n",
                        bi, len, m, sz, (void *)ep);
            put32be(p, (uint32_t)sz);
            memcpy(p + 4, trial, sz);
            p += 4 + sz;
            r->modes[m == PROF_RAW ? 0 : m == PROF_NUM ? 1 :
                     m == PROF_LITE ? 2 : m == PROF_FAST ? 3 : 4]++;
        }
        double t1 = now_s();
        uint8_t *q = stream, *o = dec;
        for (size_t bi = 0; bi < nblocks; bi++) {
            size_t len = get32be(q);
            echo_decode_block(q + 4, len, o, dp, &dcur);
            q += 4 + len;
            o += (bi + 1) * bs <= inlen ? bs : inlen - bi * bs;
        }
        double t2 = now_s();
        if ((size_t)(q - stream) != (size_t)(p - stream) ||
            memcmp(dec, in, inlen) != 0) {
            fprintf(stderr, "ECHO ROUND TRIP FAIL: bs=%zu strategy=%s\n",
                    bs, strategy);
            r->ok = 0;
        }
        r->size = (size_t)(p - stream);
        if (t1 - t0 < best_enc) best_enc = t1 - t0;
        if (t2 - t1 < best_dec) best_dec = t2 - t1;
    }
    r->enc_s = best_enc;
    r->dec_s = best_dec;
    free(zsize); free(oracle);
    free(stream); free(dec); free(scratch); free(trial);
    echo_predictor_free(ep); echo_predictor_free(dp); echo_predictor_free(tp);
    free(ep); free(dp); free(tp);
}

static void run_zstd(const uint8_t *in, size_t inlen, size_t bs, int reps,
                     Result *r) {
    size_t nblocks = (inlen + bs - 1) / bs;
    size_t outcap = nblocks * (4 + ZSTD_compressBound(bs) + 64) + 16;
    uint8_t *stream = malloc(outcap);
    uint8_t *dec = malloc(inlen ? inlen : 1);
    uint8_t *zbuf = malloc(ZSTD_compressBound(bs) + 64);
    uint8_t *tmpdec = malloc(bs + 64);
    if (!stream || !dec || !zbuf || !tmpdec) abort();
    ZSTD_CCtx *cc = ZSTD_createCCtx();
    ZSTD_DCtx *dc = ZSTD_createDCtx();
    memset(r->modes, 0, sizeof(r->modes));
    memset(r->classes, 0, sizeof(r->classes));
    double best_enc = 1e100, best_dec = 1e100;
    for (int rep = 0; rep < reps; rep++) {
        uint8_t *p = stream;
        double t0 = now_s();
        for (size_t bi = 0; bi < nblocks; bi++) {
            size_t off = bi * bs, len = inlen - off < bs ? inlen - off : bs;
            size_t zlen = ZSTD_compressCCtx(cc, zbuf, ZSTD_compressBound(bs) + 64,
                                            in + off, len, 1);
            if (ZSTD_isError(zlen)) { fprintf(stderr, "zstd: %s\n",
                                              ZSTD_getErrorName(zlen)); exit(2); }
            put32be(p, (uint32_t)zlen);
            memcpy(p + 4, zbuf, zlen);
            p += 4 + zlen;
        }
        double t1 = now_s();
        uint8_t *q = stream, *o = dec;
        for (size_t bi = 0; bi < nblocks; bi++) {
            size_t len = get32be(q);
            size_t got = ZSTD_decompressDCtx(dc, tmpdec, bs + 64, q + 4, len);
            if (ZSTD_isError(got)) { fprintf(stderr, "zstd dec: %s\n",
                                              ZSTD_getErrorName(got)); exit(2); }
            size_t ooff = (size_t)(o - dec);
            size_t want = (ooff + bs <= inlen) ? bs : inlen - ooff;
            if (got != want) { fprintf(stderr, "zstd dec length %zu != %zu\n",
                                       got, want); exit(2); }
            memcpy(o, tmpdec, want);
            o += want;
            q += 4 + len;
        }
        double t2 = now_s();
        r->ok = memcmp(dec, in, inlen) == 0 && (size_t)(q - stream) == (size_t)(p - stream);
        r->size = (size_t)(p - stream);
        if (t1 - t0 < best_enc) best_enc = t1 - t0;
        if (t2 - t1 < best_dec) best_dec = t2 - t1;
    }
    r->enc_s = best_enc;
    r->dec_s = best_dec;
    ZSTD_freeCCtx(cc); ZSTD_freeDCtx(dc);
    free(stream); free(dec); free(zbuf); free(tmpdec);
}

static void print_result(const char *strategy, const char *name, size_t bs,
                         const Result *e, const Result *z) {
    printf("{\"strategy\":\"%s\",\"file\":\"%s\",\"bs\":%zu,"
           "\"echo_size\":%zu,\"zstd_size\":%zu,"
           "\"echo_enc_s\":%.6f,\"echo_dec_s\":%.6f,\"echo_total_s\":%.6f,"
           "\"zstd_enc_s\":%.6f,\"zstd_dec_s\":%.6f,\"zstd_total_s\":%.6f,"
           "\"m_raw\":%u,\"m_num\":%u,\"m_lite\":%u,\"m_fast\":%u,\"m_max\":%u,"
           "\"c_incomp\":%u,\"c_smooth\":%u,\"c_text\":%u,\"c_mixed\":%u,"
           "\"echo_ok\":%d,\"zstd_ok\":%d}\n",
           strategy, name, bs, e->size, z->size,
           e->enc_s, e->dec_s, e->enc_s + e->dec_s,
           z->enc_s, z->dec_s, z->enc_s + z->dec_s,
           e->modes[0], e->modes[1], e->modes[2], e->modes[3], e->modes[4],
           e->classes[0], e->classes[1], e->classes[2], e->classes[3],
           e->ok, z->ok);
}

int main(int argc, char **argv) {
    echo_init_tables();
    if (argc >= 4 && strcmp(argv[1], "classify") == 0) {
        size_t len, bs = (size_t)strtoul(argv[3], NULL, 10);
        uint8_t *in = read_file(argv[2], &len);
        unsigned cls[NCLASS] = {0};
        for (size_t off = 0; off < len; off += bs) {
            size_t l = len - off < bs ? len - off : bs;
            cls[classify(in + off, l).cls]++;
        }
        printf("%s bs=%zu incomp=%u smooth=%u text=%u mixed=%u\n", argv[2], bs,
               cls[0], cls[1], cls[2], cls[3]);
        free(in);
        return 0;
    }
    if (argc >= 4 && strcmp(argv[1], "feat") == 0) {
        size_t len, bs = (size_t)strtoul(argv[3], NULL, 10);
        uint8_t *in = read_file(argv[2], &len);
        for (size_t off = 0; off < len && off < bs * 3; off += bs) {
            Feature f = classify(in + off, len - off < bs ? len - off : bs);
            printf("off=%zu cls=%d ent=%.3f smooth=%.3f lanes=%u print=%.3f struct=%.3f\n",
                   off, f.cls, f.ent, f.smooth, f.lanes, f.printable, f.structural);
        }
        free(in);
        return 0;
    }
    if (argc >= 5 && strcmp(argv[1], "benchclass") == 0) {
        size_t len, bs = (size_t)strtoul(argv[3], NULL, 10);
        int reps = (int)strtol(argv[4], NULL, 10);
        uint8_t *in = read_file(argv[2], &len);
        size_t nb = (len + bs - 1) / bs;
        double best = 1e100;
        uint64_t sink = 0;
        for (int r = 0; r < reps; r++) {
            double t0 = now_s();
            for (int k = 0; k < 10; k++)
                for (size_t bi = 0; bi < nb; bi++) {
                    size_t off = bi * bs, l = len - off < bs ? len - off : bs;
                    sink += classify(in + off, l).lanes;
                }
            double t1 = now_s();
            if (t1 - t0 < best) best = t1 - t0;
        }
        printf("classify %s bs=%zu: %.6f s / 10 passes (%.1f MB/s) sink=%llu\n",
               argv[2], bs, best, 10.0 * len / best / 1e6,
               (unsigned long long)sink);
        free(in);
        return 0;
    }
    if (argc < 6 || strcmp(argv[1], "run") != 0) {
        fprintf(stderr, "usage: hybrid run STRATEGY FILE BLOCK REPS [factor]\n"
                        "       hybrid classify FILE BLOCK\n");
        return 1;
    }
    const char *strategy = argv[2];
    size_t bs = (size_t)strtoul(argv[4], NULL, 10);
    int reps = (int)strtol(argv[5], NULL, 10);
    double factor = argc >= 7 ? strtod(argv[6], NULL) : 1.0;
    size_t len;
    uint8_t *in = read_file(argv[3], &len);
    Result e, z;
    run_echo(in, len, bs, strategy, factor, reps, &e);
    run_zstd(in, len, bs, reps, &z);
    print_result(strategy, argv[3], bs, &e, &z);
    free(in);
    return 0;
}
