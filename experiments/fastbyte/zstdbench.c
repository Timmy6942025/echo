#include <stdint.h>
/* In-process zstd -1 baseline with the same 3-repeat timing methodology. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
/* Minimal declarations (no zstd headers installed on this box). */
size_t ZSTD_compress(void *, size_t, const void *, size_t, int);
size_t ZSTD_decompress(void *, size_t, const void *, size_t);
unsigned ZSTD_isError(size_t);
size_t ZSTD_compressBound(size_t);

static uint64_t nsnow(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

int main(int argc, char **argv)
{
    FILE *f = fopen(argv[1], "rb");
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *src = malloc(n), *cmp = malloc(ZSTD_compressBound(n)), *dec = malloc(n);
    fread(src, 1, n, f); fclose(f);
    size_t clen = ZSTD_compress(cmp, ZSTD_compressBound(n), src, n, 1);
    if (ZSTD_isError(clen)) return 1;
    size_t dlen = ZSTD_decompress(dec, n, cmp, clen);
    if (dlen != (size_t)n || memcmp(src, dec, n)) return 2;
    uint64_t se = 0, sd = 0;
    for (int r = 0; r < 3; r++) {
        uint64_t t0 = nsnow();
        ZSTD_compress(cmp, ZSTD_compressBound(n), src, n, 1);
        uint64_t t1 = nsnow();
        ZSTD_decompress(dec, n, cmp, clen);
        uint64_t t2 = nsnow();
        se += t1 - t0;
        sd += t2 - t1;
    }
    printf("%s n=%ld enc=%zu e_ns=%llu d_ns=%llu rt=1\n", argv[1], n, clen,
           (unsigned long long)(se / 3), (unsigned long long)(sd / 3));
    return 0;
}
