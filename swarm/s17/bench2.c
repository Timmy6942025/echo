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

static int cmpu64(const void *a, const void *b)
{
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

#define REPS 11
int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: bench2 FILE [verify]\n"); return 1; }
    size_t n;
    uint8_t *src = slurp(argv[1], &n);
    uint8_t *enc = malloc(2 * n + 4096);
    uint8_t *dec = malloc(n + 16);
    size_t enclen = 0;

    int er = fb_encode(src, n, enc, &enclen);
    int dr = er ? -1 : fb_decode(enc, enclen, dec, n);
    int rt = (er == 0 && dr == 0 && memcmp(src, dec, n) == 0);
    if (!rt) {
        fprintf(stderr, "ROUNDTRIP FAIL %s er=%d dr=%d n=%zu enclen=%zu\n",
                argv[1], er, dr, n, enclen);
        return 2;
    }

    uint64_t es[REPS], ds[REPS];
    for (int rep = 0; rep < REPS; rep++) {
        uint64_t t0 = nsnow();
        fb_encode(src, n, enc, &enclen);
        uint64_t t1 = nsnow();
        fb_decode(enc, enclen, dec, n);
        uint64_t t2 = nsnow();
        if (memcmp(src, dec, n) != 0) { fprintf(stderr, "RT FAIL rep %d\n", rep); return 3; }
        es[rep] = t1 - t0; ds[rep] = t2 - t1;
    }
    qsort(es, REPS, sizeof(uint64_t), cmpu64);
    qsort(ds, REPS, sizeof(uint64_t), cmpu64);
    printf("%-12s n=%-7zu enc=%-7zu cfg=%-18s e_min=%llu e_med=%llu d_min=%llu d_med=%llu rt=%d\n",
           strrchr(argv[1], '/') ? strrchr(argv[1], '/') + 1 : argv[1],
           n, enclen, fb_config_name(),
           (unsigned long long)es[0], (unsigned long long)es[REPS/2],
           (unsigned long long)ds[0], (unsigned long long)ds[REPS/2], rt);
    free(src); free(enc); free(dec);
    return 0;
}
