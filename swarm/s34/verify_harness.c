/* Verify compressed stream round-trips byte-exactly.
 * Usage: verify_harness MODE INFILE COMPRESSED
 *   MODE = lz | lzs | byte
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fastlz.h"
#include "fb.h"

static uint8_t *read_file(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(2); }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *p = malloc((size_t)sz ? (size_t)sz : 1);
    if (fread(p, 1, (size_t)sz, f) != (size_t)sz) { perror("fread"); exit(2); }
    fclose(f); *n = (size_t)sz; return p;
}

int main(int argc, char **argv) {
    if (argc != 4) { fprintf(stderr, "usage: MODE IN COMPRESSED\n"); return 2; }
    int mode;
    if (!strcmp(argv[1], "lz")) mode = 0;
    else if (!strcmp(argv[1], "lzs")) mode = 1;
    else if (!strcmp(argv[1], "byte")) mode = 2;
    else { fprintf(stderr, "bad mode\n"); return 2; }
    size_t n, cn;
    uint8_t *in = read_file(argv[2], &n), *cmp = read_file(argv[3], &cn);
    uint8_t *out = malloc(n + 16);
    int ok;
    if (mode == 2) ok = (fb_decode(cmp, cn, out, n) == 0);
    else ok = (FLZ_decompress(cmp, cn, out, n) == n);
    if (ok) ok = (memcmp(in, out, n) == 0);
    printf("%s roundtrip=%s n=%zu compressed=%zu\n", argv[1], ok ? "OK" : "FAIL", n, cn);
    free(in); free(cmp); free(out);
    return ok ? 0 : 1;
}
