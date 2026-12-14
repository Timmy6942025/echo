#include "echo.h"
#include "proto.h"
#include "session.h"
#include "numeric.h"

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
        unsigned profile = 0, lanes = 1;
        if (argc == 5) {
            if (strcmp(argv[4], "fast") == 0) profile = ECHO_PROFILE_FAST;
            else if (strcmp(argv[4], "lite") == 0) profile = ECHO_PROFILE_LITE;
            else if (strcmp(argv[4], "max") == 0) profile = ECHO_PROFILE_MAX;
            else if (strcmp(argv[4], "numeric") == 0) profile = ECHO_PROFILE_NUMERIC;
            else if (strcmp(argv[4], "raw") == 0) profile = ECHO_PROFILE_RAW;
            else if (strcmp(argv[4], "auto") == 0) profile = ECHO_PROFILE_AUTO;
            else profile = (unsigned)strtoul(argv[4], NULL, 10);
        }
        size_t inlen;
        uint8_t *in = read_file(argv[2], &inlen);
        EchoPredictor p;
        echo_predictor_init(&p);
        if (profile != ECHO_PROFILE_NUMERIC && profile != ECHO_PROFILE_RAW &&
            profile != ECHO_PROFILE_AUTO &&
            echo_predictor_set_profile(&p, profile) != 0) {
            fprintf(stderr, "unknown profile %u\n", profile);
            return 1;
        }
        clock_t t0 = clock();
        size_t enc_len = 0;
        uint8_t *enc = NULL;
        if (profile == ECHO_PROFILE_RAW) {
            enc_len = inlen;
            enc = malloc(inlen ? inlen : 1);
            if (inlen) memcpy(enc, in, inlen);
        } else if (profile == ECHO_PROFILE_AUTO) {
            /* Cheap sample entropy decides whether to skip the costly modes.
             * Above 7.5 bits/B no predictor can beat storing bytes verbatim. */
            uint32_t hist[256] = {0};
            size_t samp = inlen < 16384 ? inlen : 16384;
            for (size_t i = 0; i < samp; i++) hist[in[i]]++;
            /* Integer entropy estimate, fixed point x16: sum c*(log2(samp)-log2(c)).
             * log2 is approximated by bit-length; no libm, fully deterministic. */
            int bits_samp_x16 = 0;
            { uint32_t v = (uint32_t)samp; while (v > 1) { v >>= 1; bits_samp_x16 += 16; } }
            uint64_t ent_x16 = 0;
            for (int i = 0; i < 256; i++) if (hist[i]) {
                int lc_x16 = 0;
                uint32_t v = hist[i];
                while (v > 1) { v >>= 1; lc_x16 += 16; }
                ent_x16 += (uint64_t)hist[i] *
                           (uint64_t)(bits_samp_x16 - lc_x16 + 8);
            }
            unsigned long long H_x16 = ent_x16 / (samp ? samp : 1);
            /* Tiny high-entropy payloads cannot pay for the predictor: the
             * 8-byte header plus arithmetic coder always expands them. */
            if (inlen <= 256) {
                size_t distinct = 0;
                for (int i = 0; i < 256; i++) if (hist[i]) distinct++;
                if (distinct * 4 > inlen * 3) {
                    enc_len = inlen;
                    enc = malloc(inlen ? inlen : 1);
                    if (inlen) memcpy(enc, in, inlen);
                    profile = ECHO_PROFILE_RAW;
                    goto have_encoding;
                }
            }
            if (H_x16 > 7 * 16 + 8) {
                enc_len = inlen;
                enc = malloc(inlen ? inlen : 1);
                if (inlen) memcpy(enc, in, inlen);
                profile = ECHO_PROFILE_RAW;
            } else {
                /* Detect smooth 16-bit LE streams: mostly small deltas. */
                unsigned best_lanes = 0;
                if (inlen >= 4 && (inlen & 1) == 0) {
                    size_t lim = inlen < 8192 ? inlen : 8192;
                    const unsigned strides[3] = {1, 2, 4};
                    double best_score = 0.0;
                    for (int t = 0; t < 3; t++) {
                        unsigned st = strides[t];
                        size_t step = (size_t)st * 2;
                        int small = 0, total = 0;
                        for (size_t i = step; i + 1 < lim; i += 2) {
                            if (((i / 2) % st) == 0) {
                                int pv = in[i-step] | (in[i-step+1] << 8);
                                int cv = in[i] | (in[i+1] << 8);
                                int d = cv - pv;
                                if (d > 32767) d -= 65536;
                                if (d < -32768) d += 65536;
                                if (d >= -2 && d <= 2) small++;
                                total++;
                            }
                        }
                        double score = total ? (double)small / total : 0.0;
                        if (score > best_score) { best_score = score; best_lanes = st; }
                    }
                    if (best_score < 0.9) best_lanes = 0;
                }
                if (best_lanes) {
                    size_t nl = echo_numeric_size(in, inlen, best_lanes);
                    if (nl < inlen) {
                        enc = echo_encode_numeric(in, inlen, &nl, best_lanes);
                        enc_len = nl; profile = ECHO_PROFILE_NUMERIC; lanes = best_lanes;
                        goto have_encoding;
                    }
                }
                size_t l = 0;
                uint8_t *c = echo_encode(in, inlen, &l, &p);
                enc = c; enc_len = l; profile = ECHO_PROFILE_MAX;
                size_t nl = 0; unsigned nlanes = 1;
                uint8_t *n = echo_encode_numeric_auto(in, inlen, &nl, &nlanes);
                if (nl < enc_len) { free(enc); enc = n; enc_len = nl;
                                    profile = ECHO_PROFILE_NUMERIC; lanes = nlanes; }
                else free(n);
                if (inlen < enc_len) {
                    free(enc); enc = malloc(inlen ? inlen : 1);
                    if (inlen) memcpy(enc, in, inlen);
                    enc_len = inlen; profile = ECHO_PROFILE_RAW;
                }
            }
        have_encoding: ;
        } else if (profile == ECHO_PROFILE_NUMERIC) {
            enc = echo_encode_numeric_auto(in, inlen, &enc_len, &lanes);
        } else {
            enc = echo_encode(in, inlen, &enc_len, &p);
        }
        double secs = (double)(clock() - t0) / CLOCKS_PER_SEC;
        uint8_t *out = malloc(enc_len + 8);
        put_u64be(out, (uint64_t)inlen | ((uint64_t)profile << 61) |
                      ((uint64_t)(lanes - 1) << 59));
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
            else if (strcmp(argv[i], "numeric") == 0) profile = ECHO_PROFILE_NUMERIC;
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
        if (profile == ECHO_PROFILE_NUMERIC)
            echo_session_enc_init(&s, ECHO_PROFILE_COMPACT, profile, sync, digest);
        else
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
        uint64_t orig = hdr & ((1ULL << 59) - 1);
        unsigned profile = (unsigned)(hdr >> 61);
        unsigned lanes = (unsigned)((hdr >> 59) & 3) + 1;
        EchoPredictor p;
        echo_predictor_init(&p);
        if (profile != ECHO_PROFILE_NUMERIC && profile != ECHO_PROFILE_RAW &&
            profile != ECHO_PROFILE_AUTO &&
            echo_predictor_set_profile(&p, profile) != 0) {
            fprintf(stderr, "unknown profile %u\n", profile);
            return 1;
        }
        clock_t t0 = clock();
        size_t outlen;
        uint8_t *out;
        if (profile == ECHO_PROFILE_RAW) {
            outlen = inlen - 8;
            out = malloc(outlen ? outlen : 1);
            if (outlen) memcpy(out, in + 8, outlen);
        } else if (profile == ECHO_PROFILE_NUMERIC) {
            out = echo_decode_numeric(in + 8, inlen - 8, &outlen, (size_t)orig, lanes);
        } else {
            out = echo_decode(in + 8, inlen - 8, &outlen, &p, (size_t)orig);
        }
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
