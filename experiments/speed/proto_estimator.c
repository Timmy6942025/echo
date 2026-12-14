/* Fast byte-level model feasibility estimator.
 * Prints ideal entropy (bits) for a mixture of count models, with an
 * optional LZ match shortcut.  No arithmetic coder, just -log2(P(byte)). */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <math.h>
#include <string.h>

#define NB 4096
#define CTX1 256
#define CTX2 4096
#define CTX3 4096
#define MATCH_SIZE (1u<<19)

typedef struct { uint16_t c[256]; uint32_t n; } Dist;

static uint64_t h1(uint64_t k){ k*=0x9E3779B97F4A7C15ULL; k^=k>>29; return k; }
static double lg2(double x){ return log(x)/log(2.0); }

int main(int argc,char**argv){
    int use_match = argc>1 && atoi(argv[1]);
    for(int fi=2;fi<argc;fi++){
        FILE*f=fopen(argv[fi],"rb"); if(!f){perror("fopen");continue;}
        fseek(f,0,SEEK_END); long n=ftell(f); fseek(f,0,SEEK_SET);
        uint8_t *d=malloc(n); fread(d,1,n,f); fclose(f);
        Dist *m0=calloc(1,sizeof(Dist));
        Dist *m1=calloc(CTX1,sizeof(Dist));
        Dist *m2=calloc(CTX2,sizeof(Dist));
        Dist *m3=calloc(CTX3,sizeof(Dist));
        uint32_t *mt=calloc(MATCH_SIZE,sizeof(uint32_t));
        double bits=0.0; long matches=0;
        uint32_t mpos=0, mlen=0; int mvalid=0;
        for(long i=0;i<n;i++){
            uint8_t b=d[i];
            uint8_t p0=i?d[i-1]:0, p1=i>=2?d[i-2]:0, p2=i>=3?d[i-3]:0;
            int c1=p0;
            int c2=(int)(h1(((uint64_t)p1<<8)|p0)&(CTX2-1));
            int c3=(int)(h1(((uint64_t)p2<<16)|((uint64_t)p1<<8)|p0)&(CTX3-1));
            Dist *v[4]={m0,m1+c1,m2+c2,m3+c3};
            /* weights favour higher order but keep floors */
            static const double w[4]={0.05,0.25,0.55,0.15};
            double tot=0; double prob=0;
            for(int m=0;m<4;m++){
                double den=v[m]->n+256.0;
                double wm=w[m];
                tot+=wm;
                prob+=wm*(v[m]->c[b]+1.0)/den;
            }
            prob/=tot;
            if(prob<1e-7)prob=1e-7;
            int matched = mvalid && mpos+mlen < (uint32_t)i && d[mpos+mlen]==b;
            if(use_match && matched){
                bits += 0.02; matches++;
            } else {
                bits -= lg2(prob);
                if(use_match) bits += 0.02; /* mismatch flag */
            }
            for(int m=0;m<4;m++){
                if(v[m]->n>=60000){ for(int k=0;k<256;k++) v[m]->c[k]>>=1; v[m]->n>>=1; }
                v[m]->c[b]++; v[m]->n++;
            }
            /* simple LZ: one candidate, 4-byte hash */
            if(i>=4){
                uint64_t k=0; for(int t=1;t<=4;t++) k=(k<<8)|d[i-t];
                uint32_t slot=(uint32_t)(h1(k)&(MATCH_SIZE-1));
                uint32_t cand=mt[slot]; mt[slot]=(uint32_t)i+1;
                if(!matched && cand && cand<=(uint32_t)i){
                    uint32_t pos=cand-1, l=0;
                    while(l<64 && pos+l<(uint32_t)i && i+l<(uint32_t)n && d[pos+l]==d[i+l]) l++;
                    if(l>=4){ mpos=pos; mlen=l; mvalid=1; }
                    else mvalid=0;
                }
            }
        }
        printf("%s n=%ld bits=%.0f bytes=%.0f matches=%ld\n",argv[fi],n,bits,bits/8,matches);
        free(m0);free(m1);free(m2);free(m3);free(mt);free(d);
    }
    return 0;
}
