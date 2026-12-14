/* bench_components.c - isolate predictor sub-costs in the core copy. */
#define _POSIX_C_SOURCE 200809L
#include "echo.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC_RAW, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}
static uint8_t *slurp(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *p = malloc((size_t)n);
    if (fread(p, 1, (size_t)n, f) != (size_t)n) exit(1);
    fclose(f); *len = (size_t)n; return p;
}
static volatile uint64_t sink;
#define REPS 5

static double pred_loop(const uint8_t *in, size_t len, uint32_t mask, int push) {
    double best = 1e30;
    for (int r = 0; r < REPS; r++) {
        EchoPredictor *p = malloc(sizeof(*p)); echo_predictor_init(p);
        echo_predictor_set_mask(p, mask);
        double t0 = now();
        for (size_t i = 0; i < len; i++) {
            uint8_t b = in[i], cur = 0;
            echo_predictor_begin_byte(p);
            for (int j = 0; j < 8; j++) {
                int x = (b >> (7 - j)) & 1;
                sink += echo_predictor_predict(p, j, cur);
                echo_predictor_update(p, x);
                cur = (uint8_t)((cur << 1) | x);
            }
            if (push) echo_predictor_push_byte(p, b);
        }
        double dt = now() - t0; if (dt < best) best = dt;
        sink += echo_predictor_digest(p);
        echo_predictor_free(p); free(p);
    }
    return best;
}

static double pred_only(const uint8_t *in, size_t len, uint32_t mask) {
    /* begin_byte + predict only: no updates and no history advance. */
    double best = 1e30;
    for (int r = 0; r < REPS; r++) {
        EchoPredictor *p = malloc(sizeof(*p)); echo_predictor_init(p);
        echo_predictor_set_mask(p, mask);
        double t0 = now();
        for (size_t i = 0; i < len; i++) {
            uint8_t cur = 0;
            echo_predictor_begin_byte(p);
            for (int j = 0; j < 8; j++) {
                sink += echo_predictor_predict(p, j, cur);
                cur = (uint8_t)((cur << 1) | ((in[i] >> (7 - j)) & 1));
            }
        }
        double dt = now() - t0; if (dt < best) best = dt;
        echo_predictor_free(p); free(p);
    }
    return best;
}

static double push_only(const uint8_t *in, size_t len) {
    double best = 1e30;
    for (int r = 0; r < REPS; r++) {
        EchoPredictor *p = malloc(sizeof(*p)); echo_predictor_init(p);
        double t0 = now();
        for (size_t i = 0; i < len; i++) echo_predictor_push_byte(p, in[i]);
        double dt = now() - t0; if (dt < best) best = dt;
        sink += p->hist_len; echo_predictor_free(p); free(p);
    }
    return best;
}

static void rep(const char *name, double t, size_t len) {
    printf("%-40s %8.4f s  %8.3f MB/s\n", name, t, (double)len/t/1e6);
}

int main(int argc, char **argv) {
    echo_init_tables();
    const char *path = argc > 1 ? argv[1] : "/home/timmy/echo/telemetry.txt";
    size_t len; uint8_t *in = slurp(path, &len);
    printf("input %s: %zu bytes\n", path, len);

    double all    = pred_loop(in, len, 0, 1);
    double noent  = pred_loop(in, len, 0x0001FFFu, 1);
    double noflat = pred_loop(in, len, 0x003E000u, 1);
    double none   = pred_loop(in, len, 0x003FFFFu, 1);
    double prep   = pred_only(in, len, 0);
    double prep0  = pred_only(in, len, 0x003FFFFu);
    double push   = push_only(in, len);

    rep("predictor, all 18 models", all, len);
    rep("predictor, no byte-entry models", noent, len);
    rep("predictor, no flat models", noflat, len);
    rep("predictor, mixer bias + APM only", none, len);
    rep("predict only, all models, no update/push", prep, len);
    rep("predict only, no models, no update/push", prep0, len);
    rep("push_byte only", push, len);
    printf("derived costs (MB/s equivalent):\n");
    rep("  byte-entry models", all - noent, len);
    rep("  flat models", all - noflat, len);
    rep("  mixer + APM updates", all - none, len);
    rep("  update (all)", all - prep - push, len);
    (void)sink;
    free(in); return 0;
}
