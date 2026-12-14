/* Same-process alternating A/B decode benchmark.
 * The baseline object is symbol-prefixed with objcopy (base_*).  Both
 * decoders consume the SAME compressed buffer; each iteration times one
 * baseline decode and one candidate decode back-to-back, so machine load
 * drift cancels out in the ratio.  usage: bench_ab FILE REPS [ROUNDS] */
#define _POSIX_C_SOURCE 200809L
#include "fastlz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

extern size_t base_FLZ_decompress(const uint8_t *, size_t, uint8_t *, size_t);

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
    if (fread(p, 1, (size_t)sz, f) != (size_t)sz) { perror("fread"); exit(1); }
    fclose(f); *n = (size_t)sz; return p;
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: %s FILE REPS [ROUNDS]\n", argv[0]); return 2; }
    size_t n;
    uint8_t *src = slurp(argv[1], &n);
    int reps = atoi(argv[2]);
    int rounds = argc > 3 ? atoi(argv[3]) : 3;
    if (reps < 1) reps = 1;
    if (rounds < 1) rounds = 1;
    FLZParams p;
    FLZ_defaults(&p);
    size_t cap = FLZ_compressBound(n);
    uint8_t *enc = (uint8_t *)malloc(cap + 64);
    uint8_t *da = (uint8_t *)malloc(n + 64), *db = (uint8_t *)malloc(n + 64);
    size_t cs = FLZ_compress(src, n, enc, cap, &p);
    if (!cs) { fprintf(stderr, "compress failed: %s\n", FLZ_error()); return 1; }
    if (base_FLZ_decompress(enc, cs, da, n + 64) != n || memcmp(da, src, n)) {
        fprintf(stderr, "BASE roundtrip FAIL\n"); return 1;
    }
    if (FLZ_decompress(enc, cs, db, n + 64) != n || memcmp(db, src, n)) {
        fprintf(stderr, "NEW roundtrip FAIL: %s\n", FLZ_error()); return 1;
    }
    double r[64], tbase_all = 0, tnew_all = 0;
    if (rounds > 64) rounds = 64;
    for (int rd = 0; rd < rounds; rd++) {
        double ta = 0, tb = 0;
        for (int k = 0; k < reps; k++) {
            /* Alternate order to cancel first-runner/cache bias. */
            if (k & 1) {
                double t0 = now();
                if (FLZ_decompress(enc, cs, db, n + 64) != n) { fprintf(stderr, "new dec fail: %s\n", FLZ_error()); return 1; }
                tb += now() - t0;
                t0 = now();
                if (base_FLZ_decompress(enc, cs, da, n + 64) != n) { fprintf(stderr, "base dec fail\n"); return 1; }
                ta += now() - t0;
            } else {
                double t0 = now();
                if (base_FLZ_decompress(enc, cs, da, n + 64) != n) { fprintf(stderr, "base dec fail\n"); return 1; }
                ta += now() - t0;
                t0 = now();
                if (FLZ_decompress(enc, cs, db, n + 64) != n) { fprintf(stderr, "new dec fail: %s\n", FLZ_error()); return 1; }
                tb += now() - t0;
            }
        }
        if (memcmp(da, db, n)) { fprintf(stderr, "A/B OUTPUT MISMATCH round %d\n", rd); return 1; }
        tbase_all += ta; tnew_all += tb;
        r[rd] = ta / tb;                /* >1 means candidate is faster */
    }
    qsort(r, (size_t)rounds, sizeof(double), cmpd);
    printf("%-20s base=%7.1f MB/s  new=%7.1f MB/s  ratio=%.3f\n",
           argv[1], (double)n * reps / tbase_all / 1e6,
           (double)n * reps / tnew_all / 1e6, r[rounds / 2]);
    free(src); free(enc); free(da); free(db);
    return 0;
}
