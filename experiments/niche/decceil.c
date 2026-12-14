/* Decode ceiling microbenchmark: the range coder alone, with a constant
 * 0.5 probability (no predictor, no model lookups, no memory traffic).
 * If even this cannot match zstd, no predictor-level tweak can close the
 * decode-throughput gap without replacing the bit-level coder. */
#include "echo.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

int main(int argc, char **argv) {
    size_t n = argc > 1 ? (size_t)strtoul(argv[1], NULL, 10) : 1000000;
    int reps = argc > 2 ? atoi(argv[2]) : 5;
    echo_init_tables();

    EchoEncoder e;
    echo_enc_init(&e);
    for (size_t i = 0; i < n; i++)
        for (int j = 0; j < 8; j++)
            echo_enc_bit(&e, 32768, (int)((i + j) & 1));
    echo_enc_flush(&e);
    printf("coded_bits=%zu stream_bytes=%zu\n", n * 8, e.bw.len);

    double best = 1e9;
    unsigned long long checksum = 0;
    for (int r = 0; r < reps; r++) {
        EchoDecoder d;
        echo_dec_init(&d, e.bw.data, e.bw.len);
        clock_t t0 = clock();
        for (size_t i = 0; i < n; i++)
            for (int j = 0; j < 8; j++)
                checksum += (unsigned)echo_dec_bit(&d, 32768);
        double s = (double)(clock() - t0) / CLOCKS_PER_SEC;
        if (s < best) best = s;
        echo_dec_free(&d);
    }
    printf("decode_seconds=%.4f decode_MBps=%.3f checksum=%llu\n",
           best, n / best / 1e6, checksum);
    echo_enc_free(&e);
    return 0;
}
