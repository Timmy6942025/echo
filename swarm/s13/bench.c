/* Encode/decode benchmark + byte-exact round-trip verification for FastLZ.
 * usage: bench TAG OUTDIR FILE...
 *   Compiles against whichever fastlz.c is on the include/link path.
 *   Uses the "lz" profile from cli.c (the main Huffman encode profile).
 *   Reports median encode/decode MB/s and dumps compressed bytes to
 *   OUTDIR/<TAG>_<file>.enc so variants can be compared byte-for-byte.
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
    uint8_t *p = malloc((size_t)sz + 64);
    if (!p) abort();
    if (fread(p, 1, (size_t)sz, f) != (size_t)sz) { perror("read"); exit(1); }
    fclose(f); *n = (size_t)sz; return p;
}
static void dump(const char *tag, const char *file, const uint8_t *buf, size_t len) {
    if (!tag) return;
    const char *od = getenv("OUTDIR");
    if (!od) od = ".";
    const char *b = strrchr(file, '/'); b = b ? b + 1 : file;
    size_t pathlen = strlen(od) + strlen(tag) + strlen(b) + 8;
    char *path = malloc(pathlen);
    snprintf(path, pathlen, "%s/%s_%s.enc", od, tag, b);
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); exit(1); }
    if (fwrite(buf, 1, len, f) != len) { perror("fwrite"); exit(1); }
    fclose(f);
    free(path);
}

int main(int argc, char **argv) {
    /* usage: bench TAG OUTDIR FILE...  (TAG may be "-" to skip dump) */
    if (argc < 4) { fprintf(stderr, "usage: bench TAG OUTDIR FILE...\n"); return 2; }
    const char *tag = argv[1], *outdir = argv[2];
    int i = 3;
    (void)outdir;

    FLZParams p;
    FLZ_defaults(&p);
    /* "lz" profile, exactly as in cli.c */
    p.hashBits = 11; p.candidates = 4; p.minMatch = 5;
    p.lazy = 2; p.reps = 8; p.insLimit = 4; p.hashBytes = 8;
    p.ofExact = 2;

    printf("# lz profile hb=%d c=%d m=%d lazy=%d reps=%d ins=%d hb8=%d of=%d\n",
           p.hashBits, p.candidates, p.minMatch, p.lazy, p.reps,
           p.insLimit, p.hashBytes, p.ofExact);

    for (; i < argc; i++) {
        size_t n;
        uint8_t *src = slurp(argv[i], &n);
        size_t cap = FLZ_compressBound(n);
        uint8_t *dst = malloc(cap + 64);
        uint8_t *dec = malloc(n + 64);
        memset(dst, 0xcc, cap + 64);

        size_t cs = FLZ_compress(src, n, dst, cap, &p);
        if (!cs) { fprintf(stderr, "%s: compress failed: %s\n",
                           argv[i], FLZ_error()); return 1; }

        /* byte-exact round trip */
        size_t ds = FLZ_decompress(dst, cs, dec, n + 64);
        if (ds != n || memcmp(dec, src, n)) {
            size_t bad = 0;
            while (bad < n && dec[bad] == src[bad]) bad++;
            fprintf(stderr, "%s: ROUNDTRIP FAIL ds=%zu n=%zu first=%zu err=%s\n",
                    argv[i], ds, n, bad, FLZ_error());
            return 1;
        }
        if (strcmp(tag, "-") != 0) {
            setenv("OUTDIR", outdir, 1);
            dump(tag, argv[i], dst, cs);
        }

        /* 3 groups of REPS, median group used */
        const int REPS = 5;
        double et[3], dt[3];
        for (int r = 0; r < 3; r++) {
            double t0 = now();
            for (int k = 0; k < REPS; k++) FLZ_compress(src, n, dst, cap, &p);
            et[r] = (now() - t0) / REPS;
            t0 = now();
            for (int k = 0; k < REPS; k++) FLZ_decompress(dst, cs, dec, n + 64);
            dt[r] = (now() - t0) / REPS;
        }
        qsort(et, 3, sizeof(double), cmpd);
        qsort(dt, 3, sizeof(double), cmpd);
        printf("%-14s %8zu -> %8zu  enc %8.3f MB/s (%8.3f ms)  "
               "dec %8.3f MB/s (%8.3f ms)  OK\n",
               argv[i], n, cs, (double)n / et[1] / 1e6, et[1] * 1e3,
               (double)n / dt[1] / 1e6, dt[1] * 1e3);
        free(src); free(dst); free(dec);
    }
    return 0;
}
