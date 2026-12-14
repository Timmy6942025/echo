#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hybrid.h"
static uint8_t *slurp(const char *p, size_t *n) {
    FILE *f=fopen(p,"rb"); fseek(f,0,SEEK_END); long s=ftell(f); fseek(f,0,SEEK_SET);
    uint8_t *b=malloc(s+16); fread(b,1,s,f); fclose(f); *n=s; return b;
}
static unsigned ld32(const uint8_t*p){return p[0]|p[1]<<8|p[2]<<16|((unsigned)p[3]<<24);}
int main(int argc,char**argv){
    size_t n;uint8_t*s=slurp(argv[1],&n);
    size_t cap=HZ_compressBound(n)+65536;uint8_t*e=malloc(cap);
    HZParams p;HZ_defaults(&p);
    if(argc>2&&!strcmp(argv[2],"tuned")){p.hashBits=11;p.candidates=4;p.minMatch=5;p.lazy=2;p.reps=8;p.insLimit=4;p.hashBytes=8;p.ofExact=2;}
    size_t z=HZ_compress(s,n,e,cap,&p);
    unsigned litlen=ld32(e+12), nlit=ld32(e+16), raw=ld32(e+4);
    printf("%s cfg=%s total=%zu raw=%u litstream=%u nlit=%u struct=%d litbits/byte=%.3f\n",
       argv[1],argc>2?argv[2]:"default",z,raw,litlen,nlit,(int)(z-litlen),
       nlit? (double)(litlen-6)*8/nlit : 0.0);
    return 0;
}
