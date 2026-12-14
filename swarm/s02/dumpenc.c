/* Encode FILE and write the raw fb stream to OUT (for byte-exact comparison
 * between baseline and optimized coder). Usage: dumpenc IN OUT */
#include "fb.h"
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
    if (argc != 3) return 1;
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 1; }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *src = malloc((size_t)sz);
    if (fread(src, 1, (size_t)sz, f) != (size_t)sz) return 1;
    fclose(f);
    uint8_t *enc = malloc((size_t)sz * 2 + 4096);
    size_t dl = 0;
    if (fb_encode(src, (size_t)sz, enc, &dl)) return 2;
    FILE *o = fopen(argv[2], "wb");
    if (!o) { perror(argv[2]); return 1; }
    fwrite(enc, 1, dl, o);
    fclose(o);
    return 0;
}
