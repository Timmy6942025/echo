#define _GNU_SOURCE 1   /* O_CLOEXEC, CLOCK_MONOTONIC_COARSE */

#include "echo.h"
#include "proto.h"
#include "session.h"
#include "numeric.h"
#include "fb.h"
#include "fastlz.h"
#include "plz.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <sys/mman.h>

/* CLI-overhead optimisations (all local to cli.c):
 *  - read_file    : open/fstat/read instead of fopen+fseek+ftell+fread
 *  - write_file   : open/write/close instead of fopen+fwrite+fclose
 *  - write_file2  : writev(header, payload): no malloc+memcpy of whole output
 *  - lazy init    : echo_init_tables() + echo_predictor_init() only on paths
 *                   that actually use the entropy encoder (byte/lz/raw/numeric
 *                   need neither)
 *  - timing       : CLOCK_MONOTONIC_COARSE vDSO read instead of clock()
 *  - reporting    : integer-only formatting, one write(2) instead of fprintf
 */

/* Variant experiment: mmap input for >= 32 KiB (avoids malloc + bulk copy at
 * the price of demand page faults). Only one input file is read per command. */
static size_t g_in_len;
static int g_in_mapped;

static void release_in(uint8_t *p) {
    if (g_in_mapped) munmap(p, g_in_len);
    else free(p);
    g_in_mapped = 0;
}

static uint8_t *read_file(const char *path, size_t *len) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) { perror("open"); exit(1); }
    struct stat st;
    if (fstat(fd, &st) != 0) { perror("fstat"); exit(1); }
    size_t n = (size_t)st.st_size;
    g_in_len = n;
    g_in_mapped = 0;
    if (n >= 32768) {
        uint8_t *m = mmap(NULL, n, PROT_READ, MAP_PRIVATE, fd, 0);
        if (m != MAP_FAILED) {
            close(fd);
            *len = n;
            g_in_mapped = 1;
            return m;
        }
    }
    uint8_t *buf = malloc(n ? n : 1);
    if (!buf) abort();
    size_t done = 0;
    while (done < n) {
        ssize_t r = read(fd, buf + done, n - done);
        if (r <= 0) { perror("read"); exit(1); }
        done += (size_t)r;
    }
    close(fd);
    *len = n;
    return buf;
}

static void write_file(const char *path, const uint8_t *buf, size_t len) {
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
    if (fd < 0) { perror("open"); exit(1); }
    size_t done = 0;
    while (done < len) {
        ssize_t w = write(fd, buf + done, len - done);
        if (w <= 0) { perror("write"); exit(1); }
        done += (size_t)w;
    }
    close(fd);
}

/* One syscall for an 8-byte header followed by the encoded payload. */
static void write_file2(const char *path, const uint8_t *hdr, size_t hlen,
                        const uint8_t *buf, size_t len) {
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
    if (fd < 0) { perror("open"); exit(1); }
    size_t want = hlen + len, off = 0;
    while (off < want) {
        struct iovec iov[2];
        iov[0].iov_base = off < hlen ? (void *)(hdr + off) : (void *)hdr;
        iov[0].iov_len  = off < hlen ? hlen - off : 0;
        iov[1].iov_base = (void *)(buf + (off > hlen ? off - hlen : 0));
        iov[1].iov_len  = off > hlen ? len - (off - hlen) : len;
        ssize_t w = writev(fd, iov, 2);
        if (w <= 0) { perror("writev"); exit(1); }
        off += (size_t)w;
    }
    close(fd);
}

static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC_COARSE, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static void report_enc(size_t inlen, size_t outlen, uint64_t ns) {
    uint64_t ratio_x1000 = inlen ? (uint64_t)outlen * 1000 / inlen : 0;
    uint64_t t_x1000 = ns / 1000000ULL;                 /* ms * 1000 */
    uint64_t mb_x100 = ns ? (uint64_t)inlen * 100000ULL / ns : 0;
    char line[160];
    int k = snprintf(line, sizeof(line),
        "in=%zu enc=%zu ratio=%llu.%03llu time=%llu.%03llus (%llu.%02llu MB/s)\n",
        inlen, outlen,
        (unsigned long long)(ratio_x1000 / 1000), (unsigned long long)(ratio_x1000 % 1000),
        (unsigned long long)(t_x1000 / 1000), (unsigned long long)(t_x1000 % 1000),
        (unsigned long long)(mb_x100 / 100), (unsigned long long)(mb_x100 % 100));
    if (k > 0) {
        ssize_t ignored = write(2, line, (size_t)k);
        (void)ignored;
    }
}

static void report_dec(size_t outlen, uint64_t ns) {
    uint64_t t_x1000 = ns / 1000000ULL;
    uint64_t mb_x100 = ns ? (uint64_t)outlen * 100000ULL / ns : 0;
    char line[128];
    int k = snprintf(line, sizeof(line),
        "out=%zu time=%llu.%03llus (%llu.%02llu MB/s)\n",
        outlen,
        (unsigned long long)(t_x1000 / 1000), (unsigned long long)(t_x1000 % 1000),
        (unsigned long long)(mb_x100 / 100), (unsigned long long)(mb_x100 % 100));
    if (k > 0) { ssize_t ignored = write(2, line, (size_t)k); (void)ignored; }
}

static void fmt_time(uint64_t ns, char *dst, size_t cap) {
    uint64_t t = ns / 1000000ULL;
    snprintf(dst, cap, "%llu.%03llu", (unsigned long long)(t / 1000),
             (unsigned long long)(t % 1000));
}

static void fmt_ratio(size_t num, size_t den, char *dst, size_t cap) {
    uint64_t r = den ? (uint64_t)num * 1000 / den : 0;
    snprintf(dst, cap, "%llu.%03llu", (unsigned long long)(r / 1000),
             (unsigned long long)(r % 1000));
}

/* 8-byte big-endian header: bits 60-63 = profile, bits 58-59 = lanes,
 * bits 0-57 = original length.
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
    if (argc >= 4 && argc <= 5 && strcmp(argv[1], "enc") == 0) {
        unsigned profile = 0, lanes = 1;
        if (argc == 5) {
            if (strcmp(argv[4], "fast") == 0) profile = ECHO_PROFILE_FAST;
            else if (strcmp(argv[4], "lite") == 0) profile = ECHO_PROFILE_LITE;
            else if (strcmp(argv[4], "max") == 0) profile = ECHO_PROFILE_MAX;
            else if (strcmp(argv[4], "numeric") == 0) profile = ECHO_PROFILE_NUMERIC;
            else if (strcmp(argv[4], "raw") == 0) profile = ECHO_PROFILE_RAW;
            else if (strcmp(argv[4], "auto") == 0) profile = ECHO_PROFILE_AUTO;
            else if (strcmp(argv[4], "byte") == 0) profile = ECHO_PROFILE_BYTE;
            else if (strcmp(argv[4], "lz") == 0) profile = ECHO_PROFILE_LZ;
            else if (strcmp(argv[4], "autofast") == 0) profile = ECHO_PROFILE_AUTOFAST;
            else if (strcmp(argv[4], "lzs") == 0) profile = ECHO_PROFILE_LZS;
            else profile = (unsigned)strtoul(argv[4], NULL, 10);
        }
        size_t inlen;
        uint8_t *in = read_file(argv[2], &inlen);
        /* EchoPredictor init allocates ~5 MB of tables. byte/lz/raw/numeric
         * never touch it, so bring it up only on paths that need echo_encode. */
        EchoPredictor p;
        int pred_ready = 0;
#define ENSURE_PRED() do {                                            \
            if (!pred_ready) {                                        \
                echo_init_tables();                                   \
                echo_predictor_init(&p);                              \
                /* Original code only applied set_profile to MAX/FAST/LITE;  \
                 * AUTO/AUTOFAST fall back to the ECHO_DROP default mask. */ \
                if (profile == ECHO_PROFILE_MAX ||                    \
                    profile == ECHO_PROFILE_FAST ||                   \
                    profile == ECHO_PROFILE_LITE) {                   \
                    if (echo_predictor_set_profile(&p, profile) != 0) { \
                        fprintf(stderr, "unknown profile %u\n", profile); \
                        return 1;                                     \
                    }                                                 \
                }                                                     \
                pred_ready = 1;                                       \
            }                                                         \
        } while (0)
        uint64_t t0 = now_ns();
        size_t enc_len = 0;
        uint8_t *enc = NULL;
        if (profile == ECHO_PROFILE_LZS) {
            FLZParams fp; FLZ_defaults(&fp);
            fp.hashBits = 15; fp.candidates = 2; fp.minMatch = 4;
            fp.lazy = 1; fp.reps = 4; fp.insLimit = 32; fp.hashBytes = 4;
            fp.ofExact = 0;
            uint8_t *dst = malloc(FLZ_compressBound(inlen));
            size_t dl = FLZ_compress(in, inlen, dst, FLZ_compressBound(inlen), &fp);
            if (!dl) { fprintf(stderr, "lz size encode failed\n"); return 1; }
            enc = dst; enc_len = dl;
        } else if (profile == ECHO_PROFILE_LZ) {
            FLZParams fp;
            FLZ_defaults(&fp);
            fp.hashBits = 11; fp.candidates = 4; fp.minMatch = 5;
            fp.lazy = 2; fp.reps = 8; fp.insLimit = 4; fp.hashBytes = 8;
            fp.ofExact = 2;
            uint8_t *dst = malloc(FLZ_compressBound(inlen));
            size_t dl = FLZ_compress(in, inlen, dst, FLZ_compressBound(inlen), &fp);
            if (!dl) { fprintf(stderr, "lz encode failed: %s\n", FLZ_error()); return 1; }
            enc = dst; enc_len = dl;
        } else if (profile == ECHO_PROFILE_BYTE) {
            uint8_t *dst = malloc(inlen + 16);
            size_t dl = 0;
            if (!dst || fb_encode(in, inlen, dst, &dl) != 0) {
                fprintf(stderr, "byte encode failed\n");
                return 1;
            }
            enc = dst; enc_len = dl;
        } else if (profile == ECHO_PROFILE_RAW) {
            enc_len = inlen;
            enc = malloc(inlen ? inlen : 1);
            if (inlen) memcpy(enc, in, inlen);
        } else if (profile == ECHO_PROFILE_AUTO || profile == ECHO_PROFILE_AUTOFAST) {
            int autofast = (profile == ECHO_PROFILE_AUTOFAST);
            /* Cheap sample entropy decides whether to skip the costly modes.
             * Above 7.5 bits/B no predictor can beat storing bytes verbatim. */
            if (inlen < 256) {
                /* Predictor warm-up costs more than any saving on tiny input. */
                enc_len = inlen;
                enc = malloc(inlen ? inlen : 1);
                if (inlen) memcpy(enc, in, inlen);
                profile = ECHO_PROFILE_RAW;
                goto have_encoding;
            }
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
                if (autofast && !best_lanes) {
                    FLZParams fp; FLZ_defaults(&fp);
                    fp.hashBits = 11; fp.candidates = 4; fp.minMatch = 5;
                    fp.lazy = 2; fp.reps = 8; fp.insLimit = 4; fp.hashBytes = 8;
                    fp.ofExact = 2;
                    uint8_t *dst = malloc(FLZ_compressBound(inlen));
                    size_t dl = FLZ_compress(in, inlen, dst,
                                             FLZ_compressBound(inlen), &fp);
                    if (dl && dl < inlen) {
                        enc = dst; enc_len = dl; profile = ECHO_PROFILE_LZ;
                        goto have_encoding;
                    }
                    free(dst);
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
                ENSURE_PRED();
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
            ENSURE_PRED();
            enc = echo_encode(in, inlen, &enc_len, &p);
        }
        uint64_t ns = now_ns() - t0;
        uint8_t hdr[8];
        put_u64be(hdr, (uint64_t)inlen | ((uint64_t)(profile & 15) << 60) |
                       ((uint64_t)(lanes - 1) << 58));
        write_file2(argv[3], hdr, sizeof(hdr), enc, enc_len);
        report_enc(inlen, enc_len + 8, ns);
        free(enc); release_in(in);
        if (pred_ready) echo_predictor_free(&p);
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
        uint64_t t0 = now_ns();
        if (in.len == 0) {
            echo_stream_encode(&enc, (const uint8_t *)"", 0, &out);
        } else {
            for (size_t off = 0; off < in.len; off += msgsize) {
                size_t m = in.len - off;
                if (m > msgsize) m = msgsize;
                echo_stream_encode(&enc, in.data + off, m, &out);
            }
        }
        char tbuf[24], rbuf[24];
        fmt_time(now_ns() - t0, tbuf, sizeof(tbuf));
        fmt_ratio(out.len, in.len, rbuf, sizeof(rbuf));
        fwrite(out.data, 1, out.len, stdout);
        fprintf(stderr, "stream: %zu bytes in %u frames -> %zu bytes "
                "(%s) time=%ss\n", in.len, enc.frames, out.len, rbuf, tbuf);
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
        uint64_t t0 = now_ns();
        while (off < in.len) {
            size_t flen = 0;
            EchoStatus st = echo_frame_length(in.data + off, in.len - off, prof, &flen);
            if (st != ECHO_OK || flen == 0) { bad++; break; }
            size_t used = 0;
            st = echo_stream_decode(&dec, in.data + off, flen, &out, &used);
            if (st == ECHO_OK) ok++; else bad++;
            off += flen;
        }
        char tbuf[24];
        fmt_time(now_ns() - t0, tbuf, sizeof(tbuf));
        fwrite(out.data, 1, out.len, stdout);
        fprintf(stderr, "stream: %u frames ok, %u bad -> %zu bytes time=%ss\n",
                ok, bad, out.len, tbuf);
        echo_buf_free(&in); echo_buf_free(&out);
        echo_stream_dec_free(&dec);
        return 0;
    }

    /* ---- Parallel stateless LZ (threads) ---- */
    if (argc >= 4 && strcmp(argv[1], "encplz") == 0) {
        int threads = argc >= 5 ? (int)strtoul(argv[4], NULL, 10) : 4;
        size_t inlen;
        uint8_t *in = read_file(argv[2], &inlen);
        size_t ol = 0;
        uint8_t *out = plz_encode(in, inlen, &ol, threads);
        if (!out) { fprintf(stderr, "plz encode failed\n"); return 1; }
        uint8_t *f = malloc(ol + 1);
        f[0] = (uint8_t)threads;
        memcpy(f + 1, out, ol);
        write_file(argv[3], f, ol + 1);
        fprintf(stderr, "in=%zu enc=%zu threads=%d ratio=%.3f\n",
                inlen, ol + 1, threads, inlen ? (double)(ol+1)/inlen : 0.0);
        free(f); free(out); release_in(in);
        return 0;
    }
    if (argc == 4 && strcmp(argv[1], "decplz") == 0) {
        size_t inlen;
        uint8_t *f = read_file(argv[2], &inlen);
        if (inlen < 2) { fprintf(stderr, "too short\n"); return 1; }
        size_t ol = 0;
        uint8_t *out = plz_decode(f + 1, inlen - 1, &ol);
        if (!out) { fprintf(stderr, "plz decode failed\n"); return 1; }
        write_file(argv[3], out, ol);
        fprintf(stderr, "out=%zu\n", ol);
        free(out); free(f);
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
            else if (strcmp(argv[i], "byte") == 0) profile = ECHO_PROFILE_BYTE;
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
        uint64_t t0 = now_ns();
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
        char tbuf[24], rbuf[24];
        fmt_time(now_ns() - t0, tbuf, sizeof(tbuf));
        fmt_ratio(out.len, in.len, rbuf, sizeof(rbuf));
        fwrite(out.data, 1, out.len, stdout);
        fprintf(stderr, "session: %zu bytes in %u frames / %d streams -> %zu "
                "(%s) profile=%u time=%ss\n",
                in.len, s.frames, nstreams, out.len, rbuf, profile, tbuf);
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
        uint64_t t0 = now_ns();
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
        char tbuf[24];
        fmt_time(now_ns() - t0, tbuf, sizeof(tbuf));
        fwrite(out.data, 1, out.len, stdout);
        fprintf(stderr, "session: %u frames ok, %u bad -> %zu bytes time=%ss\n",
                ok, bad, out.len, tbuf);
        echo_buf_free(&in); echo_buf_free(&out); echo_session_dec_free(&s);
        return 0;
    }

    if (argc >= 4 && argc <= 5 && strcmp(argv[1], "dec") == 0) {
        size_t inlen;
        uint8_t *in = read_file(argv[2], &inlen);
        if (inlen < 8) { fprintf(stderr, "file too short\n"); return 1; }
        uint64_t hdr = get_u64be(in);
        uint64_t orig = hdr & ((1ULL << 58) - 1);
        unsigned profile = (unsigned)((hdr >> 60) & 15);
        unsigned lanes = (unsigned)((hdr >> 58) & 3) + 1;
        EchoPredictor p;   /* lazily initialised only for echo_decode() */
        int pred_ready = 0;
        uint64_t t0 = now_ns();
        size_t outlen;
        uint8_t *out;
        if (profile == ECHO_PROFILE_LZ || profile == ECHO_PROFILE_LZS) {
            outlen = (size_t)orig;
            out = malloc(outlen ? outlen : 1);
            if (FLZ_decompress(in + 8, inlen - 8, out, outlen) != outlen) {
                fprintf(stderr, "lz decode failed: %s\n", FLZ_error());
                return 1;
            }
        } else if (profile == ECHO_PROFILE_BYTE) {
            outlen = (size_t)orig;
            out = malloc(outlen ? outlen : 1);
            if (fb_decode(in + 8, inlen - 8, out, outlen) != 0) {
                fprintf(stderr, "byte decode failed\n");
                return 1;
            }
        } else if (profile == ECHO_PROFILE_RAW) {
            outlen = inlen - 8;
            out = malloc(outlen ? outlen : 1);
            if (outlen) memcpy(out, in + 8, outlen);
        } else if (profile == ECHO_PROFILE_NUMERIC) {
            out = echo_decode_numeric(in + 8, inlen - 8, &outlen, (size_t)orig, lanes);
        } else {
            echo_init_tables();
            echo_predictor_init(&p);
            if (profile == ECHO_PROFILE_MAX || profile == ECHO_PROFILE_FAST ||
                profile == ECHO_PROFILE_LITE) {
                if (echo_predictor_set_profile(&p, profile) != 0) {
                    fprintf(stderr, "unknown profile %u\n", profile);
                    return 1;
                }
            }
            pred_ready = 1;
            out = echo_decode(in + 8, inlen - 8, &outlen, &p, (size_t)orig);
        }
        uint64_t ns = now_ns() - t0;
        write_file(argv[3], out, outlen);
        report_dec(outlen, ns);
        free(out); release_in(in);
        if (pred_ready) echo_predictor_free(&p);
        return 0;
    }

    fprintf(stderr, "usage: %s enc <input> <output>\n       %s dec <input> <output>\n",
            argv[0], argv[0]);
    return 1;
}
