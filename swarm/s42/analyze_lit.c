/* Survey: literal entropy-coding cost under adaptive canonical Huffman vs
 * candidate fixed (static) literal Huffman tables.
 *
 * Includes fastlz_base.c so we can call parse(), Freqs, huff_lengths().
 * No core files are modified.
 */
#include "fastlz_base.c"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static uint8_t *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *p = (uint8_t *)malloc((size_t)sz + 64);
    if (fread(p, 1, (size_t)sz, f) != (size_t)sz) { perror("fread"); exit(1); }
    fclose(f); *n = (size_t)sz; return p;
}

static uint64_t bits_for(const uint32_t *f, const uint8_t *len, int nsym) {
    uint64_t b = 0;
    for (int i = 0; i < nsym; i++) b += (uint64_t)f[i] * len[i];
    return b;
}

static int nz(const uint8_t *len, int nsym) {
    int c = 0; for (int i = 0; i < nsym; i++) c += len[i] != 0; return c;
}

static double now_ms(void) {
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}

/* lz profile from cli.c */
static void lz_params(FLZParams *p) {
    FLZ_defaults(p);
    p->hashBits = 11; p->candidates = 4; p->minMatch = 5;
    p->lazy = 2; p->reps = 8; p->insLimit = 4; p->hashBytes = 8;
    p->ofExact = 2; p->litCtx = 1;
}

#define MAXF 16
static char *files[MAXF];
static int nf = 0;

int main(int argc, char **argv) {
    init_tables();
    for (int a = 1; a < argc; a++) if (nf < MAXF) files[nf++] = argv[a];

    FLZParams p; lz_params(&p);

    /* Pass 1: parse each corpus, aggregate literal frequencies for a
     * global static table, and store per-corpus frequencies. */
    static uint32_t agg[2][256];
    static uint32_t all_lit[256];
    static uint32_t fc[MAXF][2][256];
    static uint64_t nlits[MAXF];
    static size_t rawsz[MAXF];

    for (int fi = 0; fi < nf; fi++) {
        size_t n; uint8_t *src = slurp(files[fi], &n);
        rawsz[fi] = n;
        uint8_t *lits = (uint8_t *)malloc(n + 1);
        size_t nl = 0; Freqs fr;
        double t0 = now_ms();
        Seq *seq = parse(src, n, &p, lits, &fr, &nl);
        double t1 = now_ms();
        if (!seq) { fprintf(stderr, "parse fail %s\n", files[fi]); return 1; }
        /* sum literal counts across both contexts */
        uint64_t tot = 0;
        for (int c = 0; c < 2; c++)
            for (int i = 0; i < 256; i++) { fc[fi][c][i] = fr.lit[c][i]; tot += fr.lit[c][i]; }
        nlits[fi] = tot;
        for (int c = 0; c < 2; c++)
            for (int i = 0; i < 256; i++) {
                agg[c][i] += fr.lit[c][i];
                all_lit[i] += fr.lit[c][i];
            }
        printf("PARSE %-16s raw=%8zu lit=%8llu  %.2f ms\n",
               files[fi], n, (unsigned long long)tot, t1 - t0);
        free(seq); free(lits); free(src);
    }

    /* Global static tables (with +1 smoothing so all 256 symbols present). */
    static uint32_t gs[2][256];
    for (int c = 0; c < 2; c++) for (int i = 0; i < 256; i++) gs[c][i] = agg[c][i] + 1;
    uint8_t glen[2][256];
    huff_lengths(gs[0], 256, glen[0], LIT_MAXBITS);
    huff_lengths(gs[1], 256, glen[1], LIT_MAXBITS);

    /* Family tables: derive from subsets of corpora. */
    static uint32_t fam[4][256]; int famn[4] = {0};
    /* heuristics filled below by index sets */
    static uint8_t flen[4][256];

    /* print global code length histogram */
    printf("\nGLOBAL code-length hist ctx0:");
    int ch[32] = {0}; for (int i=0;i<256;i++) if(glen[0][i]) ch[glen[0][i]]++;
    for (int b=1;b<=LIT_MAXBITS;b++) if(ch[b]) printf(" %d:%d",b,ch[b]);
    printf("\n");

    printf("\n%-16s %10s %10s %10s %10s %10s %10s\n",
           "file", "litcnt", "dynBits", "globBits", "deltaB", "hdrSave", "netB");
    for (int fi = 0; fi < nf; fi++) {
        uint8_t dl[2][256];
        static uint32_t tmp[2][256];
        for (int c=0;c<2;c++) for(int i=0;i<256;i++) tmp[c][i]=fc[fi][c][i];
        huff_lengths(tmp[0],256,dl[0],LIT_MAXBITS);
        uint32_t z = 0; for(int i=0;i<256;i++) if(!dl[0][i]) z=1;
        if (z) { /* ensure all symbols covered: add 1 to zero entries and rebuild */
            for(int i=0;i<256;i++) if(!dl[0][i]) tmp[0][i]=1;
            huff_lengths(tmp[0],256,dl[0],LIT_MAXBITS);
        }
        uint64_t dyn = bits_for(fc[fi][0],dl[0],256);
        uint64_t glob = bits_for(fc[fi][0],glen[0],256) + bits_for(fc[fi][1],glen[1],256);
        /* dynamic used two tables (ctx0/ctx1); compute both properly */
        uint32_t tmp1[256]; for(int i=0;i<256;i++) tmp1[i]=fc[fi][1][i];
        uint8_t dl1[256]; huff_lengths(tmp1,256,dl1,LIT_MAXBITS);
        z=0; for(int i=0;i<256;i++) if(!dl1[i]) z=1;
        if(z){for(int i=0;i<256;i++) if(!dl1[i]) tmp1[i]=1; huff_lengths(tmp1,256,dl1,LIT_MAXBITS);}
        dyn = bits_for(fc[fi][0],dl[0],256) + bits_for(fc[fi][1],dl1,256);
        int64_t deltaB = (int64_t)(glob - dyn) / 8;
        /* header saving: dyn transmits 2 tables, glob transmits none */
        int hdrSave = 2 * (nz(dl[0],256) + nz(dl1,256));
        printf("%-16s %10llu %10llu %10llu %+10lld %10d %+10lld\n",
               files[fi], (unsigned long long)nlits[fi],
               (unsigned long long)dyn, (unsigned long long)glob,
               (long long)deltaB, hdrSave, (long long)deltaB - hdrSave);
    }
    return 0;
}
