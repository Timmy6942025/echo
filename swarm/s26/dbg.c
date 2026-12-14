#include "hybrid.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint8_t *slurp(const char *p, size_t *n) {
    FILE *f = fopen(p, "rb"); fseek(f, 0, SEEK_END); long s = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)s + 16); fread(b, 1, (size_t)s, f); fclose(f); *n = (size_t)s; return b;
}
int main(int argc, char **argv) {
    size_t n; uint8_t *src = slurp(argv[1], &n);
    size_t cap = HZ_compressBound(n) + 65536;
    uint8_t *enc = malloc(cap), *dec = malloc(n + 16);
    HZParams p; HZ_defaults(&p);
    size_t e = HZ_compress(src, n, enc, cap, &p);
    printf("enc=%zu\n", e);
    size_t d = HZ_decompress(enc, e, dec, n);
    printf("dec=%zu err=%s\n", d, HZ_error());
    if (d == n) {
        size_t i; for (i = 0; i < n; i++) if (src[i] != dec[i]) { printf("mismatch at %zu: %02x vs %02x\n", i, src[i], dec[i]); break; }
        if (i == n) printf("MATCH\n");
    }
    return 0;
}
