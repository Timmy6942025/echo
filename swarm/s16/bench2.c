/* A/B benchmark: links baseline and optimized FLZ into one process.
 * usage: bench2 FILE REPS PROFILE(lz|lzs|default) [OUT_BASE] [OUT_OPT]
 */
#define _POSIX_C_SOURCE 200809L
#include "fastlz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* baseline entry points renamed at compile time */
size_t base_compress(const uint8_t *, size_t, uint8_t *, size_t, const FLZParams *);
size_t base_decompress(const uint8_t *, size_t, uint8_t *, size_t);
void base_defaults(FLZParams *);
const char *base_error(void);
size_t base_compressBound(size_t);

static uint8_t *read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = malloc(n ? (size_t)n : 1);
    if (!buf) abort();
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) { perror("fread"); exit(1); }
    fclose(f);
    *len = (size_t)n;
    return buf;
}
static void write_file(const char *path, const uint8_t *buf, size_t len) {
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); exit(1); }
    if (fwrite(buf, 1, len, f) != len) { perror("fwrite"); exit(1); }
    fclose(f);
}
/* CPU time: immune to the host being oversubscribed by other agents. */
static double now_ms(void) {
    return (double)clock() * (1000.0 / CLOCKS_PER_SEC);
}
static int cmpd(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

int main(int argc, char **argv) {
    if (argc < 4) { fprintf(stderr, "usage: bench2 FILE REPS PROFILE [OUT_BASE] [OUT_OPT]\n"); return 2; }
    const char *path = argv[1];
    int reps = atoi(argv[2]);
    const char *prof = argv[3];
    if (reps < 1) reps = 1;
    size_t n;
    uint8_t *in = read_file(path, &n);
    FLZParams p, pb;
    FLZ_defaults(&p);
    base_defaults(&pb);
    if (!strcmp(prof, "lz")) {
        p.hashBits=11; p.candidates=4; p.minMatch=5; p.lazy=2; p.reps=8;
        p.insLimit=4; p.hashBytes=8; p.ofExact=2;
    } else if (!strcmp(prof, "lzs")) {
        /* defaults */
    } else if (strcmp(prof, "default")) {
        fprintf(stderr, "bad profile\n"); return 2;
    }
    memcpy(&pb, &p, sizeof(p));
    size_t cap = FLZ_compressBound(n);
    uint8_t *ob = malloc(cap), *oo = malloc(cap), *dec = malloc(n + 1);
    double *tb = malloc((size_t)reps * sizeof(double));
    double *to = malloc((size_t)reps * sizeof(double));
    size_t cb = 0, co = 0;
    for (int r = 0; r < reps; r++) {
        double t0, t1, dl;
        if (r & 1) {
            t0 = now_ms();
            dl = FLZ_compress(in, n, oo, cap, &p);
            to[r] = now_ms() - t0;
            if (!dl || FLZ_decompress(oo, dl, dec, n) != n || memcmp(in, dec, n)) {
                { size_t dd = dl ? FLZ_decompress(oo, dl, dec, n) : 0;
                  fprintf(stderr, "OPT FAIL %s rep %d dl=%zu dd=%zu err=%s\n",
                          path, r, dl, dd, FLZ_error()); }
                return 1;
            }
            co = dl;
            t0 = now_ms();
            dl = base_compress(in, n, ob, cap, &pb);
            tb[r] = now_ms() - t0;
            if (!dl || base_decompress(ob, dl, dec, n) != n || memcmp(in, dec, n)) {
                fprintf(stderr, "BASE FAIL %s rep %d\n", path, r); return 1;
            }
            cb = dl;
        } else {
            t0 = now_ms();
            dl = base_compress(in, n, ob, cap, &pb);
            tb[r] = now_ms() - t0;
            if (!dl || base_decompress(ob, dl, dec, n) != n || memcmp(in, dec, n)) {
                fprintf(stderr, "BASE FAIL %s rep %d\n", path, r); return 1;
            }
            cb = dl;
            t0 = now_ms();
            dl = FLZ_compress(in, n, oo, cap, &p);
            to[r] = now_ms() - t0;
            if (!dl || FLZ_decompress(oo, dl, dec, n) != n || memcmp(in, dec, n)) {
                { size_t dd = dl ? FLZ_decompress(oo, dl, dec, n) : 0;
                  fprintf(stderr, "OPT FAIL %s rep %d dl=%zu dd=%zu err=%s\n",
                          path, r, dl, dd, FLZ_error()); }
                return 1;
            }
            co = dl;
        }
        if (cb != co || memcmp(ob, oo, cb)) {
            fprintf(stderr, "MISMATCH %s %s rep %d: cb=%zu co=%zu\n", path, prof, r, cb, co);
            return 1;
        }
    }
    qsort(tb, (size_t)reps, sizeof(double), cmpd);
    qsort(to, (size_t)reps, sizeof(double), cmpd);
    double mb = tb[0], mo = to[0];
    double medb = tb[reps/2], medo = to[reps/2];
    if (argc > 4) write_file(argv[4], ob, cb);
    if (argc > 5) write_file(argv[5], oo, co);
    printf("%-14s %-4s n=%zu clen=%zu base_min=%.3f opt_min=%.3f speedup_min=%.3f "
           "base_med=%.3f opt_med=%.3f speedup_med=%.3f\n",
           path, prof, n, co, mb, mo, mb/mo, medb, medo, medb/medo);
    free(in); free(ob); free(oo); free(dec); free(tb); free(to);
    return 0;
}
