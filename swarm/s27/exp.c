/* Transform experiments: which prefilter actually helps FLZ? */
#define _POSIX_C_SOURCE 200809L
#include "fastlz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *slurp(const char*p,size_t*n){FILE*f=fopen(p,"rb");if(!f){perror(p);exit(1);}fseek(f,0,SEEK_END);long s=ftell(f);fseek(f,0,SEEK_SET);uint8_t*b=malloc(s?s:1);if(fread(b,1,s,f)!=(size_t)s)exit(1);fclose(f);*n=s;return b;}
static void params(FLZParams*p){FLZ_defaults(p);p->hashBits=11;p->candidates=4;p->minMatch=5;p->lazy=2;p->reps=8;p->insLimit=4;p->hashBytes=8;p->ofExact=2;}
static size_t flzsize(const uint8_t*b,size_t n){FLZParams p;params(&p);size_t cb=FLZ_compressBound(n)+8192;uint8_t*d=malloc(cb);size_t l=FLZ_compress(b,n,d,cb,&p);if(!l)l=(size_t)-1;free(d);return l;}

static size_t vlen(uint32_t v){size_t k=1;while(v>=128){v>>=7;k++;}return k;}
static size_t putv(uint8_t*p,uint32_t v){size_t k=0;while(v>=128){p[k++]=(v&127)|0x80;v>>=7;}p[k++]=v;return k;}
static unsigned pickesc(const uint8_t*in,size_t n){size_t f[256]={0};for(size_t i=0;i<n;i++)f[in[i]]++;unsigned b0=0;size_t bf=(size_t)-1;for(unsigned b=0;b<256;b++){if(b==1||b==2||b==4||b==8)continue;if(f[b]<bf){bf=f[b];b0=b;}}return b0;}

/* inline periodic RLE, returns buf, sets E and pn */
static uint8_t *rle(const uint8_t*in,size_t n,size_t*pn,unsigned*E){
    unsigned E2=pickesc(in,n);*E=E2;uint8_t*P=malloc(2*n+64);size_t q=0,i=0;
    static const unsigned per[4]={1,2,4,8};
    while(i<n){
        if(in[i]==E2){P[q++]=E2;P[q++]=E2;i++;continue;}
        int bp=0;size_t br=0,bs=0;
        for(int k=0;k<4;k++){unsigned p=per[k];if(p>n-i)break;if(i>=p&&in[i-p]==in[i])continue;unsigned m;for(m=1;m<p;m++)if(in[i+m]!=in[i])break;if(m!=p)continue;
            size_t r=1;for(;;){size_t pos=i+r*p;if(pos>n||p>n-pos)break;unsigned j;for(j=0;j<p;j++)if(in[pos+j]!=in[i+j])break;if(j!=p)break;r++;}
            if(r<4)continue;size_t tok=2+p+vlen((uint32_t)r);if(p*r>tok){size_t s=p*r-tok;if(s>bs){bs=s;bp=(int)p;br=r;}}}
        if(bp){P[q++]=E2;P[q++]=(uint8_t)bp;q+=putv(P+q,(uint32_t)br);for(int m=0;m<bp;m++)P[q++]=in[i+m];i+=(size_t)bp*br;}
        else P[q++]=in[i++];
    }
    *pn=q;return P;
}
static uint8_t *delta1(const uint8_t*in,size_t n){uint8_t*P=malloc(n?n:1);int prev=0;for(size_t i=0;i<n;i++){P[i]=(uint8_t)(in[i]-prev);prev=in[i];}return P;}
static uint8_t *delta2(const uint8_t*in,size_t n){uint8_t*P=malloc(n?n:1);for(size_t i=0;i<n;i++)P[i]=(uint8_t)(in[i]-(i>=2?in[i-2]:0));return P;}
static uint8_t *delta4(const uint8_t*in,size_t n){uint8_t*P=malloc(n?n:1);for(size_t i=0;i<n;i++)P[i]=(uint8_t)(in[i]-(i>=4?in[i-4]:0));return P;}
static uint8_t *zerodel(const uint8_t*in,size_t n,size_t*pn,uint8_t**bm){
    uint8_t*B=calloc((n+7)/8? (n+7)/8:1,1);uint8_t*P=malloc(n?n:1);size_t q=0;
    for(size_t i=0;i<n;i++){if(in[i]==0)B[i>>3]|=1u<<(i&7);else P[q++]=in[i];}
    *pn=q;*bm=B;return P;
}
int main(int argc,char**argv){
    for(int a=1;a<argc;a++){
        size_t n;uint8_t*src=slurp(argv[a],&n);const char*nm=strrchr(argv[a],'/')?strrchr(argv[a],'/')+1:argv[a];
        size_t base=flzsize(src,n);
        size_t pn;unsigned E;uint8_t*P=rle(src,n,&pn,&E);size_t sr=flzsize(P,pn);
        uint8_t*D;
        D=delta1(src,n);size_t s1=flzsize(D,n);free(D);
        D=delta2(src,n);size_t s2=flzsize(D,n);free(D);
        D=delta4(src,n);size_t s4=flzsize(D,n);free(D);
        uint8_t*B;D=zerodel(src,n,&pn,&B);size_t sz=flzsize(D,pn);size_t zb=flzsize(B,(n+7)/8);free(D);free(B);
        printf("%-20s base=%8zu rle=%8zu(->%zu) d1=%8zu d2=%8zu d4=%8zu zerolit=%8zu bitmap=%8zu sum=%8zu\n",
            nm,base,pn,sr,s1,s2,s4,sz,zb,sz+zb+8);
        free(src);free(P);
    }
    return 0;
}
