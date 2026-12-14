/* s20 wire-overhead benchmark.  Never linked into core.
 *
 * usage: wirebench CORPUS REPS
 * corpus = repeated [u32 LE length][message bytes]
 *
 * For every codec we measure the payload bytes and then apply each framing
 * variant (baseline ESP/1, baseline ESP/1 robust, ESP/1-Lite, optional CRC,
 * batch).  Every frame is unframed, decoded and compared byte-for-byte with
 * the original message.  Timing is CLOCK_MONOTONIC, median of REPS runs.
 */
#define _POSIX_C_SOURCE 200809L
#include "proto.h"
#include "fastlz.h"
#include "fastlz_container.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* libzstd is present without a dev header; declare the four calls we use. */
size_t ZSTD_compressBound(size_t);
size_t ZSTD_compress(void *, size_t, const void *, size_t, int);
size_t ZSTD_decompress(void *, size_t, const void *, size_t);
unsigned ZSTD_isError(size_t);

#define MAXMSG 65536
#define MAXBATCH 512

typedef struct { uint8_t *p; size_t n; } Msg;
typedef struct {
    Msg *m; size_t count; char name[64]; size_t raw;
} Corpus;

static double now_ms(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
}
static int cmpd(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static Corpus load(const char *path) {
    Corpus c; memset(&c, 0, sizeof c);
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *buf = malloc(sz ? (size_t)sz : 1);
    if (fread(buf, 1, (size_t)sz, f) != (size_t)sz) { perror("fread"); exit(1); }
    fclose(f);
    size_t pos = 0;
    while (pos + 4 <= (size_t)sz) {
        uint32_t n = (uint32_t)buf[pos] | ((uint32_t)buf[pos+1]<<8) |
                     ((uint32_t)buf[pos+2]<<16) | ((uint32_t)buf[pos+3]<<24);
        pos += 4;
        if (n > MAXMSG || pos + n > (size_t)sz) break;
        c.m = realloc(c.m, (c.count + 1) * sizeof *c.m);
        c.m[c.count].p = malloc(n ? n : 1);
        memcpy(c.m[c.count].p, buf + pos, n);
        c.m[c.count].n = n;
        c.raw += n; c.count++; pos += n;
    }
    free(buf);
    return c;
}

/* ---- local varint helpers (identical to proto.c put_varint/get_varint) -- */
static void pv(EchoBuf *b, uint64_t v) {
    uint8_t t[10]; int n = 0;
    do { uint8_t x = (uint8_t)(v & 0x7f); v >>= 7; if (v) x |= 0x80; t[n++] = x; } while (v);
    echo_buf_append(b, t, (size_t)n);
}
static int gv(const uint8_t *p, size_t n, uint64_t *v, size_t *u) {
    uint64_t x = 0; int sh = 0;
    for (size_t i = 0; i < n && i < 10; i++) {
        uint8_t b = p[i]; x |= (uint64_t)(b & 0x7f) << sh;
        if (!(b & 0x80)) { *v = x; *u = i+1; return 0; }
        sh += 7;
    }
    return -1;
}
static uint32_t crc32c_be(const uint8_t *p, size_t n) {
    return echo_crc32c(p, n);
}

/* ---- baseline framing ------------------------------------------------ */
static void frame_base_compact(EchoBuf *o, const uint8_t *pay, size_t clen, size_t plen) {
    pv(o, plen); pv(o, clen); if (clen) echo_buf_append(o, pay, clen);
}
static int unframe_base_compact(const uint8_t *f, size_t n, const uint8_t **pay,
                                size_t *clen, size_t *plen, size_t *used) {
    uint64_t a,b; size_t u,v; size_t p=0;
    if (gv(f,n,&a,&u)) return -1; p+=u;
    if (gv(f+p,n-p,&b,&v)) return -1; p+=v;
    if (n < p + (size_t)b) return -1;
    *plen=(size_t)a; *clen=(size_t)b; *pay=f+p; *used=p+(size_t)b; return 0;
}
static void frame_base_robust(EchoBuf *o, const uint8_t *pay, size_t clen, size_t plen,
                              uint16_t seq, int sync) {
    uint8_t h[4] = { 0xEC, (uint8_t)(0x10 | (sync?1:0) | 2), (uint8_t)(seq>>8), (uint8_t)seq };
    echo_buf_append(o,h,4);
    pv(o,plen); pv(o,clen); if (clen) echo_buf_append(o,pay,clen);
    uint32_t c = crc32c_be(pay,clen);
    uint8_t t[4]={(uint8_t)(c>>24),(uint8_t)(c>>16),(uint8_t)(c>>8),(uint8_t)c};
    echo_buf_append(o,t,4);
}
static int unframe_base_robust(const uint8_t *f, size_t n, const uint8_t **pay,
                               size_t *clen, size_t *plen, size_t *used) {
    if (n<4 || f[0]!=0xEC || (f[1]>>4)!=1) return -1;
    size_t p=4; uint64_t a,b; size_t u,v;
    if (gv(f+p,n-p,&a,&u)) return -1; p+=u;
    if (gv(f+p,n-p,&b,&v)) return -1; p+=v;
    if (n < p+(size_t)b+4) return -1;
    uint32_t want=((uint32_t)f[p+b]<<24)|((uint32_t)f[p+b+1]<<16)|
                  ((uint32_t)f[p+b+2]<<8)|f[p+b+3];
    if (crc32c_be(f+p,(size_t)b)!=want) return -1;
    *plen=(size_t)a; *clen=(size_t)b; *pay=f+p; *used=p+(size_t)b+4; return 0;
}

/* ---- codecs ---------------------------------------------------------- */
enum { CODEC_ECHO=0, CODEC_FLZ_STD, CODEC_FLZ_COMPACT, CODEC_ZSTD, CODEC_RAW, NCODEC };
static const char *codec_name[NCODEC] = {
    "echo-pred", "fastlz-std", "fastlz-compact", "zstd-19", "raw"
};

static void flz_params(FLZParams *p) {
    FLZ_defaults(p);
    p->hashBits=11; p->candidates=4; p->minMatch=5;
    p->lazy=2; p->reps=8; p->insLimit=4; p->hashBytes=8; p->ofExact=2;
}

/* Encode all messages; payloads are malloc'd.  p is only used by echo. */
static int encode_all(Corpus *c, int codec, uint8_t **pay[], size_t clen[],
                      EchoPredictor *pred, FLCBTableSet *ts,
                      size_t *flz_std_bytes, size_t *flz_compact_bytes) {
    *flz_std_bytes = *flz_compact_bytes = 0;
    *pay = calloc(c->count ? c->count : 1, sizeof(void*));
    FLZParams fp; flz_params(&fp);
    for (size_t i=0;i<c->count;i++) {
        Msg *m=&c->m[i];
        size_t n=m->n, cap = n + 65536;
        uint8_t *out = malloc(cap);
        size_t cl = 0;
        switch (codec) {
        case CODEC_ECHO: {
            size_t ol=0; uint8_t *e = echo_encode(m->p,n,&ol,pred);
            if (!e) { fprintf(stderr,"echo encode fail %zu\n",i); return -1; }
            cl=ol; memcpy(out,e,cl); free(e); break;
        }
        case CODEC_FLZ_STD: {
            cl=FLZ_compress(m->p,n,out,cap,&fp);
            if (!cl) { fprintf(stderr,"FLZ fail %zu %s\n",i,FLZ_error()); return -1; }
            *flz_std_bytes += cl; break;
        }
        case CODEC_FLZ_COMPACT: {
            cl=FLCB_compress(m->p,n,out,cap,ts);
            if (!cl) { fprintf(stderr,"FLCB fail %zu %s\n",i,FLCB_error()); return -1; }
            *flz_compact_bytes += cl; break;
        }
        case CODEC_ZSTD: {
            cl=ZSTD_compress(out,cap,m->p,n,19);
            if (ZSTD_isError(cl)) { fprintf(stderr,"zstd fail %zu\n",i); return -1; }
            break;
        }
        default: cl=n; memcpy(out,m->p,n); break;
        }
        (*pay)[i]=out; clen[i]=cl;
    }
    return 0;
}

static int decode_one(int codec, const uint8_t *pay, size_t clen, size_t plen,
                      uint8_t *dst, EchoPredictor *pred, FLCBTableSet *ts) {
    switch (codec) {
    case CODEC_ECHO: {
        size_t ol=0; uint8_t *d=echo_decode(pay,clen,&ol,pred,plen);
        if (!d || ol!=plen) return -1;
        memcpy(dst,d,ol); free(d); return 0;
    }
    case CODEC_FLZ_STD: {
        size_t d=FLZ_decompress(pay,clen,dst,plen);
        return d==plen ? 0 : -1;
    }
    case CODEC_FLZ_COMPACT: {
        size_t d=FLCB_decompress(pay,clen,dst,plen,ts);
        return d==plen ? 0 : -1;
    }
    case CODEC_ZSTD: {
        size_t d=ZSTD_decompress(dst,plen,pay,clen);
        return (!ZSTD_isError(d)&&d==plen) ? 0 : -1;
    }
    default: memcpy(dst,pay,plen); return 0;
    }
}

static void reset_state(int codec, EchoPredictor *pred, FLCBTableSet *ts) {
    if (codec==CODEC_ECHO) { echo_predictor_free(pred); echo_predictor_init(pred); }
    if (codec==CODEC_FLZ_COMPACT && ts) memset(ts,0,sizeof *ts);
}

/* framing modes */
enum { FR_BASE=0, FR_ROBUST, FR_V1, FR_V1CRC, FR_BATCH, FR_BATCHCRC, NFR };
static const char *fr_name[NFR] = {
    "base-compact", "base-robust", "lite-1B", "lite-1B+CRC", "lite-batch", "lite-batch+CRC"
};

static void frame_one(EchoBuf *o, int fr, const uint8_t *pay, size_t clen,
                      size_t plen, uint16_t seq, unsigned codec) {
    switch (fr) {
    case FR_BASE: frame_base_compact(o,pay,clen,plen); break;
    case FR_ROBUST: frame_base_robust(o,pay,clen,plen,seq,0); break;
    case FR_V1: echo_lite_frame(pay,clen,plen,codec,0,o); break;
    case FR_V1CRC: echo_lite_frame(pay,clen,plen,codec,1,o); break;
    default: break; /* batch handled outside */
    }
}
static int unframe_one(int fr, const uint8_t *f, size_t n, const uint8_t **pay,
                       size_t *clen, size_t *plen, size_t *used, unsigned *codec) {
    switch (fr) {
    case FR_BASE: return unframe_base_compact(f,n,pay,clen,plen,used);
    case FR_ROBUST: return unframe_base_robust(f,n,pay,clen,plen,used);
    case FR_V1: case FR_V1CRC: {
        int crc; return echo_lite_unframe(f,n,pay,clen,plen,codec,&crc,used)==ECHO_OK?0:-1;
    }
    default: return -1;
    }
}

/* Run one codec x framing configuration: returns wire bytes, verifies RT. */
static size_t run_config(Corpus *c, int codec, int fr, int batchsz,
                         EchoPredictor *pred, FLCBTableSet *ts,
                         double *enc_ms, double *dec_ms, int do_time, int reps) {
    uint8_t **pay; size_t *clen = calloc(c->count?c->count:1,sizeof *clen);
    size_t fsb, fcb;
    if (encode_all(c,codec,&pay,clen,pred,ts,&fsb,&fcb)) exit(1);
    unsigned lcodec = ECHO_LITE_CODEC_ECHO;
    if (codec==CODEC_FLZ_STD||codec==CODEC_FLZ_COMPACT) lcodec=ECHO_LITE_CODEC_FASTLZ;
    else if (codec==CODEC_ZSTD) lcodec=ECHO_LITE_CODEC_ZSTD;
    else if (codec==CODEC_RAW) lcodec=ECHO_LITE_CODEC_RAW;

    EchoBuf wire; echo_buf_init(&wire);
    if (fr==FR_BATCH || fr==FR_BATCHCRC) {
        for (size_t start=0; start<c->count; start+=(size_t)batchsz) {
            size_t k=c->count-start; if(k>(size_t)batchsz)k=(size_t)batchsz;
            const uint8_t *pv[MAXBATCH]; size_t pc[MAXBATCH], pp[MAXBATCH];
            for(size_t j=0;j<k;j++){pv[j]=pay[start+j];pc[j]=clen[start+j];pp[j]=c->m[start+j].n;}
            echo_lite_batch_frame(pv,pc,pp,k,lcodec,fr==FR_BATCHCRC,&wire);
        }
    } else {
        for (size_t i=0;i<c->count;i++)
            frame_one(&wire,fr,pay[i],clen[i],c->m[i].n,(uint16_t)i,lcodec);
    }

    /* verify byte-exact round trip */
    EchoPredictor dpred; echo_predictor_init(&dpred);
    FLCBTableSet dts; memset(&dts,0,sizeof dts);
    uint8_t *tmp = malloc(MAXMSG+1);
    size_t off=0, checked=0;
    if (fr==FR_BATCH || fr==FR_BATCHCRC) {
        while (off<wire.len) {
            const uint8_t *pv[MAXBATCH]; size_t pc[MAXBATCH], pp[MAXBATCH], k=0;
            EchoStatus st=echo_lite_batch_unframe(wire.data+off,wire.len-off,
                                pv,pc,pp,&k,&off);
            if (getenv("S20_DEBUG")) {
                size_t ob = off;
                fprintf(stderr,"DBG batch off_before=%zu hdr=%02x st=%d\n",ob,wire.data[ob],st);
            }
            if (st!=ECHO_OK) {
                fprintf(stderr,"batch unframe st=%d off=%zu len=%zu hdr=%02x bytes:",
                        st,off,wire.len,wire.data ? wire.data[off] : 0);
                for(size_t z=0;z<16 && off+z<wire.len;z++)
                    fprintf(stderr," %02x",wire.data[off+z]);
                fprintf(stderr,"\n"); exit(1);
            }
            if (getenv("S20_DEBUG") && off > 4000) exit(0);
            for(size_t j=0;j<k;j++) {
                if (decode_one(codec,pv[j],pc[j],pp[j],tmp,&dpred,&dts) ||
                    memcmp(tmp,c->m[checked].n?c->m[checked].p:tmp,pp[j])) {
                    fprintf(stderr,"RT FAIL codec=%s fr=%s msg=%zu\n",
                            codec_name[codec],fr_name[fr],checked); exit(1);
                }
                checked++;
            }
        }
    } else {
        for (size_t i=0;i<c->count;i++) {
            const uint8_t *p; size_t pc,pp,used; unsigned dc;
            if (unframe_one(fr,wire.data+off,wire.len-off,&p,&pc,&pp,&used,&dc)||pp!=c->m[i].n) {
                fprintf(stderr,"unframe FAIL codec=%s fr=%s i=%zu\n",codec_name[codec],fr_name[fr],i);
                exit(1);
            }
            if (decode_one(codec,p,pc,pp,tmp,&dpred,&dts) ||
                memcmp(tmp,c->m[i].p,c->m[i].n)) {
                fprintf(stderr,"RT FAIL codec=%s fr=%s i=%zu\n",codec_name[codec],fr_name[fr],i);
                exit(1);
            }
            off+=used;
        }
    }
    if (off!=wire.len || checked!=c->count && (fr==FR_BATCH||fr==FR_BATCHCRC)) {
        fprintf(stderr,"trailing bytes fr=%s\n",fr_name[fr]); exit(1);
    }
    echo_predictor_free(&dpred); free(tmp);

    double em[64],dm[64];
    if (do_time) {
        if (reps>64) reps=64;
        for (int r=0;r<reps;r++) {
            reset_state(codec,pred,ts);
            double t0=now_ms();
            uint8_t **p2; size_t *cl2=calloc(c->count?c->count:1,sizeof *cl2);
            if (encode_all(c,codec,&p2,cl2,pred,ts,&fsb,&fcb)) exit(1);
            EchoBuf w2; echo_buf_init(&w2);
            if (fr==FR_BATCH||fr==FR_BATCHCRC) {
                for(size_t s=0;s<c->count;s+=(size_t)batchsz){
                    size_t k=c->count-s; if(k>(size_t)batchsz)k=(size_t)batchsz;
                    const uint8_t *pv[MAXBATCH];size_t pc[MAXBATCH],pp[MAXBATCH];
                    for(size_t j=0;j<k;j++){pv[j]=p2[s+j];pc[j]=cl2[s+j];pp[j]=c->m[s+j].n;}
                    echo_lite_batch_frame(pv,pc,pp,k,lcodec,fr==FR_BATCHCRC,&w2);
                }
            } else for(size_t i=0;i<c->count;i++)
                frame_one(&w2,fr,p2[i],cl2[i],c->m[i].n,(uint16_t)i,lcodec);
            em[r]=now_ms()-t0;
            t0=now_ms();
            echo_predictor_init(&dpred); memset(&dts,0,sizeof dts);
            uint8_t *t2=malloc(MAXMSG+1); size_t o2=0,ck=0;
            if(fr==FR_BATCH||fr==FR_BATCHCRC){
                while(o2<w2.len){
                    const uint8_t *pv[MAXBATCH];size_t pc[MAXBATCH],pp[MAXBATCH],k=0;
                    echo_lite_batch_unframe(w2.data+o2,w2.len-o2,pv,pc,pp,&k,&o2);
                    for(size_t j=0;j<k;j++){decode_one(codec,pv[j],pc[j],pp[j],t2,&dpred,&dts);ck++;}
                }
            } else for(size_t i=0;i<c->count;i++){
                const uint8_t *p;size_t pc,pp,u;unsigned dc;
                unframe_one(fr,w2.data+o2,w2.len-o2,&p,&pc,&pp,&u,&dc);
                decode_one(codec,p,pc,pp,t2,&dpred,&dts);o2+=u;
            }
            free(t2); echo_predictor_free(&dpred);
            dm[r]=now_ms()-t0;
            echo_buf_free(&w2);
            for(size_t i=0;i<c->count;i++) free(p2[i]);
            free(p2);free(cl2);
        }
        qsort(em,reps,sizeof(double),cmpd); qsort(dm,reps,sizeof(double),cmpd);
        *enc_ms=em[reps/2]; *dec_ms=dm[reps/2];
    }
    size_t total=wire.len;
    echo_buf_free(&wire);
    for(size_t i=0;i<c->count;i++) free(pay[i]);
    free(pay); free(clen);
    return total;
}

int main(int argc,char **argv){
    if(argc<3){fprintf(stderr,"usage: wirebench CORPUS REPS\n");return 2;}
    int reps=atoi(argv[2]);
    echo_init_tables();
    Corpus c=load(argv[1]);
    printf("corpus=%s msgs=%zu raw=%zu avg=%.1f\n",argv[1],c.count,c.raw,
           c.count?(double)c.raw/c.count:0.0);
    EchoPredictor pred; echo_predictor_init(&pred);
    FLCBTableSet ts; memset(&ts,0,sizeof ts);

    printf("\n=== WIRE BYTES BY CODEC x FRAMING (bytes, exact) ===\n");
    printf("%-15s %10s %10s %10s %10s %10s %10s\n","codec",fr_name[0],fr_name[1],
           fr_name[2],fr_name[3],fr_name[4],fr_name[5]);
    size_t totals[NCODEC][NFR];
    for(int k=0;k<NCODEC;k++){
        for(int f=0;f<NFR;f++){
            reset_state(k,&pred,&ts);
            totals[k][f]=run_config(&c,k,f,32,&pred,&ts,NULL,NULL,0,reps);
        }
        printf("%-15s %10zu %10zu %10zu %10zu %10zu %10zu\n",codec_name[k],
               totals[k][0],totals[k][1],totals[k][2],totals[k][3],totals[k][4],totals[k][5]);
    }

    printf("\n=== FRAMING OVERHEAD ONLY (wire - payload bytes) ===\n");
    printf("%-15s %10s %10s %10s %10s %10s %10s\n","codec",fr_name[0],fr_name[1],
           fr_name[2],fr_name[3],fr_name[4],fr_name[5]);
    for(int k=0;k<NCODEC;k++){
        size_t pay=0;
        uint8_t **pp;size_t *cl=calloc(c.count,sizeof *cl);size_t a,b;
        reset_state(k,&pred,&ts);
        encode_all(&c,k,&pp,cl,&pred,&ts,&a,&b);
        for(size_t i=0;i<c.count;i++)pay+=cl[i];free(cl);
        for(size_t i=0;i<c.count;i++)free(pp[i]);free(pp);
        printf("%-15s",codec_name[k]);
        for(int f=0;f<NFR;f++) printf(" %10lld",(long long)((long long)totals[k][f]-(long long)pay));
        printf("\n");
    }

    printf("\n=== LATENCY, lite-1B framing, median of %d runs ===\n",reps);
    printf("%-15s %12s %12s %12s %12s\n","codec","enc ms","dec ms","us/msg enc","us/msg dec");
    for(int k=0;k<NCODEC;k++){
        double em,dm; reset_state(k,&pred,&ts);
        run_config(&c,k,FR_V1,32,&pred,&ts,&em,&dm,1,reps);
        printf("%-15s %12.3f %12.3f %12.3f %12.3f\n",codec_name[k],em,dm,
               c.count?em*1000.0/c.count:0,c.count?dm*1000.0/c.count:0);
    }

    printf("\n=== BATCH SIZE SWEEP (echo, bytes; CRC on/off) ===\n");
    int sizes[]={1,2,4,8,16,32,64,128};
    for(size_t i=0;i<sizeof sizes/sizeof*sizes;i++){
        reset_state(CODEC_ECHO,&pred,&ts);
        size_t a=run_config(&c,CODEC_ECHO,FR_BATCH,sizes[i],&pred,&ts,NULL,NULL,0,reps);
        reset_state(CODEC_ECHO,&pred,&ts);
        size_t b=run_config(&c,CODEC_ECHO,FR_BATCHCRC,sizes[i],&pred,&ts,NULL,NULL,0,reps);
        printf("batch=%4d  noCRC=%9zu  CRC=%9zu  per-msg-overhead=%.3f/%.3f\n",
               sizes[i],a,b,(double)(a-c.raw)/c.count,(double)(b-c.raw)/c.count);
    }
    echo_predictor_free(&pred);
    for(size_t i=0;i<c.count;i++)free(c.m[i].p);
    free(c.m);
    return 0;
}
