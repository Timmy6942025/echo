/* Agent 27: RLE/zero-run prefilter wrapper benchmark.
 * Usage: wrapbench OUTDIR FILE...
 * Reports baseline FastLZ (`lz` profile) vs the prefilter wrapper:
 * encoded size, ratio, encode MB/s (3-repeat median), byte-exact round-trip
 * on every repeat, and the mode/profile the wrapper selected.
 */
#define _POSIX_C_SOURCE 200809L
#include "rlewrap.h"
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
static void lz_params(FLZParams *p) {
    FLZ_defaults(p);
    p->hashBits = 11; p->candidates = 4; p->minMatch = 5;
    p->lazy = 2; p->reps = 8; p->insLimit = 4; p->hashBytes = 8;
    p->ofExact = 2;
}
static const char *modename(int m) {
    static const char *n[] = {"RAW_LZ","RAW_LZS","RLE_LZ","RLE_LZS",
                              "D2_LZ","D2_LZS","D2RLE_LZ","D2RLE_LZS"};
    return (m >= 0 && m < 8) ? n[m] : "BAD";
}
static void dump(const char *dir, const char *name, const char *tag,
                 const uint8_t *p, size_t n) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s.%s", dir, name, tag);
    FILE *f = fopen(path, "wb");
    if (f) { fwrite(p, 1, n, f); fclose(f); }
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: wrapbench OUTDIR FILE...\n"); return 2; }
    const char *out = argv[1];
    printf("%-20s %9s %9s %8s %7s %7s %8s %8s %-10s %6s\n",
           "corpus", "raw", "baseB", "wrapB", "ratio", "save%",
           "bMB/s", "wMB/s", "mode", "delta");
    printf("%s\n", "-----------------------------------------------------------------------------------------------");

    long tot_raw = 0, tot_base = 0, tot_wrap = 0;
    for (int a = 2; a < argc; a++) {
        size_t n;
        uint8_t *src = slurp(argv[a], &n);
        const char *base = strrchr(argv[a], '/');
        base = base ? base + 1 : argv[a];

        FLZParams fp; lz_params(&fp);
        uint8_t *benc = malloc(FLZ_compressBound(n) + 8256);
        uint8_t *bdec = malloc(n + 64);
        uint8_t *wenc = malloc(rz_compress_bound(n) + 64);
        uint8_t *wdec = malloc(n + 64);
        int base_ok = 1, wrap_ok = 1, mode = 0, prof = 0;
        size_t blen = 0, wlen = 0, pn = 0;
        double bt[3], wt[3];

        for (int r = 0; r < 3; r++) {
            double t0 = now_ms();
            size_t bs = FLZ_compress(src, n, benc, FLZ_compressBound(n) + 8192, &fp);
            bt[r] = now_ms() - t0;
            if (!bs) { fprintf(stderr, "%s: base compress fail\n", base); return 1; }
            if (r == 0) blen = bs; else if (bs != blen) base_ok = 0;
            if (FLZ_decompress(benc, bs, bdec, n) != n || memcmp(src, bdec, n)) base_ok = 0;

            t0 = now_ms();
            size_t ws = rz_encode(src, n, wenc, rz_compress_bound(n) + 64);
            wt[r] = now_ms() - t0;
            if (!ws) { fprintf(stderr, "%s: wrap encode fail: %s\n", base, rz_error()); return 1; }
            if (r == 0) { wlen = ws; rz_last(&mode, &prof, &pn); }
            else if (ws != wlen) wrap_ok = 0;
            if (rz_decode(wenc, ws, wdec, n) != 0 || memcmp(src, wdec, n)) {
                fprintf(stderr, "%s: WRAP ROUNDTRIP FAIL rep=%d err=%s\n",
                        base, r, rz_error()); wrap_ok = 0;
            }
        }
        qsort(bt, 3, sizeof(double), cmpd);
        qsort(wt, 3, sizeof(double), cmpd);
        double bmb = (double)n / bt[1] / 1000.0;
        double wmb = (double)n / wt[1] / 1000.0;
        long delta = (long)wlen - (long)blen;
        double save = blen ? (double)((long)blen - (long)wlen) * 100.0 / (double)blen : 0.0;
        printf("%-20s %9zu %9zu %9zu %7.4f %7.2f %8.2f %8.2f %-10s %+6ld\n",
               base, n, blen, wlen, (double)wlen / (double)n, save,
               bmb, wmb, modename(mode), delta);
        dump(out, base, "base.flz", benc, blen);
        dump(out, base, "wrap.rle", wenc, wlen);
        tot_raw += (long)n; tot_base += (long)blen; tot_wrap += (long)wlen;
        free(src); free(benc); free(bdec); free(wenc); free(wdec);
        if (!base_ok || !wrap_ok) return 1;
    }
    printf("%s\n", "-----------------------------------------------------------------------------------------------");
    printf("%-20s %9ld %9ld %9ld %7.4f %7.2f %8s %8s %-10s %+6ld\n",
           "TOTAL", tot_raw, tot_base, tot_wrap,
           (double)tot_wrap / (double)tot_raw,
           (double)(tot_base - tot_wrap) * 100.0 / (double)tot_base,
           "", "", "", tot_wrap - tot_base);
    return 0;
}
