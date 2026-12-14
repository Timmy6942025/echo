/* s35 benchmark: one-shot vs chunked (byte / lz) vs zstd streaming.
 * Each configuration runs in its own forked child so ru_maxrss is isolated. */
#include "chunk.h"
#include "fb_stream.h"
#include "fastlz.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/wait.h>
#include <sys/resource.h>
#include <errno.h>

static double now_sec(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}
static long rss_kb(void)
{
    struct rusage ru;
    getrusage(RUSAGE_SELF, &ru);
    return ru.ru_maxrss;
}
static uint8_t *slurp(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END); long l = ftell(f); rewind(f);
    uint8_t *b = malloc(l ? (size_t)l : 1);
    if (fread(b, 1, (size_t)l, f) != (size_t)l) { perror("fread"); exit(1); }
    fclose(f);
    *n = (size_t)l;
    return b;
}
static void emit(const char *name, double enc, double dec, size_t size,
                 size_t total, long rss, int ok, const char *note)
{
    printf("RESULT %-18s enc=%8.3fs (%6.2f MB/s) dec=%8.3fs (%6.2f MB/s) "
           "size=%9zu ratio=%.5f rss=%7ld kB roundtrip=%s%s%s\n",
           name, enc, enc > 0 ? total/enc/1e6 : 0.0,
           dec, dec > 0 ? total/dec/1e6 : 0.0,
           size, total ? (double)size/total : 0.0, rss,
           ok ? "EXACT" : "FAIL", note ? " " : "", note ? note : "");
    fflush(stdout);
}
static void lz_params(FLZParams *fp)
{
    FLZ_defaults(fp);
    fp->hashBits = 11; fp->candidates = 4; fp->minMatch = 5;
    fp->lazy = 2; fp->reps = 8; fp->insLimit = 4; fp->hashBytes = 8;
    fp->ofExact = 2;
}

/* ---------------- one-shot reference ---------------- */
static void run_oneshot(const char *path, int mode)
{
    size_t total = 0;
    uint8_t *in = slurp(path, &total);
    size_t cap = mode == CHUNK_MODE_BYTE ? total + 1024 : FLZ_compressBound(total);
    uint8_t *enc = malloc(cap + 8);
    uint8_t *dec = malloc(total ? total : 1);
    double t0 = now_sec(), t1, t2;
    size_t enclen = 0;
    FLZParams fp; lz_params(&fp);
    if (mode == CHUNK_MODE_BYTE) {
        if (fb_encode(in, total, enc + 8, &enclen)) { printf("RESULT one-byte ENC FAIL\n"); exit(1); }
    } else {
        enclen = FLZ_compress(in, total, enc + 8, cap, &fp);
        if (!enclen) { printf("RESULT one-lz ENC FAIL\n"); exit(1); }
    }
    t1 = now_sec();
    int ok;
    if (mode == CHUNK_MODE_BYTE)
        ok = fb_decode(enc + 8, enclen, dec, total) == 0;
    else
        ok = FLZ_decompress(enc + 8, enclen, dec, total) == total;
    t2 = now_sec();
    if (ok) ok = memcmp(in, dec, total) == 0;
    emit(mode == CHUNK_MODE_BYTE ? "one-byte" : "one-lz",
         t1-t0, t2-t1, enclen + 8, total, rss_kb(), ok, "8B header");
    free(in); free(enc); free(dec);
}

/* ---------------- chunked file I/O ---------------- */
static void run_chunked(const char *path, const char *tag, int mode, int pipe)
{
    char encp[256], decp[256];
    snprintf(encp, sizeof encp, "/tmp/s35_%s.enc", tag);
    snprintf(decp, sizeof decp, "/tmp/s35_%s.out", tag);
    ChunkStats es, ds;
    if (chunk_encode_file(path, encp, mode, 65536, pipe, &es)) {
        printf("RESULT %s ENC FAIL rc=%d\n", tag, es.rc); exit(1);
    }
    if (chunk_decode_file(encp, decp, &ds)) {
        printf("RESULT %s DEC FAIL rc=%d\n", tag, ds.rc); exit(1);
    }
    /* Verify byte-exactly WITHOUT slurping the 4 MB input into the measured
     * child: a streaming compare keeps the reported RSS honest. */
    FILE *fi = fopen(path, "rb"), *fo = fopen(decp, "rb");
    fseek(fi, 0, SEEK_END); long il = ftell(fi); rewind(fi);
    fseek(fo, 0, SEEK_END); long ol = ftell(fo); rewind(fo);
    size_t total = (size_t)il;
    uint8_t *a = malloc(65536), *b = malloc(65536);
    int ok = (il == ol);
    size_t off = 0;
    while (ok && off < total) {
        size_t m = total - off; if (m > 65536) m = 65536;
        if (fread(a, 1, m, fi) != m || fread(b, 1, m, fo) != m ||
            memcmp(a, b, m) != 0) ok = 0;
        off += m;
    }
    if (ok && fgetc(fo) != EOF) ok = 0;
    free(a); free(b); fclose(fi); fclose(fo);
    emit(tag, es.enc_secs, ds.dec_secs, es.comp_size, total, rss_kb(), ok,
         pipe ? "64KiB, prefetch" : "64KiB");
}

/* ---------------- byte-stream equivalence check ---------------- */
static void check_byte_equivalence(const char *path)
{
    size_t total = 0;
    uint8_t *in = slurp(path, &total);
    size_t onelen = 0;
    uint8_t *one = malloc(total + 1024);
    if (fb_encode(in, total, one, &onelen)) { printf("EQUIV FAIL encode\n"); exit(1); }
    size_t clen = 0;
    uint8_t *chunked = slurp("/tmp/s35_chunk-byte.enc", &clen);
    /* chunked payload = one-shot stream minus its leading CFG_ID byte */
    int ok = clen == CHUNK_HDR + onelen - 1 &&
             memcmp(chunked + CHUNK_HDR, one + 1, onelen - 1) == 0;
    printf("EQUIV byte: one-shot=%zu chunked-payload=%zu %s\n",
           onelen, clen - CHUNK_HDR, ok ? "BYTE-IDENTICAL" : "DIFFERENT");
    fflush(stdout);
    if (!ok) exit(1);
    free(in); free(one); free(chunked);
}

/* ---------------- zstd CLI streaming ---------------- */
typedef struct { int fd; const uint8_t *buf; size_t n; } WriteArg;
static void *feeder(void *p)
{
    WriteArg *a = (WriteArg *)p;
    size_t off = 0;
    while (off < a->n) {
        size_t step = a->n - off;
        if (step > 65536) step = 65536;
        ssize_t w = write(a->fd, a->buf + off, step);
        if (w <= 0) break;
        off += (size_t)w;
    }
    close(a->fd);
    return NULL;
}
static int zstd_run(const char *arg, const uint8_t *in, size_t inlen,
                    uint8_t **out, size_t *outlen, double *secs, long *rss)
{
    int pin[2], pout[2];
    if (pipe(pin) || pipe(pout)) return -1;
    double t0 = now_sec();
    pid_t pid = fork();
    if (pid == 0) {
        dup2(pin[0], STDIN_FILENO);
        dup2(pout[1], STDOUT_FILENO);
        close(pin[0]); close(pin[1]); close(pout[0]); close(pout[1]);
        execl("/usr/bin/zstd", "zstd", arg, "-q", "-", (char *)NULL);
        _exit(127);
    }
    close(pin[0]); close(pout[1]);
    WriteArg wa = { pin[1], in, inlen };
    pthread_t tid;
    pthread_create(&tid, NULL, feeder, &wa);
    size_t cap = inlen + 65536, len = 0;
    uint8_t *buf = malloc(cap);
    for (;;) {
        if (len == cap) { cap *= 2; buf = realloc(buf, cap); }
        ssize_t r = read(pout[0], buf + len, cap - len);
        if (r > 0) len += (size_t)r;
        else if (r == 0) break;
        else if (errno == EINTR) continue;
        else break;
    }
    close(pout[0]);
    pthread_join(tid, NULL);
    int status = 0;
    struct rusage ru;
    wait4(pid, &status, 0, &ru);
    *secs = now_sec() - t0;
    *rss = ru.ru_maxrss;
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) { free(buf); return -1; }
    *out = buf; *outlen = len;
    return 0;
}
static void run_zstd(const char *path, const char *arg, const char *tag)
{
    size_t total = 0;
    uint8_t *in = slurp(path, &total);
    uint8_t *enc = NULL; size_t enclen = 0;
    double et, dt; long er, dr;
    if (zstd_run(arg, in, total, &enc, &enclen, &et, &er)) {
        printf("RESULT %s ENC FAIL\n", tag); exit(1);
    }
    uint8_t *dec = NULL; size_t declen = 0;
    if (zstd_run("-d", enc, enclen, &dec, &declen, &dt, &dr)) {
        printf("RESULT %s DEC FAIL\n", tag); exit(1);
    }
    int ok = declen == total && memcmp(in, dec, total) == 0;
    emit(tag, et, dt, enclen, total, er > dr ? er : dr, ok, "stream stdin->stdout");
    free(in); free(enc); free(dec);
}

static void usage(void)
{
    fprintf(stderr,
      "usage: chunkbench run <file>     # all measurements in child processes\n"
      "       chunkbench runmem <file> # Echo modes only (memory-scaling check)\n"
      "       chunkbench equiv <file>  # byte-stream equivalence only\n");
    exit(1);
}

int main(int argc, char **argv)
{
    if (argc < 3) usage();
    const char *what = argv[1], *path = argv[2];
    if (strcmp(what, "equiv") == 0) { check_byte_equivalence(path); return 0; }
    int memonly = (strcmp(what, "runmem") == 0);
    if (!memonly && strcmp(what, "run") != 0) usage();

    struct Case { const char *tag; int kind; int mode; int pipe; const char *zarg; } cases[] = {
        { "one-byte",      1, CHUNK_MODE_BYTE, 0, NULL },
        { "one-lz",        1, CHUNK_MODE_LZ,   0, NULL },
        { "chunk-byte",    2, CHUNK_MODE_BYTE, 0, NULL },
        { "chunk-byte-pipe",2, CHUNK_MODE_BYTE, 1, NULL },
        { "chunk-lz",      2, CHUNK_MODE_LZ,   0, NULL },
        { "chunk-lz-pipe", 2, CHUNK_MODE_LZ,   1, NULL },
        { "zstd-1-stream", 3, 0, 0, "-1" },
        { "zstd-19-stream",3, 0, 0, "-19" },
    };
    size_t ncase = memonly ? 4 : sizeof cases / sizeof cases[0];
    for (size_t i = 0; i < ncase; i++) {
        pid_t pid = fork();
        if (pid == 0) {
            if (cases[i].kind == 1) run_oneshot(path, cases[i].mode);
            else if (cases[i].kind == 2) run_chunked(path, cases[i].tag, cases[i].mode, cases[i].pipe);
            else run_zstd(path, cases[i].zarg, cases[i].tag);
            _exit(0);
        }
        int status = 0;
        waitpid(pid, &status, 0);
        if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
            fprintf(stderr, "case %s exited abnormally\n", cases[i].tag);
    }
    check_byte_equivalence(path);
    return 0;
}
