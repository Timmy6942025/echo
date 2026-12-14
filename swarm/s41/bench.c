/* FastLZ hashBits x hashBytes sweep harness.
 *
 * Agent 41.  All work in swarm/s41; core sources are only read/copied, never
 * edited.  Uses a verbatim copy of /home/timmy/echo/fastlz.c.
 *
 * Usage: ./bench ITERS REPS FILE...
 *
 * For every (hashBits=10..18, hashBytes=4|8) configuration and every input:
 *   - compress once (exact size)
 *   - decompress and memcmp against the original (round-trip verification)
 *   - time ITERS compress calls, REPS times; report best CPU and wall time
 *
 * Output is TSV on stdout:
 *   hashBits  hashBytes  file  raw_bytes  c_bytes  best_cpu_s  best_wall_s  roundtrip
 *
 * CPU time (CLOCK_PROCESS_CPUTIME_ID) is the primary speed metric because the
 * swarm host is heavily oversubscribed; best-of-REPS removes scheduler noise.
 */
#define _POSIX_C_SOURCE 200809L
#include "fastlz.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double clock_s(clockid_t id) {
    struct timespec ts;
    if (clock_gettime(id, &ts)) { perror("clock_gettime"); exit(1); }
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static uint8_t *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(1); }
    if (fseek(f, 0, SEEK_END)) { perror("fseek end"); exit(1); }
    long sz = ftell(f);
    if (sz < 0 || fseek(f, 0, SEEK_SET)) { perror("ftell/rewind"); exit(1); }
    uint8_t *p = (uint8_t *)malloc((size_t)sz ? (size_t)sz : 1);
    if (!p) { perror("malloc input"); exit(1); }
    if (fread(p, 1, (size_t)sz, f) != (size_t)sz) { perror("fread"); exit(1); }
    fclose(f);
    *n = (size_t)sz;
    return p;
}

int main(int argc, char **argv) {
    if (argc < 4) {
        fprintf(stderr, "usage: %s ITERS REPS FILE...\n", argv[0]);
        return 2;
    }
    int iters = atoi(argv[1]);
    int reps = atoi(argv[2]);
    if (iters < 1) iters = 1;
    if (reps < 1) reps = 1;
    int nfiles = argc - 3;
    const char **names = (const char **)malloc((size_t)nfiles * sizeof(*names));
    uint8_t **src = (uint8_t **)malloc((size_t)nfiles * sizeof(*src));
    size_t *raw = (size_t *)malloc((size_t)nfiles * sizeof(*raw));
    if (!names || !src || !raw) { perror("malloc file list"); return 1; }
    for (int i = 0; i < nfiles; i++) {
        names[i] = argv[3 + i];
        src[i] = slurp(names[i], &raw[i]);
    }

    printf("# hashBits\thashBytes\tfile\traw\tcompressed\tbest_cpu_s\tbest_wall_s\troundtrip\n");
    for (int hb = 10; hb <= 18; hb++) {
        for (int hbytes = 4; hbytes <= 8; hbytes += 4) {
            FLZParams p;
            FLZ_defaults(&p);           /* all other params exactly at defaults */
            p.hashBits = hb;
            p.hashBytes = hbytes;
            for (int i = 0; i < nfiles; i++) {
                size_t cap = FLZ_compressBound(raw[i]);
                uint8_t *dst = (uint8_t *)malloc(cap + 64);
                uint8_t *dec = (uint8_t *)malloc(raw[i] + 64);
                if (!dst || !dec) { perror("malloc buffers"); return 1; }

                size_t cs = FLZ_compress(src[i], raw[i], dst, cap, &p);
                if (!cs) {
                    fprintf(stderr, "%s hb=%d hb8=%d: compress failed: %s\n",
                            names[i], hb, hbytes, FLZ_error());
                    printf("%d\t%d\t%s\t%zu\t0\t0\t0\tFAIL_COMPRESS\n",
                           hb, hbytes, names[i], raw[i]);
                    free(dst); free(dec);
                    continue;
                }
                size_t ds = FLZ_decompress(dst, cs, dec, raw[i] + 64);
                const char *rt = (ds == raw[i] && !memcmp(dec, src[i], raw[i]))
                                 ? "OK" : "FAIL_ROUNDTRIP";
                if (ds != raw[i] || memcmp(dec, src[i], raw[i])) {
                    fprintf(stderr, "%s hb=%d hb8=%d: ROUNDTRIP FAIL ds=%zu raw=%zu err=%s\n",
                            names[i], hb, hbytes, ds, raw[i], FLZ_error());
                }

                double best_cpu = 1e30, best_wall = 1e30;
                for (int r = 0; r < reps; r++) {
                    double c0 = clock_s(CLOCK_PROCESS_CPUTIME_ID);
                    double w0 = clock_s(CLOCK_MONOTONIC);
                    for (int k = 0; k < iters; k++) {
                        size_t x = FLZ_compress(src[i], raw[i], dst, cap, &p);
                        if (!x) { fprintf(stderr, "timed compress failed\n"); return 1; }
                    }
                    double c1 = clock_s(CLOCK_PROCESS_CPUTIME_ID);
                    double w1 = clock_s(CLOCK_MONOTONIC);
                    double ct = (c1 - c0) / iters;
                    double wt = (w1 - w0) / iters;
                    if (ct < best_cpu) best_cpu = ct;
                    if (wt < best_wall) best_wall = wt;
                }
                printf("%d\t%d\t%s\t%zu\t%zu\t%.9f\t%.9f\t%s\n",
                       hb, hbytes, names[i], raw[i], cs, best_cpu, best_wall, rt);
                fflush(stdout);
                free(dst); free(dec);
            }
        }
    }
    for (int i = 0; i < nfiles; i++) free(src[i]);
    free(names); free(src); free(raw);
    return 0;
}
