/* Decode-only in-process benchmark + byte-exact round-trip check.
 * usage: bench_dec FILE REPS [ROUNDS]
 * Compress once (FLZ_defaults), verify round trip, then time only
 * FLZ_decompress for REPS iterations x ROUNDS rounds; print median MB/s. */
#define _POSIX_C_SOURCE 200809L
#include "fastlz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* Thread CPU time: excludes time descheduled by other swarm agents. */
static double now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}
static int cmpd(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}
static uint8_t *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *p = (uint8_t *)malloc((size_t)sz + 64);
    if (!p) abort();
    if (fread(p, 1, (size_t)sz, f) != (size_t)sz) { perror("fread"); exit(1); }
    fclose(f); *n = (size_t)sz; return p;
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: %s FILE REPS [ROUNDS]\n", argv[0]); return 2; }
    size_t n;
    uint8_t *src = slurp(argv[1], &n);
    int reps = atoi(argv[2]);
    int rounds = argc > 3 ? atoi(argv[3]) : 5;
    if (reps < 1) reps = 1;
    if (rounds < 1) rounds = 1;
    FLZParams p;
    FLZ_defaults(&p);
    size_t cap = FLZ_compressBound(n);
    uint8_t *enc = (uint8_t *)malloc(cap + 64);
    uint8_t *dec = (uint8_t *)malloc(n + 64);
    size_t cs = FLZ_compress(src, n, enc, cap, &p);
    if (!cs) { fprintf(stderr, "compress failed: %s\n", FLZ_error()); return 1; }
    size_t ds = FLZ_decompress(enc, cs, dec, n + 64);
    if (ds != n || memcmp(dec, src, n)) {
        size_t bad = 0; while (bad < n && dec[bad] == src[bad]) bad++;
        fprintf(stderr, "ROUNDTRIP FAIL %s ds=%zu n=%zu first=%zu err=%s\n",
                argv[1], ds, n, bad, FLZ_error());
        return 1;
    }
    double t[64];
    if (rounds > 64) rounds = 64;
    for (int r = 0; r < rounds; r++) {
        double t0 = now();
        for (int k = 0; k < reps; k++) {
            ds = FLZ_decompress(enc, cs, dec, n + 64);
            if (ds != n) { fprintf(stderr, "decode failed rep %d: %s\n", k, FLZ_error()); return 1; }
        }
        t[r] = (now() - t0) / reps;
        if (memcmp(dec, src, n)) { fprintf(stderr, "ROUNDTRIP FAIL after round %d\n", r); return 1; }
    }
    qsort(t, (size_t)rounds, sizeof(double), cmpd);
    double med = t[rounds / 2];
    printf("%-20s %8zu -> %8zu  dec %8.2f MB/s (%8.3f ms)  ratio %.4f\n",
           argv[1], n, cs, n / med / 1e6, med * 1e3, (double)cs / (double)n);
    free(src); free(enc); free(dec);
    return 0;
}
