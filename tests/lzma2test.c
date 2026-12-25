/* lzma2 codec API test: roundtrip on several patterns, rejection of
 * truncated / corrupted headers and payloads, a mutation fuzz loop, and
 * concurrent encode/decode from several threads. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <pthread.h>
#include "lzma2.h"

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
static void fill_mixed(uint8_t *b, size_t n) {
    uint32_t x = 987654321u;
    for (size_t i = 0; i < n; i++) {
        x = x * 1664525u + 1013904223u;
        if ((x >> 24) < 96) b[i] = (uint8_t)(x >> 8);
        else if ((x >> 24) < 160) b[i] = (uint8_t)('a' + ((x >> 8) % 26));
        else b[i] = (uint8_t)(i & 15);
    }
}

static void one(const uint8_t *src, size_t n, const char *name) {
    size_t bound = lzma2_compress_bound(n);
    uint8_t *comp = malloc(bound ? bound : 1);
    uint8_t *out = malloc(n ? n : 1);
    check(comp && out, name, "alloc");
    if (!comp || !out) { free(comp); free(out); return; }
    size_t cl = lzma2_encode(src, n, comp, bound);
    if (n == 0) {
        check(cl == 0, name, "empty encode returns 0");
        check(lzma2_decode(comp, 0, out, 0) == 0, name, "empty decode returns 0");
        free(comp); free(out); return;
    }
    check(cl > 0 && cl <= bound, name, "encode");
    if (!cl) { free(comp); free(out); return; }
    memset(out, 0xAA, n);
    size_t dl = lzma2_decode(comp, cl, out, n);
    check(dl == n && memcmp(out, src, n) == 0, name, "roundtrip");
    /* wrong output size rejected */
    if (n > 1) check(lzma2_decode(comp, cl, out, n - 1) == (size_t)-1, name, "short dst rejected");
    check(lzma2_decode(comp, cl, out, n + 1) == (size_t)-1, name, "long dst rejected");
    /* truncations rejected */
    for (size_t t = 0; t < cl; t += (cl > 64 ? cl / 32 : 1)) {
        size_t r = lzma2_decode(comp, t, out, n);
        check(r == (size_t)-1, name, "truncated rejected");
    }
    check(lzma2_decode(comp, cl - 1, out, n) == (size_t)-1, name, "truncated-1 rejected");
    /* header mutations rejected */
    uint8_t *bad = malloc(cl);
    memcpy(bad, comp, cl);
    bad[0] ^= 0xFF;
    check(lzma2_decode(bad, cl, out, n) == (size_t)-1, name, "bad version rejected");
    memcpy(bad, comp, cl);
    bad[1] = 0;
    check(lzma2_decode(bad, cl, out, n) == (size_t)-1, name, "bad kp rejected");
    memcpy(bad, comp, cl);
    bad[2] = 0;
    check(lzma2_decode(bad, cl, out, n) == (size_t)-1, name, "bad km rejected");
    memcpy(bad, comp, cl);
    bad[3] = 0x7F;
    check(lzma2_decode(bad, cl, out, n) == (size_t)-1, name, "bad flags rejected");
    memcpy(bad, comp, cl);
    bad[5] = 1;
    check(lzma2_decode(bad, cl, out, n) == (size_t)-1, name, "bad reserved rejected");
    memcpy(bad, comp, cl);
    bad[4] ^= 1;
    check(lzma2_decode(bad, cl, out, n) == (size_t)-1, name, "bad adaptive flag rejected");
    memcpy(bad, comp, cl);
    bad[8] = 0xFF; bad[9] = 0xFF; bad[10] = 0xFF; bad[11] = 0x7F;
    check(lzma2_decode(bad, cl, out, n) == (size_t)-1, name, "bad raw_len rejected");
    memcpy(bad, comp, cl);
    bad[12] = 0xFF; bad[13] = 0xFF; bad[14] = 0xFF; bad[15] = 0x7F;
    check(lzma2_decode(bad, cl, out, n) == (size_t)-1, name, "bad table_ulen rejected");
    memcpy(bad, comp, cl);
    bad[16] ^= 1;
    check(lzma2_decode(bad, cl, out, n) == (size_t)-1, name, "bad table_clen rejected");
    memcpy(bad, comp, cl);
    bad[20] ^= 1;
    check(lzma2_decode(bad, cl, out, n) == (size_t)-1, name, "bad stream len rejected");
    /* mutation fuzz: must not crash */
    uint32_t x = 424242u;
    for (int it = 0; it < 60; it++) {
        memcpy(bad, comp, cl);
        x = x * 1664525u + 1013904223u;
        size_t pos = (x >> 8) % cl;
        bad[pos] ^= (uint8_t)(1u << ((x >> 4) & 7));
        size_t r = lzma2_decode(bad, cl, out, n);
        check(r == (size_t)-1 || r == n, name, "fuzz result shape");
    }
    free(bad);
    free(comp);
    free(out);
}

typedef struct {
    const uint8_t *src;
    size_t n;
    int ok;
} TArg;

static void *thread_fn(void *arg) {
    TArg *a = arg;
    size_t bound = lzma2_compress_bound(a->n);
    uint8_t *comp = malloc(bound);
    uint8_t *out = malloc(a->n);
    size_t cl = lzma2_encode(a->src, a->n, comp, bound);
    size_t dl = cl ? lzma2_decode(comp, cl, out, a->n) : 0;
    a->ok = cl > 0 && dl == a->n && memcmp(out, a->src, a->n) == 0;
    free(comp); free(out);
    return NULL;
}

int main(void) {
    static const size_t sizes[] = {1, 2, 3, 17, 100, 1000, 4096, 20000, 70000};
    for (size_t si = 0; si < sizeof(sizes) / sizeof(sizes[0]); si++) {
        size_t n = sizes[si];
        uint8_t *b = malloc(n);
        char nm[64];
        fill_text(b, n); snprintf(nm, sizeof(nm), "text %zu", n); one(b, n, nm);
        fill_rep(b, n); snprintf(nm, sizeof(nm), "rep %zu", n); one(b, n, nm);
        fill_rand(b, n); snprintf(nm, sizeof(nm), "rand %zu", n); one(b, n, nm);
        fill_mixed(b, n); snprintf(nm, sizeof(nm), "mixed %zu", n); one(b, n, nm);
        free(b);
    }
    /* concurrent encode/decode (init races, thread-local error) */
    size_t n = 60000;
    uint8_t *srcs[4];
    for (int i = 0; i < 4; i++) {
        srcs[i] = malloc(n);
        if (i == 0) fill_text(srcs[i], n);
        else if (i == 1) fill_rep(srcs[i], n);
        else if (i == 2) fill_rand(srcs[i], n);
        else fill_mixed(srcs[i], n);
    }
    pthread_t th[4];
    TArg args[4];
    for (int i = 0; i < 4; i++) { args[i].src = srcs[i]; args[i].n = n; args[i].ok = 0; }
    for (int i = 0; i < 4; i++) pthread_create(&th[i], NULL, thread_fn, &args[i]);
    for (int i = 0; i < 4; i++) pthread_join(th[i], NULL);
    for (int i = 0; i < 4; i++) {
        check(args[i].ok, "thread", "concurrent roundtrip");
        free(srcs[i]);
    }
    if (fails) { printf("lzma2test: %d failures\n", fails); return 1; }
    printf("lzma2test: ok\n");
    return 0;
}
