/* End-to-end benchmark: CRC32C overhead in ESP/1 (proto.c) and ESP/2
 * (session.c, incl. fastlz/LZ framing).  Measures COMPACT (no CRC) vs
 * ROBUST (CRC32C trailer) at 1 KiB / 64 KiB / 1 MiB.
 *
 * Build with the copied core sources in this directory:
 *   gcc -O2 -march=native -std=c11 -o e2ebench e2ebench.c \
 *       proto.c session.c echo.c numeric.c fb.c fastlz.c -lm
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include "echo.h"
#include "proto.h"
#include "session.h"
#include "fastlz.h"

static double now_s(void) {
    /* CPU time, not wall time: immune to preemption on this loaded host. */
    struct timespec ts; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

static uint8_t *g_input;
static size_t g_inlen;

static void load_input(const char *path, size_t want) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(1); }
    g_input = malloc(want + 8);
    g_inlen = fread(g_input, 1, want, f);
    fclose(f);
    while (g_inlen < want) g_input[g_inlen++] = (uint8_t)(g_inlen * 37 + 11);
    if (g_inlen > want) g_inlen = want;
}

/* ---------------- ESP/1 stream (proto.c) ---------------- */
static void bench_proto(size_t len, EchoProfile wire, int iters,
                        double *enc_ns, double *dec_ns, size_t *frame_bytes) {
    EchoStreamEncoder e; EchoStreamDecoder d; EchoBuf out, dec;
    double be = 1e9, bd = 1e9;

    for (int rep = 0; rep < 3; rep++) {
        echo_stream_enc_init(&e, wire, 0);
        echo_stream_dec_init(&d, wire);
        echo_buf_init(&out); echo_buf_init(&dec);

        double t0 = now_s();
        for (int i = 0; i < iters; i++)
            if (echo_stream_encode(&e, g_input, len, &out) != ECHO_OK) { fprintf(stderr,"enc fail\n"); exit(1); }
        double t1 = now_s();

        size_t off = 0, consumed = 0;
        for (int i = 0; i < iters; i++) {
            size_t flen = 0;
            if (echo_frame_length(out.data + off, out.len - off, wire, &flen) != ECHO_OK) {
                fprintf(stderr, "frame_length fail i=%d off=%zu\n", i, off); exit(1);
            }
            echo_buf_clear(&dec);
            if (echo_stream_decode(&d, out.data + off, flen, &dec, &consumed) != ECHO_OK ||
                dec.len != len || memcmp(dec.data, g_input, len) != 0) {
                fprintf(stderr, "proto decode/verify fail i=%d wire=%d\n", i, wire); exit(1);
            }
            off += flen;
        }
        double t2 = now_s();
        if (off != out.len) { fprintf(stderr, "proto off mismatch %zu vs %zu\n", off, out.len); exit(1); }

        double de = (t1 - t0) / iters, dd2 = (t2 - t1) / iters;
        if (de < be) be = de;
        if (dd2 < bd) bd = dd2;
        *frame_bytes = out.len / iters;
        echo_buf_free(&out); echo_buf_free(&dec);
        echo_stream_enc_free(&e); echo_stream_dec_free(&d);
    }
    *enc_ns = be * 1e9; *dec_ns = bd * 1e9;
}

/* ---------------- ESP/2 session, LZ (fastlz) framing ---------------- */
static void bench_session(size_t len, EchoProfile wire, unsigned prof, int iters,
                          double *enc_ns, double *dec_ns, size_t *frame_bytes) {
    EchoSessionEncoder s; EchoSessionDecoder d; EchoBuf out, dec;
    double be = 1e9, bd = 1e9;

    for (int rep = 0; rep < 3; rep++) {
        echo_session_enc_init(&s, wire, prof, 0, 0);
        echo_session_dec_init(&d, wire);
        echo_buf_init(&out); echo_buf_init(&dec);

        double t0 = now_s();
        for (int i = 0; i < iters; i++)
            if (echo_session_send(&s, 0, g_input, len, &out) != ECHO_OK) { fprintf(stderr,"send fail\n"); exit(1); }
        double t1 = now_s();

        size_t off = 0;
        for (int i = 0; i < iters; i++) {
            size_t flen = 0;
            if (echo_session_frame_length(out.data + off, out.len - off, &flen) != ECHO_OK) {
                fprintf(stderr, "session frame_length fail i=%d off=%zu\n", i, off); exit(1);
            }
            echo_buf_clear(&dec);
            uint16_t stream = 0;
            EchoStatus st = echo_session_recv(&d, out.data + off, flen, &dec, &stream);
            if (st != ECHO_OK || dec.len != len || memcmp(dec.data, g_input, len) != 0) {
                fprintf(stderr, "session decode/verify fail i=%d wire=%d st=%d\n", i, wire, st); exit(1);
            }
            off += flen;
        }
        double t2 = now_s();
        if (off != out.len) { fprintf(stderr, "session off mismatch %zu vs %zu\n", off, out.len); exit(1); }

        double de = (t1 - t0) / iters, dd2 = (t2 - t1) / iters;
        if (de < be) be = de;
        if (dd2 < bd) bd = dd2;
        *frame_bytes = out.len / iters;
        echo_buf_free(&out); echo_buf_free(&dec);
        echo_session_enc_free(&s); echo_session_dec_free(&d);
    }
    *enc_ns = be * 1e9; *dec_ns = bd * 1e9;
}

static void row(const char *label, size_t len, size_t frame, double enc, double dec) {
    printf("%-22s %9zu %9zu %10.1f %10.1f %10.1f %8.3f %8.1f\n",
           label, len, frame, enc, dec, enc + dec,
           (enc + dec) / (double)len, (double)len / ((enc + dec) * 1e-9) / 1e6);
}

int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "input_1m.bin";
    load_input(path, 1048576);
    printf("%-22s %9s %9s %10s %10s %10s %8s %8s\n",
           "case", "msg_B", "frame_B", "enc_ns", "dec_ns", "total_ns", "ns/byte", "MB/s");
    size_t sizes[] = {1024, 65536, 1048576};
    int iters[]  = {60, 12, 2};

    for (size_t i = 0; i < 3; i++) {
        size_t len = sizes[i]; int it = iters[i];
        double e1,d1,e2,d2,e3,d3,e4,d4;
        size_t f1,f2,f3,f4;
        bench_proto(len, ECHO_PROFILE_COMPACT, it, &e1,&d1,&f1);
        bench_proto(len, ECHO_PROFILE_ROBUST,  it, &e2,&d2,&f2);
        printf("\n");
        row("proto/compact", len, f1, e1, d1);
        row("proto/robust(crc)", len, f2, e2, d2);
        printf("\n");
        bench_session(len, ECHO_PROFILE_COMPACT, ECHO_PROFILE_LZ, it, &e3,&d3,&f3);
        bench_session(len, ECHO_PROFILE_ROBUST,  ECHO_PROFILE_LZ, it, &e4,&d4,&f4);
        row("session/lz/compact", len, f3, e3, d3);
        row("session/lz/robust", len, f4, e4, d4);
        printf("\n");
    }
    free(g_input);
    return 0;
}
