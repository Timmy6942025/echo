/* FastLZ minMatch sweep benchmark (agent 39).
 *
 * All parameters are fixed at the "primary config":
 *   hb=11 c=4 lazy=2 r=8 ins=4 hbytes=8 ofexact=2
 * (litCtx=1, maxMatch=2048, nearRep=0 come from FLZ_defaults).
 * Only minMatch is varied, via the m=<v> argument.
 *
 * For each input: compress once, verify exact round trip, then time
 * `iters` compressions three times and report the median encode rate.
 */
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
    if (!f) { perror(path); exit(2); }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    /* Extra zeroed tail: with minMatch<4 the matcher probes ld32() near the
     * end of the buffer, so make those reads defined and deterministic. */
    uint8_t *p = (uint8_t *)calloc((size_t)sz + 64, 1);
    if (!p) { fprintf(stderr, "oom src\n"); exit(2); }
    if (fread(p, 1, (size_t)sz, f) != (size_t)sz) { perror("read"); exit(2); }
    fclose(f); *n = (size_t)sz; return p;
}

int main(int argc, char **argv) {
    FLZParams p;
    FLZ_defaults(&p);
    /* Primary config, everything except minMatch held constant. */
    p.hashBits = 11;
    p.candidates = 4;
    p.lazy = 2;
    p.reps = 8;
    p.insLimit = 4;
    p.hashBytes = 8;
    p.ofExact = 2;

    int iters = 20;
    int i = 1;
    if (i < argc && strcmp(argv[i], "-i") == 0) {
        iters = atoi(argv[++i]); i++;
    }
    while (i < argc && strchr(argv[i], '=')) {
        char *eq = strchr(argv[i], '='); *eq = 0;
        int v = atoi(eq + 1);
        if (!strcmp(argv[i], "m")) p.minMatch = v;
        else { fprintf(stderr, "s39: only m=<v> is supported\n"); return 2; }
        i++;
    }
    fprintf(stderr,
            "PRIMARY hb=%d c=%d lazy=%d r=%d ctx=%d ins=%d hbytes=%d mm=%d "
            "ofexact=%d nearrep=%d m=%d iters=%d\n",
            p.hashBits, p.candidates, p.lazy, p.reps, p.litCtx,
            p.insLimit, p.hashBytes, p.maxMatch, p.ofExact, p.nearRep,
            p.minMatch, iters);

    for (; i < argc; i++) {
        size_t n, cap;
        uint8_t *src = slurp(argv[i], &n);
        cap = FLZ_compressBound(n);
        uint8_t *dst = (uint8_t *)malloc(cap + 64);
        uint8_t *dec = (uint8_t *)calloc(n + 64, 1);
        if (!dst || !dec) { fprintf(stderr, "oom buffers\n"); return 2; }

        size_t cs = FLZ_compress(src, n, dst, cap, &p);
        if (!cs) {
            printf("RESULT m=%d file=%s n=%zu cs=FAIL enc_mbs=0.000 rt=COMPRESS_FAIL err=%s\n",
                   p.minMatch, argv[i], n, FLZ_error());
            free(src); free(dst); free(dec); continue;
        }
        size_t ds = FLZ_decompress(dst, cs, dec, n + 64);
        int ok = (ds == n && memcmp(dec, src, n) == 0);
        if (!ok) {
            size_t bad = 0;
            while (bad < n && dec[bad] == src[bad]) bad++;
            printf("RESULT m=%d file=%s n=%zu cs=%zu enc_mbs=0.000 "
                   "rt=FAIL ds=%zu first_bad=%zu\n",
                   p.minMatch, argv[i], n, cs, ds, bad);
            free(src); free(dst); free(dec); continue;
        }

        double et[3];
        for (int r = 0; r < 3; r++) {
            double t0 = now();
            for (int k = 0; k < iters; k++)
                FLZ_compress(src, n, dst, cap, &p);
            et[r] = (now() - t0) / iters;
        }
        qsort(et, 3, sizeof(double), cmpd);
        double mbs = n / et[1] / 1e6;
        printf("RESULT m=%d file=%s n=%zu cs=%zu enc_mbs=%.3f enc_ms=%.3f rt=OK\n",
               p.minMatch, argv[i], n, cs, mbs, et[1] * 1e3);
        fflush(stdout);
        free(src); free(dst); free(dec);
    }
    return 0;
}
