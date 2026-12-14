/* Agent 21 — encode-latency crossover: Echo vs in-process libzstd.
 * Links directly with Echo's coder (echo.c) so both are measured in-process.
 * Build: gcc -O3 -march=native -std=c11 -I/home/timmy/echo -o latency \
 *           latency.c /home/timmy/echo/echo.c /usr/lib/aarch64-linux-gnu/libzstd.so.1 -lm
 */
#define _POSIX_C_SOURCE 200809L
#include "zstd_min.h"
#include "echo.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now_s(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}
static double median(double *v, int n) {
    for (int i = 0; i < n; i++) for (int j = i+1; j < n; j++)
        if (v[j] < v[i]) { double t=v[i]; v[i]=v[j]; v[j]=t; }
    return v[n/2];
}
static double minv(double *v, int n) { double m=v[0]; for(int i=1;i<n;i++) if(v[i]<m)m=v[i]; return m; }

/* five trials of `iters` calls each; returns median and min per-call microseconds */
static void measure(int (*fn)(void *, const uint8_t *, size_t), void *ctx,
                    const uint8_t *in, size_t n, int iters,
                    double *med_us, double *min_us) {
    double per[3];
    for (int t = 0; t < 3; t++) {
        double a = now_s();
        for (int i = 0; i < iters; i++) fn(ctx, in, n);
        double b = now_s();
        per[t] = (b - a) / iters * 1e6;
    }
    *med_us = median(per, 3);
    *min_us = minv(per, 3);
}

/* ---- codec wrappers ---- */
typedef struct { ZSTD_CCtx *cc; int level; } ZCtx;
static int z_reuse(void *p, const uint8_t *in, size_t n) {
    ZCtx *z = p;
    size_t cap = ZSTD_compressBound(n);
    void *dst = malloc(cap);
    size_t r = ZSTD_compress2(z->cc, dst, cap, in, n);
    free(dst);
    return ZSTD_isError(r);
}
static int z_fresh(void *p, const uint8_t *in, size_t n) {
    ZCtx *z = p;
    size_t cap = ZSTD_compressBound(n);
    void *dst = malloc(cap);
    ZSTD_CCtx *cc = ZSTD_createCCtx();
    ZSTD_CCtx_setParameter(cc, ZSTD_c_compressionLevel, z->level);
    size_t r = ZSTD_compress2(cc, dst, cap, in, n);
    ZSTD_freeCCtx(cc);
    free(dst);
    return ZSTD_isError(r);
}
typedef struct { EchoPredictor *p; } ECtx;
static int e_reuse(void *p, const uint8_t *in, size_t n) {
    ECtx *e = p; size_t l = 0;
    uint8_t *o = echo_encode(in, n, &l, e->p);
    free(o);
    return 0;
}
static int e_fresh(void *p, const uint8_t *in, size_t n) {
    (void)p; size_t l = 0; EchoPredictor ep; echo_predictor_init(&ep);
    uint8_t *o = echo_encode(in, n, &l, &ep);
    echo_predictor_free(&ep);
    free(o);
    return 0;
}

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : "/home/timmy/echo";
    const char *csv = argc > 2 ? argv[2] : "latency.csv";
    FILE *f = fopen(csv, "w");
    if (!f) { perror("csv"); return 1; }
    fprintf(f, "size,payload,variant,median_us,min_us,ns_per_byte\n");
    echo_init_tables();

    static const size_t SIZES[] = {1,8,16,32,64,128,256,512,1024,4096,16384};
    /* two payload classes: tiny_payload pattern + real telemetry slice */
    char tp[1200];
    snprintf(tp, sizeof(tp), "%s/telemetry.txt", dir);
    size_t traw = 0;
    uint8_t *tele = NULL;
    FILE *tf = fopen(tp, "rb");
    if (tf) {
        fseek(tf,0,SEEK_END); long sz=ftell(tf); fseek(tf,0,SEEK_SET);
        tele = malloc((size_t)sz);
        if (fread(tele,1,(size_t)sz,tf) != (size_t)sz) { free(tele); tele=NULL; }
        fclose(tf); traw = (size_t)sz;
    }

    for (int pay = 0; pay < 2; pay++) {
        for (unsigned si = 0; si < sizeof(SIZES)/sizeof(SIZES[0]); si++) {
            size_t n = SIZES[si];
            uint8_t *in = malloc(n);
            if (pay == 0) for (size_t i=0;i<n;i++) in[i]=(uint8_t)((i*37+11)&0xFF);
            else {
                if (!tele || traw < n) { free(in); continue; }
                memcpy(in, tele, n);
            }
            int iters = 40;
            if (n > 64) iters = 12;
            if (n > 1024) iters = 2;

            /* round-trip verification with fresh coder pair */
            EchoPredictor pe, pd; echo_predictor_init(&pe); echo_predictor_init(&pd);
            size_t cl = 0; uint8_t *c = echo_encode(in, n, &cl, &pe);
            size_t dl = 0; uint8_t *d = echo_decode(c, cl, &dl, &pd, n);
            int ok = d && dl == n && memcmp(d, in, n) == 0;
            free(d); free(c); echo_predictor_free(&pe); echo_predictor_free(&pd);

            double mu, mi;
            ECtx ec = { &pe };
            /* persistent Echo predictor (session case) */
            echo_predictor_init(&pe);
            measure(e_reuse, &ec, in, n, iters, &mu, &mi);
            fprintf(f, "%zu,%s,echo_persistent,%.3f,%.3f,%.1f,verified=%d\n",
                    n, pay?"telemetry":"pattern", mu, mi, mu*1000.0/n, ok);
            printf("%7zu %-9s echo_persistent %9.3f us  min %9.3f  ok=%d\n",
                   n, pay?"telemetry":"pattern", mu, mi, ok);
            echo_predictor_free(&pe);
            /* fresh Echo predictor */
            measure(e_fresh, NULL, in, n, iters, &mu, &mi);
            fprintf(f, "%zu,%s,echo_fresh,%.3f,%.3f,%.1f,verified=%d\n",
                    n, pay?"telemetry":"pattern", mu, mi, mu*1000.0/n, ok);
            printf("%7zu %-9s echo_fresh     %9.3f us  min %9.3f\n", n, pay?"telemetry":"pattern", mu, mi);

            for (int li = 0; li < 2; li++) {
                int level = li ? 3 : 1;
                ZCtx zl = { ZSTD_createCCtx(), level };
                ZSTD_CCtx_setParameter(zl.cc, ZSTD_c_compressionLevel, level);
                ZSTD_CCtx_setParameter(zl.cc, ZSTD_c_nbWorkers, 1);
                measure(z_reuse, &zl, in, n, iters, &mu, &mi);
                fprintf(f, "%zu,%s,zstd_L%d_reuse,%.3f,%.3f,%.1f\n",
                        n, pay?"telemetry":"pattern", level, mu, mi, mu*1000.0/n);
                printf("%7zu %-9s zstd_L%d_reuse  %9.3f us  min %9.3f\n",
                       n, pay?"telemetry":"pattern", level, mu, mi);
                ZSTD_freeCCtx(zl.cc);
                ZCtx zf = { NULL, level };
                measure(z_fresh, &zf, in, n, iters, &mu, &mi);
                fprintf(f, "%zu,%s,zstd_L%d_fresh,%.3f,%.3f,%.1f\n",
                        n, pay?"telemetry":"pattern", level, mu, mi, mu*1000.0/n);
                printf("%7zu %-9s zstd_L%d_fresh  %9.3f us  min %9.3f\n",
                       n, pay?"telemetry":"pattern", level, mu, mi);
            }
            free(in);
        }
    }
    free(tele);
    fclose(f);
    return 0;
}
