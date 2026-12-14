/* Paired A/B harness: core (baseline) vs neon fastlz in ONE process.
 * Both implementations are linked with renamed public symbols, so alternating
 * trials share cache state and the same process-CPU-time clock.
 *
 * Usage: ab_harness MODE INFILE ITERS REPS
 *   MODE = lz | lzs
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "fastlz.h"

size_t FLZ_compress_base(const uint8_t *, size_t, uint8_t *, size_t, const FLZParams *);
size_t FLZ_compress_neon(const uint8_t *, size_t, uint8_t *, size_t, const FLZParams *);
void FLZ_defaults_base(FLZParams *);
const char *FLZ_error_base(void);

static uint8_t *read_file(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(2); }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *p = malloc((size_t)sz ? (size_t)sz : 1);
    if (fread(p, 1, (size_t)sz, f) != (size_t)sz) { perror("fread"); exit(2); }
    fclose(f); *n = (size_t)sz; return p;
}
static double now(void) {
    struct timespec t; clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}
static int cmpd(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}
static double median(double *v, size_t n) {
    qsort(v, n, sizeof(double), cmpd);
    return v[n / 2];
}

int main(int argc, char **argv) {
    if (argc < 5) { fprintf(stderr, "usage: MODE IN ITERS REPS\n"); return 2; }
    int mode = !strcmp(argv[1], "lz") ? 0 : !strcmp(argv[1], "lzs") ? 1 : -1;
    if (mode < 0) { fprintf(stderr, "bad mode\n"); return 2; }
    size_t n, iters = strtoull(argv[3], NULL, 10), reps = strtoull(argv[4], NULL, 10);
    uint8_t *in = read_file(argv[2], &n);
    size_t cap = n + 65536;
    uint8_t *db = malloc(cap), *dn = malloc(cap);
    FLZParams pb, pn;
    FLZ_defaults_base(&pb); pn = pb;
    if (mode == 0) {
        pb.hashBits = 11; pb.candidates = 4; pb.minMatch = 5; pb.lazy = 2;
        pb.reps = 8; pb.insLimit = 4; pb.hashBytes = 8; pb.ofExact = 2;
    } else {
        pb.hashBits = 15; pb.candidates = 2; pb.minMatch = 4; pb.lazy = 1;
        pb.reps = 4; pb.insLimit = 32; pb.hashBytes = 4; pb.ofExact = 0;
    }
    pn = pb;
    double *tb = malloc(reps * sizeof(double)), *tn = malloc(reps * sizeof(double));
    size_t cb = 0, cn = 0;
    for (size_t r = 0; r < reps; r++) {
        if ((r & 1) == 0) {
            double t0 = now();
            for (size_t i = 0; i < iters; i++) {
                cb = FLZ_compress_base(in, n, db, cap, &pb);
                if (!cb) { fprintf(stderr, "base fail: %s\n", FLZ_error_base()); return 1; }
            }
            tb[r] = now() - t0;
            t0 = now();
            for (size_t i = 0; i < iters; i++) {
                cn = FLZ_compress_neon(in, n, dn, cap, &pn);
                if (!cn) { fprintf(stderr, "neon fail\n"); return 1; }
            }
            tn[r] = now() - t0;
        } else {
            double t0 = now();
            for (size_t i = 0; i < iters; i++) {
                cn = FLZ_compress_neon(in, n, dn, cap, &pn);
                if (!cn) { fprintf(stderr, "neon fail\n"); return 1; }
            }
            tn[r] = now() - t0;
            t0 = now();
            for (size_t i = 0; i < iters; i++) {
                cb = FLZ_compress_base(in, n, db, cap, &pb);
                if (!cb) { fprintf(stderr, "base fail: %s\n", FLZ_error_base()); return 1; }
            }
            tb[r] = now() - t0;
        }
    }
    double mb = median(tb, reps), mn = median(tn, reps);
    int identical = (cb == cn) && (memcmp(db, dn, cb) == 0);
    printf("%-7s n=%-7zu base_bytes=%-7zu neon_bytes=%-7zu base_mbs=%7.3f neon_mbs=%7.3f speedup=%+6.2f%% identical=%s\n",
           argv[1], n, cb, cn, (double)n * iters / mb / 1e6,
           (double)n * iters / mn / 1e6,
           (mb / mn - 1.0) * 100.0, identical ? "YES" : "NO");
    free(in); free(db); free(dn); free(tb); free(tn);
    return identical ? 0 : 1;
}
