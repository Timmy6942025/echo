/* Parameterized fastlz benchmark / round-trip verifier (agent 40).
 * Never linked into the core build.
 *
 * usage: bench_one FILE REPS LAZY CANDIDATES INSLIMIT [OUTFILE]
 */
#define _POSIX_C_SOURCE 200809L
#include "fastlz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static uint8_t *read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(2); }
    if (fseek(f, 0, SEEK_END)) { perror("fseek"); exit(2); }
    long n = ftell(f);
    if (n < 0) { perror("ftell"); exit(2); }
    rewind(f);
    uint8_t *buf = malloc(n ? (size_t)n : 1);
    if (!buf) abort();
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) { perror("fread"); exit(2); }
    fclose(f);
    *len = (size_t)n;
    return buf;
}

static double ms_now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
}

static int cmpd(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

int main(int argc, char **argv) {
    if (argc < 6) {
        fprintf(stderr, "usage: bench_one FILE REPS LAZY CANDIDATES INSLIMIT [OUTFILE]\n");
        return 2;
    }
    const char *path = argv[1];
    int reps = atoi(argv[2]);
    int lazy = atoi(argv[3]);
    int candidates = atoi(argv[4]);
    int insLimit = atoi(argv[5]);
    if (reps < 1 || reps > 64) reps = reps < 1 ? 1 : 64;

    size_t n;
    uint8_t *in = read_file(path, &n);
    FLZParams p;
    FLZ_defaults(&p);
    p.lazy = lazy;
    p.candidates = candidates;
    p.insLimit = insLimit;
    size_t cap = FLZ_compressBound(n);
    uint8_t *out = malloc(cap);
    uint8_t *dec = malloc(n ? n : 1);
    if (!out || !dec) abort();

    double *t = malloc((size_t)reps * sizeof(double));
    if (!t) abort();
    size_t clen = 0;
    for (int r = 0; r < reps; r++) {
        double t0 = ms_now();
        size_t z = FLZ_compress(in, n, out, cap, &p);
        t[r] = ms_now() - t0;
        if (z == 0) {
            fprintf(stderr, "compress failed: %s\n", FLZ_error());
            return 1;
        }
        clen = z;
        size_t dd = FLZ_decompress(out, z, dec, n);
        if (dd != n || (n && memcmp(in, dec, n))) {
            fprintf(stderr, "ROUNDTRIP FAIL %s rep=%d lazy=%d C=%d ins=%d dd=%zu n=%zu err=%s\n",
                    path, r, lazy, candidates, insLimit, dd, n, FLZ_error());
            return 1;
        }
    }
    qsort(t, (size_t)reps, sizeof(double), cmpd);
    double med = t[reps / 2], min = t[0];
    if (argc > 6) {
        FILE *f = fopen(argv[6], "wb");
        if (!f) { perror(argv[6]); return 2; }
        if (fwrite(out, 1, clen, f) != clen) { perror("fwrite"); return 2; }
        fclose(f);
    }
    printf("file=%s n=%zu clen=%zu lazy=%d C=%d ins=%d reps=%d "
           "med_ms=%.4f min_ms=%.4f mbps=%.3f min_mbps=%.3f verify=OK\n",
           path, n, clen, lazy, candidates, insLimit, reps,
           med, min, (double)n / med / 1000.0, (double)n / min / 1000.0);
    free(t); free(in); free(out); free(dec);
    return 0;
}
