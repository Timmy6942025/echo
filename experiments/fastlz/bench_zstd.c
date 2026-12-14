/* Benchmark-only shim for libzstd: NOT part of the FastLZ codec.
 * Declares just enough of the C API to time ZSTD_compress in-process. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

extern size_t ZSTD_compressBound(size_t);
extern size_t ZSTD_compress(void*, size_t, const void*, size_t, int);
extern size_t ZSTD_decompress(void*, size_t, const void*, size_t);
extern unsigned ZSTD_isError(size_t);

static double now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}
static int cmpd(const void *a, const void *b) {
    double x = *(const double*)a, y = *(const double*)b;
    return (x > y) - (x < y);
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: %s file level [iters]\n", argv[0]); return 2; }
    FILE *f = fopen(argv[1], "rb");
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *src = malloc(n);
    fread(src, 1, n, f); fclose(f);
    int level = atoi(argv[2]);
    int iters = argc > 3 ? atoi(argv[3]) : 20;
    size_t cap = ZSTD_compressBound(n);
    unsigned char *dst = malloc(cap), *dec = malloc(n);
    size_t cs = 0;
    for (int i = 0; i < 3; i++) cs = ZSTD_compress(dst, cap, src, n, level);
    if (ZSTD_isError(cs)) { fprintf(stderr, "compress error\n"); return 1; }
    if (ZSTD_decompress(dec, n, dst, cs) != (size_t)n || memcmp(dec, src, n)) {
        fprintf(stderr, "roundtrip FAIL\n"); return 1;
    }
    double et[3], dt[3];
    for (int r = 0; r < 3; r++) {
        double t0 = now();
        for (int i = 0; i < iters; i++) ZSTD_compress(dst, cap, src, n, level);
        et[r] = (now() - t0) / iters;
        t0 = now();
        for (int i = 0; i < iters; i++) ZSTD_decompress(dec, n, dst, cs);
        dt[r] = (now() - t0) / iters;
    }
    qsort(et, 3, sizeof(double), cmpd);
    qsort(dt, 3, sizeof(double), cmpd);
    printf("%s level=%d size=%zu enc=%.2f MB/s (%.3f ms) dec=%.2f MB/s\n",
           argv[1], level, cs, n / et[1] / 1e6, et[1] * 1e3, n / dt[1] / 1e6);
    return 0;
}
