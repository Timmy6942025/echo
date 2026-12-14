/* Benchmark harness for FLZ encode (never linked into core). */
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

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

int main(int argc, char **argv) {
    /* usage: bench FILE REPS PROFILE [OUT]
       PROFILE = lz | lzs | default */
    if (argc < 4) {
        fprintf(stderr, "usage: bench FILE REPS PROFILE(lz|lzs|default) [OUT]\n");
        return 2;
    }
    const char *path = argv[1];
    int reps = atoi(argv[2]);
    const char *prof = argv[3];
    size_t n;
    uint8_t *in = read_file(path, &n);
    FLZParams p;
    FLZ_defaults(&p);
    if (!strcmp(prof, "lz")) {
        p.hashBits = 11; p.candidates = 4; p.minMatch = 5;
        p.lazy = 2; p.reps = 8; p.insLimit = 4; p.hashBytes = 8;
        p.ofExact = 2;
    } else if (!strcmp(prof, "lzs")) {
        /* defaults already: hashBits=15,cands=2,min=4,lazy=1,reps=4,ins=32,hashBytes=4,ofExact=0 */
    } else if (!strcmp(prof, "default")) {
        /* defaults */
    } else {
        fprintf(stderr, "bad profile %s\n", prof); return 2;
    }
    size_t cap = FLZ_compressBound(n);
    uint8_t *out = malloc(cap);
    uint8_t *dec = malloc(n + 1);
    double times[256];
    if (reps > 256) reps = 256;
    size_t clen = 0;
    for (int r = 0; r < reps; r++) {
        double t0 = now_ms();
        size_t dl = FLZ_compress(in, n, out, cap, &p);
        double dt = now_ms() - t0;
        if (!dl) { fprintf(stderr, "compress failed: %s\n", FLZ_error()); return 1; }
        clen = dl;
        times[r] = dt;
        size_t dd = FLZ_decompress(out, dl, dec, n);
        if (dd != n || memcmp(in, dec, n)) {
            fprintf(stderr, "ROUNDTRIP FAIL %s rep %d: dd=%zu n=%zu\n", path, r, dd, n);
            return 1;
        }
    }
    for (int i = 1; i < reps; i++) {
        double v = times[i];
        int j = i - 1;
        while (j >= 0 && times[j] > v) { times[j + 1] = times[j]; j--; }
        times[j + 1] = v;
    }
    double med = times[reps / 2];
    if (argc > 4) write_file(argv[4], out, clen);
    printf("%s %s n=%zu clen=%zu ratio=%.5f min=%.3f median=%.3f max=%.3f mbps=%.3f\n",
           path, prof, n, clen, (double)clen / (double)n,
           times[0], med, times[reps - 1], (double)n / med / 1000.0);
    free(in); free(out); free(dec);
    return 0;
}
