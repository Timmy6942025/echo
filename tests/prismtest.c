/* Prism transform regression tests: roundtrip edge cases from review
 * round 1 (DELTA2, wide bitpack, decimal powers, JSON whitespace/array
 * envelopes, shape limit) and malformed PZ2 decode safety. */
#include "prism.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails = 0;

static void put_varint(uint8_t **p, uint64_t v) {
    while (v >= 0x80) { *(*p)++ = (uint8_t)(v | 0x80); v >>= 7; }
    *(*p)++ = (uint8_t)v;
}
static void put_bytes(uint8_t **p, const void *b, size_t n) {
    put_varint(p, n);
    memcpy(*p, b, n);
    *p += n;
}

static void check_rt(const char *name, const uint8_t *in, size_t n, int expect_ok) {
    size_t xl = 0;
    uint8_t *x = prism_transform_encode(in, n, &xl);
    if (!x) {
        if (expect_ok) { printf("FAIL %s: transform declined\n", name); fails++; }
        else printf("ok   %s (declined)\n", name);
        return;
    }
    size_t ol = 0;
    uint8_t *o = prism_transform_decode(x, xl, n, &ol);
    int ok = o && ol == n && memcmp(o, in, n) == 0;
    printf("%s %s (%zu -> %zu)\n", ok ? "ok  " : "FAIL", name, n, xl);
    if (!ok) fails++;
    free(o); free(x);
}

/* Build a PZ2 CSV stream with one shape "x" + nvals placeholders, one
 * record, one column. */
static uint8_t *make_pz2(const uint8_t *colblob, size_t colblob_len,
                         int nvals, size_t *outlen) {
    uint8_t *buf = malloc(1024 + colblob_len);
    uint8_t *p = buf;
    memcpy(p, "PZ2", 3); p += 3;
    *p++ = 1; /* kind CSV */
    *p++ = 0; /* flags */
    put_bytes(&p, "", 0); /* prefix */
    put_varint(&p, 1);    /* nsh */
    uint8_t skel[16];
    skel[0] = 'x';
    for (int i = 0; i < nvals; i++) skel[1 + i] = 0;
    put_bytes(&p, skel, (size_t)(1 + nvals));
    put_varint(&p, (uint64_t)nvals); /* ndesc */
    for (int i = 0; i < nvals; i++) {
        *p++ = 0;         /* P_BARE */
        put_varint(&p, 0); /* col 0 */
    }
    put_varint(&p, 1);    /* nrec */
    *p++ = 1;             /* idmode u8 */
    *p++ = 0;             /* shape id 0 */
    put_varint(&p, 0);    /* nkeymap */
    put_varint(&p, 1);    /* ncols */
    put_bytes(&p, colblob, colblob_len);
    *outlen = (size_t)(p - buf);
    return buf;
}

static void check_bad(const char *name, const uint8_t *pz2, size_t n, size_t orig) {
    size_t ol = 0;
    uint8_t *o = prism_transform_decode(pz2, n, orig, &ol);
    if (o) { printf("FAIL %s: decode accepted malformed stream\n", name); fails++; free(o); }
    else printf("ok   %s rejected\n", name);
}

static void test_malformed(void) {
    uint8_t blob[256];
    uint8_t *p;
    size_t n, xl;
    uint8_t *pz;

    /* (1) ZPAD width=255 must be rejected before render_num. */
    p = blob;
    *p++ = 3; /* C_NUM */
    *p++ = 1; /* mode ZPAD */
    *p++ = 0; /* S */
    *p++ = 255; /* width */
    *p++ = 0; /* has_decs */
    *p++ = 0; /* pred RAW */
    *p++ = 3; /* enc CONST */
    put_varint(&p, 1); /* n */
    put_varint(&p, 0); /* nhead */
    put_varint(&p, 0); /* base */
    pz = make_pz2(blob, (size_t)(p - blob), 1, &n);
    check_bad("zpads width=255", pz, n, 2);
    free(pz);

    /* (5) RAW with nhead=2 must be rejected (old code read past zs). */
    p = blob;
    *p++ = 3; *p++ = 0; *p++ = 0; *p++ = 0; *p++ = 0;
    *p++ = 0; /* pred RAW */
    *p++ = 3; /* enc CONST */
    put_varint(&p, 3); /* n */
    put_varint(&p, 2); /* nhead */
    put_varint(&p, 0); put_varint(&p, 0); /* heads */
    put_varint(&p, 0); /* base */
    pz = make_pz2(blob, (size_t)(p - blob), 1, &n);
    check_bad("raw nhead=2", pz, n, 2);
    free(pz);

    /* (8) C_CONST with 100M copies and orig_len=1 must be rejected by
     * the element budget before allocating. */
    p = blob;
    *p++ = 5; /* C_CONST */
    put_varint(&p, 100000000);
    put_bytes(&p, "a", 1);
    pz = make_pz2(blob, (size_t)(p - blob), 1, &n);
    check_bad("const 100M budget", pz, n, 1);
    free(pz);

    /* (7) BITPACK width=64 with truncated data must be rejected. */
    p = blob;
    *p++ = 3; *p++ = 0; *p++ = 0; *p++ = 0; *p++ = 0;
    *p++ = 0; /* pred RAW */
    *p++ = 2; /* enc BITPACK */
    put_varint(&p, 2); /* n */
    put_varint(&p, 0); /* nhead */
    put_varint(&p, 0); /* base */
    put_varint(&p, 1); /* mx */
    *p++ = 64; /* w */
    *p++ = 1; *p++ = 2; *p++ = 3; *p++ = 4; /* truncated */
    pz = make_pz2(blob, (size_t)(p - blob), 2, &n);
    check_bad("bitpack w=64 truncated", pz, n, 4);
    free(pz);

    /* (9) 4097 shapes must be rejected. */
    {
        uint8_t *b = malloc(4097 * 16 + 64);
        uint8_t *q = b;
        memcpy(q, "PZ2", 3); q += 3; *q++ = 1; *q++ = 0;
        put_bytes(&q, "", 0);
        put_varint(&q, 4097);
        for (int i = 0; i < 4097; i++) {
            put_bytes(&q, "a\0", 2);
            put_varint(&q, 1);
            *q++ = 0;
            put_varint(&q, 0);
        }
        put_varint(&q, 0);
        *q++ = 1;
        put_varint(&q, 0);
        put_varint(&q, 0);
        check_bad("4097 shapes", b, (size_t)(q - b), 2);
        free(b);
    }

    /* (2) DELTA2 reconstruction: heads 1,4 + second difference 2 -> 9. */
    p = blob;
    *p++ = 3; *p++ = 0; *p++ = 0; *p++ = 0; *p++ = 0;
    *p++ = 2; /* pred DELTA2 */
    *p++ = 3; /* enc CONST */
    put_varint(&p, 3); /* n */
    put_varint(&p, 2); /* nhead */
    put_varint(&p, 2); /* zz(1) */
    put_varint(&p, 8); /* zz(4) */
    put_varint(&p, 4); /* zz(base = residual 2) */
    pz = make_pz2(blob, (size_t)(p - blob), 3, &n);
    {
        size_t ol = 0;
        uint8_t *o = prism_transform_decode(pz, n, 4, &ol);
        if (!o || ol != 4 || memcmp(o, "x149", 4) != 0) {
            printf("FAIL delta2 heads 1,4 -> expected x149\n"); fails++;
        } else printf("ok   delta2 heads 1,4 -> x149\n");
        free(o);
    }
    free(pz);

    /* (7) BITPACK w=63 and w=64 decode: 8 little-endian bytes per value. */
    {
        uint64_t vals63[2] = { (uint64_t)1 << 62, 0 };
        uint64_t vals64[2] = { (uint64_t)1 << 62,
                               (uint64_t)(-(int64_t)((uint64_t)1 << 62)) };
        for (int wi = 0; wi < 2; wi++) {
            uint64_t *vv = wi ? vals64 : vals63;
            unsigned w = wi ? 64 : 63;
            uint64_t mx = vv[0] > vv[1] ? vv[0] : vv[1];
            p = blob;
            *p++ = 3; *p++ = 0; *p++ = 0; *p++ = 0; *p++ = 0;
            *p++ = 0; /* pred RAW */
            *p++ = 2; /* enc BITPACK */
            put_varint(&p, 2);
            put_varint(&p, 0);
            put_varint(&p, 0); /* base */
            put_varint(&p, mx);
            *p++ = (uint8_t)w;
            for (int k = 0; k < 2; k++)
                for (int b = 0; b < 8; b++) *p++ = (uint8_t)(vv[k] >> (8 * b));
            pz = make_pz2(blob, (size_t)(p - blob), 2, &n);
            char want[96];
            int wl = snprintf(want, sizeof(want), "x%lld%lld",
                              (long long)(int64_t)vv[0],
                              (long long)(int64_t)vv[1]);
            size_t ol = 0;
            uint8_t *o = prism_transform_decode(pz, n, (size_t)wl, &ol);
            if (!o || ol != (size_t)wl || memcmp(o, want, (size_t)wl) != 0) {
                printf("FAIL bitpack w=%u decode\n", w); fails++;
            } else printf("ok   bitpack w=%u decode\n", w);
            free(o); free(pz);
        }
    }

    /* Fuzz: mutate a valid PZ2 stream; decode must never crash. */
    {
        char csv[4096];
        size_t cl = 0;
        cl += (size_t)snprintf(csv + cl, sizeof(csv) - cl, "id,val\n");
        for (int i = 0; i < 200; i++)
            cl += (size_t)snprintf(csv + cl, sizeof(csv) - cl, "%d,%d.%02d\n", i, i % 17, i % 100);
        xl = 0;
        uint8_t *x = prism_transform_encode((const uint8_t *)csv, cl, &xl);
        if (!x) { printf("FAIL fuzz: transform declined\n"); fails++; }
        else {
            unsigned seed = 12345;
            for (int t = 0; t < 300; t++) {
                uint8_t *m = malloc(xl);
                memcpy(m, x, xl);
                seed = seed * 1103515245u + 12345u;
                size_t cut = xl;
                if (t & 1) cut = 1 + (seed >> 8) % xl;
                else {
                    for (int k = 0; k < 1 + (int)((seed >> 8) % 4); k++) {
                        seed = seed * 1103515245u + 12345u;
                        m[(seed >> 8) % xl] ^= (uint8_t)(1u << ((seed >> 4) & 7));
                    }
                }
                size_t ol = 0;
                uint8_t *o = prism_transform_decode(m, cut, cl, &ol);
                free(o);
                free(m);
            }
            printf("ok   fuzz 300 mutated PZ2 streams\n");
            free(x);
        }
    }
}

int main(void) {
    char buf[65536];
    size_t n;

    /* (2) quadratic series: DELTA2 constant second difference 2. */
    n = 0;
    n += (size_t)snprintf(buf + n, sizeof(buf) - n, "v\n");
    for (int i = 1; i <= 400; i++)
        n += (size_t)snprintf(buf + n, sizeof(buf) - n, "%lld\n", (long long)i * i);
    check_rt("quadratic DELTA2", (const uint8_t *)buf, n, 1);

    /* (7) wide bitpack: pseudo-random high-bit residuals (w > 56). */
    {
        uint64_t x = 88172645463325252ULL;
        n = 0;
        n += (size_t)snprintf(buf + n, sizeof(buf) - n, "v\n");
        for (int i = 0; i < 300; i++) {
            x = x * 6364136223846793005ULL + 1442695040888963407ULL;
            uint64_t v = x & (((uint64_t)1 << 62) - 1);
            n += (size_t)snprintf(buf + n, sizeof(buf) - n, "%lld\n", (long long)v);
        }
        check_rt("wide bitpack random w=62", (const uint8_t *)buf, n, 1);
        x = 88172645463325252ULL;
        n = 0;
        n += (size_t)snprintf(buf + n, sizeof(buf) - n, "v\n");
        for (int i = 0; i < 300; i++) {
            x = x * 6364136223846793005ULL + 1442695040888963407ULL;
            int64_t v = (int64_t)(x & (((uint64_t)1 << 62) - 1));
            if (i & 1) v = -v;
            n += (size_t)snprintf(buf + n, sizeof(buf) - n, "%lld\n", (long long)v);
        }
        check_rt("wide bitpack random signed w=63/64", (const uint8_t *)buf, n, 1);
    }

    /* (6) decimal-plane powers: 11-digit values (10^10 overflows int32). */
    n = 0;
    n += (size_t)snprintf(buf + n, sizeof(buf) - n, "v\n");
    for (int i = 0; i < 300; i++)
        n += (size_t)snprintf(buf + n, sizeof(buf) - n, "%lld\n",
                              (i & 1) ? 10000000000LL : (long long)(i % 7));
    check_rt("decimal powers 1e10", (const uint8_t *)buf, n, 1);

    /* (3) JSONL whitespace after commas (spaces and tabs). */
    n = 0;
    for (int i = 0; i < 120; i++)
        n += (size_t)snprintf(buf + n, sizeof(buf) - n,
                              "{\"a\":%d, \"b\":%d}\n", i, i % 5);
    check_rt("jsonl space after comma", (const uint8_t *)buf, n, 1);
    n = 0;
    for (int i = 0; i < 120; i++)
        n += (size_t)snprintf(buf + n, sizeof(buf) - n,
                              "{\"a\":%d,\t\"b\":%d}\n", i, i % 5);
    check_rt("jsonl tab after comma", (const uint8_t *)buf, n, 1);

    /* (4) multiline singleton JSON array: envelope must be preserved. */
    n = 0;
    n += (size_t)snprintf(buf + n, sizeof(buf) - n, "[\n  {\"a\": \"");
    for (int i = 0; i < 80; i++) n += (size_t)snprintf(buf + n, sizeof(buf) - n, "xyz");
    n += (size_t)snprintf(buf + n, sizeof(buf) - n, "\"}\n]\n");
    check_rt("multiline singleton array", (const uint8_t *)buf, n, 1);

    /* (9) >4096 distinct JSONL keys: encoder must decline, not emit an
     * undecodable stream. */
    {
        size_t cap = 4100 * 24;
        char *jb = malloc(cap);
        size_t jn = 0;
        for (int i = 0; i < 4100; i++)
            jn += (size_t)snprintf(jb + jn, cap - jn, "{\"k%d\":%d}\n", i, i);
        check_rt("jsonl 4100 shapes", (const uint8_t *)jb, jn, 0);
        free(jb);
    }

    test_malformed();

    if (fails) { printf("%d FAILURE(S)\n", fails); return 1; }
    printf("all prism C tests passed\n");
    return 0;
}
