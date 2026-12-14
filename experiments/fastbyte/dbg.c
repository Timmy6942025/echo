#include "fb.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(void)
{
    const char *path = "../../telemetry.txt";
    FILE *f = fopen(path, "rb");
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *src = malloc(sz), *enc = malloc(sz * 2), *dec = malloc(sz);
    fread(src, 1, sz, f); fclose(f);
    size_t enclen;
    fprintf(stderr, "=== ENCODE ===\n");
    fb_encode(src, sz, enc, &enclen);
    fprintf(stderr, "=== DECODE === enclen=%zu head:", enclen);
    for (int q = 0; q < 16; q++) fprintf(stderr, " %02x", enc[q]);
    fprintf(stderr, "\n");
    fb_decode(enc, enclen, dec, sz);
    size_t bad = 0;
    while (bad < (size_t)sz && src[bad] == dec[bad]) bad++;
    fprintf(stderr, "first bad at %zu src=%02x dec=%02x enclen=%zu\n", bad, src[bad], dec[bad], enclen);
    return 0;
}
