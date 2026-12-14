/* Measure FLZ_compress stage timings using the FLZ_STATS instrumentation
 * compiled into fastlz_base.c. Reports parse ms and entropy ms per file. */
#include "fastlz_base.c"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now_ms(void) {
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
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
    init_tables();
    FLZParams p; FLZ_defaults(&p);
    p.hashBits = 11; p.candidates = 4; p.minMatch = 5;
    p.lazy = 2; p.reps = 8; p.insLimit = 4; p.hashBytes = 8;
    p.ofExact = 2; p.litCtx = 1;
    for (int a = 1; a < argc; a++) {
        size_t n; uint8_t *src = slurp(argv[a], &n);
        uint8_t *out = malloc(FLZ_compressBound(n));
        /* warm up */
        FLZ_compress(src, n, out, FLZ_compressBound(n), &p);
        double t0 = now_ms();
        size_t cs = FLZ_compress(src, n, out, FLZ_compressBound(n), &p);
        double t1 = now_ms();
        fprintf(stderr, "TOTAL %-16s size=%zu total=%.3f ms\n", argv[a], cs, t1 - t0);
        free(src); free(out);
    }
    return 0;
}
