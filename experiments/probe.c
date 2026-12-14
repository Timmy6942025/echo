/* Debug harness: compress a file with a chosen drop-mask.
 * Usage: ./probe FILE MASK   (MASK hex, bit k disables model k)
 */
#include "echo.h"
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: probe FILE MASK\n"); return 1; }
    echo_init_tables();
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror("fopen"); return 1; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *in = malloc(n ? n : 1);
    if (fread(in, 1, n, f) != (size_t)n) { perror("fread"); return 1; }
    fclose(f);
    EchoPredictor p; echo_predictor_init(&p);
    uint32_t mask = (uint32_t)strtoul(argv[2], NULL, 0);
    echo_predictor_set_mask(&p, mask);
    size_t outlen; uint8_t *out = echo_encode(in, n, &outlen, &p);
    printf("%s mask=%x -> %zu bytes (%.4f bits/byte)\n", argv[1], mask,
           outlen, (double)outlen * 8 / n);
    free(out); free(in); echo_predictor_free(&p);
    return 0;
}
