/* Randomized byte-exact round-trip fuzzer for the FLZ codec.
 * Usage: fuzz SEED ITERS  -- exercises many sizes, distributions and params. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "fastlz.h"

static uint64_t rs;
static uint32_t rnd(void) {
    rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17;
    return (uint32_t)(rs >> 11);
}

static int check(const uint8_t *src, size_t n, const FLZParams *p, int id) {
    size_t cap = FLZ_compressBound(n);
    uint8_t *dst = (uint8_t *)malloc(cap + 64);
    uint8_t *out = (uint8_t *)malloc(n + 64);
    if (!dst || !out) { fprintf(stderr, "oom\n"); exit(2); }
    size_t cs = FLZ_compress(src, n, dst, cap, p);
    if (!cs) {
        fprintf(stderr, "FAIL id=%d n=%zu compress: %s\n", id, n, FLZ_error());
        return 1;
    }
    size_t ds = FLZ_decompress(dst, cs, out, n);
    if (ds != n || (n && memcmp(src, out, n))) {
        fprintf(stderr, "FAIL id=%d n=%zu compress=%zu decompress=%zu err=%s\n",
                id, n, cs, ds, FLZ_error());
        return 1;
    }
    free(dst); free(out);
    return 0;
}

int main(int argc, char **argv) {
    rs = argc > 1 ? strtoull(argv[1], NULL, 0) : 0x9e3779b97f4a7c15ull;
    int iters = argc > 2 ? atoi(argv[2]) : 2000;
    if (rs == 0) rs = 1;

    FLZParams modes[4];
    FLZ_defaults(&modes[0]);
    modes[1] = modes[0]; modes[1].litCtx = 0;
    modes[2] = modes[0]; modes[2].nearRep = 1; modes[2].ofExact = 1;
    modes[3] = modes[0]; modes[3].lazy = 0; modes[3].reps = 0; modes[3].litCtx = 0;

    int fails = 0;
    for (int it = 0; it < iters; it++) {
        size_t n = rnd() % 20000;
        if (it % 7 == 0) n = rnd() % 300000;   /* some larger cases */
        uint8_t *src = (uint8_t *)malloc(n + 1);
        if (!src) { fprintf(stderr, "oom\n"); return 2; }
        int dist = it % 6;
        if (dist == 0) {                 /* uniform random */
            for (size_t i = 0; i < n; i++) src[i] = (uint8_t)rnd();
        } else if (dist == 1) {          /* low alphabet (text-like) */
            static const uint8_t alpha[] =
                "abcdefghijklmnopqrstuvwxyz ABCDEFGHIJKLMNOPQRSTUVWXYZ.,\n0123456789";
            for (size_t i = 0; i < n; i++) src[i] = alpha[rnd() % (sizeof(alpha)-1)];
        } else if (dist == 2) {          /* one byte repeated with noise */
            uint8_t c = (uint8_t)rnd();
            for (size_t i = 0; i < n; i++) src[i] = (rnd() % 16) ? c : (uint8_t)rnd();
        } else if (dist == 3) {          /* periodic */
            size_t per = 1 + rnd() % 64;
            for (size_t i = 0; i < n; i++) src[i] = (uint8_t)((i % per) + (rnd() % 3));
        } else if (dist == 4) {          /* all bytes once then repeats */
            for (size_t i = 0; i < n; i++) src[i] = (uint8_t)(i < 256 ? i : rnd() % 256);
        } else {                         /* random walk / correlated */
            uint8_t c = (uint8_t)rnd();
            for (size_t i = 0; i < n; i++) { c += (int8_t)(rnd() % 5) - 2; src[i] = c; }
        }
        if (n == 0) src[0] = 0;
        FLZParams *p = &modes[it & 3];
        fails += check(src, n, p, it);
        free(src);
        if (fails > 5) { fprintf(stderr, "too many failures, aborting\n"); break; }
    }
    printf("fuzz: %d iterations, %d failures\n", iters, fails);
    return fails ? 1 : 0;
}
