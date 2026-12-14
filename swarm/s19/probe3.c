#define _POSIX_C_SOURCE 200809L
#include "fastlz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static uint8_t *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb"); if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *p = malloc((size_t)sz ? (size_t)sz : 1);
    if (fread(p, 1, (size_t)sz, f) != (size_t)sz) { perror("fread"); exit(1); }
    fclose(f); *n = (size_t)sz; return p;
}
static double now(void) { struct timespec t; clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
    return t.tv_sec + t.tv_nsec * 1e-9; }
static int cmpd(const void *a, const void *b) { double x=*(const double*)a,y=*(const double*)b; return (x>y)-(x<y); }
int main(int argc, char **argv) {
    size_t n; uint8_t *src = slurp(argv[1], &n);
    uint8_t *dst = malloc(FLZ_compressBound(n)); uint8_t *dec = malloc(n + 64);
    FLZParams p; FLZ_defaults(&p);
    p.hashBits=11; p.candidates=4; p.minMatch=5; p.lazy=2; p.reps=8;
    p.insLimit=4; p.hashBytes=8; p.ofExact=2;
    double ts[9]; size_t cs=0;
    for (int i=0;i<9;i++) { double t0=now();
        cs=FLZ_compress(src,n,dst,FLZ_compressBound(n),&p); ts[i]=now()-t0; }
    qsort(ts,9,sizeof(double),cmpd);
    printf("size=%zu times(ms):", cs);
    for(int i=0;i<9;i++) printf(" %.2f",ts[i]*1e3);
    printf(" median mbps=%.2f\n", n/ts[4]/1e6);
    size_t ds=FLZ_decompress(dst,cs,dec,n);
    printf("roundtrip=%s ds=%zu\n", (ds==n&&!memcmp(src,dec,n))?"OK":"FAIL", ds);
    (void)argc; return 0;
}
