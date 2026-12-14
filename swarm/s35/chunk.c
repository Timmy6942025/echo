/* s35: chunk container + pipelined file I/O for the byte and lz coders.
 * Core files are never modified: fb_stream.c is a copy of core fb.c with an
 * appended streaming API, fastlz.c/h are unmodified copies. */
#include "chunk.h"
#include "fb_stream.h"
#include "fastlz.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <pthread.h>

static double now_sec(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}
static void put32(uint8_t *p, uint32_t v)
{ p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); p[2]=(uint8_t)(v>>16); p[3]=(uint8_t)(v>>24); }
static uint32_t get32(const uint8_t *p)
{ return (uint32_t)p[0] | ((uint32_t)p[1]<<8) | ((uint32_t)p[2]<<16) | ((uint32_t)p[3]<<24); }
static void put64(uint8_t *p, uint64_t v)
{ for (int i=0;i<8;i++) p[i]=(uint8_t)(v>>(8*i)); }
static uint64_t get64(const uint8_t *p)
{ uint64_t v=0; for (int i=7;i>=0;i--) v=(v<<8)|p[i]; return v; }

static void lz_params(FLZParams *fp)
{
    FLZ_defaults(fp);
    fp->hashBits = 11; fp->candidates = 4; fp->minMatch = 5;
    fp->lazy = 2; fp->reps = 8; fp->insLimit = 4; fp->hashBytes = 8;
    fp->ofExact = 2;                 /* identical to core `lz` profile */
}

/* ---- double-buffered input reader: prefetch chunk i+1 while coding chunk i ---- */
#define PF_EMPTY 0
#define PF_FULL  1
#define PF_USED  2

typedef struct {
    FILE *f;
    size_t cap;
    uint8_t *slot[2];
    size_t len[2];
    int state[2];
    int r, w, stop;
    pthread_mutex_t mu;
    pthread_cond_t cv;
    pthread_t tid;
    int started;
} Prefetch;

static void pf_init(Prefetch *pf, FILE *f, size_t cap)
{
    memset(pf, 0, sizeof *pf);
    pf->f = f; pf->cap = cap;
    pf->slot[0] = malloc(cap); pf->slot[1] = malloc(cap);
    pthread_mutex_init(&pf->mu, NULL);
    pthread_cond_init(&pf->cv, NULL);
}
static void *pf_thread(void *arg)
{
    Prefetch *pf = (Prefetch *)arg;
    for (;;) {
        pthread_mutex_lock(&pf->mu);
        while (pf->state[pf->w] != PF_EMPTY && !pf->stop)
            pthread_cond_wait(&pf->cv, &pf->mu);
        if (pf->stop) { pthread_mutex_unlock(&pf->mu); break; }
        int w = pf->w;
        pthread_mutex_unlock(&pf->mu);

        size_t n = fread(pf->slot[w], 1, pf->cap, pf->f);

        pthread_mutex_lock(&pf->mu);
        pf->len[w] = n;
        pf->state[w] = PF_FULL;
        if (n < pf->cap) pf->stop = 1;
        pf->w ^= 1;
        pthread_cond_broadcast(&pf->cv);
        pthread_mutex_unlock(&pf->mu);
    }
    return NULL;
}
static void pf_start(Prefetch *pf)
{
    pf->started = 1;
    pthread_create(&pf->tid, NULL, pf_thread, pf);
}
static int pf_get(Prefetch *pf, uint8_t **buf, size_t *n)
{
    pthread_mutex_lock(&pf->mu);
    while (pf->state[pf->r] != PF_FULL && !pf->stop)
        pthread_cond_wait(&pf->cv, &pf->mu);
    if (pf->state[pf->r] != PF_FULL) { pthread_mutex_unlock(&pf->mu); return -1; }
    int r = pf->r;
    pf->state[r] = PF_USED;
    *buf = pf->slot[r]; *n = pf->len[r];
    pthread_mutex_unlock(&pf->mu);
    return 0;
}
static void pf_release(Prefetch *pf)
{
    pthread_mutex_lock(&pf->mu);
    pf->state[pf->r] = PF_EMPTY;
    pf->r ^= 1;
    pthread_cond_broadcast(&pf->cv);
    pthread_mutex_unlock(&pf->mu);
}
static void pf_stop(Prefetch *pf)
{
    if (pf->started) {
        pthread_mutex_lock(&pf->mu);
        pf->stop = 1;
        pthread_cond_broadcast(&pf->cv);
        pthread_mutex_unlock(&pf->mu);
        pthread_join(pf->tid, NULL);
    }
    free(pf->slot[0]); free(pf->slot[1]);
    pthread_mutex_destroy(&pf->mu);
    pthread_cond_destroy(&pf->cv);
}

const char *chunk_mode_name(int mode)
{
    return mode == CHUNK_MODE_BYTE ? "byte-persistent" :
           mode == CHUNK_MODE_LZ ? "lz-independent" : "unknown";
}

int chunk_encode_file(const char *inpath, const char *outpath,
                      int mode, size_t chunk_size, int pipelined,
                      ChunkStats *st)
{
    memset(st, 0, sizeof *st);
    FILE *fin = fopen(inpath, "rb");
    FILE *fout = fopen(outpath, "wb");
    if (!fin || !fout) { perror("fopen"); return -1; }
    if (fseek(fin, 0, SEEK_END) != 0) return -1;
    long total_l = ftell(fin);
    if (total_l < 0) return -1;
    size_t total = (size_t)total_l;
    rewind(fin);
    size_t nchunks = total / chunk_size + (total % chunk_size != 0);
    uint64_t orig = total;

    uint8_t hdr[CHUNK_HDR];
    memset(hdr, 0, sizeof hdr);
    memcpy(hdr, CHUNK_MAGIC, 8);
    put64(hdr + 8, orig);
    put32(hdr + 16, (uint32_t)chunk_size);
    put32(hdr + 20, (uint32_t)nchunks);
    hdr[24] = (uint8_t)mode;
    hdr[25] = (mode == CHUNK_MODE_BYTE) ? fb_config_id() : 0;
    hdr[26] = (uint8_t)(pipelined ? 1 : 0);
    if (fwrite(hdr, 1, sizeof hdr, fout) != sizeof hdr) return -1;

    Prefetch pf;
    if (pipelined) { pf_init(&pf, fin, chunk_size); pf_start(&pf); }

    double t0 = now_sec();
    size_t max_out = 0;
    if (mode == CHUNK_MODE_BYTE) {
        FBEncStream es;
        fb_enc_init(&es);
        uint8_t *outbuf = malloc(chunk_size * 2 + 256);
        uint8_t *plain = malloc(chunk_size + 64);
        for (size_t i = 0; i < nchunks; i++) {
            const uint8_t *src; size_t n;
            if (pipelined) {
                if (pf_get(&pf, (uint8_t **)&src, &n)) { st->rc = -2; break; }
            } else {
                n = fread(plain, 1, chunk_size, fin);
                src = plain;
            }
            size_t dl = 0;
            if (fb_enc_chunk(&es, src, n, outbuf, &dl)) { st->rc = -3; break; }
            if (fwrite(outbuf, 1, dl, fout) != dl) { st->rc = -4; break; }
            if (dl > max_out) max_out = dl;
            if (pipelined) pf_release(&pf);
        }
        size_t dl = 0;
        fb_enc_finish(&es, outbuf, &dl);
        if (fwrite(outbuf, 1, dl, fout) != dl) st->rc = -5;
        if (dl > max_out) max_out = dl;
        free(outbuf); free(plain);
    } else if (mode == CHUNK_MODE_LZ) {
        FLZParams fp; lz_params(&fp);
        size_t cap = FLZ_compressBound(chunk_size) + 64;
        uint8_t *cbuf = malloc(cap);
        uint8_t *plain = malloc(chunk_size + 64);
        uint8_t lenbuf[4];
        for (size_t i = 0; i < nchunks; i++) {
            size_t n;
            const uint8_t *src;
            if (pipelined) {
                if (pf_get(&pf, (uint8_t **)&src, &n)) { st->rc = -2; break; }
            } else {
                n = fread(plain, 1, chunk_size, fin);
                src = plain;
            }
            size_t dl = FLZ_compress(src, n, cbuf, cap, &fp);
            if (!dl) { st->rc = -6; break; }
            put32(lenbuf, (uint32_t)dl);
            if (fwrite(lenbuf, 1, 4, fout) != 4) { st->rc = -7; break; }
            if (fwrite(cbuf, 1, dl, fout) != dl) { st->rc = -8; break; }
            if (dl > max_out) max_out = dl;
            if (pipelined) pf_release(&pf);
        }
        free(cbuf); free(plain);
    } else {
        st->rc = -1;
    }
    st->enc_secs = now_sec() - t0;
    if (pipelined) pf_stop(&pf);
    long end = ftell(fout);
    st->comp_size = end > 0 ? (size_t)end : 0;
    st->nchunks = nchunks;
    st->max_chunk_out = max_out;
    if (fclose(fin) || fclose(fout)) st->rc = -9;
    return st->rc;
}

int chunk_header(const char *path, uint64_t *orig, size_t *chunk,
                 size_t *nchunks, int *mode, uint8_t *cfg)
{
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    uint8_t h[CHUNK_HDR];
    if (fread(h, 1, sizeof h, f) != sizeof h ||
        memcmp(h, CHUNK_MAGIC, 8) != 0) { fclose(f); return -1; }
    if (orig) *orig = get64(h + 8);
    if (chunk) *chunk = get32(h + 16);
    if (nchunks) *nchunks = get32(h + 20);
    if (mode) *mode = h[24];
    if (cfg) *cfg = h[25];
    fclose(f);
    return 0;
}

int chunk_decode_file(const char *inpath, const char *outpath, ChunkStats *st)
{
    memset(st, 0, sizeof *st);
    uint64_t orig = 0;
    size_t chunk_size = 0, nchunks = 0;
    int mode = 0;
    uint8_t cfg = 0;
    if (chunk_header(inpath, &orig, &chunk_size, &nchunks, &mode, &cfg)) return -1;
    FILE *fin = fopen(inpath, "rb");
    FILE *fout = fopen(outpath, "wb");
    if (!fin || !fout) { perror("fopen"); return -1; }
    if (fseek(fin, CHUNK_HDR, SEEK_SET) != 0) return -1;

    double t0 = now_sec();
    uint8_t *plain = malloc(chunk_size + 64);
    if (mode == CHUNK_MODE_BYTE) {
        if (cfg != fb_config_id()) { st->rc = -10; goto done; }
        FBDecStream ds;
        fb_dec_init(&ds, fin);
        size_t off = 0;
        for (size_t i = 0; i < nchunks && off < orig; i++) {
            size_t n = orig - off;
            if (n > chunk_size) n = chunk_size;
            fb_dec_chunk(&ds, plain, n);
            if (fwrite(plain, 1, n, fout) != n) { st->rc = -11; break; }
            off += n;
        }
    } else if (mode == CHUNK_MODE_LZ) {
        size_t cap = FLZ_compressBound(chunk_size) + 64;
        uint8_t *cbuf = malloc(cap);
        size_t off = 0;
        for (size_t i = 0; i < nchunks && off < orig; i++) {
            uint8_t lb[4];
            if (fread(lb, 1, 4, fin) != 4) { st->rc = -12; break; }
            uint32_t clen = get32(lb);
            if (!clen || clen > cap) { st->rc = -13; break; }
            if (fread(cbuf, 1, clen, fin) != clen) { st->rc = -14; break; }
            size_t n = orig - off;
            if (n > chunk_size) n = chunk_size;
            if (FLZ_decompress(cbuf, clen, plain, n) != n) { st->rc = -15; break; }
            if (fwrite(plain, 1, n, fout) != n) { st->rc = -16; break; }
            off += n;
        }
        free(cbuf);
    } else {
        st->rc = -17;
    }
done:
    st->dec_secs = now_sec() - t0;
    free(plain);
    fclose(fin); fclose(fout);
    return st->rc;
}
