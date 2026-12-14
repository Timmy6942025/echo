/* Paired A/B benchmark: baseline vs optimized FastLZ in one process.
 * Links base/fastlz.c with public symbols renamed via -D macros and the
 * working fastlz.c unrenamed. Interleaves batch measurements to cancel drift.
 * Timing uses cntvct_el0 (fixed-frequency architected counter on aarch64).
 *
 * usage: dual [-i PAIRS] [-b BATCH] FILE...
 */
#define _POSIX_C_SOURCE 200809L
#include "fastlz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

extern const char *base_error(void);
extern void base_defaults(FLZParams *p);
extern size_t base_compressBound(size_t n);
extern size_t base_compress(const uint8_t *src, size_t n, uint8_t *dst,
                            size_t cap, const FLZParams *p);
extern size_t base_decompress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);

static inline unsigned long long cyc(void) {
    unsigned long long v;
#if defined(__aarch64__)
    asm volatile("mrs %0, cntvct_el0" : "=r"(v));
#else
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    v = (unsigned long long)ts.tv_sec * 1000000000ull + ts.tv_nsec;
#endif
    return v;
}
static int cmpu(const void *a, const void *b) {
    unsigned long long x = *(const unsigned long long *)a, y = *(const unsigned long long *)b;
    return (x > y) - (x < y);
}
static uint8_t *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *p = (uint8_t *)malloc((size_t)sz + 64);
    if (fread(p, 1, (size_t)sz, f) != (size_t)sz) { perror("read"); exit(1); }
    fclose(f); *n = (size_t)sz; return p;
}

int main(int argc, char **argv) {
    int pairs = 15, batch = 3;
    int i = 1;
    if (i < argc && strcmp(argv[i], "-i") == 0) { pairs = atoi(argv[++i]); i++; }
    if (i < argc && strcmp(argv[i], "-b") == 0) { batch = atoi(argv[++i]); i++; }

    FLZParams p;
    FLZ_defaults(&p);
    p.hashBits = 11; p.candidates = 4; p.minMatch = 5;
    p.lazy = 2; p.reps = 8; p.insLimit = 4; p.hashBytes = 8;
    p.ofExact = 2;

    printf("pairs=%d batch=%d  profile=lz\n", pairs, batch);
    for (; i < argc; i++) {
        size_t n;
        uint8_t *src = slurp(argv[i], &n);
        size_t cap = FLZ_compressBound(n);
        uint8_t *db = (uint8_t *)malloc(cap + 64), *do_ = (uint8_t *)malloc(cap + 64);
        uint8_t *dec = (uint8_t *)malloc(n + 64);
        memset(db, 0xcc, cap + 64); memset(do_, 0xcc, cap + 64);

        size_t cb = base_compress(src, n, db, cap, &p);
        size_t co = FLZ_compress(src, n, do_, cap, &p);
        if (!cb || !co) { fprintf(stderr, "%s: compress failed base=%zu opt=%zu\n", argv[i], cb, co); return 1; }
        int identical = (cb == co) && (memcmp(db, do_, cb) == 0);
        size_t ds = FLZ_decompress(do_, co, dec, n + 64);
        if (ds != n || memcmp(dec, src, n)) {
            fprintf(stderr, "%s: ROUNDTRIP FAIL ds=%zu n=%zu err=%s\n", argv[i], ds, n, FLZ_error());
            return 1;
        }

        unsigned long long tb[pairs], to[pairs];
        for (int r = 0; r < pairs; r++) {
            if (r & 1) {
                unsigned long long t0 = cyc();
                for (int k = 0; k < batch; k++) base_compress(src, n, db, cap, &p);
                tb[r] = cyc() - t0;
                t0 = cyc();
                for (int k = 0; k < batch; k++) FLZ_compress(src, n, do_, cap, &p);
                to[r] = cyc() - t0;
            } else {
                unsigned long long t0 = cyc();
                for (int k = 0; k < batch; k++) FLZ_compress(src, n, do_, cap, &p);
                to[r] = cyc() - t0;
                t0 = cyc();
                for (int k = 0; k < batch; k++) base_compress(src, n, db, cap, &p);
                tb[r] = cyc() - t0;
            }
        }
        qsort(tb, pairs, sizeof(unsigned long long), cmpu);
        qsort(to, pairs, sizeof(unsigned long long), cmpu);
        unsigned long long mb = tb[pairs/2], mo = to[pairs/2];
        printf("%-14s %8zu->%8zu  base %6.2f  opt %6.2f (cyc/byte)  speedup %5.3fx  %s\n",
               argv[i], n, co, (double)mb/n/batch, (double)mo/n/batch, (double)mb/mo,
               identical ? "BYTE-IDENTICAL" : "DIFFER!");
        fflush(stdout);
        free(src); free(db); free(do_); free(dec);
    }
    return 0;
}
