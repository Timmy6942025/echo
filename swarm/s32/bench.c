/* s32 offset-coding benchmark harness.
 *
 * Slurps corpora once, then for each config line on stdin:
 *   LABEL,key=value,key=value,...
 * compresses each corpus ITERS times (best-of timing), decompresses once,
 * verifies byte-exact round trip, prints one compact line:
 *
 *   LABEL TOTAL_SIZE s1..sN ENC_TOTAL enc1..encN DEC_TOTAL OK|BAD
 *
 * Keys: hb c m lazy r ctx ins hbytes mm of nr (nr = nearRep).
 * Usage: ./bench <iters> <file> [file...] < configs.txt
 */
#define _POSIX_C_SOURCE 200809L
#include "fastlz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

static uint8_t *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(2); }
    if (fseek(f, 0, SEEK_END)) { perror("seek"); exit(2); }
    long sz = ftell(f);
    if (sz < 0) { perror("tell"); exit(2); }
    fseek(f, 0, SEEK_SET);
    uint8_t *p = (uint8_t *)malloc((size_t)sz + 64);
    if (!p || fread(p, 1, (size_t)sz, f) != (size_t)sz) { perror("read"); exit(2); }
    fclose(f);
    *n = (size_t)sz;
    return p;
}

static int apply(FLZParams *p, char *s, char *label, size_t labcap) {
    char *tok = strtok(s, ",");
    if (!tok) return -1;
    snprintf(label, labcap, "%s", tok);
    while ((tok = strtok(NULL, ",")) != NULL) {
        char *eq = strchr(tok, '=');
        if (!eq) return -1;
        *eq = 0;
        int v = atoi(eq + 1);
        if      (!strcmp(tok, "hb"))     p->hashBits = v;
        else if (!strcmp(tok, "c"))      p->candidates = v;
        else if (!strcmp(tok, "m"))      p->minMatch = v;
        else if (!strcmp(tok, "lazy"))   p->lazy = v;
        else if (!strcmp(tok, "r"))      p->reps = v;
        else if (!strcmp(tok, "ctx"))    p->litCtx = v;
        else if (!strcmp(tok, "ins"))    p->insLimit = v;
        else if (!strcmp(tok, "hbytes")) p->hashBytes = v;
        else if (!strcmp(tok, "mm"))     p->maxMatch = v;
        else if (!strcmp(tok, "of"))     p->ofExact = v;
        else if (!strcmp(tok, "nr"))     p->nearRep = v;
        else { fprintf(stderr, "unknown key %s\n", tok); return -1; }
    }
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: %s <iters> <file> [file...] < configs\n", argv[0]);
        return 2;
    }
    int iters = atoi(argv[1]);
    if (iters < 1) iters = 1;
    int nf = argc - 2;
    size_t *n = malloc((size_t)nf * sizeof(*n));
    uint8_t **src = malloc((size_t)nf * sizeof(*src));
    uint8_t **dst = malloc((size_t)nf * sizeof(*dst));
    uint8_t **dec = malloc((size_t)nf * sizeof(*dec));
    size_t *cap = malloc((size_t)nf * sizeof(*cap));
    if (!n || !src || !dst || !dec || !cap) return 2;
    for (int f = 0; f < nf; f++) {
        src[f] = slurp(argv[f + 2], &n[f]);
        cap[f] = FLZ_compressBound(n[f]);
        dst[f] = (uint8_t *)malloc(cap[f] + 64);
        dec[f] = (uint8_t *)malloc(n[f] + 64);
    }

    char line[8192];
    while (fgets(line, sizeof(line), stdin)) {
        size_t L = strlen(line);
        while (L && (line[L - 1] == '\n' || line[L - 1] == '\r')) line[--L] = 0;
        if (!L || line[0] == '#') continue;
        char buf[8192];
        memcpy(buf, line, L + 1);
        FLZParams p;
        FLZ_defaults(&p);
        char label[256] = "cfg";
        if (apply(&p, buf, label, sizeof(label))) { printf("ERR %s\n", line); continue; }

        size_t sizes[64], tot = 0;
        double enc[64], decs[64], etot = 0, dtot = 0;
        int ok = 1;
        if (nf > 64) return 2;
        for (int f = 0; f < nf; f++) {
            size_t cs = 0;
            double best = 1e100;
            /* warm up once (allocator / tables) */
            cs = FLZ_compress(src[f], n[f], dst[f], cap[f], &p);
            for (int it = 0; it < iters; it++) {
                double t0 = now();
                size_t c2 = FLZ_compress(src[f], n[f], dst[f], cap[f], &p);
                double dt = now() - t0;
                if (c2) cs = c2;
                if (dt < best) best = dt;
            }
            if (!cs) { ok = 0; sizes[f] = 0; enc[f] = 0; continue; }
            sizes[f] = cs;
            tot += cs;
            enc[f] = (double)n[f] / best / 1e6;
            etot += (double)n[f] / best;

            double dbest = 1e100;
            size_t ds = 0;
            for (int it = 0; it < iters; it++) {
                double t0 = now();
                ds = FLZ_decompress(dst[f], cs, dec[f], n[f]);
                double dt = now() - t0;
                if (dt < dbest) dbest = dt;
            }
            decs[f] = (double)n[f] / dbest / 1e6;
            dtot += (double)n[f] / dbest;
            if (ds != n[f] || memcmp(dec[f], src[f], n[f])) {
                fprintf(stderr, "ROUNDTRIP FAIL %s on %s (got %zu want %zu: %s)\n",
                        label, argv[f + 2], ds, n[f], FLZ_error());
                ok = 0;
            }
        }
        printf("%s %zu", label, tot);
        for (int f = 0; f < nf; f++) printf(" %zu", sizes[f]);
        printf(" %.3f", etot / 1e6);
        for (int f = 0; f < nf; f++) printf(" %.3f", enc[f]);
        printf(" %.3f", dtot / 1e6);
        for (int f = 0; f < nf; f++) printf(" %.3f", decs[f]);
        printf(" %s\n", ok ? "OK" : "BAD");
        fflush(stdout);
    }
    return 0;
}
