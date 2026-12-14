/* 3-repeat median size + throughput harness for the fb byte coder.
 * Times only fb_encode/fb_decode, verifies byte-exact round trip every repeat.
 * Usage: bench3 FILE [label]
 */
#include "fb.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static uint64_t nsnow(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static uint64_t median3(uint64_t a, uint64_t b, uint64_t c)
{
    if (a > b) { uint64_t t = a; a = b; b = t; }
    if (b > c) { uint64_t t = b; b = c; c = t; }
    if (a > b) { uint64_t t = a; a = b; b = t; }
    return b;
}

static uint8_t *slurp(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *p = malloc((size_t)sz + 16);
    if (fread(p, 1, (size_t)sz, f) != (size_t)sz) { perror("fread"); exit(1); }
    fclose(f);
    *n = (size_t)sz;
    return p;
}

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: bench3 FILE [label]\n"); return 1; }
    const char *label = argc > 2 ? argv[2] : "fb";
    size_t n;
    uint8_t *src = slurp(argv[1], &n);
    uint8_t *enc = malloc(2 * n + 4096);
    uint8_t *dec = malloc(n + 16);
    size_t enclen = 0;

    /* warm-up: also validates the byte-exact round trip */
    int er = fb_encode(src, n, enc, &enclen);
    int dr = er ? -1 : fb_decode(enc, enclen, dec, n);
    if (er || dr || memcmp(src, dec, n)) {
        fprintf(stderr, "ROUNDTRIP FAIL warmup %s er=%d dr=%d n=%zu enclen=%zu\n",
                argv[1], er, dr, n, enclen);
        return 2;
    }

    uint64_t e[3], d[3];
    for (int rep = 0; rep < 3; rep++) {
        uint64_t t0 = nsnow();
        fb_encode(src, n, enc, &enclen);
        uint64_t t1 = nsnow();
        fb_decode(enc, enclen, dec, n);
        uint64_t t2 = nsnow();
        if (memcmp(src, dec, n)) { fprintf(stderr, "RT FAIL rep %d\n", rep); return 3; }
        e[rep] = t1 - t0; d[rep] = t2 - t1;
    }
    uint64_t em = median3(e[0], e[1], e[2]);
    uint64_t dm = median3(d[0], d[1], d[2]);
    /* MB/s derived from median ns */
    double emb = (double)n / (double)em * 1000.0;
    double dmb = (double)n / (double)dm * 1000.0;
    printf("%-10s file=%-14s n=%-7zu enc=%-7zu cfg=%-18s "
           "e_ns=%llu/%llu/%llu (med %llu) d_ns=%llu/%llu/%llu (med %llu) "
           "e_MBps=%.3f d_MBps=%.3f rt=1\n",
           label, argv[1], n, enclen, fb_config_name(),
           (unsigned long long)e[0], (unsigned long long)e[1], (unsigned long long)e[2],
           (unsigned long long)em,
           (unsigned long long)d[0], (unsigned long long)d[1], (unsigned long long)d[2],
           (unsigned long long)dm,
           emb, dmb);
    free(src); free(enc); free(dec);
    return 0;
}
