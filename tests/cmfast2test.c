/* CMFAST2 codec API test: boundary sizes, mode selection, BCJ payload flag,
 * CRC rejection of corrupted flags/CRC/payload/truncation, cap checks and
 * deterministic output. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "cmfast2.h"

static int fails = 0;
static void check(int cond, const char *name, const char *msg) {
    if (!cond) { printf("FAIL %s: %s\n", name, msg); fails++; }
}

static void fill_text(uint8_t *b, size_t n) {
    const char *p = "the quick brown fox jumps over the lazy dog. ";
    size_t pl = strlen(p);
    for (size_t i = 0; i < n; i++) b[i] = (uint8_t)p[i % pl];
}
static void fill_rand(uint8_t *b, size_t n) {
    uint32_t x = 12345;
    for (size_t i = 0; i < n; i++) { x = x * 1103515245u + 12345u; b[i] = (uint8_t)(x >> 16); }
}

static void check_roundtrip(const uint8_t *src, size_t n, const char *name,
                            int want_mode, int want_filter) {
    size_t bound = CMFAST2_compressBound(n);
    check(bound > 0, name, "compressBound");
    uint8_t *comp = (uint8_t *)malloc(bound ? bound : 1);
    uint8_t *out = (uint8_t *)malloc(n + 16);
    check(comp && out, name, "alloc");
    if (!comp || !out) { free(comp); free(out); return; }
    memset(out, 0xA5, n + 16);
    size_t cl = CMFAST2_compress(src, n, comp, bound);
    check(cl >= 5 && cl <= bound, name, "compress length");
    if (cl < 5) { free(comp); free(out); return; }
    check(strcmp(CMFAST2_error(), "ok") == 0, name, "compress error ok");
    unsigned flags = comp[0];
    check((int)(flags & 3u) == want_mode, name, "mode flag");
    check((int)((flags >> 2) & 7u) == want_filter, name, "filter flag");
    check((flags & 0xE0u) == 0, name, "flags reserved zero");

    uint8_t *comp2 = (uint8_t *)malloc(bound);
    if (comp2) {
        memset(comp2, 0x33, bound);
        size_t cl2 = CMFAST2_compress(src, n, comp2, bound);
        check(cl2 == cl && memcmp(comp, comp2, cl) == 0, name, "deterministic");
        free(comp2);
    }

    memset(out, 0xA5, n + 16);
    size_t r = CMFAST2_decompress(comp, cl, out, n);
    check(r == n && strcmp(CMFAST2_error(), "ok") == 0 &&
          (n == 0 || memcmp(out, src, n) == 0), name, "roundtrip");
    for (size_t i = 0; i < 16; i++)
        check(out[n + i] == 0xA5, name, "no write past cap");

    if (n > 0) {
        r = CMFAST2_decompress(comp, cl, out, n - 1);
        check(r == 0 && strcmp(CMFAST2_error(), "ok") != 0, name, "small cap rejected");
    }
    if (cl > 0) {
        size_t half = cl / 2;
        if (half >= 5) {
            memset(out, 0x5A, n + 16);
            r = CMFAST2_decompress(comp, half, out, n);
            if (n >= 64) {
                check(r == 0 && strcmp(CMFAST2_error(), "ok") != 0,
                      name, "half truncated rejected");
            } else {
                int ok = (r == n && strcmp(CMFAST2_error(), "ok") == 0 &&
                          (n == 0 || memcmp(out, src, n) == 0));
                check(ok || (r == 0 && strcmp(CMFAST2_error(), "ok") != 0),
                      name, "tiny truncation safe");
            }
        }
    }

    /* Corrupt flag bytes and CRC bytes must be rejected explicitly. */
    uint8_t save = comp[0];
    comp[0] = (uint8_t)((save & ~3u) | 3u);
    r = CMFAST2_decompress(comp, cl, out, n);
    check(r == 0 && strcmp(CMFAST2_error(), "ok") != 0, name, "bad mode rejected");
    comp[0] = (uint8_t)((save & ~0x1Cu) | (6u << 2));
    r = CMFAST2_decompress(comp, cl, out, n);
    check(r == 0 && strcmp(CMFAST2_error(), "ok") != 0, name, "bad filter rejected");
    comp[0] = save;
    if (n > 0) {
        comp[1] ^= 0x01;
        r = CMFAST2_decompress(comp, cl, out, n);
        check(r == 0 && strcmp(CMFAST2_error(), "ok") != 0, name, "crc mismatch rejected");
        comp[1] ^= 0x01;
    }

    /* Random payload mutations: either rejected or decoded safely (CRC
     * guarantees a success can only reproduce the original bytes). */
    if (cl > 5 && n > 0) {
        uint32_t x = 0x12345678u ^ (uint32_t)cl;
        for (int it = 0; it < 24; it++) {
            x = x * 1664525u + 1013904223u;
            size_t pos = 5 + (x % (cl - 5));
            comp[pos] ^= (uint8_t)(1u << ((x >> 24) & 7u));
            memset(out, 0x5A, n + 16);
            r = CMFAST2_decompress(comp, cl, out, n);
            int ok = (r == n && strcmp(CMFAST2_error(), "ok") == 0);
            if (r != 0 || strcmp(CMFAST2_error(), "ok") == 0) {
                check(ok && memcmp(out, src, n) == 0, name, "mutation misdecode");
                for (size_t i = 0; i < 16; i++)
                    check(out[n + i] == 0x5A, name, "mutation overrun");
            } else {
                check(strcmp(CMFAST2_error(), "ok") != 0, name, "mutation error");
            }
            comp[pos] ^= (uint8_t)(1u << ((x >> 24) & 7u));
        }
    }
    free(comp);
    free(out);
}

static void make_record(uint8_t *b, size_t n) {
    size_t i = 0;
    unsigned line = 0;
    while (i < n) {
        char tmp[80];
        int m = snprintf(tmp, sizeof tmp, "KEY%06u", line);
        for (int k = 0; k < 64 && i < n; k++) {
            if (k < 40) b[i++] = (uint8_t)('A' + (k % 26));
            else if (k < 58) b[i++] = (uint8_t)(tmp[k % m]);
            else if (i + 1 < n) { b[i++] = '\n'; break; }
            else b[i++] = (uint8_t)('0' + (k & 7));
        }
        line++;
    }
}

static void make_pe(uint8_t *b, size_t n) {
    memset(b, 0, n);
    b[0] = 'M'; b[1] = 'Z';
    b[0x3C] = 0x40;
    memcpy(b + 0x40, "PE\0\0", 4);
    b[0x44] = 0x4C; b[0x45] = 0x01; /* i386 */
    for (size_t i = 0x60; i + 5 <= n; i += 5) {
        b[i] = 0xE8;
        b[i + 1] = (uint8_t)(i * 7);
        b[i + 2] = 0x01;
        b[i + 3] = 0x00;
        b[i + 4] = 0xFF;
    }
}

int main(void) {
    static const size_t sizes[] = { 0, 1, 2, 3, 4, 5, 16, 31, 64, 255, 1024,
                                    4096, 20000 };
    uint8_t *buf = (uint8_t *)malloc(1 << 20);
    if (!buf) { printf("FAIL alloc\n"); return 1; }

    for (size_t si = 0; si < sizeof sizes / sizeof sizes[0]; si++) {
        size_t n = sizes[si];
        char name[64];
        fill_text(buf, n);
        snprintf(name, sizeof name, "text %zuB", n);
        check_roundtrip(buf, n, name, 0, 0);
        fill_rand(buf, n);
        snprintf(name, sizeof name, "rand %zuB", n);
        check_roundtrip(buf, n, name, 0, 0);
        for (size_t i = 0; i < n; i++) buf[i] = (uint8_t)(i % 7);
        snprintf(name, sizeof name, "rep %zuB", n);
        check_roundtrip(buf, n, name, 0, 0);
    }
    fill_text(buf, 200000);
    check_roundtrip(buf, 200000, "text 200K", 0, 0);

    make_record(buf, 131072);
    check_roundtrip(buf, 131072, "record 128K", 2, 0);

    make_pe(buf, 512);
    check_roundtrip(buf, 512, "pe x86 512B", 0, 1);

    /* Match-worthy stream (>1 MB, 128 KiB random block repeated 8x). */
    fill_rand(buf, 131072);
    for (size_t i = 131072; i < (1u << 20); i++) buf[i] = buf[i - 131072];
    check_roundtrip(buf, 1u << 20, "match 1MB", 1, 0);

    /* Argument and bound edge cases. */
    uint8_t small[8] = {0};
    check(CMFAST2_compress(NULL, 10, small, sizeof small) == 0, "args", "null src");
    check(CMFAST2_decompress(NULL, 10, small, 10) == 0, "args", "null dec src");
    fill_text(buf, 100);
    check(CMFAST2_compress(buf, 100, small, sizeof small) == 0, "cap", "tiny dst cap");
    check(strcmp(CMFAST2_error(), "ok") != 0, "cap", "tiny cap error");
    check(CMFAST2_decompress(small, 4, buf, 100) == 0, "trunc", "clen<5 rejected");
    check(strcmp(CMFAST2_error(), "ok") != 0, "trunc", "clen<5 error");
    check(CMFAST2_compressBound(SIZE_MAX) == 0, "bound", "overflow bound");

    free(buf);
    if (fails) { printf("cmfast2test: %d failures\n", fails); return 1; }
    printf("cmfast2test passed\n");
    return 0;
}
