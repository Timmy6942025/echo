/* Generate static literal Huffman code-length arrays from training corpora.
 * Groups (argv order must be):
 *  0 telemetry 1 tele2 2 logs 3 json 4 csv 5 text 6 source 7 english
 *  8 binary 9 random
 */
#include "fastlz_base.c"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *slurp(const char *path, size_t *n) {
    FILE *f=fopen(path,"rb"); if(!f){perror(path);exit(1);}
    fseek(f,0,SEEK_END); long sz=ftell(f); fseek(f,0,SEEK_SET);
    uint8_t *p=malloc((size_t)sz+64);
    if(fread(p,1,(size_t)sz,f)!=(size_t)sz){perror("fread");exit(1);}
    fclose(f); *n=(size_t)sz; return p;
}

#define NT 7
static const int grp[NT][10] = {
    {1,1,0,0,0,0,0,0,0,0}, /* 0: telemetry + tele2 */
    {0,0,0,1,0,0,0,0,0,0}, /* 1: json */
    {0,0,1,0,0,0,0,0,0,0}, /* 2: logs */
    {0,0,0,0,1,0,0,0,0,0}, /* 3: csv */
    {0,0,0,0,0,1,1,1,0,0}, /* 4: prose text/english/source */
    {0,0,0,0,0,0,0,0,1,0}, /* 5: binary */
    {0,0,0,0,0,0,0,0,0,1}, /* 6: random => flat */
};

int main(int argc, char **argv) {
    init_tables();
    if (argc < 10) { fprintf(stderr,"need 10 corpora\n"); return 1; }
    FLZParams p; FLZ_defaults(&p);
    p.hashBits=11;p.candidates=4;p.minMatch=5;p.lazy=2;p.reps=8;
    p.insLimit=4;p.hashBytes=8;p.ofExact=2;p.litCtx=1;
    static uint32_t fc[10][256];
    for(int fi=0;fi<10;fi++){
        size_t n; uint8_t *src=slurp(argv[fi+1],&n);
        uint8_t *lits=malloc(n+1); size_t nl=0; Freqs fr;
        Seq *seq=parse(src,n,&p,lits,&fr,&nl);
        if(!seq){fprintf(stderr,"parse fail %s\n",argv[fi+1]);return 1;}
        for(int c=0;c<2;c++) for(int i=0;i<256;i++) fc[fi][i]+=fr.lit[c][i];
        free(seq);free(lits);free(src);
    }
    printf("/* Static length-limited literal Huffman code lengths.\n"
           " * Derived offline from grouped corpora, +1 smoothing so all 256\n"
           " * symbols are covered. Max length <= %d. */\n", LIT_MAXBITS);
    printf("#define NSLIT %d\n", NT);
    printf("static const uint8_t SLEN[NSLIT][256] = {\n");
    for(int t=0;t<NT;t++){
        uint32_t agg[256]={0};
        for(int fi=0;fi<10;fi++) if(grp[t][fi]) for(int i=0;i<256;i++) agg[i]+=fc[fi][i];
        for(int i=0;i<256;i++) agg[i]+=1;
        uint8_t len[256]; huff_lengths(agg,256,len,LIT_MAXBITS);
        printf("  { /* table %d */\n    ",t);
        for(int i=0;i<256;i++) printf("%s%d%s", i%16==0?"\n      ":"", len[i], i==255?"":",");
        printf("\n  },\n");
        int hist[32]={0}; for(int i=0;i<256;i++) if(len[i]) hist[len[i]]++;
        fprintf(stderr,"table %d hist:",t);
        for(int b=1;b<=LIT_MAXBITS;b++) if(hist[b]) fprintf(stderr," %d:%d",b,hist[b]);
        fprintf(stderr,"\n");
    }
    printf("};\n");
    return 0;
}
