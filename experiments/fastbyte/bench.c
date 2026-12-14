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
    if (argc != 2) { fprintf(stderr, "usage: bench FILE\n"); return 1; }
    size_t n;
    uint8_t *src = slurp(argv[1], &n);
    uint8_t *enc = malloc(2 * n + 4096);
    uint8_t *dec = malloc(n + 16);
    size_t enclen = 0;

    /* warm-up: also validates the byte-exact round trip */
    int er = fb_encode(src, n, enc, &enclen);
    int dr = er ? -1 : fb_decode(enc, enclen, dec, n);
    int rt = (er == 0 && dr == 0 && memcmp(src, dec, n) == 0);
    if (!rt) {
        fprintf(stderr, "ROUNDTRIP FAIL %s er=%d dr=%d n=%zu enclen=%zu\n",
                argv[1], er, dr, n, enclen);
        return 2;
    }

    uint64_t best_e = ~0ULL, best_d = ~0ULL;
    uint64_t sum_e = 0, sum_d = 0;
    for (int rep = 0; rep < 3; rep++) {
        uint64_t t0 = nsnow();
        fb_encode(src, n, enc, &enclen);
        uint64_t t1 = nsnow();
        fb_decode(enc, enclen, dec, n);
        uint64_t t2 = nsnow();
        if (memcmp(src, dec, n) != 0) { fprintf(stderr, "RT FAIL rep %d\n", rep); return 3; }
        uint64_t de = t1 - t0, dd = t2 - t1;
        sum_e += de; sum_d += dd;
        if (de < best_e) best_e = de;
        if (dd < best_d) best_d = dd;
    }
    printf("%-14s n=%-7zu enc=%-7zu cfg=%-18s e_ns=%llu/%llu d_ns=%llu/%llu rt=%d\n",
           argv[1], n, enclen, fb_config_name(),
           (unsigned long long)(sum_e / 3), (unsigned long long)best_e,
           (unsigned long long)(sum_d / 3), (unsigned long long)best_d, rt);
    free(src); free(enc); free(dec);
    return 0;
}
