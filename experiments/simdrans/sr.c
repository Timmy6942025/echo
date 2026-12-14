/* 4-lane rANS byte coder, adaptive order-0 model, zero transmitted model bytes.
 * Encoder and decoder traverse lanes in the same reverse order so frequency
 * adaptation is identical without sending the model. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define F 1024u
#define INIT 4u
#define NSYM 256
#define LANES 4

typedef struct { uint16_t f[NSYM+1]; } Fen;
static void fen_init(Fen *t){ for(int i=1;i<=NSYM;i++) t->f[i]=(uint16_t)((i&(-i))*INIT); }
static void fen_add(Fen *t,int i,int d){ for(;i<=NSYM;i+=i&(-i)) t->f[i]=(uint16_t)(t->f[i]+d); }
static int fen_find(Fen *t,uint32_t target){ /* smallest i with prefix(i) > target */
    int i=0; uint32_t acc=0;
    for(int step=128;step;step>>=1){ int j=i+step; if(j<=NSYM && acc+t->f[j]<=target){ i=j; acc+=t->f[j]; } }
    return i+1;
}
static uint32_t fen_prefix(Fen *t,int i){ uint32_t s=0; for(;i>0;i-=i&(-i)) s+=t->f[i]; return s; }

typedef struct { uint8_t *d; size_t n,cap; } Buf;
static void push(Buf *b,uint8_t v){ if(b->n==b->cap){size_t nc=b->cap?b->cap*2:4096; uint8_t*nd=realloc(b->d,nc); if(!nd)abort(); b->d=nd;b->cap=nc;} b->d[b->n++]=v; }

size_t sr_encode(const uint8_t *src,size_t n,uint8_t *dst,size_t cap){
    if(cap<32||n==0) return 0;
    size_t groups=(n+LANES-1)/LANES;
    Buf out[LANES]; memset(out,0,sizeof out);
    uint32_t x[LANES]; for(int l=0;l<LANES;l++) x[l]=F;
    Fen fen; fen_init(&fen);
    for(size_t g=groups;g>0;g--){
        for(int l=0;l<LANES;l++){
            size_t pos=(g-1)*LANES+(size_t)l;
            uint8_t s=pos<n?src[pos]:0;
            uint16_t f1=(uint16_t)(fen_prefix(&fen,s+1)-fen_prefix(&fen,s));
            uint32_t start=fen_prefix(&fen,s);
            uint32_t xx=(x[l]/f1)*F+start+(x[l]%f1);
            while(xx>=2*F){ push(&out[l],(uint8_t)xx); xx>>=8; }
            x[l]=xx;
            if(f1<900){ int t=((s+1)&255)+1; uint16_t ft=0;
                for(int k=0;k<NSYM;k++){ int q=((s+1+k)&255)+1; ft=(uint16_t)(fen_prefix(&fen,q)-fen_prefix(&fen,q-1)); if(ft>1){ t=q; break; } }
                if(ft>1){ fen_add(&fen,s+1,1); fen_add(&fen,t,-1); }
            }
        }
    }
    size_t hdr=12+4*LANES;
    if(hdr+12>n+cap) return 0;
    memcpy(dst,"SR01",4);
    uint32_t u32[2]={(uint32_t)n,(uint32_t)groups};
    memcpy(dst+4,u32,8);
    size_t p=hdr;
    for(int l=0;l<LANES;l++){ u32[0]=(uint32_t)out[l].n; memcpy(dst+p,u32,4); p+=4; }
    for(int l=0;l<LANES;l++){ memcpy(dst+p,out[l].d,out[l].n); p+=out[l].n; dst[p++]=(uint8_t)x[l]; dst[p++]=(uint8_t)(x[l]>>8); }
    for(int l=0;l<LANES;l++) free(out[l].d);
    return p;
}

size_t sr_decode(const uint8_t *src,size_t srclen,uint8_t *dst,size_t want){
    if(srclen<28||memcmp(src,"SR01",4)) return 0;
    uint32_t n,groups; memcpy(&n,src+4,4); memcpy(&groups,src+8,4);
    size_t lens[LANES]; size_t p=12;
    for(int l=0;l<LANES;l++){ uint32_t v; memcpy(&v,src+p,4); p+=4; lens[l]=v; }
    size_t off=12+4*LANES;
    uint8_t *streams[LANES];
    for(int l=0;l<LANES;l++){ streams[l]=(uint8_t*)src+off; off+=lens[l]; }
    uint32_t x[LANES];
    for(int l=0;l<LANES;l++){
        const uint8_t *end=streams[l]+lens[l];
        x[l]=(uint32_t)end[0]|((uint32_t)end[1]<<8);
    }
    Fen fen; fen_init(&fen);
    uint8_t *res=calloc(groups*LANES?groups*LANES:1,1); if(!res)abort();
    for(size_t g=groups;g>0;g--){
        for(int l=0;l<LANES;l++){
            uint32_t slot=x[l]&(F-1);
            int s=fen_find(&fen,slot);
            uint32_t start=fen_prefix(&fen,s-1);
            uint16_t f1=(uint16_t)(fen_prefix(&fen,s)-start);
            x[l]=f1*(x[l]>>8)+(slot-start);
            const uint8_t *base=streams[l]; size_t ln=lens[l];
            while(x[l]<F && ln){ x[l]=(x[l]<<8)|base[--ln]; }
            size_t pos=(g-1)*LANES+(size_t)l;
            if(pos<n) res[pos]=(uint8_t)(s-1);
            if(f1<900){ int t=(s&255)+1; uint16_t ft=0;
                for(int k=0;k<NSYM;k++){ int q=(((s&255)+k)&255)+1; ft=(uint16_t)(fen_prefix(&fen,q)-fen_prefix(&fen,q-1)); if(ft>1){ t=q; break; } }
                if(ft>1){ fen_add(&fen,s,1); fen_add(&fen,t,-1); }
            }
        }
    }
    size_t cp=n<want?n:want; memcpy(dst,res,cp); free(res); return cp;
}
