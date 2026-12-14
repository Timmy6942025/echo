#include "hybrid.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static uint64_t nsnow(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}
static uint8_t *slurp(const char *p, size_t *n) {
    FILE *f = fopen(p, "rb");
    if (!f) { perror(p); exit(1); }
    fseek(f, 0, SEEK_END); long s = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)s + 16);
    if (fread(b, 1, (size_t)s, f) != (size_t)s) { perror("fread"); exit(1); }
    fclose(f); *n = (size_t)s; return b;
}

/* Parse "key=value" LZ params from argv[2..]. */
static void params_from_args(int argc, char **argv, int start, HZParams *p) {
    HZ_defaults(p);
    for (int i = start; i < argc; i++) {
        char k[32], v[32];
        if (sscanf(argv[i], "%31[^=]=%31s", k, v) != 2) continue;
        int x = atoi(v);
        if (!strcmp(k, "hb")) p->hashBits = x;
        else if (!strcmp(k, "c")) p->candidates = x;
        else if (!strcmp(k, "m")) p->minMatch = x;
        else if (!strcmp(k, "lazy")) p->lazy = x;
        else if (!strcmp(k, "r")) p->reps = x;
        else if (!strcmp(k, "ins")) p->insLimit = x;
        else if (!strcmp(k, "hb8")) p->hashBytes = x;
        else if (!strcmp(k, "of")) p->ofExact = x;
        else if (!strcmp(k, "near")) p->nearRep = x;
        else if (!strcmp(k, "maxm")) p->maxMatch = x;
    }
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: bench_hz FILE [key=value ...]\n");
        return 1;
    }
    int reps = 3;
    HZParams p; params_from_args(argc, argv, 2, &p);
    size_t n; uint8_t *src = slurp(argv[1], &n);
    size_t cap = HZ_compressBound(n) + 65536;
    uint8_t *enc = malloc(cap), *dec = malloc(n + 16);

    size_t enclen = HZ_compress(src, n, enc, cap, &p);
    if (!enclen) { fprintf(stderr, "ENC FAIL %s: %s\n", argv[1], HZ_error()); return 2; }
    if (HZ_decompress(enc, enclen, dec, n) != n || memcmp(src, dec, n)) {
        fprintf(stderr, "RT FAIL %s: %s\n", argv[1], HZ_error()); return 3;
    }
    uint64_t best_e = ~0ULL, best_d = ~0ULL, sum_e = 0, sum_d = 0;
    for (int i = 0; i < reps; i++) {
        uint64_t t0 = nsnow();
        size_t e2 = HZ_compress(src, n, enc, cap, &p);
        uint64_t t1 = nsnow();
        size_t d2 = HZ_decompress(enc, e2, dec, n);
        uint64_t t2 = nsnow();
        if (e2 != enclen || d2 != n || memcmp(src, dec, n)) {
            fprintf(stderr, "RT FAIL rep %d\n", i); return 4;
        }
        uint64_t de = t1 - t0, dd = t2 - t1;
        sum_e += de; sum_d += dd;
        if (de < best_e) best_e = de;
        if (dd < best_d) best_d = dd;
    }
    double embs = (double)n * reps / (sum_e / 1e9) / 1e6;
    double dmb = (double)n * reps / (sum_d / 1e9) / 1e6;
    double emb = (double)n / (best_e / 1e9) / 1e6;
    double dmb_best = (double)n / (best_d / 1e9) / 1e6;
    printf("%-16s n=%-7zu enc=%-8zu cfg=%d | enc %.2f/%.2f MB/s  dec %.2f/%.2f MB/s | rt=1\n",
           argv[1], n, enclen, 0, embs, emb, dmb, dmb_best);
    return 0;
}
