#define _POSIX_C_SOURCE 200809L
/* Standalone benchmark harness: compress/decompress one file, verify
 * byte-exact round trip, time encode (best of N runs) and decode.
 * Build once against fastlz_ref.c (canonical Huffman baseline) and once
 * against fastlz_fse.c (tANS/FSE literals). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include "fastlz.h"

static uint8_t *readfile(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(2); }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = (uint8_t *)malloc((size_t)sz + 1);
    if (!buf || sz < 0 || fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
        fprintf(stderr, "read failed: %s\n", path); exit(2);
    }
    fclose(f);
    *n = (size_t)sz;
    return buf;
}

static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: bench FILE [reps] [mode]\n"); return 2; }
    const char *path = argv[1];
    int reps = argc > 2 ? atoi(argv[2]) : 7;
    if (reps < 1) reps = 1;
    const char *mode = argc > 3 ? argv[3] : "default";

    size_t n;
    uint8_t *src = readfile(path, &n);
    FLZParams p;
    FLZ_defaults(&p);
    if (!strcmp(mode, "plz")) {
        p.hashBits = 11; p.candidates = 4; p.minMatch = 5;
        p.lazy = 2; p.reps = 8; p.insLimit = 4; p.hashBytes = 8;
        p.ofExact = 2;
    }

    size_t cap = FLZ_compressBound(n);
    uint8_t *dst = (uint8_t *)malloc(cap);
    uint8_t *out = (uint8_t *)malloc(n + 1);
    if (!dst || !out) { fprintf(stderr, "oom\n"); return 2; }

    size_t cs = FLZ_compress(src, n, dst, cap, &p);
    if (!cs) { fprintf(stderr, "compress failed: %s\n", FLZ_error()); return 3; }

    size_t ds = FLZ_decompress(dst, cs, out, n);
    if (ds != n || (n && memcmp(src, out, n))) {
        fprintf(stderr, "ROUNDTRIP FAIL %s: got %zu want %zu err=%s\n",
                path, ds, n, FLZ_error());
        return 4;
    }

    double best_enc = 1e30, best_dec = 1e30;
    for (int r = 0; r < reps; r++) {
        double t0 = now();
        size_t c = FLZ_compress(src, n, dst, cap, &p);
        double t1 = now();
        if (!c) { fprintf(stderr, "compress failed (rep): %s\n", FLZ_error()); return 3; }
        double t2 = now();
        size_t d = FLZ_decompress(dst, c, out, n);
        double t3 = now();
        if (d != n || (n && memcmp(src, out, n))) {
            fprintf(stderr, "ROUNDTRIP FAIL (rep) %s\n", path); return 4;
        }
        if (t1 - t0 < best_enc) best_enc = t1 - t0;
        if (t3 - t2 < best_dec) best_dec = t3 - t2;
    }

    /* name raw compressed enc_s dec_s */
    printf("%s\t%zu\t%zu\t%.9f\t%.9f\n", path, n, cs, best_enc, best_dec);
    free(src); free(dst); free(out);
    return 0;
}
