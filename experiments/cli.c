#include "echo.h"
#include "proto.h"
#include "session.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static uint8_t *read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror("fopen"); exit(1); }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = malloc(n ? (size_t)n : 1);
    if (!buf) abort();
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) { perror("fread"); exit(1); }
    fclose(f);
    *len = (size_t)n;
    return buf;
}

static void write_file(const char *path, const uint8_t *buf, size_t len) {
    FILE *f = fopen(path, "wb");
    if (!f) { perror("fopen"); exit(1); }
    if (fwrite(buf, 1, len, f) != len) { perror("fwrite"); exit(1); }
    fclose(f);
}

/* 8-byte big-endian header: top 3 bits = model profile, low 61 = length.
 * Profile 0 keeps the original header layout for backwards compatibility. */
static void put_u64be(uint8_t *p, uint64_t v) {
    for (int i = 0; i < 8; i++) p[7 - i] = (uint8_t)(v >> (i * 8));
}
static uint64_t get_u64be(const uint8_t *p) {
    uint64_t v = 0;
    for (int i = 0; i < 8; i++) v = (v << 8) | p[i];
    return v;
}

int main(int argc, char **argv) {
    echo_init_tables();

    if (argc >= 4 && argc <= 5 && strcmp(argv[1], "enc") == 0) {
        unsigned profile = 0;
        if (argc == 5) {
            if (strcmp(argv[4], "fast") == 0) profile = ECHO_PROFILE_FAST;
            else if (strcmp(argv[4], "lite") == 0) profile = ECHO_PROFILE_LITE;
            else if (strcmp(argv[4], "max") == 0) profile = ECHO_PROFILE_MAX;
            else profile = (unsigned)strtoul(argv[4], NULL, 10);
        }
        size_t inlen;
        uint8_t *in = read_file(argv[2], &inlen);
        EchoPredictor p;
        echo_predictor_init(&p);
        if (echo_predictor_set_profile(&p, profile) != 0) {
            fprintf(stderr, "unknown profile %u\n", profile);
            return 1;
        }
        clock_t t0 = clock();
        size_t enc_len;
        uint8_t *enc = echo_encode(in, inlen, &enc_len, &p);
        double secs = (double)(clock() - t0) / CLOCKS_PER_SEC;
        uint8_t *out = malloc(enc_len + 8);
        put_u64be(out, (uint64_t)inlen | ((uint64_t)profile << 61));
        memcpy(out + 8, enc, enc_len);
        write_file(argv[3], out, enc_len + 8);
        fprintf(stderr, "in=%zu enc=%zu ratio=%.3f time=%.3fs (%.2f MB/s)\n",
                inlen, enc_len + 8,
                inlen ? (double)(enc_len + 8) / inlen : 0.0,
                secs, inlen && secs ? inlen / secs / 1e6 : 0.0);
        free(out); free(enc); free(in);
        echo_predictor_free(&p);
        return 0;
    }

    /* ---- Streaming protocol demo: split stdin into messages. ---- */
    if (argc >= 2 && strcmp(argv[1], "senc") == 0) {
        size_t msgsize = (argc >= 3) ? (size_t)strtoul(argv[2], NULL, 10) : 1024;
        EchoProfile prof = ECHO_PROFILE_COMPACT;
        uint32_t sync = 0;
        for (int i = 3; i < argc; i++) {
            if (strcmp(argv[i], "robust") == 0) prof = ECHO_PROFILE_ROBUST;
            else if (strcmp(argv[i], "sync") == 0 && i + 1 < argc)
                sync = (uint32_t)strtoul(argv[++i], NULL, 10);
        }
        if (msgsize == 0) msgsize = 1024;

        EchoBuf in; echo_buf_init(&in);
        uint8_t tmp[65536];
        size_t n;
        while ((n = fread(tmp, 1, sizeof(tmp), stdin)) > 0) echo_buf_append(&in, tmp, n);

        EchoStreamEncoder enc;
        echo_stream_enc_init(&enc, prof, sync);
        EchoBuf out; echo_buf_init(&out);
        clock_t t0 = clock();
        if (in.len == 0) {
            echo_stream_encode(&enc, (const uint8_t *)"", 0, &out);
        } else {
            for (size_t off = 0; off < in.len; off += msgsize) {
                size_t m = in.len - off;
                if (m > msgsize) m = msgsize;
                echo_stream_encode(&enc, in.data + off, m, &out);
            }
        }
        double secs = (double)(clock() - t0) / CLOCKS_PER_SEC;
        fwrite(out.data, 1, out.len, stdout);
        fprintf(stderr, "stream: %zu bytes in %u frames -> %zu bytes "
                "(%.3f) time=%.3fs\n", in.len, enc.frames, out.len,
                in.len ? (double)out.len / in.len : 0.0, secs);
        echo_buf_free(&in); echo_buf_free(&out);
        echo_stream_enc_free(&enc);
        return 0;
    }

    if (argc >= 2 && strcmp(argv[1], "sdec") == 0) {
        EchoProfile prof = ECHO_PROFILE_COMPACT;
        for (int i = 2; i < argc; i++)
            if (strcmp(argv[i], "robust") == 0) prof = ECHO_PROFILE_ROBUST;

        EchoBuf in; echo_buf_init(&in);
        uint8_t tmp[65536];
        size_t n;
        while ((n = fread(tmp, 1, sizeof(tmp), stdin)) > 0) echo_buf_append(&in, tmp, n);

        EchoStreamDecoder dec;
        echo_stream_dec_init(&dec, prof);
        EchoBuf out; echo_buf_init(&out);
        size_t off = 0;
        unsigned ok = 0, bad = 0;
        clock_t t0 = clock();
        while (off < in.len) {
            size_t flen = 0;
            EchoStatus st = echo_frame_length(in.data + off, in.len - off, prof, &flen);
            if (st != ECHO_OK || flen == 0) { bad++; break; }
            size_t used = 0;
            st = echo_stream_decode(&dec, in.data + off, flen, &out, &used);
            if (st == ECHO_OK) ok++; else bad++;
            off += flen;
        }
        double secs = (double)(clock() - t0) / CLOCKS_PER_SEC;
        fwrite(out.data, 1, out.len, stdout);
        fprintf(stderr, "stream: %u frames ok, %u bad -> %zu bytes time=%.3fs\n",
                ok, bad, out.len, secs);
        echo_buf_free(&in); echo_buf_free(&out);
        echo_stream_dec_free(&dec);
        return 0;
    }

    /* ---- ESP/2 multi-stream session demo. ---- */
    if (argc >= 2 && strcmp(argv[1], "senc2") == 0) {
        size_t msgsize = (argc >= 3) ? (size_t)strtoul(argv[2], NULL, 10) : 512;
        if (!msgsize) msgsize = 512;
        unsigned profile = ECHO_PROFILE_MAX;
        uint32_t sync = 0, digest = 0;
        int nstreams = 4;
        for (int i = 3; i < argc; i++) {
            if (strcmp(argv[i], "fast") == 0) profile = ECHO_PROFILE_FAST;
            else if (strcmp(argv[i], "lite") == 0) profile = ECHO_PROFILE_LITE;
            else if (strcmp(argv[i], "sync") == 0 && i + 1 < argc)
                sync = (uint32_t)strtoul(argv[++i], NULL, 10);
            else if (strcmp(argv[i], "digest") == 0 && i + 1 < argc)
                digest = (uint32_t)strtoul(argv[++i], NULL, 10);
            else if (strcmp(argv[i], "streams") == 0 && i + 1 < argc)
                nstreams = (int)strtoul(argv[++i], NULL, 10);
        }
        if (nstreams < 1 || nstreams > 65535) nstreams = 4;

        EchoBuf in; echo_buf_init(&in);
        uint8_t tmp[65536];
        size_t n;
        while ((n = fread(tmp, 1, sizeof(tmp), stdin)) > 0) echo_buf_append(&in, tmp, n);

        EchoSessionEncoder s;
        echo_session_enc_init(&s, ECHO_PROFILE_COMPACT, profile, sync, digest);
        EchoBuf out; echo_buf_init(&out);
        clock_t t0 = clock();
        if (in.len == 0) {
            echo_session_send(&s, 0, (const uint8_t *)"", 0, &out);
        } else {
            size_t off = 0;
            for (uint32_t i = 0; off < in.len; i++) {
                size_t m = in.len - off;
                if (m > msgsize) m = msgsize;
                echo_session_send(&s, (uint16_t)(i % (unsigned)nstreams),
                                  in.data + off, m, &out);
                off += m;
            }
        }
        double secs = (double)(clock() - t0) / CLOCKS_PER_SEC;
        fwrite(out.data, 1, out.len, stdout);
        fprintf(stderr, "session: %zu bytes in %u frames / %d streams -> %zu "
                "(%.3f) profile=%u time=%.3fs\n",
                in.len, s.frames, nstreams, out.len,
                in.len ? (double)out.len / in.len : 0.0, profile, secs);
        echo_buf_free(&in); echo_buf_free(&out); echo_session_enc_free(&s);
        return 0;
    }

    if (argc >= 2 && strcmp(argv[1], "sdec2") == 0) {
        EchoBuf in; echo_buf_init(&in);
        uint8_t tmp[65536];
        size_t n;
        while ((n = fread(tmp, 1, sizeof(tmp), stdin)) > 0) echo_buf_append(&in, tmp, n);

        EchoSessionDecoder s;
        echo_session_dec_init(&s, ECHO_PROFILE_COMPACT);
        EchoBuf out; echo_buf_init(&out);
        size_t off = 0;
        unsigned ok = 0, bad = 0;
        clock_t t0 = clock();
        while (off < in.len) {
            size_t flen = 0;
            EchoStatus st = echo_session_frame_length(in.data + off, in.len - off, &flen);
            if (st != ECHO_OK || flen == 0) { bad++; break; }
            st = echo_session_recv(&s, in.data + off, flen, &out, NULL);
            if (st == ECHO_OK) ok++; else bad++;
            EchoStatus fs;
            while ((fs = echo_session_flush(&s, &out, NULL)) == ECHO_OK) ok++;
            if (fs != ECHO_OK && fs != ECHO_ERR_WAIT) bad++;
            off += flen;
        }
        double secs = (double)(clock() - t0) / CLOCKS_PER_SEC;
        fwrite(out.data, 1, out.len, stdout);
        fprintf(stderr, "session: %u frames ok, %u bad -> %zu bytes time=%.3fs\n",
                ok, bad, out.len, secs);
        echo_buf_free(&in); echo_buf_free(&out); echo_session_dec_free(&s);
        return 0;
    }

    if (argc >= 4 && argc <= 5 && strcmp(argv[1], "dec") == 0) {
        size_t inlen;
        uint8_t *in = read_file(argv[2], &inlen);
        if (inlen < 8) { fprintf(stderr, "file too short\n"); return 1; }
        uint64_t hdr = get_u64be(in);
        uint64_t orig = hdr & ((1ULL << 61) - 1);
        unsigned profile = (unsigned)(hdr >> 61);
        EchoPredictor p;
        echo_predictor_init(&p);
        if (echo_predictor_set_profile(&p, profile) != 0) {
            fprintf(stderr, "unknown profile %u\n", profile);
            return 1;
        }
        clock_t t0 = clock();
        size_t outlen;
        uint8_t *out = echo_decode(in + 8, inlen - 8, &outlen, &p, (size_t)orig);
        double secs = (double)(clock() - t0) / CLOCKS_PER_SEC;
        write_file(argv[3], out, outlen);
        fprintf(stderr, "out=%zu time=%.3fs (%.2f MB/s)\n",
                outlen, secs, outlen && secs ? outlen / secs / 1e6 : 0.0);
        free(out); free(in);
        echo_predictor_free(&p);
        return 0;
    }

    fprintf(stderr, "usage: %s enc <input> <output>\n       %s dec <input> <output>\n",
            argv[0], argv[0]);
    return 1;
}
