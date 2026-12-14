/* quick timing probe: rough cost of one FLZ_compress per config */
#define _POSIX_C_SOURCE 200809L
#include "fastlz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static uint8_t *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *p = malloc((size_t)sz ? (size_t)sz : 1);
    if (fread(p, 1, (size_t)sz, f) != (size_t)sz) { perror("fread"); exit(1); }
    fclose(f); *n = (size_t)sz; return p;
}
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec * 1e-9; }

int main(int argc, char **argv) {
    size_t n; uint8_t *src = slurp(argv[1], &n);
    uint8_t *dst = malloc(FLZ_compressBound(n)); uint8_t *dec = malloc(n + 64);
    FLZParams p; FLZ_defaults(&p);
    /* a few representative points: defaults, lz, lzs, slowest-ish, fastest-ish */
    int cfgs[][11] = {
        {15,2,4,1,4,1,32,4,2048,0,0},   /* defaults */
        {11,4,5,2,8,1,4,8,2048,2,0},    /* lz */
        {15,2,4,1,4,1,32,4,2048,0,0},   /* lzs (=defaults) */
        {18,8,3,3,8,1,256,8,8192,1,1},  /* heavy */
        {10,1,8,0,0,0,0,4,256,0,0},     /* light */
    };
    for (unsigned c = 0; c < sizeof(cfgs)/sizeof(cfgs[0]); c++) {
        int *v = cfgs[c];
        p.hashBits=v[0]; p.candidates=v[1]; p.minMatch=v[2]; p.lazy=v[3];
        p.reps=v[4]; p.litCtx=v[5]; p.insLimit=v[6]; p.hashBytes=v[7];
        p.maxMatch=v[8]; p.ofExact=v[9]; p.nearRep=v[10];
        double t0=now(); size_t cs=FLZ_compress(src,n,dst,FLZ_compressBound(n),&p);
        double dt=now()-t0;
        double t1=now(); size_t ds=FLZ_decompress(dst,cs,dec,n);
        double dd=now()-t1;
        printf("cfg%u size=%zu enc=%.2fms(%.1fMB/s) dec=%.2fms roundtrip=%s\n",
               c, cs, dt*1e3, n/dt/1e6, dd*1e3,
               (ds==n && !memcmp(src,dec,n)) ? "OK" : "FAIL");
    }
    (void)argc; return 0;
}
