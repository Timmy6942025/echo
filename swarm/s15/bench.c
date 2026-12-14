/* FastLZ match-finder benchmark: median encode throughput + size.
 * Round-trip, deterministic-size and byte-exact-output checks every rep.
 * Usage: bench PROFILE OUTDIR REPS FILE...   (PROFILE = lz or lzs)
 */
#define _POSIX_C_SOURCE 200809L
#include "fastlz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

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
        /* exactly the core cli.c "lz" profile */
        p->hashBits = 11; p->candidates = 4; p->minMatch = 5;
        p->lazy = 2; p->reps = 8; p->insLimit = 4; p->hashBytes = 8;
        p->ofExact = 2;
    } else if (!strcmp(prof, "lzs")) {
        /* exactly the core cli.c "lzs" profile */
        p->hashBits = 15; p->candidates = 2; p->minMatch = 4;
        p->lazy = 1; p->reps = 4; p->insLimit = 32; p->hashBytes = 4;
        p->ofExact = 0;
    } else { fprintf(stderr, "bad profile %s\n", prof); exit(2); }
}

int main(int argc, char **argv) {
    if (argc < 5) {
        fprintf(stderr, "usage: bench lz|lzs OUTDIR REPS FILE...\n"); return 2;
    }
    const char *prof = argv[1], *out = argv[2];
    int reps = atoi(argv[3]);
    if (reps < 1) reps = 1;
    FLZParams p; params_for(prof, &p);
    printf("# profile=%s hb=%d c=%d m=%d lazy=%d reps=%d ins=%d hb8=%d of=%d reps=%d\n",
           prof, p.hashBits, p.candidates, p.minMatch, p.lazy, p.reps,
           p.insLimit, p.hashBytes, p.ofExact, reps);
    for (int a = 4; a < argc; a++) {
        size_t n;
        uint8_t *src = slurp(argv[a], &n);
        size_t cap = FLZ_compressBound(n);
        uint8_t *dst = malloc(cap + 64);
        uint8_t *ref = malloc(cap + 64);
        uint8_t *dec = malloc(n + 64);
        double *t = malloc((size_t)reps * sizeof(double));
        size_t clen = 0;
        int ok = 1;
        for (int r = 0; r < reps; r++) {
            double t0 = now_ms();
            size_t cs = FLZ_compress(src, n, dst, cap, &p);
            t[r] = now_ms() - t0;
            if (!cs) { fprintf(stderr, "%s: compress failed: %s\n",
                               argv[a], FLZ_error()); return 1; }
            if (r == 0) { clen = cs; memcpy(ref, dst, cs); }
            else if (cs != clen || memcmp(ref, dst, cs)) {
                fprintf(stderr, "%s: OUTPUT MISMATCH rep %d: %zu vs %zu\n",
                        argv[a], r, cs, clen); ok = 0;
            }
            size_t ds = FLZ_decompress(dst, cs, dec, n + 64);
            if (ds != n || memcmp(src, dec, n)) {
                fprintf(stderr, "%s: ROUNDTRIP FAIL rep %d ds=%zu n=%zu\n",
                        argv[a], r, ds, n); ok = 0;
            }
        }
        qsort(t, (size_t)reps, sizeof(double), cmpd);
        double med = t[reps / 2];
        const char *base = strrchr(argv[a], '/');
        base = base ? base + 1 : argv[a];
        char outpath[1024];
        snprintf(outpath, sizeof(outpath), "%s/%s.%s.flz", out, base, prof);
        FILE *of = fopen(outpath, "wb");
        if (of) { fwrite(ref, 1, clen, of); fclose(of); }
        printf("%-22s raw=%8zu clen=%8zu ratio=%.5f ms=%8.3f mbps=%8.3f %s\n",
               base, n, clen, (double)clen / (double)n,
               med, (double)n / med / 1000.0, ok ? "OK" : "FAIL");
        if (!ok) return 1;
        free(src); free(dst); free(ref); free(dec); free(t);
    }
    return 0;
}
