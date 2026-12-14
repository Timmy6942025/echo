/* Encode benchmark + byte-exact round-trip verification for FastLZ.
 * usage: bench [-i ITERS] [-o OUTTAG] FILE...
 *   -i ITERS  inner loop iterations per timing sample (default 30)
 *   -o OUTTAG  prefix for dumped compressed files (written to OUTDIR via env)
 *
 * Uses the "lz" profile from cli.c (the main Huffman encode profile).
 * Reports median encode MB/s; dumps compressed bytes to OUTDIR/<TAG>_<file>.enc
 * so baseline and optimized outputs can be compared byte-for-byte.
 */
#define _POSIX_C_SOURCE 200809L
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
    uint8_t *p = (uint8_t *)malloc((size_t)sz + 64);
    if (fread(p, 1, (size_t)sz, f) != (size_t)sz) { perror("read"); exit(1); }
    fclose(f); *n = (size_t)sz; return p;
}
static void dump(const char *tag, const char *file, const uint8_t *buf, size_t len) {
    if (!tag) return;
    const char *od = getenv("OUTDIR");
    if (!od) od = ".";
    /* basename */
    const char *b = strrchr(file, '/'); b = b ? b + 1 : file;
    size_t pathlen = strlen(od) + strlen(tag) + strlen(b) + 8;
    char *path = (char *)malloc(pathlen);
    snprintf(path, pathlen, "%s/%s_%s.enc", od, tag, b);
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); exit(1); }
    fwrite(buf, 1, len, f);
    fclose(f);
    free(path);
}

int main(int argc, char **argv) {
    int iters = 30;
    const char *tag = NULL;
    int i = 1;
    if (i < argc && strcmp(argv[i], "-i") == 0) { iters = atoi(argv[++i]); i++; }
    if (i < argc && strcmp(argv[i], "-o") == 0) { tag = argv[++i]; i++; }

    FLZParams p;
    FLZ_defaults(&p);
    /* "lz" profile, exactly as in cli.c */
    p.hashBits = 11; p.candidates = 4; p.minMatch = 5;
    p.lazy = 2; p.reps = 8; p.insLimit = 4; p.hashBytes = 8;
    p.ofExact = 2;

    for (; i < argc; i++) {
        size_t n;
        uint8_t *src = slurp(argv[i], &n);
        size_t cap = FLZ_compressBound(n);
        uint8_t *dst = (uint8_t *)malloc(cap + 64);
        uint8_t *dec = (uint8_t *)malloc(n + 64);
        memset(dst, 0xcc, cap + 64);

        size_t cs = FLZ_compress(src, n, dst, cap, &p);
        if (!cs) { fprintf(stderr, "%s: compress failed: %s\n", argv[i], FLZ_error()); return 1; }
        dump(tag, argv[i], dst, cs);

        size_t ds = FLZ_decompress(dst, cs, dec, n + 64);
        if (ds != n || memcmp(dec, src, n)) {
            size_t bad = 0;
            while (bad < n && dec[bad] == src[bad]) bad++;
            fprintf(stderr, "%s: ROUNDTRIP FAIL ds=%zu n=%zu first=%zu err=%s\n",
                    argv[i], ds, n, bad, FLZ_error());
            return 1;
        }

        double et[3];
        for (int r = 0; r < 3; r++) {
            double t0 = now();
            for (int k = 0; k < iters; k++) FLZ_compress(src, n, dst, cap, &p);
            et[r] = (now() - t0) / iters;
        }
        qsort(et, 3, sizeof(double), cmpd);
        printf("%-14s %8zu -> %8zu  enc %8.3f MB/s (%8.3f ms)  OK\n",
               argv[i], n, cs, (double)n / et[1] / 1e6, et[1] * 1e3);
        free(src); free(dst); free(dec);
    }
    return 0;
}
