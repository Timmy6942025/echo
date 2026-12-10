#include "plz.h"
#include "fastlz.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define MAGIC "PLZ1"

typedef struct {
    const uint8_t *src;
    size_t len;
    uint8_t *dst;
    size_t cap;
    size_t out;
    size_t want;
    int rc;
    FLZParams fp;
} Job;

static void cfg(FLZParams *p) {
    FLZ_defaults(p);
    p->hashBits = 14; p->candidates = 1; p->minMatch = 4;
    p->lazy = 0; p->reps = 4; p->insLimit = 8; p->hashBytes = 4;
    p->ofExact = 0;
}

static void *enc_job(void *arg) {
    Job *j = (Job *)arg;
    j->out = FLZ_compress(j->src, j->len, j->dst, j->cap, &j->fp);
    j->rc = j->out ? 0 : 1;
    return NULL;
}

static void *dec_job(void *arg) {
    Job *j = (Job *)arg;
    j->out = FLZ_decompress(j->src, j->len, j->dst, j->cap);
    j->rc = (j->out == j->want) ? 0 : 1;
    return NULL;
}

static void put32(uint8_t *p, uint32_t v) {
    p[0]=(uint8_t)(v>>24); p[1]=(uint8_t)(v>>16);
    p[2]=(uint8_t)(v>>8); p[3]=(uint8_t)v;
}
static uint32_t get32(const uint8_t *p) {
    return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];
}

uint8_t *plz_encode(const uint8_t *in, size_t inlen, size_t *outlen, int threads) {
    if (threads < 1) threads = 1;
    if (threads > 8) threads = 8;
    if (threads > (int)inlen) threads = (int)inlen ? (int)inlen : 1;
    size_t nb = (size_t)threads;
    size_t bs = (inlen + nb - 1) / nb;

    size_t cap_each = FLZ_compressBound(inlen/nb + 1);
    size_t alloc1 = 8 + 8 * nb + cap_each * nb;
    uint8_t *out = malloc(alloc1);
    if (!out) return NULL;
    memcpy(out, MAGIC, 4);
    put32(out + 4, (uint32_t)nb);

    Job jobs[8];
    pthread_t th[8];
    uint8_t *p = out + 8 + 8 * nb;
    for (size_t i = 0; i < nb; i++) {
        size_t off = i * bs;
        size_t len = inlen - off;
        if (len > bs) len = bs;
        jobs[i].src = in + off;
        jobs[i].len = len;
        jobs[i].dst = p;
        jobs[i].cap = cap_each;
        cfg(&jobs[i].fp);
        pthread_create(&th[i], NULL, enc_job, &jobs[i]);
        p += jobs[i].cap;
    }
    for (size_t i = 0; i < nb; i++) pthread_join(th[i], NULL);

    /* Rewrite compactly: 8-byte header + n * (4-byte length + frame). */
    uint8_t *res = malloc(8 + 8 * nb + inlen + 4096 * nb + 64);
    if (!res) { free(out); return NULL; }
    memcpy(res, out, 8);
    uint8_t *q = res + 8;
    for (size_t i = 0; i < nb; i++) {
        if (jobs[i].rc) { free(out); free(res); return NULL; }
        put32(q, (uint32_t)jobs[i].out);
        q += 4;
        put32(q, (uint32_t)jobs[i].len);
        q += 4;
        memcpy(q, jobs[i].dst, jobs[i].out);
        q += jobs[i].out;
    }
    free(out);
    *outlen = (size_t)(q - res);
    return res;
}

uint8_t *plz_decode(const uint8_t *in, size_t inlen, size_t *outlen) {
    if (inlen < 8 || memcmp(in, MAGIC, 4) != 0) return NULL;
    uint32_t nb = get32(in + 4);
    if (nb == 0 || nb > 8) return NULL;
    const uint8_t *p = in + 8;
    uint32_t clens[8], rlens[8];
    size_t total = 0;
    for (uint32_t i = 0; i < nb; i++) {
        if (p + 8 > in + inlen) return NULL;
        clens[i] = get32(p); p += 4;
        rlens[i] = get32(p); p += 4;
        if (p + clens[i] > in + inlen) return NULL;
        total += rlens[i];
        p += clens[i];
    }
    uint8_t *out = malloc(total ? total : 1);
    if (!out) return NULL;
    p = in + 8;
    size_t off = 0;
    int bad = 0;
    for (uint32_t i = 0; i < nb; i++) {
        p += 8;
        size_t got = FLZ_decompress(p, clens[i], out + off, rlens[i]);
        if (getenv("PLZDBG")) fprintf(stderr, "blk %u clen=%u rlen=%u got=%zu err=%s\n",
            i, clens[i], rlens[i], got, FLZ_error());
        if (got != rlens[i]) bad = 1;
        p += clens[i];
        off += rlens[i];
    }
    if (bad) { free(out); return NULL; }
    *outlen = total;
    return out;
}
