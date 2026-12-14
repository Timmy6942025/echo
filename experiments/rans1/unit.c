/* Unit test: byte-exact round-trip of the single-lane rANS coder. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
extern size_t r1_encode(const uint8_t*,size_t,uint8_t*,size_t);
extern size_t r1_decode(const uint8_t*,size_t,uint8_t*,size_t);

static int test(const char *name, const uint8_t *src, size_t n) {
    uint8_t *enc = malloc(n * 2 + 4096);
    uint8_t *dec = malloc(n + 16);
    size_t el = r1_encode(src, n, enc, n * 2 + 4096);
    size_t dl = r1_decode(enc, el, dec, n);
    int ok = (dl == n && (!n || !memcmp(src, dec, n)));
    printf("%-20s n=%-8zu enc=%-8zu %s\n", name, n, el, ok ? "PASS" : "FAIL");
    if (!ok && n && dl == n) {
        size_t first = 0;
        while (first < n && src[first] == dec[first]) first++;
        printf("   first mismatch at %zu: %02x vs %02x\n", first, src[first], dec[first]);
    }
    free(enc); free(dec);
    return ok;
}

int main(void) {
    int fails = 0;
    fails += !test("empty", (const uint8_t*)"", 0);
    fails += !test("one byte", (const uint8_t*)"A", 1);
    fails += !test("two bytes", (const uint8_t*)"AB", 2);
    fails += !test("short text", (const uint8_t*)"hello world", 11);
    {
        uint8_t buf[256];
        for (int i = 0; i < 256; i++) buf[i] = (uint8_t)i;
        fails += !test("all byte values", buf, 256);
        for (int i = 0; i < 256; i++) buf[i] = 'a';
        fails += !test("all same", buf, 256);
    }
    {
        uint8_t buf[5000];
        for (int i = 0; i < 5000; i++) buf[i] = (uint8_t)((i * 37 + 11) & 0xFF);
        fails += !test("pseudo-random", buf, 5000);
        for (int i = 0; i < 5000; i++) buf[i] = (uint8_t)('0' + (i % 10));
        fails += !test("digits", buf, 5000);
    }
    printf("\n%s\n", fails ? "UNIT TEST FAILED" : "all unit tests passed");
    return fails ? 1 : 0;
}
