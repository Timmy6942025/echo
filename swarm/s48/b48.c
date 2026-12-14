/* Agent 48 measurement driver.
 *
 * Measures compressed size and encode CPU throughput for every codec exposed
 * by the Echo CLI, in one process, with CLOCK_PROCESS_CPUTIME_ID timing.
 * Core sources are copied into ./src and compiled here; core is never edited.
 *
 * Usage: b48 <config> <input> <output> <reps>
 * Prints one line: config=.. size=.. payload=.. med_cpu=.. mbps=.. rt=0/1
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include "echo.h"
#include "numeric.h"
#include "fb.h"
#include "fastlz.h"
#include "plz.h"

static double cpu_now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}
static int dcmp(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}
static uint8_t *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "open %s\n", path); exit(2); }
    fseek(f, 0, SEEK_END); long l = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)l ? (size_t)l : 1);
    if (fread(b, 1, (size_t)l, f) != (size_t)l) { fprintf(stderr, "read\n"); exit(2); }
    fclose(f); *n = (size_t)l; return b;
}
static void put64(uint8_t *p, uint64_t v) {
    for (int i = 7; i >= 0; i--) { p[i] = (uint8_t)(v & 255); v >>= 8; }
}

typedef enum { K_ECHO, K_FB, K_FLZ, K_PLZ, K_NUM, K_RAW } Kind;
typedef struct {
    const char *name;
    Kind kind;
    unsigned profile;      /* profile recorded in the 8-byte Echo header */
    unsigned lanes;        /* numeric lanes (1,2,4) */
    int threads;           /* plz */
    FLZParams fp;          /* fastlz */
    int auto_mode;         /* 0 none, 1 auto, 2 autofast */
} Config;

static void fp_lz(FLZParams *fp) {
    FLZ_defaults(fp);
    fp->hashBits = 11; fp->candidates = 4; fp->minMatch = 5;
    fp->lazy = 2; fp->reps = 8; fp->insLimit = 4;
    fp->hashBytes = 8; fp->ofExact = 2;
}
static void fp_s19(FLZParams *fp) {
    FLZ_defaults(fp);
    fp->hashBits = 10; fp->candidates = 1; fp->minMatch = 3;
    fp->lazy = 2; fp->reps = 8; fp->litCtx = 1; fp->insLimit = 64;
    fp->hashBytes = 8; fp->maxMatch = 2048; fp->ofExact = 3; fp->nearRep = 0;
}
static void fp_fast(FLZParams *fp) {
    FLZ_defaults(fp);
    fp->hashBits = 12; fp->candidates = 1; fp->minMatch = 4;
    fp->lazy = 0; fp->reps = 0; fp->litCtx = 1; fp->insLimit = 0;
    fp->hashBytes = 4; fp->maxMatch = 512; fp->ofExact = 0; fp->nearRep = 0;
}

static int resolve(const char *name, Config *c) {
    memset(c, 0, sizeof(*c));
    c->name = name; c->lanes = 1;
    if (!strcmp(name, "max"))    { c->kind = K_ECHO; c->profile = ECHO_PROFILE_MAX; }
    else if (!strcmp(name, "fast"))   { c->kind = K_ECHO; c->profile = ECHO_PROFILE_FAST; }
    else if (!strcmp(name, "lite"))   { c->kind = K_ECHO; c->profile = ECHO_PROFILE_LITE; }
    else if (!strcmp(name, "byte"))   { c->kind = K_FB; c->profile = ECHO_PROFILE_BYTE; }
    else if (!strcmp(name, "numeric")){ c->kind = K_NUM; c->profile = ECHO_PROFILE_NUMERIC; }
    else if (!strcmp(name, "raw"))    { c->kind = K_RAW; c->profile = ECHO_PROFILE_RAW; }
    else if (!strcmp(name, "auto"))   { c->kind = K_ECHO; c->profile = ECHO_PROFILE_AUTO; c->auto_mode = 1; }
    else if (!strcmp(name, "autofast")){ c->kind = K_ECHO; c->profile = ECHO_PROFILE_AUTOFAST; c->auto_mode = 2; }
    else if (!strcmp(name, "flz_lz")) { c->kind = K_FLZ; c->profile = ECHO_PROFILE_LZ; fp_lz(&c->fp); }
    else if (!strcmp(name, "flz_lzs")){ c->kind = K_FLZ; c->profile = ECHO_PROFILE_LZS; FLZ_defaults(&c->fp); }
    else if (!strcmp(name, "flz_fast")){ c->kind = K_FLZ; c->profile = ECHO_PROFILE_LZS; fp_fast(&c->fp); }
    else if (!strcmp(name, "flz_s19")){ c->kind = K_FLZ; c->profile = ECHO_PROFILE_LZS; fp_s19(&c->fp); }
    else if (!strncmp(name, "plz", 3)) {
        c->kind = K_PLZ; c->threads = atoi(name + 3);
        if (c->threads < 1 || c->threads > 16) return 1;
    } else return 1;
    return 0;
}

/* Copy of cli.c's auto decision logic (no core edits, read-only replica). */
static uint8_t *encode_auto(const uint8_t *in, size_t inlen, size_t *outlen,
                            unsigned *profile_out, unsigned *lanes_out, int autofast) {
    unsigned lanes = 1;
    if (inlen < 256) goto raw;
    {
        uint32_t hist[256] = {0};
        size_t samp = inlen < 16384 ? inlen : 16384;
        for (size_t i = 0; i < samp; i++) hist[in[i]]++;
        int bits_x16 = 0;
        { uint32_t v = (uint32_t)samp; while (v > 1) { v >>= 1; bits_x16 += 16; } }
        uint64_t ent = 0;
        for (int i = 0; i < 256; i++) if (hist[i]) {
            int lc = 0; uint32_t v = hist[i];
            while (v > 1) { v >>= 1; lc += 16; }
            ent += (uint64_t)hist[i] * (uint64_t)(bits_x16 - lc + 8);
        }
        unsigned long long H = ent / (samp ? samp : 1);
        if (H > 7 * 16 + 8) goto raw;
    }
    {
        unsigned best_lanes = 0;
        if (inlen >= 4 && (inlen & 1) == 0) {
            size_t lim = inlen < 8192 ? inlen : 8192;
            const unsigned strides[3] = {1, 2, 4};
            double best_score = 0.0;
            for (int t = 0; t < 3; t++) {
                unsigned st = strides[t]; size_t step = (size_t)st * 2;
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
        }
        if (autofast && !best_lanes) {
            FLZParams fp; FLZ_defaults(&fp); fp_lz(&fp);
            uint8_t *dst = malloc(FLZ_compressBound(inlen));
            size_t dl = FLZ_compress(in, inlen, dst, FLZ_compressBound(inlen), &fp);
            if (dl && dl < inlen) {
                *outlen = dl; *profile_out = ECHO_PROFILE_LZ; *lanes_out = 1;
                return dst;
            }
            free(dst);
        }
        if (best_lanes) {
            size_t nl = echo_numeric_size(in, inlen, best_lanes);
            if (nl < inlen) {
                *outlen = nl; *profile_out = ECHO_PROFILE_NUMERIC; *lanes_out = best_lanes;
                return echo_encode_numeric(in, inlen, outlen, best_lanes);
            }
        }
    }
    {
        EchoPredictor p; echo_predictor_init(&p);
        size_t l = 0;
        uint8_t *c = echo_encode(in, inlen, &l, &p);
        echo_predictor_free(&p);
        size_t nl = 0; unsigned nlanes = 1;
        uint8_t *n = echo_encode_numeric_auto(in, inlen, &nl, &nlanes);
        if (nl < l) { free(c); *outlen = nl; *profile_out = ECHO_PROFILE_NUMERIC;
                      *lanes_out = nlanes; return n; }
        free(n);
        if (inlen < l) { free(c); goto raw; }
        *outlen = l; *profile_out = ECHO_PROFILE_MAX; *lanes_out = 1; return c;
    }
raw:
    *outlen = inlen; *profile_out = ECHO_PROFILE_RAW; *lanes_out = lanes;
    { uint8_t *b = malloc(inlen ? inlen : 1); if (inlen) memcpy(b, in, inlen); return b; }
}

static uint8_t *encode_one(const Config *c, const uint8_t *in, size_t inlen,
                           size_t *outlen, unsigned *profile, unsigned *lanes) {
    *profile = c->profile; *lanes = c->lanes;
    switch (c->kind) {
    case K_ECHO: {
        if (c->auto_mode) return encode_auto(in, inlen, outlen, profile, lanes, c->auto_mode);
        EchoPredictor p; echo_predictor_init(&p);
        echo_predictor_set_profile(&p, c->profile);
        uint8_t *r = echo_encode(in, inlen, outlen, &p);
        echo_predictor_free(&p); return r;
    }
    case K_FB: {
        uint8_t *dst = malloc(inlen + 256);
        if (fb_encode(in, inlen, dst, outlen) != 0) { fprintf(stderr, "fb_encode failed\n"); exit(3); }
        return dst;
    }
    case K_FLZ: {
        uint8_t *dst = malloc(FLZ_compressBound(inlen));
        size_t dl = FLZ_compress(in, inlen, dst, FLZ_compressBound(inlen), &c->fp);
        if (!dl) { fprintf(stderr, "FLZ_compress failed: %s\n", FLZ_error()); exit(3); }
        *outlen = dl; return dst;
    }
    case K_PLZ: return plz_encode(in, inlen, outlen, c->threads);
    case K_NUM: return echo_encode_numeric_auto(in, inlen, outlen, lanes);
    case K_RAW: default: {
        uint8_t *b = malloc(inlen ? inlen : 1); if (inlen) memcpy(b, in, inlen);
        *outlen = inlen; return b;
    }
    }
}

static int roundtrip(const Config *c, const uint8_t *payload, size_t plen,
                     const uint8_t *orig, size_t nlen, unsigned lanes) {
    uint8_t *out = malloc(nlen ? nlen : 1);
    size_t ol = 0; int ok = 0;
    switch (c->kind) {
    case K_ECHO: {
        if (c->auto_mode) {
            /* Auto streams are self-describing in their header; here we know
             * the chosen profile/lanes from encode_one's out params. */
            ok = 0; /* verified by caller via explicit profile path below */
        } else {
            EchoPredictor d; echo_predictor_init(&d);
            echo_predictor_set_profile(&d, c->profile);
            uint8_t *r = echo_decode(payload, plen, &ol, &d, nlen);
            ok = r && ol == nlen && !memcmp(r, orig, nlen);
            free(r); echo_predictor_free(&d);
        }
        break;
    }
    case K_FB:
        ok = fb_decode(payload, plen, out, nlen) == 0 && !memcmp(out, orig, nlen);
        break;
    case K_FLZ: {
        size_t dl = FLZ_decompress(payload, plen, out, nlen);
        ok = dl == nlen && !memcmp(out, orig, nlen);
        break;
    }
    case K_PLZ: {
        uint8_t *r = plz_decode(payload, plen, &ol);
        ok = r && ol == nlen && !memcmp(r, orig, nlen); free(r); break;
    }
    case K_NUM: {
        uint8_t *r = echo_decode_numeric(payload, plen, &ol, nlen, lanes);
        ok = r && ol == nlen && !memcmp(r, orig, nlen); free(r); break;
    }
    case K_RAW: ok = plen == nlen && !memcmp(payload, orig, nlen); break;
    }
    free(out); return ok;
}

/* Decode with an explicitly known profile (needed for auto's chosen mode). */
static int decode_explicit(unsigned profile, unsigned lanes,
                           const uint8_t *payload, size_t plen,
                           const uint8_t *orig, size_t nlen, const Config *c) {
    uint8_t *out = malloc(nlen ? nlen : 1);
    size_t ol = 0; int ok = 0;
    if (profile == ECHO_PROFILE_RAW) {
        ok = plen == nlen && !memcmp(payload, orig, nlen);
    } else if (profile == ECHO_PROFILE_NUMERIC || c->kind == K_NUM) {
        uint8_t *r = echo_decode_numeric(payload, plen, &ol, nlen, lanes);
        ok = r && ol == nlen && !memcmp(r, orig, nlen); free(r);
    } else if (profile == ECHO_PROFILE_BYTE) {
        ok = fb_decode(payload, plen, out, nlen) == 0 && !memcmp(out, orig, nlen);
    } else if (profile == ECHO_PROFILE_LZ || profile == ECHO_PROFILE_LZS) {
        size_t dl = FLZ_decompress(payload, plen, out, nlen);
        ok = dl == nlen && !memcmp(out, orig, nlen);
    } else if (c->kind == K_PLZ) {
        uint8_t *r = plz_decode(payload, plen, &ol);
        ok = r && ol == nlen && !memcmp(r, orig, nlen); free(r);
    } else {
        EchoPredictor d; echo_predictor_init(&d);
        echo_predictor_set_profile(&d, profile);
        uint8_t *r = echo_decode(payload, plen, &ol, &d, nlen);
        ok = r && ol == nlen && !memcmp(r, orig, nlen);
        free(r); echo_predictor_free(&d);
    }
    free(out); return ok;
}

int main(int argc, char **argv) {
    if (argc != 5) { fprintf(stderr, "usage: b48 config in out reps\n"); return 2; }
    Config c;
    if (resolve(argv[1], &c)) { fprintf(stderr, "bad config %s\n", argv[1]); return 2; }
    size_t nlen; uint8_t *in = slurp(argv[2], &nlen);
    int reps = atoi(argv[4]); if (reps < 1) reps = 1;

    unsigned profile = 0, lanes = 1; size_t plen = 0;
    uint8_t *payload = encode_one(&c, in, nlen, &plen, &profile, &lanes);
    if (!payload) { fprintf(stderr, "encode returned NULL\n"); return 3; }

    int rt = decode_explicit(profile, lanes, payload, plen, in, nlen, &c);

    /* Wire size matches the CLI: Echo-family adds an 8-byte header; encplz
     * adds a 1-byte thread-count prefix. */
    size_t wire = plen + (c.kind == K_PLZ ? 1 : 8);
    uint8_t *buf = malloc(wire);
    if (c.kind == K_PLZ) { buf[0] = (uint8_t)c.threads; memcpy(buf + 1, payload, plen); }
    else {
        put64(buf, (uint64_t)nlen | ((uint64_t)(profile & 15) << 60) |
                   ((uint64_t)(lanes - 1) << 58));
        memcpy(buf + 8, payload, plen);
    }
    FILE *f = fopen(argv[3], "wb");
    if (!f) { fprintf(stderr, "open out\n"); return 2; }
    fwrite(buf, 1, wire, f); fclose(f);

    double *ts = malloc((size_t)reps * sizeof(double));
    for (int i = 0; i < reps; i++) {
        unsigned p2 = 0, l2 = 1; size_t o2 = 0;
        double t0 = cpu_now();
        uint8_t *r = encode_one(&c, in, nlen, &o2, &p2, &l2);
        double t1 = cpu_now();
        if (!r || o2 != plen) { fprintf(stderr, "nondeterministic size\n"); return 3; }
        ts[i] = t1 - t0; free(r);
    }
    qsort(ts, (size_t)reps, sizeof(double), dcmp);
    double med = ts[reps / 2];
    double mbps = med > 0 ? (double)nlen / med / 1e6 : 0.0;

    printf("config=%s size=%zu payload=%zu med_cpu=%.9f mbps=%.4f rt=%d\n",
           c.name, wire, plen, med, mbps, rt);
    free(ts); free(buf); free(payload); free(in);
    return rt ? 0 : 4;
}
