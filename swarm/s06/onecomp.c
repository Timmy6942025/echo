/* usage: onecomp FILE [base] */
#define _POSIX_C_SOURCE 200809L
#include "fastlz.h"
#include <stdio.h>
#include <stdlib.h>
extern const char *base_error(void);
extern void base_defaults(FLZParams *p);
extern size_t base_compressBound(size_t n);
extern size_t base_compress(const uint8_t*,size_t,uint8_t*,size_t,const FLZParams*);
static uint8_t *slurp(const char *p,size_t *n){
    FILE*f=fopen(p,"rb");if(!f){perror(p);exit(1);}
    fseek(f,0,SEEK_END);long s=ftell(f);fseek(f,0,SEEK_SET);
    uint8_t*b=malloc((size_t)s+64);
    if(fread(b,1,(size_t)s,f)!=(size_t)s){perror("fread");exit(1);}
    fclose(f);*n=(size_t)s;return b;
}
int main(int argc,char**argv){
    size_t n; uint8_t*src=slurp(argv[1],&n);
    FLZParams p; FLZ_defaults(&p);
    p.hashBits=11;p.candidates=4;p.minMatch=5;p.lazy=2;p.reps=8;
    p.insLimit=4;p.hashBytes=8;p.ofExact=2;
    size_t cap=FLZ_compressBound(n); uint8_t*dst=malloc(cap+64);
    int usebase = (argc>2 && argv[2][0]=='b');
    size_t r = usebase ? base_compress(src,n,dst,cap,&p)
                       : FLZ_compress(src,n,dst,cap,&p);
    printf("%zu\n",r);
    return 0;
}
