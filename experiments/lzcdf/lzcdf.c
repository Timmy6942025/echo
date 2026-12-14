/* Combined LZ + adaptive byte-CDF coder.
 * Tokens: 0 = literal coded by an order-1 byte CDF; 1 = match (length, offset).
 * All statistics are derived from decoded bytes, so no model bytes are sent.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define CTX 256
#define SYM 256
#define TOTAL_MAX 4096u
#define WINDOW 65536u
#define MAXMATCH 65535u

typedef struct {
    uint32_t cnt[CTX][SYM];
    uint32_t total[CTX];
    uint32_t one, zero;
} Model;

static void model_init(Model *m) {
    memset(m, 0, sizeof(*m));
    for (int c = 0; c < CTX; c++) {
        for (int s = 0; s < SYM; s++) m->cnt[c][s] = 16;
        m->total[c] = SYM * 16;
    }
    m->one = m->zero = 1;
}
/* update the byte model on a decoded/emitted byte, context = previous byte */
static void model_byte(Model *m, int prev, int s) {
    uint32_t *c = m->cnt[prev];
    c[s]++; m->total[prev]++;
    if (m->total[prev] > TOTAL_MAX) {
        uint32_t t = 0;
        for (int i = 0; i < SYM; i++) { c[i] >>= 1; if (!c[i]) c[i] = 1; t += c[i]; }
        m->total[prev] = t;
    }
}

typedef struct { uint8_t *d; size_t n, cap; int buf, bits; } BW;
static void bw_init(BW *b) { b->d=NULL;b->n=b->cap=0;b->buf=b->bits=0; }
static void bw_put(BW *b, uint8_t v) {
    if (b->n == b->cap) { size_t nc=b->cap?b->cap*2:4096; uint8_t *nd=realloc(b->d,nc); if(!nd)abort(); b->d=nd; b->cap=nc; }
    b->d[b->n++] = v;
}
static void bw_bit(BW *b, int x) { b->buf=(b->buf<<1)|(x&1); if(++b->bits==8){ bw_put(b,(uint8_t)b->buf); b->buf=0;b->bits=0; } }
static void bw_flush(BW *b) { if(b->bits){ b->buf<<=(8-b->bits); bw_put(b,(uint8_t)b->buf); b->buf=0;b->bits=0; } }

typedef struct { const uint8_t *d; size_t n, pos; int buf, bits; } BR;
static void br_init(BR *b,const uint8_t*d,size_t n){ b->d=d;b->n=n;b->pos=0;b->buf=0;b->bits=0; }
static int br_bit(BR *b){ if(!b->bits){ uint8_t v=b->pos<b->n?b->d[b->pos++]:0; b->buf=v;b->bits=8; } b->bits--; return (b->buf>>b->bits)&1; }
static uint32_t br_bits(BR *b,int n){ uint32_t v=0; for(int i=0;i<n;i++) v=(v<<1)|(uint32_t)br_bit(b); return v; }
static void bw_bits(BW *b,uint32_t v,int n){ for(int i=n-1;i>=0;i--) bw_bit(b,(int)((v>>i)&1)); }

/* 32-bit range coder shared by bits and symbols */
typedef struct { uint32_t low, high, pending; BW *bw; } Enc;
static void enc_init(Enc *e,BW *bw){ e->low=0;e->high=0xFFFFFFFFu;e->pending=0;e->bw=bw; }
static void enc_emit(Enc *e,int bit){ bw_bit(e->bw,bit); while(e->pending-->0) bw_bit(e->bw,!bit); e->pending=0; }
static void enc_norm(Enc *e){
    for(;;){
        if(e->high<0x80000000u){ enc_emit(e,0); }
        else if(e->low>=0x80000000u){ enc_emit(e,1); e->low-=0x80000000u; e->high-=0x80000000u; }
        else if(e->low>=0x40000000u && e->high<0xC0000000u){ e->pending++; e->low-=0x40000000u; e->high-=0x40000000u; }
        else break;
        e->low<<=1; e->high=(e->high<<1)|1;
    }
}
static void enc_bit(Enc *e,Model *m,int bit){
    uint32_t t=m->one+m->zero; uint32_t split=(uint32_t)(e->low+((uint64_t)(e->high-e->low+1)*m->one/t));
    if(bit) e->low=split; else e->high=split-1;
    if(bit) m->one++; else m->zero++;
    if(t>65536u){ m->one>>=1; m->zero>>=1; if(!m->one)m->one=1; if(!m->zero)m->zero=1; }
    enc_norm(e);
}
static void enc_sym(Enc *e,Model *m,int ctx,int s){
    uint32_t total=m->total[ctx]; uint32_t start=0;
    for(int i=0;i<s;i++) start+=m->cnt[ctx][i];
    uint32_t f=m->cnt[ctx][s]; uint64_t r=(uint64_t)(e->high-e->low)+1;
    uint32_t a=(uint32_t)(e->low+((r*start)/total));
    uint32_t b=(uint32_t)(e->low+((r*(start+f))/total));
    e->high=b-1; e->low=a; enc_norm(e); model_byte(m,ctx,s);
}
static void enc_finish(Enc *e){ e->pending++; if(e->low<0x40000000u) enc_emit(e,0); else enc_emit(e,1); }

typedef struct { uint32_t low,high,code,pending; BR *br; } Dec;
static void dec_init(Dec *d,BR *br){ d->low=0;d->high=0xFFFFFFFFu;d->pending=0;d->br=br; d->code=0; for(int i=0;i<32;i++) d->code=(d->code<<1)|(uint32_t)br_bit(br); }
static void dec_norm(Dec *d){
    for(;;){
        if(d->high<0x80000000u){}
        else if(d->low>=0x80000000u){ d->code-=0x80000000u; d->low-=0x80000000u; d->high-=0x80000000u; }
        else if(d->low>=0x40000000u && d->high<0xC0000000u){ d->code-=0x40000000u; d->low-=0x40000000u; d->high-=0x40000000u; }
        else break;
        d->low<<=1; d->high=(d->high<<1)|1; d->code=(d->code<<1)|(uint32_t)br_bit(d->br);
    }
}
static int dec_bit(Dec *d,Model *m){
    uint32_t t=m->one+m->zero; uint64_t r=(uint64_t)(d->high-d->low)+1;
    uint32_t split=(uint32_t)(d->low+((r*m->one)/t));
    int bit; if(d->code<split){ d->high=split-1; bit=0; m->zero++; } else { d->low=split; bit=1; m->one++; }
    if(t>65536u){ m->one>>=1; m->zero>>=1; if(!m->one)m->one=1; if(!m->zero)m->zero=1; }
    dec_norm(d); return bit;
}
static int dec_sym(Dec *d,Model *m,int ctx){
    uint32_t total=m->total[ctx]; uint64_t r=(uint64_t)(d->high-d->low)+1;
    uint32_t cum=(uint32_t)(((uint64_t)(d->code-d->low)*total)/r);
    if(cum>=total) cum=total-1;
    uint32_t start=0; int s=0;
    for(s=0;s<SYM;s++){ uint32_t f=m->cnt[ctx][s]; if(cum<start+f) break; start+=f; }
    if(s>=SYM) s=SYM-1;
    uint32_t f=m->cnt[ctx][s];
    uint32_t a=(uint32_t)(d->low+((r*start)/total));
    uint32_t b=(uint32_t)(d->low+((r*(start+f))/total));
    d->low=a; d->high=b-1; dec_norm(d); model_byte(m,ctx,s); return s;
}

/* one hash candidate; deterministic */
static uint32_t h4(uint32_t v){ v*=2654435761u; return v>>17; }
static size_t find_match(const uint8_t *s,size_t n,size_t pos,uint32_t *tab,size_t *ml){
    *ml=0; if(pos+4>n) return 0;
    uint32_t v; memcpy(&v,s+pos,4); uint32_t slot=h4(v)&0xFFFFu;
    uint32_t p=tab[slot]; tab[slot]=(uint32_t)pos+1;
    if(!p) return 0; size_t q=p-1; if(q>=pos||pos-q>WINDOW) return 0;
    size_t max=n-pos; if(max>MAXMATCH)max=MAXMATCH; if(max>pos)max=pos;
    size_t l=0; while(l<max && s[pos+l]==s[q+l]) l++;
    *ml=l; return q;
}

size_t lzcdf_encode(const uint8_t *src,size_t n,uint8_t *dst,size_t cap){
    if(!n||cap<16) return 0;
    BW bw; bw_init(&bw); Model m, raw; model_init(&m); model_init(&raw); Enc e; enc_init(&e,&bw);
    raw.one=raw.zero=1;
    uint32_t tab[65536]={0};
    size_t i=0; int prev=0;
    while(i<n){
        size_t ml=0; size_t q=find_match(src,n,i,tab,&ml);
        if(ml>=8){ enc_bit(&e,&m,1);
            for(int b=15;b>=0;b--) enc_bit(&e,&raw,(int)((ml>>b)&1));
            for(int b=15;b>=0;b--) enc_bit(&e,&raw,(int)(((i-q)>>b)&1));
            for(size_t k=0;k<ml;k++){ model_byte(&m,prev,src[i+k]); prev=src[i+k]; }
            i+=ml; continue; }
        if(i<5) fprintf(stderr,"ENC lit i=%zu s=%d\n",i,src[i]); enc_bit(&e,&m,0); enc_sym(&e,&m,prev,src[i]); prev=src[i]; i++;
    }
    enc_finish(&e); bw_flush(&bw);
    fprintf(stderr,"bw=%zu cap=%zu\n",bw.n,cap);
    if(bw.n+8>cap) return 0;
    memcpy(dst,"LZC1",4); uint32_t u=(uint32_t)n; memcpy(dst+4,&u,4);
    memcpy(dst+8,bw.d,bw.n); free(bw.d); return bw.n+8;
}
size_t lzcdf_decode(const uint8_t *src,size_t sl,uint8_t *dst,size_t want){
    if(sl<8||memcmp(src,"LZC1",4)) return 0;
    uint32_t n; memcpy(&n,src+4,4); if(n>want) return 0;
    BR br; br_init(&br,src+8,sl-8); Model m, raw; model_init(&m); model_init(&raw); raw.one=raw.zero=1; Dec d; dec_init(&d,&br);
    uint8_t *out=malloc(n?n:1); if(!out)abort(); size_t i=0; int prev=0;
    while(i<n){
        if(dec_bit(&d,&m)){
            uint32_t ml=0,off=0;
            for(int b=15;b>=0;b--) ml=(ml<<1)|(uint32_t)dec_bit(&d,&raw);
            for(int b=15;b>=0;b--) off=(off<<1)|(uint32_t)dec_bit(&d,&raw);
            if(!ml||ml>n-i||off==0||off>i){ fprintf(stderr,"BAD i=%zu ml=%u off=%u\n",i,ml,off); free(out); return 0; }
            for(size_t k=0;k<ml;k++){ uint8_t b=out[i-off+k]; out[i+k]=b; model_byte(&m,prev,b); prev=b; }
            i+=ml; continue;
        }
        int s=dec_sym(&d,&m,prev); if(i<5) fprintf(stderr,"lit i=%zu s=%d\n",i,s); out[i++]=(uint8_t)s; prev=s;
    }
    memcpy(dst,out,n); free(out); return n;
}
