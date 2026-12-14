/* Standalone benchmark harness for fastlz.c / fb.c.
 * Usage: bench_harness MODE INFILE OUTFILE ITERS [REPS]
 *   MODE = lz | lzs | byte
 * Times compression (best of REPS trials of ITERS calls each), writes the
 * final stream to OUTFILE so byte-exact comparisons are possible.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "fastlz.h"
#include "fb.h"

static uint8_t *read_file(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *p = malloc((size_t)sz ? (size_t)sz : 1);
    if (fread(p, 1, (size_t)sz, f) != (size_t)sz) { perror("fread"); exit(1); }
    fclose(f); *n = (size_t)sz; return p;
}
/* Use process CPU time: excludes time preempted by other swarm agents. */
static double now(void) {
    struct timespec t; clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}
static int cmpd(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static size_t do_compress(const uint8_t *in, size_t n, uint8_t *dst, size_t cap,
                          int mode) {
    if (mode == 0) { /* lz */
        FLZParams fp; FLZ_defaults(&fp);
        fp.hashBits = 11; fp.candidates = 4; fp.minMatch = 5;
        fp.lazy = 2; fp.reps = 8; fp.insLimit = 4; fp.hashBytes = 8;
        fp.ofExact = 2;
        return FLZ_compress(in, n, dst, cap, &fp);
    } else if (mode == 1) { /* lzs */
        FLZParams fp; FLZ_defaults(&fp);
        fp.hashBits = 15; fp.candidates = 2; fp.minMatch = 4;
        fp.lazy = 1; fp.reps = 4; fp.insLimit = 32; fp.hashBytes = 4;
        fp.ofExact = 0;
        return FLZ_compress(in, n, dst, cap, &fp);
    } else {
        size_t dl = 0;
        if (fb_encode(in, n, dst, &dl) != 0) { fprintf(stderr, "fb_encode failed\n"); exit(1); }
        return dl;
    }
}

int main(int argc, char **argv) {
    if (argc < 5) { fprintf(stderr, "usage: MODE IN OUT ITERS [REPS]\n"); return 1; }
    const char *mname = argv[1];
    int mode;
    if (!strcmp(mname, "lz")) mode = 0;
    else if (!strcmp(mname, "lzs")) mode = 1;
    else if (!strcmp(mname, "byte")) mode = 2;
    else { fprintf(stderr, "bad mode\n"); return 1; }
    size_t n, iters = strtoull(argv[4], NULL, 10), reps = (argc >= 6) ? strtoull(argv[5], NULL, 10) : 5;
    uint8_t *in = read_file(argv[2], &n);
    size_t cap = n + 65536;
    uint8_t *dst = malloc(cap + 64);
    size_t cs = 0;
    double *ts = malloc(reps * sizeof(double));
    for (size_t r = 0; r < reps; r++) {
        double t0 = now();
        for (size_t i = 0; i < iters; i++) {
            cs = do_compress(in, n, dst, cap, mode);
            if (!cs) { fprintf(stderr, "compress failed: %s\n", FLZ_error()); return 1; }
        }
        ts[r] = now() - t0;
    }
    qsort(ts, reps, sizeof(double), cmpd);
    double med = ts[reps / 2];
    FILE *f = fopen(argv[3], "wb");
    if (!f || fwrite(dst, 1, cs, f) != cs) { perror("write"); return 1; }
    fclose(f);
    printf("%s n=%zu compressed=%zu mbs=%.3f median_secs=%.6f min_secs=%.6f\n",
           mname, n, cs, (double)n * (double)iters / med / 1e6, med, ts[0]);
    free(in); free(dst);
    return 0;
}
