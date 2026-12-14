/* Block-static byte coder with a 16-bit (M=16384) frequency alphabet.
 * The frequency table for each block is derived deterministically from the
 * raw bytes of the preceding block, so both endpoints know it without any
 * model bytes on the wire. The first block uses a fixed uniform table.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define M 16384u
#define BS 16384u

typedef struct { uint32_t start[256], freq[256]; uint16_t sym[M]; } Table;

static void build_table(Table *t, const uint8_t *prev, size_t nprev) {
    uint64_t h[256];
    for (int i = 0; i < 256; i++) h[i] = 16;         /* smoothing */
    for (size_t i = 0; i < nprev; i++) h[prev[i]]++;
    uint64_t sum = 0;
    for (int i = 0; i < 256; i++) sum += h[i];
    uint32_t f[256]; uint64_t rem[256];
    uint32_t used = 0;
    for (int i = 0; i < 256; i++) {
        uint64_t v = h[i] * M / sum;
        f[i] = (uint32_t)v; rem[i] = h[i] * M % sum;
        if (f[i] < 1) f[i] = 1;
        used += f[i];
    }
    while (used > M) {
        int best = -1; uint64_t br = 0;
        for (int i = 0; i < 256; i++) if (f[i] > 1 && rem[i] > br) { br = rem[i]; best = i; }
        if (best < 0) { for (int i = 0; i < 256 && used > M; i++) if (f[i] > 1) { f[i]--; used--; } break; }
        f[best]--; rem[best] = 0; used--;
    }
    int best = 0;
    for (int k = used; k < M; k++) {
        best = 0; uint64_t br = 0;
        for (int i = 0; i < 256; i++) if (rem[i] > br) { br = rem[i]; best = i; }
        f[best]++; rem[best] = 0;
    }
    uint32_t c = 0;
    for (int i = 0; i < 256; i++) { t->start[i] = c; t->freq[i] = f[i]; c += f[i]; }
    for (int i = 0; i < 256; i++)
        for (uint32_t k = 0; k < f[i]; k++) t->sym[t->start[i] + k] = (uint16_t)i;
}

typedef struct { uint8_t *d; size_t n, cap; int buf, bits; uint32_t low, high, pending; } BW;
static void bw_init(BW *b){ b->d=NULL; b->n=b->cap=0; b->buf=b->bits=0; b->low=0; b->high=0xFFFFFFFFu; b->pending=0; }
static void bw_put(BW *b, uint8_t v){
    if(b->n==b->cap){ size_t nc=b->cap?b->cap*2:4096; uint8_t*nd=realloc(b->d,nc); if(!nd)abort(); b->d=nd; b->cap=nc; }
    b->d[b->n++]=v;
}
static void bw_bit(BW *b,int x){ b->buf=(b->buf<<1)|(x&1); if(++b->bits==8){ bw_put(b,(uint8_t)b->buf); b->buf=0;b->bits=0; } }
static void bw_flush(BW *b){ if(b->bits){ b->buf<<=(8-b->bits); bw_put(b,(uint8_t)b->buf); b->buf=0;b->bits=0; } }

static void enc_block(BW *bw, const uint8_t *src, size_t n, const Table *t){
    uint32_t low=bw->low, high=bw->high, pending=bw->pending;
    for(size_t i=0;i<n;i++){
        uint8_t s=src[i]; uint32_t a=t->start[s], f=t->freq[s];
        uint64_t range=(uint64_t)(high-low)+1;
        uint32_t split0=(uint32_t)(low+((range*a)/M));
        uint32_t split1=(uint32_t)(low+((range*(a+f))/M));
        high=split1-1; low=split0;
        for(;;){
            if(high<0x80000000u){ bw_bit(bw,0); while(pending-->0) bw_bit(bw,1); pending=0; }
            else if(low>=0x80000000u){ bw_bit(bw,1); low-=0x80000000u; high-=0x80000000u; while(pending-->0) bw_bit(bw,0); pending=0; }
            else if(low>=0x40000000u && high<0xC0000000u){ pending++; low-=0x40000000u; high-=0x40000000u; }
            else break;
            low<<=1; high=(high<<1)|1;
        }
    }
    bw->low=low; bw->high=high; bw->pending=pending;
}
static void enc_finish(BW *bw){
    uint32_t low=bw->low; int pending=bw->pending+1;
    if(low<0x40000000u){ bw_bit(bw,0); while(pending-->0) bw_bit(bw,1); }
    else { bw_bit(bw,1); while(pending-->0) bw_bit(bw,0); }
    bw->low=0; bw->high=0xFFFFFFFFu; bw->pending=0;
}

typedef struct { const uint8_t *d; size_t n,pos; int buf,bits; uint32_t low,high,code; int init; } BR;
static void br_init(BR *b,const uint8_t*d,size_t n){ b->d=d;b->n=n;b->pos=0;b->buf=0;b->bits=0; b->low=0;b->high=0xFFFFFFFFu;b->code=0;b->init=0; }
static int br_bit(BR *b){ if(!b->bits){ uint8_t v=b->pos<b->n?b->d[b->pos++]:0; b->buf=v;b->bits=8;} b->bits--; return (b->buf>>b->bits)&1; }
static void dec_block(BR *br, uint8_t *dst, size_t n, const Table *t){
    uint32_t low=br->low, high=br->high, code=br->code;
    if(!br->init){ for(int i=0;i<32;i++) code=(code<<1)|(uint32_t)br_bit(br); br->init=1; }
    for(size_t i=0;i<n;i++){
        uint64_t range=(uint64_t)(high-low)+1;
        uint32_t cum=(uint32_t)(((uint64_t)(code-low)*M)/range);
        if(cum>=M) cum=M-1;
        uint8_t s=(uint8_t)t->sym[cum];
        uint32_t a=t->start[s], f=t->freq[s];
        uint32_t split0=(uint32_t)(low+((range*a)/M));
        uint32_t split1=(uint32_t)(low+((range*(a+f))/M));
        high=split1-1; low=split0;
        for(;;){
            if(high<0x80000000u){}
            else if(low>=0x80000000u){ code-=0x80000000u; low-=0x80000000u; high-=0x80000000u; }
            else if(low>=0x40000000u && high<0xC0000000u){ code-=0x40000000u; low-=0x40000000u; high-=0x40000000u; }
            else break;
            low<<=1; high=(high<<1)|1; code=(code<<1)|(uint32_t)br_bit(br);
        }
        dst[i]=s;
    }
    br->low=low; br->high=high; br->code=code;
}

size_t ts16_encode(const uint8_t *src, size_t n, uint8_t *dst, size_t cap){
    if(n==0||cap<16) return 0;
    BW bw; bw_init(&bw);
    Table tab; uint8_t zeros[256]={0}; build_table(&tab,zeros,0);
    for(size_t off=0; off<n; off+=BS){
        size_t m=n-off; if(m>BS) m=BS;
        build_table(&tab, off?src+off-BS:zeros, off>BS?BS:off);
        enc_block(&bw, src+off, m, &tab);
    }
    enc_finish(&bw);
    bw_flush(&bw);
    if(bw.n+16>cap) return 0;
    memcpy(dst,"TS16",4); uint32_t u=(uint32_t)n; memcpy(dst+4,&u,4);
    memcpy(dst+8,bw.d,bw.n); free(bw.d); return bw.n+8;
}
size_t ts16_decode(const uint8_t *src, size_t srclen, uint8_t *dst, size_t want){
    if(srclen<8||memcmp(src,"TS16",4)) return 0;
    uint32_t n; memcpy(&n,src+4,4); if(n>want) return 0;
    BR br; br_init(&br,src+8,srclen-8);
    Table tab; uint8_t zeros[256]={0};
    uint8_t *out=malloc(n?n:1); if(!out)abort();
    for(size_t off=0; off<n; off+=BS){
        size_t m=n-off; if(m>BS)m=BS;
        const uint8_t *prev = off? out+off-BS : zeros;
        build_table(&tab,prev,off>BS?BS:off);
        dec_block(&br,out+off,m,&tab);
    }
    memcpy(dst,out,n); free(out); return n;
}
