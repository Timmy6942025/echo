/* Debug harness: per-bit log-loss of individual model predictions.
 * Usage: ./probe2 FILE [MASK]
 */
#include "echo.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: probe2 FILE [MASK]\n"); return 1; }
    echo_init_tables();
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror("fopen"); return 1; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *in = malloc(n ? n : 1);
    if (fread(in, 1, n, f) != (size_t)n) { perror("fread"); return 1; }
    fclose(f);
    EchoPredictor p; echo_predictor_init(&p);
    echo_predictor_set_mask(&p, argc > 2 ? (uint32_t)strtoul(argv[2], NULL, 0) : 0);
    double ll[ECHO_NMODELS] = {0}, llf = 0, llmix = 0;
    long cnt[ECHO_NMODELS] = {0};
    for (long i = 0; i < n; i++) {
        uint8_t cur = 0, b = in[i];
        echo_predictor_begin_byte(&p);
        for (int j = 0; j < 8; j++) {
            int x = (b >> (7 - j)) & 1;
            uint16_t pi = echo_predictor_predict(&p, j, cur);
            for (int k = 0; k < ECHO_NMODELS; k++) {
                if (p.apos[k] == 0xFF) continue;
                int v = p.bs.p12[k];
                if (v < 1) v = 1; if (v > 4095) v = 4095;
                ll[k] -= log2((double)(x ? v : 4096 - v) / 4096.0);
                cnt[k]++;
            }
            int v = p.bs.p_mix12;
            if (v < 1) v = 1; if (v > 4095) v = 4095;
            llmix -= log2((double)(x ? v : 4096 - v) / 4096.0);
            v = pi;
            if (v < 1) v = 1; if (v > 65535) v = 65535;
            llf -= log2((double)(x ? v : 65536 - v) / 65536.0);
            echo_predictor_update(&p, x);
            cur = (uint8_t)((cur << 1) | x);
        }
        echo_predictor_push_byte(&p, b);
    }
    printf("%s n=%ld  final=%.1f bits  mix=%.1f bits (%.3f bits/byte)\n",
           argv[1], n, llf, llmix, llf / n);
    for (int k = 0; k < ECHO_NMODELS; k++)
        if (cnt[k]) printf("  model %2d: %9.1f bits (%.3f bits/byte)\n",
                           k, ll[k], ll[k] / n);
    echo_predictor_free(&p); free(in);
    return 0;
}
