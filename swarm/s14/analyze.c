/* Compare Huffman code-bit cost: adaptive per-file tables vs fixed tables.
 * Includes fastlz_base.c, calls parse() once per corpus with the lz profile.
 * Reports code bits (Huffman portion only; extra bits and headers reported
 * separately) for LL / ML / OF and literals. */
#include "fastlz_base.c"
#include "fixed_tables.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t bits_for(const uint32_t *f, const uint8_t *len, int nsym) {
    uint64_t b = 0;
    for (int i = 0; i < nsym; i++) b += (uint64_t)f[i] * len[i];
    return b;
}
static int nz(const uint8_t *len, int nsym) {
    int c = 0; for (int i = 0; i < nsym; i++) c += len[i] != 0; return c;
}
static uint8_t *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *p = (uint8_t *)malloc((size_t)sz + 64);
    if (fread(p, 1, (size_t)sz, f) != (size_t)sz) { perror("fread"); exit(1); }
    fclose(f); *n = (size_t)sz; return p;
}

int main(int argc, char **argv) {
    FLZParams p;
    FLZ_defaults(&p);
    p.hashBits = 11; p.candidates = 4; p.minMatch = 5;
    p.lazy = 2; p.reps = 8; p.insLimit = 4; p.hashBytes = 8;
    p.ofExact = 2;
    printf("%-14s %10s %10s %10s %10s %10s %10s %8s\n",
           "file", "LL adapt", "LL fixed", "ML adapt", "ML fixed", "OF adapt", "OF fixed", "hdrsaved");
    for (int a = 1; a < argc; a++) {
        size_t n; uint8_t *src = slurp(argv[a], &n);
        uint8_t *lits = (uint8_t *)malloc(n + 1);
        size_t nl = 0; Freqs fr;
        Seq *seq = parse(src, n, &p, lits, &fr, &nl);
        if (!seq) { fprintf(stderr, "parse fail\n"); return 1; }
        uint8_t lll[NLL], mml[NML], ofl[256];
        huff_lengths(fr.ll, NLL, lll, SMALL_MAXBITS);
        huff_lengths(fr.ml, NML, mml, SMALL_MAXBITS);
        huff_lengths(fr.of, 256, ofl, SMALL_MAXBITS);
        uint64_t alla = bits_for(fr.ll, lll, NLL) + bits_for(fr.ml, mml, NML) + bits_for(fr.of, ofl, 256);
        uint64_t allf = bits_for(fr.ll, LL_LEN_FIXED, NLL) + bits_for(fr.ml, ML_LEN_FIXED, NML) + bits_for(fr.of, OF_LEN_FIXED, 256);
        int hdrsaved = 2*(nz(lll,NLL)+nz(mml,NML)+nz(ofl,256)); /* 3 tables */
        const char *b = strrchr(argv[a], '/'); b = b ? b+1 : argv[a];
        printf("%-14s %10llu %10llu %10llu %10llu %10llu %10llu %8d  codeB delta=%+lld (%.3f%% of raw)\n",
               b,
               (unsigned long long)bits_for(fr.ll,lll,NLL),
               (unsigned long long)bits_for(fr.ll,LL_LEN_FIXED,NLL),
               (unsigned long long)bits_for(fr.ml,mml,NML),
               (unsigned long long)bits_for(fr.ml,ML_LEN_FIXED,NML),
               (unsigned long long)bits_for(fr.of,ofl,256),
               (unsigned long long)bits_for(fr.of,OF_LEN_FIXED,256),
               hdrsaved,
               (long long)((int64_t)allf-(int64_t)alla)/8,
               (double)((int64_t)allf-(int64_t)alla)/8/(double)n*100.0);
        free(seq); free(lits); free(src);
    }
    return 0;
}
