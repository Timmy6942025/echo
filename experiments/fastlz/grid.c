/* Parameter sweep: exact compressed sizes (+ optional verify) for one file. */
#include "fastlz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *p = malloc(sz + 64);
    if (fread(p, 1, sz, f) != (size_t)sz) { perror("read"); exit(1); }
    fclose(f); *n = sz; return p;
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: %s file [verify]\n", argv[0]); return 2; }
    int verify = argc > 2;
    size_t n; uint8_t *src = slurp(argv[1], &n);
    uint8_t *dst = malloc(FLZ_compressBound(n) + 64);
    uint8_t *dec = malloc(n + 64);
    int hbList[] = {15,16,17,18};
    int cList[] = {4,6,8};
    int mList[] = {4,5,6,7,8};
    int lazyList[] = {1,2};
    int rList[] = {4,8};
    int insList[] = {8,16,32,64,128,256};
    printf("%-8s %-5s %-4s %-5s %-4s %-5s %-4s %-4s %9s %s\n",
           "hb","cand","min","lazy","reps","ins","ctx","h8","size","ok");
    for (unsigned g = 0; g < 2; g++)
    for (unsigned a = 0; a < sizeof(hbList)/sizeof(*hbList); a++)
    for (unsigned b = 0; b < sizeof(cList)/sizeof(*cList); b++)
    for (unsigned c = 0; c < sizeof(mList)/sizeof(*mList); c++)
    for (unsigned d = 0; d < sizeof(lazyList)/sizeof(*lazyList); d++)
    for (unsigned e = 0; e < sizeof(rList)/sizeof(*rList); e++)
    for (unsigned f = 0; f < sizeof(insList)/sizeof(*insList); f++) {
        FLZParams p; FLZ_defaults(&p);
        p.hashBits = hbList[a]; p.candidates = cList[b]; p.minMatch = mList[c];
        p.lazy = lazyList[d]; p.reps = rList[e]; p.insLimit = insList[f];
        p.hashBytes = g ? 8 : 4;
        size_t cs = FLZ_compress(src, n, dst, FLZ_compressBound(n), &p);
        if (!cs) { printf("FAIL %s\n", FLZ_error()); continue; }
        int ok = 1;
        if (verify) {
            size_t ds = FLZ_decompress(dst, cs, dec, n + 64);
            ok = (ds == n && !memcmp(dec, src, n));
        }
        printf("%-8d %-5d %-4d %-5d %-4d %-5d %-4d %-4d %9zu %s\n",
               p.hashBits, p.candidates, p.minMatch, p.lazy, p.reps, p.insLimit,
               p.litCtx, p.hashBytes, cs, ok ? "OK" : "BAD");
    }
    free(src); free(dst); free(dec);
    return 0;
}
