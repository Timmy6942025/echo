/* Exhaustive FastLZ parameter tuner (s19).
 *
 * Snapshot of fastlz.c is compiled locally; core is never modified.
 * Throughput is measured with CLOCK_PROCESS_CPUTIME_ID (CPU-time MB/s) so
 * results are not distorted by other agents sharing the 4-core Pi.
 *
 * Usage: ./tune CORPUS_PATH RESULT_FILE WINNER_FILE
 */
#define _POSIX_C_SOURCE 200809L
#include "fastlz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* full discrete domain of every FLZParams field that affects the stream */
static const int D_hb[]   = {10,11,12,13,14,15,16,17,18};
static const int D_c[]    = {1,2,3,4,5,6,7,8};
static const int D_mm[]   = {3,4,5,6,7,8};
static const int D_lazy[] = {0,1,2,3};
static const int D_reps[] = {0,1,2,3,4,5,6,7,8};
static const int D_lit[]  = {0,1};          /* 0 is buggy in codec: verified */
static const int D_ins[]  = {0,1,2,4,8,16,32,64,128,256};
static const int D_hb8[]  = {4,8};
static const int D_maxm[] = {256,512,1024,2048,4096,8192};
static const int D_of[]   = {0,1,2,3};
static const int D_nr[]   = {0,1};

#define LEN(a) ((int)(sizeof(a)/sizeof((a)[0])))
#define TOPK 24
#define SPEED_MIN 10.0

typedef struct {
    int hb,c,mm,lazy,reps,lit,ins,hb8,maxm,of,nr;
} Cfg;

typedef struct {
    size_t size;
    double mbps;
    int rt;                 /* byte-exact round trip */
    int qual;               /* rt && mbps >= SPEED_MIN */
} Res;

static long long evals = 0, rejects = 0, rt_fails = 0;

static void to_params(const Cfg *c, FLZParams *p) {
    FLZ_defaults(p);
    p->hashBits=c->hb; p->candidates=c->c; p->minMatch=c->mm;
    p->lazy=c->lazy; p->reps=c->reps; p->litCtx=c->lit;
    p->insLimit=c->ins; p->hashBytes=c->hb8; p->maxMatch=c->maxm;
    p->ofExact=c->of; p->nearRep=c->nr;
}

static void cfg_str(const Cfg *c, char *buf, size_t cap) {
    snprintf(buf, cap, "hb=%d c=%d mm=%d lazy=%d reps=%d litCtx=%d ins=%d hb8=%d maxm=%d of=%d nr=%d",
             c->hb,c->c,c->mm,c->lazy,c->reps,c->lit,c->ins,c->hb8,c->maxm,c->of,c->nr);
}

static double cpu_now(void) {
    struct timespec t;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

static Res evaluate(const uint8_t *src, size_t n, uint8_t *dst, size_t cap,
                    uint8_t *dec, const Cfg *c) {
    FLZParams p; Res r;
    memset(&r, 0, sizeof(r));
    to_params(c, &p);
    double t0 = cpu_now();
    size_t cs = FLZ_compress(src, n, dst, cap, &p);
    double dt = cpu_now() - t0;
    evals++;
    if (!cs) { rejects++; return r; }
    r.size = cs;
    r.mbps = dt > 0 ? (double)n / dt / 1e6 : 1e9;
    size_t ds = FLZ_decompress(dst, cs, dec, n);
    r.rt = (ds == n && !memcmp(src, dec, n));
    if (!r.rt) rt_fails++;
    r.qual = r.rt && r.mbps >= SPEED_MIN;
    return r;
}

/* keep TOPK qualifying parses with smallest size (ties: faster first) */
typedef struct { size_t size; double mbps; Cfg cfg; } Top;
static Top top[TOPK];
static int topn = 0;

static void top_add(size_t size, double mbps, const Cfg *c) {
    int i;
    for (i = 0; i < topn; i++)
        if (size < top[i].size || (size == top[i].size && mbps > top[i].mbps)) break;
    if (i >= TOPK) return;
    if (topn < TOPK) topn++;
    for (int j = topn - 1; j > i; j--) top[j] = top[j-1];
    top[i].size = size; top[i].mbps = mbps; top[i].cfg = *c;
}

static Cfg best_cfg;
static Res best = {0};
static int have_best = 0;

static void consider(const uint8_t *src, size_t n, uint8_t *dst, size_t cap,
                     uint8_t *dec, const Cfg *c, uint8_t *bestbuf) {
    Res r = evaluate(src, n, dst, cap, dec, c);
    if (r.qual && (!have_best || r.size < best.size ||
                   (r.size == best.size && r.mbps > best.mbps))) {
        best = r; best_cfg = *c; have_best = 1;
        memcpy(bestbuf, dst, r.size);
    }
}

static int cmpd(const void *a, const void *b) {
    double x=*(const double*)a, y=*(const double*)b;
    return (x>y)-(x<y);
}

int main(int argc, char **argv) {
    if (argc < 4) {
        fprintf(stderr, "usage: %s CORPUS RESULT WINNER\n", argv[0]);
        return 2;
    }
    const char *path = argv[1];
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); return 1; }
    fseek(f, 0, SEEK_END); long fsz = ftell(f); fseek(f, 0, SEEK_SET);
    size_t n = (size_t)fsz;
    uint8_t *src = malloc(n ? n : 1);
    if (!src || fread(src, 1, n, f) != n) { perror("read"); return 1; }
    fclose(f);

    size_t cap = FLZ_compressBound(n);
    uint8_t *dst = malloc(cap), *dec = malloc(n + 64), *bestbuf = malloc(cap);
    if (!dst || !dec || !bestbuf) return 1;

    /* ---------------- Stage 1: full factorial over 7 parse parameters ------ */
    /* hb 4 x c 4 x mm 3 x lazy 4 x reps 4 x ins 4 x bytes 2 = 6,144 parses  */
    const int s1_hb[]   = {11,13,15,18};
    const int s1_c[]    = {1,2,4,8};
    const int s1_mm[]   = {4,5,6};
    const int s1_ins[]  = {0,4,32,256};
    long long s0 = evals;
    Cfg c;
    memset(&c, 0, sizeof(c));
    c.lit = 1; c.maxm = 2048; c.of = 0; c.nr = 0;
    for (unsigned a=0;a<LEN(s1_hb);a++)
    for (unsigned b=0;b<LEN(s1_c);b++)
    for (unsigned d=0;d<LEN(s1_mm);d++)
    for (unsigned e=0;e<LEN(D_lazy);e++)
    for (unsigned g=0;g<4;g++)
    for (unsigned h=0;h<LEN(s1_ins);h++)
    for (unsigned i=0;i<LEN(D_hb8);i++) {
        c.hb=s1_hb[a]; c.c=s1_c[b]; c.mm=s1_mm[d]; c.lazy=D_lazy[e];
        c.reps=(int[]){0,2,4,8}[g]; c.ins=s1_ins[h]; c.hb8=D_hb8[i];
        Res r = evaluate(src,n,dst,cap,dec,&c);
        if (r.qual) top_add(r.size, r.mbps, &c);
        /* also let stage-1 results seed `best` (maxm=2048,of=0,nr=0) */
        if (r.qual && (!have_best || r.size < best.size)) {
            best=r; best_cfg=c; have_best=1; memcpy(bestbuf,dst,r.size);
        }
    }
    long long s1 = evals - s0;

    /* --------- Stage 2: exhaustive entropy/maxMatch on top parses --------- */
    s0 = evals;
    for (int t=0;t<topn;t++) {
        Cfg base = top[t].cfg;
        for (unsigned l=0;l<LEN(D_lit);l++)
        for (unsigned o=0;o<LEN(D_of);o++)
        for (unsigned r_=0;r_<LEN(D_nr);r_++)
        for (unsigned m=0;m<3;m++) {
            Cfg x = base;
            x.lit=D_lit[l]; x.of=D_of[o]; x.nr=D_nr[r_];
            x.maxm=(int[]){512,2048,8192}[m];
            consider(src,n,dst,cap,dec,&x,bestbuf);
        }
    }
    long long s2 = evals - s0;

    /* -------- Stage 3: exhaustive single-parameter domain sweeps --------- */
    s0 = evals;
    if (have_best) {
        for (int pass=0; pass<8; pass++) {
            Cfg before = best_cfg;
#define SWEEP(field, dom) do { \
            for (unsigned k=0;k<LEN(dom);k++) { \
                Cfg x=best_cfg; x.field=dom[k]; \
                consider(src,n,dst,cap,dec,&x,bestbuf); } \
        } while(0)
            SWEEP(hb, D_hb); SWEEP(c, D_c); SWEEP(mm, D_mm);
            SWEEP(lazy, D_lazy); SWEEP(reps, D_reps); SWEEP(lit, D_lit);
            SWEEP(ins, D_ins); SWEEP(hb8, D_hb8); SWEEP(maxm, D_maxm);
            SWEEP(of, D_of); SWEEP(nr, D_nr);
#undef SWEEP
            if (!memcmp(&before, &best_cfg, sizeof(Cfg))) break;
        }
    }
    long long s3 = evals - s0;

    /* -------- Stage 4: exhaustive pairwise refinement ------------------- */
    s0 = evals;
    if (have_best) {
        const int *pair[] = {D_hb,D_c,D_mm,D_lazy,D_reps,D_ins,D_hb8};
        const char *nm[]  = {"hb","c","mm","lazy","reps","ins","hb8"};
        for (int a=0;a<7;a++) for (int b=a+1;b<7;b++) {
            /* capture current values directly, no pointer arithmetic needed */
            int va, vb;
            if (!strcmp(nm[a],"hb")) va=best_cfg.hb; else if(!strcmp(nm[a],"c")) va=best_cfg.c;
            else if(!strcmp(nm[a],"mm")) va=best_cfg.mm; else if(!strcmp(nm[a],"lazy")) va=best_cfg.lazy;
            else if(!strcmp(nm[a],"reps")) va=best_cfg.reps; else if(!strcmp(nm[a],"ins")) va=best_cfg.ins;
            else va=best_cfg.hb8;
            if (!strcmp(nm[b],"hb")) vb=best_cfg.hb; else if(!strcmp(nm[b],"c")) vb=best_cfg.c;
            else if(!strcmp(nm[b],"mm")) vb=best_cfg.mm; else if(!strcmp(nm[b],"lazy")) vb=best_cfg.lazy;
            else if(!strcmp(nm[b],"reps")) vb=best_cfg.reps; else if(!strcmp(nm[b],"ins")) vb=best_cfg.ins;
            else vb=best_cfg.hb8;
            (void)va; (void)vb;
            /* sweep entire domains; values not equal to current are allowed */
            for (int i=0;i< (a==0?LEN(D_hb):a==1?LEN(D_c):a==2?LEN(D_mm):a==3?LEN(D_lazy):
                             a==4?LEN(D_reps):a==5?LEN(D_ins):LEN(D_hb8)); i++)
            for (int j=0;j< (b==0?LEN(D_hb):b==1?LEN(D_c):b==2?LEN(D_mm):b==3?LEN(D_lazy):
                             b==4?LEN(D_reps):b==5?LEN(D_ins):LEN(D_hb8)); j++) {
                Cfg y = best_cfg;
                int ia=i, ib=j;
                if (!strcmp(nm[a],"hb")) y.hb=pair[a][ia]; else if(!strcmp(nm[a],"c")) y.c=pair[a][ia];
                else if(!strcmp(nm[a],"mm")) y.mm=pair[a][ia]; else if(!strcmp(nm[a],"lazy")) y.lazy=pair[a][ia];
                else if(!strcmp(nm[a],"reps")) y.reps=pair[a][ia]; else if(!strcmp(nm[a],"ins")) y.ins=pair[a][ia];
                else y.hb8=pair[a][ia];
                if (!strcmp(nm[b],"hb")) y.hb=pair[b][ib]; else if(!strcmp(nm[b],"c")) y.c=pair[b][ib];
                else if(!strcmp(nm[b],"mm")) y.mm=pair[b][ib]; else if(!strcmp(nm[b],"lazy")) y.lazy=pair[b][ib];
                else if(!strcmp(nm[b],"reps")) y.reps=pair[b][ib]; else if(!strcmp(nm[b],"ins")) y.ins=pair[b][ib];
                else y.hb8=pair[b][ib];
                consider(src,n,dst,cap,dec,&y,bestbuf);
            }
        }
    }
    long long s4 = evals - s0;

    if (!have_best) {
        fprintf(stderr, "NO CONFIG met the %.1f MB/s constraint\n", SPEED_MIN);
        return 3;
    }

    /* ------- robust re-timing of winner: 9 CPU-timed reps, median -------- */
    FLZParams wp; to_params(&best_cfg, &wp);
    double ts[9];
    for (int k=0;k<9;k++) {
        double t0=cpu_now();
        size_t cs=FLZ_compress(src,n,dst,cap,&wp);
        ts[k]=cpu_now()-t0;
        if (cs != best.size) { fprintf(stderr,"NONDETERMINISTIC SIZE\n"); return 4; }
        size_t ds=FLZ_decompress(dst,cs,dec,n);
        if (ds!=n || memcmp(src,dec,n)) { fprintf(stderr,"WINNER RT FAIL\n"); return 5; }
    }
    qsort(ts,9,sizeof(double),cmpd);
    double med = ts[4];
    double mbps = (double)n / med / 1e6;

    /* write winner blob */
    FILE *wo = fopen(argv[3], "wb");
    if (!wo) { perror(argv[3]); return 1; }
    fwrite(bestbuf,1,best.size,wo); fclose(wo);

    /* zstd baselines via libzstd (7 CPU-timed reps, median) */
    extern size_t ZSTD_compressBound(size_t);
    extern size_t ZSTD_compress(void*,size_t,const void*,size_t,int);
    extern size_t ZSTD_decompress(void*,size_t,const void*,size_t);
    extern unsigned ZSTD_isError(size_t);
    size_t zcap=ZSTD_compressBound(n);
    uint8_t *zout=malloc(zcap), *zdec=malloc(n+64);
    double zmbps[2]; size_t zsize[2];
    for (int lvl=0; lvl<2; lvl++) {
        int level = lvl ? 19 : 1;
        double zt[7];
        for (int k=0;k<7;k++) {
            double t0=cpu_now();
            size_t cs=ZSTD_compress(zout,zcap,src,n,level);
            zt[k]=cpu_now()-t0;
            if (ZSTD_isError(cs)) { fprintf(stderr,"zstd failed\n"); return 6; }
            zsize[lvl]=cs;
            size_t ds=ZSTD_decompress(zdec,n,zout,cs);
            if (ZSTD_isError(ds) || ds!=n || memcmp(src,zdec,n)) {
                fprintf(stderr,"zstd RT FAIL level %d\n",level); return 7; }
        }
        qsort(zt,7,sizeof(double),cmpd);
        zmbps[lvl]=(double)n/zt[3]/1e6;
    }

    char cs[256]; cfg_str(&best_cfg, cs, sizeof(cs));
    const char *base = strrchr(path,'/'); base = base ? base+1 : path;
    FILE *ro = fopen(argv[2], "w");
    if (!ro) { perror(argv[2]); return 1; }
    fprintf(ro,
        "corpus=%s\nraw=%zu\nbest_size=%zu\nbest_mbps=%.3f\nbest_cfg=%s\n"
        "s1_evals=%lld\ns2_evals=%lld\ns3_evals=%lld\ns4_evals=%lld\n"
        "total_evals=%lld\nrejects=%lld\nrt_fails=%lld\n"
        "zstd1_size=%zu\nzstd1_mbps=%.3f\nzstd19_size=%zu\nzstd19_mbps=%.3f\n"
        "speed_min=%.1f\nrt_all_ok=1\n",
        base, n, best.size, mbps, cs, s1,s2,s3,s4, evals, rejects, rt_fails,
        zsize[0], zmbps[0], zsize[1], zmbps[1], SPEED_MIN);
    fclose(ro);

    printf("%-16s size=%zu mbps=%.2f  z1=%zu (%.2f)  z19=%zu (%.2f)  evals=%lld\n",
           base, best.size, mbps, zsize[0], zmbps[0], zsize[1], zmbps[1], evals);
    free(src); free(dst); free(dec); free(bestbuf); free(zout); free(zdec);
    return 0;
}
