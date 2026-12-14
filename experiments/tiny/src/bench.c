/* Tiny-message framing harness.
 *
 * Commands (all byte counts/wire formats are produced by this binary):
 *   probe SIZE                 clen-plen histogram for SIZE-byte messages
 *   senc  SIZE BATCH           stdin=raw messages -> stdout=framed stream
 *   sdec  SIZE BATCH EXPECTED  stdin=framed stream -> stdout=raw messages
 *
 * The wire format is selected at compile time with -DTINY_MODE=N (0..4).
 * sdec always walks the stream with echo_frame_length() before decoding.
 */
#include "proto.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifndef TINY_MODE
#define TINY_MODE 0
#endif

static EchoBuf read_all(void) {
    EchoBuf b;
    echo_buf_init(&b);
    uint8_t tmp[65536];
    size_t n;
    while ((n = fread(tmp, 1, sizeof(tmp), stdin)) > 0) echo_buf_append(&b, tmp, n);
    return b;
}

static double now_sec(void) { return (double)clock() / CLOCKS_PER_SEC; }

static int probe(size_t msgsize) {
    EchoBuf in = read_all();
    if (msgsize == 0 || in.len % msgsize) {
        fprintf(stderr, "probe: size must divide input length\n");
        return 2;
    }
    EchoPredictor p;
    echo_init_tables();
    echo_predictor_init(&p);
    size_t nmsg = in.len / msgsize;
    size_t total = 0;
    long hist[64] = {0};
    for (size_t i = 0; i < nmsg; i++) {
        size_t clen = 0;
        uint8_t *c = echo_encode(in.data + i * msgsize, msgsize, &clen, &p);
        if (!c) return 3;
        int d = (int)clen - (int)msgsize;
        if (d < -32 || d > 31) d = 32; /* that hist slot means "out of range" */
        hist[d + 32]++;
        total += clen;
        free(c);
    }
    printf("messages=%zu raw=%zu coded=%zu\n", nmsg, in.len, total);
    for (int i = 0; i < 64; i++)
        if (hist[i]) printf("clen-plen=%+d count=%ld\n", i - 32, hist[i]);
    echo_predictor_free(&p);
    echo_buf_free(&in);
    return 0;
}

/* Framing audit: walk every frame, then probe every truncated prefix.
 * echo_frame_length must never report a frame longer than the bytes given. */
static int frametest(void) {
    EchoBuf in = read_all();
    size_t off = 0, frames = 0;
    while (off < in.len) {
        size_t flen = 0;
        EchoStatus st = echo_frame_length(in.data + off, in.len - off,
                                          ECHO_PROFILE_COMPACT, &flen);
        if (st != ECHO_OK || flen == 0) {
            fprintf(stderr, "frametest: walk failed at %zu (st=%d)\n", off, st);
            return 2;
        }
        off += flen;
        frames++;
    }
    size_t bad = 0;
    for (size_t L = 0; L < in.len; L++) {
        size_t flen = 0;
        EchoStatus st = echo_frame_length(in.data, L, ECHO_PROFILE_COMPACT, &flen);
        if (st == ECHO_OK && flen > L) bad++;
    }
    printf("frametest frames=%zu bytes=%zu trunc_bad=%zu\n", frames, in.len, bad);
    echo_buf_free(&in);
    return bad ? 3 : 0;
}

static int senc(size_t msgsize, size_t batch) {
    EchoBuf in = read_all();
    if (msgsize == 0 || in.len % msgsize || batch == 0) {
        fprintf(stderr, "senc: bad size/batch\n");
        return 2;
    }
    EchoStreamEncoder e;
    echo_stream_enc_init_tiny(&e, ECHO_PROFILE_COMPACT, 0, batch);
    EchoBuf out;
    echo_buf_init(&out);
    double t0 = now_sec();
    for (size_t off = 0; off < in.len; off += msgsize) {
        if (echo_stream_encode_batch(&e, in.data + off, msgsize, &out, batch) != ECHO_OK) {
            fprintf(stderr, "senc: encode failed\n");
            return 3;
        }
    }
    if (echo_stream_flush(&e, &out) != ECHO_OK) {
        fprintf(stderr, "senc: flush failed\n");
        return 3;
    }
    double secs = now_sec() - t0;
    if (fwrite(out.data, 1, out.len, stdout) != out.len) return 4;
    fprintf(stderr, "enc wire=%zu frames=%u msgs=%u core_secs=%.6f mode=%d batch=%zu\n",
            out.len, e.frames, e.pending_total, secs, TINY_MODE, batch);
    echo_buf_free(&out);
    echo_stream_enc_free(&e);
    echo_buf_free(&in);
    return 0;
}

static int sdec(size_t msgsize, size_t batch, size_t expected) {
    EchoBuf in = read_all();
    EchoStreamDecoder d;
    echo_stream_dec_init(&d, ECHO_PROFILE_COMPACT);
    EchoBuf out;
    echo_buf_init(&out);

    /* Framing correctness: walk using echo_frame_length only. */
    size_t off = 0, frames = 0;
    double t0 = now_sec();
    while (off < in.len) {
        size_t flen = 0;
        EchoStatus st = echo_frame_length(in.data + off, in.len - off,
                                          ECHO_PROFILE_COMPACT, &flen);
        if (st != ECHO_OK || flen == 0) {
            fprintf(stderr, "sdec: frame_length failed at %zu (st=%d)\n", off, st);
            return 3;
        }
        size_t used = 0;
        st = echo_stream_decode(&d, in.data + off, flen, &out, &used);
        if (st != ECHO_OK || used != flen) {
            fprintf(stderr, "sdec: decode failed at %zu (st=%d used=%zu/%zu)\n",
                    off, st, used, flen);
            return 4;
        }
        off += flen;
        frames++;
    }
    double secs = now_sec() - t0;
    if (fwrite(out.data, 1, out.len, stdout) != out.len) return 5;
    int ok = (off == in.len && out.len == expected && frames == (expected / msgsize + batch - 1) / batch);
    fprintf(stderr, "dec frames=%zu raw=%zu expected=%zu core_secs=%.6f %s mode=%d\n",
            frames, out.len, expected, secs, ok ? "OK" : "MISMATCH", TINY_MODE);
    echo_buf_free(&out);
    echo_stream_dec_free(&d);
    echo_buf_free(&in);
    return ok ? 0 : 6;
}

int main(int argc, char **argv) {
    if (argc >= 2 && strcmp(argv[1], "frametest") == 0)
        return frametest();
    if (argc >= 2 && strcmp(argv[1], "probe") == 0 && argc >= 3)
        return probe((size_t)strtoul(argv[2], NULL, 10));
    if (argc >= 4 && strcmp(argv[1], "senc") == 0)
        return senc((size_t)strtoul(argv[2], NULL, 10),
                    (size_t)strtoul(argv[3], NULL, 10));
    if (argc >= 5 && strcmp(argv[1], "sdec") == 0)
        return sdec((size_t)strtoul(argv[2], NULL, 10),
                    (size_t)strtoul(argv[3], NULL, 10),
                    (size_t)strtoul(argv[4], NULL, 10));
    fprintf(stderr, "usage: %s frametest | probe SIZE | senc SIZE BATCH | sdec SIZE BATCH RAW\n", argv[0]);
    return 1;
}
