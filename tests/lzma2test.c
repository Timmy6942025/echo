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


/* Crafted-stream regression: a match with slot 63 and all-ones extra bits
 * gives dd = 0xFFFFFFFF, so dist = dd + 1 wraps to 0.  Before the dist == 0
 * guard, lz_copy(dst, p, 0, len, n) took the dist < len branch with done = 0
 * and looped forever (c = min(len - done, done) = 0, memcpy 0 bytes).  The
 * stream below is a minimal all-adaptive block (flags 31, kp = km = 1,
 * pb = 0, nseg = 1, n = 4): one literal, then a match of length 2 with
 * slot 63 and 26 all-ones raw bits.  The rep path (rep[r] + 1) has the same
 * guard; its wrap is unreachable once the match path rejects dd = 0xFFFFFFFF
 * (rep[] starts at 0 and only takes accepted dd values < p). */

static const uint16_t test_tabfreq[256] = {
    494, 277, 81, 55, 57, 39, 33, 33, 39, 23, 21, 21, 17, 16, 13, 19,
    20, 16, 12, 12, 17, 10, 8, 9, 8, 8, 7, 8, 8, 7, 8, 8,
    10, 8, 7, 6, 7, 5, 6, 4, 9, 6, 4, 3, 4, 4, 3, 5,
    6, 3, 4, 4, 5, 4, 3, 4, 7, 3, 4, 3, 4, 4, 3, 5,
    12, 4, 3, 3, 4, 6, 3, 3, 4, 4, 2, 3, 3, 3, 3, 2,
    5, 7, 2, 2, 4, 12, 1, 1, 3, 4, 2, 1, 3, 3, 2, 2,
    2, 2, 1, 1, 1, 3, 1, 2, 1, 8, 1, 1, 1, 1, 1, 1,
    1, 1, 2, 1, 1, 2, 1, 1, 2, 2, 1, 1, 1, 3, 3, 6,
    50, 19, 4, 2, 2, 2, 2, 1, 1, 1, 1, 2, 1, 1, 2, 1,
    2, 2, 2, 1, 2, 2, 2, 1, 1, 1, 6, 1, 1, 1, 1, 1,
    3, 1, 2, 2, 1, 2, 1, 2, 1, 1, 1, 1, 1, 1, 2, 2,
    1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 1, 1, 1, 1, 6, 3,
    7, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 1, 1, 1, 1,
    1, 1, 1, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2,
    1, 1, 2, 2, 1, 1, 1, 2, 1, 1, 2, 4, 1, 4, 10, 55,
};

typedef struct {
    uint8_t *ptr, *start;
    uint32_t x;
} TestRansEnc;

static void tr_init(TestRansEnc *e, uint8_t *start, uint8_t *end) {
    e->start = start; e->ptr = end; e->x = 1u << 23;
}
static void tr_put(TestRansEnc *e, uint32_t start, uint32_t freq, int scale_bits) {
    uint32_t x = e->x;
    uint32_t xmax = (((1u << 23) >> scale_bits) << 8) * freq;
    while (x >= xmax) { *--e->ptr = (uint8_t)x; x >>= 8; }
    e->x = ((x / freq) << scale_bits) + (x % freq) + start;
}
static uint8_t *tr_done(TestRansEnc *e) {
    uint32_t x = e->x;
    e->ptr -= 4;
    e->ptr[0] = (uint8_t)x; e->ptr[1] = (uint8_t)(x >> 8);
    e->ptr[2] = (uint8_t)(x >> 16); e->ptr[3] = (uint8_t)(x >> 24);
    return e->ptr;
}

typedef struct {
    uint64_t low;
    uint32_t range;
    uint8_t cache;
    uint64_t cache_size;
    uint8_t *buf;
    size_t pos;
} TestRangeEnc;

static void tre_init(TestRangeEnc *e, uint8_t *buf) {
    e->low = 0; e->range = 0xFFFFFFFFu; e->cache = 0; e->cache_size = 1;
    e->buf = buf; e->pos = 0;
}
static void tre_shift_low(TestRangeEnc *e) {
    if ((uint32_t)e->low < 0xFF000000u || (uint32_t)(e->low >> 32) != 0) {
        uint8_t temp = e->cache;
        do {
            e->buf[e->pos++] = (uint8_t)(temp + (uint8_t)(e->low >> 32));
            temp = 0xFF;
        } while (--e->cache_size != 0);
        e->cache = (uint8_t)((uint32_t)e->low >> 24);
    }
    e->cache_size++;
    e->low = (uint32_t)e->low << 8;
}
static void tre_bit(TestRangeEnc *e, uint16_t *prob, int bit) {
    uint32_t bound = (e->range >> 11) * (*prob);
    if (!bit) {
        e->range = bound;
        *prob = (uint16_t)(*prob + ((2048 - *prob) >> 5));
    } else {
        e->low += bound;
        e->range -= bound;
        *prob = (uint16_t)(*prob - (*prob >> 5));
    }
    while (e->range < (1u << 24)) { e->range <<= 8; tre_shift_low(e); }
}
static size_t tre_finish(TestRangeEnc *e) {
    for (int i = 0; i < 5; i++) tre_shift_low(e);
    return e->pos;
}
static void tre_tree(TestRangeEnc *e, uint16_t *probs, int nbits, uint32_t sym) {
    uint32_t m = 1;
    for (int i = nbits - 1; i >= 0; i--) {
        int bit = (int)((sym >> i) & 1u);
        tre_bit(e, &probs[m], bit);
        m = (m << 1) | (uint32_t)bit;
    }
}
static void tre_rtree4(TestRangeEnc *e, uint16_t *probs, uint32_t sym) {
    uint32_t m = 1;
    for (int i = 0; i < 4; i++) {
        int bit = (int)((sym >> i) & 1u);
        tre_bit(e, &probs[m], bit);
        m = (m << 1) | (uint32_t)bit;
    }
}

static void crafted_dist_wrap(void) {
    uint8_t tbuf[2116];
    memset(tbuf, 0, sizeof(tbuf));
    /* lit_p map (1024 B) + lit_m map (1024 B) are all zero: every raw
     * context maps to table 0.  Each literal table has freq[0] = 1024 (all
     * mass on byte 0): 32-byte bitmap with bit 0 set, then 0x84 0x00. */
    size_t tp = 2048;
    tbuf[tp] = 0x01; tbuf[tp + 32] = 0x84; tbuf[tp + 33] = 0x00; tp += 34;
    tbuf[tp] = 0x01; tbuf[tp + 32] = 0x84; tbuf[tp + 33] = 0x00; tp += 34;
    uint32_t tstart[256];
    uint32_t s = 0;
    for (int i = 0; i < 256; i++) { tstart[i] = s; s += test_tabfreq[i]; }
    uint8_t tcomp[4096];
    TestRansEnc re;
    tr_init(&re, tcomp, tcomp + sizeof(tcomp));
    for (size_t i = tp; i-- > 0;) tr_put(&re, tstart[tbuf[i]], test_tabfreq[tbuf[i]], 11);
    uint8_t *tcp = tr_done(&re);
    size_t tclen = (size_t)(tcomp + sizeof(tcomp) - tcp);

    uint8_t st[10][64];
    size_t slen[10];
    memset(slen, 0, sizeof(slen));
    memset(st, 0, sizeof(st));
    TestRangeEnc e;
    /* type stream: literal (isMatch = 0), then match (isMatch = 1, isRep = 0) */
    uint16_t isMatch = 1024, isRep = 1024;
    tre_init(&e, st[0]);
    tre_bit(&e, &isMatch, 0);
    tre_bit(&e, &isMatch, 1);
    tre_bit(&e, &isRep, 0);
    slen[0] = tre_finish(&e);
    /* match length stream: choice = 0, low tree = 0 -> len 2 */
    uint16_t low[8], choice = 1024;
    for (int i = 0; i < 8; i++) low[i] = 1024;
    tre_init(&e, st[1]);
    tre_bit(&e, &choice, 0);
    tre_tree(&e, low, 3, 0);
    slen[1] = tre_finish(&e);
    /* rep length stream: unused, but rd_init needs >= 5 bytes */
    tre_init(&e, st[3]);
    slen[3] = tre_finish(&e);
    /* slot stream: rd_tree6 -> 63 (six 1 bits, MSB first) */
    uint16_t slot[64];
    for (int i = 0; i < 64; i++) slot[i] = 1024;
    tre_init(&e, st[5]);
    tre_tree(&e, slot, 6, 63);
    slen[5] = tre_finish(&e);
    /* special stream: unused (sl >= 14), needs >= 5 bytes */
    tre_init(&e, st[6]);
    slen[6] = tre_finish(&e);
    /* align stream: rd_rtree4 -> 15 (four 1 bits, LSB first) */
    uint16_t align[16];
    for (int i = 0; i < 16; i++) align[i] = 1024;
    tre_init(&e, st[7]);
    tre_rtree4(&e, align, 15);
    slen[7] = tre_finish(&e);
    /* literal stream: rANS state 0x00800000 decodes symbol 0 with freq 1024 */
    st[8][0] = 0x00; st[8][1] = 0x00; st[8][2] = 0x80; st[8][3] = 0x00;
    slen[8] = 4;
    /* raw bits: 26 all-ones bits for slot 63 (bits = 30, bits - 4 = 26) */
    st[9][0] = 0xFF; st[9][1] = 0xFF; st[9][2] = 0xFF; st[9][3] = 0xFF;
    slen[9] = 4;

    size_t total = 60 + tclen;
    for (int i = 0; i < 10; i++) total += slen[i];
    uint8_t *stream = malloc(total);
    check(stream != NULL, "crafted dist wrap", "alloc");
    if (!stream) return;
    memset(stream, 0, 60);
    stream[0] = 5;          /* version */
    stream[1] = 1;          /* lit_kp */
    stream[2] = 1;          /* lit_km */
    stream[3] = 0x9C;       /* pb = 0, flags & 3 = 3, nseg = 1, slot adaptive */
    stream[4] = 3;          /* special + align adaptive */
    stream[8] = 4;          /* raw_len */
    stream[12] = (uint8_t)tp; stream[13] = (uint8_t)(tp >> 8);
    stream[16] = (uint8_t)tclen; stream[17] = (uint8_t)(tclen >> 8);
    for (int i = 0; i < 10; i++) {
        stream[20 + 4 * i] = (uint8_t)slen[i];
        stream[21 + 4 * i] = (uint8_t)(slen[i] >> 8);
    }
    size_t o = 60;
    memcpy(stream + o, tcp, tclen); o += tclen;
    for (int i = 0; i < 10; i++) { memcpy(stream + o, st[i], slen[i]); o += slen[i]; }
    uint8_t out[4];
    check(lzma2_decode(stream, total, out, 4) == (size_t)-1,
          "crafted dist wrap", "dd = 0xFFFFFFFF rejected");
    free(stream);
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
    crafted_dist_wrap();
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
