/* Parallel block Echo codec: split input into independent blocks and run a
 * separate max-profile Echo predictor on each block in a pthread. The wire
 * format stores per-block compressed lengths; raw lengths are derived from
 * the equal-split policy. Decoding is symmetric.
 */
#include "pecho.h"
#include "echo.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#define MAGIC "PECH2"
unsigned g_pecho_profile = ECHO_PROFILE_LITE;


typedef struct {
    const uint8_t *src;
    size_t len;
    uint8_t *dst;
    size_t out;
    EchoPredictor p;
    int rc;
    unsigned want;
} Job;

static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);  p[3] = (uint8_t)v;
}
static uint32_t get32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static void *enc_job(void *arg) {
    Job *j = (Job *)arg;
    echo_predictor_init(&j->p);
    echo_predictor_set_profile(&j->p, (unsigned)j->want);
    uint8_t *c = echo_encode(j->src, j->len, &j->out, &j->p);
    j->rc = c ? 0 : 1;
    if (c) { memcpy(j->dst, c, j->out); free(c); }
    echo_predictor_free(&j->p);
    return NULL;
}

static void *dec_job(void *arg) {
    Job *j = (Job *)arg;
    echo_predictor_init(&j->p);
    echo_predictor_set_profile(&j->p, (unsigned)j->want);
    size_t got = 0;
    uint8_t *d = echo_decode(j->src, j->len, &got, &j->p, j->out);
    j->rc = (d && got == j->out) ? 0 : 1;
    if (d) { memcpy(j->dst, d, got); free(d); }
    echo_predictor_free(&j->p);
    return NULL;
}

/* out = MAGIC(5) + threads(1) + total(4) + per block: clen(4)+frame.
 * rlen is not stored: the encoder splits equally (bs = ceil(total/nb),
 * block i = min(bs, total - i*bs)), so the decoder derives it from total/nb. */
uint8_t *pecho_encode(const uint8_t *in, size_t inlen, size_t *outlen, int threads) {
    if (threads < 1) threads = 1;
    if (threads > 8) threads = 8;
    echo_init_tables();
    if ((size_t)threads > inlen) threads = inlen ? (int)inlen : 1;
    size_t nb = (size_t)threads;
    size_t bs = (inlen + nb - 1) / nb;

    Job jobs[8];
    pthread_t th[8];
    uint8_t *tmp[8];
    for (size_t i = 0; i < nb; i++) {
        size_t off = i * bs, len = inlen - off;
        if (len > bs) len = bs;
        jobs[i].src = in + off;
        jobs[i].len = len;
        jobs[i].out = 0;
        jobs[i].rc = 1;
        jobs[i].want = g_pecho_profile;
        tmp[i] = malloc(len + len / 4 + 4096);
        jobs[i].dst = tmp[i];
        pthread_create(&th[i], NULL, enc_job, &jobs[i]);
    }
    for (size_t i = 0; i < nb; i++) pthread_join(th[i], NULL);
    size_t total = 11 + 4 * nb;
    for (size_t i = 0; i < nb; i++) total += jobs[i].out;
    uint8_t *out = malloc(total);
    if (!out) { for (size_t i = 0; i < nb; i++) free(tmp[i]); return NULL; }
    memcpy(out, MAGIC, 5);
    out[5] = (uint8_t)nb;
    out[6] = (uint8_t)g_pecho_profile;
    put32(out + 7, (uint32_t)inlen);

    uint8_t *q = out + 11;
    for (size_t i = 0; i < nb; i++) {
        if (jobs[i].rc) { free(out); for (size_t k = 0; k < nb; k++) free(tmp[k]); return NULL; }
        put32(q, (uint32_t)jobs[i].out); q += 4;
        memcpy(q, jobs[i].dst, jobs[i].out);
        q += jobs[i].out;
        free(tmp[i]);
    }
    *outlen = (size_t)(q - out);
    return out;
}

uint8_t *pecho_decode(const uint8_t *in, size_t inlen, size_t *outlen) {
    if (inlen < 11 || memcmp(in, MAGIC, 5)) return NULL;
    uint32_t nb = in[5];
    g_pecho_profile = in[6];
    uint32_t total = get32(in + 7);
    if (!nb || nb > 8) return NULL;
    const uint8_t *p = in + 11;
    uint32_t cl[8];
    for (uint32_t i = 0; i < nb; i++) {
        if (p + 4 > in + inlen) return NULL;
        cl[i] = get32(p); p += 4;
        if (p + cl[i] > in + inlen) return NULL;
        p += cl[i];
    }
    uint8_t *out = malloc(total ? total : 1);
    if (!out) return NULL;
    /* The LUT arrays are shared globals: initialise them in this thread
     * before the decode workers start, exactly as pecho_encode does. */
    echo_init_tables();
    Job jobs[8];
    pthread_t th[8];
    uint8_t *tmp[8];
    p = in + 11;
    /* Raw block lengths are not stored: derive the encoder's equal split
     * (bs = ceil(total/nb), block i = min(bs, total - i*bs)) as we go. */
    size_t bs = ((size_t)total + nb - 1) / nb, roff = 0;
    for (uint32_t i = 0; i < nb; i++) {
        size_t r = (size_t)total - roff;
        if (r > bs) r = bs;
        roff += r;
        p += 4;
        jobs[i].src = p;
        jobs[i].len = cl[i];
        jobs[i].out = r;
        jobs[i].rc = 1;
        jobs[i].want = g_pecho_profile;
        tmp[i] = malloc(r ? r : 1);
        jobs[i].dst = tmp[i];
        pthread_create(&th[i], NULL, dec_job, &jobs[i]);
        p += cl[i];
    }
    for (uint32_t i = 0; i < nb; i++) pthread_join(th[i], NULL);
    /* Reassemble in order (threads may finish out of order). */
    int bad = 0;
    size_t off = 0;
    for (uint32_t i = 0; i < nb; i++) {
        if (jobs[i].rc) bad = 1;
        else { memcpy(out + off, tmp[i], jobs[i].out); off += jobs[i].out; }
        free(tmp[i]);
    }
    if (bad || off != total) { free(out); return NULL; }
    *outlen = total;
    return out;
}
