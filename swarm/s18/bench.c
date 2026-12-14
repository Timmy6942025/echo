/* Agent 18 benchmark: single-thread (core fb.c) vs pthread parallel fb_par.
 * Compile so that BOTH fb.c (unmodified core) and fb_tls.c are in the binary;
 * the TLS copy has its exports renamed, so there is no symbol collision. */
#include "fb.h"
#include "fb_par.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define REPS 15

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static int cmp_double(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static double median(double v[REPS])
{
    qsort(v, REPS, sizeof v[0], cmp_double);
    return v[REPS / 2];
}

static uint64_t fnv(const uint8_t *p, size_t n)
{
    uint64_t h = 1469598103934665603ULL;
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 1099511628211ULL; }
    return h;
}

static uint8_t *readfile(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); return NULL; }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *p = (uint8_t *)malloc((size_t)sz ? (size_t)sz : 1);
    if (!p || fread(p, 1, (size_t)sz, f) != (size_t)sz) { fclose(f); free(p); return NULL; }
    fclose(f);
    *n = (size_t)sz;
    return p;
}

int main(int argc, char **argv)
{
    const char *files[4] = { "telemetry.txt", "tele2.txt", "text.txt", "binary.bin" };
    if (argc > 1) {
        for (int i = 1; i < argc && i <= 4; i++) files[i - 1] = argv[i];
    }
    int nth = 4;
    const char *env = getenv("FB_THREADS");
    if (env) nth = atoi(env);

    printf("fb config: %s   threads: %d   reps: %d (median)\n",
           fb_config_name(), nth, REPS);
    printf("%-14s %8s %10s %10s %7s %10s %10s %7s %8s\n",
           "file", "raw", "single_enc", "par_enc4", "spdup", "single_dec",
           "par_dec4", "spdup", "sizecost");

    for (int fi = 0; fi < 4; fi++) {
        size_t n = 0;
        uint8_t *src = readfile(files[fi], &n);
        if (!src) return 1;

        size_t cap = fb_par_encode_bound(n, 16);
        uint8_t *enc1 = (uint8_t *)malloc(cap);
        uint8_t *encp = (uint8_t *)malloc(cap);
        uint8_t *out = (uint8_t *)malloc(n ? n : 1);
        size_t l1 = 0, lp = 0;
        double ts[REPS], tp[REPS], td1[REPS], tdp[REPS];

        /* warm up caches and lazy state */
        fb_encode(src, n, enc1, &l1);
        fb_par_encode(src, n, encp, &lp, nth);
        fb_decode(enc1, l1, out, n);
        fb_par_decode(encp, lp, out, n, nth);

        for (int r = 0; r < REPS; r++) {
            l1 = 0;
            double t0 = now_s();
            fb_encode(src, n, enc1, &l1);
            ts[r] = now_s() - t0;
        }
        for (int r = 0; r < REPS; r++) {
            lp = 0;
            double t0 = now_s();
            fb_par_encode(src, n, encp, &lp, nth);
            tp[r] = now_s() - t0;
        }
        for (int r = 0; r < REPS; r++) {
            double t0 = now_s();
            fb_decode(enc1, l1, out, n);
            td1[r] = now_s() - t0;
        }
        for (int r = 0; r < REPS; r++) {
            double t0 = now_s();
            fb_par_decode(encp, lp, out, n, nth);
            tdp[r] = now_s() - t0;
        }

        /* byte-exact round-trip verification */
        uint8_t *rt = (uint8_t *)malloc(n ? n : 1);
        int ok1 = (fb_decode(enc1, l1, rt, n) == 0 && memcmp(rt, src, n) == 0);
        int okp = (fb_par_decode(encp, lp, rt, n, nth) == 0 && memcmp(rt, src, n) == 0);
        if (!ok1 || !okp) {
            fprintf(stderr, "ROUNDTRIP FAIL %s single=%d par=%d\n", files[fi], ok1, okp);
            return 2;
        }
        if (getenv("FB_QUICK")) {
            double cost = 100.0 * (double)((long long)lp - (long long)l1) / (double)l1;
            printf("%-14s raw=%zu single=%zu par=%zu cost=%+.2f%%  roundtrip OK\n",
                   files[fi], n, l1, lp, cost);
            free(rt); free(out); free(encp); free(enc1); free(src);
            continue;
        }

        double m1 = median(ts), mp = median(tp), d1 = median(td1), dp = median(tdp);
        double cost = 100.0 * (double)((long long)lp - (long long)l1) / (double)l1;
        printf("%-14s %8zu %9.3fms %9.3fms %6.2fx %9.3fms %9.3fms %6.2fx %+7.3f%%\n",
               files[fi], n, m1 * 1e3, mp * 1e3, m1 / mp,
               d1 * 1e3, dp * 1e3, d1 / dp, cost);
        printf("      sizes: single=%zu par=%zu  roundtrip OK (fnv=%016llx)\n",
               l1, lp, (unsigned long long)fnv(rt, n));

        free(rt); free(out); free(encp); free(enc1); free(src);
    }
    return 0;
}
