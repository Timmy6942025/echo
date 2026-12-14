/* Benchmark harness for the fastlz "lz" profile (never linked into core). */
#define _POSIX_C_SOURCE 200809L
#include "fastlz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static uint8_t *read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = malloc(n ? (size_t)n : 1);
    if (!buf) abort();
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) { perror("fread"); exit(1); }
    fclose(f);
    *len = (size_t)n;
    return buf;
}

static void write_file(const char *path, const uint8_t *buf, size_t len) {
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); exit(1); }
    if (fwrite(buf, 1, len, f) != len) { perror("fwrite"); exit(1); }
    fclose(f);
}

static double now_ms(clockid_t clk) {
    struct timespec ts;
    clock_gettime(clk, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}
static void sort3(double *v, int n) {
    for (int i = 1; i < n; i++) {
        double x = v[i];
        int j = i - 1;
        while (j >= 0 && v[j] > x) { v[j + 1] = v[j]; j--; }
        v[j + 1] = x;
    }
}

int main(int argc, char **argv) {
    /* usage: bench FILE REPS [OUT] */
    if (argc < 3) { fprintf(stderr, "usage: bench FILE REPS [OUT]\n"); return 2; }
    const char *path = argv[1];
    int reps = atoi(argv[2]);
    size_t n;
    uint8_t *in = read_file(path, &n);
    FLZParams p;
    FLZ_defaults(&p);
    /* exactly the lz profile from cli.c */
    p.hashBits = 11; p.candidates = 4; p.minMatch = 5;
    p.lazy = 2; p.reps = 8; p.insLimit = 4; p.hashBytes = 8;
    p.ofExact = 2;
    size_t cap = FLZ_compressBound(n);
    uint8_t *out = malloc(cap);
    uint8_t *dec = malloc(n + 1);
    double times[64], cpus[64];
    if (reps > 64) reps = 64;
    size_t clen = 0;
    for (int r = 0; r < reps; r++) {
        double w0 = now_ms(CLOCK_MONOTONIC);
        double c0 = now_ms(CLOCK_PROCESS_CPUTIME_ID);
        size_t dl = FLZ_compress(in, n, out, cap, &p);
        double c1 = now_ms(CLOCK_PROCESS_CPUTIME_ID);
        double w1 = now_ms(CLOCK_MONOTONIC);
        if (!dl) { fprintf(stderr, "compress failed: %s\n", FLZ_error()); return 1; }
        clen = dl;
        times[r] = w1 - w0;
        cpus[r] = c1 - c0;
        size_t dd = FLZ_decompress(out, dl, dec, n);
        if (dd != n || memcmp(in, dec, n)) {
            fprintf(stderr, "ROUNDTRIP FAIL %s rep %d: dd=%zu n=%zu\n", path, r, dd, n);
            return 1;
        }
    }
    sort3(times, reps);
    sort3(cpus, reps);
    double med = times[reps / 2];
    double cmed = cpus[reps / 2];
    if (argc > 3) write_file(argv[3], out, clen);
    printf("%s n=%zu clen=%zu ratio=%.5f min=%.3f median=%.3f max=%.3f mbps=%.3f "
           "cpumin=%.3f cpumed=%.3f cpumax=%.3f cumbs=%.3f\n",
           path, n, clen, (double)clen / (double)n,
           times[0], med, times[reps - 1], (double)n / med / 1000.0,
           cpus[0], cmed, cpus[reps - 1], (double)n / cmed / 1000.0);
    free(in); free(out); free(dec);
    return 0;
}
