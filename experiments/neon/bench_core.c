/* bench_core.c - decompose Echo encode cost (core copy, no core edits). */
#define _POSIX_C_SOURCE 200809L
#include "echo.h"
#include <arm_neon.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC_RAW, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static uint8_t *slurp(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *p = malloc((size_t)n ? (size_t)n : 1);
    if (fread(p, 1, (size_t)n, f) != (size_t)n) { perror("fread"); exit(1); }
    fclose(f); *len = (size_t)n; return p;
}

static volatile uint64_t sink;

#define REPS 5
#define BEST(loop, body) do { \
    double best_ = 1e30; \
    for (int r_ = 0; r_ < REPS; r_++) { \
        body; \
        double t0_ = now(); \
        loop \
        double dt_ = now() - t0_; \
        if (dt_ < best_) best_ = dt_; \
    } \
    sink = (uint64_t)(best_ * 1e9); \
} while (0)

static void report(const char *name, double sec, size_t bytes, size_t bits) {
    printf("%-34s %8.4f s  %8.3f MB/s  %9.3f Mbit/s\n",
           name, sec, (double)bytes / sec / 1e6, (double)bits / sec / 1e6);
}

int main(int argc, char **argv) {
    echo_init_tables();
    const char *path = argc > 1 ? argv[1] : "/home/timmy/echo/telemetry.txt";
    size_t len; uint8_t *in = slurp(path, &len);
    size_t bits = len * 8;
    printf("input %s: %zu bytes\n", path, len);

    /* 1. Full encode, repeated with a freshly initialised predictor. */
    {
        double best = 1e30; size_t outlen = 0;
        for (int r = 0; r < REPS; r++) {
            EchoPredictor *p = malloc(sizeof(*p));
            echo_predictor_init(p);
            double t0 = now();
            uint8_t *out = echo_encode(in, len, &outlen, p);
            double dt = now() - t0;
            if (dt < best) best = dt;
            sink += out[outlen ? outlen - 1 : 0];
            free(out); echo_predictor_free(p); free(p);
        }
        report("full echo_encode", best, len, bits);
        printf("   compressed size %zu B\n", outlen);
    }

    /* 2. Predictor only: all begin/predict/update/push work, no coder. */
    uint16_t *probs = malloc(len * 8 * sizeof(*probs));
    {
        double best = 1e30;
        for (int r = 0; r < REPS; r++) {
            EchoPredictor *p = malloc(sizeof(*p));
            echo_predictor_init(p);
            double t0 = now();
            for (size_t i = 0; i < len; i++) {
                uint8_t b = in[i], cur = 0;
                echo_predictor_begin_byte(p);
                for (int j = 0; j < 8; j++) {
                    int x = (b >> (7 - j)) & 1;
                    uint16_t pr = echo_predictor_predict(p, j, cur);
                    probs[i * 8 + j] = pr;
                    echo_predictor_update(p, x);
                    cur = (uint8_t)((cur << 1) | x);
                }
                echo_predictor_push_byte(p, b);
            }
            double dt = now() - t0;
            if (dt < best) best = dt;
            sink += echo_predictor_digest(p);
            echo_predictor_free(p); free(p);
        }
        report("predictor only (no coder)", best, len, bits);
    }

    /* 3. Range coder only, with the exact probabilities from (2). */
    {
        double best = 1e30;
        for (int r = 0; r < REPS; r++) {
            EchoEncoder e; echo_enc_init(&e);
            double t0 = now();
            for (size_t i = 0; i < len; i++)
                for (int j = 0; j < 8; j++) {
                    int x = (in[i] >> (7 - j)) & 1;
                    echo_enc_bit(&e, probs[i * 8 + j], x);
                }
            echo_enc_flush(&e);
            double dt = now() - t0;
            if (dt < best) best = dt;
            sink += e.bw.len;
            echo_enc_free(&e);
        }
        report("RC only (real probs)", best, len, bits);
    }

    /* 4. Range coder only, p=2048 for every bit (widely used reference). */
    {
        double best = 1e30;
        for (int r = 0; r < REPS; r++) {
            EchoEncoder e; echo_enc_init(&e);
            double t0 = now();
            for (size_t i = 0; i < len; i++)
                for (int j = 0; j < 8; j++)
                    echo_enc_bit(&e, 2048, (in[i] >> (7 - j)) & 1);
            echo_enc_flush(&e);
            double dt = now() - t0;
            if (dt < best) best = dt;
            sink += e.bw.len;
            echo_enc_free(&e);
        }
        report("RC only (p=2048)", best, len, bits);
    }

    /* 5. RC only with p=0 or p=4096 (one renormalisation per bit, no
     *   64-bit multiply needed).  Upper bound of the bit-serial coder. */
    {
        double best = 1e30;
        for (int r = 0; r < REPS; r++) {
            EchoEncoder e; echo_enc_init(&e);
            double t0 = now();
            for (size_t i = 0; i < len; i++)
                for (int j = 0; j < 8; j++)
                    echo_enc_bit(&e, (in[i] >> (7 - j)) & 1 ? 4096 : 0,
                                 (in[i] >> (7 - j)) & 1);
            echo_enc_flush(&e);
            double dt = now() - t0;
            if (dt < best) best = dt;
            sink += e.bw.len;
            echo_enc_free(&e);
        }
        report("RC only (degenerate p)", best, len, bits);
    }

    free(probs); free(in);
    return 0;
}
