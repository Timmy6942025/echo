/* Static order-1 byte coder: range coder with M=4096 (shift-only split),
#include <stddef.h>
 * frequency table embedded from training and shared by both endpoints.
 * Zero model bytes are transmitted. */
#include "table.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdio.h>
#include <stdio.h>
#include <stdint.h>

#define M 4096u

typedef struct { uint8_t *d; size_t n,cap; int buf,bits; } BW;
static void bw_init(BW*b){b->d=NULL;b->n=b->cap=0;b->buf=b->bits=0;}
static void bw_put(BW*b,uint8_t v){if(b->n==b->cap){size_t nc=b->cap?b->cap*2:4096;uint8_t*nd=realloc(b->d,nc);if(!nd)abort();b->d=nd;b->cap=nc;}b->d[b->n++]=v;}
static void bw_bit(BW*b,int x){b->buf=(b->buf<<1)|(x&1);if(++b->bits==8){bw_put(b,(uint8_t)b->buf);b->buf=0;b->bits=0;}}
static void bw_flush(BW*b){if(b->bits){b->buf<<=(8-b->bits);bw_put(b,(uint8_t)b->buf);b->buf=0;b->bits=0;}}
typedef struct{const uint8_t*d;size_t n,pos;int buf,bits;}BR;
static void br_init(BR*b,const uint8_t*d,size_t n){b->d=d;b->n=n;b->pos=0;b->buf=0;b->bits=0;}
static int br_bit(BR*b){if(!b->bits){uint8_t v=b->pos<b->n?b->d[b->pos++]:0;b->buf=v;b->bits=8;}b->bits--;return(b->buf>>b->bits)&1;}

static inline uint32_t freq(int c,int s){ return FCUM[c][s+1]-FCUM[c][s]; }

size_t fse2_encode(const uint8_t*src,size_t n,uint8_t*dst,size_t cap){
    if(!n||cap<16)return 0;
    BW bw;bw_init(&bw);
    uint32_t low=0,high=0xFFFFFFFFu,pending=0;
    int prev=0;
    for(size_t i=0;i<n;i++){
        int s=src[i]; uint32_t a=FCUM[prev][s],f=freq(prev,s);
        uint64_t r=(uint64_t)(high-low)+1;
        uint32_t lo=(uint32_t)(low+((r*a)/M));
        uint32_t hi=(uint32_t)(low+((r*(a+f))/M));
        if(hi<=lo) hi=lo+1;
        low=lo;high=hi-1;
        for(;;){
            if(high<0x80000000u){bw_bit(&bw,0);while(pending>0){bw_bit(&bw,1);pending--;}}
            else if(low>=0x80000000u){bw_bit(&bw,1);low-=0x80000000u;high-=0x80000000u;while(pending>0){bw_bit(&bw,0);pending--;}}
            else if(low>=0x40000000u&&high<0xC0000000u){pending++;low-=0x40000000u;high-=0x40000000u;}
            else break;
            low<<=1;high=(high<<1)|1;
        }
        
        prev=s;
    }
    pending++;
    if(low<0x40000000u){bw_bit(&bw,0);while(pending>0){bw_bit(&bw,1);pending--;}}
    else{bw_bit(&bw,1);while(pending>0){bw_bit(&bw,0);pending--;}}
    bw_flush(&bw);
    if(bw.n+8>cap)return 0;
    memcpy(dst,"FS02",4);uint32_t u=(uint32_t)n;memcpy(dst+4,&u,4);
    memcpy(dst+8,bw.d,bw.n);free(bw.d);return bw.n+8;
}
static const uint8_t *src_check;
size_t fse2_decode(const uint8_t*src,size_t sl,uint8_t*dst,size_t want){
    if(sl<8||memcmp(src,"FS02",4))return 0;
    uint32_t n;memcpy(&n,src+4,4);if(n>want)return 0;
    BR br;br_init(&br,src+8,sl-8);
    uint32_t low=0,high=0xFFFFFFFFu,code=0;
    for(int i=0;i<32;i++)code=(code<<1)|(uint32_t)br_bit(&br);
    
    uint8_t*out=malloc(n?n:1);if(!out)abort();
    int prev=0;
    for(size_t i=0;i<n;i++){
        uint64_t r=(uint64_t)(high-low)+1;
        uint32_t cum=(uint32_t)(((uint64_t)(code-low)*M)/r);
        if(cum>=M)cum=M-1;
        /* Encoder rounds interval edges down; decoder's division can land one
         * below the true bucket. Nudge up when code is at/above the next edge. */
        {
            int s0=0; while(s0<255 && FCUM[prev][s0+1]<=cum) s0++;
            uint32_t edge=FCUM[prev][s0+1];
            uint64_t edge_code=low+(((uint64_t)r*edge)/M);
            if(code>=edge_code && s0<255) cum=edge;
        }
        int s=0;while(s<255&&FCUM[prev][s+1]<=cum)s++;
        if(FCUM[prev][s+1]<=cum) s=255;
        /* keep cum inside the chosen symbol's bucket after rounding */
        if(cum>=FCUM[prev][s+1]) cum=FCUM[prev][s+1]-1;
        uint32_t a=FCUM[prev][s],f=freq(prev,s);
        uint32_t lo=(uint32_t)(low+((r*a)/M));
        uint32_t hi=(uint32_t)(low+((r*(a+f))/M));
        if(hi<=lo) hi=lo+1;
        low=lo;high=hi-1;
        for(;;){
            if(high<0x80000000u){}
            else if(low>=0x80000000u){code-=0x80000000u;low-=0x80000000u;high-=0x80000000u;}
            else if(low>=0x40000000u&&high<0xC0000000u){code-=0x40000000u;low-=0x40000000u;high-=0x40000000u;}
            else break;
            low<<=1;high=(high<<1)|1;code=(code<<1)|(uint32_t)br_bit(&br);
        }
        out[i]=(uint8_t)s;prev=s;
    }
    memcpy(dst,out,n);free(out);return n;
}
