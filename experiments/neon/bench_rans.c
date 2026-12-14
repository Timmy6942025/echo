/* bench_rans.c - 4-lane NEON byte-level rANS (uniform 256-symbol alphabet).
 * rANS is the same interval coding idea as a range coder, but with a
 * power-of-two frequency it needs no carry propagation, so four lanes can
 * run in SIMD.  A verified round trip and throughput are included.
 */
#define _POSIX_C_SOURCE 200809L
#include "echo.h"
#include <arm_neon.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC_RAW,&t); return (double)t.tv_sec+(double)t.tv_nsec*1e-9; }
static volatile uint64_t sink;
static uint64_t rng=0x123456789abcdefULL;
static uint64_t rnd(void){ rng^=rng<<13; rng^=rng>>7; rng^=rng<<17; return rng; }

typedef struct { uint8_t *d; size_t len,cap; } Buf;
static void put8(Buf *b,uint8_t v){
    if(b->len+1>b->cap){ size_t nc=b->cap?b->cap*2:4096; b->d=realloc(b->d,nc); if(!b->d)abort(); b->cap=nc; }
    b->d[b->len++]=v;
}

/* ---- encoder: four lanes, 64-bit state, 16-bit scale, f=256 ------------ */
typedef struct { uint64x2_t x[2]; Buf out[4]; } RANS;
static void rans_init(RANS *r){
    for(int i=0;i<2;i++) r->x[i]=vdupq_n_u64(1ULL<<32);
    for(int i=0;i<4;i++) memset(&r->out[i],0,sizeof(Buf));
}
static void rans_bytes(RANS *r,uint32x4_t sym){
    uint32_t s[4]; vst1q_u32(s,sym);
    uint64x2_t x0=r->x[0], x1=r->x[1];
    uint64_t xv[4]; vst1q_u64(xv,x0); vst1q_u64(xv+2,x1);
    for(int l=0;l<4;l++){
        xv[l] = ((xv[l]>>8)<<16) + ((uint64_t)s[l]<<8) + (xv[l]&255);
        while(xv[l] >= (1ULL<<40)){ put8(&r->out[l],(uint8_t)xv[l]); xv[l]>>=8; }
    }
    r->x[0]=vld1q_u64(xv); r->x[1]=vld1q_u64(xv+2);
}
static void rans_flush(RANS *r){
    uint64_t xv[4]; vst1q_u64(xv,r->x[0]); vst1q_u64(xv+2,r->x[1]);
    for(int l=0;l<4;l++) for(int k=7;k>=0;k--) put8(&r->out[l],(uint8_t)(xv[l]>>(8*k)));
}

/* ---- scalar decoder for one lane (symbols are decoded backwards) ------- */
static uint8_t *rans_decode(const uint8_t *d,size_t len,size_t n){
    uint64_t x=0;
    for(size_t k=len-8;k<len;k++) x=(x<<8)|d[k];
    len-=8;
    uint8_t *out=malloc(n); if(!out)abort();
    for(size_t i=n;i>0;i--){
        while(x<(1ULL<<40)) x=(x<<8)|d[--len];
        uint32_t slot=(uint32_t)(x&0xFFFF);
        uint32_t s=slot>>8;
        x=(x>>16)*256+(slot&255);
        out[i-1]=(uint8_t)s;
    }
    return out;
}

#define REPS 5
int main(int argc,char **argv){
    size_t len;
    uint8_t *src;
    if(argc>2){
        FILE *f=fopen(argv[2],"rb"); if(!f){perror(argv[2]);exit(1);}
        fseek(f,0,SEEK_END); long n=ftell(f); fseek(f,0,SEEK_SET);
        len=(size_t)n; src=malloc(len);
        if(fread(src,1,len,f)!=len) exit(1);
        fclose(f);
        printf("input %s (%zu bytes), 4 lanes\n",argv[2],len);
    } else {
        len=argc>1?(size_t)strtoul(argv[1],NULL,10):1000000;
        src=malloc(len);
        for(size_t i=0;i<len;i++) src[i]=(uint8_t)rnd();
        printf("input %zu random bytes, 4 lanes\n",len);
    }
    uint8_t *dec=malloc(len);
    double best=1e30; size_t clen=0;
    uint8_t *ref[4]={0}; size_t reflen[4]={0};
    for(int r=0;r<REPS;r++){
        RANS e; rans_init(&e);
        double t0=now();
        for(size_t i=0;i+3<len;i+=4){
            uint32_t s[4]={src[i],src[i+1],src[i+2],src[i+3]};
            rans_bytes(&e,vld1q_u32(s));
        }
        rans_flush(&e);
        double dt=now()-t0; if(dt<best)best=dt;
        clen=e.out[0].len+e.out[1].len+e.out[2].len+e.out[3].len;
        sink+=clen;
        if(r==REPS-2){
            for(int l=0;l<4;l++){ ref[l]=malloc(e.out[l].len); memcpy(ref[l],e.out[l].d,e.out[l].len); reflen[l]=e.out[l].len; }
        }
        if(r==REPS-1){
            int ok=1;
            for(int l=0;l<4;l++) if(reflen[l]!=e.out[l].len||memcmp(ref[l],e.out[l].d,reflen[l])) ok=0;
            printf("encode determinism (2 runs): %s\n",ok?"byte-exact":"MISMATCH");
            for(int l=0;l<4;l++){
                size_t nl=len/4+(l<(int)(len%4)?1:0);
                uint8_t *p=rans_decode(e.out[l].d,e.out[l].len,nl);
                for(size_t i=0;i<nl;i++) dec[i*4+l]=p[i];
                free(p);
            }
            if(ok && memcmp(src,dec,len)) ok=0;
            printf("round trip: %s (stream %zu B)\n",ok?"OK":"MISMATCH",clen);
        }
        for(int l=0;l<4;l++) free(e.out[l].d);
    }
    printf("NEON rANS encode: %.4f s  %.2f MB/s\n",best,(double)len/best/1e6);
    for(int l=0;l<4;l++) free(ref[l]);
    (void)sink; free(src); free(dec); return 0;
}
