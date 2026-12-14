#include "fb.h"
#include <stdio.h>
#include <stdlib.h>
int main(int argc, char **argv)
{
    FILE *f = fopen(argv[1], "rb");
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *s = malloc(n), *d = malloc((size_t)n * 20);
    fread(s, 1, n, f); fclose(f);
    size_t len;
    int r = fb_encode(s, n, d, &len);
    printf("r=%d n=%ld enclen=%zu ratio=%.3f\n", r, n, len, (double)len / n);
    return 0;
}
