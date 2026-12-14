/* bench_byterc.c - 4-lane NEON byte-symbol range coder (uniform 256-symbol
 * alphabet, 64-bit interval state).  One interval update + one byte
 * renormalisation per input byte, instead of eight binary decisions.
 * Speed-ceiling experiment, not a replacement for Echo's adaptive model.
 */
#define _POSIX_C_SOURCE 200809L
#include "echo.h"
#include <arm_neon.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define RMIN 0x0100000000000000ULL  /* 2^56 */

static double now(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC_RAW,&t); return (double)t.tv_sec+(double)t.tv_nsec*1e-9; }
static volatile uint64_t sink;
static uint64_t rng=0x123456789abcdefULL;
static uint64_t rnd(void){ rng^=rng<<13; rng^=rng>>7; rng^=rng<<17; return rng; }

typedef struct { uint8_t *d; size_t len,cap; } Buf;
static void put8(Buf *b,uint8_t v){
    if(b->len+1>b->cap){ size_t nc=b->cap?b->cap*2:4096; b->d=realloc(b->d,nc); if(!b->d)abort(); b->cap=nc; }
    b->d[b->len++]=v;
}
static uint8_t get8(const uint8_t *d,size_t *pos,size_t len){
    if(*pos>=len) return 0;
    return d[(*pos)++];
}

/* ---------------- encoder (NEON, 4 lanes) ------------------------------- */
typedef struct { uint64x2_t lo[2],range[2]; Buf out[4]; } BRC;
static void brc_init(BRC *b){
    for(int i=0;i<2;i++){ b->lo[i]=vdupq_n_u64(0); b->range[i]=vdupq_n_u64(0xFFFFFFFFFFFFFFFFULL); }
    for(int i=0;i<4;i++) memset(&b->out[i],0,sizeof(Buf));
}
static void brc_bytes(BRC *b,uint32x4_t sym){
    uint32_t s4[4]; vst1q_u32(s4,sym);
    uint64x2_t r0=b->range[0],r1=b->range[1];
    uint64_t r[4]; vst1q_u64(r,r0); vst1q_u64(r+2,r1);
    uint64_t lo[4], part[4];
    vst1q_u64(lo,b->lo[0]); vst1q_u64(lo+2,b->lo[1]);
    for(int l=0;l<4;l++){
        part[l]=(r[l]*(uint64_t)s4[l])>>8;   /* cdf(s)/256 */
        lo[l]+=part[l]; r[l]>>=8;
        while(r[l]<RMIN){ put8(&b->out[l],(uint8_t)(lo[l]>>56)); lo[l]<<=8; r[l]<<=8; }
    }
    b->lo[0]=vld1q_u64(lo); b->lo[1]=vld1q_u64(lo+2);
    b->range[0]=vld1q_u64(r); b->range[1]=vld1q_u64(r+2);
}
static void brc_flush(BRC *b){
    uint64_t lo[4]; vst1q_u64(lo,b->lo[0]); vst1q_u64(lo+2,b->lo[1]);
    for(int l=0;l<4;l++) for(int k=7;k>=0;k--) put8(&b->out[l],(uint8_t)(lo[l]>>(8*k)));
}

/* ---------------- scalar decoder (one lane) ----------------------------- */
static uint8_t *decode_stream(const uint8_t *d,size_t len,size_t nbytes){
    size_t pos=0; uint64_t code=0;
    for(int k=0;k<8;k++) code=(code<<8)|get8(d,&pos,len);
    uint64_t lo=0, range=0xFFFFFFFFFFFFFFFFULL;
    uint8_t *out=malloc(nbytes); if(!out)abort();
    for(size_t i=0;i<nbytes;i++){
        __uint128_t num=((__uint128_t)(code-lo))<<8;
        uint32_t s=(uint32_t)(num/range); if(s>255)s=255;
        uint64_t part=(range*(uint64_t)s)>>8;
        lo+=part; range>>=8;
        while(range<RMIN){ code=(code<<8)|get8(d,&pos,len); lo<<=8; range<<=8; }
        out[i]=(uint8_t)s;
    }
    return out;
}

#define REPS 5
int main(int argc,char **argv){
    size_t len=argc>1?(size_t)strtoul(argv[1],NULL,10):1000000;
    uint8_t *src=malloc(len), *dec=malloc(len);
    for(size_t i=0;i<len;i++) src[i]=(uint8_t)rnd();
    printf("input %zu bytes, 4 lanes\n",len);
    double best=1e30; size_t outlen=0;
    for(int r=0;r<REPS;r++){
        BRC b; brc_init(&b);
        double t0=now();
        for(size_t i=0;i+3<len;i+=4){
            uint32_t s4[4]={src[i],src[i+1],src[i+2],src[i+3]};
            brc_bytes(&b,vld1q_u32(s4));
        }
        brc_flush(&b);
        double dt=now()-t0; if(dt<best)best=dt;
        outlen=b.out[0].len+b.out[1].len+b.out[2].len+b.out[3].len;
        sink+=outlen;
        if(r==REPS-1){
            int ok=1;
            for(int l=0;l<4;l++){
                size_t nl=len/4+(l<(int)(len%4)?1:0);
                uint8_t *p=decode_stream(b.out[l].d,b.out[l].len,nl);
                if(l==0 && len<=64){ fprintf(stderr,"lane0 src:"); for(size_t z=0;z<nl;z++) fprintf(stderr," %u",src[z*4]); fprintf(stderr,"\n dec:"); for(size_t z=0;z<nl;z++) fprintf(stderr," %u",p[z]); fprintf(stderr,"\n stream:"); for(size_t z=0;z<b.out[0].len&&z<32;z++) fprintf(stderr," %02x",b.out[0].d[z]); fprintf(stderr,"\n"); }
                for(size_t i=0;i<nl;i++){ if(dec[i*4+l]!=p[i]) ok=0; dec[i*4+l]=p[i]; }
                free(p);
            }
            if(ok && memcmp(src,dec,len)) ok=0;
            printf("round trip: %s (compressed %zu B total)\n",ok?"OK":"MISMATCH",outlen);
        }
        for(int l=0;l<4;l++) free(b.out[l].d);
    }
    printf("byte-range coder encode: %.4f s  %.2f MB/s\n",best,(double)len/best/1e6);
    (void)sink; free(src); free(dec); return 0;
}
