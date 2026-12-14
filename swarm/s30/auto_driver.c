/*
 * Agent 30 — auto-profile C driver.
 *
 * Links the unchanged Echo codec objects directly.  Reads only a 4KB sample
 * for classification, picks one of {max,numeric,byte,lz,lzs,raw}, encodes the
 * full file in-process, verifies a byte-exact round trip in the same process,
 * and reports encoded size plus CPU time of the classify+encode pipeline.
 *
 * Build (from this directory):
 *   gcc -O3 -march=native -std=c11 -I../../ -o auto_driver auto_driver.c \
 *       ../../echo.o ../../numeric.o ../../fb.o ../../fastlz.o -lm
 *
 * Core sources/objects are never modified.
 */
#define _POSIX_C_SOURCE 200809L
#include "echo.h"
#include "numeric.h"
#include "fb.h"
#include "fastlz.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define SAMPLE_BYTES 4096

static uint8_t *read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror("fopen"); exit(2); }
    if (fseek(f, 0, SEEK_END)) { perror("fseek"); exit(2); }
    long n = ftell(f);
    if (n < 0) { perror("ftell"); exit(2); }
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = malloc(n ? (size_t)n : 1);
    if (!buf) abort();
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) { perror("fread"); exit(2); }
    fclose(f);
    *len = (size_t)n;
    return buf;
}

static void write_file(const char *path, const uint8_t *buf, size_t len) {
    FILE *f = fopen(path, "wb");
    if (!f) { perror("fopen"); exit(2); }
    if (len && fwrite(buf, 1, len, f) != len) { perror("fwrite"); exit(2); }
    fclose(f);
}

static void put_u64be(uint8_t *p, uint64_t v) {
    for (int i = 0; i < 8; i++) p[7 - i] = (uint8_t)(v >> (i * 8));
}
static uint64_t get_u64be(const uint8_t *p) {
    uint64_t v = 0;
    for (int i = 0; i < 8; i++) v = (v << 8) | p[i];
    return v;
}

/* ------------------------------------------------------------------ */
/* 4KB sample classifier                                               */
/* ------------------------------------------------------------------ */

typedef struct {
    int n, elf, uniq;
    double H, pr, dg, lt, delim, brace, zero, high, gram, d16;
} Features;

static int cmp_u32(const void *a, const void *b) {
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return (x > y) - (x < y);
}

static void extract_features(const uint8_t *s, size_t n, Features *f) {
    memset(f, 0, sizeof(*f));
    f->n = (int)n;
    if (!n) return;
    uint32_t hist[256] = {0};
    for (size_t i = 0; i < n; i++) hist[s[i]]++;
    f->elf = (n >= 4 && s[0] == 0x7f && s[1] == 'E' && s[2] == 'L' && s[3] == 'F');

    double H = 0.0, pr = 0.0, dg = 0.0, lt = 0.0, delim = 0.0,
           brace = 0.0, zero = 0.0, high = 0.0;
    int uniq = 0;
    for (int b = 0; b < 256; b++) {
        uint32_t c = hist[b];
        if (!c) continue;
        uniq++;
        double p = (double)c / n;
        H -= p * log2(p);
        if ((b >= 0x20 && b <= 0x7e) || b == 9 || b == 10 || b == 13) pr += p;
        if (b >= '0' && b <= '9') dg += p;
        if ((b >= 'A' && b <= 'Z') || (b >= 'a' && b <= 'z')) lt += p;
        if (b == ',' || b == ';' || b == '\t') delim += p;
        if (b == '{' || b == '}' || b == '[' || b == ']' || b == '"') brace += p;
        if (b == 0) zero += p;
        if (b >= 0x80) high += p;
    }
    f->H = H; f->pr = pr; f->dg = dg; f->lt = lt; f->delim = delim;
    f->brace = brace; f->zero = zero; f->high = high; f->uniq = uniq;

    /* distinct 4-byte grams (stride 4) */
    size_t ng = (n >= 4) ? (n - 3) / 4 : 0;
    uint32_t *g = malloc((ng ? ng : 1) * sizeof(uint32_t));
    for (size_t i = 0; i < ng; i++) {
        size_t o = i * 4;
        g[i] = ((uint32_t)s[o] << 24) | ((uint32_t)s[o + 1] << 16) |
               ((uint32_t)s[o + 2] << 8) | s[o + 3];
    }
    qsort(g, ng, sizeof(uint32_t), cmp_u32);
    size_t distinct = 0;
    for (size_t i = 0; i < ng; i++) if (!i || g[i] != g[i - 1]) distinct++;
    free(g);
    f->gram = ng ? (double)distinct / ng : 0.0;

    /* 16-bit LE small-delta score */
    int small = 0, total = 0;
    for (size_t i = 2; i + 1 < n; i += 2) {
        int pv = s[i - 2] | (s[i - 1] << 8);
        int cv = s[i] | (s[i + 1] << 8);
        int d = cv - pv;
        if (d > 32767) d -= 65536;
        else if (d < -32768) d += 65536;
        if (d >= -2 && d <= 2) small++;
        total++;
    }
    f->d16 = total ? (double)small / total : 0.0;
}

/* Returns family name and writes profile constant to *profile. */
static const char *classify(const Features *f, unsigned *profile) {
    if (f->n < 256) { *profile = ECHO_PROFILE_RAW; return "tiny"; }
    if (f->elf || (f->pr < 0.55 && f->zero > 0.15 && f->H < 5.5)) {
        *profile = ECHO_PROFILE_LZS; return "binary";
    }
    if (f->H > 7.0 || (f->gram > 0.95 && f->uniq > 200)) {
        *profile = ECHO_PROFILE_RAW; return "incompressible";
    }
    if (f->d16 > 0.5 && f->pr < 0.5) {
        *profile = ECHO_PROFILE_NUMERIC; return "sensor";
    }
    if (f->dg > 0.5 && f->lt < 0.2 && f->delim > 0.05) {
        *profile = ECHO_PROFILE_BYTE; return "csv";
    }
    if (f->brace > 0.15) {
        *profile = ECHO_PROFILE_LZ; return "text";
    }
    if (f->delim > 0.03 && f->dg > 0.2 && f->lt > 0.25) {
        *profile = ECHO_PROFILE_BYTE; return "sensor";
    }
    *profile = ECHO_PROFILE_LZ; return "text";
}

/* ------------------------------------------------------------------ */
/* Encode / decode                                                     */
/* ------------------------------------------------------------------ */

static uint8_t *encode_payload(const uint8_t *in, size_t inlen,
                               unsigned profile, unsigned *lanes,
                               size_t *paylen) {
    if (profile == ECHO_PROFILE_RAW) {
        uint8_t *p = malloc(inlen ? inlen : 1);
        if (inlen) memcpy(p, in, inlen);
        *paylen = inlen; return p;
    }
    if (profile == ECHO_PROFILE_LZ || profile == ECHO_PROFILE_LZS) {
        FLZParams fp; FLZ_defaults(&fp);
        if (profile == ECHO_PROFILE_LZS) {
            fp.hashBits = 15; fp.candidates = 2; fp.minMatch = 4;
            fp.lazy = 1; fp.reps = 4; fp.insLimit = 32; fp.hashBytes = 4;
            fp.ofExact = 0;
        } else {
            fp.hashBits = 11; fp.candidates = 4; fp.minMatch = 5;
            fp.lazy = 2; fp.reps = 8; fp.insLimit = 4; fp.hashBytes = 8;
            fp.ofExact = 2;
        }
        size_t cap = FLZ_compressBound(inlen);
        uint8_t *p = malloc(cap);
        size_t dl = FLZ_compress(in, inlen, p, cap, &fp);
        if (!dl) { fprintf(stderr, "FLZ_compress failed: %s\n", FLZ_error()); exit(3); }
        *paylen = dl; return p;
    }
    if (profile == ECHO_PROFILE_BYTE) {
        size_t cap = inlen + 256;
        uint8_t *p = malloc(cap);
        size_t dl = 0;
        if (fb_encode(in, inlen, p, &dl) != 0) {
            fprintf(stderr, "fb_encode failed\n"); exit(3);
        }
        *paylen = dl; return p;
    }
    if (profile == ECHO_PROFILE_NUMERIC) {
        return echo_encode_numeric_auto(in, inlen, paylen, lanes);
    }
    /* ECHO_PROFILE_MAX */
    echo_init_tables();
    EchoPredictor pred;
    echo_predictor_init(&pred);
    uint8_t *p = echo_encode(in, inlen, paylen, &pred);
    echo_predictor_free(&pred);
    return p;
}

/* Decode in-process and return 1 on byte-exact round trip. */
static int verify_roundtrip(const uint8_t *in, size_t inlen,
                            const uint8_t *encoded, size_t enclen) {
    if (enclen < 8) return 0;
    uint64_t hdr = get_u64be(encoded);
    size_t orig = (size_t)(hdr & ((1ULL << 58) - 1));
    unsigned profile = (unsigned)((hdr >> 60) & 15);
    unsigned lanes = (unsigned)((hdr >> 58) & 3) + 1;
    const uint8_t *payload = encoded + 8;
    size_t paylen = enclen - 8;
    size_t outlen = 0;
    uint8_t *out = NULL;
    if (orig != inlen) return 0;

    if (profile == ECHO_PROFILE_RAW) {
        outlen = paylen;
        out = malloc(outlen ? outlen : 1);
        if (outlen) memcpy(out, payload, outlen);
    } else if (profile == ECHO_PROFILE_LZ || profile == ECHO_PROFILE_LZS) {
        outlen = orig; out = malloc(outlen ? outlen : 1);
        if (FLZ_decompress(payload, paylen, out, outlen) != outlen) return 0;
    } else if (profile == ECHO_PROFILE_BYTE) {
        outlen = orig; out = malloc(outlen ? outlen : 1);
        if (fb_decode(payload, paylen, out, outlen) != 0) return 0;
    } else if (profile == ECHO_PROFILE_NUMERIC) {
        out = echo_decode_numeric(payload, paylen, &outlen, orig, lanes);
    } else {
        echo_init_tables();
        EchoPredictor pred;
        echo_predictor_init(&pred);
        out = echo_decode(payload, paylen, &outlen, &pred, orig);
        echo_predictor_free(&pred);
    }
    int ok = out && outlen == inlen && memcmp(out, in, inlen) == 0;
    free(out);
    return ok;
}

int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr, "usage: %s <input> <encoded-output>\n", argv[0]);
        return 1;
    }
    size_t inlen;
    uint8_t *in = read_file(argv[1], &inlen);

    struct timespec t0, t1;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t0);

    size_t sn = inlen < SAMPLE_BYTES ? inlen : SAMPLE_BYTES;
    Features f;
    extract_features(in, sn, &f);
    unsigned profile = 0, lanes = 1;
    const char *family = classify(&f, &profile);

    size_t paylen = 0;
    uint8_t *payload = encode_payload(in, inlen, profile, &lanes, &paylen);
    uint8_t *out = malloc(paylen + 8);
    put_u64be(out, (uint64_t)inlen | ((uint64_t)(profile & 15) << 60) |
                   ((uint64_t)(lanes - 1) << 58));
    memcpy(out + 8, payload, paylen);
    size_t enclen = paylen + 8;

    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t1);
    double secs = (t1.tv_sec - t0.tv_sec) + (t1.tv_nsec - t0.tv_nsec) * 1e-9;

    write_file(argv[2], out, enclen);
    int ok = verify_roundtrip(in, inlen, out, enclen);

    printf("%s|%u|%zu|%zu|%.6f|%d|%.4f|%.4f|%.4f|%.4f|%.4f|%.4f|%.4f|%.4f|%.4f|%.4f|%d\n",
           family, profile, inlen, enclen, secs, ok,
           f.H, f.pr, f.dg, f.lt, f.delim, f.brace, f.zero, f.high,
           f.gram, f.d16, f.uniq);

    free(out); free(payload); free(in);
    return ok ? 0 : 4;
}
