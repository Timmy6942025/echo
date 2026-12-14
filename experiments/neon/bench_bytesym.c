/* bench_bytesym.c - scalar byte-symbol range coder with Echo-style carry
 * handling.  One interval update per byte (not per bit).  Round-trip and
 * throughput measurement for the "byte-level arithmetic coding" ceiling. */
#define _POSIX_C_SOURCE 200809L
#include "echo.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define HALF 0x80000000u
#define QUART 0x40000000u
#define THREQ 0xC0000000u

static double now(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC_RAW,&t); return (double)t.tv_sec+(double)t.tv_nsec*1e-9; }
static volatile uint64_t sink;
static uint64_t rng=0x123456789abcdefULL;
static uint64_t rnd(void){ rng^=rng<<13; rng^=rng>>7; rng^=rng<<17; return rng; }

typedef struct { uint8_t *d; size_t len,cap; uint64_t acc; int nb; } BW;
static void bwbit(BW *b,int x){ b->acc=(b->acc<<1)|(unsigned)(x&1);
    if(++b->nb==8){ if(b->len==b->cap){size_t nc=b->cap?b->cap*2:4096;b->d=realloc(b->d,nc);b->cap=nc;} b->d[b->len++]=(uint8_t)b->acc;b->acc=0;b->nb=0; } }
static void bwalign(BW *b){ if(b->nb){ b->acc<<=(8-b->nb); bwbit(b,(int)(b->acc&1)); b->acc=0;b->nb=0; } }
typedef struct { const uint8_t *d; size_t len,pos; uint32_t buf; int nb; } BR;
static void brinit(BR *b,const uint8_t *d,size_t n){ b->d=d;b->len=n;b->pos=0;b->buf=0;b->nb=0; }
static int brbit(BR *b){ if(!b->nb){ b->buf=b->pos<b->len?b->d[b->pos++]:0; b->nb=8; } return (int)((b->buf>>(--b->nb))&1); }

typedef struct { uint32_t low,high,pend; BW bw; } Enc;
static void enc_init(Enc *e){ e->low=0;e->high=0xFFFFFFFFu;e->pend=0; memset(&e->bw,0,sizeof(BW)); }
static void emit(Enc *e,int b){ bwbit(&e->bw,b); while(e->pend){ bwbit(&e->bw,!b); e->pend--; } }
static void enc_byte(Enc *e,uint8_t s){
    uint64_t range=(uint64_t)(e->high-e->low)+1;
    uint32_t lo=(uint32_t)(e->low+((range*(uint64_t)s)>>8));
    uint32_t hi=(uint32_t)(e->low+((range*(uint64_t)(s+1))>>8))-1;
    e->low=lo; e->high=hi;
    for(;;){
        if(e->high<HALF) emit(e,0);
        else if(e->low>=HALF){ emit(e,1); e->low-=HALF; e->high-=HALF; }
        else if(e->low>=QUART && e->high<THREQ){ e->pend++; e->low-=QUART; e->high-=QUART; }
        else break;
        e->low<<=1; e->high=(e->high<<1)|1;
    }
}
static void enc_flush(Enc *e){ e->pend++; if(e->low<QUART) emit(e,0); else emit(e,1); bwalign(&e->bw); }

static uint8_t *decode(const uint8_t *d,size_t dlen,size_t n){
    BR br; brinit(&br,d,dlen);
    uint32_t code=0; for(int i=0;i<32;i++) code=(code<<1)|(uint32_t)brbit(&br);
    uint32_t low=0,high=0xFFFFFFFFu; uint8_t *out=malloc(n); if(!out)abort();
    for(size_t i=0;i<n;i++){
        uint64_t range=(uint64_t)(high-low)+1;
        uint32_t split0=(uint32_t)(low+((range*0)>>8)); /* not used */
        (void)split0;
        uint32_t val=(uint32_t)((((uint64_t)(code-low)<<8)/range));
        if(val>255) val=255;
        uint8_t s=(uint8_t)val;
        uint32_t lo=(uint32_t)(low+((range*(uint64_t)s)>>8));
        uint32_t hi=(uint32_t)(low+((range*(uint64_t)(s+1))>>8))-1;
        low=lo; high=hi; out[i]=s;
        for(;;){
            if(high<HALF){ /* nothing */ }
            else if(low>=HALF){ code-=HALF; low-=HALF; high-=HALF; }
            else if(low>=QUART && high<THREQ){ code-=QUART; low-=QUART; high-=QUART; }
            else break;
            low<<=1; high=(high<<1)|1; code=(code<<1)|(uint32_t)brbit(&br);
        }
    }
    return out;
}

#define REPS 5
int main(int argc,char **argv){
    size_t len=argc>1?(size_t)strtoul(argv[1],NULL,10):1000000;
    uint8_t *src=malloc(len); for(size_t i=0;i<len;i++) src[i]=(uint8_t)rnd();
    double best=1e30; size_t clen=0;
    for(int r=0;r<REPS;r++){
        Enc e; enc_init(&e);
        double t0=now();
        for(size_t i=0;i<len;i++) enc_byte(&e,src[i]);
        enc_flush(&e);
        double dt=now()-t0; if(dt<best)best=dt;
        clen=e.bw.len; sink+=clen;
        if(r==REPS-1){ uint8_t *out=decode(e.bw.d,e.bw.len,len);
            printf("round trip: %s\n",memcmp(src,out,len)?"MISMATCH":"OK"); free(out); }
        free(e.bw.d);
    }
    printf("byte-symbol RC encode: %.4f s  %.2f MB/s (stream %zu B)\n",best,(double)len/best/1e6,clen);
    (void)sink; free(src); return 0;
}
