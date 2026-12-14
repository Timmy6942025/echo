/* Parallel Echo experiment: independent blocks coded by pthread workers.
 *
 * Modes
 *   0 fresh      - every block starts with a brand-new predictor.
 *   1 warmbits   - each block i>0 first codes W raw bytes taken from the tail
 *                  of block i-1 into the SAME range stream.  Decode decodes
 *                  and discards those bytes, so every block stays independent
 *                  and fully parallel.  This is a checkpoint reconstructed
 *                  from previous blocks, at the cost of transmitting W bytes
 *                  twice.
 *   2 checkpoint - each block i>0 silently replays the first W bytes of the
 *                  file (no bits emitted) before coding its own bytes.  The
 *                  encoder knows those bytes; the decoder learns them from
 *                  block 0.  Decode is a 2-stage pipeline: block 0, then all
 *                  remaining blocks in parallel.  No ratio cost for the warm
 *                  bits, but W predictor updates per block of CPU overhead.
 *
 * Container (little endian except magic):
 *   "PECH", ver u8, mode u8, profile u8, rsv u8,
 *   nblocks u32, total u64, warm u64, clen[nblocks] u64, then block streams.
 *
 * Build: gcc -O3 -march=native -flto -std=c11 -pthread -I.. pecho.c ../echo.c -lm -o pecho
 */

#define _GNU_SOURCE
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "echo.h"

#define MAGIC "PECH"
#define HDR_BASE 28

typedef struct {
    uint8_t *in;
    size_t len;
    int nblocks, threads, mode, profile;
    size_t warm;
    size_t *start, *size;
    uint8_t **cbuf;
    size_t *clen;
    uint8_t *out;
    atomic_int next;
    int limit;              /* number of blocks this stage handles */
    int base;               /* first block index of this stage */
    double *cpu;            /* per-worker CPU seconds */
    int err;
} Job;

static double now_wall(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + 1e-9 * (double)t.tv_nsec;
}
static double now_cpu(void) {
    struct timespec t;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return (double)t.tv_sec + 1e-9 * (double)t.tv_nsec;
}
static void put64(uint8_t *p, uint64_t v) {
    for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (8 * i));
}
static uint64_t get64(const uint8_t *p) {
    uint64_t v = 0;
    for (int i = 0; i < 8; i++) v |= (uint64_t)p[i] << (8 * i);
    return v;
}
static void put32(uint8_t *p, uint32_t v) {
    for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i));
}
static uint32_t get32(const uint8_t *p) {
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) v |= (uint32_t)p[i] << (8 * i);
    return v;
}

static EchoPredictor *new_predictor(void) {
    EchoPredictor *p = malloc(sizeof(*p));
    if (!p) abort();
    echo_predictor_init(p);
    return p;
}

static void cfg_predictor(EchoPredictor *p, int profile) {
    if (profile > 0 && echo_predictor_set_profile(p, (unsigned)profile) != 0) {
        fprintf(stderr, "bad profile %d\n", profile);
        exit(2);
    }
}

/* Same byte coder as echo.c, with optional silent (no range bits) operation. */
static void code_byte(EchoEncoder *e, EchoPredictor *p, uint8_t b, int emit) {
    uint8_t cur = 0;
    echo_predictor_begin_byte(p);
    for (int j = 0; j < 8; j++) {
        int x = (b >> (7 - j)) & 1;
        uint16_t prob = echo_predictor_predict(p, j, cur);
        if (emit) echo_enc_bit(e, prob, x);
        echo_predictor_update(p, x);
        cur = (uint8_t)((cur << 1) | x);
    }
    echo_predictor_push_byte(p, b);
}
static uint8_t decode_byte(EchoDecoder *d, EchoPredictor *p, int emit) {
    uint8_t cur = 0, out = 0;
    echo_predictor_begin_byte(p);
    for (int j = 0; j < 8; j++) {
        uint16_t prob = echo_predictor_predict(p, j, cur);
        int x = emit ? echo_dec_bit(d, prob) : 0;
        echo_predictor_update(p, x);
        cur = (uint8_t)((cur << 1) | x);
        out = (uint8_t)((out << 1) | x);
    }
    echo_predictor_push_byte(p, out);
    return out;
}
static void warm_bytes(EchoPredictor *p, const uint8_t *src, size_t n) {
    for (size_t k = 0; k < n; k++) code_byte(NULL, p, src[k], 0);
}

/* ------------------------------- encode -------------------------------- */
typedef struct { Job *j; int slot; } WArg;

static void *enc_worker2(void *arg) {
    WArg *wa = arg;
    Job *j = wa->j;
    double t0 = now_cpu();
    for (;;) {
        int idx = atomic_fetch_add_explicit(&j->next, 1, memory_order_relaxed);
        if (idx >= j->limit) break;
        int b = j->base + idx;
        EchoPredictor *p = new_predictor();
        cfg_predictor(p, j->profile);
        if (j->mode == 0) {
            j->cbuf[b] = echo_encode(j->in + j->start[b], j->size[b],
                                     &j->clen[b], p);
        } else {
            EchoEncoder e;
            echo_enc_init(&e);
            if (j->mode == 1 && b > 0 && j->warm) {
                size_t w = j->warm;
                if (w > j->start[b]) w = j->start[b];
                for (size_t k = 0; k < w; k++)
                    code_byte(&e, p, j->in[j->start[b] - w + k], 1);
            } else if (j->mode == 2 && b > 0 && j->warm) {
                warm_bytes(p, j->in, j->warm);
            }
            for (size_t k = 0; k < j->size[b]; k++)
                code_byte(&e, p, j->in[j->start[b] + k], 1);
            echo_enc_flush(&e);
            j->clen[b] = e.bw.len;
            j->cbuf[b] = e.bw.data;
            e.bw.data = NULL;
            echo_enc_free(&e);
        }
        echo_predictor_free(p);
        free(p);
    }
    j->cpu[wa->slot] = now_cpu() - t0;
    return NULL;
}

static void *dec_worker2(void *arg) {
    WArg *wa = arg;
    Job *j = wa->j;
    double t0 = now_cpu();
    for (;;) {
        int idx = atomic_fetch_add_explicit(&j->next, 1, memory_order_relaxed);
        if (idx >= j->limit) break;
        int b = j->base + idx;
        EchoPredictor *p = new_predictor();
        cfg_predictor(p, j->profile);
        const uint8_t *src = j->cbuf[b];
        size_t slen = j->clen[b];
        if (j->mode == 0) {
            size_t got = 0;
            uint8_t *r = echo_decode(src, slen, &got, p, j->size[b]);
            memcpy(j->out + j->start[b], r, j->size[b]);
            free(r);
        } else {
            EchoDecoder d;
            echo_dec_init(&d, src, slen);
            if (j->mode == 1 && b > 0 && j->warm) {
                size_t w = j->warm;
                if (w > j->start[b]) w = j->start[b];
                for (size_t k = 0; k < w; k++) (void)decode_byte(&d, p, 1);
            } else if (j->mode == 2 && b > 0 && j->warm) {
                warm_bytes(p, j->out, j->warm); /* decoded block 0 prefix */
            }
            for (size_t k = 0; k < j->size[b]; k++)
                j->out[j->start[b] + k] = decode_byte(&d, p, 1);
            echo_dec_free(&d);
        }
        echo_predictor_free(p);
        free(p);
    }
    j->cpu[wa->slot] = now_cpu() - t0;
    return NULL;
}

static void run_stage(Job *j, int nthreads, void *(*fn)(void *)) {
    pthread_t th[64];
    WArg wa[64];
    if (nthreads > 64) nthreads = 64;
    for (int i = 0; i < nthreads; i++) {
        wa[i].j = j; wa[i].slot = i; j->cpu[i] = 0;
        if (pthread_create(&th[i], NULL, fn, &wa[i])) { perror("pthread_create"); exit(2); }
    }
    for (int i = 0; i < nthreads; i++) pthread_join(th[i], NULL);
}

static double sum_cpu(Job *j, int n) {
    double s = 0;
    for (int i = 0; i < n; i++) s += j->cpu[i];
    return s;
}

static size_t read_file(const char *path, uint8_t **buf) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(2); }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    uint8_t *b = malloc(n ? (size_t)n : 1);
    if (!b) abort();
    if (fread(b, 1, (size_t)n, f) != (size_t)n) { perror("fread"); exit(2); }
    fclose(f);
    *buf = b;
    return (size_t)n;
}

static void write_file(const char *path, const uint8_t *b, size_t n) {
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); exit(2); }
    if (fwrite(b, 1, n, f) != n) { perror("fwrite"); exit(2); }
    fclose(f);
}

/* Decode-only path: proves a container made with T=4 reconstructs byte-for-byte
 * with any other thread count.  Thread count is deliberately not in the file. */
static int decode_only(const char *cpath, const char *inpath, int threads) {
    uint8_t *cont = NULL;
    size_t csz = read_file(cpath, &cont);
    if (csz < HDR_BASE || memcmp(cont, MAGIC, 4)) {
        fprintf(stderr, "bad container\n");
        return 2;
    }
    if (cont[4] != 1) { fprintf(stderr, "bad version\n"); return 2; }
    Job j;
    memset(&j, 0, sizeof(j));
    j.mode = cont[5]; j.profile = cont[6]; j.warm = (size_t)get64(cont + 20);
    j.nblocks = (int)get32(cont + 8); j.threads = threads;
    j.len = (size_t)get64(cont + 12);
    if (j.nblocks < 1 || j.nblocks > 64 ||
        csz < HDR_BASE + 8 * (size_t)j.nblocks) return 2;
    j.in = NULL;
    size_t inlen = read_file(inpath, &j.in);
    if (inlen != j.len) { fprintf(stderr, "input/container length mismatch\n"); return 2; }
    j.start = calloc(j.nblocks, sizeof(size_t));
    j.size = calloc(j.nblocks, sizeof(size_t));
    j.cbuf = calloc(j.nblocks, sizeof(uint8_t *));
    j.clen = calloc(j.nblocks, sizeof(size_t));
    j.cpu = calloc(64, sizeof(double));
    j.out = malloc(j.len ? j.len : 1);
    if (!j.start || !j.size || !j.cbuf || !j.clen || !j.cpu || !j.out) abort();
    for (int b = 0; b < j.nblocks; b++) {
        j.start[b] = j.len * (size_t)b / (size_t)j.nblocks;
        j.size[b] = j.len * (size_t)(b + 1) / (size_t)j.nblocks - j.start[b];
        j.clen[b] = (size_t)get64(cont + HDR_BASE + 8 * (size_t)b);
    }
    size_t off = HDR_BASE + 8 * (size_t)j.nblocks;
    for (int b = 0; b < j.nblocks; b++) {
        if (off + j.clen[b] > csz) return 2;
        j.cbuf[b] = cont + off;
        off += j.clen[b];
    }
    double t0 = now_wall();
    if (j.mode != 2 || j.nblocks == 1) {
        j.next = 0; j.limit = j.nblocks; j.base = 0;
        run_stage(&j, threads, dec_worker2);
    } else {
        j.next = 0; j.limit = 1; j.base = 0;
        run_stage(&j, 1, dec_worker2);
        j.next = 0; j.limit = j.nblocks - 1; j.base = 1;
        run_stage(&j, threads, dec_worker2);
    }
    double dw = now_wall() - t0;
    double dc = sum_cpu(&j, threads);
    int ok = memcmp(j.in, j.out, j.len) == 0;
    printf("decodeonly mode=%d threads=%d blocks=%d warm=%zu in=%zu "
           "dec_wall=%.6f dec_cpu=%.6f ok=%d\n",
           j.mode, threads, j.nblocks, j.warm, j.len, dw, dc, ok);
    free(cont); free(j.out); free(j.cpu); free(j.clen);
    free(j.cbuf); free(j.start); free(j.size); free(j.in);
    return ok ? 0 : 1;
}

int main(int argc, char **argv) {
    /* pecho IN OUT THREADS BLOCKS MODE [WARM] [PROFILE] */
    if (argc >= 2 && strcmp(argv[1], "-d") == 0) {
        echo_init_tables();
        if (argc < 5) { fprintf(stderr, "usage: pecho -d CONTAINER INFILE THREADS\n"); return 2; }
        return decode_only(argv[2], argv[3], atoi(argv[4]));
    }
    if (argc < 6) {
        fprintf(stderr, "usage: %s IN OUT THREADS BLOCKS MODE(0|1|2) [WARM] [PROFILE]\n", argv[0]);
        return 2;
    }
    echo_init_tables();
    const char *inpath = argv[1], *outpath = argv[2];
    int threads = atoi(argv[3]), nblocks = atoi(argv[4]), mode = atoi(argv[5]);
    size_t warm = argc > 6 ? (size_t)strtoull(argv[6], NULL, 10) : 0;
    int profile = argc > 7 ? atoi(argv[7]) : 0;
    if (threads < 1 || threads > 64 || nblocks < 1 || nblocks > 64) return 2;

    Job j;
    memset(&j, 0, sizeof(j));
    j.mode = mode; j.profile = profile; j.warm = warm;
    j.nblocks = nblocks; j.threads = threads;
    j.in = NULL;
    j.len = read_file(inpath, &j.in);
    j.start = calloc(nblocks, sizeof(size_t));
    j.size = calloc(nblocks, sizeof(size_t));
    j.cbuf = calloc(nblocks, sizeof(uint8_t *));
    j.clen = calloc(nblocks, sizeof(size_t));
    j.cpu = calloc(64, sizeof(double));
    j.out = malloc(j.len ? j.len : 1);
    if (!j.start || !j.size || !j.cbuf || !j.clen || !j.cpu || !j.out) abort();
    for (int b = 0; b < nblocks; b++) {
        j.start[b] = j.len * (size_t)b / (size_t)nblocks;
        j.size[b] = j.len * (size_t)(b + 1) / (size_t)nblocks - j.start[b];
    }
    if ((mode == 1 || mode == 2) && nblocks > 1 && warm > j.size[0]) {
        fprintf(stderr, "warm %zu exceeds block0 %zu\n", warm, j.size[0]);
        return 2;
    }

    /* ---- encode ---- */
    j.next = 0; j.limit = nblocks; j.base = 0;
    double e0 = now_wall();
    run_stage(&j, threads, enc_worker2);
    double ew = now_wall() - e0;
    double ec = sum_cpu(&j, threads);

    /* ---- container ---- */
    size_t hdr = HDR_BASE + 8 * (size_t)nblocks;
    size_t payload = 0;
    for (int b = 0; b < nblocks; b++) payload += j.clen[b];
    uint8_t *cont = malloc(hdr + payload);
    if (!cont) abort();
    memcpy(cont, MAGIC, 4);
    cont[4] = 1; cont[5] = (uint8_t)mode; cont[6] = (uint8_t)profile; cont[7] = 0;
    put32(cont + 8, (uint32_t)nblocks);
    put64(cont + 12, (uint64_t)j.len);
    put64(cont + 20, (uint64_t)warm);
    size_t off = hdr;
    for (int b = 0; b < nblocks; b++) {
        put64(cont + HDR_BASE + 8 * (size_t)b, (uint64_t)j.clen[b]);
        memcpy(cont + off, j.cbuf[b], j.clen[b]);
        off += j.clen[b];
    }
    write_file(outpath, cont, hdr + payload);

    /* ---- decode ---- */
    double d0 = now_wall();
    if (mode != 2 || nblocks == 1) {
        j.next = 0; j.limit = nblocks; j.base = 0;
        run_stage(&j, threads, dec_worker2);
    } else {
        /* stage 1: block 0 only */
        j.next = 0; j.limit = 1; j.base = 0;
        run_stage(&j, 1, dec_worker2);
        if (warm > j.size[0]) { fprintf(stderr, "bad warm\n"); return 2; }
        /* stage 2: remaining blocks, all threads */
        j.next = 0; j.limit = nblocks - 1; j.base = 1;
        run_stage(&j, threads, dec_worker2);
    }
    double dw = now_wall() - d0;
    double dc = sum_cpu(&j, threads);

    int ok = memcmp(j.in, j.out, j.len) == 0;
    printf("mode=%d threads=%d blocks=%d warm=%zu in=%zu container=%zu payload=%zu "
           "enc_wall=%.6f enc_cpu=%.6f dec_wall=%.6f dec_cpu=%.6f ok=%d\n",
           mode, threads, nblocks, warm, j.len, hdr + payload, payload,
           ew, ec, dw, dc, ok);

    free(cont); free(j.out); free(j.cpu); free(j.clen);
    for (int b = 0; b < nblocks; b++) free(j.cbuf[b]);
    free(j.cbuf); free(j.start); free(j.size); free(j.in);
    return ok ? 0 : 1;
}
