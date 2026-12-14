/* Minimal file-mode CLI for FastLZ: enc <in> <out>, dec <in> <out>. */
#include "fastlz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *p = (uint8_t *)malloc((size_t)sz + 64);
    if (fread(p, 1, (size_t)sz, f) != (size_t)sz) { perror("read"); exit(1); }
    fclose(f); *n = (size_t)sz; return p;
}
static void save(const char *path, const uint8_t *p, size_t n) {
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); exit(1); }
    fwrite(p, 1, n, f); fclose(f);
}
int main(int argc, char **argv) {
    if (argc != 4) { fprintf(stderr, "usage: %s enc|dec in out\n", argv[0]); return 2; }
    FLZParams params;
    FLZ_defaults(&params);
    const char *env = getenv("FLZ_PARAMS");
    if (env) {
        char buf[512];
        snprintf(buf, sizeof(buf), "%s", env);
        char *tok = strtok(buf, ",");
        while (tok) {
            char *eq = strchr(tok, '=');
            if (eq) {
                *eq = 0;
                int v = atoi(eq + 1);
                if (!strcmp(tok, "hb")) params.hashBits = v;
                else if (!strcmp(tok, "c")) params.candidates = v;
                else if (!strcmp(tok, "m")) params.minMatch = v;
                else if (!strcmp(tok, "lazy")) params.lazy = v;
                else if (!strcmp(tok, "r")) params.reps = v;
                else if (!strcmp(tok, "ins")) params.insLimit = v;
                else if (!strcmp(tok, "hbytes")) params.hashBytes = v;
                else if (!strcmp(tok, "ctx")) params.litCtx = v;
                else if (!strcmp(tok, "ofexact")) params.ofExact = v;
                else if (!strcmp(tok, "nearrep")) params.nearRep = v;
                else if (!strcmp(tok, "mm")) params.maxMatch = v;
            }
            tok = strtok(NULL, ",");
        }
    }
    size_t n;
    uint8_t *src = slurp(argv[2], &n);
    if (!strcmp(argv[1], "enc")) {
        uint8_t *dst = malloc(FLZ_compressBound(n));
        size_t cs = FLZ_compress(src, n, dst, FLZ_compressBound(n), &params);
        if (!cs) { fprintf(stderr, "compress: %s\n", FLZ_error()); return 1; }
        save(argv[3], dst, cs);
        fprintf(stderr, "%zu -> %zu\n", n, cs);
        free(dst);
    } else if (!strcmp(argv[1], "dec")) {
        /* raw size is stored in the 4-byte header field at offset 4 */
        uint32_t raw = src[4] | (src[5] << 8) | (src[6] << 16) | ((uint32_t)src[7] << 24);
        uint8_t *dst = malloc((size_t)raw + 64);
        size_t ds = FLZ_decompress(src, n, dst, (size_t)raw + 64);
        if (!ds) { fprintf(stderr, "decompress: %s\n", FLZ_error()); return 1; }
        save(argv[3], dst, ds);
        free(dst);
    } else return 2;
    free(src);
    return 0;
}
