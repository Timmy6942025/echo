/* Deterministic fuzz + parameter sweep for FastLZ.
 * Verifies byte-exact round trips for both baseline and optimized encoders,
 * cross-decoding both ways (format compatibility), and size sanity.
 * Usage: fuzz [rounds]
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

size_t b_FLZ_compress(const uint8_t *, size_t, uint8_t *, size_t, const void *);
size_t o_FLZ_compress(const uint8_t *, size_t, uint8_t *, size_t, const void *);
size_t b_FLZ_decompress(const uint8_t *, size_t, uint8_t *, size_t);
size_t o_FLZ_decompress(const uint8_t *, size_t, uint8_t *, size_t);
const char *b_FLZ_error(void), *o_FLZ_error(void);
size_t b_FLZ_compressBound(size_t), o_FLZ_compressBound(size_t);

typedef struct { int hb,c,m,lazy,reps,litCtx,ins,bytes,mm,of,nr; } P;

static uint64_t rngs = 0x9E3779B97F4A7C15ull;
static uint32_t rng(void) {
    rngs ^= rngs << 13; rngs ^= rngs >> 7; rngs ^= rngs << 17;
    return (uint32_t)(rngs >> 16);
}

static int check(const uint8_t *src, size_t n, const P *p, int caseid) {
    size_t cap = b_FLZ_compressBound(n) + 64;
    uint8_t *db = malloc(cap), *do_ = malloc(cap), *dec = malloc(n + 64);
    if (!db || !do_ || !dec) abort();
    memset(db, 0xcc, cap); memset(do_, 0xcc, cap);
    size_t cb = b_FLZ_compress(src, n, db, cap - 64, p);
    size_t co = o_FLZ_compress(src, n, do_, cap - 64, p);
    if (!cb || !co) {
        fprintf(stderr, "case %d: compress failed b=%zu o=%zu %s %s "
                "[hb=%d c=%d m=%d lazy=%d reps=%d ctx=%d ins=%d bytes=%d mm=%d of=%d nr=%d]\n",
                caseid, cb, co, b_FLZ_error(), o_FLZ_error(),
                p->hb,p->c,p->m,p->lazy,p->reps,p->litCtx,p->ins,p->bytes,p->mm,p->of,p->nr);
        return 2;   /* invalid parameter combination, not a codec regression */
    }
    /* four decode paths: base->base, base->opt, opt->opt, opt->base */
    for (int path = 0; path < 4; path++) {
        const uint8_t *cs = (path & 1) ? do_ : db;
        size_t cl = (path & 1) ? co : cb;
        size_t (*df)(const uint8_t *, size_t, uint8_t *, size_t) =
            (path & 2) ? o_FLZ_decompress : b_FLZ_decompress;
        size_t d = df(cs, cl, dec, n + 64);
        if (d != n || (n && memcmp(src, dec, n))) {
            size_t bad = 0; while (bad < n && src[bad] == dec[bad]) bad++;
            fprintf(stderr, "case %d path %d: FAIL d=%zu n=%zu first=%zu\n",
                    caseid, path, d, n, bad);
            return 1;
        }
    }
    free(db); free(do_); free(dec);
    return 0;
}

int main(int argc, char **argv) {
    int rounds = argc > 1 ? atoi(argv[1]) : 200;
    static uint8_t src[70000];
    int cases = 0;
    /* parameter sweep: hashBits, candidates (incl. non powers of two),
     * minMatch, lazy 0..3, reps, insLimit, hashBytes, ofExact, nearRep */
    int hbs[] = {10, 11, 12, 15, 18};
    int cs[]  = {1, 2, 3, 4, 5, 8};
    int mms[] = {3, 4, 5, 8};
    int lz[]  = {0, 1, 2, 3};
    for (int r = 0; r < rounds; r++) {
        size_t n;
        switch (r % 5) {
        case 0: n = rng() % 4096; break;
        case 1: n = 1000 + rng() % 40000; break;
        case 2: n = 20000 + rng() % 50000; break;
        case 3: n = rng() % 60000; break;
        default: n = rng() % 2000; break;
        }
        int mode = rng() % 5;
        for (size_t i = 0; i < n; i++) {
            uint32_t v = rng();
            if (mode == 0) src[i] = (uint8_t)v;
            else if (mode == 1) src[i] = "abcabcab\0"[i % 9] ^ (uint8_t)(v >> 24);
            else if (mode == 2) src[i] = (uint8_t)('a' + (v % 4));
            else if (mode == 3) src[i] = (i % 64) < 32 ? (uint8_t)(i & 7) : (uint8_t)v;
            else src[i] = (uint8_t)((i * 7 + (v & 3)) & 0xff);
        }
        P p;
        memset(&p, 0, sizeof(p));
        p.hb = hbs[rng() % 5];
        p.c = cs[rng() % 6];
        p.m = mms[rng() % 4];
        p.lazy = lz[rng() % 4];
        p.reps = (int)(rng() % 9);
        p.litCtx = (int)(rng() & 1);
        p.ins = (int)(rng() % 64);
        p.bytes = (rng() & 1) ? 8 : 4;
        p.mm = 256 + (int)(rng() % 4096);
        p.of = (int)(rng() % 4);
        p.nr = (int)(rng() & 1);
        if (check(src, n, &p, r)) return 1;
        cases++;
    }
    /* fixed profile sanity with empty and tiny inputs */
    P lp; memset(&lp, 0, sizeof(lp));
    lp.hb=11; lp.c=4; lp.m=5; lp.lazy=2; lp.reps=8; lp.litCtx=1;
    lp.ins=4; lp.bytes=8; lp.mm=2048; lp.of=2;
    for (size_t n = 0; n < 40; n++) {
        for (size_t i = 0; i < n; i++) src[i] = (uint8_t)(i * 13);
        if (check(src, n, &lp, 1000 + (int)n)) return 1;
        cases++;
    }
    printf("FUZZ OK: %d cases, byte-exact round trip + cross-decode on all 4 paths\n", cases);
    return 0;
}
