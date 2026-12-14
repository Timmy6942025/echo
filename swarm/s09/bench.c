/* bench.c - harness for the 4-lane rANS codec. */
#define _POSIX_C_SOURCE 200809L
#include "rans4.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sched.h>

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC_RAW, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

static uint8_t *slurp(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END); long z = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *d = malloc((size_t)z ? (size_t)z : 1);
    if (fread(d, 1, (size_t)z, f) != (size_t)z) exit(1);
    fclose(f);
    *n = (size_t)z;
    return d;
}

static void rt(void)
{
    struct sched_param sp = {.sched_priority = 80};
    (void)sched_setscheduler(0, SCHED_FIFO, &sp);
}

/* median of three values */
static double med3(double a, double b, double c)
{
    if (a > b) { double t = a; a = b; b = t; }
    if (b > c) { double t = b; b = c; c = t; }
    if (a > b) { double t = a; a = b; b = t; }
    return b;
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr,
            "usage: %s enc IN OUT [order] | dec IN OUT | "
            "check IN [order] | speed IN [reps] [order]\n", argv[0]);
        return 1;
    }
    const char *cmd = argv[1];
    int order = (argc > 4 && !strcmp(cmd, "enc")) ? atoi(argv[4]) : 1;
    if (order != 1 && order != 2) order = 1;

    if (!strcmp(cmd, "enc")) {
        size_t n; uint8_t *src = slurp(argv[2], &n);
        size_t cap = rans4_max_compressed(n);
        uint8_t *out = malloc(cap);
        size_t cl = rans4_compress(src, n, out, cap, order);
        if (!cl) { fprintf(stderr, "compress failed\n"); return 1; }
        FILE *f = fopen(argv[3], "wb"); fwrite(out, 1, cl, f); fclose(f);
        printf("%zu\n", cl);
        free(src); free(out);
        return 0;
    }
    if (!strcmp(cmd, "dec")) {
        size_t cl; uint8_t *comp = slurp(argv[2], &cl);
        /* original length is the 4-byte little-endian field at offset 4 */
        uint32_t n = (uint32_t)comp[4] | ((uint32_t)comp[5] << 8) |
                     ((uint32_t)comp[6] << 16) | ((uint32_t)comp[7] << 24);
        uint8_t *out = malloc(n ? n : 1);
        size_t dn = rans4_decompress(comp, cl, out, n);
        if (dn != n) { fprintf(stderr, "decompress failed (%zu != %u)\n", dn, n); return 1; }
        FILE *f = fopen(argv[3], "wb"); fwrite(out, 1, dn, f); fclose(f);
        printf("%zu\n", dn);
        free(comp); free(out);
        return 0;
    }

    size_t n; uint8_t *src = slurp(argv[2], &n);
    size_t cap = rans4_max_compressed(n);
    uint8_t *out = malloc(cap), *out2 = malloc(cap), *dec = malloc(n ? n : 1);
    if (!strcmp(cmd, "check")) {
        size_t cl1 = rans4_compress(src, n, out, cap, order);
        size_t cl2 = rans4_compress(src, n, out2, cap, order);
        int det = (cl1 == cl2 && cl1 && !memcmp(out, out2, cl1));
        size_t dn = cl1 ? rans4_decompress(out, cl1, dec, n) : 0;
        int rt = (dn == n && !memcmp(src, dec, n));
        size_t fd = 0; while (fd < n && src[fd] == dec[fd]) fd++;
        printf("order=%d n=%zu compressed=%zu determinism=%s roundtrip=%s firstdiff=%zu\n",
               order, n, cl1, det ? "EXACT" : "MISMATCH", rt ? "EXACT" : "MISMATCH", fd);
        if (!rt && fd < n) printf("  src[%zu]=%02x dec=%02x ctx(src)=%02x\n", fd, src[fd], dec[fd], fd + 1 < n ? src[fd+1] : 0);
        free(src); free(out); free(out2); free(dec);
        return (det && rt) ? 0 : 1;
    }
    if (!strcmp(cmd, "speed")) {
        int reps = argc > 3 ? atoi(argv[3]) : 5;
        if (reps < 3) reps = 3;
        rt();
        double te[3] = {0}, td[3] = {0};
        size_t cl = 0;
        for (int r = 0; r < reps; r++) {
            double t0 = now();
            cl = rans4_compress(src, n, out, cap, order);
            double t1 = now();
            size_t dn = rans4_decompress(out, cl, dec, n);
            double t2 = now();
            if (dn != n || memcmp(src, dec, n)) {
                fprintf(stderr, "round trip failed at rep %d\n", r);
                return 1;
            }
            if (r == 0 || r == reps / 2 || r == reps - 1) {
                te[0] = te[1]; te[1] = te[2]; te[2] = t1 - t0;
                td[0] = td[1]; td[1] = td[2]; td[2] = t2 - t1;
            }
        }
        double et = med3(te[0], te[1], te[2]);
        double dt = med3(td[0], td[1], td[2]);
        printf("order=%d n=%zu clen=%zu enc_time=%.6f enc_MBps=%.3f "
               "dec_time=%.6f dec_MBps=%.3f\n",
               order, n, cl, et, (double)n / et / 1e6, dt, (double)n / dt / 1e6);
        free(src); free(out); free(out2); free(dec);
        return 0;
    }
    fprintf(stderr, "unknown command %s\n", cmd);
    return 1;
}
