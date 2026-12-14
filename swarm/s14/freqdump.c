/* Derive fixed Huffman code lengths for LL / ML / OF from aggregated
 * symbol frequencies across all corpora, using the same huff_lengths()
 * routine as the adaptive encoder.  Prints ready-to-paste C arrays. */
#include "fastlz_base.c"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t agg_ll[NLL] = {0}, agg_ml[NML] = {0}, agg_of[256] = {0};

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
    /* "lz" profile from cli.c */
    p.hashBits = 11; p.candidates = 4; p.minMatch = 5;
    p.lazy = 2; p.reps = 8; p.insLimit = 4; p.hashBytes = 8;
    p.ofExact = 2;
    for (int a = 1; a < argc; a++) {
        size_t n; uint8_t *src = slurp(argv[a], &n);
        uint8_t *lits = (uint8_t *)malloc(n + 1);
        size_t nl = 0; Freqs fr;
        Seq *seq = parse(src, n, &p, lits, &fr, &nl);
        if (!seq) { fprintf(stderr, "parse fail %s: %s\n", argv[a], FLZ_error()); return 1; }
        for (int i = 0; i < NLL; i++) agg_ll[i] += fr.ll[i];
        for (int i = 0; i < NML; i++) agg_ml[i] += fr.ml[i];
        for (int i = 0; i < 256; i++) agg_of[i] += fr.of[i];
        fprintf(stderr, "%-16s nseq=%llu\n", argv[a], (unsigned long long)fr.nseq);
        free(seq); free(lits); free(src);
    }
    /* add a tiny baseline count to every symbol so the fixed code covers
     * all symbols that any profile could emit (no length-0 holes). */
    for (int i = 0; i < NLL; i++) agg_ll[i] += 1;
    for (int i = 0; i < NML; i++) agg_ml[i] += 1;
    for (int i = 0; i < 256; i++) agg_of[i] += 1;
    uint8_t ll[NLL], ml[NML], of[256];
    huff_lengths(agg_ll, NLL, ll, SMALL_MAXBITS);
    huff_lengths(agg_ml, NML, ml, SMALL_MAXBITS);
    huff_lengths(agg_of, 256, of, SMALL_MAXBITS);

    printf("/* fixed LL lengths */\nstatic const uint8_t LL_LEN_FIXED[NLL] = {");
    for (int i = 0; i < NLL; i++) printf("%s%d", i ? "," : "", ll[i]);
    printf("};\n");
    printf("/* fixed ML lengths */\nstatic const uint8_t ML_LEN_FIXED[NML] = {");
    for (int i = 0; i < NML; i++) printf("%s%d", i ? "," : "", ml[i]);
    printf("};\n");
    printf("/* fixed OF lengths */\nstatic const uint8_t OF_LEN_FIXED[256] = {");
    for (int i = 0; i < 256; i++) printf("%s%d", i ? "," : "", of[i]);
    printf("};\n");
    return 0;
}
