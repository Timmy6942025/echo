/* Reference harness built against the UNMODIFIED core proto.c.
 * Used only to confirm that TINY_MODE=0 produces byte-identical frames. */
#include "proto.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static EchoBuf read_all(void) {
    EchoBuf b;
    echo_buf_init(&b);
    uint8_t tmp[65536];
    size_t n;
    while ((n = fread(tmp, 1, sizeof(tmp), stdin)) > 0) echo_buf_append(&b, tmp, n);
    return b;
}

int main(int argc, char **argv) {
    if (argc >= 3 && strcmp(argv[1], "senc") == 0) {
        size_t msz = (size_t)strtoul(argv[2], NULL, 10);
        EchoBuf in = read_all();
        EchoStreamEncoder e;
        echo_stream_enc_init(&e, ECHO_PROFILE_COMPACT, 0);
        EchoBuf out;
        echo_buf_init(&out);
        clock_t t0 = clock();
        for (size_t off = 0; off < in.len; off += msz)
            echo_stream_encode(&e, in.data + off, msz, &out);
        double secs = (double)(clock() - t0) / CLOCKS_PER_SEC;
        fwrite(out.data, 1, out.len, stdout);
        fprintf(stderr, "enc wire=%zu frames=%u core_secs=%.6f mode=core\n",
                out.len, e.frames, secs);
        return 0;
    }
    if (argc >= 4 && strcmp(argv[1], "sdec") == 0) {
        size_t msz = (size_t)strtoul(argv[2], NULL, 10);
        size_t expected = (size_t)strtoul(argv[3], NULL, 10);
        EchoBuf in = read_all();
        EchoStreamDecoder d;
        echo_stream_dec_init(&d, ECHO_PROFILE_COMPACT);
        EchoBuf out;
        echo_buf_init(&out);
        clock_t t0 = clock();
        size_t off = 0, frames = 0;
        while (off < in.len) {
            size_t flen = 0;
            if (echo_frame_length(in.data + off, in.len - off,
                                  ECHO_PROFILE_COMPACT, &flen) != ECHO_OK) return 3;
            size_t used = 0;
            if (echo_stream_decode(&d, in.data + off, flen, &out, &used) != ECHO_OK)
                return 4;
            off += flen;
            frames++;
        }
        double secs = (double)(clock() - t0) / CLOCKS_PER_SEC;
        fwrite(out.data, 1, out.len, stdout);
        int ok = (out.len == expected);
        fprintf(stderr, "dec frames=%zu raw=%zu core_secs=%.6f %s mode=core\n",
                frames, out.len, secs, ok ? "OK" : "MISMATCH");
        return ok ? 0 : 5;
    }
    return 1;
}
