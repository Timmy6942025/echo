/* maskbench <file> <drop_mask_hex> [reps]
 * Encodes <file> with the given model drop mask, prints enc size and CPU
 * time (best of reps), and verifies enc->dec->cmp. */
#include "echo.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static uint8_t *read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror("fopen"); exit(1); }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = malloc(n ? (size_t)n : 1);
    if (!buf) abort();
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) { perror("fread"); exit(1); }
    fclose(f);
    *len = (size_t)n;
    return buf;
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: maskbench file mask [reps]\n"); return 1; }
    size_t len;
    uint8_t *in = read_file(argv[1], &len);
    uint32_t mask = (uint32_t)strtoul(argv[2], NULL, 16);
    int reps = argc > 3 ? atoi(argv[3]) : 3;
    if (reps < 1) reps = 1;
    echo_init_tables();
    double best = 1e30;
    size_t elen = 0;
    uint8_t *enc = NULL;
    for (int r = 0; r < reps; r++) {
        EchoPredictor p;
        echo_predictor_init(&p);
        echo_predictor_set_mask(&p, mask);
        clock_t t0 = clock();
        size_t l = 0;
        uint8_t *e = echo_encode(in, len, &l, &p);
        double secs = (double)(clock() - t0) / CLOCKS_PER_SEC;
        echo_predictor_free(&p);
        if (secs < best) { best = secs; elen = l; free(enc); enc = e; }
        else free(e);
    }
    EchoPredictor p;
    echo_predictor_init(&p);
    echo_predictor_set_mask(&p, mask);
    size_t dlen = 0;
    uint8_t *dec = echo_decode(enc, elen, &dlen, &p, len);
    echo_predictor_free(&p);
    int ok = (dlen == len && memcmp(dec, in, len) == 0);
    printf("%s mask=%08x len=%zu enc=%zu time=%.4fs (%.2f MB/s) rt=%s\n",
           argv[1], mask, len, elen, best, len / best / 1e6,
           ok ? "OK" : "FAIL");
    free(dec); free(enc); free(in);
    return ok ? 0 : 1;
}
