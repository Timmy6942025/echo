/* Echo loss-link experiment harness.
 *
 * Encodes a length-prefixed message file with Echo ESP/1 (robust) or ESP/2
 * (session) framing into a container of complete frames, and decodes a
 * possibly modified container, emitting per-frame delivery metadata.
 *
 * This is an instrument only: it links the local copies of the Echo sources
 * and does not change the codec itself.
 */
#include "echo.h"
#include "proto.h"
#include "session.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define CT_MAGIC 0x4C4F5353u  /* "LOSS" */

static void die(const char *s) { fprintf(stderr, "FATAL: %s\n", s); exit(1); }

static void put32(FILE *f, uint32_t v) {
    uint8_t b[4] = {(uint8_t)(v >> 24), (uint8_t)(v >> 16),
                    (uint8_t)(v >> 8), (uint8_t)v};
    if (fwrite(b, 1, 4, f) != 4) die("put32");
}
static uint32_t get32(FILE *f) {
    uint8_t b[4];
    if (fread(b, 1, 4, f) != 4) die("get32");
    return ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) |
           ((uint32_t)b[2] << 8) | (uint32_t)b[3];
}
static void append_frame(EchoBuf *cont, char type, const uint8_t *p, size_t n) {
    uint8_t t = (uint8_t)type;
    echo_buf_append(cont, &t, 1);
    uint8_t b[4] = {(uint8_t)(n >> 24), (uint8_t)(n >> 16),
                    (uint8_t)(n >> 8), (uint8_t)n};
    echo_buf_append(cont, b, 4);
    echo_buf_append(cont, p, n);
}

typedef struct { uint32_t len; uint8_t *data; } Msg;

static Msg *read_messages(const char *path, uint32_t *count) {
    FILE *f = fopen(path, "rb");
    if (!f) die("open messages");
    uint32_t n = get32(f);
    Msg *m = calloc(n ? n : 1, sizeof(Msg));
    if (!m) die("calloc messages");
    for (uint32_t i = 0; i < n; i++) {
        m[i].len = get32(f);
        m[i].data = malloc(m[i].len ? m[i].len : 1);
        if (!m[i].data) die("malloc message");
        if (m[i].len && fread(m[i].data, 1, m[i].len, f) != m[i].len)
            die("short message");
    }
    fclose(f);
    *count = n;
    return m;
}

static uint16_t frame_seq(const uint8_t *f, int mode) {
    if (mode == 0) return (uint16_t)((f[2] << 8) | f[3]);
    /* ESP/2: magic|verflags|seq32 */
    return (uint16_t)((uint32_t)f[2] << 24 | (uint32_t)f[3] << 16 |
                      (uint32_t)f[4] << 8 | f[5]);
}
static unsigned frame_flags(const uint8_t *f) { return f[1] & 0x0F; }

static void encode(const char *mpath, const char *cpath, int mode,
                   uint32_t sync, uint32_t digest, unsigned nstreams) {
    uint32_t nm = 0;
    Msg *msgs = read_messages(mpath, &nm);
    EchoBuf cont; echo_buf_init(&cont);
    FILE *f = fopen(cpath, "wb");
    if (!f) die("open container output");
    put32(f, CT_MAGIC); put32(f, nm);
    clock_t t0 = clock();

    if (mode == 0) {  /* ESP/1 robust */
        EchoStreamEncoder e;
        echo_stream_enc_init(&e, ECHO_PROFILE_ROBUST, sync);
        for (uint32_t i = 0; i < nm; i++) {
            EchoBuf out; echo_buf_init(&out);
            if (echo_stream_encode(&e, msgs[i].data, msgs[i].len, &out) != ECHO_OK)
                die("stream encode");
            append_frame(&cont, 'D', out.data, out.len);
            printf("E %u %u %u %u %u\n", i, e.seq - 1, msgs[i].len,
                   echo_crc32c(msgs[i].data, msgs[i].len),
                   frame_flags(out.data));
            echo_buf_free(&out);
        }
        echo_stream_enc_free(&e);
    } else {  /* ESP/2 session, mode 1 = compact wire, 2 = robust wire (CRC) */
        EchoSessionEncoder s;
        echo_session_enc_init(&s, mode == 2 ? ECHO_PROFILE_ROBUST
                                            : ECHO_PROFILE_COMPACT,
                              ECHO_PROFILE_MAX, sync, digest);
        for (uint32_t i = 0; i < nm; i++) {
            EchoBuf out; echo_buf_init(&out);
            if (echo_session_send(&s, (uint16_t)(i % nstreams),
                                  msgs[i].data, msgs[i].len, &out) != ECHO_OK)
                die("session send");
            append_frame(&cont, 'D', out.data, out.len);
            printf("E %u %u %u %u %u\n", i, s.seq - 1, msgs[i].len,
                   echo_crc32c(msgs[i].data, msgs[i].len),
                   frame_flags(out.data));
            echo_buf_free(&out);
        }
        echo_session_enc_free(&s);
    }
    double secs = (double)(clock() - t0) / CLOCKS_PER_SEC;
    if (fwrite(cont.data, 1, cont.len, f) != cont.len) die("write container");
    fclose(f);
    fprintf(stderr, "ENC mode=%d msgs=%u container=%zu bytes secs=%.6f\n",
            mode, nm, cont.len, secs);
    for (uint32_t i = 0; i < nm; i++) free(msgs[i].data);
    free(msgs); echo_buf_free(&cont);
}

static void decode(const char *cpath, int mode, uint32_t timeout,
                   const char *plainpath) {
    FILE *f = fopen(cpath, "rb");
    if (!f) die("open container input");
    if (get32(f) != CT_MAGIC) die("bad container magic");
    uint32_t nm = get32(f);
    size_t ncap = nm + 64;
    uint8_t **fr = calloc(ncap, sizeof(uint8_t *));
    size_t *fl = calloc(ncap, sizeof(size_t));
    char *ty = calloc(ncap, 1);
    size_t nf = 0;
    while (nf < ncap) {
        int c = fgetc(f);
        if (c == EOF) break;
        ty[nf] = (char)c;
        fl[nf] = get32(f);
        fr[nf] = malloc(fl[nf] ? fl[nf] : 1);
        if (fl[nf] && fread(fr[nf], 1, fl[nf], f) != fl[nf]) die("short frame");
        nf++;
    }
    fclose(f);

    EchoBuf out; echo_buf_init(&out);
    clock_t t0 = clock();
    if (mode == 0) {
        EchoStreamDecoder d;
        echo_stream_dec_init(&d, ECHO_PROFILE_ROBUST);
#ifdef IMPROVED
        uint32_t idle = 0;
#endif
        for (size_t i = 0; i < nf; i++) {
            if (ty[i] != 'D') continue;
            size_t used = 0;
            size_t before = out.len;
            EchoStatus st = echo_stream_decode(&d, fr[i], fl[i], &out, &used);
            uint32_t seq = (uint32_t)(d.seq - 1);
            if (st == ECHO_OK) {
                uint8_t *chunk = out.data + before;
                printf("D %zu %u %zu %u 0\n", i, seq, out.len - before,
                       echo_crc32c(chunk, out.len - before));
                before = out.len;
#ifdef IMPROVED
                EchoStatus fs;
                while ((fs = echo_stream_flush(&d, &out)) == ECHO_OK) {
                    chunk = out.data + before;
                    printf("D %zu %u %zu %u 0\n", i, d.seq - 1,
                           out.len - before, echo_crc32c(chunk, out.len - before));
                    before = out.len;
                    idle = 0;
                }
#endif
            } else {
#ifdef IMPROVED
                if ((int)st != 8)  /* 8 = experimental ECHO_ERR_WAIT */
                    printf("X %zu %u %zu 0 %d\n", i, seq, (size_t)0, (int)st);
                idle++;
#else
                printf("X %zu %u %zu 0 %d\n", i, seq, (size_t)0, (int)st);
#endif
            }
#ifdef IMPROVED
            if (idle >= 4) { echo_stream_timeout(&d); idle = 0; }
#endif
        }
        echo_stream_dec_free(&d);
    } else {
        EchoSessionDecoder d;
        echo_session_dec_init(&d, mode == 2 ? ECHO_PROFILE_ROBUST
                                            : ECHO_PROFILE_COMPACT);
        uint32_t idle = 0;
        for (size_t i = 0; i < nf; i++) {
            if (ty[i] != 'D') continue;
            size_t before = out.len;
            EchoStatus st = echo_session_recv(&d, fr[i], fl[i], &out, NULL);
            if (st == ECHO_OK) {
                idle = 0;
                uint8_t *chunk = out.data + before;
                printf("D %zu %u %zu %u 0\n", i, d.last_seq, out.len - before,
                       echo_crc32c(chunk, out.len - before));
                before = out.len;
            } else if (st == ECHO_ERR_WAIT) {
                idle++;
            } else {
                printf("X %zu %u %zu 0 %d\n", i, d.last_seq, (size_t)0, (int)st);
                idle++;
            }
            EchoStatus fs;
            while ((fs = echo_session_flush(&d, &out, NULL)) == ECHO_OK) {
                uint8_t *chunk = out.data + before;
                printf("D %zu %u %zu %u 0\n", i, d.last_seq, out.len - before,
                       echo_crc32c(chunk, out.len - before));
                before = out.len;
                idle = 0;
            }
            if (timeout && idle >= timeout) {
                echo_session_timeout(&d);
                idle = 0;
            }
        }
        echo_session_dec_free(&d);
    }
    double secs = (double)(clock() - t0) / CLOCKS_PER_SEC;
    FILE *pf = fopen(plainpath, "wb");
    if (!pf) die("open plain output");
    if (out.len && fwrite(out.data, 1, out.len, pf) != out.len) die("write plain");
    fclose(pf);
    fprintf(stderr, "DEC mode=%d frames=%zu delivered=%zu bytes secs=%.6f\n",
            mode, nf, out.len, secs);
    echo_buf_free(&out);
    for (size_t i = 0; i < nf; i++) free(fr[i]);
    free(fr); free(fl); free(ty);
}

int main(int argc, char **argv) {
    echo_init_tables();
    if (argc < 2) die("usage: loss_tool enc|dec ...");
    if (!strcmp(argv[1], "enc") && argc >= 7) {
        encode(argv[2], argv[3], (int)strtoul(argv[4], NULL, 10),
               (uint32_t)strtoul(argv[5], NULL, 10),
               (uint32_t)strtoul(argv[6], NULL, 10),
               argc >= 8 ? (unsigned)strtoul(argv[7], NULL, 10) : 1);
    } else if (!strcmp(argv[1], "dec") && argc >= 6) {
        decode(argv[2], (int)strtoul(argv[3], NULL, 10),
               (uint32_t)strtoul(argv[4], NULL, 10), argv[5]);
    } else {
        die("bad arguments");
    }
    return 0;
}
