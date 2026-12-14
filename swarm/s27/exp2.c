/* Second transform sweep, both LZ param profiles. */
#define _POSIX_C_SOURCE 200809L
#include "fastlz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint8_t *slurp(const char*p,size_t*n){FILE*f=fopen(p,"rb");if(!f){perror(p);exit(1);}fseek(f,0,SEEK_END);long s=ftell(f);fseek(f,0,SEEK_SET);uint8_t*b=malloc(s?s:1);if(fread(b,1,s,f)!=(size_t)s)exit(1);fclose(f);*n=s;return b;}
static void params(FLZParams*p,int prof){FLZ_defaults(p);if(prof==0){p->hashBits=11;p->candidates=4;p->minMatch=5;p->lazy=2;p->reps=8;p->insLimit=4;p->hashBytes=8;p->ofExact=2;}else{p->hashBits=15;p->candidates=2;p->minMatch=4;p->lazy=1;p->reps=4;p->insLimit=32;p->hashBytes=4;p->ofExact=0;}}
static size_t flz(const uint8_t*b,size_t n,int prof){FLZParams p;params(&p,prof);size_t cb=FLZ_compressBound(n)+8192;uint8_t*d=malloc(cb);size_t l=FLZ_compress(b,n,d,cb,&p);if(!l)l=(size_t)-1;free(d);return l;}
static size_t flzbest(const uint8_t*b,size_t n){size_t a=flz(b,n,0),c=flz(b,n,1);return a<c?a:c;}
static uint8_t* tr(const uint8_t*in,size_t n,int k){
    uint8_t*P=malloc(n?n:1);
    for(size_t i=0;i<n;i++){
        int val=in[i];
        switch(k){
        case 0: val=in[i]; break;
        case 1: val=in[i]-(i>=1?in[i-1]:0); break;
        case 2: val=in[i]-(i>=2?in[i-2]:0); break;
        case 3: val=in[i]-(i>=3?in[i-3]:0); break;
        case 4: val=in[i]-(i>=4?in[i-4]:0); break;
        case 5: val=in[i]-(i>=8?in[i-8]:0); break;
        case 6: val=in[i]^(i>=1?in[i-1]:0); break;
        case 7: val=in[i]^(i>=2?in[i-2]:0); break;
        case 8: val=in[i]^(i>=4?in[i-4]:0); break;
        case 9: val=(i>=2)?(in[i]-in[i-2])-(i>=4?(in[i-2]-in[i-4]):0):in[i]; break;
        }
        P[i]=(uint8_t)val;
    }
    return P;
}
int main(int argc,char**argv){
    static const char*nm[]={"id  ","d1  ","d2  ","d3  ","d4  ","d8  ","x1  ","x2  ","x4  ","dd2 "};
    for(int a=1;a<argc;a++){
        size_t n;uint8_t*src=slurp(argv[a],&n);const char*base=strrchr(argv[a],'/')?strrchr(argv[a],'/')+1:argv[a];
        printf("%s n=%zu\n",base,n);
        for(int k=0;k<10;k++){
            uint8_t*P=tr(src,n,k);
            printf("  %s lz=%8zu lzs=%8zu best=%8zu\n",nm[k],flz(P,n,0),flz(P,n,1),flzbest(P,n));
            free(P);
        }
        free(src);
    }
    return 0;
}
