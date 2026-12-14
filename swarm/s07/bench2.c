/* Paired A/B FastLZ benchmark: baseline vs optimized in ONE process.
 * Per corpus, per profile, 3 repeats.  Each repeat times a batch of K
 * compress calls (K from argv, default 8) for each variant, alternating
 * which variant runs first so drift cancels.  Median batch mean is used
 * for MB/s.  Compressed size equality and byte-exact round trip are
 * checked on EVERY repeat for BOTH variants.
 *
 * Usage: bench2 K OUTDIR FILE...
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <stdint.h>

/* two independently linked copies of the codec (symbols renamed by objcopy) */
size_t b_FLZ_compress(const uint8_t *, size_t, uint8_t *, size_t, const void *);
size_t o_FLZ_compress(const uint8_t *, size_t, uint8_t *, size_t, const void *);
size_t b_FLZ_decompress(const uint8_t *, size_t, uint8_t *, size_t);
size_t o_FLZ_decompress(const uint8_t *, size_t, uint8_t *, size_t);
void b_FLZ_defaults(void *);
void o_FLZ_defaults(void *);
const char *b_FLZ_error(void);
const char *o_FLZ_error(void);
size_t b_FLZ_compressBound(size_t);
size_t o_FLZ_compressBound(size_t);

/* field-for-field mirror of FLZParams (fastlz.h) */
typedef struct { int hb, c, m, lazy, reps, litCtx, ins, bytes, mm, of, nr; } P;
static void setp(P *p, const char *prof) {
    /* FLZ_defaults */
    p->hb=15; p->c=2; p->m=4; p->lazy=1; p->reps=4; p->litCtx=1;
    p->ins=32; p->bytes=4; p->mm=2048; p->of=0; p->nr=0;
    if (!strcmp(prof, "lz")) {
        p->hb=11; p->c=4; p->m=5; p->lazy=2; p->reps=8;
        p->ins=4; p->bytes=8; p->of=2;
    }
}
static double now(void) {
    /* CPU time consumed by this process: immune to preemption by other
     * swarm agents while still tracking frequency-scaled wall speed. */
    struct timespec ts; clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}
static int cmpd(const void *a, const void *b) {
    double x=*(const double*)a, y=*(const double*)b; return (x>y)-(x<y);
}
static uint8_t *slurp(const char *path, size_t *n) {
    FILE *f=fopen(path,"rb"); if(!f){perror(path);exit(1);}
    fseek(f,0,SEEK_END); long sz=ftell(f); fseek(f,0,SEEK_SET);
    uint8_t *p=malloc(sz?(size_t)sz:1);
    if(fread(p,1,(size_t)sz,f)!=(size_t)sz){perror("read");exit(1);}
    fclose(f); *n=(size_t)sz; return p;
}
static double batch(int opt, const uint8_t *src, size_t n, uint8_t *dst,
                    size_t cap, const P *p, int K, size_t *clen) {
    double t0=now();
    size_t cs=0;
    for(int k=0;k<K;k++) {
        if(opt) cs=o_FLZ_compress(src,n,dst,cap,p);
        else    cs=b_FLZ_compress(src,n,dst,cap,p);
        if(!cs){fprintf(stderr,"compress failed: %s\n",
                        opt?o_FLZ_error():b_FLZ_error());exit(1);}
    }
    double dt=(now()-t0)/K;
    *clen=cs; return dt;
}

int main(int argc, char **argv) {
    if(argc<3){fprintf(stderr,"usage: bench2 K OUTDIR FILE...\n");return 2;}
    int K=atoi(argv[1]); if(K<1)K=1;
    const char *out=argv[2];
    const char *profs[2]={"lz","lzs"};
    for(int pi=0;pi<2;pi++) {
        P p; setp(&p,profs[pi]);
        printf("# profile=%s hb=%d c=%d m=%d lazy=%d reps=%d ins=%d bytes=%d of=%d K=%d\n",
               profs[pi],p.hb,p.c,p.m,p.lazy,p.reps,p.ins,p.bytes,p.of,K);
        for(int a=3;a<argc;a++) {
            size_t n; uint8_t *src=slurp(argv[a],&n);
            size_t cap_b=b_FLZ_compressBound(n), cap_o=o_FLZ_compressBound(n);
            uint8_t *db=malloc(cap_b+64), *do_=malloc(cap_o+64), *dec=malloc(n+64);
            double tb[3], to[3]; size_t cb=0, co=0; int ok=1;
            for(int r=0;r<3;r++) {
                size_t c1,c2;
                /* alternate order: even repeats base first, odd opt first */
                if((r&1)==0){ tb[r]=batch(0,src,n,db,cap_b,&p,K,&c1);
                              to[r]=batch(1,src,n,do_,cap_o,&p,K,&c2); }
                else       { to[r]=batch(1,src,n,do_,cap_o,&p,K,&c2);
                              tb[r]=batch(0,src,n,db,cap_b,&p,K,&c1); }
                if(r==0){cb=c1;co=c2;}
                else if(c1!=cb||c2!=co){ok=0;
                    fprintf(stderr,"SIZE MISMATCH %s rep %d: %zu/%zu vs %zu/%zu\n",
                            argv[a],r,c1,c2,cb,co);}
                size_t d1=b_FLZ_decompress(db,c1,dec,n+64);
                if(d1!=n||memcmp(src,dec,n)){ok=0;
                    fprintf(stderr,"BASE ROUNDTRIP FAIL %s rep %d\n",argv[a],r);}
                size_t d2=o_FLZ_decompress(do_,c2,dec,n+64);
                if(d2!=n||memcmp(src,dec,n)){ok=0;
                    fprintf(stderr,"OPT ROUNDTRIP FAIL %s rep %d\n",argv[a],r);}
            }
            qsort(tb,3,sizeof(double),cmpd); qsort(to,3,sizeof(double),cmpd);
            double mb=(tb[0]+tb[1]+tb[2])/3, mo=(to[0]+to[1]+to[2])/3;
            const char *base=strrchr(argv[a],'/'); base=base?base+1:argv[a];
            printf("%-20s raw=%8zu base=%8zu opt=%8zu dsize=%+7zd "
                   "b_ms=%8.3f o_ms=%8.3f b_mbps=%8.3f o_mbps=%8.3f "
                   "speedup=%6.3fx %s\n",
                   base,n,cb,co,(ssize_t)co-(ssize_t)cb,
                   tb[1],to[1],n/tb[1]/1e6,n/to[1]/1e6,
                   tb[1]/to[1],ok?"OK":"FAIL");
            if(!ok)return 1;
            char path[1024];
            snprintf(path,sizeof(path),"%s/%s.%s.base.flz",out,base,profs[pi]);
            FILE *f=fopen(path,"wb"); if(f){fwrite(db,1,cb,f);fclose(f);}
            snprintf(path,sizeof(path),"%s/%s.%s.opt.flz",out,base,profs[pi]);
            f=fopen(path,"wb"); if(f){fwrite(do_,1,co,f);fclose(f);}
            free(src);free(db);free(do_);free(dec);
        }
    }
    return 0;
}
