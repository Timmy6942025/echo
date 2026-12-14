/* bench_rc4.c - scalar vs NEON 4-lane range coder (Echo-style interval math).
 * Four independent lanes are the only way SIMD can help: renormalisation is
 * a serial dependency inside each lane.  Bitstreams go to 4 buffers.
 */
#define _POSIX_C_SOURCE 200809L
#include "echo.h"
#include <arm_neon.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define HALF   0x80000000u
#define QUART  0x40000000u
#define THREQ  0xC0000000u

static double now(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC_RAW, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec*1e-9;
}
static volatile uint64_t sink;
static uint64_t rng=0x123456789abcdefULL;
static uint64_t rnd(void){ rng^=rng<<13; rng^=rng>>7; rng^=rng<<17; return rng; }

typedef struct { uint8_t *d; size_t len,cap; uint64_t acc; int nb; } BitOut;
static void bo_init(BitOut *b){ memset(b,0,sizeof(*b)); }
static void bo_bit(BitOut *b,int x){
    b->acc=(b->acc<<1)|(unsigned)(x&1);
    if(++b->nb==8){
        if(b->len==b->cap){ size_t nc=b->cap?b->cap*2:4096; b->d=realloc(b->d,nc); if(!b->d)abort(); b->cap=nc; }
        b->d[b->len++]=(uint8_t)b->acc; b->acc=0; b->nb=0;
    }
}
static void bo_flush(BitOut *b){
    if(b->nb){ b->acc<<=(8-b->nb); bo_bit(b,(int)(b->acc&1)); b->acc=0; b->nb=0; }
}

/* ---------- scalar per-lane coder (same arithmetic as echo_enc_bit) ------ */
typedef struct { uint32_t low,high,pend; BitOut bo; } Src;
static void src_init(Src *s){ s->low=0; s->high=0xFFFFFFFEu; s->pend=0; bo_init(&s->bo); }
static void src_bit(Src *s,uint16_t p,int bit){
    uint64_t range=(uint64_t)(s->high-s->low)+1;
    uint32_t split=(uint32_t)(s->low+((range*(65536u-p))>>16));
    if(bit) s->low=split; else s->high=split-1;
    for(;;){
        if(s->high<HALF){ bo_bit(&s->bo,0); while(s->pend){bo_bit(&s->bo,1);s->pend--;} }
        else if(s->low>=HALF){ bo_bit(&s->bo,1); while(s->pend){bo_bit(&s->bo,0);s->pend--;}
                               s->low-=HALF; s->high-=HALF; }
        else if(s->low>=QUART && s->high<THREQ){ s->pend++; s->low-=QUART; s->high-=QUART; }
        else break;
        s->low<<=1; s->high=(s->high<<1)|1;
    }
}
static void src_flush(Src *s){ for(int i=31;i>=0;i--) bo_bit(&s->bo,(int)((s->low>>i)&1)); bo_flush(&s->bo); }

/* ---------- NEON four-lane coder ---------------------------------------- */
typedef struct { uint32x4_t lo,hi; uint32_t pend[4]; BitOut bo[4]; } NeonRC;
static void nr_init(NeonRC *n){
    n->lo=vdupq_n_u32(0); n->hi=vdupq_n_u32(0xFFFFFFFEu); memset(n->pend,0,sizeof(n->pend));
    for(int i=0;i<4;i++) bo_init(&n->bo[i]);
}
static void nr_bits(NeonRC *n,uint32x4_t p,uint32x4_t bits){
    uint32x4_t range=vaddq_u32(vsubq_u32(n->hi,n->lo),vdupq_n_u32(1));
    uint32x4_t q=vsubq_u32(vdupq_n_u32(65536),p);
    uint64x2_t pl=vshrq_n_u64(vmull_u32(vget_low_u32(range),vget_low_u32(q)),16);
    uint64x2_t ph=vshrq_n_u64(vmull_u32(vget_high_u32(range),vget_high_u32(q)),16);
    uint32x4_t part=vcombine_u32(vmovn_u64(pl),vmovn_u64(ph));
    uint32x4_t split=vaddq_u32(n->lo,part);
    uint32x4_t bm=vceqq_u32(bits,vdupq_n_u32(1));
    n->lo=vbslq_u32(bm,split,n->lo);
    n->hi=vbslq_u32(bm,n->hi,vsubq_u32(split,vdupq_n_u32(1)));
    uint32_t c0[4],c1[4],c2[4];
    int guard=0;
    for(;;){
        if(++guard>64){ fprintf(stderr,"NR GUARD\n"); abort(); }
        uint32x4_t z=vcgtq_u32(vdupq_n_u32(HALF),n->hi);        /* hi < HALF */
        uint32x4_t o=vcgeq_u32(n->lo,vdupq_n_u32(HALF));         /* lo >= HALF */
        uint32x4_t emit01=vorrq_u32(z,o);
        uint32x4_t t=vbicq_u32(vandq_u32(vcgeq_u32(n->lo,vdupq_n_u32(QUART)),
                               vcgtq_u32(vdupq_n_u32(THREQ),n->hi)),emit01); /* hi < 3Q, and neither emit case */
        vst1q_u32(c0,z); vst1q_u32(c1,o); vst1q_u32(c2,t);
        uint32x4_t act=vorrq_u32(emit01,t);
        uint32x2_t al=vget_low_u32(act),ah=vget_high_u32(act);
        if(!al[0]&&!al[1]&&!ah[0]&&!ah[1]) break;
        for(int l=0;l<4;l++) if(c2[l]) n->pend[l]++;
        n->lo=vbslq_u32(o,vsubq_u32(n->lo,vdupq_n_u32(HALF)),n->lo);
        n->hi=vbslq_u32(o,vsubq_u32(n->hi,vdupq_n_u32(HALF)),n->hi);
        n->lo=vbslq_u32(t,vsubq_u32(n->lo,vdupq_n_u32(QUART)),n->lo);
        n->hi=vbslq_u32(t,vsubq_u32(n->hi,vdupq_n_u32(QUART)),n->hi);
        n->lo=vbslq_u32(act,vshlq_n_u32(n->lo,1),n->lo);
        n->hi=vbslq_u32(act,vorrq_u32(vshlq_n_u32(n->hi,1),vdupq_n_u32(1)),n->hi);
        for(int l=0;l<4;l++) if(c0[l]||c1[l]){
            int bit=c1[l]!=0;
            bo_bit(&n->bo[l],bit);
            for(uint32_t k=0;k<n->pend[l];k++) bo_bit(&n->bo[l],!bit);
            n->pend[l]=0;
        }
    }
}
static void nr_flush(NeonRC *n){
    uint32_t lo[4]; vst1q_u32(lo,n->lo);
    for(int l=0;l<4;l++){ for(int i=31;i>=0;i--) bo_bit(&n->bo[l],(int)((lo[l]>>i)&1)); bo_flush(&n->bo[l]); }
}

#define REPS 5
static void report(const char *name,double t,uint64_t bits){
    printf("%-34s %8.4f s  %8.3f MB/s  %9.3f Mbit/s\n",name,t,(double)bits/t/8e6,(double)bits/t/1e6);
}
int main(int argc,char **argv){
    size_t nbytes=argc>1?(size_t)strtoul(argv[1],NULL,10):1000000;
    size_t per=nbytes*2;
    uint32_t *p=malloc(nbytes*8*sizeof(*p)); uint32_t *bits=malloc(nbytes*8*sizeof(*bits));
    for(size_t i=0;i<nbytes*8;i++){ bits[i]=(uint32_t)(rnd()&1); p[i]=(uint32_t)(1+rnd()%4095); }
    printf("total input %zu bytes (%zu bits/lane)\n",nbytes,per);

    for(int mode=0;mode<2;mode++){
        double best=1e30;
        for(int r=0;r<REPS;r++){
            Src s[4]; for(int l=0;l<4;l++) src_init(&s[l]);
            double t0=now();
            for(size_t i=0;i<per;i++) for(int l=0;l<4;l++) src_bit(&s[l],mode?p[i*4+l]:2048,(int)bits[i*4+l]);
            for(int l=0;l<4;l++) src_flush(&s[l]);
            double dt=now()-t0; if(dt<best)best=dt;
            sink+=s[0].bo.len+s[1].bo.len+s[2].bo.len+s[3].bo.len;
            for(int l=0;l<4;l++) free(s[l].bo.d);
        }
        report(mode?"scalar RC4 (real probs)":"scalar RC4 (p=2048)",best,(uint64_t)nbytes*8);
    }
    for(int mode=0;mode<2;mode++){
        double best=1e30;
        for(int r=0;r<REPS;r++){
            NeonRC n; nr_init(&n);
            double t0=now();
            for(size_t i=0;i<per;i++){
                uint32x4_t pv=mode?vld1q_u32(p+i*4):vdupq_n_u32(2048);
                nr_bits(&n,pv,vld1q_u32(bits+i*4));
            }
            nr_flush(&n);
            double dt=now()-t0; if(dt<best)best=dt;
            sink+=n.bo[0].len+n.bo[1].len+n.bo[2].len+n.bo[3].len;
            for(int l=0;l<4;l++) free(n.bo[l].d);
        }
        report(mode?"NEON RC4 (real probs)":"NEON RC4 (p=2048)",best,(uint64_t)nbytes*8);
    }
    { /* byte-exact determinism: NEON vs scalar, 2000 bits per lane */
        Src s[4]; for(int l=0;l<4;l++) src_init(&s[l]);
        NeonRC n; nr_init(&n);
        int ok_state=1;
        for(size_t i=0;i<2000;i++){
            for(int l=0;l<4;l++) src_bit(&s[l],p[i*4+l],(int)bits[i*4+l]);
            nr_bits(&n,vld1q_u32(p+i*4),vld1q_u32(bits+i*4));
            uint32_t nl[4],nh[4]; vst1q_u32(nl,n.lo); vst1q_u32(nh,n.hi);
            for(int l=0;l<4;l++) if(s[l].low!=nl[l]||s[l].high!=nh[l]){
                /* state divergence */ ok_state=0; }
        }
        for(int l=0;l<4;l++) src_flush(&s[l]);
        nr_flush(&n);
        int ok=ok_state;
        for(int l=0;l<4;l++) if(s[l].bo.len!=n.bo[l].len||memcmp(s[l].bo.d,n.bo[l].d,s[l].bo.len)){
            ok=0; size_t k=0; while(k<s[l].bo.len&&k<n.bo[l].len&&s[l].bo.d[k]==n.bo[l].d[k])k++;
            printf("lane %d differs (%zu/%zu B) first diff byte %zu: %02x vs %02x\n",l,s[l].bo.len,n.bo[l].len,k,(unsigned)(k<s[l].bo.len?s[l].bo.d[k]:0),(unsigned)(k<n.bo[l].len?n.bo[l].d[k]:0));
            free(s[l].bo.d); free(n.bo[l].d);
        }
        printf("NEON vs scalar byte-exact: %s\n",ok?"OK":"MISMATCH");
    }
    (void)sink; free(p); free(bits); return 0;
}
