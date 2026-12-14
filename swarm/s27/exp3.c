/* Third sweep: RLE + delta2 combinations under both LZ profiles. */
#define _POSIX_C_SOURCE 200809L
#include "fastlz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint8_t *slurp(const char*p,size_t*n){FILE*f=fopen(p,"rb");if(!f){perror(p);exit(1);}fseek(f,0,SEEK_END);long s=ftell(f);fseek(f,0,SEEK_SET);uint8_t*b=malloc(s?s:1);if(fread(b,1,s,f)!=(size_t)s)exit(1);fclose(f);*n=s;return b;}
static void params(FLZParams*p,int prof){FLZ_defaults(p);if(prof==0){p->hashBits=11;p->candidates=4;p->minMatch=5;p->lazy=2;p->reps=8;p->insLimit=4;p->hashBytes=8;p->ofExact=2;}else{p->hashBits=15;p->candidates=2;p->minMatch=4;p->lazy=1;p->reps=4;p->insLimit=32;p->hashBytes=4;p->ofExact=0;}}
static size_t flz(const uint8_t*b,size_t n,int prof){FLZParams p;params(&p,prof);size_t cb=FLZ_compressBound(n)+8192;uint8_t*d=malloc(cb);size_t l=FLZ_compress(b,n,d,cb,&p);if(!l)l=(size_t)-1;free(d);return l;}
static size_t vlen(uint32_t v){size_t k=1;while(v>=128){v>>=7;k++;}return k;}
static size_t putv(uint8_t*p,uint32_t v){size_t k=0;while(v>=128){p[k++]=(v&127)|0x80;v>>=7;}p[k++]=v;return k;}
static unsigned pickesc(const uint8_t*in,size_t n){size_t f[256]={0};for(size_t i=0;i<n;i++)f[in[i]]++;unsigned b0=0;size_t bf=(size_t)-1;for(unsigned b=0;b<256;b++){if(b==1||b==2||b==4||b==8)continue;if(f[b]<bf){bf=f[b];b0=b;}}return b0;}
/* inline periodic RLE; only periods given in the mask */
static uint8_t*rle(const uint8_t*in,size_t n,unsigned mask,size_t*pn,unsigned*E){
    unsigned E2=pickesc(in,n);*E=E2;uint8_t*P=malloc(2*n+64);size_t q=0,i=0;
    for(;i<n;){
        if(in[i]==E2){P[q++]=E2;P[q++]=E2;i++;continue;}
        int bp=0;size_t br=0,bs=0;
        for(unsigned p=1;p<=8;p*=2){
            if(!(mask&p))continue;if(p>n-i)break;if(i>=p&&in[i-p]==in[i])continue;
            unsigned m;for(m=1;m<p;m++)if(in[i+m]!=in[i])break;if(m!=p)continue;
            size_t r=1;for(;;){size_t pos=i+r*p;if(pos>n||p>n-pos)break;unsigned j;for(j=0;j<p;j++)if(in[pos+j]!=in[i+j])break;if(j!=p)break;r++;}
            if(r<4)continue;size_t tok=2+p+vlen((uint32_t)r);if(p*r>tok){size_t s=p*r-tok;if(s>bs){bs=s;bp=(int)p;br=r;}}
        }
        if(bp){P[q++]=E2;P[q++]=(uint8_t)bp;q+=putv(P+q,(uint32_t)br);for(int m=0;m<bp;m++)P[q++]=in[i+m];i+=(size_t)bp*br;}
        else P[q++]=in[i++];
    }
    *pn=q;return P;
}
static uint8_t*d2(const uint8_t*in,size_t n){uint8_t*P=malloc(n?n:1);for(size_t i=0;i<n;i++)P[i]=(uint8_t)(in[i]-(i>=2?in[i-2]:0));return P;}
static void rep(const char*tag,const uint8_t*P,size_t pn){size_t a=flz(P,pn,0),b=flz(P,pn,1);printf("  %-24s pn=%8zu lz=%8zu lzs=%8zu best=%8zu\n",tag,pn,a,b,a<b?a:b);}
int main(int argc,char**argv){
    for(int a=1;a<argc;a++){
        size_t n;uint8_t*src=slurp(argv[a],&n);const char*nm=strrchr(argv[a],'/')?strrchr(argv[a],'/')+1:argv[a];
        printf("%s n=%zu\n",nm,n);
        size_t pn;unsigned E;uint8_t*P;
        rep("raw",src,n);
        P=rle(src,n,1,&pn,&E);rep("rle p1 (zero runs)",P,pn);free(P);
        P=rle(src,n,15,&pn,&E);rep("rle p1/2/4/8",P,pn);free(P);
        uint8_t*D=d2(src,n);
        rep("delta2",D,n);
        P=rle(D,n,15,&pn,&E);rep("delta2 + rle all",P,pn);free(P);
        P=rle(D,n,1,&pn,&E);rep("delta2 + rle p1",P,pn);free(P);
        free(D);free(src);
    }
    return 0;
}
