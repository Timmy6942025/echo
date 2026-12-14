/* Paired A/B benchmark: baseline vs optimized FastLZ in one process.
 *
 * Links base/fastlz.c with symbols renamed (base_*) plus the optimized
 * fastlz.c, interleaves their compress runs so external load affects both
 * equally, and reports median times and the speedup ratio.
 *
 * Also verifies, on every rep, that:
 *   - both compressors emit byte-identical compressed streams
 *   - both decompress byte-exactly back to the source
 *
 * Usage: bench_pair PROFILE REPS FILE...
 */
#define _POSIX_C_SOURCE 200809L
#include "fastlz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* Renamed baseline entry points. */
size_t base_compressBound(size_t n);
size_t base_compress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap,
                     const FLZParams *p);
size_t base_decompress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
const char *base_error(void);
void base_defaults(FLZParams *p);

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}
static int cmpd(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}
static uint8_t *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *p = malloc(sz ? (size_t)sz : 1);
    if (fread(p, 1, (size_t)sz, f) != (size_t)sz) { perror("fread"); exit(1); }
    fclose(f); *n = (size_t)sz; return p;
}
static void params_for(const char *prof, FLZParams *p) {
    FLZ_defaults(p);
    if (!strcmp(prof, "lz")) {
        p->hashBits = 11; p->candidates = 4; p->minMatch = 5;
        p->lazy = 2; p->reps = 8; p->insLimit = 4; p->hashBytes = 8;
        p->ofExact = 2;
    } else if (!strcmp(prof, "lzs")) {
        p->hashBits = 15; p->candidates = 2; p->minMatch = 4;
        p->lazy = 1; p->reps = 4; p->insLimit = 32; p->hashBytes = 4;
        p->ofExact = 0;
    } else if (!strcmp(prof, "default")) {
        /* FLZ_defaults() as-is */
    } else { fprintf(stderr, "bad profile %s\n", prof); exit(2); }
}

int main(int argc, char **argv) {
    if (argc < 4) {
        fprintf(stderr, "usage: bench_pair lz|lzs|default REPS FILE...\n"); return 2;
    }
    const char *prof = argv[1];
    int reps = atoi(argv[2]);
    if (reps < 1) reps = 1;
    printf("# profile=%s reps=%d\n", prof, reps);
    printf("%-20s %10s %10s %9s %9s %9s %9s %8s %9s %9s\n",
           "file", "raw", "clen", "base_med", "opt_med", "base_min", "opt_min",
           "sp_min", "sp_med", "MB/s_opt");
    for (int a = 3; a < argc; a++) {
        size_t n;
        uint8_t *src = slurp(argv[a], &n);
        size_t cap = FLZ_compressBound(n);
        uint8_t *db = malloc(cap + 64), *do_ = malloc(cap + 64);
        uint8_t *dec = malloc(n + 64);
        double *tb = malloc((size_t)reps * sizeof(double));
        double *to = malloc((size_t)reps * sizeof(double));
        FLZParams p; params_for(prof, &p);
        size_t clen = 0;
        int ok = 1;
        for (int r = 0; r < reps; r++) {
            double t0, t1, tbv, tov;
            if ((r & 1) == 0) {
                t0 = now_ms();
                size_t cb = base_compress(src, n, db, cap, &p);
                t1 = now_ms(); tbv = t1 - t0;
                t0 = now_ms();
                size_t co = FLZ_compress(src, n, do_, cap, &p);
                t1 = now_ms(); tov = t1 - t0;
                if (cb != co || memcmp(db, do_, cb)) {
                    fprintf(stderr, "%s: OUTPUT MISMATCH rep %d base=%zu opt=%zu\n",
                            argv[a], r, cb, co); ok = 0;
                }
                clen = cb;
            } else {
                t0 = now_ms();
                size_t co = FLZ_compress(src, n, do_, cap, &p);
                t1 = now_ms(); tov = t1 - t0;
                t0 = now_ms();
                size_t cb = base_compress(src, n, db, cap, &p);
                t1 = now_ms(); tbv = t1 - t0;
                if (cb != co || memcmp(db, do_, cb)) {
                    fprintf(stderr, "%s: OUTPUT MISMATCH rep %d base=%zu opt=%zu\n",
                            argv[a], r, cb, co); ok = 0;
                }
            }
            tb[r] = tbv; to[r] = tov;
            /* round-trip on both streams */
            size_t ds_b = base_decompress(db, clen, dec, n + 64);
            if (ds_b != n || memcmp(dec, src, n)) {
                fprintf(stderr, "%s: BASE ROUNDTRIP FAIL rep %d\n", argv[a], r); ok = 0;
            }
            size_t ds_o = FLZ_decompress(do_, clen, dec, n + 64);
            if (ds_o != n || memcmp(dec, src, n)) {
                fprintf(stderr, "%s: OPT ROUNDTRIP FAIL rep %d\n", argv[a], r); ok = 0;
            }
        }
        qsort(tb, (size_t)reps, sizeof(double), cmpd);
        qsort(to, (size_t)reps, sizeof(double), cmpd);
        double mb = tb[reps / 2], mo = to[reps / 2];
        double nb = tb[0], no = to[0]; /* minima: interference only adds time */
        const char *base = strrchr(argv[a], '/');
        base = base ? base + 1 : argv[a];
        printf("%-20s %10zu %10zu %9.3f %9.3f %9.3f %9.3f %8.3f %9.3f %9.3f %s\n",
               base, n, clen, mb, mo, nb, no, nb / no, mb / mo,
               (double)n / no / 1000.0, ok ? "OK" : "FAIL");
        if (!ok) return 1;
        free(src); free(db); free(do_); free(dec); free(tb); free(to);
    }
    return 0;
}
