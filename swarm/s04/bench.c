/* In-process benchmark + round-trip verification for FastLZ.
 * 3 outer repeats, median of the three reported. */
#include "fastlz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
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
    uint8_t *p = (uint8_t *)malloc(sz + 64);
    if (fread(p, 1, sz, f) != (size_t)sz) { perror("read"); exit(1); }
    fclose(f); *n = (size_t)sz; return p;
}

int main(int argc, char **argv) {
    FLZParams p;
    FLZ_defaults(&p);
    int iters = 20;
    int i = 1;
    if (i < argc && strcmp(argv[i], "-i") == 0) { iters = atoi(argv[++i]); i++; }
    /* optional key=value parameter overrides */
    while (i < argc && strchr(argv[i], '=')) {
        char *eq = strchr(argv[i], '='); *eq = 0;
        int v = atoi(eq + 1);
        if (!strcmp(argv[i], "hb")) p.hashBits = v;
        else if (!strcmp(argv[i], "c")) p.candidates = v;
        else if (!strcmp(argv[i], "m")) p.minMatch = v;
        else if (!strcmp(argv[i], "lazy")) p.lazy = v;
        else if (!strcmp(argv[i], "r")) p.reps = v;
        else if (!strcmp(argv[i], "ctx")) p.litCtx = v;
        else if (!strcmp(argv[i], "ins")) p.insLimit = v;
        else if (!strcmp(argv[i], "hbytes")) p.hashBytes = v;
        else if (!strcmp(argv[i], "mm")) p.maxMatch = v;
        else if (!strcmp(argv[i], "ofexact")) p.ofExact = v;
        else if (!strcmp(argv[i], "nearrep")) p.nearRep = v;
        else if (!strcmp(argv[i], "lskip")) p.lazySkip = v;
        else { fprintf(stderr, "unknown param %s\n", argv[i]); return 2; }
        i++;
    }
    printf("params hb=%d c=%d m=%d lazy=%d r=%d ctx=%d ins=%d hbytes=%d mm=%d ofexact=%d iters=%d\n",
           p.hashBits, p.candidates, p.minMatch, p.lazy, p.reps, p.litCtx,
           p.insLimit, p.hashBytes, p.maxMatch, p.ofExact, iters);
    for (; i < argc; i++) {
        size_t n;
        uint8_t *src = slurp(argv[i], &n);
        size_t cap = FLZ_compressBound(n);
        uint8_t *dst = (uint8_t *)malloc(cap + 64), *dec = (uint8_t *)malloc(n + 64);
        memset(dst, 0xcc, cap + 64);
        size_t cs = FLZ_compress(src, n, dst, cap, &p);
        if (!cs) { fprintf(stderr, "%s: compress failed: %s\n", argv[i], FLZ_error()); return 1; }
#ifdef FLZ_STATS
        { uint64_t a,b,c,d; FLZ_stats(&a,&b,&c,&d);
          fprintf(stderr, "bits: LL=%llu LIT=%llu ML=%llu OF=%llu total=%.1f kB\n",
                  (unsigned long long)a, (unsigned long long)b,
                  (unsigned long long)c, (unsigned long long)d,
                  (a+b+c+d)/8.0/1024); }
#endif
        size_t ds = FLZ_decompress(dst, cs, dec, n + 64);
        if (ds != n || memcmp(dec, src, n)) {
            size_t bad = 0;
            while (bad < n && dec[bad] == src[bad]) bad++;
            fprintf(stderr, "%s: ROUNDTRIP FAIL ds=%zu n=%zu first=%zu err=%s\n",
                    argv[i], ds, n, bad, FLZ_error());
            for (size_t k = bad > 16 ? bad - 16 : 0; k < bad + 16 && k < n; k++)
                fprintf(stderr, "%c", (dec[k] >= 32 && dec[k] < 127) ? dec[k] : '.');
            fprintf(stderr, "\n");
            return 1;
        }
        double et[3], dt[3];
        for (int r = 0; r < 3; r++) {
            double t0 = now();
            for (int k = 0; k < iters; k++) FLZ_compress(src, n, dst, cap, &p);
            et[r] = (now() - t0) / iters;
            t0 = now();
            for (int k = 0; k < iters; k++) FLZ_decompress(dst, cs, dec, n + 64);
            dt[r] = (now() - t0) / iters;
        }
        qsort(et, 3, sizeof(double), cmpd);
        qsort(dt, 3, sizeof(double), cmpd);
        printf("%-16s %8zu -> %8zu  enc %8.2f MB/s (%7.3f ms)  dec %8.2f MB/s  OK\n",
               argv[i], n, cs, n / et[1] / 1e6, et[1] * 1e3, n / dt[1] / 1e6);
        free(src); free(dst); free(dec);
    }
    return 0;
}
