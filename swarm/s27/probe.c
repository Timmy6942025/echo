/* Diagnostics: how does the prefiltered stream compare under FLZ? */
#define _POSIX_C_SOURCE 200809L
#include "rlewrap.h"
#include "fastlz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *p = malloc(sz ? (size_t)sz : 1);
    if (fread(p, 1, (size_t)sz, f) != (size_t)sz) exit(1);
    fclose(f); *n = (size_t)sz; return p;
}
static void params(FLZParams *p, int variant) {
    FLZ_defaults(p);
    p->hashBits = 11; p->candidates = 4; p->minMatch = 5;
    p->lazy = 2; p->reps = 8; p->insLimit = 4; p->hashBytes = 8;
    p->ofExact = 2;
    if (variant == 1) { p->minMatch = 3; p->hashBits = 15; p->candidates = 2; p->lazy = 1; }
    if (variant == 2) { p->minMatch = 3; p->candidates = 8; p->lazy = 2; p->insLimit = 64; }
    if (variant == 3) { p->minMatch = 4; p->hashBits = 13; p->candidates = 4; p->lazy = 1; p->insLimit = 16; }
    if (variant == 4) { p->litCtx = 1; }
}
int main(int argc, char **argv) {
    for (int a = 1; a < argc; a++) {
        size_t n; uint8_t *src = slurp(argv[a], &n);
        uint8_t *e = malloc(rz_compress_bound(n) + 64);
        size_t el = rz_encode(src, n, e, rz_compress_bound(n) + 64);
        size_t pn = 0, nruns = 0; unsigned E = 0;
        /* re-derive prefilter stats by decoding: not exposed, so infer from mode */
        printf("%-20s n=%8zu wrap=%8zu mode=%u flz_len=%u\n",
               strrchr(argv[a], '/') ? strrchr(argv[a], '/') + 1 : argv[a],
               n, el, e[0], (unsigned)((e[1]<<24)|(e[2]<<16)|(e[3]<<8)|e[4]));
        for (int v = 0; v < 5; v++) {
            FLZParams p; params(&p, v);
            size_t cb = FLZ_compressBound(n) + 8192;
            uint8_t *d = malloc(cb);
            size_t cl = FLZ_compress(src, n, d, cb, &p);
            printf("   raw  variant %d -> %zu\n", v, cl);
            free(d);
        }
        (void)pn; (void)nruns; (void)E;
        free(src); free(e);
    }
    return 0;
}
