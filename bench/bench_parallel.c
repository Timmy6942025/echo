/* In-process parallel throughput: pturbo (pthreads) vs zstd multi-threaded
 * encode.  zstd has no multithreaded decoder, so its decode is single-thread.
 *
 * Build:
 *   gcc -O3 -mcpu=native -std=c11 -o /tmp/echo_parallel bench_parallel.c \
 *       src/pturbo.c src/turbo.c -lm -lpthread -l:libzstd.so.1
 * Usage: echo_parallel <file> [iterations] [threads]
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <stdint.h>
#include "pturbo.h"

typedef struct ZSTD_CCtx_s ZSTD_CCtx;
typedef struct ZSTD_DCtx_s ZSTD_DCtx;
extern ZSTD_CCtx *ZSTD_createCCtx(void);
extern size_t ZSTD_freeCCtx(ZSTD_CCtx *);
extern size_t ZSTD_CCtx_setParameter(ZSTD_CCtx *, int, int);
extern size_t ZSTD_compress2(ZSTD_CCtx *, void *, size_t, const void *, size_t);
extern ZSTD_DCtx *ZSTD_createDCtx(void);
extern size_t ZSTD_freeDCtx(ZSTD_DCtx *);
extern size_t ZSTD_decompressDCtx(ZSTD_DCtx *, void *, size_t, const void *, size_t);
extern size_t ZSTD_compressBound(size_t);
extern unsigned ZSTD_isError(size_t);

#define ZSTD_c_compressionLevel 100
#define ZSTD_c_nbWorkers        400

static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC_RAW, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
}

static int cmp(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y ? 1 : 0;
}

static double median(double *t, int n) {
    qsort(t, n, sizeof(double), cmp);
    return t[n / 2];
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: %s <file> [iters] [threads]\n", argv[0]); return 1; }
    int R = argc > 2 ? atoi(argv[2]) : 31;
    int th = argc > 3 ? atoi(argv[3]) : 4;
    if (R < 5) R = 5;

    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror("open"); return 1; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *src = malloc(n ? (size_t)n : 1);
    if (n && fread(src, 1, (size_t)n, f) != (size_t)n) { fprintf(stderr, "read\n"); return 1; }
    fclose(f);

    size_t ol = 0;
    uint8_t *pt = pturbo_encode(src, (size_t)n, &ol, th);
    if (!pt) { fprintf(stderr, "pturbo encode failed\n"); return 1; }
    size_t pdlen = 0;
    uint8_t *pd = pturbo_decode(pt, ol, &pdlen);
    if (!pd || pdlen != (size_t)n || memcmp(pd, src, (size_t)n)) { fprintf(stderr, "pturbo mismatch\n"); return 1; }

    ZSTD_CCtx *cc = ZSTD_createCCtx();
    ZSTD_DCtx *dc = ZSTD_createDCtx();
    ZSTD_CCtx_setParameter(cc, ZSTD_c_compressionLevel, 1);
    ZSTD_CCtx_setParameter(cc, ZSTD_c_nbWorkers, th);
    size_t zcap = ZSTD_compressBound((size_t)n);
    uint8_t *z = malloc(zcap), *zd = malloc(n ? (size_t)n : 1);
    size_t zl = ZSTD_compress2(cc, z, zcap, src, (size_t)n);
    if (ZSTD_isError(zl) || ZSTD_decompressDCtx(dc, zd, (size_t)n, z, zl) != (size_t)n ||
        memcmp(zd, src, (size_t)n)) { fprintf(stderr, "zstd mismatch\n"); return 1; }

    double *pe = malloc(R * sizeof(double)), *pd_t = malloc(R * sizeof(double));
    double *ze = malloc(R * sizeof(double)), *zd_t = malloc(R * sizeof(double));
    for (int i = 0; i < R; i++) {
        double t;
        if (i & 1) {
            t = now(); zl = ZSTD_compress2(cc, z, zcap, src, (size_t)n); ze[i] = now() - t;
            t = now(); free(pt); pt = pturbo_encode(src, (size_t)n, &ol, th); pe[i] = now() - t;
        } else {
            t = now(); free(pt); pt = pturbo_encode(src, (size_t)n, &ol, th); pe[i] = now() - t;
            t = now(); zl = ZSTD_compress2(cc, z, zcap, src, (size_t)n); ze[i] = now() - t;
        }
        if (i & 1) {
            t = now(); ZSTD_decompressDCtx(dc, zd, (size_t)n, z, zl); zd_t[i] = now() - t;
            t = now(); free(pd); pd = pturbo_decode(pt, ol, &pdlen); pd_t[i] = now() - t;
        } else {
            t = now(); free(pd); pd = pturbo_decode(pt, ol, &pdlen); pd_t[i] = now() - t;
            t = now(); ZSTD_decompressDCtx(dc, zd, (size_t)n, z, zl); zd_t[i] = now() - t;
        }
    }
    printf("%s raw=%ld threads=%d pt=%zu zstd=%zu\n", argv[1], n, th, ol, zl);
    printf("pt-enc   %.1f MB/s\n", n / median(pe, R) / 1e6);
    printf("zstd-enc %.1f MB/s\n", n / median(ze, R) / 1e6);
    printf("pt-dec   %.1f MB/s\n", n / median(pd_t, R) / 1e6);
    printf("zstd-dec %.1f MB/s\n", n / median(zd_t, R) / 1e6);
    return 0;
}
