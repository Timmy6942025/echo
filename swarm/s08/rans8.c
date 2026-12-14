/* rans8.c - block-adaptive power-of-two-frequency rANS coder.
 *
 * Swarm agent 08.  All work is confined to /home/timmy/echo/swarm/s08/.
 *
 * Coder
 * -----
 *  * Four independent rANS lanes, each covering one contiguous quarter of a
 *    block, so an order-1/order-2 context is the true previous byte(s).
 *  * Symbol frequencies are powers of two summing to 2^T.  The rANS step is
 *    shifts and masks only; there is no carry chain, so lanes are independent.
 *  * Encoder walks each lane BACKWARD (rANS is LIFO), decoder walks forward.
 *    That is what makes an order-N "previous byte" context reversible: the
 *    decoder has already decoded the previous byte when it needs the context.
 *  * Encoder renormalisation threshold is frequency-dependent:
 *      x_max = ((L >> T) << 8) * freq
 *    which guarantees the post-step state is always in [L, L<<8).  Decoder
 *    renormalises to the fixed bound L.  (This is the scheme in ryg's
 *    public-domain rans_byte.h, widened to a 64-bit state.)
 *  * Model is block-adaptive: a two-pass count over each block builds the
 *    power-of-two frequency tables; the tables are serialised in-stream.
 *    Orders 0, 1 and 2 are supported (order 2 is required to beat zstd -1 on
 *    telemetry: its order-1 entropy alone is 37,239 B > 32,447 B).
 *
 * Build: gcc -O3 -march=native -std=c11 -o rans8 rans8.c
 */

#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>

static double now(void){
    struct timespec t; clock_gettime(CLOCK_MONOTONIC_RAW,&t);
    return (double)t.tv_sec + (double)t.tv_nsec*1e-9;
}
static volatile uint64_t sink;

#define NCTXMAX 65536
#define RANS_L  (1ULL<<47)          /* lower bound of normalisation interval */
#define BLOCKSZ 65536

/* ------------------------------------------------------------------ */
typedef struct { uint8_t *d; size_t len, cap; } Buf;
static void put8(Buf *b,uint8_t v){
    if(b->len+1>b->cap){
        size_t nc=b->cap?b->cap*2:4096;
        uint8_t *p=realloc(b->d,nc); if(!p) abort(); b->d=p; b->cap=nc;
    }
    b->d[b->len++]=v;
}
static void put16(Buf *b,uint16_t v){ put8(b,(uint8_t)v); put8(b,(uint8_t)(v>>8)); }
static void put32(Buf *b,uint32_t v){ put16(b,(uint16_t)v); put16(b,(uint16_t)(v>>16)); }

typedef struct { const uint8_t *d; size_t len, pos; } Reader;
static uint8_t get8(Reader *r){
    if(r->pos>=r->len){ fprintf(stderr,"EOF in stream\n"); exit(2); }
    return r->d[r->pos++];
}
static uint16_t get16(Reader *r){ uint16_t a=get8(r),b=get8(r); return a|(b<<8); }
static uint32_t get32(Reader *r){ uint32_t a=get16(r),b=get16(r); return a|(b<<16); }

/* ------------------------------------------------------------------ */
typedef struct {
    uint16_t id;
    uint8_t  logf[256];      /* log2(freq); 255 = absent */
    uint16_t cum[256];
    uint8_t  *tab;           /* 1<<T bytes: slot -> symbol */
} MCtx;

typedef struct {
    int order, T, nctx;
    MCtx *c;
    int *idxmap;             /* [NCTXMAX] -> index into c[], or -1 */
} Model;

static uint8_t seen[NCTXMAX];

static void seg_bounds(size_t len,int l,size_t *a,size_t *b){
    *a=(l*len)/4; *b=((l+1)*len)/4;
}
static inline uint16_t mkctx(int order,int p1,int p2){
    if(order==0) return 0;
    if(order==1) return (uint16_t)p1;
    return (uint16_t)(p1 | (p2<<8));
}

/* ------------------------------------------------------------------ */
/* Integer counts -> power-of-two frequencies summing to exactly 2^T.  */
static void freq_from_counts(const uint32_t *cnt,int T,uint8_t *logf,uint16_t *cum){
    const int target=1<<T;
    int K=0;
    for(int s=0;s<256;s++){
        if(cnt[s]){ logf[s]=0; K++; } else logf[s]=255;
    }
    int sum=K;
    while(sum<target){
        int best=-1; double bestr=-1.0;
        for(int s=0;s<256;s++){
            if(!cnt[s]) continue;
            int f=1<<logf[s];
            if(f>target-sum) continue;
            double r=(double)cnt[s]/(double)f;
            if(r>bestr){ bestr=r; best=s; }
        }
        if(best<0) break;                          /* unreachable for T>=8 */
        sum += 1<<logf[best];
        logf[best]++;
    }
    uint32_t c=0;
    for(int s=0;s<256;s++){
        if(cnt[s]){ cum[s]=(uint16_t)c; c += (uint32_t)1u<<logf[s]; }
        else cum[s]=0;
    }
}

/* Two-pass block model.  ctxarr[i] is filled in pass 1 and reused by the
 * encoder so count and encode see identical contexts. */
static void model_build(const uint8_t *data,size_t len,int order,int T,
                        uint16_t *ctxarr,Model *M){
    memset(seen,0,sizeof(seen));
    uint16_t *ids=malloc(NCTXMAX*sizeof(uint16_t)); if(!ids) abort();
    int nctx=0;
    for(int l=0;l<4;l++){
        size_t a,b; seg_bounds(len,l,&a,&b);
        int p1=0,p2=0;
        for(size_t i=a;i<b;i++){
            uint16_t cx=mkctx(order,p1,p2);
            ctxarr[i]=cx;
            if(!seen[cx]){ seen[cx]=1; ids[nctx++]=cx; }
            p2=p1; p1=data[i];
        }
    }
    /* counting sort on the 16-bit ids */
    {
        uint16_t *o=malloc(NCTXMAX*sizeof(uint16_t)); if(!o) abort();
        int c[256]={0}, off[256];
        for(int i=0;i<nctx;i++) c[ids[i]>>8]++;
        { int s=0; for(int i=0;i<256;i++){off[i]=s;s+=c[i];} }
        for(int i=0;i<nctx;i++) o[off[ids[i]>>8]++]=ids[i];
        memset(c,0,sizeof(c));
        for(int i=0;i<nctx;i++) c[o[i]&255]++;
        { int s=0; for(int i=0;i<256;i++){off[i]=s;s+=c[i];} }
        for(int i=0;i<nctx;i++) ids[off[o[i]&255]++]=o[i];
        free(o);
    }
    M->order=order; M->T=T; M->nctx=nctx;
    M->c=calloc((size_t)(nctx?nctx:1),sizeof(MCtx)); if(!M->c) abort();
    M->idxmap=malloc(NCTXMAX*sizeof(int)); if(!M->idxmap) abort();
    memset(M->idxmap,0xff,NCTXMAX*sizeof(int));
    for(int i=0;i<nctx;i++){ M->c[i].id=ids[i]; M->idxmap[ids[i]]=i; }
    free(ids);

    uint32_t *cnt=calloc((size_t)nctx*256,sizeof(uint32_t)); if(!cnt) abort();
    for(size_t i=0;i<len;i++) cnt[(size_t)M->idxmap[ctxarr[i]]*256+data[i]]++;
    for(int i=0;i<nctx;i++){
        MCtx *c=&M->c[i];
        freq_from_counts(cnt+(size_t)i*256,T,c->logf,c->cum);
        c->tab=malloc((size_t)1<<T); if(!c->tab) abort();
        for(int s=0;s<256;s++){
            if(c->logf[s]==255) continue;
            int f=1<<c->logf[s];
            for(int k=c->cum[s];k<c->cum[s]+f;k++) c->tab[k]=(uint8_t)s;
        }
    }
    free(cnt);
}
static void model_free(Model *M){
    if(!M->c) return;
    for(int i=0;i<M->nctx;i++) free(M->c[i].tab);
    free(M->c); free(M->idxmap); M->c=NULL; M->idxmap=NULL;
}
static void model_ser(const Model *M,Buf *b){
    put16(b,(uint16_t)M->nctx);
    for(int i=0;i<M->nctx;i++){
        const MCtx *c=&M->c[i];
        put16(b,c->id);
        int n=0; for(int s=0;s<256;s++) if(c->logf[s]!=255) n++;
        put8(b,(uint8_t)n);
        for(int s=0;s<256;s++) if(c->logf[s]!=255){ put8(b,(uint8_t)s); put8(b,c->logf[s]); }
    }
}
static void model_parse(Reader *r,int order,int T,Model *M){
    M->order=order; M->T=T; M->nctx=get16(r);
    M->c=calloc((size_t)(M->nctx?M->nctx:1),sizeof(MCtx)); if(!M->c) abort();
    M->idxmap=malloc(NCTXMAX*sizeof(int)); if(!M->idxmap) abort();
    memset(M->idxmap,0xff,NCTXMAX*sizeof(int));
    for(int i=0;i<M->nctx;i++){
        MCtx *c=&M->c[i];
        c->id=get16(r);
        int n=get8(r);
        for(int k=0;k<256;k++){ c->logf[k]=255; c->cum[k]=0; }
        for(int k=0;k<n;k++){
            uint8_t s=get8(r), lf=get8(r);
            c->logf[s]=lf;
        }
        uint32_t acc=0;
        for(int s=0;s<256;s++) if(c->logf[s]!=255){ c->cum[s]=(uint16_t)acc; acc+=1u<<c->logf[s]; }
        c->tab=malloc((size_t)1<<T); if(!c->tab) abort();
        for(int s=0;s<256;s++){
            if(c->logf[s]==255) continue;
            int f=1<<c->logf[s];
            for(int k=c->cum[s];k<c->cum[s]+f;k++) c->tab[k]=(uint8_t)s;
        }
        M->idxmap[c->id]=i;
    }
}

/* ------------------------------------------------------------------ */
/* Encode one lane BACKWARD.  Output stream layout:
 *   [8-byte final state, little endian] [renorm bytes, reverse emit order]
 * Decoder therefore reads forward.                                     */
static void lane_encode(const uint8_t *data,size_t n,const uint16_t *ctxarr,
                        const Model *M,Buf *out){
    Buf tmp={0};                       /* renorm bytes in emit order */
    uint64_t x=RANS_L;
    const int T=M->T;
    const uint64_t scale=((RANS_L>>T)<<8);
    for(size_t ii=n;ii>0;ii--){
        size_t i=ii-1;
        const MCtx *c=&M->c[M->idxmap[ctxarr[i]]];
        uint8_t s=data[i];
        int lf=c->logf[s];
        uint64_t xmax=scale<<lf;       /* ((L>>T)<<8) * freq */
        while(x>=xmax){ put8(&tmp,(uint8_t)x); x>>=8; }
        x = ((x>>lf)<<T) + (x & ((1ULL<<lf)-1)) + c->cum[s];
    }
    for(int k=0;k<8;k++) put8(out,(uint8_t)(x>>(8*k)));   /* final state LE */
    for(size_t i=tmp.len;i>0;i--) put8(out,tmp.d[i-1]);  /* renorm reversed */
    free(tmp.d);
}

static void lane_decode(const uint8_t *R,size_t rlen,size_t n,
                        const Model *M,uint8_t *out,int order){
    uint64_t x=0;
    for(int k=0;k<8;k++) x |= (uint64_t)R[k]<<(8*k);
    size_t rp=8;
    const int T=M->T;
    int p1=0,p2=0;
    for(size_t i=0;i<n;i++){
        uint32_t slot=(uint32_t)(x&((1u<<T)-1));
        uint16_t cid=mkctx(order,p1,p2);
        int mi=M->idxmap[cid];
        if(mi<0){ mi=M->idxmap[0]; if(mi<0) mi=0; }   /* defensive */
        const MCtx *c=&M->c[mi];
        uint16_t s=c->tab[slot];
        x = ((uint64_t)1<<c->logf[s])*(x>>T) + (slot-c->cum[s]);
        while(x<RANS_L){ if(rp>=rlen){fprintf(stderr,"rANS decode EOF\n");exit(2);} x=(x<<8)|R[rp++]; }
        out[i]=(uint8_t)s;
        p2=p1; p1=s;
    }
}

/* ------------------------------------------------------------------ */
static int g_order=1, g_T=10;

/* Problem: lane lengths are written before data in the loop above but data
 * already occupies those bytes.  Use a two-phase writer instead. */
static void encode_stream2(const uint8_t *src,size_t len,Buf *out,double *tcore){
    const char *magic="RANS8\0";
    for(int i=0;i<6;i++) put8(out,(uint8_t)magic[i]);
    put8(out,(uint8_t)g_order); put8(out,(uint8_t)g_T);
    put32(out,BLOCKSZ);
    size_t lenpos=out->len;
    for(int i=0;i<8;i++) put8(out,0);
    size_t nb=(len+BLOCKSZ-1)/BLOCKSZ; if(!nb) nb=1;
    put32(out,(uint32_t)nb);

    uint16_t *ctxarr=malloc((len?len:1)*sizeof(uint16_t)); if(!ctxarr) abort();
    double core=0.0;
    for(size_t blk=0;blk<nb;blk++){
        size_t a=blk*BLOCKSZ, b=a+BLOCKSZ; if(b>len) b=len;
        size_t blen=b-a;
        Model M; model_build(src+a,blen,g_order,g_T,ctxarr,&M);
        model_ser(&M,out);
        Buf lanes={0};
        uint32_t lengths[4];
        for(int l=0;l<4;l++){
            size_t la,lb; seg_bounds(blen,l,&la,&lb);
            size_t before=lanes.len;
            double t0=now();
            lane_encode(src+a+la,lb-la,ctxarr+la,&M,&lanes);
            core+=now()-t0;
            lengths[l]=(uint32_t)(lanes.len-before);
        }
        for(int l=0;l<4;l++) put32(out,lengths[l]);
        for(size_t i=0;i<lanes.len;i++) put8(out,lanes.d[i]);
        free(lanes.d);
        model_free(&M);
    }
    free(ctxarr);
    uint64_t L=len;
    for(int i=0;i<8;i++) out->d[lenpos+i]=(uint8_t)(L>>(8*i));
    if(tcore) *tcore=core;
}

static void decode_stream(const uint8_t *d,size_t dlen,Buf *out){
    Reader r={d,dlen,0};
    for(int i=0;i<6;i++){ uint8_t c=get8(&r); if(c!="RANS8\0"[i]){fprintf(stderr,"bad magic\n");exit(2);} }
    int order=get8(&r), T=get8(&r);
    uint32_t bs=get32(&r);
    uint64_t orig=0; for(int i=0;i<8;i++) orig|=(uint64_t)get8(&r)<<(8*i);
    uint32_t nb=get32(&r);
    (void)bs;
    uint8_t *block=malloc(bs?bs:1); if(!block) abort();
    for(uint32_t blk=0;blk<nb;blk++){
        Model M; model_parse(&r,order,T,&M);
        uint32_t sl[4]; for(int l=0;l<4;l++) sl[l]=get32(&r);
        size_t blen=(blk+1<nb)?bs:(size_t)orig-blk*bs;
        for(int l=0;l<4;l++){
            size_t a=(l*blen)/4, b=((l+1)*blen)/4;
            lane_decode(r.d+r.pos,sl[l],b-a,&M,block+a,order);
            r.pos+=sl[l];
        }
        for(size_t i=0;i<blen;i++) put8(out,block[i]);
        model_free(&M);
    }
    free(block);
}

/* ------------------------------------------------------------------ */
static uint8_t *load(const char *p,size_t *n){
    FILE *f=fopen(p,"rb"); if(!f){perror(p);exit(1);}
    fseek(f,0,SEEK_END); long z=ftell(f); fseek(f,0,SEEK_SET);
    uint8_t *d=malloc((size_t)z?z:1); if(!d) abort();
    if(fread(d,1,(size_t)z,f)!=(size_t)z) exit(1);
    fclose(f); *n=(size_t)z; return d;
}

int main(int argc,char **argv){
    if(argc<4){ fprintf(stderr,"usage: %s e|d|bench in out [order] [T]\n",argv[0]); return 1; }
    const char *mode=argv[1], *inp=argv[2], *outp=argv[3];
    int order=argc>4?atoi(argv[4]):g_order;
    int T=argc>5?atoi(argv[5]):0;
    if(order<0||order>2){ fprintf(stderr,"order must be 0..2\n"); return 1; }
    g_order=order;
    g_T=T?T:(order==0?12:(order==1?10:8));
    if(g_T<8||g_T>12){ fprintf(stderr,"T must be 8..12\n"); return 1; }

    size_t n=0; uint8_t *src=load(inp,&n);
    if(!strcmp(mode,"e")){
        Buf enc={0}; encode_stream2(src,n,&enc,NULL);
        FILE *f=fopen(outp,"wb"); if(!f){perror(outp);return 1;}
        fwrite(enc.d,1,enc.len,f); fclose(f);
        printf("encoded %zu -> %zu bytes (order %d, T %d)\n",n,enc.len,order,g_T);
        free(enc.d);
    } else if(!strcmp(mode,"d")){
        size_t cn=0; uint8_t *cd=load(inp,&cn);
        Buf dec={0}; decode_stream(cd,cn,&dec);
        FILE *f=fopen(outp,"wb"); if(!f){perror(outp);return 1;}
        fwrite(dec.d,1,dec.len,f); fclose(f);
        printf("decoded %zu -> %zu bytes\n",cn,dec.len);
        free(dec.d); free(cd);
    } else if(!strcmp(mode,"bench")){
        int reps=5;
        double best=1e30,bcore=1e30;
        size_t clen=0; uint8_t *cd=NULL;
        for(int r=0;r<reps;r++){
            Buf enc={0}; double t0=now(),tc;
            encode_stream2(src,n,&enc,&tc);
            double dt=now()-t0;
            if(dt<best) best=dt;
            if(tc<bcore) bcore=tc;
            clen=enc.len;
            if(r==reps-1) cd=enc.d; else free(enc.d);
            sink+=enc.len;
        }
        Buf dec={0}; decode_stream(cd,clen,&dec);
        int ok=(dec.len==n && !memcmp(dec.d,src,n));
        printf("BENCH order=%d T=%d orig=%zu enc=%zu ratio=%.5f t_total=%.6f mb_s=%.2f t_core=%.6f core_mb_s=%.2f roundtrip=%s\n",
               order,g_T,n,clen,(double)clen/n,best,(double)n/best/1e6,
               bcore,(double)n/bcore/1e6,ok?"OK":"MISMATCH");
        (void)sink; free(dec.d); free(cd);
    } else { fprintf(stderr,"unknown mode %s\n",mode); return 1; }
    free(src); return 0;
}
