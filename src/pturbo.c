/* Parallel turbo container, persistent worker-pool variant.
 *
 * Same wire format, same block split and same per-block codec as pturbo.c, so
 * the container is byte-identical for a given thread count.  Only the
 * scheduling changes: the first parallel call lazily starts nproc-1 detached
 * workers (the caller is the nproc-th worker) and every later call hands them
 * blocks through a condvar instead of paying pthread_create/join again.
 *
 * Trade-offs, deliberate and documented:
 *  - one process-wide pool and one call lock: two threads calling the codec at
 *    the same time are serialized (the old code was reentrant);
 *  - workers live until the process exits (like an OpenMP pool);
 *  - a forked child has no workers, but the caller drains the queue itself, so
 *    it cannot deadlock - it just runs the blocks alone.
 */
#include "pturbo.h"
#include "turbo.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define PT_MAGIC   "PTB1"
#ifndef PT_MINBLK
#define PT_MINBLK  (256u * 1024u)
#endif
#define PT_MAXTH   8
#define PT_MAXNB   64

typedef struct {
    const uint8_t *src;
    size_t len;
    uint8_t *dst;
    size_t cap;
    size_t out;
    int rc;
} PtJob;

static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static uint32_t get32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static void pt_run_one(PtJob *j, int dec) {
    if (!dec) {
        j->out = TURBO_compress(j->src, j->len, j->dst, j->cap);
        j->rc = j->out ? 0 : 1;
    } else {
        j->out = TURBO_decompress(j->src, j->len, j->dst, j->cap);
        j->rc = (j->out == j->cap) ? 0 : 1;
    }
}

/* ---- persistent worker pool ---- */
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_call = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_work = PTHREAD_COND_INITIALIZER;
static pthread_cond_t g_done = PTHREAD_COND_INITIALIZER;
static PtJob *g_jobs;
static size_t g_nb, g_next, g_done_n, g_share;
static int g_dec, g_need, g_active;
static unsigned g_gen;
static pthread_once_t g_once = PTHREAD_ONCE_INIT;
static int g_nworkers;

/* Claim and run blocks until the queue is empty or `quota` blocks ran
 * (quota 0 = no limit); count completions.  Returns blocks run. */
static size_t pt_drain(size_t quota) {
    size_t ran = 0;
    for (;;) {
        if (quota && ran >= quota) return ran;
        size_t i = __atomic_fetch_add(&g_next, 1, __ATOMIC_RELAXED);
        if (i >= g_nb) return ran;
        pt_run_one(&g_jobs[i], g_dec);
        ran++;
        pthread_mutex_lock(&g_mu);
        g_done_n++;
        pthread_cond_signal(&g_done);
        pthread_mutex_unlock(&g_mu);
    }
}

static void *pt_worker(void *arg) {
    unsigned mygen = 0;
    int joined = 0;   /* already took a slot in mygen */
    (void)arg;
    for (;;) {
        pthread_mutex_lock(&g_mu);
        for (;;) {
            if (g_gen != mygen) { mygen = g_gen; joined = 0; }
            if (!joined && g_need > 0) { g_need--; g_active++; joined = 1; break; }
            pthread_cond_wait(&g_work, &g_mu);
        }
        pthread_mutex_unlock(&g_mu);
        pt_drain(g_share);
        pthread_mutex_lock(&g_mu);
        if (--g_active == 0) pthread_cond_signal(&g_done);
        pthread_mutex_unlock(&g_mu);
    }
    return NULL;
}

static void pt_pool_init(void) {
    long nc = sysconf(_SC_NPROCESSORS_ONLN);
    if (nc < 1) nc = 1;
    if (nc > PT_MAXTH) nc = PT_MAXTH;
    int nw = (int)nc - 1;   /* caller is a worker too */
    int made = 0;
    for (int i = 0; i < nw; i++) {
        pthread_t t;
        if (pthread_create(&t, NULL, pt_worker, NULL) != 0) break;
        pthread_detach(t);
        made++;
    }
    g_nworkers = made;
}

/* Run all blocks with at most `nth` workers, caller included. */
static void pt_run(PtJob *jobs, size_t nb, int nth, int dec) {
    if ((size_t)nth > nb) nth = (int)nb;
    if (nth <= 1) {
        for (size_t i = 0; i < nb; i++) pt_run_one(&jobs[i], dec);
        return;
    }
    pthread_once(&g_once, pt_pool_init);
    pthread_mutex_lock(&g_call);
    pthread_mutex_lock(&g_mu);
    g_jobs = jobs;
    g_nb = nb;
    g_next = 0;
    g_done_n = 0;
    g_dec = dec;
    g_need = nth - 1;
    if (g_need > g_nworkers) g_need = g_nworkers;
    /* Fair share: each participant (caller + requested workers) runs at most
     * ceil(nb/P) blocks.  Without it a thread that finishes early keeps
     * claiming until the queue is empty, so the caller idles while one worker
     * drains the tail (measured: 3 blocks on one worker vs 1 on the caller at
     * 2 participants), and the wall time is set by the unluckiest thread. */
    {
        int np = 1 + g_need;
        g_share = (nb + (size_t)np - 1) / (size_t)np;
    }
    g_gen++;
    pthread_cond_broadcast(&g_work);
    pthread_mutex_unlock(&g_mu);
    size_t ran = 0;
    if (g_nworkers == 0) {
        pt_drain(0);   /* no helpers at all: the caller runs every block */
    } else {
        /* Exactly one block, then wait.  Draining here lets the caller run the
         * whole input alone while freshly woken workers are still waiting for
         * a CPU, which measured slower than the static split under load. */
        size_t i = __atomic_fetch_add(&g_next, 1, __ATOMIC_RELAXED);
        if (i < g_nb) {
            pt_run_one(&g_jobs[i], g_dec);
            pthread_mutex_lock(&g_mu);
            g_done_n++;
            pthread_cond_signal(&g_done);
            pthread_mutex_unlock(&g_mu);
            ran = 1;
        }
    }
    for (;;) {
        pthread_mutex_lock(&g_mu);
        if (g_done_n >= g_nb && g_active == 0) { pthread_mutex_unlock(&g_mu); break; }
        if (g_next < g_nb && ran < g_share) {
            /* Blocks remain and this thread still owes its share: keep
             * working instead of idling while a worker drains the tail. */
            size_t q = g_share - ran;
            pthread_mutex_unlock(&g_mu);
            ran += pt_drain(q);
            continue;
        }
        if (g_active == 0 && g_next < g_nb) {
            /* No worker is running (fork child, or all helpers stuck): help. */
            pthread_mutex_unlock(&g_mu);
            pt_drain(0);
            continue;
        }
        pthread_cond_wait(&g_done, &g_mu);
        pthread_mutex_unlock(&g_mu);
    }
    pthread_mutex_unlock(&g_call);
}

uint8_t *pturbo_encode(const uint8_t *in, size_t inlen, size_t *outlen, int threads) {
    if (!outlen) return NULL;
    if (!in && inlen) return NULL;
    if (inlen > 0xFFFFFFFFu) return NULL;
    if (threads < 1) threads = 1;
    if (threads > PT_MAXTH) threads = PT_MAXTH;

    size_t nb = 1;
    if (inlen >= 2 * PT_MINBLK) {
        nb = (inlen + PT_MINBLK - 1) / PT_MINBLK;
        if (nb > (size_t)threads) nb = (size_t)threads;
        if (nb > PT_MAXNB) nb = PT_MAXNB;
    }
    size_t bs = (inlen + nb - 1) / nb;
    size_t cap = TURBO_compressBound(bs ? bs : 1);

    size_t hdr = 12 + 8 * nb;
    if (hdr > (size_t)-1 - cap * nb) return NULL;
    uint8_t *out = malloc(hdr + cap * nb);
    if (!out) return NULL;
    memcpy(out, PT_MAGIC, 4);
    put32(out + 4, (uint32_t)nb);
    put32(out + 8, (uint32_t)inlen);

    PtJob jobs[PT_MAXNB];
    uint8_t *base = out + hdr;
    for (size_t i = 0; i < nb; i++) {
        size_t off = i * bs;
        size_t len = inlen - off;
        if (len > bs) len = bs;
        jobs[i].src = in + off;
        jobs[i].len = len;
        jobs[i].dst = base + i * cap;
        jobs[i].cap = cap;
        jobs[i].out = 0;
        jobs[i].rc = 1;
    }
    pt_run(jobs, nb, threads, 0);

    for (size_t i = 0; i < nb; i++) {
        if (jobs[i].rc || !jobs[i].out) { free(out); return NULL; }
    }

    /* Compact downward into the same allocation.  Destination never overlaps
     * the next block's source, and memmove handles the tail overlap. */
    uint8_t *q = base;
    for (size_t i = 0; i < nb; i++) {
        size_t off = i * bs;
        size_t len = inlen - off;
        if (len > bs) len = bs;
        put32(out + 12 + 8 * i, (uint32_t)jobs[i].out);
        put32(out + 16 + 8 * i, (uint32_t)len);
        memmove(q, base + i * cap, jobs[i].out);
        q += jobs[i].out;
    }
    *outlen = (size_t)(q - out);
    return out;
}

uint8_t *pturbo_decode(const uint8_t *in, size_t inlen, size_t *outlen) {
    if (!outlen || !in) return NULL;
    if (inlen < 12 || memcmp(in, PT_MAGIC, 4) != 0) return NULL;
    uint32_t nb = get32(in + 4);
    uint32_t total = get32(in + 8);
    if (nb == 0 || nb > PT_MAXNB) return NULL;
    if (inlen < 12 + 8 * (size_t)nb) return NULL;

    uint32_t clen[PT_MAXNB], rlen[PT_MAXNB];
    size_t sum = 0;
    const uint8_t *p = in + 12 + 8 * (size_t)nb;
    const uint8_t *lim = in + inlen;
    for (uint32_t i = 0; i < nb; i++) {
        clen[i] = get32(in + 12 + 8 * (size_t)i);
        rlen[i] = get32(in + 16 + 8 * (size_t)i);
        if (!clen[i]) return NULL;   /* rlen 0 is the empty input */
        if ((size_t)clen[i] > (size_t)(lim - p)) return NULL;
        if (sum + rlen[i] < sum) return NULL;
        sum += rlen[i];
        p += clen[i];
    }
    if (sum != (size_t)total) return NULL;

    uint8_t *out = malloc(total ? total : 1);
    if (!out) return NULL;

    PtJob jobs[PT_MAXNB];
    p = in + 12 + 8 * (size_t)nb;
    size_t off = 0;
    for (uint32_t i = 0; i < nb; i++) {
        jobs[i].src = p;
        jobs[i].len = clen[i];
        jobs[i].dst = out + off;
        jobs[i].cap = rlen[i];
        jobs[i].out = 0;
        jobs[i].rc = 1;
        p += clen[i];
        off += rlen[i];
    }
    long nc = sysconf(_SC_NPROCESSORS_ONLN);
    if (nc < 1) nc = 1;
    if (nc > PT_MAXTH) nc = PT_MAXTH;
    pt_run(jobs, nb, (int)nc, 1);

    for (uint32_t i = 0; i < nb; i++) {
        if (jobs[i].rc) { free(out); return NULL; }
    }
    *outlen = sum;
    return out;
}
