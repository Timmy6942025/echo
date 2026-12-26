/* In-process streaming latency/throughput harness for Echo's session layer
 * (ESP/2 senc2/sdec2 path; --chdr 3 selects the opt-in v5 header) vs
 * libzstd streaming.
 *
 * One invocation measures one (codec, message stream, msgsize, count)
 * configuration and prints a single JSON object.  The Python driver
 * bench/bench_stream.py builds this harness, generates deterministic
 * message streams, pins each run with taskset and aggregates repetitions.
 *
 * Echo side: echo_session_send / echo_session_frame_length +
 * echo_session_recv + echo_session_flush, with the shipped echo.o build
 * flags (-DECHO_MIX_LAYOUT=58 -DECHO_DROP=96) so the wire bytes match the
 * ./echo CLI exactly.
 *
 * zstd side: libzstd.so.1 streaming API (no dev headers on the Pi):
 *   flush  = ZSTD_compressStream2(..., ZSTD_e_flush) per message (low
 *            latency, one flushed chunk per message), then ZSTD_e_end
 *   stream = ZSTD_compressStream2(..., ZSTD_e_continue) per message
 *            (continuous streaming; output appears when a block fills),
 *            then ZSTD_e_end
 * Decode uses ZSTD_decompressStream on each chunk as it is produced.
 *
 * Latency definitions (all wall time, CLOCK_MONOTONIC_RAW):
 *   enc_ms_*    per-message encode call time (median / p95)
 *   dec_ms_*    per-message full-decode call time (median / p95; for
 *               zstd stream mode only chunks that produced output)
 *   first_byte  time from the start of the stream (encoder init + encode
 *               of messages up to the first one whose decode emits output
 *               + decoder init + that decode) until the first decoded
 *               output byte is available
 *   enc_total / dec_total  init + all per-message calls (median of reps)
 *   enc_mb_s / dec_mb_s    raw_bytes / total time
 */
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "echo.h"
#include "proto.h"
#include "session.h"

/* ---- libzstd streaming API (declared locally; no zstd.h on this host) ---- */
typedef struct ZSTD_CCtx_s ZSTD_CCtx;
typedef struct ZSTD_DCtx_s ZSTD_DCtx;
typedef struct { const void *src; size_t size; size_t pos; } ZSTD_inBuffer;
typedef struct { void *dst; size_t size; size_t pos; } ZSTD_outBuffer;
typedef enum { ZSTD_e_continue = 0, ZSTD_e_flush = 1, ZSTD_e_end = 2 } ZSTD_EndDirective;
extern ZSTD_CCtx *ZSTD_createCStream(void);
extern size_t ZSTD_freeCStream(ZSTD_CCtx *);
extern size_t ZSTD_initCStream(ZSTD_CCtx *, int);
extern size_t ZSTD_compressStream2(ZSTD_CCtx *, ZSTD_outBuffer *, ZSTD_inBuffer *,
                                   ZSTD_EndDirective);
extern size_t ZSTD_CCtx_setPledgedSrcSize(ZSTD_CCtx *, unsigned long long);
extern size_t ZSTD_CStreamOutSize(void);
extern ZSTD_DCtx *ZSTD_createDStream(void);
extern size_t ZSTD_freeDStream(ZSTD_DCtx *);
extern size_t ZSTD_initDStream(ZSTD_DCtx *);
extern size_t ZSTD_decompressStream(ZSTD_DCtx *, ZSTD_outBuffer *, ZSTD_inBuffer *);
extern size_t ZSTD_DStreamOutSize(void);
extern unsigned ZSTD_isError(size_t);
extern const char *ZSTD_getErrorName(size_t);
extern size_t ZSTD_compressBound(size_t);

static double now_s(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC_RAW, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

static double cpu_now_s(void) {
    struct timespec t;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

static int cmp_double(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y ? 1 : 0;
}

static double pct_sorted(const double *s, size_t n, double p) {
    if (!n) return 0.0;
    size_t idx = (size_t)ceil(p * (double)n);
    if (idx == 0) idx = 1;
    if (idx > n) idx = n;
    return s[idx - 1];
}

static double median_sorted(const double *s, size_t n) {
    if (!n) return 0.0;
    if (n & 1) return s[n / 2];
    return 0.5 * (s[n / 2 - 1] + s[n / 2]);
}

static double median_unsorted(double *v, size_t n) {
    if (!n) return 0.0;
    qsort(v, n, sizeof(double), cmp_double);
    return median_sorted(v, n);
}

static long read_vmhwm_kib(void) {
    FILE *f = fopen("/proc/self/status", "r");
    if (!f) return -1;
    char line[256];
    long v = -1;
    while (fgets(line, sizeof line, f)) {
        if (strncmp(line, "VmHWM:", 6) == 0) {
            sscanf(line + 6, "%ld", &v);
            break;
        }
    }
    fclose(f);
    return v;
}

static double read_load1(void) {
    FILE *f = fopen("/proc/loadavg", "r");
    if (!f) return -1.0;
    double v = -1.0;
    if (fscanf(f, "%lf", &v) != 1) v = -1.0;
    fclose(f);
    return v;
}

static uint8_t *read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long n = ftell(f);
    if (n < 0) { fclose(f); return NULL; }
    rewind(f);
    uint8_t *buf = malloc((size_t)n ? (size_t)n : 1);
    if (!buf) { fclose(f); return NULL; }
    if (n > 0 && fread(buf, 1, (size_t)n, f) != (size_t)n) {
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *len = (size_t)n;
    return buf;
}

static int get_varint_h(const uint8_t *p, size_t len, uint64_t *out, size_t *used) {
    uint64_t v = 0;
    int shift = 0;
    size_t i = 0;
    while (i < len && i < 10) {
        uint8_t x = p[i++];
        v |= (uint64_t)(x & 0x7F) << shift;
        if (!(x & 0x80)) { *out = v; *used = i; return 0; }
        shift += 7;
    }
    return -1;
}

/* Parse an ESP/2 frame header to recover payload offset and clen. */
static int frame_header_info(const uint8_t *f, size_t len, size_t *payload_off,
                             uint64_t *clen) {
    size_t pos = 0;
    if (len < 1) return -1;
    if (f[0] == ECHO_SESSION_V5_MAGIC || f[0] == ECHO_SESSION_V6_MAGIC) {
        if (len < 3) return -1;
        pos = 3;
        uint8_t fl = f[2];
        uint64_t v; size_t u;
        if (fl & ECHO_SESSION_V5_F_FIXED) {
            if (get_varint_h(f + pos, len - pos, &v, &u)) return -1;
            pos += u;
        }
        if (fl & ECHO_SESSION_V5_F_STREAMS) {
            if (get_varint_h(f + pos, len - pos, &v, &u)) return -1;
            pos += u;
        }
        *payload_off = pos;
        *clen = 0;
        return 0;
    }
    if (f[0] == ECHO_SESSION_V5_OVR) {
        if (len < 3) return -1;
        pos = 2;
    } else if (f[0] == ECHO_SESSION_V6_OVR) {
        if (len < 4) return -1;
        pos = 3;
    }
    if (f[pos] <= 0x7F) {
        *payload_off = pos + 1;
        *clen = f[pos];
        return 0;
    }
    if ((f[pos] & 0xC0) == 0x80) {
        uint8_t b0 = f[pos++];
        int ex_plain = (b0 >> 5) & 1;
        int ex_stream = (b0 >> 4) & 1;
        int ex_seq = (b0 >> 3) & 1;
        uint64_t v; size_t u;
        if (ex_seq) { if (get_varint_h(f + pos, len - pos, &v, &u)) return -1; pos += u; }
        if (ex_stream) { if (get_varint_h(f + pos, len - pos, &v, &u)) return -1; pos += u; }
        if (ex_plain) { if (get_varint_h(f + pos, len - pos, &v, &u)) return -1; pos += u; }
        if (get_varint_h(f + pos, len - pos, &v, &u)) return -1;
        pos += u;
        *payload_off = pos;
        *clen = v;
        return 0;
    }
    if (f[0] == ECHO_SESSION_MAGIC) {
        if (len < 2) return -1;
        unsigned ver = f[1] >> 4;
        if (ver == ECHO_SESSION_VERSION) {
            if (len < ECHO_SLanes_OFF + 1) return -1;
            pos = ECHO_SLanes_OFF + 1;
        } else if (ver == 3) {
            pos = 2;
            uint64_t v; size_t u;
            if (get_varint_h(f + pos, len - pos, &v, &u)) return -1;
            pos += u;
            if (get_varint_h(f + pos, len - pos, &v, &u)) return -1;
            pos += u;
            if (len < pos + 1) return -1;
            pos += 1;
        } else {
            return -1;
        }
    } else if ((f[0] & 0xF0) == ECHO_SESSION_V4_MARK ||
               (f[0] & 0xF0) == ECHO_SESSION_V4_EXT) {
        pos = ((f[0] & 0xF0) == ECHO_SESSION_V4_EXT) ? 2 : 1;
        if (len < pos) return -1;
        uint64_t v; size_t u;
        if (get_varint_h(f + pos, len - pos, &v, &u)) return -1;
        pos += u;
        if (get_varint_h(f + pos, len - pos, &v, &u)) return -1;
        pos += u;
    } else {
        return -1;
    }
    uint64_t plen = 0, cl = 0; size_t u;
    if (get_varint_h(f + pos, len - pos, &plen, &u)) return -1;
    pos += u;
    if (get_varint_h(f + pos, len - pos, &cl, &u)) return -1;
    pos += u;
    *payload_off = pos;
    *clen = cl;
    return 0;
}

typedef struct {
    const char *codec;
    const char *cls;
    size_t msgsize;
    size_t count;
    int reps;
    int streams;
    int chdr;
    unsigned sync;
    const char *zstd_mode;
    const char *source;
    const char *dump_wire;
} Opts;

static int is_zstd(const char *codec) { return strncmp(codec, "zstd-", 5) == 0; }

static int echo_profile_of(const char *codec, unsigned *profile, int *smart) {
    *smart = 0;
    if (strcmp(codec, "echo-fast") == 0) { *profile = ECHO_PROFILE_FAST; return 0; }
    if (strcmp(codec, "echo-max") == 0) { *profile = ECHO_PROFILE_MAX; return 0; }
    if (strcmp(codec, "echo-smart") == 0) { *profile = ECHO_PROFILE_MAX; *smart = 1; return 0; }
    if (strcmp(codec, "echo-fast-smart") == 0) { *profile = ECHO_PROFILE_FAST; *smart = 1; return 0; }
    if (strcmp(codec, "echo-fastrec") == 0) { *profile = ECHO_PROFILE_FASTREC; return 0; }
    if (strcmp(codec, "echo-fastrec2") == 0) { *profile = ECHO_PROFILE_FASTREC2; return 0; }
    return -1;
}

int main(int argc, char **argv) {
    Opts o;
    memset(&o, 0, sizeof o);
    o.codec = NULL; o.cls = "custom"; o.msgsize = 64; o.count = 100;
    o.reps = 1; o.streams = 4; o.chdr = 2; o.sync = 0; o.zstd_mode = "flush";
    o.source = NULL; o.dump_wire = NULL;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--codec") == 0 && i + 1 < argc) o.codec = argv[++i];
        else if (strcmp(argv[i], "--class") == 0 && i + 1 < argc) o.cls = argv[++i];
        else if (strcmp(argv[i], "--msgsize") == 0 && i + 1 < argc) o.msgsize = (size_t)strtoul(argv[++i], NULL, 10);
        else if (strcmp(argv[i], "--count") == 0 && i + 1 < argc) o.count = (size_t)strtoul(argv[++i], NULL, 10);
        else if (strcmp(argv[i], "--reps") == 0 && i + 1 < argc) o.reps = atoi(argv[++i]);
        else if (strcmp(argv[i], "--streams") == 0 && i + 1 < argc) o.streams = atoi(argv[++i]);
        else if (strcmp(argv[i], "--chdr") == 0 && i + 1 < argc) o.chdr = atoi(argv[++i]);
        else if (strcmp(argv[i], "--sync") == 0 && i + 1 < argc) o.sync = (unsigned)strtoul(argv[++i], NULL, 10);
        else if (strcmp(argv[i], "--zstd-mode") == 0 && i + 1 < argc) o.zstd_mode = argv[++i];
        else if (strcmp(argv[i], "--source") == 0 && i + 1 < argc) o.source = argv[++i];
        else if (strcmp(argv[i], "--dump-wire") == 0 && i + 1 < argc) o.dump_wire = argv[++i];
        else { fprintf(stderr, "unknown arg %s\n", argv[i]); return 2; }
    }
    if (!o.codec || !o.source || o.msgsize == 0 || o.count == 0 || o.reps < 1) {
        fprintf(stderr, "usage: bench_stream --codec C --source F --msgsize N --count N [--reps R] [--zstd-mode flush|stream] [--streams S] [--chdr 0|1|2|3] [--class NAME] [--dump-wire F]\n");
        return 2;
    }
    if (o.streams < 1) o.streams = 1;
    if (o.chdr < 0) o.chdr = 0;
    if (o.chdr > 3) o.chdr = 3;

    size_t raw_len = o.msgsize * o.count;
    size_t src_len = 0;
    uint8_t *src = read_file(o.source, &src_len);
    if (!src || src_len == 0) { fprintf(stderr, "cannot read source %s\n", o.source); return 2; }
    uint8_t *raw = malloc(raw_len);
    if (!raw) { fprintf(stderr, "oom raw\n"); return 2; }
    for (size_t i = 0; i < raw_len; i++) raw[i] = src[i % src_len];
    free(src);

    double load_start = read_load1();
    int zstd = is_zstd(o.codec);
    int zstd_level = 0;
    unsigned echo_profile = 0;
    int echo_smart = 0;
    if (zstd) {
        zstd_level = atoi(o.codec + 5);
        if (zstd_level < 1 || zstd_level > 22) { fprintf(stderr, "bad zstd level\n"); return 2; }
    } else if (echo_profile_of(o.codec, &echo_profile, &echo_smart) != 0) {
        fprintf(stderr, "unknown codec %s\n", o.codec);
        return 2;
    }
    int zstd_flush = (strcmp(o.zstd_mode, "flush") == 0);

    size_t wire_cap = zstd ? ZSTD_compressBound(raw_len) + 4096
                           : raw_len + o.count * 32 + 4096;
    uint8_t *wire = malloc(wire_cap);
    uint8_t *decoded = malloc(raw_len);
    double *enc_ns = malloc(o.count * sizeof(double));
    double *dec_ns = malloc(o.count * sizeof(double));
    double *enc_cpu_ns = malloc(o.count * sizeof(double));
    double *dec_cpu_ns = malloc(o.count * sizeof(double));
    size_t *out_bytes = malloc(o.count * sizeof(size_t));
    size_t *frame_off = malloc(o.count * sizeof(size_t));
    size_t *frame_len = malloc(o.count * sizeof(size_t));
    double *enc_samples = malloc((size_t)o.reps * o.count * sizeof(double));
    double *dec_samples = malloc((size_t)o.reps * o.count * sizeof(double));
    double *enc_cpu_samples = malloc((size_t)o.reps * o.count * sizeof(double));
    double *dec_cpu_samples = malloc((size_t)o.reps * o.count * sizeof(double));
    double *enc_cpu_totals = malloc((size_t)o.reps * sizeof(double));
    double *dec_cpu_totals = malloc((size_t)o.reps * sizeof(double));
    double *enc_totals = malloc((size_t)o.reps * sizeof(double));
    double *dec_totals = malloc((size_t)o.reps * sizeof(double));
    double *enc_loops = malloc((size_t)o.reps * sizeof(double));
    double *dec_loops = malloc((size_t)o.reps * sizeof(double));
    double *first_bytes = malloc((size_t)o.reps * sizeof(double));
    double *enc_inits = malloc((size_t)o.reps * sizeof(double));
    double *dec_inits = malloc((size_t)o.reps * sizeof(double));
    size_t *wire_sizes = malloc((size_t)o.reps * sizeof(size_t));
    size_t *header_sizes = malloc((size_t)o.reps * sizeof(size_t));
    if (!wire || !decoded || !enc_ns || !dec_ns || !enc_cpu_ns || !dec_cpu_ns ||
        !out_bytes || !frame_off || !frame_len || !enc_samples || !dec_samples ||
        !enc_cpu_samples || !dec_cpu_samples || !enc_cpu_totals || !dec_cpu_totals ||
        !enc_totals || !dec_totals || !enc_loops || !dec_loops || !first_bytes ||
        !enc_inits || !dec_inits || !wire_sizes || !header_sizes) {
        fprintf(stderr, "oom\n");
        return 2;
    }

    size_t dec_sample_count = 0;
    size_t dec_cpu_sample_count = 0;
    int roundtrip_ok = 1, size_stable = 1, all_ok = 1;
    size_t first_wire = 0, first_header = 0;
    int first_output_msg = 0;

    for (int rep = 0; rep < o.reps; rep++) {
        size_t wlen = 0, hbytes = 0;
        double enc_init = 0.0, dec_init = 0.0, end_enc = 0.0, end_dec = 0.0;
        size_t end_out = 0;

        if (!zstd) {
            EchoSessionEncoder enc;
            double t0 = now_s();
            double c0 = cpu_now_s();
            echo_session_enc_init(&enc, ECHO_PROFILE_COMPACT, echo_profile, o.sync, 0);
            if (o.chdr >= 3) echo_session_enc_set_v5(&enc, (uint32_t)o.streams);
            else echo_session_enc_set_compact_hdr(&enc, o.chdr);
            echo_session_enc_set_perframe(&enc, echo_smart);
            enc_init = now_s() - t0;
            double enc_cpu_init = cpu_now_s() - c0;
            EchoBuf out;
            echo_buf_init(&out);
            for (size_t i = 0; i < o.count; i++) {
                size_t before = out.len;
                double a = now_s();
                double ca = cpu_now_s();
                EchoStatus st = echo_session_send(&enc, (uint16_t)(i % (size_t)o.streams),
                                                  raw + i * o.msgsize, o.msgsize, &out);
                double cb = cpu_now_s();
                double b = now_s();
                if (st != ECHO_OK) all_ok = 0;
                enc_ns[i] = b - a;
                enc_cpu_ns[i] = cb - ca;
                frame_off[i] = before;
                frame_len[i] = out.len - before;
            }
            wlen = out.len;
            if (wlen > wire_cap) { fprintf(stderr, "wire overflow\n"); return 2; }
            memcpy(wire, out.data, wlen);
            echo_buf_free(&out);
            echo_session_enc_free(&enc);
            for (size_t i = 0; i < o.count; i++) {
                size_t off = frame_off[i], end = frame_off[i] + frame_len[i];
                while (off < end) {
                    size_t poff = 0; uint64_t cl = 0;
                    if (frame_header_info(wire + off, end - off, &poff, &cl) != 0) {
                        all_ok = 0;
                        break;
                    }
                    if (poff > end - off) { all_ok = 0; break; }
                    hbytes += poff;
                    size_t flen = 0;
                    if (echo_session_frame_length(wire + off, end - off, &flen) != ECHO_OK ||
                        flen == 0 || flen > end - off) {
                        all_ok = 0;
                        break;
                    }
                    off += flen;
                }
            }

            EchoSessionDecoder dec;
            t0 = now_s();
            c0 = cpu_now_s();
            echo_session_dec_init(&dec, ECHO_PROFILE_COMPACT);
            dec_init = now_s() - t0;
            double dec_cpu_init = cpu_now_s() - c0;
            EchoBuf dout;
            echo_buf_init(&dout);
            for (size_t i = 0; i < o.count; i++) {
                double a = now_s();
                double ca = cpu_now_s();
                size_t off = frame_off[i], end = frame_off[i] + frame_len[i];
                EchoStatus st = ECHO_OK;
                while (off < end) {
                    size_t flen = 0;
                    st = echo_session_frame_length(wire + off, end - off, &flen);
                    if (st == ECHO_OK)
                        st = echo_session_recv(&dec, wire + off, flen, &dout, NULL);
                    if (st != ECHO_OK) break;
                    EchoStatus fs;
                    while ((fs = echo_session_flush(&dec, &dout, NULL)) == ECHO_OK) {}
                    off += flen;
                }
                double cb = cpu_now_s();
                double b = now_s();
                if (st != ECHO_OK) all_ok = 0;
                dec_ns[i] = b - a;
                dec_cpu_ns[i] = cb - ca;
                out_bytes[i] = dout.len;
            }
            if (dout.len != raw_len || memcmp(dout.data, raw, raw_len) != 0) roundtrip_ok = 0;
            echo_buf_free(&dout);
            echo_session_dec_free(&dec);
            first_output_msg = 0;
            first_bytes[rep] = enc_init + enc_ns[0] + dec_init + dec_ns[0];
            enc_cpu_totals[rep] = enc_cpu_init;
            dec_cpu_totals[rep] = dec_cpu_init;
            for (size_t i = 0; i < o.count; i++) {
                enc_cpu_totals[rep] += enc_cpu_ns[i];
                dec_cpu_totals[rep] += dec_cpu_ns[i];
            }
        } else {
            ZSTD_CCtx *c = ZSTD_createCStream();
            if (!c) { fprintf(stderr, "zstd createCStream failed\n"); return 2; }
            double t0 = now_s();
            double c0 = cpu_now_s();
            size_t r = ZSTD_initCStream(c, zstd_level);
            if (!ZSTD_isError(r)) r = ZSTD_CCtx_setPledgedSrcSize(c, (unsigned long long)raw_len);
            enc_init = now_s() - t0;
            double enc_cpu_init = cpu_now_s() - c0;
            if (ZSTD_isError(r)) { fprintf(stderr, "zstd init: %s\n", ZSTD_getErrorName(r)); return 2; }
            size_t obcap = ZSTD_CStreamOutSize() + o.msgsize + 64;
            uint8_t *ob = malloc(obcap);
            if (!ob) { fprintf(stderr, "oom ob\n"); return 2; }
            for (size_t i = 0; i < o.count; i++) {
                frame_off[i] = wlen;
                ZSTD_inBuffer in = { raw + i * o.msgsize, o.msgsize, 0 };
                double a = now_s();
                double ca = cpu_now_s();
                for (;;) {
                    ZSTD_outBuffer out = { ob, obcap, 0 };
                    r = ZSTD_compressStream2(c, &out, &in,
                                             zstd_flush ? ZSTD_e_flush : ZSTD_e_continue);
                    if (ZSTD_isError(r)) { all_ok = 0; break; }
                    if (out.pos) {
                        if (wlen + out.pos > wire_cap) { fprintf(stderr, "wire overflow\n"); return 2; }
                        memcpy(wire + wlen, ob, out.pos);
                        wlen += out.pos;
                    }
                    if (in.pos == in.size) break;
                }
                double cb = cpu_now_s();
                double b = now_s();
                enc_ns[i] = b - a;
                enc_cpu_ns[i] = cb - ca;
                frame_len[i] = wlen - frame_off[i];
            }
            /* End the zstd frame (end mark), like the CLI does at EOF. */
            {
                double a = now_s();
                double ca = cpu_now_s();
                for (;;) {
                    ZSTD_inBuffer in = { NULL, 0, 0 };
                    ZSTD_outBuffer out = { ob, obcap, 0 };
                    r = ZSTD_compressStream2(c, &out, &in, ZSTD_e_end);
                    if (ZSTD_isError(r)) { all_ok = 0; break; }
                    if (out.pos) {
                        if (wlen + out.pos > wire_cap) { fprintf(stderr, "wire overflow\n"); return 2; }
                        memcpy(wire + wlen, ob, out.pos);
                        wlen += out.pos;
                    }
                    if (r == 0) break;
                }
                end_enc = now_s() - a;
                enc_cpu_init += cpu_now_s() - ca;
            }
            free(ob);
            ZSTD_freeCStream(c);

            ZSTD_DCtx *d = ZSTD_createDStream();
            if (!d) { fprintf(stderr, "zstd createDStream failed\n"); return 2; }
            t0 = now_s();
            c0 = cpu_now_s();
            r = ZSTD_initDStream(d);
            dec_init = now_s() - t0;
            double dec_cpu_init = cpu_now_s() - c0;
            if (ZSTD_isError(r)) { fprintf(stderr, "zstd dec init: %s\n", ZSTD_getErrorName(r)); return 2; }
            size_t odcap = ZSTD_DStreamOutSize();
            uint8_t *od = malloc(odcap);
            if (!od) { fprintf(stderr, "oom od\n"); return 2; }
            size_t dlen = 0;
            int first_seen = 0;
            for (size_t i = 0; i < o.count; i++) {
                if (frame_len[i] == 0) {
                    dec_ns[i] = 0.0;
                    dec_cpu_ns[i] = 0.0;
                    out_bytes[i] = dlen;
                    continue;
                }
                ZSTD_inBuffer in = { wire + frame_off[i], frame_len[i], 0 };
                double a = now_s();
                double ca = cpu_now_s();
                while (in.pos < in.size) {
                    ZSTD_outBuffer out = { od, odcap, 0 };
                    size_t before_pos = in.pos;
                    r = ZSTD_decompressStream(d, &out, &in);
                    if (ZSTD_isError(r)) { all_ok = 0; break; }
                    if (out.pos) {
                        if (dlen + out.pos > raw_len) { all_ok = 0; break; }
                        memcpy(decoded + dlen, od, out.pos);
                        dlen += out.pos;
                    }
                    if (out.pos == 0 && in.pos == before_pos) break;
                }
                double cb = cpu_now_s();
                double b = now_s();
                dec_ns[i] = b - a;
                dec_cpu_ns[i] = cb - ca;
                out_bytes[i] = dlen;
                if (!first_seen && dlen > 0) { first_seen = 1; first_output_msg = (int)i; }
            }
            /* Decode the end chunk (end mark; normally emits no bytes). */
            {
                size_t eoff = frame_off[o.count - 1] + frame_len[o.count - 1];
                size_t elen = wlen - eoff;
                if (elen > 0) {
                    ZSTD_inBuffer in = { wire + eoff, elen, 0 };
                    double a = now_s();
                    double ca = cpu_now_s();
                    while (in.pos < in.size) {
                        ZSTD_outBuffer out = { od, odcap, 0 };
                        size_t before_pos = in.pos;
                        r = ZSTD_decompressStream(d, &out, &in);
                        if (ZSTD_isError(r)) { all_ok = 0; break; }
                        if (out.pos) {
                            if (dlen + out.pos > raw_len) { all_ok = 0; break; }
                            memcpy(decoded + dlen, od, out.pos);
                            dlen += out.pos;
                            end_out += out.pos;
                        }
                        if (out.pos == 0 && in.pos == before_pos) break;
                    }
                    end_dec = now_s() - a;
                    dec_cpu_init += cpu_now_s() - ca;
                }
            }
            if (!first_seen && end_out > 0) first_output_msg = (int)o.count - 1;
            if (dlen != raw_len || memcmp(decoded, raw, raw_len) != 0) roundtrip_ok = 0;
            free(od);
            ZSTD_freeDStream(d);

            /* first-byte latency: encoder init + encode messages up to the
             * first one whose decode emitted output + decoder init + that
             * decode (plus the end call when output only appears at end). */
            double fb = enc_init + dec_init;
            for (int i = 0; i <= first_output_msg && i < (int)o.count; i++) fb += enc_ns[i];
            if (first_output_msg >= 0 && first_output_msg < (int)o.count)
                fb += dec_ns[first_output_msg];
            if (first_output_msg == (int)o.count - 1 && end_out > 0) {
                fb += end_enc + end_dec;
            }
            first_bytes[rep] = fb;
            enc_cpu_totals[rep] = enc_cpu_init;
            dec_cpu_totals[rep] = dec_cpu_init;
            for (size_t i = 0; i < o.count; i++) {
                enc_cpu_totals[rep] += enc_cpu_ns[i];
                dec_cpu_totals[rep] += dec_cpu_ns[i];
            }
        }

        double enc_loop = 0.0, dec_loop = 0.0;
        for (size_t i = 0; i < o.count; i++) {
            enc_loop += enc_ns[i];
            dec_loop += dec_ns[i];
            enc_samples[(size_t)rep * o.count + i] = enc_ns[i];
            enc_cpu_samples[(size_t)rep * o.count + i] = enc_cpu_ns[i];
            if (dec_ns[i] > 0.0)
                dec_samples[dec_sample_count++] = dec_ns[i];
            if (dec_cpu_ns[i] > 0.0)
                dec_cpu_samples[dec_cpu_sample_count++] = dec_cpu_ns[i];
        }
        if (zstd) {
            enc_loop += end_enc;
            dec_loop += end_dec;
        }
        enc_loops[rep] = enc_loop;
        dec_loops[rep] = dec_loop;
        enc_inits[rep] = enc_init;
        dec_inits[rep] = dec_init;
        enc_totals[rep] = enc_init + enc_loop;
        dec_totals[rep] = dec_init + dec_loop;
        wire_sizes[rep] = wlen;
        header_sizes[rep] = hbytes;
        if (rep == 0) {
            first_wire = wlen;
            first_header = hbytes;
        } else if (wlen != first_wire || hbytes != first_header) {
            size_stable = 0;
        }
    }

    if (o.dump_wire) {
        FILE *f = fopen(o.dump_wire, "wb");
        if (f) { fwrite(wire, 1, first_wire, f); fclose(f); }
    }

    double enc_init_med = median_unsorted(enc_inits, (size_t)o.reps);
    double dec_init_med = median_unsorted(dec_inits, (size_t)o.reps);
    double enc_loop_med = median_unsorted(enc_loops, (size_t)o.reps);
    double dec_loop_med = median_unsorted(dec_loops, (size_t)o.reps);
    double enc_total_med = median_unsorted(enc_totals, (size_t)o.reps);
    double dec_total_med = median_unsorted(dec_totals, (size_t)o.reps);
    double first_byte_med = median_unsorted(first_bytes, (size_t)o.reps);

    double enc_cpu_med_tot = median_unsorted(enc_cpu_totals, (size_t)o.reps);
    double dec_cpu_med_tot = median_unsorted(dec_cpu_totals, (size_t)o.reps);
    size_t enc_n = (size_t)o.reps * o.count;
    qsort(enc_samples, enc_n, sizeof(double), cmp_double);
    double enc_med = median_sorted(enc_samples, enc_n);
    double enc_p95 = pct_sorted(enc_samples, enc_n, 0.95);
    qsort(dec_samples, dec_sample_count, sizeof(double), cmp_double);
    double dec_med = median_sorted(dec_samples, dec_sample_count);
    double dec_p95 = pct_sorted(dec_samples, dec_sample_count, 0.95);
    qsort(enc_cpu_samples, enc_n, sizeof(double), cmp_double);
    double enc_cpu_med = median_sorted(enc_cpu_samples, enc_n);
    double enc_cpu_p95 = pct_sorted(enc_cpu_samples, enc_n, 0.95);
    qsort(dec_cpu_samples, dec_cpu_sample_count, sizeof(double), cmp_double);
    double dec_cpu_med = median_sorted(dec_cpu_samples, dec_cpu_sample_count);
    double dec_cpu_p95 = pct_sorted(dec_cpu_samples, dec_cpu_sample_count, 0.95);

    double load_end = read_load1();
    long hwm = read_vmhwm_kib();
    double raw_mb = (double)raw_len / 1e6;

    printf("{\"codec\":\"%s\",\"class\":\"%s\",\"msgsize\":%zu,\"count\":%zu,"
           "\"reps\":%d,\"streams\":%d,\"chdr\":%d,\"sync\":%u,\"zstd_mode\":\"%s\","
           "\"raw_bytes\":%zu,\"wire_bytes\":%zu,\"ratio\":%.6f,"
           "\"header_bytes\":%zu,\"header_bytes_per_msg\":%.4f,"
           "\"payload_bytes\":%zu,"
           "\"enc_init_ms\":%.6f,\"dec_init_ms\":%.6f,"
           "\"enc_ms_median\":%.6f,\"enc_ms_p95\":%.6f,"
           "\"dec_ms_median\":%.6f,\"dec_ms_p95\":%.6f,"
           "\"enc_cpu_ms_median\":%.6f,\"enc_cpu_ms_p95\":%.6f,"
           "\"dec_cpu_ms_median\":%.6f,\"dec_cpu_ms_p95\":%.6f,"
           "\"enc_loop_ms\":%.6f,\"dec_loop_ms\":%.6f,"
           "\"enc_total_ms\":%.6f,\"dec_total_ms\":%.6f,"
           "\"enc_cpu_total_ms\":%.6f,\"dec_cpu_total_ms\":%.6f,"
           "\"enc_mb_s\":%.4f,\"dec_mb_s\":%.4f,"
           "\"enc_cpu_mb_s\":%.4f,\"dec_cpu_mb_s\":%.4f,"
           "\"enc_msgs_s\":%.2f,\"dec_msgs_s\":%.2f,"
           "\"first_byte_ms\":%.6f,\"first_output_msg\":%d,"
           "\"enc_samples\":%zu,\"dec_samples\":%zu,"
           "\"roundtrip_ok\":%s,\"size_stable\":%s,\"all_ok\":%s,"
           "\"vmhwm_kib\":%ld,\"load1_start\":%.2f,\"load1_end\":%.2f}\n",
           o.codec, o.cls, o.msgsize, o.count, o.reps, o.streams, o.chdr, o.sync,
           zstd ? o.zstd_mode : "frames",
           raw_len, first_wire, raw_len ? (double)first_wire / (double)raw_len : 0.0,
           first_header, o.count ? (double)first_header / (double)o.count : 0.0,
           first_wire - first_header,
           enc_init_med * 1e3, dec_init_med * 1e3,
           enc_med * 1e3, enc_p95 * 1e3, dec_med * 1e3, dec_p95 * 1e3,
           enc_cpu_med * 1e3, enc_cpu_p95 * 1e3, dec_cpu_med * 1e3, dec_cpu_p95 * 1e3,
           enc_loop_med * 1e3, dec_loop_med * 1e3,
           enc_total_med * 1e3, dec_total_med * 1e3,
           enc_cpu_med_tot * 1e3, dec_cpu_med_tot * 1e3,
           enc_total_med > 0 ? raw_mb / enc_total_med : 0.0,
           dec_total_med > 0 ? raw_mb / dec_total_med : 0.0,
           enc_cpu_med_tot > 0 ? raw_mb / enc_cpu_med_tot : 0.0,
           dec_cpu_med_tot > 0 ? raw_mb / dec_cpu_med_tot : 0.0,
           enc_total_med > 0 ? (double)o.count / enc_total_med : 0.0,
           dec_total_med > 0 ? (double)o.count / dec_total_med : 0.0,
           first_byte_med * 1e3, first_output_msg,
           enc_n, dec_sample_count,
           roundtrip_ok ? "true" : "false",
           size_stable ? "true" : "false",
           all_ok ? "true" : "false",
           hwm, load_start, load_end);
    return 0;
}
