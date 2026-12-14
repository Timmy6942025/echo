/* CRC32C microbenchmark: software table vs ARM hardware crc32cx vs batching.
 * All implementations return the identical CRC32C (Castagnoli) value.
 * Build: gcc -O3 -march=native -std=c11 -o crcbench crcbench.c
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <arm_acle.h>

/* ---------------- portable software table CRC32C ---------------- */
static uint32_t crc_table[256];
static void crc_init(void) {
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int k = 0; k < 8; k++)
            c = (c & 1) ? (0x82F63B78u ^ (c >> 1)) : (c >> 1);
        crc_table[i] = c;
    }
}
static uint32_t crc_sw(const uint8_t *data, size_t len) {
    uint32_t c = 0xFFFFFFFFu;
    while (len--) c = crc_table[(c ^ *data++) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

/* ---------------- current core implementation (= proto.c) ------- */
static uint32_t crc_hw_core(const uint8_t *data, size_t len) {
    uint32_t c = 0xFFFFFFFFu;
    while (len >= 8) {
        uint64_t v; memcpy(&v, data, 8);
        c = (uint32_t)__crc32cd(c, v);
        data += 8; len -= 8;
    }
    while (len--) c = __crc32cb(c, *data++);
    return c ^ 0xFFFFFFFFu;
}

/* ---------------- helper: fold tables ---------------------------
 * F(c,n) = CRC(zeros_n, c) [linear in c].  Represented as 4 byte tables.
 * Built once via hardware CRC over n zero bytes for each basis byte.
 */
typedef struct { uint32_t t[4][256]; } FoldTab;
static void fold_build(FoldTab *ft, size_t n) {
    for (int b = 0; b < 4; b++) {
        for (int d = 0; d < 256; d++) {
            uint32_t c = (uint32_t)d << (8*b);
            size_t rem = n;
            while (rem >= 8) { c = __crc32cd(c, 0); rem -= 8; }
            while (rem--) c = __crc32cb(c, 0);
            ft->t[b][d] = c;
        }
    }
}
static inline uint32_t fold_apply(const FoldTab *ft, uint32_t c) {
    return ft->t[0][c & 0xff] ^ ft->t[1][(c >> 8) & 0xff] ^
           ft->t[2][(c >> 16) & 0xff] ^ ft->t[3][(c >> 24) & 0xff];
}

/* ---------------- 2-way batched hardware CRC ---------------------
 * total = c1 ^ F(c0,L) ^ F(0xFFFFFFFF,2L)
 */
static FoldTab ft2L_a, ft4L_a;
static size_t built2_len = 0;
static uint32_t init_effect2;
static void batch2_build(size_t len) {
    size_t L = len / 2;
    fold_build(&ft2L_a, L);
    fold_build(&ft4L_a, 2*L);
    init_effect2 = fold_apply(&ft4L_a, 0xFFFFFFFFu);
    built2_len = len;
}
static uint32_t crc_hw_batch2(const uint8_t *data, size_t len) {
    if (len != built2_len) batch2_build(len);
    size_t L = len / 2;
    uint32_t c0 = 0, c1 = 0;
    const uint8_t *p = data;
    size_t rem = L;
    while (rem >= 8) { uint64_t v; memcpy(&v,p,8); c0 = __crc32cd(c0,v); p+=8; rem-=8; }
    while (rem--) c0 = __crc32cb(c0, *p++);
    rem = len - L;
    while (rem >= 8) { uint64_t v; memcpy(&v,p,8); c1 = __crc32cd(c1,v); p+=8; rem-=8; }
    while (rem--) c1 = __crc32cb(c1, *p++);
    return (c1 ^ fold_apply(&ft2L_a, c0) ^ init_effect2) ^ 0xFFFFFFFFu;
}

/* ---------------- 4-way batched hardware CRC ---------------------
 * Split message into 4 equal chunks of length L (last = remainder).
 * Compute each chunk's CRC from 0 in 4 independent chains, then combine:
 *   total = c3 ^ F(c2,L) ^ F(c1,2L) ^ F(c0,3L) ^ F(0xFFFFFFFF,4L)
 * F tables for L,2L,3L,4L are built once per message size.
 */
static FoldTab ftL, ft2L, ft3L, ft4L;
static size_t built_len = 0;
static uint32_t init_effect; /* F(0xFFFFFFFF, 4L) */

static void batch_build(size_t len) {
    size_t L = len / 4;
    fold_build(&ftL, L);
    fold_build(&ft2L, 2*L);
    fold_build(&ft3L, 3*L);
    fold_build(&ft4L, 4*L);
    init_effect = fold_apply(&ft4L, 0xFFFFFFFFu);
    built_len = len;
}
static uint32_t crc_hw_batch4(const uint8_t *data, size_t len) {
    if (len != built_len) batch_build(len);
    size_t L = len / 4;
    uint32_t c0 = 0, c1 = 0, c2 = 0, c3 = 0;
    const uint8_t *p = data;
    size_t rem = L;
    while (rem >= 8) { uint64_t v; memcpy(&v,p,8); c0 = __crc32cd(c0,v); p+=8; rem-=8; }
    while (rem--) c0 = __crc32cb(c0, *p++);
    rem = L;
    while (rem >= 8) { uint64_t v; memcpy(&v,p,8); c1 = __crc32cd(c1,v); p+=8; rem-=8; }
    while (rem--) c1 = __crc32cb(c1, *p++);
    rem = L;
    while (rem >= 8) { uint64_t v; memcpy(&v,p,8); c2 = __crc32cd(c2,v); p+=8; rem-=8; }
    while (rem--) c2 = __crc32cb(c2, *p++);
    rem = len - 3*L;
    while (rem >= 8) { uint64_t v; memcpy(&v,p,8); c3 = __crc32cd(c3,v); p+=8; rem-=8; }
    while (rem--) c3 = __crc32cb(c3, *p++);

    uint32_t r = c3 ^ fold_apply(&ftL, c2) ^ fold_apply(&ft2L, c1) ^
                 fold_apply(&ft3L, c0) ^ init_effect;
    return r ^ 0xFFFFFFFFu;
}

/* ---------------- timing ---------------- */
static double now_s(void) {
    /* CPU time, not wall time: immune to preemption on this loaded host. */
    struct timespec ts; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}
typedef uint32_t (*crcfn)(const uint8_t *, size_t);

static void bench(const char *name, crcfn fn, const uint8_t *buf, size_t len,
                  int iters, volatile uint32_t *sink) {
    fn(buf, len); /* warm */
    double best = 1e9, sum = 0;
    int reps = 5;
    for (int r = 0; r < reps; r++) {
        uint32_t acc = 0;
        double t0 = now_s();
        for (int i = 0; i < iters; i++) acc ^= fn(buf, len);
        double dt = now_s() - t0;
        *sink = acc;
        if (dt < best) best = dt;
        sum += dt;
    }
    double ns_per_byte = best * 1e9 / ((double)iters * (double)len);
    printf("%-12s len=%-8zu best=%.4f ms  %6.3f ns/B  %6.3f GB/s  acc=%08x\n",
           name, len, best*1e3, ns_per_byte,
           (double)len*iters/best/1e9, (uint32_t)*sink);
}

int main(int argc, char **argv) {
    crc_init();
    volatile uint32_t sink = 0;
    size_t sizes[] = {1024, 65536, 1048576};
    int iters[] = {20000, 2000, 200};
    if (argc > 1) { /* single size mode: crcbench <bytes> <iters> */
        sizes[0] = (size_t)strtoul(argv[1], NULL, 10);
        iters[0] = argc > 2 ? (int)strtoul(argv[2], NULL, 10) : 1000;
        sizes[1] = sizes[2] = 0; iters[1] = iters[2] = 0;
    }
    uint8_t *buf = malloc(1048576 + 16);
    for (size_t i = 0; i < 1048576; i++) buf[i] = (uint8_t)(i * 131 + 7);

    /* correctness cross-check on all sizes before timing */
    for (size_t s = 0; s < 3; s++) {
        if (!sizes[s]) continue;
        uint32_t a = crc_sw(buf, sizes[s]);
        uint32_t b = crc_hw_core(buf, sizes[s]);
        batch_build(sizes[s]);
        uint32_t c = crc_hw_batch4(buf, sizes[s]);
        uint32_t d = crc_hw_batch2(buf, sizes[s]);
        printf("check len=%zu sw=%08x hw=%08x batch4=%08x batch2=%08x %s\n",
               sizes[s], a, b, c, d, (a==b && b==c && c==d) ? "OK" : "FAIL");
        if (a != b || b != c || c != d) return 1;
    }
    printf("\n--- timings (best of 5, pinned with taskset -c 0 recommended) ---\n");
    for (size_t s = 0; s < 3; s++) {
        if (!sizes[s]) continue;
        printf("\n");
        bench("sw-table", crc_sw, buf, sizes[s], iters[s], &sink);
        bench("hw-core", crc_hw_core, buf, sizes[s], iters[s], &sink);
        bench("hw-batch2", crc_hw_batch2, buf, sizes[s], iters[s], &sink);
        bench("hw-batch4", crc_hw_batch4, buf, sizes[s], iters[s], &sink);
    }
    free(buf);
    return 0;
}
