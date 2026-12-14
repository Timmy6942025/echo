#include "fb.h"
#include <stdio.h>
#include <stdlib.h>
unsigned long long fb_corr_fwd = 0, fb_corr_bwd = 0, fb_corr_syms = 0;
int main(int argc, char **argv)
{
    FILE *f = fopen(argv[1], "rb");
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *src = malloc(sz), *enc = malloc(sz * 2), *dec = malloc(sz);
    fread(src, 1, sz, f); fclose(f);
    size_t enclen;
    fb_encode(src, sz, enc, &enclen);
    fb_decode(enc, enclen, dec, sz);
    printf("n=%ld fwd=%llu bwd=%llu mean_sym=%llu\n", sz, fb_corr_fwd, fb_corr_bwd,
           fb_corr_syms / (unsigned long long)sz);
    return 0;
}
