/* microbench: isolate range-coder cost. */
#include "echo.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
int main(int argc, char **argv) {
    size_t len = argc > 1 ? (size_t)strtoul(argv[1], NULL, 10) : 177500;
    int reps = argc > 2 ? atoi(argv[2]) : 3;
    uint8_t *in = malloc(len);
    for (size_t i = 0; i < len; i++) in[i] = (uint8_t)(i * 31 + (i >> 7));
    echo_init_tables();
    double best = 1e30;
    for (int r = 0; r < reps; r++) {
        EchoEncoder e; echo_enc_init(&e);
        clock_t t0 = clock();
        for (size_t i = 0; i < len; i++) {
            uint8_t b = in[i];
            for (int j = 0; j < 8; j++) echo_enc_bit(&e, 2048, (b >> (7-j)) & 1);
        }
        echo_enc_flush(&e);
        double s = (double)(clock()-t0)/CLOCKS_PER_SEC;
        if (s < best) best = s;
        echo_enc_free(&e);
    }
    printf("rc only: len=%zu time=%.4fs (%.2f MB/s)\n", len, best, len/best/1e6);
    free(in);
    return 0;
}
