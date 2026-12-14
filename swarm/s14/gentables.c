/* Generate 8 predefined LL/ML/OF Huffman length tables from representative
 * corpora.  Usage: gentables SUFFIX [-d] FILE...
 * SUFFIX is appended to NTAB / LL_TAB / ML_TAB / OF_TAB names.
 * -d selects the default profile instead of the "lz" profile. */
#include "fastlz_base.c"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *slurp(const char *path, size_t *n) {
    FILE *f=fopen(path,"rb"); if(!f){perror(path);exit(1);}
    fseek(f,0,SEEK_END); long sz=ftell(f); fseek(f,0,SEEK_SET);
    uint8_t *p=(uint8_t*)malloc((size_t)sz+64);
    if(fread(p,1,(size_t)sz,f)!=(size_t)sz){perror("fread");exit(1);}
    fclose(f); *n=(size_t)sz; return p;
}

int main(int argc, char **argv) {
    const char *sfx = argv[1];
    int def = 0, first = 2;
    if (argc > 2 && !strcmp(argv[2], "-d")) { def = 1; first = 3; }
    FLZParams p; FLZ_defaults(&p);
    if (!def) {
        p.hashBits=11;p.candidates=4;p.minMatch=5;
        p.lazy=2;p.reps=8;p.insLimit=4;p.hashBytes=8;p.ofExact=2;
    }
    int ntab=argc-first;
    printf("/* %d predefined tables (%s profile) */\n",ntab,def?"default":"lz");
    printf("#define NTAB%s %d\n",sfx,ntab);
    printf("static const uint8_t LL_TAB%s[NTAB%s][NLL] = {\n",sfx,sfx);
    for(int t=first;t<argc;t++){
        size_t n; uint8_t *src=slurp(argv[t],&n);
        uint8_t *lits=(uint8_t*)malloc(n+1); size_t nl=0; Freqs fr;
        Seq *seq=parse(src,n,&p,lits,&fr,&nl);
        if(!seq){fprintf(stderr,"parse fail %s\n",argv[t]);return 1;}
        for(int i=0;i<NLL;i++) fr.ll[i]++;
        uint8_t len[NLL]; huff_lengths(fr.ll,NLL,len,SMALL_MAXBITS);
        printf(" {"); for(int i=0;i<NLL;i++) printf("%s%d",i?",":"",len[i]); printf("},\n");
        free(seq);free(lits);free(src);
    }
    printf("};\nstatic const uint8_t ML_TAB%s[NTAB%s][NML] = {\n",sfx,sfx);
    for(int t=first;t<argc;t++){
        size_t n; uint8_t *src=slurp(argv[t],&n);
        uint8_t *lits=(uint8_t*)malloc(n+1); size_t nl=0; Freqs fr;
        Seq *seq=parse(src,n,&p,lits,&fr,&nl);
        for(int i=0;i<NML;i++) fr.ml[i]++;
        uint8_t len[NML]; huff_lengths(fr.ml,NML,len,SMALL_MAXBITS);
        printf(" {"); for(int i=0;i<NML;i++) printf("%s%d",i?",":"",len[i]); printf("},\n");
        free(seq);free(lits);free(src);
    }
    printf("};\nstatic const uint8_t OF_TAB%s[NTAB%s][256] = {\n",sfx,sfx);
    for(int t=first;t<argc;t++){
        size_t n; uint8_t *src=slurp(argv[t],&n);
        uint8_t *lits=(uint8_t*)malloc(n+1); size_t nl=0; Freqs fr;
        Seq *seq=parse(src,n,&p,lits,&fr,&nl);
        for(int i=0;i<256;i++) fr.of[i]++;
        uint8_t len[256]; huff_lengths(fr.of,256,len,SMALL_MAXBITS);
        printf(" {"); for(int i=0;i<256;i++) printf("%s%d",i?",":"",len[i]); printf("},\n");
        free(seq);free(lits);free(src);
    }
    printf("};\n");
    return 0;
}
