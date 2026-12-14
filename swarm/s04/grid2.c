/* Fast size-only grid harness: slurp each file once, sweep configs supplied
 * on stdin as comma-separated key=value pairs. Verifies byte-exact round trip.
 * Usage: ./grid2 <file> [file2 ...] < configs.txt
 */
#include "fastlz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *p = (uint8_t *)malloc((size_t)sz + 64);
    if (fread(p, 1, (size_t)sz, f) != (size_t)sz) { perror("read"); exit(1); }
    fclose(f); *n = (size_t)sz; return p;
}

static int apply(FLZParams *p, char *s) {
    char *tok;
    while ((tok = strtok(s, ",")) != NULL) {
        s = NULL;
        char *eq = strchr(tok, '=');
        if (!eq) return -1;
        *eq = 0; int v = atoi(eq + 1);
        if (!strcmp(tok, "hb")) p->hashBits = v;
        else if (!strcmp(tok, "c")) p->candidates = v;
        else if (!strcmp(tok, "m")) p->minMatch = v;
        else if (!strcmp(tok, "lazy")) p->lazy = v;
        else if (!strcmp(tok, "r")) p->reps = v;
        else if (!strcmp(tok, "ctx")) p->litCtx = v;
        else if (!strcmp(tok, "ins")) p->insLimit = v;
        else if (!strcmp(tok, "hbytes")) p->hashBytes = v;
        else if (!strcmp(tok, "mm")) p->maxMatch = v;
        else if (!strcmp(tok, "ofexact")) p->ofExact = v;
        else if (!strcmp(tok, "nearrep")) p->nearRep = v;
        else if (!strcmp(tok, "lskip")) p->lazySkip = v;
        else { fprintf(stderr, "unknown param %s\n", tok); return -1; }
    }
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: %s <file> [file...] < configs\n", argv[0]); return 2; }
    int nf = argc - 1;
    size_t *n = malloc(nf * sizeof(*n));
    uint8_t **src = malloc(nf * sizeof(*src));
    uint8_t **dst = malloc(nf * sizeof(*dst));
    uint8_t **dec = malloc(nf * sizeof(*dec));
    size_t *cap = malloc(nf * sizeof(*cap));
    for (int f = 0; f < nf; f++) {
        src[f] = slurp(argv[f + 1], &n[f]);
        cap[f] = FLZ_compressBound(n[f]);
        dst[f] = malloc(cap[f] + 64); dec[f] = malloc(n[f] + 64);
    }
    char line[4096];
    while (fgets(line, sizeof(line), stdin)) {
        size_t L = strlen(line);
        while (L && (line[L-1] == '\n' || line[L-1] == '\r')) line[--L] = 0;
        if (!L || line[0] == '#') continue;
        char buf[4096]; memcpy(buf, line, L + 1);
        FLZParams p; FLZ_defaults(&p);
        if (apply(&p, buf)) { printf("ERR parse %s\n", line); continue; }
        printf("%s", line);
        int ok = 1;
        for (int f = 0; f < nf; f++) {
            size_t cs = FLZ_compress(src[f], n[f], dst[f], cap[f], &p);
            if (!cs) { printf(" FAIL(%s)", argv[f+1]); ok = 0; continue; }
            size_t ds = FLZ_decompress(dst[f], cs, dec[f], n[f]);
            if (ds != n[f] || memcmp(dec[f], src[f], n[f])) {
                printf(" ROUNDTRIP_FAIL(%s)", argv[f+1]); ok = 0;
            }
            printf(" %zu", cs);
        }
        printf(" %s\n", ok ? "OK" : "BAD");
        fflush(stdout);
    }
    return 0;
}
