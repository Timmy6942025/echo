/* Determine whether a small set of FIXED literal Huffman tables can stay
 * within 2% of the adaptive canonical-Huffman literal size on every corpus.
 * Includes fastlz_base.c (read-only snapshot). Reports, per corpus:
 *   adaptive bits, bits under each candidate table, oracle-best bits,
 *   and net bytes after removing the two transmitted literal tables.
 */
#include "fastlz_base.c"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *p = (uint8_t *)malloc((size_t)sz + 64);
    if (fread(p, 1, (size_t)sz, f) != (size_t)sz) { perror("fread"); exit(1); }
    fclose(f); *n = (size_t)sz; return p;
}
static uint64_t bits_for(const uint32_t *f, const uint8_t *len) {
    uint64_t b = 0; for (int i = 0; i < 256; i++) b += (uint64_t)f[i] * len[i]; return b;
}
static int nz(const uint8_t *len) { int c=0; for(int i=0;i<256;i++) c+=len[i]!=0; return c; }
static void lz_params(FLZParams *p) {
    FLZ_defaults(p);
    p->hashBits=11; p->candidates=4; p->minMatch=5; p->lazy=2; p->reps=8;
    p->insLimit=4; p->hashBytes=8; p->ofExact=2; p->litCtx=1;
}
static void smooth_build(uint32_t *f, uint8_t *len) {
    for (int i=0;i<256;i++) f[i] += 1;          /* full coverage, no holes */
    huff_lengths(f, 256, len, LIT_MAXBITS);
}

#define MAXF 16
#define NTAB 6
int main(int argc, char **argv) {
    init_tables();
    char *fn[MAXF]; int nf=0;
    for (int a=1;a<argc;a++) if(nf<MAXF) fn[nf++]=argv[a];
    FLZParams p; lz_params(&p);

    static uint32_t fc[MAXF][2][256];
    static uint8_t  dl[MAXF][2][256];
    for (int fi=0; fi<nf; fi++) {
        size_t n; uint8_t *src=slurp(fn[fi], &n);
        uint8_t *lits=malloc(n+1); size_t nl=0; Freqs fr;
        Seq *seq=parse(src,n,&p,lits,&fr,&nl);
        if(!seq){fprintf(stderr,"parse fail\n");return 1;}
        for(int c=0;c<2;c++) for(int i=0;i<256;i++) fc[fi][c][i]=fr.lit[c][i];
        /* adaptive lengths, with smoothing for full coverage */
        uint32_t t0[256],t1[256];
        for(int i=0;i<256;i++){t0[i]=fr.lit[0][i];t1[i]=fr.lit[1][i];}
        smooth_build(t0,dl[fi][0]); smooth_build(t1,dl[fi][1]);
        free(seq); free(lits); free(src);
    }

    /* Candidate group definitions by corpus index (argv order):
     * 0 telemetry 1 tele2 2 logs 3 json 4 csv 5 text 6 source 7 english
     * 8 binary 9 random */
    static const int groups[NTAB][MAXF] = {
        {1,0,0,0,0,0,0,0,0,0}, /* T0: telemetry-like */
        {0,1,0,1,0,0,0,0,0,0}, /* T1: tele2+json */
        {0,0,1,0,0,0,0,0,0,0}, /* T2: logs */
        {0,0,0,0,1,0,0,0,0,0}, /* T3: csv */
        {0,0,0,0,0,1,1,1,0,0}, /* T4: text/english/source */
        {0,0,0,0,0,0,0,0,1,1}, /* T5: binary/random (flat) */
    };
    uint8_t L[NTAB][256];
    char *names[NTAB] = {"T0:tele","T1:tele2/json","T2:logs","T3:csv","T4:prose","T5:flat"};
    for(int t=0;t<NTAB;t++){
        uint32_t agg[256]={0};
        for(int fi=0;fi<nf;fi++) if(groups[t][fi])
            for(int c=0;c<2;c++) for(int i=0;i<256;i++) agg[i]+=fc[fi][c][i];
        smooth_build(agg,L[t]);
    }

    printf("%-16s %9s %9s %9s  %9s %9s %7s\n",
           "file","adaptive","oracle","T4prose","bestTab","deltaB","hdrSave");
    long long tot_delta=0, tot_adapt=0, tot_orac=0;
    for(int fi=0;fi<nf;fi++){
        uint64_t ad = bits_for(fc[fi][0],dl[fi][0]) + bits_for(fc[fi][1],dl[fi][1]);
        uint64_t best=~(uint64_t)0; int bt=-1; uint64_t prose=0;
        for(int t=0;t<NTAB;t++){
            uint64_t b = bits_for(fc[fi][0],L[t]) + bits_for(fc[fi][1],L[t]);
            if(t==4) prose=b;
            if(b<best){best=b;bt=t;}
        }
        int hdr = 2*(nz(dl[fi][0])+nz(dl[fi][1])); /* 2 adaptive tables */
        long long delta = (long long)(best-ad)/8 - hdr + 1; /* +1 selector byte */
        tot_delta+=delta; tot_adapt+=ad/8; tot_orac+=best/8;
        printf("%-16s %9llu %9llu %9llu  %9s %+9lld %7d\n",
               fn[fi],(unsigned long long)(ad/8),(unsigned long long)(best/8),
               (unsigned long long)(prose/8),names[bt],delta,hdr);
    }
    printf("TOTAL adaptive=%lld oracle=%lld netDelta=%+lld (%.2f%%)\n",
           tot_adapt,tot_orac,tot_delta,100.0*tot_delta/tot_adapt);
    return 0;
}
