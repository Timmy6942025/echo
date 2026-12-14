/* bench.c -- in-process, apples-to-apples tiny vs zstd -1 per-message bench.
 *
 * Both codecs run in the SAME C process, on the SAME message array, with the
 * same warmup and the same timing clock.  Every encoded byte is counted:
 * tiny's 2-byte frame header and zstd's full standalone frame are both included.
 * zstd is called per message at level 1, i.e. exactly "zstd -1 per-message
 * framing" with no shared state and no dictionary.
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include "tiny.h"

extern size_t ZSTD_compressBound(size_t srcSize);
extern size_t ZSTD_compress(void *dst, size_t dstCap, const void *src,
                            size_t srcSize, int level);
extern size_t ZSTD_decompress(void *dst, size_t dstCap, const void *src,
                              size_t cSize);
extern unsigned ZSTD_isError(size_t code);
extern const char *ZSTD_getErrorName(size_t code);

#define ROUNDS 21
#define WARMUP 3

typedef struct { unsigned char *p; size_t n; } Msg;

static Msg *msg;
static size_t nmsg;
static unsigned char *filedata;

static double now_cpu(void)
{
    struct timespec t;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}
static double now_wall(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}
static int cmpd(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x < y) ? -1 : (x > y) ? 1 : 0;
}
static double median(double *v, int n)
{
    qsort(v, n, sizeof(double), cmpd);
    return v[n / 2];
}
static uint32_t rd32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int load_messages(const char *path)
{
    FILE *f = fopen(path, "rb");
    long sz;
    size_t off = 0, cap = 8, i = 0;
    if (!f) { perror(path); return 0; }
    fseek(f, 0, SEEK_END); sz = ftell(f); fseek(f, 0, SEEK_SET);
    filedata = (unsigned char *)malloc((size_t)sz + 1);
    if (fread(filedata, 1, (size_t)sz, f) != (size_t)sz) { fclose(f); return 0; }
    fclose(f);
    msg = (Msg *)malloc(cap * sizeof(Msg));
    while (off + 4 <= (size_t)sz) {
        uint32_t n = rd32(filedata + off);
        off += 4;
        if (n > TINY_MAXMSG || off + n > (size_t)sz) return 0;
        if (i == cap) { cap *= 2; msg = (Msg *)realloc(msg, cap * sizeof(Msg)); }
        msg[i].p = filedata + off; msg[i].n = n; ++i;
        off += n;
    }
    if (off != (size_t)sz || i == 0) return 0;
    nmsg = i;
    return 1;
}

typedef struct {
    double enc_cpu_min, enc_cpu_med, dec_cpu_min, dec_cpu_med;
    double enc_wall_min, dec_wall_min;
} Times;

#define TIME_LOOP(body, cpu_min, cpu_med, wall_min) do {                    \
    double cpu[ROUNDS], wall[ROUNDS];                                      \
    int r;                                                                 \
    for (r = 0; r < WARMUP; ++r) { body; }                                 \
    for (r = 0; r < ROUNDS; ++r) {                                         \
        double c0 = now_cpu(), w0 = now_wall();                            \
        body;                                                              \
        cpu[r] = now_cpu() - c0; wall[r] = now_wall() - w0;               \
    }                                                                      \
    cpu_min = cpu[0]; wall_min = wall[0];                                  \
    for (r = 1; r < ROUNDS; ++r) {                                         \
        if (cpu[r] < cpu_min) cpu_min = cpu[r];                            \
        if (wall[r] < wall_min) wall_min = wall[r];                        \
    }                                                                      \
    cpu_med = median(cpu, ROUNDS);                                         \
} while (0)

int main(int argc, char **argv)
{
    const char *name;
    size_t i, raw = 0, tiny_bytes = 0, zstd_bytes = 0;
    size_t huff_msgs = 0, raw_msgs = 0, empty_msgs = 0;
    unsigned char *tinybuf, *zbuf, *decbuf, *scratch;
    size_t *toff, *zsz;
    size_t zcap_sum = 0, tiny_off = 0, z_off = 0;
    int rt_tiny = 1, rt_zstd = 1;
    double sink = 0;
    Times tt, zt;

    if (argc != 2) { fprintf(stderr, "usage: %s messages.bin\n", argv[0]); return 2; }
    name = argv[1];
    tiny_init();
    if (!load_messages(name)) { fprintf(stderr, "bad message file %s\n", name); return 2; }

    for (i = 0; i < nmsg; ++i) {
        raw += msg[i].n;
        zcap_sum += ZSTD_compressBound(msg[i].n);
    }
    tinybuf = (unsigned char *)malloc(nmsg * TINY_MAXFRAME + 16);
    zbuf = (unsigned char *)malloc(zcap_sum + 16);
    decbuf = (unsigned char *)malloc(TINY_MAXMSG + 16);
    scratch = (unsigned char *)malloc(nmsg * TINY_MAXFRAME + 16);
    toff = (size_t *)malloc(nmsg * sizeof(size_t));
    zsz = (size_t *)malloc(nmsg * sizeof(size_t));

    /* ---- exact wire sizes + byte-exact round trips ---- */
    for (i = 0; i < nmsg; ++i) {
        size_t k = tiny_encode(msg[i].p, msg[i].n, tinybuf + tiny_off);
        size_t n2 = 0;
        if (!k) { fprintf(stderr, "tiny encode failed\n"); return 2; }
        if (tinybuf[tiny_off] == 1) ++huff_msgs;
        else if (tinybuf[tiny_off] == 0) ++raw_msgs;
        else ++empty_msgs;
        toff[i] = tiny_off;
        tiny_off += k;
        if (!tiny_decode(tinybuf + toff[i], k, decbuf, &n2) ||
            n2 != msg[i].n || memcmp(decbuf, msg[i].p, msg[i].n)) rt_tiny = 0;
    }
    tiny_bytes = tiny_off;

    for (i = 0; i < nmsg; ++i) {
        size_t k = ZSTD_compress(zbuf + z_off, ZSTD_compressBound(msg[i].n),
                                  msg[i].p, msg[i].n, 1);
        if (ZSTD_isError(k)) { fprintf(stderr, "zstd: %s\n", ZSTD_getErrorName(k)); return 2; }
        zsz[i] = k; z_off += k;
    }
    zstd_bytes = z_off;
    {
        size_t zo = 0;
        for (i = 0; i < nmsg; ++i) {
            size_t n2 = ZSTD_decompress(decbuf, TINY_MAXMSG, zbuf + zo, zsz[i]);
            if (ZSTD_isError(n2) || n2 != msg[i].n ||
                memcmp(decbuf, msg[i].p, msg[i].n)) rt_zstd = 0;
            zo += zsz[i];
        }
    }

    /* ---- latency: encode all / decode all, repeated ---- */
#define TINY_ENC_BODY do {                                                   \
        size_t o = 0, j;                                                     \
        for (j = 0; j < nmsg; ++j)                                           \
            o += tiny_encode(msg[j].p, msg[j].n, scratch + o);               \
        sink += (double)o;                                                    \
    } while (0)
#define TINY_DEC_BODY do {                                                   \
        size_t j;                                                            \
        for (j = 0; j < nmsg; ++j) {                                         \
            size_t nn = 0;                                                   \
            tiny_decode(tinybuf + toff[j],                                   \
                        (j + 1 < nmsg ? toff[j+1] : tiny_bytes) - toff[j],   \
                        decbuf, &nn);                                        \
            sink += (double)nn;                                              \
        }                                                                    \
    } while (0)
#define ZSTD_ENC_BODY do {                                                   \
        size_t j;                                                            \
        for (j = 0; j < nmsg; ++j) {                                         \
            size_t k = ZSTD_compress(zbuf, ZSTD_compressBound(msg[j].n),     \
                                     msg[j].p, msg[j].n, 1);                 \
            sink += (double)k;                                               \
        }                                                                    \
    } while (0)
#define ZSTD_DEC_BODY do {                                                   \
        size_t j, zo = 0;                                                    \
        for (j = 0; j < nmsg; ++j) {                                         \
            size_t k = ZSTD_decompress(decbuf, TINY_MAXMSG, zbuf + zo, zsz[j]); \
            zo += zsz[j]; sink += (double)k;                                 \
        }                                                                    \
    } while (0)

    TIME_LOOP(TINY_ENC_BODY, tt.enc_cpu_min, tt.enc_cpu_med, tt.enc_wall_min);
    TIME_LOOP(TINY_DEC_BODY, tt.dec_cpu_min, tt.dec_cpu_med, tt.dec_wall_min);
    TIME_LOOP(ZSTD_ENC_BODY, zt.enc_cpu_min, zt.enc_cpu_med, zt.enc_wall_min);
    TIME_LOOP(ZSTD_DEC_BODY, zt.dec_cpu_min, zt.dec_cpu_med, zt.dec_wall_min);

    printf("{\"name\":\"%s\",\"nmsgs\":%zu,\"raw_bytes\":%zu,"
           "\"tiny_bytes\":%zu,\"zstd_bytes\":%zu,"
           "\"tiny_huff\":%zu,\"tiny_raw\":%zu,\"tiny_empty\":%zu,"
           "\"rt_tiny\":%d,\"rt_zstd\":%d,"
           "\"tiny_enc_cpu_min\":%.9g,\"tiny_enc_cpu_med\":%.9g,"
           "\"tiny_dec_cpu_min\":%.9g,\"tiny_dec_cpu_med\":%.9g,"
           "\"tiny_enc_wall_min\":%.9g,\"tiny_dec_wall_min\":%.9g,"
           "\"zstd_enc_cpu_min\":%.9g,\"zstd_enc_cpu_med\":%.9g,"
           "\"zstd_dec_cpu_min\":%.9g,\"zstd_dec_cpu_med\":%.9g,"
           "\"zstd_enc_wall_min\":%.9g,\"zstd_dec_wall_min\":%.9g,"
           "\"sink\":%.3f}\n",
           name, nmsg, raw, tiny_bytes, zstd_bytes,
           huff_msgs, raw_msgs, empty_msgs, rt_tiny, rt_zstd,
           tt.enc_cpu_min, tt.enc_cpu_med, tt.dec_cpu_min, tt.dec_cpu_med,
           tt.enc_wall_min, tt.dec_wall_min,
           zt.enc_cpu_min, zt.enc_cpu_med, zt.dec_cpu_min, zt.dec_cpu_med,
           zt.enc_wall_min, zt.dec_wall_min, sink);
    return 0;
}
