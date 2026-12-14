/* Quick FLZ_STATS probe counter driver (no timing). */
#define _POSIX_C_SOURCE 200809L
#include "fastlz.h"
#include <stdio.h>
#include <stdlib.h>
static uint8_t *slurp(const char *p, size_t *n) {
    FILE *f = fopen(p, "rb"); if (!f) { perror(p); exit(1); }
    fseek(f, 0, SEEK_END); long s = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc(s + 64); fread(b, 1, s, f); fclose(f); *n = s; return b;
}
int main(int argc, char **argv) {
    FLZParams p; FLZ_defaults(&p);
    if (argc > 1 && argv[1][0] == 'l' && argv[1][1] == 'z') {
        p.hashBits = 11; p.candidates = 4; p.minMatch = 5; p.lazy = 2;
        p.reps = 8; p.insLimit = 4; p.hashBytes = 8; p.ofExact = 2;
    }
    for (int a = 2; a < argc; a++) {
        size_t n; uint8_t *src = slurp(argv[a], &n);
        size_t cap = FLZ_compressBound(n); uint8_t *dst = malloc(cap);
        size_t cs = FLZ_compress(src, n, dst, cap, &p);
        uint64_t a1, a2, a3, a4;
        printf("%s n=%zu cs=%zu\n", argv[a], n, cs);
        FLZ_stats(&a1, &a2, &a3, &a4);
        free(src); free(dst);
    }
    return 0;
}
