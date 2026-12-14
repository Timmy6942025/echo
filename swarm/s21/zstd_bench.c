/* Agent 21 — fair, most-favorable-to-zstd in-process baseline.
 * Compiles against system libzstd.so.1 (declared in zstd_min.h).
 * Usage: ./zstd_bench <corpus_dir> <out.csv>
 */
#define _POSIX_C_SOURCE 200809L
#include "zstd_min.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>

static const char *CORPORA[10] = {
    "telemetry.txt", "tele2.txt", "logs.txt", "json.txt", "csv.txt",
    "text.txt", "source.txt", "english.txt", "binary.bin", "random.bin"
};
static const int LEVELS[4] = {1, 3, 9, 19};
static const int WORKERS[2] = {1, 4};
static const size_t DICT_CAPS[3] = {1024, 4096, 16384};

static double now_s(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static uint8_t *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)sz + 1);
    if (fread(b, 1, (size_t)sz, f) != (size_t)sz) { fclose(f); free(b); return NULL; }
    fclose(f);
    b[sz] = 0;
    *n = (size_t)sz;
    return b;
}

/* Build sample set: line-based when the file is line-oriented (>=20 newlines),
 * otherwise equal fixed-size chunks. Used for ZDICT training. */
static void build_samples(const uint8_t *src, size_t n,
                          uint8_t **sbuf, size_t **ssizes, unsigned *n_samples) {
    size_t nl = 0;
    for (size_t i = 0; i < n; i++) if (src[i] == '\n') nl++;
    if (nl >= 20) {
        uint8_t *packed = malloc(n + 1);
        size_t *sz = malloc(sizeof(size_t) * (nl + 2));
        unsigned k = 0;
        size_t off = 0, start = 0;
        for (size_t i = 0; i < n; i++) {
            if (src[i] == '\n') {
                size_t len = i + 1 - start;
                if (len > 1) {
                    memcpy(packed + off, src + start, len);
                    sz[k++] = len;
                    off += len;
                }
                start = i + 1;
            }
        }
        *sbuf = packed;
        *ssizes = sz;
        *n_samples = k;
    } else {
        unsigned ns = 200;
        if (ns > n) ns = (unsigned)n;
        uint8_t *buf = malloc(n + 1);
        size_t *sz = malloc(sizeof(size_t) * ns);
        memcpy(buf, src, n);
        size_t chunk = n / ns, rem = n % ns;
        size_t off = 0;
        for (unsigned i = 0; i < ns; i++) {
            sz[i] = chunk + (i < rem ? 1 : 0);
            off += sz[i];
        }
        *sbuf = buf;
        *ssizes = sz;
        *n_samples = ns;
    }
}

static double median(double *v, int n) {
    for (int i = 0; i < n; i++)
        for (int j = i + 1; j < n; j++)
            if (v[j] < v[i]) { double t = v[i]; v[i] = v[j]; v[j] = t; }
    return v[n / 2];
}

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : "/home/timmy/echo";
    const char *csvpath = argc > 2 ? argv[2] : "zstd_bench.csv";
    FILE *csv = fopen(csvpath, "w");
    if (!csv) { perror("fopen csv"); return 1; }
    fprintf(csv, "corpus,raw_bytes,level,workers,dict_bytes,compressed_bytes,"
                "total_bytes_with_dict,mb_per_s_median,mb_per_s_max,size_verified,roundtrip_ok\n");
    fflush(csv);

    for (int c = 0; c < 10; c++) {
        char path[1024];
        snprintf(path, sizeof(path), "%s/%s", dir, CORPORA[c]);
        size_t raw = 0;
        uint8_t *src = slurp(path, &raw);
        if (!src) { fprintf(stderr, "skip %s\n", path); continue; }

        /* train dictionaries (in-sample, best case for zstd) */
        uint8_t *samples; size_t *ssizes; unsigned ns;
        build_samples(src, raw, &samples, &ssizes, &ns);
        uint8_t *dicts[3] = {NULL, NULL, NULL};
        size_t dictsz[3] = {0, 0, 0};
        for (int d = 0; d < 3; d++) {
            dicts[d] = malloc(DICT_CAPS[d]);
            size_t r = ZDICT_trainFromBuffer(dicts[d], DICT_CAPS[d], samples, ssizes, ns);
            if (ZDICT_isError(r)) {
                fprintf(stderr, "  dict %zu for %s failed: %s\n",
                        DICT_CAPS[d], CORPORA[c], ZDICT_getErrorName(r));
                free(dicts[d]); dicts[d] = NULL; dictsz[d] = 0;
            } else dictsz[d] = r;
        }
        free(samples); free(ssizes);

        size_t bound = ZSTD_compressBound(raw) + 1024;
        uint8_t *dst = malloc(bound);
        uint8_t *back = malloc(raw + 1024);
        ZSTD_DCtx *dc = ZSTD_createDCtx();

        fprintf(stderr, "== %s raw=%zu samples=%u dicts=%zu/%zu/%zu ==\n",
                CORPORA[c], raw, ns, dictsz[0], dictsz[1], dictsz[2]);

        for (int di = -1; di < 3; di++) {
            for (int li = 0; li < 4; li++) {
                for (int wi = 0; wi < 2; wi++) {
                    int level = LEVELS[li], workers = WORKERS[wi];
                    ZSTD_CCtx *cc = ZSTD_createCCtx();
                    ZSTD_CDict *cd = NULL;
                    ZSTD_DDict *dd = NULL;
                    if (workers == 4)
                        ZSTD_CCtx_setParameter(cc, ZSTD_c_nbWorkers, 4);
                    if (di >= 0 && dicts[di]) {
                        cd = ZSTD_createCDict(dicts[di], dictsz[di], level);
                        dd = ZSTD_createDDict(dicts[di], dictsz[di]);
                        if (cd) ZSTD_CCtx_refCDict(cc, cd);
                        if (dd) ZSTD_DCtx_refDDict(dc, dd);
                    } else {
                        ZSTD_CCtx_setParameter(cc, ZSTD_c_compressionLevel, level);
                    }

                    size_t clen = ZSTD_compress2(cc, dst, bound, src, raw);
                    int ok = 0, szstable = 1;
                    if (!ZSTD_isError(clen)) {
                        size_t dl = ZSTD_decompressDCtx(dc, back, raw + 1024, dst, clen);
                        ok = (!ZSTD_isError(dl) && dl == raw && memcmp(back, src, raw) == 0);
                    } else {
                        fprintf(stderr, "compress error %s L%d T%d\n",
                                ZSTD_getErrorName(clen), level, workers);
                    }

                    /* warm up */
                    for (int r = 0; r < 2; r++) {
                        size_t x = ZSTD_compress2(cc, dst, bound, src, raw);
                        if (ZSTD_isError(x) || x != clen) szstable = 0;
                    }
                    /* time one call, then pick reps to keep each trial ~0.12 s */
                    double t0 = now_s();
                    ZSTD_compress2(cc, dst, bound, src, raw);
                    double t1 = now_s();
                    double tone = t1 - t0;
                    if (tone < 1e-6) tone = 1e-6;
                    int reps = (int)(0.06 / tone);
                    if (reps < 1) reps = 1;
                    if (reps > 20) reps = 20;
                    double trials[2];
                    for (int t = 0; t < 2; t++) {
                        double a = now_s();
                        for (int r = 0; r < reps; r++) {
                            size_t x = ZSTD_compress2(cc, dst, bound, src, raw);
                            if (ZSTD_isError(x) || x != clen) szstable = 0;
                        }
                        double b = now_s();
                        trials[t] = (double)raw * reps / (b - a) / 1e6;
                    }
                    double mb = (trials[0] + trials[1]) / 2.0;
                    double mx = trials[0] > trials[1] ? trials[0] : trials[1];
                    size_t dsz = (di >= 0) ? dictsz[di] : 0;
                    fprintf(csv, "%s,%zu,%d,%d,%zu,%zu,%zu,%.3f,%.3f,%d,%d\n",
                            CORPORA[c], raw, level, workers, dsz, clen,
                            clen + dsz, mb, mx, szstable, ok);
                    fflush(csv);
                    fprintf(stderr, "  L%-2d T%-2d dict=%-5zu size=%-8zu total=%-8zu %8.2f MB/s (max %8.2f) ok=%d\n",
                            level, workers, dsz, clen, clen + dsz, mb, mx, ok);
                    if (cd) ZSTD_freeCDict(cd);
                    if (dd) ZSTD_freeDDict(dd);
                    ZSTD_freeCCtx(cc);
                }
            }
        }
        ZSTD_freeDCtx(dc);
        free(dst); free(back);
        for (int d = 0; d < 3; d++) free(dicts[d]);
        free(src);
    }
    fclose(csv);
    return 0;
}
