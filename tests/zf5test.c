/* ZF5 decoder API test: ZF5_warm, ZF5_totlit, ZF5_decompress_scratch
 * (workspace and fallback paths), ZF5_decompress wrapper, and clean
 * rejection of truncated / bad-magic / small-dst inputs. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "zf5.h"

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

static void one(const uint8_t *src, size_t n, const char *name) {
    size_t bound = ZF5_compressBound(n);
    uint8_t *comp = (uint8_t *)malloc(bound);
    uint8_t *out = (uint8_t *)malloc(n ? n : 1);
    uint8_t *scratch = (uint8_t *)malloc(ZF5_SCRATCH_TABLES + n + 64);
    check(comp && out && scratch, name, "alloc");
    if (!comp || !out || !scratch) { free(comp); free(out); free(scratch); return; }
    size_t cl = ZF5_compress(src, n, comp, bound);
    check(cl > 0, name, "compress");
    if (!cl) { free(comp); free(out); free(scratch); return; }
    size_t tl = ZF5_totlit(comp, cl);
    check(tl <= n, name, "totlit <= n");
    size_t scap = tl + 32 + ZF5_SCRATCH_TABLES;
    check(scap <= ZF5_SCRATCH_TABLES + n + 64, name, "scratch fits");
    size_t r;
    memset(out, 0xAA, n ? n : 1);
    r = ZF5_decompress_scratch(comp, cl, out, n, scratch, scap);
    check(r == n && strcmp(ZF5_error(), "ok") == 0 && (n == 0 || memcmp(out, src, n) == 0),
          name, "scratch decode");
    memset(out, 0x55, n ? n : 1);
    r = ZF5_decompress_scratch(comp, cl, out, n, NULL, 0);
    check(r == n && strcmp(ZF5_error(), "ok") == 0 && (n == 0 || memcmp(out, src, n) == 0),
          name, "fallback decode");
    memset(out, 0x33, n ? n : 1);
    r = ZF5_decompress(comp, cl, out, n);
    check(r == n && strcmp(ZF5_error(), "ok") == 0 && (n == 0 || memcmp(out, src, n) == 0),
          name, "wrapper decode");
    memset(out, 0x77, n ? n : 1);
    r = ZF5_decompress_scratch(comp, cl, out, n, scratch, 16);
    check(r == n && strcmp(ZF5_error(), "ok") == 0 && (n == 0 || memcmp(out, src, n) == 0),
          name, "small scratch fallback");
    if (n > 0) {
        r = ZF5_decompress_scratch(comp, cl, out, n - 1, scratch, scap);
        check(r == 0 && strcmp(ZF5_error(), "ok") != 0, name, "small dst rejected");
    }
    if (cl > 1) {
        r = ZF5_decompress_scratch(comp, cl - 1, out, n, scratch, scap);
        check(r == 0 && strcmp(ZF5_error(), "ok") != 0, name, "truncated rejected");
    }
    comp[0] ^= 0xFF;
    r = ZF5_decompress_scratch(comp, cl, out, n, scratch, scap);
    check(r == 0 && strcmp(ZF5_error(), "ok") != 0, name, "bad magic rejected");
    comp[0] ^= 0xFF;
    free(comp); free(out); free(scratch);
}

int main(void) {
    ZF5_warm();
    check(ZF5_totlit((const uint8_t *)"not zf5", 7) == 0, "non-zf5", "totlit 0");
    uint8_t *buf = (uint8_t *)malloc(200000);
    if (!buf) { printf("FAIL alloc\n"); return 1; }
    buf[0] = 0;
    fill_text(buf, 0); one(buf, 0, "empty");
    fill_text(buf, 1); one(buf, 1, "1B");
    fill_text(buf, 5); one(buf, 5, "5B");
    fill_text(buf, 6); one(buf, 6, "6B");
    fill_text(buf, 24); one(buf, 24, "24B");
    fill_text(buf, 4096); one(buf, 4096, "text 4K");
    fill_rep(buf, 6400); one(buf, 6400, "rep 6400");
    fill_rand(buf, 5000); one(buf, 5000, "rand 5000");
    fill_text(buf, 200000); one(buf, 200000, "text 200K");
    free(buf);
    if (fails) { printf("zf5test: %d failures\n", fails); return 1; }
    printf("zf5test passed\n");
    return 0;
}
