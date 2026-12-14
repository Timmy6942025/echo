/* Deterministic fuzz: byte-exact round-trip invariants for rz_encode/rz_decode. */
#include "rlewrap.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t st = 0x12345678u;
static uint32_t rnd(void) { st ^= st << 13; st ^= st >> 17; st ^= st << 5; return st; }

static int check(const uint8_t *in, size_t n, const char *tag) {
    uint8_t *e = malloc(rz_compress_bound(n) + 64);
    uint8_t *d = malloc(n + 64);
    size_t el = rz_encode(in, n, e, rz_compress_bound(n) + 64);
    if (!el) { fprintf(stderr, "%s n=%zu encode fail: %s\n", tag, n, rz_error()); return 1; }
    int rc = rz_decode(e, el, d, n);
    if (rc || (n && memcmp(in, d, n))) {
        fprintf(stderr, "%s n=%zu ROUNDTRIP FAIL rc=%d err=%s\n",
                tag, n, rc, rz_error());
        return 1;
    }
    free(e); free(d);
    return 0;
}

int main(void) {
    static uint8_t buf[100000];
    int bad = 0;
    /* edge sizes */
    for (size_t n = 0; n <= 300; n++) {
        for (size_t i = 0; i < n; i++) buf[i] = (uint8_t)rnd();
        bad |= check(buf, n, "random");
    }
    /* all zeros of many lengths */
    for (size_t n = 0; n <= 1000; n += 7) {
        memset(buf, 0, n);
        bad |= check(buf, n, "zeros");
    }
    /* every constant byte */
    for (int v = 0; v < 256; v++) {
        memset(buf, v, sizeof(buf));
        bad |= check(buf, sizeof(buf), "const");
    }
    /* long period-2 / period-4 / period-8 runs with mixed literals */
    for (int trial = 0; trial < 200; trial++) {
        size_t n = 0;
        while (n < 50000) {
            unsigned p = 1u << (rnd() % 4);
            uint8_t pat[8];
            for (unsigned j = 0; j < p; j++) pat[j] = (uint8_t)rnd();
            size_t reps = 4 + rnd() % 200;
            for (size_t k = 0; k < reps && n < 50000; k++)
                for (unsigned j = 0; j < p && n < 50000; j++) buf[n++] = pat[j];
            size_t lit = rnd() % 12;
            for (size_t k = 0; k < lit && n < 50000; k++) buf[n++] = (uint8_t)rnd();
        }
        bad |= check(buf, n, "mixedruns");
    }
    /* adversarial: every byte equal to the likely escape value patterns */
    for (int v = 0; v < 256; v++) {
        for (size_t i = 0; i < 40000; i++) buf[i] = (uint8_t)(i % 3 == 0 ? v : (uint8_t)rnd());
        bad |= check(buf, 40000, "escliteral");
    }
    printf(bad ? "FUZZ FAIL\n" : "FUZZ OK: all round trips byte-exact\n");
    return bad;
}
