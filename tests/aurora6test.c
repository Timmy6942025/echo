/* Aurora6 codec API test: warm, totlit, compress/decompress_scratch
 * (workspace and fallback paths), compress wrapper, and clean rejection of
 * truncated / bad-flag / small-dst inputs plus a mutation fuzz loop. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <pthread.h>
#include "aurora6.h"

static int fails = 0;
static void check(int cond, const char *name, const char *msg) {
    if (!cond) { printf("FAIL %s: %s\n", name, msg); fails++; }
}

static void fill_text(uint8_t *b, size_t n) {
    const char *p = "the quick brown fox jumps over the lazy dog. ";
    size_t pl = strlen(p);
    for (size_t i = 0; i < n; i++) b[i] = (uint8_t)p[i % pl];
}
static void fill_rep(uint8_t *b, size_t n) { for (size_t i = 0; i < n; i++) b[i] = (uint8_t)(i % 64); }
static void fill_rand(uint8_t *b, size_t n) {
    uint32_t x = 12345;
    for (size_t i = 0; i < n; i++) { x = x * 1103515245u + 12345u; b[i] = (uint8_t)(x >> 16); }
}

static size_t a6_varint_skip(const uint8_t *c, size_t n, size_t pos) {
    while (pos < n && (c[pos] & 0x80)) pos++;
    return pos + 1;
}
static void one_fn(const uint8_t *src, size_t n, const char *name, int ext) {
    size_t bound = aurora6_compressBound(n);
    uint8_t *comp = (uint8_t *)malloc(bound);
    uint8_t *out = (uint8_t *)malloc(n ? n : 1);
    uint8_t *scratch = (uint8_t *)malloc(AURORA6_SCRATCH_TABLES + n + 64);
    check(comp && out && scratch, name, "alloc");
    if (!comp || !out || !scratch) { free(comp); free(out); free(scratch); return; }
    size_t cl = ext ? aurora6_compress_x(src, n, comp, bound)
                    : aurora6_compress(src, n, comp, bound);
    if (n == 0) {
        check(cl == 0, name, "empty compress returns 0");
        free(comp); free(out); free(scratch); return;
    }
    check(cl > 0, name, "compress");
    if (!cl) { free(comp); free(out); free(scratch); return; }
    size_t tl = aurora6_totlit(comp, cl);
    check(tl <= n, name, "totlit <= n");
    size_t scap = tl + 32 + AURORA6_SCRATCH_TABLES;
    check(scap <= AURORA6_SCRATCH_TABLES + n + 64, name, "scratch fits");
    size_t sn = aurora6_scratch_need(comp, cl);
    check(sn > 0 && sn <= scap, name, "scratch_need fits");
    size_t r;
    memset(out, 0xAA, n ? n : 1);
    r = aurora6_decompress_scratch(comp, cl, out, n, scratch, scap);
    check(r == n && strcmp(aurora6_error(), "ok") == 0 && (n == 0 || memcmp(out, src, n) == 0),
          name, "scratch decode");
    memset(out, 0x55, n ? n : 1);
    r = aurora6_decompress_scratch(comp, cl, out, n, NULL, 0);
    check(r == n && strcmp(aurora6_error(), "ok") == 0 && (n == 0 || memcmp(out, src, n) == 0),
          name, "fallback decode");
    memset(out, 0x33, n ? n : 1);
    r = aurora6_decompress(comp, cl, out, n);
    check(r == n && strcmp(aurora6_error(), "ok") == 0 && (n == 0 || memcmp(out, src, n) == 0),
          name, "wrapper decode");
    memset(out, 0x77, n ? n : 1);
    r = aurora6_decompress_scratch(comp, cl, out, n, scratch, 16);
    check(r == n && strcmp(aurora6_error(), "ok") == 0 && (n == 0 || memcmp(out, src, n) == 0),
          name, "small scratch fallback");
    if (n > 0) {
        r = aurora6_decompress_scratch(comp, cl, out, n - 1, scratch, scap);
        check(r == 0 && strcmp(aurora6_error(), "ok") != 0, name, "small dst rejected");
    }
    if (cl > 2) {
        r = aurora6_decompress_scratch(comp, cl / 2, out, n, scratch, scap);
        check(r == 0 || (r == n && memcmp(out, src, n) == 0), name, "truncated rejected");
    }
    comp[0] ^= 0xFF;
    r = aurora6_decompress_scratch(comp, cl, out, n, scratch, scap);
    check(r == 0 && strcmp(aurora6_error(), "ok") != 0, name, "bad flags rejected");
    comp[0] ^= 0xFF;
    if (ext) {
        check((comp[0] & 0x80) != 0, name, "ext flag set");
        size_t lp = 1;
        for (int k = 0; k < 3; k++) lp = a6_varint_skip(comp, cl, lp);
        check(lp < cl, name, "litflags present");
        if (lp < cl) {
            uint8_t lf = comp[lp];
            check((lf & 0xF0) == 0 && (lf & 3) != 3 && ((lf >> 2) & 3) != 3, name, "litflags valid");
            comp[lp] = (uint8_t)(lf | 0x10);
            r = aurora6_decompress_scratch(comp, cl, out, n, scratch, scap);
            check(r == 0 && strcmp(aurora6_error(), "ok") != 0, name, "3-stream flag rejected");
            comp[lp] = (uint8_t)((lf & 0xFC) | 3);
            r = aurora6_decompress_scratch(comp, cl, out, n, scratch, scap);
            check(r == 0 && strcmp(aurora6_error(), "ok") != 0, name, "bad bm_mode rejected");
            comp[lp] = (uint8_t)((lf & 0xF3) | 0x0C);
            r = aurora6_decompress_scratch(comp, cl, out, n, scratch, scap);
            check(r == 0 && strcmp(aurora6_error(), "ok") != 0, name, "bad pair_var rejected");
            comp[lp] = lf;
        }
    }
    /* Mutation fuzz: single-byte flips must never crash or write past the
     * output; a successful decode must return exactly n bytes. */
    uint32_t x = 987654321u;
    for (int it = 0; it < 200 && cl > 1; it++) {
        x = x * 1664525u + 1013904223u;
        size_t pos = (size_t)(x % cl);
        comp[pos] ^= (uint8_t)(1u << ((x >> 24) & 7));
        memset(out, 0xCC, n ? n : 1);
        r = aurora6_decompress_scratch(comp, cl, out, n, scratch, scap);
        check(r == 0 || r == n, name, "fuzz length");
        comp[pos] ^= (uint8_t)(1u << ((x >> 24) & 7));
    }
    free(comp); free(out); free(scratch);
}
static void one(const uint8_t *src, size_t n, const char *name) { one_fn(src, n, name, 0); }
static void one_x(const uint8_t *src, size_t n, const char *name) { one_fn(src, n, name, 1); }

typedef struct {
    const uint8_t *comp;
    size_t cl;
    const uint8_t *src;
    size_t n;
    int ok;
} ConcArg;

static void *conc_worker(void *p) {
    ConcArg *a = (ConcArg *)p;
    uint8_t *out = (uint8_t *)malloc(a->n ? a->n : 1);
    if (!out) { a->ok = 0; return NULL; }
    size_t r = aurora6_decompress(a->comp, a->cl, out, a->n);
    a->ok = (r == a->n && strcmp(aurora6_error(), "ok") == 0 &&
             (a->n == 0 || memcmp(out, a->src, a->n) == 0));
    free(out);
    return NULL;
}

static void concurrent_test(void) {
    size_t n = 10000;
    uint8_t *src = (uint8_t *)malloc(n);
    uint8_t *comp = (uint8_t *)malloc(aurora6_compressBound(n));
    if (!src || !comp) { check(0, "concurrent", "alloc"); free(src); free(comp); return; }
    fill_text(src, n);
    size_t cl = aurora6_compress(src, n, comp, aurora6_compressBound(n));
    check(cl > 0, "concurrent", "compress");
    if (cl) {
        pthread_t th[4];
        ConcArg args[4];
        for (int i = 0; i < 4; i++) {
            args[i].comp = comp; args[i].cl = cl; args[i].src = src;
            args[i].n = n; args[i].ok = 0;
        }
        for (int i = 0; i < 4; i++) pthread_create(&th[i], NULL, conc_worker, &args[i]);
        for (int i = 0; i < 4; i++) pthread_join(th[i], NULL);
        for (int i = 0; i < 4; i++) check(args[i].ok, "concurrent", "parallel decode");
    }
    free(src); free(comp);
}

int main(void) {
    aurora6_warm();
    concurrent_test();
    check(aurora6_totlit((const uint8_t *)"not a6", 6) == 0, "non-a6", "totlit 0");
    uint8_t *buf = (uint8_t *)malloc(200000);
    if (!buf) { printf("FAIL alloc\n"); return 1; }
    buf[0] = 0;
    fill_text(buf, 0); one(buf, 0, "empty");
    fill_text(buf, 1); one(buf, 1, "1B");
    fill_text(buf, 5); one(buf, 5, "5B");
    fill_text(buf, 6); one(buf, 6, "6B");
    fill_text(buf, 7); one(buf, 7, "7B");
    fill_text(buf, 15); one(buf, 15, "15B");
    fill_text(buf, 16); one(buf, 16, "16B");
    fill_text(buf, 31); one(buf, 31, "31B");
    fill_text(buf, 32); one(buf, 32, "32B");
    fill_text(buf, 33); one(buf, 33, "33B");
    fill_text(buf, 63); one(buf, 63, "63B");
    fill_text(buf, 64); one(buf, 64, "64B");
    fill_text(buf, 100); one(buf, 100, "100B");
    fill_text(buf, 1000); one(buf, 1000, "1KB text");
    fill_text(buf, 10000); one(buf, 10000, "10KB text");
    fill_rep(buf, 1000); one(buf, 1000, "1KB rep");
    fill_rep(buf, 50000); one(buf, 50000, "50KB rep");
    fill_rand(buf, 1000); one(buf, 1000, "1KB rand");
    fill_rand(buf, 20000); one(buf, 20000, "20KB rand");
    for (size_t i = 0; i < 4000; i++) buf[i] = (uint8_t)((i * 37 + (i >> 5)) & 0xFF);
    one(buf, 4000, "4KB mixed");
    fill_text(buf, 1); one_x(buf, 1, "x 1B");
    fill_text(buf, 5); one_x(buf, 5, "x 5B");
    fill_text(buf, 6); one_x(buf, 6, "x 6B");
    fill_text(buf, 16); one_x(buf, 16, "x 16B");
    fill_text(buf, 64); one_x(buf, 64, "x 64B");
    fill_text(buf, 1000); one_x(buf, 1000, "x 1KB text");
    fill_text(buf, 10000); one_x(buf, 10000, "x 10KB text");
    fill_rep(buf, 1000); one_x(buf, 1000, "x 1KB rep");
    fill_rep(buf, 50000); one_x(buf, 50000, "x 50KB rep");
    fill_rand(buf, 1000); one_x(buf, 1000, "x 1KB rand");
    fill_rand(buf, 20000); one_x(buf, 20000, "x 20KB rand");
    for (size_t i = 0; i < 4000; i++) buf[i] = (uint8_t)((i * 37 + (i >> 5)) & 0xFF);
    one_x(buf, 4000, "x 4KB mixed");
    free(buf);
    if (fails) { printf("aurora6test: %d failures\n", fails); return 1; }
    printf("aurora6test: ok\n");
    return 0;
}
