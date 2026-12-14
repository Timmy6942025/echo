/* Parallel wrapper around the thread-local-state byte coder.
 *
 * Design: block 0 is coded with a cold model and doubles as a training prefix
 * ("dictionary") for every later block.  The encoder already has those bytes,
 * so all blocks can be encoded in parallel.  The decoder recovers block 0
 * first (one short serial step), then decodes the remaining blocks in parallel
 * with models warmed on the decoded block-0 bytes.  No dictionary bytes are
 * transmitted: the size overhead is only the B block headers and the extra
 * cold-start cost of block 0.
 *
 * Stream: [magic "PFB3"][u32 B][u32 len_0 .. len_B-1][block_0 .. block_B-1]
 * Each block payload is a normal fb stream (CFG_ID byte + range-coded bytes).
 */
#include "fb_par.h"
#include "fb_tls.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#define PAR_MAGIC 0x33424650u   /* "PFB3", little-endian */
#define HDR_BYTES 8u
#define MAX_BLOCKS 4096u

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

int fb_par_nblocks(size_t n, int nthreads)
{
    int b = nthreads < 1 ? 1 : nthreads;
    if ((size_t)b > n) b = (int)n;
    if (b < 1) b = 1;
    return b;
}

/* Even split: first (n % B) blocks are one byte longer than the rest. */
size_t fb_par_block_off(size_t n, int b, int i)
{
    size_t base = n / (size_t)b, rem = n % (size_t)b;
    return (size_t)i * base + ((size_t)i < rem ? (size_t)i : rem);
}

size_t fb_par_block_len(size_t n, int b, int i)
{
    size_t base = n / (size_t)b, rem = n % (size_t)b;
    return base + ((size_t)i < rem ? 1u : 0u);
}

size_t fb_par_encode_bound(size_t n, int b)
{
    if (b < 1) b = 1;
    return HDR_BYTES + (size_t)b * 4u + n + (size_t)b * 16u + 16u;
}

const char *fb_par_config_name(void) { return fb_tls_config_name(); }

/* ---------------------------------------------------------------- encode */

typedef struct {
    const uint8_t *src;
    size_t n;
    int b;
    const void *primed;             /* snapshot of a model warmed on block 0 */
    uint8_t **buf;
    uint32_t *len;
    atomic_int next;
    atomic_int failed;
} enc_job;

static void *enc_worker(void *arg)
{
    enc_job *j = (enc_job *)arg;
    for (;;) {
        int i = atomic_fetch_add(&j->next, 1);
        if (i >= j->b) break;
        size_t off = fb_par_block_off(j->n, j->b, i);
        size_t len = fb_par_block_len(j->n, j->b, i);
        size_t dl = 0;
        /* Block 0 starts cold; every other block gets the shared snapshot. */
        if (i == 0) fb_tls_reset();
        else fb_tls_set_model(j->primed);
        if (fb_tls_encode(j->src + off, len, j->buf[i], &dl) != 0)
            atomic_store(&j->failed, 1);
        else
            j->len[i] = (uint32_t)dl;
    }
    return NULL;
}

int fb_par_encode(const uint8_t *src, size_t n, uint8_t *dst, size_t *dstlen,
                  int nthreads)
{
    if (!src || !dst || !dstlen) return -1;
    int b = fb_par_nblocks(n, nthreads);
    if ((size_t)b > MAX_BLOCKS) return -1;
    size_t klen = fb_par_block_len(n, b, 0);
    void *primed = NULL;

    enc_job j;
    j.src = src; j.n = n; j.b = b; j.primed = NULL;
    atomic_init(&j.next, 0);
    atomic_init(&j.failed, 0);
    j.buf = (uint8_t **)calloc((size_t)b, sizeof *j.buf);
    j.len = (uint32_t *)calloc((size_t)b, sizeof *j.len);
    primed = malloc(fb_tls_model_size());
    if (!j.buf || !j.len || !primed) {
        free(j.buf); free(j.len); free(primed); return -1;
    }

    for (int i = 0; i < b; i++) {
        size_t bl = fb_par_block_len(n, b, i);
        j.buf[i] = (uint8_t *)malloc(bl + 32u);
        if (!j.buf[i]) {
            for (int q = 0; q < i; q++) free(j.buf[q]);
            free(j.buf); free(j.len); free(primed); return -1;
        }
    }

    /* Read-only tables; init once so workers never race on lazy setup.
     * Prime once on this thread, then copy the resulting model to workers. */
    fb_tls_tables_init();
    fb_tls_prime(src, klen);
    fb_tls_get_model(primed);
    j.primed = primed;

    int nw = nthreads < 1 ? 1 : nthreads;
    if (nw > b) nw = b;
    pthread_t *tid = (pthread_t *)malloc((size_t)nw * sizeof *tid);
    if (!tid) {
        for (int i = 0; i < b; i++) free(j.buf[i]);
        free(j.buf); free(j.len); free(primed); return -1;
    }
    int started = 0;
    for (; started < nw; started++)
        if (pthread_create(&tid[started], NULL, enc_worker, &j) != 0) break;
    if (started == 0)
        enc_worker(&j);
    else
        for (int q = 0; q < started; q++) pthread_join(tid[q], NULL);
    free(tid);

    int rc = atomic_load(&j.failed) ? -1 : 0;
    if (rc == 0) {
        uint8_t *p = dst;
        wr32(p, PAR_MAGIC); p += 4;
        wr32(p, (uint32_t)b); p += 4;
        for (int i = 0; i < b; i++) { wr32(p, j.len[i]); p += 4; }
        for (int i = 0; i < b; i++) { memcpy(p, j.buf[i], j.len[i]); p += j.len[i]; }
        *dstlen = (size_t)(p - dst);
    }

    for (int i = 0; i < b; i++) free(j.buf[i]);
    free(j.buf); free(j.len); free(primed);
    return rc;
}

/* ---------------------------------------------------------------- decode */

typedef struct {
    const uint8_t **blk;
    uint32_t *len;
    uint8_t *dst;
    size_t n;
    int b;
    const void *primed;             /* snapshot of model warmed on decoded block 0 */
    atomic_int next;
    atomic_int failed;
} dec_job;

static void *dec_worker(void *arg)
{
    dec_job *j = (dec_job *)arg;
    for (;;) {
        int i = atomic_fetch_add(&j->next, 1);
        if (i >= j->b) break;
        size_t off = fb_par_block_off(j->n, j->b, i);
        size_t len = fb_par_block_len(j->n, j->b, i);
        fb_tls_set_model(j->primed);    /* decoded block 0 == encoder prime */
        if (fb_tls_decode(j->blk[i], j->len[i], j->dst + off, len) != 0)
            atomic_store(&j->failed, 1);
    }
    return NULL;
}

int fb_par_decode(const uint8_t *src, size_t srclen, uint8_t *dst, size_t n,
                  int nthreads)
{
    if (!src || (!dst && n)) return -1;
    if (srclen < HDR_BYTES || rd32(src) != PAR_MAGIC) return -1;
    uint32_t b = rd32(src + 4);
    if (b == 0) return n == 0 ? 0 : -1;
    if (b > MAX_BLOCKS || (size_t)b > n) return -1;
    if (HDR_BYTES + (size_t)b * 4u > srclen) return -1;

    const uint8_t **blk = (const uint8_t **)malloc((size_t)b * sizeof *blk);
    uint32_t *lens = (uint32_t *)malloc((size_t)b * sizeof *lens);
    if (!blk || !lens) { free(blk); free(lens); return -1; }
    size_t total = 0;
    for (uint32_t i = 0; i < b; i++) {
        uint32_t l = rd32(src + HDR_BYTES + (size_t)i * 4u);
        if (l < 6u) { free(blk); free(lens); return -1; }
        lens[i] = l;
        total += l;
    }
    if (HDR_BYTES + (size_t)b * 4u + total > srclen) {
        free(blk); free(lens); return -1;
    }
    const uint8_t *p = src + HDR_BYTES + (size_t)b * 4u;
    for (uint32_t i = 0; i < b; i++) { blk[i] = p; p += lens[i]; }

    fb_tls_tables_init();

    size_t klen = fb_par_block_len(n, (int)b, 0);
    void *primed = malloc(fb_tls_model_size());
    if (!primed) { free(blk); free(lens); return -1; }
    /* Serial step: block 0 cold-decodes and becomes the shared dictionary. */
    fb_tls_reset();
    if (fb_tls_decode(blk[0], lens[0], dst, klen) != 0) {
        free(primed); free(blk); free(lens); return -1;
    }
    fb_tls_prime(dst, klen);
    fb_tls_get_model(primed);

    dec_job j;
    j.blk = blk; j.len = lens; j.dst = dst; j.n = n; j.b = (int)b; j.primed = primed;
    atomic_init(&j.next, 1);        /* block 0 already done */
    atomic_init(&j.failed, 0);

    int nw = nthreads < 1 ? 1 : nthreads;
    if (nw > (int)b - 1) nw = (int)b - 1;
    pthread_t *tid = NULL;
    if (nw > 0) {
        tid = (pthread_t *)malloc((size_t)nw * sizeof *tid);
        if (!tid) { free(primed); free(blk); free(lens); return -1; }
    }
    int started = 0;
    for (; started < nw; started++)
        if (pthread_create(&tid[started], NULL, dec_worker, &j) != 0) break;
    if (started > 0)
        for (int q = 0; q < started; q++) pthread_join(tid[q], NULL);
    /* If no worker started, run the remaining blocks on this thread. */
    if (started < nw) dec_worker(&j);

    int rc = atomic_load(&j.failed) ? -1 : 0;
    free(tid); free(primed); free(blk); free(lens);
    return rc;
}
