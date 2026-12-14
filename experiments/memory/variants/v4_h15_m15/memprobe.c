/* Exact memory probe for Echo predictors.
 * Build with -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free.
 * Usage: ./memprobe [input-file]
 */
#include "echo.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>

void *__real_malloc(size_t);
void *__real_calloc(size_t, size_t);
void *__real_realloc(void *, size_t);

static int tracking;
static size_t alloc_total;
static size_t call_count;
#define NBUCK 64
static size_t bucket_sz[NBUCK];
static int bucket_n[NBUCK];

static void log_alloc(size_t n) {
    alloc_total += n;
    call_count++;
    for (int i = 0; i < NBUCK; i++) {
        if (bucket_sz[i] == n) { bucket_n[i]++; return; }
        if (bucket_n[i] == 0) { bucket_sz[i] = n; bucket_n[i] = 1; return; }
    }
}

void *__wrap_malloc(size_t n) {
    void *p = __real_malloc(n);
    if (p && tracking) log_alloc(n);
    return p;
}
void *__wrap_calloc(size_t a, size_t b) {
    void *p = __real_calloc(a, b);
    if (p && tracking) log_alloc(a * b);
    return p;
}
void *__wrap_realloc(void *q, size_t n) {
    /* Not used by echo_predictor_init; do not attempt to un-track old ptr. */
    void *p = __real_realloc(q, n);
    return p;
}

static void status(const char *tag) {
    FILE *f = fopen("/proc/self/status", "r");
    char line[256];
    long vmsize = -1, rss = -1, anon = -1, file = -1;
    while (f && fgets(line, sizeof(line), f)) {
        if (strncmp(line, "VmSize:", 7) == 0) sscanf(line + 7, "%ld", &vmsize);
        if (strncmp(line, "VmRSS:", 6) == 0) sscanf(line + 6, "%ld", &rss);
        if (strncmp(line, "RssAnon:", 8) == 0) sscanf(line + 8, "%ld", &anon);
        if (strncmp(line, "RssFile:", 8) == 0) sscanf(line + 8, "%ld", &file);
    }
    if (f) fclose(f);
    struct mallinfo2 mi = mallinfo2();
    printf("%-22s VmSize=%7ld KiB VmRSS=%7ld KiB RssAnon=%7ld KiB "
           "RssFile=%6ld KiB uordblks=%9zu B\n",
           tag, vmsize, rss, anon, file, mi.uordblks);
}

int main(int argc, char **argv) {
    echo_init_tables();
    printf("sizeof(EchoPredictor)=%zu sizeof(EchoEntry)=%zu sizeof(EchoSlot)=%zu\n",
           sizeof(EchoPredictor), sizeof(EchoEntry), sizeof(EchoSlot));
    status("after tables");

    EchoPredictor p;
    alloc_total = call_count = 0;
    memset(bucket_n, 0, sizeof(bucket_n));
    memset(bucket_sz, 0, sizeof(bucket_sz));
    tracking = 1;
    echo_predictor_init(&p);
    tracking = 0;
    printf("init allocations: %zu calls=%zu total=%zu B (%.3f MiB)\n",
           call_count, alloc_total, alloc_total, alloc_total / 1048576.0);
    for (int i = 0; i < NBUCK; i++) if (bucket_n[i]) {
        printf("  alloc %9zu B x %3d = %9zu B\n",
               bucket_sz[i], bucket_n[i], bucket_sz[i] * (size_t)bucket_n[i]);
    }
    status("after init");

    if (argc > 2 && strcmp(argv[1], "--touch") == 0) {
        /* Direct predictor sweep: no encoder output allocations at all, so
         * the counter measures only lazily allocated model tables. */
        FILE *f = fopen(argv[2], "rb");
        if (!f) { perror("fopen"); return 1; }
        fseek(f, 0, SEEK_END);
        long n = ftell(f);
        fseek(f, 0, SEEK_SET);
        uint8_t *in = malloc(n ? (size_t)n : 1);
        if (fread(in, 1, (size_t)n, f) != (size_t)n) { perror("fread"); return 1; }
        fclose(f);
        alloc_total = 0;
        tracking = 1;
        for (long i = 0; i < n; i++) {
            uint8_t cur = 0;
            echo_predictor_begin_byte(&p);
            for (int j = 0; j < 8; j++) {
                echo_predictor_predict(&p, j, cur);
                echo_predictor_update(&p, (in[i] >> (7 - j)) & 1);
                cur = (uint8_t)((cur << 1) | ((in[i] >> (7 - j)) & 1));
            }
            echo_predictor_push_byte(&p, in[i]);
        }
        tracking = 0;
        printf("lazy touch allocations: %zu B (%.3f MiB)\n",
               alloc_total, alloc_total / 1048576.0);
        status("after touch");
        free(in);
    } else if (argc > 1 && strcmp(argv[1], "--touch") != 0) {
        FILE *f = fopen(argv[1], "rb");
        if (!f) { perror("fopen"); return 1; }
        fseek(f, 0, SEEK_END);
        long n = ftell(f);
        fseek(f, 0, SEEK_SET);
        uint8_t *in = malloc(n ? (size_t)n : 1);
        if (fread(in, 1, (size_t)n, f) != (size_t)n) { perror("fread"); return 1; }
        fclose(f);
        status("after input read");
        size_t outlen;
        tracking = 0;
        uint8_t *out = echo_encode(in, (size_t)n, &outlen, &p);
        printf("encoded %ld B -> %zu B\n", n, outlen);
        status("after encode");
        free(out); free(in);
    }
    echo_predictor_free(&p);
    status("after free");
    return 0;
}
