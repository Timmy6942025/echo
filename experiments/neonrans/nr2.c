/* 4-lane rANS with power-of-two frequencies and correct variable-bit renorm.
 * Frequency table is derived from the already-decoded previous block. */
#include <arm_neon.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#define F 1024u
#define LANES 4
#define BS 16384u

typedef struct { uint16_t start[256],freq[256],shift[256],table[F]; } Table;
static void build_table(Table *t,const uint8_t *prev,size_t np){
    uint32_t c[256]; for(int i=0;i<256;i++)c[i]=1;
    for(size_t i=0;i<np;i++)c[prev[i]]++;
    int order[256]; for(int i=0;i<256;i++)order[i]=i;
    for(int i=1;i<256;i++){int v=order[i],j=i-1;while(j>=0&&c[order[j]]<c[v]){order[j+1]=order[j];j--;}order[j+1]=v;}
    uint32_t cum=0;
    for(int k=0;k<256;k++){
        int s=order[k];
        uint16_t f=(uint16_t)(k<32?8:(k<192?4:2));
        int sh=0; for(uint16_t z=f;z>1;z>>=1) sh++;
        t->start[s]=(uint16_t)cum;t->freq[s]=f;t->shift[s]=(uint16_t)sh;
        for(uint32_t j=0;j<f;j++) t->table[cum+j]=(uint16_t)s;
        cum+=f;
    }
}
typedef struct { uint8_t *d;size_t n,cap;uint32_t buf;int bits; uint64_t total; } BW;
static void putb(BW*b,int v){if(b->n==b->cap){size_t nc=b->cap?b->cap*2:4096;uint8_t*nd=realloc(b->d,nc);if(!nd)abort();b->d=nd;b->cap=nc;}b->d[b->n++]=(uint8_t)v;}
static void putbits(BW*b,uint32_t v,int n){b->buf=(b->buf<<n)|v;b->bits+=n;b->total+=n;while(b->bits>=8){b->bits-=8;putb(b,(uint8_t)(b->buf>>b->bits));}}
static void flushb(BW*b){if(b->bits){b->buf<<=(8-b->bits);putb(b,(uint8_t)b->buf);b->buf=0;b->bits=0;}}
size_t nrans2_encode(const uint8_t*src,size_t n,uint8_t*dst,size_t cap){
    if(!n||cap<32)return 0;
    BW out[LANES];memset(out,0,sizeof out);
    uint32_t x[LANES]={F,F,F,F};
    uint8_t zeros[256]={0};Table tab;
    for(size_t off=0;off<n;off+=BS){
        size_t m=n-off;if(m>BS)m=BS;
        build_table(&tab,off?src+off-BS:zeros,off>BS?BS:off);
        for(size_t i=0;i<m;i++){
            int l=(int)(i%LANES);int s=src[off+i];
            uint32_t f=tab.freq[s],b=tab.start[s];
            uint64_t v=(((uint64_t)x[l]/f)<<10)+b+(x[l]%f);
            int sh=10-tab.shift[s];
            putbits(&out[l],(uint32_t)(v&((1u<<sh)-1)),sh);
            x[l]=(uint32_t)(v>>sh);

        }
    }
    for(int l=0;l<LANES;l++)flushb(&out[l]);
    size_t hdr=12+8*LANES;
    if(hdr+8+n>cap)return 0;
    memcpy(dst,"NR02",4);uint32_t u[2]={(uint32_t)n,(uint32_t)((n+BS-1)/BS)};memcpy(dst+4,u,8);
    size_t p=hdr;
    for(int l=0;l<LANES;l++){u[0]=(uint32_t)out[l].n;memcpy(dst+p,u,4);p+=4;}
    for(int l=0;l<LANES;l++){u[0]=(uint32_t)out[l].total;memcpy(dst+p,u,4);p+=4;}
    fprintf(stderr,"enc nbits %u %u %u %u nbytes %zu %zu %zu %zu\n",(unsigned)out[0].total,(unsigned)out[1].total,(unsigned)out[2].total,(unsigned)out[3].total,out[0].n,out[1].n,out[2].n,out[3].n);
    for(int l=0;l<LANES;l++){memcpy(dst+p,out[l].d,out[l].n);p+=out[l].n;}

    for(int l=0;l<LANES;l++){dst[p++]=(uint8_t)x[l];dst[p++]=(uint8_t)(x[l]>>8);}

    for(int l=0;l<LANES;l++)free(out[l].d);
    return p;
}
/* reverse bit reader over a lane buffer of `len` bytes */
typedef struct { const uint8_t *d; uint32_t pos; } BR;
static uint32_t getbits(BR*r,int n){uint32_t v=0;for(int i=0;i<n;i++){uint32_t q=--r->pos;v=(v<<1)|((r->d[q>>3]>>(7-(q&7)))&1);}return v;}
size_t nrans2_decode(const uint8_t*src,size_t sl,uint8_t*dst,size_t want){
    if(sl<44||memcmp(src,"NR02",4))return 0;
    uint32_t n;memcpy(&n,src+4,4);if(n>want)return 0;
    size_t lens[LANES];uint32_t nbits[LANES];size_t p=12+8*LANES;
    for(int l=0;l<LANES;l++){uint32_t v;memcpy(&v,src+p,4);p+=4;lens[l]=v;}
    for(int l=0;l<LANES;l++){memcpy(&nbits[l],src+p,4);p+=4;}
    size_t off=12+8*LANES;const uint8_t*stream[LANES];
    for(int l=0;l<LANES;l++){stream[l]=src+off;off+=lens[l];}
    const uint8_t*st=src+sl-8;

    uint32_t x[LANES];for(int l=0;l<LANES;l++){
        x[l]=(uint32_t)st[2*l]|((uint32_t)st[2*l+1]<<8);

    }
    BR br[LANES];for(int l=0;l<LANES;l++){br[l].d=stream[l];br[l].pos=nbits[l];}

    uint8_t*out=malloc(n?n:1);if(!out)abort();
    uint8_t zeros[256]={0};Table tab;
    for(size_t o=0;o<n;o+=BS){
        size_t m=n-o;if(m>BS)m=BS;
        build_table(&tab,o?out+o-BS:zeros,o>BS?BS:o);
        for(size_t i=m;i>0;i--){
            int l=(int)((i-1)%LANES);
            int s=tab.table[x[l]&(F-1)];
            int sh=10-tab.shift[s];uint32_t low=getbits(&br[l],sh);
            uint32_t xp=(x[l]<<sh)|low;
            uint32_t f=tab.freq[s],b=tab.start[s];
            x[l]=f*(xp>>10)+(xp&(f-1));
            out[o+i-1]=(uint8_t)s;
        }
    }
    memcpy(dst,out,n);free(out);return n;
}
