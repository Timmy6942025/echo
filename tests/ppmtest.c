/* PPM model roundtrip across geometries, including the order-7 / large-table
 * configuration the size-scaled profile picks above 16 MiB.  Running that
 * configuration here on a small input keeps `make test` cheap while still
 * exercising the order-7 hash chain and the APM rows it indexes. */
#include "ppm_lite.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t rng = 20261215;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }

int main(void) {
    enum { N = 1 << 16 };
    static uint8_t data[N], word[4096];
    const char *txt = "the quick brown fox jumps over a lazy dog ";
    for (int i = 0; i < 4096; i++) word[i] = (uint8_t)txt[(i * 13) % 43];
    int n = 0;
    /* First, a context that fills to all 256 symbols: "AB" followed by
     * every byte value, repeatedly.  A context can hold 256 symbols, and
     * an 8-bit nsym field wrapped on the 256th, corrupting the class and
     * desyncing encoder and decoder (fixed 2026-12-15). */
    for (int r = 0; r < 6; r++)
        for (int v = 0; v < 256 && n + 2 < N; v++) {
            data[n++] = 'A';
            data[n++] = 'B';
            data[n++] = (uint8_t)v;
        }
    while (n < N) {
        int mode = (int)(rnd() % 4);
        if (mode == 0) {
            int len = 1 + (int)(rnd() % 20);
            for (int i = 0; i < len && n < N; i++) data[n++] = (uint8_t)txt[i % 43];
        } else if (mode == 1) {
            uint8_t b = (uint8_t)rnd();
            int len = 1 + (int)(rnd() % 64);
            for (int i = 0; i < len && n < N; i++) data[n++] = b;
        } else if (mode == 2) {
            int w = (int)(rnd() % 512);
            int len = 1 + (int)(rnd() % 12);
            for (int i = 0; i < len && n < N; i++) data[n++] = word[(w * 7 + i) & 4095];
        } else {
            data[n++] = (uint8_t)rnd();
        }
    }

    static const struct { int order, hb, pool, updex; } cfg[] = {
        {6, 20, 8, 0},   /* shipped ppm geometry      */
        {7, 20, 1, 0},   /* order 7, small geometry   */
        {6, 21, 2, 0},   /* large geometry, order 6   */
        {7, 21, 2, 1},   /* ppmv2: order 7 + updex    */
        {7, 22, 2, 1},   /* table beyond the tier     */
    };
    int fails = 0;
    for (unsigned t = 0; t < sizeof cfg / sizeof cfg[0]; t++) {
        size_t elen = 0, dlen = 0;
        Ppm *p = ppm_new(cfg[t].order, cfg[t].hb, (size_t)cfg[t].pool << 20, 0);
        if (!p) { printf("ppm_new failed\n"); return 1; }
        if (cfg[t].updex) ppm_set_model(p, 1, 4096, 1);
        uint8_t *enc = ppm_encode(p, data, N, &elen);
        ppm_free(p);
        if (!enc) { printf("FAIL encode order=%d\n", cfg[t].order); fails++; continue; }
        p = ppm_new(cfg[t].order, cfg[t].hb, (size_t)cfg[t].pool << 20, 0);
        if (cfg[t].updex) ppm_set_model(p, 1, 4096, 1);
        uint8_t *dec = ppm_decode(p, enc, elen, N, &dlen);
        ppm_free(p);
        int ok = dec && dlen == N && memcmp(dec, data, N) == 0;
        printf("%s order=%d hb=%d pool=%d updex=%d enc=%zu\n",
               ok ? "ok  " : "FAIL", cfg[t].order, cfg[t].hb, cfg[t].pool,
               cfg[t].updex, elen);
        if (!ok) fails++;
        free(enc);
        free(dec);
    }
    /* Malformed stream regression: a truncated payload can exclude all
     * 256 symbols in the fallback path; the decoder must not divide by
     * zero (SPEC 93). */
    {
        static const uint8_t bad[17] = {
            0x54, 0xb4, 0x0d, 0xfc, 0x67, 0xfb, 0xad, 0x18, 0x6d,
            0x48, 0x8c, 0x20, 0x78, 0x51, 0x2a, 0x09, 0x0a
        };
        Ppm *bp = ppm_new(6, 20, 8u << 20, 0);
        size_t bl = 0;
        uint8_t *bo = bp ? ppm_decode(bp, bad, sizeof bad, 55634, &bl) : NULL;
        int ok = bo && bl == 55634;
        printf("%s malformed truncated payload\n", ok ? "ok  " : "FAIL");
        if (!ok) fails++;
        free(bo);
        ppm_free(bp);
    }
    printf("ppm tests: %d failures\n", fails);
    return fails ? 1 : 0;
}
