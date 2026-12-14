/* Paired wall-clock A/B benchmark reporting encode MB/s.
 * usage: dual_wall [-i PAIRS] [-b BATCH] FILE... */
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

static double now(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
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
    if (fread(p, 1, (size_t)sz, f) != (size_t)sz) { perror("read"); exit(1); }
    fclose(f); *n = (size_t)sz; return p;
}

int main(int argc, char **argv) {
    int pairs = 11, batch = 6;
    int i = 1;
    if (i < argc && strcmp(argv[i], "-i") == 0) { pairs = atoi(argv[++i]); i++; }
    if (i < argc && strcmp(argv[i], "-b") == 0) { batch = atoi(argv[++i]); i++; }
    FLZParams p;
    FLZ_defaults(&p);
    p.hashBits = 11; p.candidates = 4; p.minMatch = 5;
    p.lazy = 2; p.reps = 8; p.insLimit = 4; p.hashBytes = 8;
    p.ofExact = 2;
    printf("pairs=%d batch=%d profile=lz (clock_gettime, load-noisy)\n", pairs, batch);
    for (; i < argc; i++) {
        size_t n; uint8_t *src = slurp(argv[i], &n);
        size_t cap = FLZ_compressBound(n);
        uint8_t *db = (uint8_t *)malloc(cap+64), *do_ = (uint8_t *)malloc(cap+64);
        uint8_t *dec = (uint8_t *)malloc(n+64);
        size_t cb = base_compress(src,n,db,cap,&p);
        size_t co = FLZ_compress(src,n,do_,cap,&p);
        int ident = (cb==co) && memcmp(db,do_,cb)==0;
        if (FLZ_decompress(do_,co,dec,n) != n || memcmp(dec,src,n)) {
            fprintf(stderr, "%s: ROUNDTRIP FAIL\n", argv[i]); return 1;
        }
        double tb[pairs], to[pairs];
        for (int r = 0; r < pairs; r++) {
            double t0;
            if (r & 1) {
                t0=now(); for(int k=0;k<batch;k++) base_compress(src,n,db,cap,&p); tb[r]=(now()-t0)/batch;
                t0=now(); for(int k=0;k<batch;k++) FLZ_compress(src,n,do_,cap,&p);  to[r]=(now()-t0)/batch;
            } else {
                t0=now(); for(int k=0;k<batch;k++) FLZ_compress(src,n,do_,cap,&p);  to[r]=(now()-t0)/batch;
                t0=now(); for(int k=0;k<batch;k++) base_compress(src,n,db,cap,&p); tb[r]=(now()-t0)/batch;
            }
        }
        qsort(tb,pairs,sizeof(double),cmpd); qsort(to,pairs,sizeof(double),cmpd);
        double mb=tb[pairs/2], mo=to[pairs/2];
        printf("%-14s %8zu->%8zu  base %7.3f MB/s  opt %7.3f MB/s  ratio %5.3fx  %s\n",
               argv[i], n, co, n/mb/1e6, n/mo/1e6, mb/mo, ident?"BYTE-IDENTICAL":"DIFFER!");
        fflush(stdout);
        free(src); free(db); free(do_); free(dec);
    }
    return 0;
}
