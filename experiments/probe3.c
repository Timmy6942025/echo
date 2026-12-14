/* Trace delta-model predictions for the first N bytes. */
#include "echo.h"
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
    long n = (argc > 2) ? atol(argv[2]) : 32;
    echo_init_tables();
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror("fopen"); return 1; }
    uint8_t in[4096];
    size_t got = fread(in, 1, sizeof(in), f); fclose(f);
    if ((size_t)n > got) n = (long)got;
    EchoPredictor p; echo_predictor_init(&p);
    for (long i = 0; i < n; i++) {
        uint8_t cur = 0, b = in[i];
        echo_predictor_begin_byte(&p);
        printf("byte %3ld pos=%lu b=%02x val_prev=%04x cnt[-3..3]="
               "%u,%u,%u,%u,%u,%u,%u\n", i, (unsigned long)p.pos, b, p.val_prev,
               p.delta_cnt[0],p.delta_cnt[1],p.delta_cnt[2],p.delta_cnt[3],
               p.delta_cnt[4],p.delta_cnt[5],p.delta_cnt[6]);
        for (int j = 0; j < 8; j++) {
            int x = (b >> (7 - j)) & 1;
            uint16_t pi = echo_predictor_predict(&p, j, cur);
            printf("  j=%d cur=%02x pd=%4u pmix=%4u pfin=%5u x=%d\n",
                   j, cur, p.bs.p12[17], p.bs.p_mix12, pi, x);
            echo_predictor_update(&p, x);
            cur = (uint8_t)((cur << 1) | x);
        }
        echo_predictor_push_byte(&p, b);
    }
    echo_predictor_free(&p);
    return 0;
}
