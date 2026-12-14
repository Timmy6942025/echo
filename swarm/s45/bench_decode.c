/* S45 decode-throughput harness.  Links against echo.c, echo_prof.c or
 * echo_opt.c.  Usage: bench_decode <compressed> <plaintext> <iters> [profile]
 * Reports in-process decode MB/s (no CLI startup), byte-exact round trip,
 * and, for the instrumented build, the per-phase cycle breakdown.
 */
#include "echo.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

extern void s45_reset(void);
extern void s45_dump(void);
extern uint64_t s45_ph_init;

static uint64_t cycles(void) {
    uint64_t v;
    __asm__ __volatile__("mrs %0, cntvct_el0" : "=r"(v));
    return v;
}
static uint64_t freq(void) {
    uint64_t v;
    __asm__ __volatile__("mrs %0, cntfrq_el0" : "=r"(v));
    return v;
}
static uint8_t *readf(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END); long L = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)L ? (size_t)L : 1);
    if (fread(b, 1, (size_t)L, f) != (size_t)L) { perror("fread"); exit(1); }
    fclose(f); *n = (size_t)L; return b;
}
static uint64_t be64(const uint8_t *p) {
    uint64_t v = 0; for (int i = 0; i < 8; i++) v = (v << 8) | p[i]; return v;
}

int main(int argc, char **argv) {
    if (argc < 4) { fprintf(stderr, "usage: %s enc plain iters [profile]\n", argv[0]); return 1; }
    size_t clen, plen;
    uint8_t *enc = readf(argv[1], &clen);
    uint8_t *plain = readf(argv[2], &plen);
    int iters = atoi(argv[3]);
    uint64_t hdr = be64(enc);
    size_t orig = (size_t)(hdr & ((1ULL << 58) - 1));
    unsigned prof = (unsigned)((hdr >> 60) & 15);
    if (argc >= 5) prof = (unsigned)atoi(argv[4]);
    if (orig != plen) { fprintf(stderr, "orig %zu != plain %zu\n", orig, plen); return 2; }

    echo_init_tables();
    uint64_t f = freq();
    uint64_t best = ~0ULL, tot_init = 0;
    uint8_t *out = NULL;
    for (int it = 0; it < iters; it++) {
        EchoPredictor p;
        uint64_t t0 = cycles();
        echo_predictor_init(&p);
        echo_predictor_set_profile(&p, prof);
        uint64_t t1 = cycles();
        tot_init += t1 - t0;
        s45_reset();
        size_t outlen;
        uint64_t t2 = cycles();
        out = echo_decode(enc + 8, clen - 8, &outlen, &p, orig);
        uint64_t t3 = cycles();
        if (outlen != orig) { fprintf(stderr, "outlen %zu != %zu\n", outlen, orig); return 3; }
        if (it == iters - 1 || iters == 1) {
            if (outlen != plen || memcmp(out, plain, plen) != 0) {
                fprintf(stderr, "ROUNDTRIP FAIL\n"); return 4;
            }
        }
        uint64_t c = t3 - t2;
        if (c < best) best = c;
        if (it == iters - 1) s45_dump();
        echo_predictor_free(&p);
        free(out); out = NULL;
    }
    double secs = (double)best / (double)f;
    printf("PROFILE %u  RAW %zu  ITERS %d  FREQ %llu\n", prof, plen, iters,
           (unsigned long long)f);
    printf("INIT_TOTAL_CYCLES %llu (avg %llu)\n",
           (unsigned long long)tot_init, (unsigned long long)(tot_init / iters));
    printf("BEST_DECODE_CYCLES %llu  SECS %.6f  MB/s %.4f\n",
           (unsigned long long)best, secs, (double)plen / secs / 1e6);
    printf("ROUNDTRIP OK\n");
    return 0;
}
