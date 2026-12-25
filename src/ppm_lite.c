/* ppm.c - byte-level PPM codec for echo (new codec family).
 *
 * Order-N PPM over 256-ary symbols with escape/update exclusion, coded
 * through echo's carryless range coder (echo.h / echo.c) extended with
 * symbol intervals.  The model is fully deterministic from the decoded
 * byte stream: zero model bytes on the wire.
 *
 * Context storage: direct tables for orders 0 and 1, a bounded 2-way
 * hash table for orders >= 2, and a symbol pool with size-class free
 * lists.  Memory use is capped regardless of input size.
 */
#include "ppm_lite.h"
#include "echo.h"

#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Range coder: symbol-interval extension of echo's binary coder.       */
/* ------------------------------------------------------------------ */

/* Inline bit reader: identical semantics to echo_br_bit (hot on decode). */
static inline int br_bit(EchoBitReader *br) {
    if (br->nbits == 0) {
        uint8_t b = (br->pos < br->len) ? br->data[br->pos++] : 0;
        br->bitbuf = b;
        br->nbits = 8;
    }
    br->nbits--;
    return (br->bitbuf >> br->nbits) & 1;
}

/* Bulk bit reader for the PPM decode path: same MSB-first bit sequence as
 * echo_br_bit (zero-padded past the end), but refills 32 bits at a time
 * from a 64-bit buffer, so a refill is one load+bswap every 32 bits
 * instead of a byte load every 8. */
typedef struct {
    const uint8_t *data;
    size_t len, pos;
    uint64_t buf;
    int nbits;
} PpmBits;

static inline __attribute__((always_inline)) void pbits_refill(PpmBits *b) {
    if (b->pos + 4 <= b->len) {
        uint32_t w;
        memcpy(&w, b->data + b->pos, 4);
        b->pos += 4;
        b->buf = (b->buf << 32) | __builtin_bswap32(w);
        b->nbits += 32;
    } else {
        while (b->nbits <= 56) {
            uint32_t byte = 0;
            if (b->pos < b->len) byte = b->data[b->pos++];
            b->buf = (b->buf << 8) | byte;
            b->nbits += 8;
        }
    }
}

static inline __attribute__((always_inline)) uint32_t pbits_bit(PpmBits *b) {
    if (b->nbits == 0) pbits_refill(b);
    b->nbits--;
    return (uint32_t)(b->buf >> b->nbits) & 1;
}

#define RC_HALF      0x80000000u
#define RC_QUARTER   0x40000000u
#define RC_3QUARTER  0xC0000000u

static inline void bw_bit(EchoBitWriter *bw, int bit) {
    bw->bitbuf = (bw->bitbuf << 1) | (bit & 1);
    if (++bw->nbits == 8) {
        if (bw->len == bw->cap) {
            size_t nc = bw->cap ? bw->cap * 2 : 4096;
            uint8_t *nd = realloc(bw->data, nc);
            if (!nd) abort();
            bw->data = nd;
            bw->cap = nc;
        }
        bw->data[bw->len++] = (uint8_t)bw->bitbuf;
        bw->bitbuf = 0;
        bw->nbits = 0;
    }
}

static void enc_emit(EchoEncoder *e, int bit) {
    bw_bit(&e->bw, bit);
    while (e->pending > 0) {
        bw_bit(&e->bw, !bit);
        e->pending--;
    }
}

static void ppm_enc_range(EchoEncoder *e, uint32_t cum, uint32_t freq,
                          uint32_t tot) {
    uint64_t range = (uint64_t)(e->high - e->low) + 1;
    uint32_t lo = (uint32_t)(e->low + (range * cum) / tot);
    uint32_t hi = (uint32_t)(e->low + (range * (cum + freq)) / tot);
    e->low = lo;
    e->high = hi - 1;
    for (;;) {
        if (e->high < RC_HALF) {
            enc_emit(e, 0);
        } else if (e->low >= RC_HALF) {
            enc_emit(e, 1);
            e->low -= RC_HALF;
            e->high -= RC_HALF;
        } else if (e->low >= RC_QUARTER && e->high < RC_3QUARTER) {
            e->pending++;
            e->low -= RC_QUARTER;
            e->high -= RC_QUARTER;
        } else {
            break;
        }
        e->low <<= 1;
        e->high = (e->high << 1) | 1;
    }
}

static uint32_t ppm_dec_target(EchoDecoder *d, uint32_t tot) {
    uint64_t range = (uint64_t)(d->high - d->low) + 1;
    return (uint32_t)((((uint64_t)(d->code - d->low) + 1) * tot - 1) / range);
}

static inline void ppm_dec_renorm(EchoDecoder *d) {
    for (;;) {
        if (d->high < RC_HALF) {
            /* no-op */
        } else if (d->low >= RC_HALF) {
            d->code -= RC_HALF;
            d->low -= RC_HALF;
            d->high -= RC_HALF;
        } else if (d->low >= RC_QUARTER && d->high < RC_3QUARTER) {
            d->code -= RC_QUARTER;
            d->low -= RC_QUARTER;
            d->high -= RC_QUARTER;
        } else {
            break;
        }
        d->low <<= 1;
        d->high = (d->high << 1) | 1;
        d->code = (d->code << 1) | br_bit(&d->br);
    }
}

static inline __attribute__((always_inline)) void ppm_dec_range(
        EchoDecoder *d, uint32_t cum, uint32_t freq, uint32_t tot) {
    uint64_t range = (uint64_t)(d->high - d->low) + 1;
    uint32_t lo = (uint32_t)(d->low + (range * cum) / tot);
    uint32_t hi = (uint32_t)(d->low + (range * (cum + freq)) / tot);
    d->low = lo;
    d->high = hi - 1;
    ppm_dec_renorm(d);
}

/* Bulk-reader variants used by the PPM decoder: identical arithmetic,
 * same bit sequence, cheaper bit extraction. */
static inline __attribute__((always_inline)) void ppm_dec_renorm_f(
        EchoDecoder *d, PpmBits *pb) {
    /* Same branch order as ppm_dec_renorm: it also terminates when a
     * malformed stream drives the coder into low > high (tot == 0). */
    for (;;) {
        if (d->high < RC_HALF) {
            /* E1: high half open, nothing to subtract */
        } else if (d->low >= RC_HALF) {
            d->code -= RC_HALF;          /* E2 */
            d->low -= RC_HALF;
            d->high -= RC_HALF;
        } else if (d->low >= RC_QUARTER && d->high < RC_3QUARTER) {
            d->code -= RC_QUARTER;       /* E3 */
            d->low -= RC_QUARTER;
            d->high -= RC_QUARTER;
        } else {
            break;
        }
        d->low <<= 1;
        d->high = (d->high << 1) | 1;
        d->code = (d->code << 1) | pbits_bit(pb);
    }
}

static inline __attribute__((always_inline)) void ppm_dec_range_f(
        EchoDecoder *d, PpmBits *pb, uint32_t cum, uint32_t freq, uint32_t tot) {
    uint64_t range = (uint64_t)(d->high - d->low) + 1;
    uint32_t lo = (uint32_t)(d->low + (range * cum) / tot);
    uint32_t hi = (uint32_t)(d->low + (range * (cum + freq)) / tot);
    d->low = lo;
    d->high = hi - 1;
    ppm_dec_renorm_f(d, pb);
}

static inline __attribute__((always_inline)) int ppm_dec_bit_f(
        EchoDecoder *d, PpmBits *pb, uint16_t p1_int) {
    uint64_t range = (uint64_t)(d->high - d->low) + 1;
    uint32_t split = (uint32_t)(d->low + ((range * (65536u - p1_int)) >> 16));
    int bit;
    if (d->code < split) { d->high = split - 1; bit = 0; }
    else { d->low = split; bit = 1; }
    ppm_dec_renorm_f(d, pb);
    return bit;
}

/* Escape interval [cum, tot): the upper bound is the current high, so only
 * the lower bound has to be computed. */
static inline __attribute__((always_inline)) void ppm_dec_escape(
        EchoDecoder *d, uint32_t cum, uint32_t tot) {
    uint64_t range = (uint64_t)(d->high - d->low) + 1;
    d->low = (uint32_t)(d->low + (range * cum) / tot);
    ppm_dec_renorm(d);
}

/* ------------------------------------------------------------------ */
/* Model                                                                */
/* ------------------------------------------------------------------ */

#define PPM_MAXORDER   10
#define PPM_MAXTOT     8192
#define PPM_MAXCLS     6          /* pool block sizes 4 << cls, max 256 */
#define PPM_NONE       0xFFFFFFFFu

/* Compact bucket map tuning: pairs per block, and the largest input for
 * which the map is used.  The map stores only touched buckets, so its
 * footprint follows the live pair count, while the dense table spreads its
 * 2^20 entries over the whole 16 MB range and dirties nearly every page.
 * Measured on prose: at 400 KiB the map saves 4-11 MB, at 1 MiB under 1 MB,
 * so the dense table is kept from 512 KiB up. */
#define PPM_PAIR_BLK   512u
#ifndef PPM_COMPACT_MAX
#define PPM_COMPACT_MAX (512u << 10)
#endif
/* Inputs up to this size initialise the APM rows lazily: the tables are
 * mostly untouched at tiny sizes, and the lazy path is byte-identical.
 * Larger inputs keep the eager fill and the check-free hot path. */
#ifndef PPM_LAZY_APM_MAX
#define PPM_LAZY_APM_MAX (64u << 10)
#endif

/* Order >= 2 context, 16 bytes: two symbol/count pairs inline; when
 * nsym > 2 the pairs live in the pool and p0 holds the block offset.
 * meta = total:16 | nsym:9 | cls:7.  nsym needs 9 bits: a context can
 * hold all 256 symbols, and with an 8-bit field the 256th wrapped into
 * the class field, desyncing the encoder (which sums the counts) from
 * the decoder (which trusted meta). */
typedef struct {
    uint32_t tag;      /* context fingerprint, 0 = empty */
    uint32_t meta;
    uint32_t p0;
    uint32_t p1;
} PpmCtx;

#define META(total, nsym, cls) \
    ((uint32_t)(total) | ((uint32_t)(nsym) << 16) | ((uint32_t)(cls) << 25))
#define CTX_TOTAL(c)  ((c)->meta & 0xFFFFu)
#define CTX_NSYM(c)   (((c)->meta >> 16) & 0x1FFu)
#define CTX_CLS(c)    ((c)->meta >> 25)
#define CTX_SET(c, t, n, cl) ((c)->meta = META(t, n, cl))

struct Ppm {
    PpmCtx  *tab;
    uint32_t nbuckets;      /* 2 ways per bucket */

    /* Compact bucket map (small inputs): the logical 2-way buckets are
     * stored sparsely, so only touched buckets cost memory.  Bucket
     * identity, tags, eviction and tie-breaks are exactly the dense
     * table's; only the physical address of a bucket changes, which the
     * model never observes (semantically identical, like the entry-table
     * sparse maps in echo.c). */
    int compact;            /* 1 = bucket map active for this encode */
    int reuse;              /* pairs may hold a previous encode's data */
    PpmCtx **blk;           /* pair blocks, PPM_PAIR_BLK pairs each */
    uint32_t nblk_max, npairs;
    uint64_t *idx;          /* open-addressed: key<<32 | pair slot, 0 = empty */
    uint32_t idx_cap;

    uint32_t *pool;
    uint32_t pool_cap, pool_used;
    uint32_t free_head[PPM_MAXCLS + 1];

    uint16_t o0_cnt[256];
    uint8_t  o0_list[256];
    uint16_t o0_nsym;
    uint32_t o0_total;

    uint16_t o1_cnt[256][256];
    uint8_t  o1_list[256][256];
    uint16_t o1_nsym[256];
    uint32_t o1_total[256];

    uint64_t H[PPM_MAXORDER + 1];
    uint64_t nslot[PPM_MAXORDER + 1];   /* bucket index | tag << 32 */
    uint8_t  prev1;
    uint32_t pos;
    int order;
    int esc_mode;           /* 0 = PPM-C (distinct), 1 = PPM-D (singletons) */

    /* match model */
    int use_match;
    uint8_t *hist;
    size_t hist_cap;
    uint32_t *mt;
    uint32_t mt_mask;
    uint32_t match_len, match_pos;
    int match_valid;
    uint16_t match_p[32];

    /* SSE/APM stage on the binary escape decision.  Row = (prev byte,
     * quantized base escape probability); each row has 33 interpolation
     * knots over the 16-bit probability range. */
    uint16_t *apm;          /* dense table (large inputs) */
    uint32_t apm_rows;
    uint16_t *apm2;         /* second SSE stage: (order, nsym bucket) */
    uint32_t apm2_rows;
    uint32_t apm2_ctx, apm2_base;
    int sse2;               /* PPM v2 second SSE stage */
    uint8_t *apm2_init;     /* lazy row-initialised bitmap for apm2 */
    int lazy_apm;
    /* Sparse APM row store (small inputs): packed rows + uint16 hash
     * index, so only touched rows cost memory (no page rounding). */
    uint16_t *apm_srows;
    uint32_t *apm_skeys;
    uint16_t *apm_smap;
    uint32_t apm_snused, apm_secap, apm_smcap;

    /* 1 while tab (and mt) still hold the calloc'd zeros: the reset
     * memset would only fault in pages that the encode may never touch,
     * so it is skipped until the first encode dirties the table. */
    int tab_clean, mt_clean;

    uint8_t excl_tag[256];
    uint32_t excl_gen;

    /* Model knobs (PPM v2, profile 32).  The defaults reproduce the
     * shipped profile-29 model exactly: maxtot 8192, no update
     * exclusion.  updex 1 = only contexts at or above the coding order
     * learn the byte.  Measured on 8 MB enwik8: -1.38%, and faster,
     * because the skipped updates are work not done. */
    uint32_t maxtot;
    int updex;
};

/* Exclusion set: generation-stamped byte tags.  A symbol is excluded
 * when tag[s] equals the current generation, so the set is cleared once
 * per byte by bumping the generation (full wipe every 255 bytes). */
typedef struct {
    uint8_t *tag;
    uint32_t gen;
    uint32_t n;
} PpmExcl;

static inline void excl_begin(Ppm *p, PpmExcl *e) {
    e->tag = p->excl_tag;
    e->n = 0;
    p->excl_gen++;
    if ((p->excl_gen & 0xFF) == 0) {
        memset(p->excl_tag, 0, sizeof(p->excl_tag));
        p->excl_gen = 1;
    }
    e->gen = p->excl_gen;
}
static inline void excl_set(PpmExcl *e, uint32_t s) {
    e->tag[s] = (uint8_t)e->gen;
    e->n++;
}
static inline int excl_test(const PpmExcl *e, uint32_t s) {
    return e->tag[s] == (uint8_t)e->gen;
}
static inline int excl_count(const PpmExcl *e) {
    int n = 0;
    for (int s = 0; s < 256; s++) n += (e->tag[s] == (uint8_t)e->gen);
    return n;
}

static uint32_t pool_alloc(Ppm *p, int cls) {
    if (p->free_head[cls] != PPM_NONE) {
        uint32_t b = p->free_head[cls];
        p->free_head[cls] = p->pool[b];
        return b;
    }
    uint32_t need = 4u << cls;
    if (p->pool_used + need > p->pool_cap) return PPM_NONE;
    uint32_t b = p->pool_used;
    p->pool_used += need;
    return b;
}

static void pool_free(Ppm *p, int cls, uint32_t b) {
    p->pool[b] = p->free_head[cls];
    p->free_head[cls] = b;
}

static inline uint32_t ctx_pair(const Ppm *p, const PpmCtx *c, uint32_t i) {
    if (CTX_NSYM(c) <= 2) return i ? c->p1 : c->p0;
    return p->pool[c->p0 + i];
}

static inline void ctx_slot(const Ppm *p, int k, uint32_t *i0, uint32_t *tag) {
    uint64_t h = p->H[k] * 0x9E3779B97F4A7C15ull;
    *i0 = ((uint32_t)(h >> 32) & (p->nbuckets - 1)) << 1;
    uint32_t t = (uint32_t)(h >> 32) ^ ((uint32_t)k * 0x85EBCA6Bu);
    *tag = t ? t : 1;
}

static inline PpmCtx *pair_at(const Ppm *p, uint32_t slot) {
    return p->blk[slot / PPM_PAIR_BLK] +
           ((size_t)(slot % PPM_PAIR_BLK) << 1);
}

static void map_grow(Ppm *p) {
    uint32_t ncap = p->idx_cap ? p->idx_cap << 1 : 1024u;
    uint64_t *nidx = calloc(ncap, sizeof(uint64_t));
    if (!nidx) abort();
    uint32_t m = ncap - 1;
    /* Rehash every live entry from the old table. */
    if (p->idx)
        for (uint32_t i = 0; i < p->idx_cap; i++) {
            uint64_t v = p->idx[i];
            if (!v) continue;
            uint32_t s = (((uint32_t)(v >> 32) - 1) * 2654435761u) & m;
            while (nidx[s]) s = (s + 1) & m;
            nidx[s] = v;
        }
    free(p->idx);
    p->idx = nidx;
    p->idx_cap = ncap;
}

/* Return the 2-way bucket `bucket`, allocating it on first touch when
 * `create`.  NULL only when !create and the bucket was never touched. */
static inline __attribute__((always_inline)) PpmCtx *map_pair(Ppm *p, uint32_t bucket, int create) {
    if (p->idx_cap == 0) {
        if (!create) return NULL;
        map_grow(p);
    }
    uint32_t m = p->idx_cap - 1;
    uint32_t s = (bucket * 2654435761u) & m;
    for (;;) {
        uint64_t v = p->idx[s];
        if (v == 0) {
            if (!create) return NULL;
            /* Small inputs tolerate a 3/4 load factor: the index is
             * 8 bytes/slot, so this keeps the compact map smaller.  The
             * map layout never changes the model, only the probe order. */
            uint32_t mul = p->lazy_apm ? 4 : 2;
            uint32_t lim = p->lazy_apm ? 3 : 1;
            if ((p->npairs + 1) * mul > p->idx_cap * lim) {
                map_grow(p);
                m = p->idx_cap - 1;
                s = (bucket * 2654435761u) & m;
                continue;
            }
            uint32_t slot = p->npairs++;
            if ((slot % PPM_PAIR_BLK) == 0) {
                p->blk[slot / PPM_PAIR_BLK] =
                    calloc((size_t)PPM_PAIR_BLK * 2, sizeof(PpmCtx));
                if (!p->blk[slot / PPM_PAIR_BLK]) abort();
            }
            PpmCtx *pr = pair_at(p, slot);
            if (p->reuse) memset(pr, 0, 2 * sizeof(PpmCtx));
            p->idx[s] = ((uint64_t)(bucket + 1) << 32) | slot;
            return pr;
        }
        if ((uint32_t)(v >> 32) == bucket + 1) return pair_at(p, (uint32_t)v);
        s = (s + 1) & m;
    }
}

static inline __attribute__((always_inline)) PpmCtx *ctx_at_impl(
        Ppm *p, uint32_t i0, uint32_t tag, int create, int compact) {
    PpmCtx *a, *b;
    if (compact) {
        PpmCtx *pr = map_pair(p, i0 >> 1, create);
        if (!pr) return NULL;
        a = pr; b = pr + 1;
    } else {
        a = &p->tab[i0];
        b = &p->tab[i0 + 1];
    }
    if (a->tag == tag) return a;
    if (b->tag == tag) return b;
    if (!create) return NULL;
    PpmCtx *v = (CTX_TOTAL(a) <= CTX_TOTAL(b)) ? a : b;
    uint32_t vn = CTX_NSYM(v);
    if (v->tag != 0 && vn > 2) pool_free(p, (int)CTX_CLS(v), v->p0);
    v->tag = tag;
    v->p0 = 0;
    v->p1 = 0;
    CTX_SET(v, 0, 0, 0);
    return v;
}

static PpmCtx *ctx_at(Ppm *p, uint32_t i0, uint32_t tag, int create) {
    return ctx_at_impl(p, i0, tag, create, p->compact);
}

/* ------------------------------------------------------------------ */
/* SSE/APM: secondary estimation of the binary escape decision.         */
/*                                                                      */
/* The PPM escape probability esc/(tot+esc) is refined by a 33-knot     */
/* adaptive probability map (APM) indexed by the previous byte and a    */
/* quantized bucket of the base probability.  Interpolation is exact    */
/* integer arithmetic; encoder and decoder run the same lookup and the  */
/* same update for the same bit, so the model stays bit-exactly         */
/* mirrored.  With an identity map and no adaptation the split is        */
/* arithmetically equivalent to coding the escape inside the symbol     */
/* interval, so any measured gain is the SSE itself.                     */
/* ------------------------------------------------------------------ */

#ifndef PPM_APM_KNOTS
#define PPM_APM_KNOTS   33
#endif
#ifndef PPM_APM_BUCKETS
#define PPM_APM_BUCKETS 16
#endif
#ifndef PPM_APM_RATE
#define PPM_APM_RATE    5      /* knot adaptation shift */
#endif
#ifndef PPM_APM_BLEND
#define PPM_APM_BLEND   4      /* out of 4: p = (base + 3*apm) / 4 */
#endif
#ifndef PPM_APM_ORDER
#define PPM_APM_ORDER   1      /* include the PPM order in the APM context */
#endif

/* 16 buckets, finer where escape probabilities live (low p). */
static inline uint32_t apm_bucket(uint32_t p16) {
    if (p16 < 4096) return p16 >> 9;          /* 8 buckets over [0, 1/16) */
    return 8 + ((p16 - 4096) >> 13);          /* 8 buckets over [1/16, 1] */
}

static inline void ppm_apm_row_fill(uint16_t *row) {
    for (int i = 0; i < PPM_APM_KNOTS; i++)
        row[i] = (uint16_t)((uint32_t)i * 65535u / (PPM_APM_KNOTS - 1));
}
static void ppm_apm_sparse_grow_rows(Ppm *p) {
    uint32_t ncap = p->apm_secap ? p->apm_secap << 1 : 256;
    uint16_t *nr = realloc(p->apm_srows, (size_t)ncap * PPM_APM_KNOTS * sizeof(uint16_t));
    uint32_t *nk = realloc(p->apm_skeys, (size_t)ncap * sizeof(uint32_t));
    if (!nr || !nk) abort();
    p->apm_srows = nr; p->apm_skeys = nk; p->apm_secap = ncap;
}
static void ppm_apm_sparse_grow_map(Ppm *p) {
    uint32_t nmcap = p->apm_smcap ? p->apm_smcap << 1 : 512;
    uint16_t *nm = calloc(nmcap, sizeof(uint16_t));
    if (!nm) abort();
    uint32_t mask = nmcap - 1;
    for (uint32_t i = 0; i < p->apm_snused; i++) {
        uint32_t row = p->apm_skeys[i];
        uint32_t s = (row * 2654435761u) & mask;
        while (nm[s]) s = (s + 1) & mask;
        nm[s] = (uint16_t)(i + 1);
    }
    free(p->apm_smap);
    p->apm_smap = nm; p->apm_smcap = nmcap;
}
static inline uint16_t *ppm_apm_sparse_row(Ppm *p, uint32_t row) {
    if (p->apm_smcap == 0) ppm_apm_sparse_grow_map(p);
    if ((p->apm_snused + 1) * 4 > p->apm_smcap * 3) ppm_apm_sparse_grow_map(p);
    uint32_t mask = p->apm_smcap - 1;
    uint32_t s = (row * 2654435761u) & mask;
    for (;;) {
        uint16_t v = p->apm_smap[s];
        if (v == 0) {
            if (p->apm_snused == p->apm_secap) ppm_apm_sparse_grow_rows(p);
            uint32_t ei = p->apm_snused++;
            uint16_t *r = p->apm_srows + (size_t)ei * PPM_APM_KNOTS;
            ppm_apm_row_fill(r);
            p->apm_skeys[ei] = row;
            p->apm_smap[s] = (uint16_t)(ei + 1);
            return r;
        }
        if (p->apm_skeys[v - 1] == row)
            return p->apm_srows + (size_t)(v - 1) * PPM_APM_KNOTS;
        s = (s + 1) & mask;
    }
}
static inline void ppm_apm2_ensure(Ppm *p, uint32_t row) {
    uint8_t bit = (uint8_t)(1u << (row & 7));
    if (p->apm2_init[row >> 3] & bit) return;
    ppm_apm_row_fill(p->apm2 + (size_t)row * PPM_APM_KNOTS);
    p->apm2_init[row >> 3] |= bit;
}
static inline uint32_t apm_pp(Ppm *p, uint32_t ctx, uint32_t pr) {
    const uint16_t *t;
    if (p->lazy_apm) t = ppm_apm_sparse_row(p, ctx) + (pr >> 11);
    else t = p->apm + (size_t)ctx * PPM_APM_KNOTS + (pr >> 11);
    uint32_t w = pr & 2047;
    return ((uint32_t)t[0] * (2048 - w) + (uint32_t)t[1] * w) >> 11;
}

static inline void apm_update(Ppm *p, uint32_t ctx, uint32_t pr, int bit) {
    uint16_t *t;
    if (p->lazy_apm) t = ppm_apm_sparse_row(p, ctx) + (pr >> 11);
    else t = p->apm + (size_t)ctx * PPM_APM_KNOTS + (pr >> 11);
    uint32_t w = pr & 2047;
    int target = bit ? 65535 : 0;
    t[0] = (uint16_t)(t[0] +
        (((target - (int)t[0]) * (int)(2048 - w)) >> (11 + PPM_APM_RATE)));
    t[1] = (uint16_t)(t[1] +
        (((target - (int)t[1]) * (int)w) >> (11 + PPM_APM_RATE)));
    if (p->sse2) {
        if (p->lazy_apm) ppm_apm2_ensure(p, p->apm2_ctx / PPM_APM_KNOTS);
        uint16_t *u = p->apm2 + p->apm2_ctx;
        uint32_t w2 = p->apm2_base & 2047;
        u[0] = (uint16_t)(u[0] +
            (((target - (int)u[0]) * (int)(2048 - w2)) >> (11 + PPM_APM_RATE)));
        u[1] = (uint16_t)(u[1] +
            (((target - (int)u[1]) * (int)w2) >> (11 + PPM_APM_RATE)));
    }
}

/* Refine the escape probability of one context decision.  Returns the
 * 16-bit probability that the next bit is an escape; ctx and base carry
 * what apm_update needs afterwards. */
static inline uint32_t apm_esc_prob(Ppm *p, int k, uint32_t tot, uint32_t esc,
                                    uint32_t nsym, uint32_t *ctx, uint32_t *base) {
    uint32_t te = tot + esc;
    uint32_t pe = te ? (esc << 16) / te : 0;
    if (pe > 65535) pe = 65535;
#if PPM_APM_ORDER
    uint32_t row = ((uint32_t)k * 256 + p->prev1);
#else
    uint32_t row = p->prev1;
#endif
    uint32_t c = row * PPM_APM_BUCKETS + apm_bucket(pe);
    uint32_t q = apm_pp(p, c, pe);
    uint32_t pf = (pe * (4 - PPM_APM_BLEND) + q * PPM_APM_BLEND) >> 2;
    if (p->sse2) {
        /* Second stage keyed on the context's symbol count, which the
         * first stage cannot see; measured -0.2..-2.4% on every file. */
        uint32_t nb = nsym < 16 ? nsym : (nsym < 32 ? 16 + ((nsym - 16) >> 2)
                                   : (nsym < 128 ? 24 + ((nsym - 32) >> 4) : 31));
        uint32_t row2 = (uint32_t)k * 16u + nb;
        if (p->lazy_apm) ppm_apm2_ensure(p, row2);
        uint32_t c2 = row2 * PPM_APM_KNOTS;
        uint32_t i2 = pf >> 11, w2 = pf & 2047;
        uint32_t q2 = ((uint32_t)p->apm2[c2 + i2] * (2048 - w2) +
                       (uint32_t)p->apm2[c2 + i2 + 1] * w2) >> 11;
        p->apm2_ctx = c2 + i2;
        p->apm2_base = pf;
        pf = (pf + q2) >> 1;
    }
    if (pf < 64) pf = 64;
    if (pf > 65472) pf = 65472;
    *ctx = c;
    *base = pe;
    return pf;
}

static void apm_alloc(Ppm *p) {
    p->apm_rows = (PPM_APM_ORDER ? (uint32_t)(PPM_MAXORDER + 1) : 1u) * 256u * PPM_APM_BUCKETS;
    p->apm = NULL;
    p->apm2_rows = (uint32_t)(PPM_MAXORDER + 1) * 32u;   /* 32 nsym buckets */
    p->apm2 = calloc((size_t)p->apm2_rows * PPM_APM_KNOTS, sizeof(uint16_t));
    if (!p->apm2) abort();
    p->apm2_init = calloc((size_t)(p->apm2_rows + 7) / 8, 1);
    if (!p->apm2_init) abort();
    p->apm_srows = NULL; p->apm_skeys = NULL; p->apm_smap = NULL;
    p->apm_snused = p->apm_secap = p->apm_smcap = 0;
}

static void apm_reset(Ppm *p) {
    if (p->lazy_apm) {
        p->apm_snused = 0;
        if (p->apm_smap)
            memset(p->apm_smap, 0, (size_t)p->apm_smcap * sizeof(uint16_t));
        memset(p->apm2_init, 0, (size_t)(p->apm2_rows + 7) / 8);
        return;
    }
    if (!p->apm) {
        p->apm = calloc((size_t)p->apm_rows * PPM_APM_KNOTS, sizeof(uint16_t));
        if (!p->apm) abort();
    }
    for (uint32_t r = 0; r < p->apm_rows; r++)
        ppm_apm_row_fill(p->apm + (size_t)r * PPM_APM_KNOTS);
    for (uint32_t r = 0; r < p->apm2_rows; r++)
        ppm_apm_row_fill(p->apm2 + (size_t)r * PPM_APM_KNOTS);
    memset(p->apm2_init, 0xFF, (size_t)(p->apm2_rows + 7) / 8);
}

/* ------------------------------------------------------------------ */
/* Statistics under an exclusion set.                                    */
/* ------------------------------------------------------------------ */

typedef struct {
    uint32_t tot, esc, cum, cnt, single;
    int found;
} PpmStats;

/* Escape frequency counts the whole context, excluded symbols included
 * (measured 1.2% smaller than effective-only on text). */
static void ctx_stats(Ppm *p, PpmCtx *c, const PpmExcl *excl, int sym,
                      PpmStats *st) {
    uint32_t n = CTX_NSYM(c);
    st->tot = 0;
    st->esc = 0;
    st->cum = 0;
    st->cnt = 0;
    st->single = 0;
    st->found = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t v = ctx_pair(p, c, i);
        uint32_t s = v & 0xFF;
        uint32_t cc = v >> 8;
        if (excl_test(excl, s)) { st->esc++; continue; }
        if (sym >= 0 && (int)s == sym) {
            st->cum = st->tot;
            st->cnt = cc;
            st->found = 1;
        }
        if (cc == 1) st->single++;
        st->tot += cc;
        st->esc++;
    }
    if (p->esc_mode == 1)
        st->esc = st->single ? st->single : (st->esc ? 1 : 0);
}

static void dir_stats(const uint16_t *cnt, const uint8_t *list, uint32_t n,
                      const PpmExcl *excl, int sym, int esc_mode,
                      PpmStats *st) {
    st->tot = 0;
    st->esc = 0;
    st->cum = 0;
    st->cnt = 0;
    st->single = 0;
    st->found = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t s = list[i];
        uint32_t cc = cnt[s];
        if (excl_test(excl, s)) { st->esc++; continue; }
        if (sym >= 0 && (int)s == sym) {
            st->cum = st->tot;
            st->cnt = cc;
            st->found = 1;
        }
        if (cc == 1) st->single++;
        st->tot += cc;
        st->esc++;
    }
    if (esc_mode == 1)
        st->esc = st->single ? st->single : (st->esc ? 1 : 0);
}

/* Decode-only stats: no symbol comparison, no singleton count; with
 * esc_mode 0 the escape count is exactly the context's symbol count. */
static inline __attribute__((always_inline)) void ctx_stats_dec(Ppm *p, PpmCtx *c, const PpmExcl *excl, PpmStats *st) {
    uint32_t n = CTX_NSYM(c);
    uint32_t tot = 0;
    if (n <= 2) {
        uint32_t v0 = c->p0;
        if (!excl_test(excl, v0 & 0xFF)) tot += v0 >> 8;
        if (n == 2) {
            uint32_t v1 = c->p1;
            if (!excl_test(excl, v1 & 0xFF)) tot += v1 >> 8;
        }
    } else {
        const uint32_t *pl = p->pool + c->p0;
        for (uint32_t i = 0; i < n; i++) {
            uint32_t v = pl[i];
            if (excl_test(excl, v & 0xFF)) continue;
            tot += v >> 8;
        }
    }
    st->tot = tot;
    st->esc = n;
}

static inline __attribute__((always_inline)) void dir_stats_dec(const uint16_t *cnt, const uint8_t *list, uint32_t n,
                          const PpmExcl *excl, PpmStats *st) {
    uint32_t tot = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t s = list[i];
        if (excl_test(excl, s)) continue;
        tot += cnt[s];
    }
    st->tot = tot;
    st->esc = n;
}

static inline __attribute__((always_inline)) void ctx_exclude_all(Ppm *p, PpmCtx *c, PpmExcl *excl) {
    uint32_t n = CTX_NSYM(c);
    if (n <= 2) {
        excl_set(excl, c->p0 & 0xFF);
        if (n == 2) excl_set(excl, c->p1 & 0xFF);
        return;
    }
    const uint32_t *pl = p->pool + c->p0;
    for (uint32_t i = 0; i < n; i++)
        excl_set(excl, pl[i] & 0xFF);
}

static inline __attribute__((always_inline)) void dir_exclude_all(const uint8_t *list, uint32_t n, PpmExcl *excl) {
    for (uint32_t i = 0; i < n; i++) excl_set(excl, list[i]);
}

static inline __attribute__((always_inline)) int ctx_find_sym(Ppm *p, PpmCtx *c, const PpmExcl *excl,
                        uint32_t target, uint32_t *cum, uint32_t *cnt) {
    uint32_t acc = 0;
    uint32_t n = CTX_NSYM(c);
    if (n <= 2) {
        uint32_t v = c->p0;
        uint32_t s = v & 0xFF, cc = v >> 8;
        if (!excl_test(excl, s)) {
            if (target < acc + cc) { *cum = acc; *cnt = cc; return (int)s; }
            acc += cc;
        }
        if (n == 2) {
            v = c->p1; s = v & 0xFF; cc = v >> 8;
            if (!excl_test(excl, s)) {
                if (target < acc + cc) { *cum = acc; *cnt = cc; return (int)s; }
            }
        }
        return -1;
    }
    const uint32_t *pl = p->pool + c->p0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t v = pl[i];
        uint32_t s = v & 0xFF, cc = v >> 8;
        if (excl_test(excl, s)) continue;
        if (target < acc + cc) {
            *cum = acc;
            *cnt = cc;
            return (int)s;
        }
        acc += cc;
    }
    return -1;
}

static inline __attribute__((always_inline)) int ctx_find_sym_noexcl(Ppm *p, PpmCtx *c,
                        uint32_t target, uint32_t *cum, uint32_t *cnt) {
    uint32_t acc = 0;
    uint32_t n = CTX_NSYM(c);
    if (n <= 2) {
        uint32_t v = c->p0;
        uint32_t cc = v >> 8;
        if (target < acc + cc) { *cum = acc; *cnt = cc; return (int)(v & 0xFF); }
        acc += cc;
        if (n == 2) {
            v = c->p1; cc = v >> 8;
            if (target < acc + cc) { *cum = acc; *cnt = cc; return (int)(v & 0xFF); }
        }
        return -1;
    }
    const uint32_t *pl = p->pool + c->p0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t v = pl[i];
        uint32_t cc = v >> 8;
        if (target < acc + cc) { *cum = acc; *cnt = cc; return (int)(v & 0xFF); }
        acc += cc;
    }
    return -1;
}

static inline __attribute__((always_inline)) int dir_find_sym(const uint16_t *cnt, const uint8_t *list, uint32_t n,
                        const PpmExcl *excl, uint32_t target,
                        uint32_t *cum, uint32_t *cnt_out) {
    uint32_t acc = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t s = list[i];
        uint32_t cc = cnt[s];
        if (excl_test(excl, s)) continue;
        if (target < acc + cc) {
            *cum = acc;
            *cnt_out = cc;
            return (int)s;
        }
        acc += cc;
    }
    return -1;
}

/* ------------------------------------------------------------------ */
/* Match model: a high-order context predicting the continuation of the */
/* longest recent match.  Coded as a binary hit flag before the PPM     */
/* chain; on a miss the predicted byte is excluded from PPM.            */
/* ------------------------------------------------------------------ */

#define PPM_MATCH_MIN 5
#define PPM_MATCH_VERIFY 64
#define PPM_MATCH_RATE 5

static inline uint32_t hash4(const uint8_t *b) {
    uint32_t h = 2166136261u;
    for (int i = 0; i < 4; i++) h = (h ^ b[i]) * 16777619u;
    return h;
}

static void match_push(Ppm *p, uint8_t b) {
    p->hist[p->pos] = b;
    if (p->pos >= 4) {
        uint32_t h = hash4(p->hist + p->pos - 3) & p->mt_mask;
        uint32_t cand = p->mt[h];
        p->mt[h] = p->pos + 1;
        if (cand >= 4 && cand <= p->pos) {
            uint32_t lim = p->pos + 1 < PPM_MATCH_VERIFY ? p->pos + 1 : PPM_MATCH_VERIFY;
            if (cand < lim) lim = cand;
            uint32_t m = 0;
            while (m < lim && p->hist[cand - 1 - m] == p->hist[p->pos - m])
                m++;
            if (m >= PPM_MATCH_MIN) {
                p->match_valid = 1;
                p->match_len = m;
                p->match_pos = cand;
            } else {
                p->match_valid = 0;
            }
        } else {
            p->match_valid = 0;
        }
    }
}

/* Fill nslot[k] and prefetch the context line for order k.  Called from
 * push_hash right after H[k] is computed, so the hash stays in a register
 * instead of being reloaded by a separate prefetch pass. */
#define PPM_PREFETCH_SLOT(p, k) do { \
    uint64_t h_ = (p)->H[k] * 0x9E3779B97F4A7C15ull; \
    uint32_t hh_ = (uint32_t)(h_ >> 32); \
    uint32_t i0_ = (hh_ & ((p)->nbuckets - 1)) << 1; \
    uint32_t t_ = hh_ ^ ((uint32_t)(k) * 0x85EBCA6Bu); \
    (p)->nslot[k] = (uint64_t)i0_ | ((uint64_t)(t_ ? t_ : 1) << 32); \
    __builtin_prefetch(&(p)->tab[i0_], 1, 3); \
} while (0)

static void push_hash(Ppm *p, uint8_t b) {
    const uint64_t P = 0x100000001B3ull, G = 0x9E3779B97F4A7C15ull;
    p->H[0] = G;
    /* Downward update H[k] = (H[k-1]_old ^ b) * P: the switch falls
     * through from the highest order down, so each H[k-1] is read before
     * it is overwritten.  One unrolled copy serves every order (verified
     * byte-identical at orders 6, 7 and 8). */
    switch (p->order) {
    default:
        for (int k = p->order; k > 8; k--) { p->H[k] = (p->H[k - 1] ^ b) * P; PPM_PREFETCH_SLOT(p, k); }
        /* fallthrough */
    case 8: p->H[8] = (p->H[7] ^ b) * P; PPM_PREFETCH_SLOT(p, 8);
        /* fallthrough */
    case 7: p->H[7] = (p->H[6] ^ b) * P; PPM_PREFETCH_SLOT(p, 7);
        /* fallthrough */
    case 6: p->H[6] = (p->H[5] ^ b) * P; PPM_PREFETCH_SLOT(p, 6);
        /* fallthrough */
    case 5: p->H[5] = (p->H[4] ^ b) * P; PPM_PREFETCH_SLOT(p, 5);
        /* fallthrough */
    case 4: p->H[4] = (p->H[3] ^ b) * P; PPM_PREFETCH_SLOT(p, 4);
        /* fallthrough */
    case 3: p->H[3] = (p->H[2] ^ b) * P; PPM_PREFETCH_SLOT(p, 3);
        /* fallthrough */
    case 2: p->H[2] = (p->H[1] ^ b) * P; PPM_PREFETCH_SLOT(p, 2);
        /* fallthrough */
    case 1: p->H[1] = (G ^ b) * P;
        /* fallthrough */
    case 0: break;
    }
}

static void push_byte(Ppm *p, uint8_t b) {
    if (p->use_match) match_push(p, b);
    p->prev1 = b;
    p->pos++;
}

/* ------------------------------------------------------------------ */
/* Updates                                                              */
/* ------------------------------------------------------------------ */

static void o0_rescale(Ppm *p) {
    uint32_t tot = 0;
    for (int i = 0; i < p->o0_nsym; i++) {
        uint32_t s = p->o0_list[i];
        uint32_t cc = ((p->o0_cnt[s] + 1) >> 1);
        p->o0_cnt[s] = (uint16_t)cc;
        tot += cc;
    }
    p->o0_total = tot;
}

static void o1_rescale(Ppm *p, int c) {
    uint32_t tot = 0;
    for (int i = 0; i < p->o1_nsym[c]; i++) {
        uint32_t s = p->o1_list[c][i];
        uint32_t cc = ((p->o1_cnt[c][s] + 1) >> 1);
        p->o1_cnt[c][s] = (uint16_t)cc;
        tot += cc;
    }
    p->o1_total[c] = tot;
}

static void ctx_rescale(Ppm *p, PpmCtx *c) {
    uint32_t n = CTX_NSYM(c);
    uint32_t tot = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t v = ctx_pair(p, c, i);
        uint32_t cc = ((v >> 8) + 1) >> 1;
        uint32_t nv = (v & 0xFF) | (cc << 8);
        if (n <= 2) { if (i) c->p1 = nv; else c->p0 = nv; }
        else p->pool[c->p0 + i] = nv;
        tot += cc;
    }
    CTX_SET(c, tot, n, CTX_CLS(c));
}

static int ctx_grow(Ppm *p, PpmCtx *c) {
    uint32_t n = CTX_NSYM(c);
    if (n != 2) return -1;          /* only the inline -> pool step */
    uint32_t nb = pool_alloc(p, 0);  /* class 0: 4 pairs */
    if (nb == PPM_NONE) return -1;
    p->pool[nb] = c->p0;
    p->pool[nb + 1] = c->p1;
    c->p0 = nb;
    CTX_SET(c, CTX_TOTAL(c), n, 0);
    return 0;
}

static inline __attribute__((always_inline)) void ctx_add(Ppm *p, PpmCtx *c, uint8_t b) {
    uint32_t n = CTX_NSYM(c);
    uint32_t tot = CTX_TOTAL(c);
    if (n <= 2) {
        uint32_t v = b | (1u << 8);
        if (n == 0) c->p0 = v;
        else if (n == 1) c->p1 = v;
        else {
            if (ctx_grow(p, c) != 0) return;
            p->pool[c->p0 + 2] = v;
        }
        c->meta += 0x10001;
        return;
    }
    if (n == (4u << CTX_CLS(c))) {
        if (CTX_CLS(c) >= PPM_MAXCLS) return;
        uint32_t nb = pool_alloc(p, (int)CTX_CLS(c) + 1);
        if (nb == PPM_NONE) return;
        memcpy(p->pool + nb, p->pool + c->p0, n * sizeof(uint32_t));
        pool_free(p, (int)CTX_CLS(c), c->p0);
        c->p0 = nb;
        CTX_SET(c, tot, n, CTX_CLS(c) + 1);
    }
    p->pool[c->p0 + n] = b | (1u << 8);
    CTX_SET(c, tot + 1, n + 1, CTX_CLS(c));
}

static inline void update_one(Ppm *p, PpmCtx *c, uint8_t b) {
    uint32_t n = CTX_NSYM(c);
    if (n == 1) {
        if ((c->p0 & 0xFF) == b) {
            c->p0 += 0x100;
            c->meta++;
            if ((uint16_t)c->meta > p->maxtot) ctx_rescale(p, c);
        } else {
            ctx_add(p, c, b);
        }
        return;
    }
    if (n == 2) {
        if ((c->p0 & 0xFF) == b) {
            c->p0 += 0x100;
        } else if ((c->p1 & 0xFF) == b) {
            c->p1 += 0x100;
        } else {
            ctx_add(p, c, b);
            return;
        }
        c->meta++;
        if ((uint16_t)c->meta > p->maxtot) ctx_rescale(p, c);
        return;
    }
    if (n == 0) { ctx_add(p, c, b); return; }
    {
        uint32_t *pl = p->pool + c->p0;
        uint32_t v0 = pl[0], v1 = pl[1], v2 = pl[2], v3 = pl[3];
        uint32_t bb = b;
        if ((v0 & 0xFF) == bb) { pl[0] = v0 + 0x100; goto bump; }
        if ((v1 & 0xFF) == bb) { pl[1] = v1 + 0x100; goto bump; }
        if ((v2 & 0xFF) == bb) { pl[2] = v2 + 0x100; goto bump; }
        if (n > 3 && (v3 & 0xFF) == bb) { pl[3] = v3 + 0x100; goto bump; }
        for (uint32_t i = 4; i < n; i++) {
            uint32_t v = pl[i];
            if ((v & 0xFF) == bb) {
                pl[i] = v + 0x100;
                goto bump;
            }
        }
        ctx_add(p, c, b);
        return;
    }
bump:
    c->meta++;
    if ((uint16_t)c->meta > p->maxtot) ctx_rescale(p, c);
    return;
}

/* Update the model after a byte.  kc is the order that coded it (0 when
 * the order-1/0/uniform stage did): with update exclusion on, contexts
 * below kc do not learn the byte. */
static void update_byte(Ppm *p, uint8_t b, PpmCtx **chain, int kc) {
    if (p->o0_cnt[b] == 0) {
        p->o0_list[p->o0_nsym++] = b;
        p->o0_cnt[b] = 1;
    } else {
        p->o0_cnt[b]++;
    }
    p->o0_total++;
    if (p->o0_total > p->maxtot) o0_rescale(p);

    int c1 = p->prev1;
    if (p->o1_cnt[c1][b] == 0) {
        p->o1_list[c1][p->o1_nsym[c1]++] = b;
        p->o1_cnt[c1][b] = 1;
    } else {
        p->o1_cnt[c1][b]++;
    }
    p->o1_total[c1]++;
    if (p->o1_total[c1] > p->maxtot) o1_rescale(p, c1);

    int maxk = (int)p->pos < p->order ? (int)p->pos : p->order;
    for (int k = 2; k <= maxk; k++) {
        PpmCtx *c = chain[k];
        if (!c) continue;
        if (p->updex && k < kc) continue;
        update_one(p, c, b);
    }
}

/* ------------------------------------------------------------------ */
/* Byte coding                                                          */
/* ------------------------------------------------------------------ */

static void ppm_encode_byte(Ppm *p, EchoEncoder *e, uint8_t b) {
    PpmExcl excl_buf, *excl = &excl_buf;
    excl_begin(p, excl);
    PpmStats st;
    int maxk = (int)p->pos < p->order ? (int)p->pos : p->order;
    uint32_t idx[PPM_MAXORDER + 1], tg[PPM_MAXORDER + 1];
    PpmCtx *chain[PPM_MAXORDER + 1];
    for (int k = 0; k <= PPM_MAXORDER; k++) chain[k] = NULL;

    /* One pre-walk resolves every context for both coding and update. */
    for (int k = 2; k <= maxk; k++) {
        ctx_slot(p, k, &idx[k], &tg[k]);
        __builtin_prefetch(&p->tab[idx[k]], 1, 3);
    }

    int coded = 0;
    int kc = 0;   /* order that coded the byte (maxk+1 for the match model) */
    if (p->use_match && p->match_valid) {
        uint32_t mc = p->match_len > 31 ? 31 : p->match_len;
        uint16_t pr = p->match_p[mc];
        int hit = (b == p->hist[p->match_pos]);
        echo_enc_bit(e, pr, hit);
        if (hit) {
            p->match_p[mc] = (uint16_t)(pr + ((65536 - pr) >> PPM_MATCH_RATE));
            coded = 1;
            kc = maxk + 1;
        } else {
            p->match_p[mc] = (uint16_t)(pr - (pr >> PPM_MATCH_RATE));
            excl_set(excl, p->hist[p->match_pos]);
        }
    }

    if (!coded) {
        for (int k = maxk; k >= 2; k--) {
            PpmCtx *c = ctx_at(p, idx[k], tg[k], 0);
            chain[k] = c;
            if (!c || CTX_NSYM(c) == 0) continue;
            ctx_stats(p, c, excl, b, &st);
            if (st.tot + st.esc == 0) continue;
            uint32_t actx, abase;
            uint32_t pf = apm_esc_prob(p, k, st.tot, st.esc, CTX_NSYM(c), &actx, &abase);
            int escaped = !st.found;
            echo_enc_bit(e, (uint16_t)pf, escaped);
            apm_update(p, actx, abase, escaped);
            if (st.found) {
                ppm_enc_range(e, st.cum, st.cnt, st.tot);
                coded = 1;
                kc = k;
                break;
            }
            ctx_exclude_all(p, c, excl);
        }
    } else {
        for (int k = maxk; k >= 2; k--) chain[k] = ctx_at(p, idx[k], tg[k], 0);
    }
    if (!coded && p->pos >= 1) {
        int c1 = p->prev1;
        dir_stats(p->o1_cnt[c1], p->o1_list[c1], p->o1_nsym[c1], excl, b,
                  p->esc_mode, &st);
        if (st.tot + st.esc) {
            uint32_t actx, abase;
            uint32_t pf = apm_esc_prob(p, 1, st.tot, st.esc, p->o1_nsym[c1], &actx, &abase);
            int escaped = !st.found;
            echo_enc_bit(e, (uint16_t)pf, escaped);
            apm_update(p, actx, abase, escaped);
            if (st.found) {
                ppm_enc_range(e, st.cum, st.cnt, st.tot);
                coded = 1;
            } else {
                dir_exclude_all(p->o1_list[c1], p->o1_nsym[c1], excl);
            }
        }
    }
    if (!coded) {
        dir_stats(p->o0_cnt, p->o0_list, p->o0_nsym, excl, b, p->esc_mode, &st);
        if (st.tot + st.esc) {
            uint32_t actx, abase;
            uint32_t pf = apm_esc_prob(p, 0, st.tot, st.esc, p->o0_nsym, &actx, &abase);
            int escaped = !st.found;
            echo_enc_bit(e, (uint16_t)pf, escaped);
            apm_update(p, actx, abase, escaped);
            if (st.found) {
                ppm_enc_range(e, st.cum, st.cnt, st.tot);
                coded = 1;
            } else {
                dir_exclude_all(p->o0_list, p->o0_nsym, excl);
            }
        }
    }
    if (!coded) {
        uint32_t t = 256u - (uint32_t)excl_count(excl);
        uint32_t rank = 0;
        for (int s = 0; s < 256; s++) {
            if (excl_test(excl, (uint32_t)s)) continue;
            if (s == b) break;
            rank++;
        }
        ppm_enc_range(e, rank, 1, t);
    }

    /* Complete the chain for contexts skipped during coding, then update. */
    for (int k = 2; k <= maxk; k++)
        if (!chain[k]) chain[k] = ctx_at(p, idx[k], tg[k], 1);
    push_hash(p, b);
    update_byte(p, b, chain, kc);
    push_byte(p, b);
}

static inline __attribute__((always_inline)) uint8_t ppm_decode_byte_impl(
        Ppm *p, EchoDecoder *d, PpmBits *pb, int compact) {
    PpmExcl excl_buf, *excl = &excl_buf;
    excl_begin(p, excl);
    PpmStats st;
    int maxk = (int)p->pos < p->order ? (int)p->pos : p->order;
    PpmCtx *chain[PPM_MAXORDER + 1];
    for (int k = 0; k <= PPM_MAXORDER; k++) chain[k] = NULL;

    int out = -1;
    int kc = 0;
    if (p->use_match && p->match_valid) {
        uint32_t mc = p->match_len > 31 ? 31 : p->match_len;
        uint16_t pr = p->match_p[mc];
        int hit = ppm_dec_bit_f(d, pb, pr);
        if (hit) {
            p->match_p[mc] = (uint16_t)(pr + ((65536 - pr) >> PPM_MATCH_RATE));
            out = p->hist[p->match_pos];
            kc = maxk + 1;
            /* The encoder's match-hit branch resolves the whole chain
             * before its creation pass; mirror that here. */
            for (int k = maxk; k >= 2; k--) {
                uint64_t sl = p->nslot[k];
                chain[k] = ctx_at_impl(p, (uint32_t)sl, (uint32_t)(sl >> 32), 0, compact);
            }
        } else {
            p->match_p[mc] = (uint16_t)(pr - (pr >> PPM_MATCH_RATE));
            excl_set(excl, p->hist[p->match_pos]);
        }
    }
    if (out < 0) {
        /* Resolve each context exactly when the encoder's coding loop
         * does: contexts below the one that codes the byte are only
         * looked up later, in the creation pass.  Caching them here would
         * let a creation of a lower order invalidate a cached pointer or
         * tag that the encoder would have re-read. */
        for (int k = maxk; k >= 2; k--) {
            uint64_t sl = p->nslot[k];
            PpmCtx *c = ctx_at_impl(p, (uint32_t)sl, (uint32_t)(sl >> 32), 0, compact);
            chain[k] = c;
            if (c && CTX_NSYM(c) > 2)
                __builtin_prefetch(&p->pool[c->p0], 0, 3);
            if (!c || CTX_NSYM(c) == 0) continue;
            if (excl->n == 0) { st.tot = CTX_TOTAL(c); st.esc = CTX_NSYM(c); }
            else ctx_stats_dec(p, c, excl, &st);
            if (st.tot + st.esc == 0) continue;
            uint32_t actx, abase;
            uint32_t pf = apm_esc_prob(p, k, st.tot, st.esc, CTX_NSYM(c), &actx, &abase);
            int escaped = ppm_dec_bit_f(d, pb, (uint16_t)pf);
            apm_update(p, actx, abase, escaped);
            if (!escaped && st.tot) {
                uint32_t target = ppm_dec_target(d, st.tot);
                uint32_t cum = 0, cnt = 0;
                int s = excl->n == 0
                    ? ctx_find_sym_noexcl(p, c, target, &cum, &cnt)
                    : ctx_find_sym(p, c, excl, target, &cum, &cnt);
                ppm_dec_range_f(d, pb, cum, cnt, st.tot);
                out = s;
                kc = k;
                break;
            }
            ctx_exclude_all(p, c, excl);
        }
    }
    if (out < 0 && p->pos >= 1) {
        int c1 = p->prev1;
        if (p->esc_mode == 0)
            dir_stats_dec(p->o1_cnt[c1], p->o1_list[c1], p->o1_nsym[c1], excl,
                          &st);
        else
            dir_stats(p->o1_cnt[c1], p->o1_list[c1], p->o1_nsym[c1], excl, -1,
                      p->esc_mode, &st);
        if (st.tot + st.esc) {
            uint32_t actx, abase;
            uint32_t pf = apm_esc_prob(p, 1, st.tot, st.esc, p->o1_nsym[c1], &actx, &abase);
            int escaped = ppm_dec_bit_f(d, pb, (uint16_t)pf);
            apm_update(p, actx, abase, escaped);
            if (!escaped && st.tot) {
                uint32_t target = ppm_dec_target(d, st.tot);
                uint32_t cum = 0, cnt = 0;
                int s = dir_find_sym(p->o1_cnt[c1], p->o1_list[c1],
                                     p->o1_nsym[c1], excl, target, &cum, &cnt);
                ppm_dec_range_f(d, pb, cum, cnt, st.tot);
                out = s;
            } else {
                dir_exclude_all(p->o1_list[c1], p->o1_nsym[c1], excl);
            }
        }
    }
    if (out < 0) {
        if (p->esc_mode == 0)
            dir_stats_dec(p->o0_cnt, p->o0_list, p->o0_nsym, excl, &st);
        else
            dir_stats(p->o0_cnt, p->o0_list, p->o0_nsym, excl, -1,
                      p->esc_mode, &st);
        if (st.tot + st.esc) {
            uint32_t actx, abase;
            uint32_t pf = apm_esc_prob(p, 0, st.tot, st.esc, p->o0_nsym, &actx, &abase);
            int escaped = ppm_dec_bit_f(d, pb, (uint16_t)pf);
            apm_update(p, actx, abase, escaped);
            if (!escaped && st.tot) {
                uint32_t target = ppm_dec_target(d, st.tot);
                uint32_t cum = 0, cnt = 0;
                int s = dir_find_sym(p->o0_cnt, p->o0_list, p->o0_nsym, excl,
                                     target, &cum, &cnt);
                ppm_dec_range_f(d, pb, cum, cnt, st.tot);
                out = s;
            } else {
                dir_exclude_all(p->o0_list, p->o0_nsym, excl);
            }
        }
    }
    if (out < 0) {
        uint32_t t = 256u - (uint32_t)excl_count(excl);
        /* A malformed stream can exclude all 256 symbols; there is no
         * interval to decode, so leave out = -1 (byte 0xFF) instead of
         * dividing by zero in ppm_dec_range_f. */
        if (t) {
            uint32_t target = ppm_dec_target(d, t);
            uint32_t rank = 0;
            for (int s = 0; s < 256; s++) {
                if (excl_test(excl, (uint32_t)s)) continue;
                if (rank == target) { out = s; break; }
                rank++;
            }
            ppm_dec_range_f(d, pb, target, 1, t);
        }
    }

    uint8_t b = (uint8_t)out;
    /* Same completion pass as the encoder: create the contexts its coding
     * loop did not reach, with the full tag check. */
    for (int k = 2; k <= maxk; k++) {
        if (chain[k]) continue;
        uint64_t sl = p->nslot[k];
        chain[k] = ctx_at_impl(p, (uint32_t)sl, (uint32_t)(sl >> 32), 1, compact);
    }
    push_hash(p, b);
    update_byte(p, b, chain, kc);
    push_byte(p, b);
    return b;
}

static inline __attribute__((always_inline)) uint8_t ppm_decode_byte_dense(
        Ppm *p, EchoDecoder *d, PpmBits *pb) {
    return ppm_decode_byte_impl(p, d, pb, 0);
}
static __attribute__((noinline)) uint8_t ppm_decode_byte_compact(
        Ppm *p, EchoDecoder *d, PpmBits *pb) {
    return ppm_decode_byte_impl(p, d, pb, 1);
}

/* ------------------------------------------------------------------ */
/* Public API                                                           */
/* ------------------------------------------------------------------ */

/* Select the model variant.  updex: only contexts at or above the coding
 * order learn the byte.  maxtot: rescale threshold (0 keeps the default).
 * The defaults (0, 0) are the shipped profile-29 model. */
void ppm_set_model(Ppm *p, int updex, uint32_t maxtot, int sse2) {
    if (!p) return;
    p->updex = updex;
    p->sse2 = sse2;
    if (maxtot) p->maxtot = maxtot;
}

Ppm *ppm_new(int order, int hashbits, size_t pool_bytes, int use_match) {
    if (order < 1) order = 1;
    if (order > PPM_MAXORDER) order = PPM_MAXORDER;
    if (hashbits < 12) hashbits = 12;
    if (hashbits > 26) hashbits = 26;

    Ppm *p = calloc(1, sizeof(*p));
    if (!p) return NULL;
    p->order = order;
    p->esc_mode = 0;
    p->maxtot = PPM_MAXTOT;
    p->updex = 0;
    p->use_match = use_match;

    p->nbuckets = 1u << (hashbits - 1);
    p->tab = calloc((size_t)p->nbuckets * 2, sizeof(PpmCtx));
    if (!p->tab) { free(p); return NULL; }
    p->nblk_max = (p->nbuckets + PPM_PAIR_BLK - 1) / PPM_PAIR_BLK;
    p->blk = calloc(p->nblk_max, sizeof(PpmCtx *));
    if (!p->blk) { free(p->tab); free(p); return NULL; }
    p->tab_clean = 1;

    p->pool_cap = (uint32_t)(pool_bytes / sizeof(uint32_t));
    p->pool = malloc((size_t)p->pool_cap * sizeof(uint32_t));
    if (!p->pool) { free(p->tab); free(p); return NULL; }
    for (int i = 0; i <= PPM_MAXCLS; i++) p->free_head[i] = PPM_NONE;

    p->lazy_apm = 1;
    apm_alloc(p);
    apm_reset(p);

    if (use_match) {
        p->mt_mask = (1u << 18) - 1;
        p->mt = calloc(p->mt_mask + 1, sizeof(uint32_t));
        if (!p->mt) { free(p->pool); free(p->tab); free(p); return NULL; }
        p->mt_clean = 1;
    }

    return p;
}

void ppm_free(Ppm *p) {
    if (!p) return;
    for (uint32_t i = 0; i < p->nblk_max; i++) free(p->blk[i]);
    free(p->blk);
    free(p->idx);
    free(p->tab);
    free(p->pool);
    free(p->mt);
    free(p->hist);
    free(p->apm);
    free(p->apm_srows);
    free(p->apm_skeys);
    free(p->apm_smap);
    free(p->apm2);
    free(p->apm2_init);
    free(p);
}

static void ppm_reset(Ppm *p, size_t n) {
    /* Small inputs use the compact bucket map: same logical buckets,
     * only touched ones resident.  Larger inputs keep the dense table.
     * A calloc'd table is already all-zero: skip the 16 MB memset on the
     * first encode so untouched pages never become resident.  The encode
     * that follows dirties the table, so the flag is cleared here. */
    p->compact = (n <= (size_t)PPM_COMPACT_MAX);
    p->lazy_apm = (n <= (size_t)PPM_LAZY_APM_MAX);
    if (p->compact) {
        p->reuse = p->npairs != 0;
        p->npairs = 0;
        if (p->idx_cap) memset(p->idx, 0, (size_t)p->idx_cap * sizeof(uint64_t));
    } else {
        if (!p->tab_clean)
            memset(p->tab, 0, (size_t)p->nbuckets * 2 * sizeof(PpmCtx));
        p->tab_clean = 0;
    }
    p->pool_used = 0;
    for (int i = 0; i <= PPM_MAXCLS; i++) p->free_head[i] = PPM_NONE;
    memset(p->o0_cnt, 0, sizeof(p->o0_cnt));
    memset(p->o1_cnt, 0, sizeof(p->o1_cnt));
    memset(p->o1_nsym, 0, sizeof(p->o1_nsym));
    memset(p->o1_total, 0, sizeof(p->o1_total));
    apm_reset(p);
    memset(p->excl_tag, 0, sizeof(p->excl_tag));
    p->excl_gen = 0;
    p->o0_nsym = 0;
    p->o0_total = 0;
    p->pos = 0;
    p->prev1 = 0;
    p->H[0] = 0x9E3779B97F4A7C15ull;
    for (int k = 1; k <= PPM_MAXORDER; k++) p->H[k] = 0;
    p->match_valid = 0;
    p->match_len = p->match_pos = 0;
    for (int i = 0; i < 32; i++) p->match_p[i] = 32768;
    if (p->use_match) {
        if (p->hist_cap < n) {
            uint8_t *h = realloc(p->hist, n ? n : 1);
            if (!h) abort();
            p->hist = h;
            p->hist_cap = n;
        }
        if (!p->mt_clean)
            memset(p->mt, 0, (size_t)(p->mt_mask + 1) * sizeof(uint32_t));
        p->mt_clean = 0;
    }
}

static uint8_t *ppm_encode_core(Ppm *p, const uint8_t *in, size_t n,
                                size_t limit, size_t *outlen) {
    ppm_reset(p, n);
    EchoEncoder e;
    echo_enc_init(&e);
    for (size_t i = 0; i < n; i++) {
        /* The final payload is never shorter than the bytes already
         * emitted, so once they reach the limit the encode provably
         * cannot come in strictly under it: abandon it. */
        if (limit && e.bw.len >= limit) { echo_enc_free(&e); return NULL; }
        ppm_encode_byte(p, &e, in[i]);
    }
    echo_enc_flush(&e);
    if (limit && e.bw.len >= limit) { echo_enc_free(&e); return NULL; }
    *outlen = e.bw.len;
    uint8_t *out = e.bw.data;
    e.bw.data = NULL;
    echo_enc_free(&e);
    return out;
}

uint8_t *ppm_encode(Ppm *p, const uint8_t *in, size_t n, size_t *outlen) {
    return ppm_encode_core(p, in, n, 0, outlen);
}

uint8_t *ppm_encode_limit(Ppm *p, const uint8_t *in, size_t n, size_t limit,
                          size_t *outlen) {
    return ppm_encode_core(p, in, n, limit, outlen);
}

uint8_t *ppm_decode(Ppm *p, const uint8_t *in, size_t inlen, size_t expected,
                    size_t *outlen) {
    ppm_reset(p, expected);
    EchoDecoder d;
    echo_dec_init(&d, in, inlen);
    PpmBits pb;
    pb.data = in;
    pb.len = inlen;
    pb.pos = d.br.pos;      /* echo_dec_init consumed the first 32 bits */
    pb.buf = 0;
    pb.nbits = 0;
    uint8_t *out = malloc(expected ? expected : 1);
    if (!out) abort();
    if (p->compact)
        for (size_t i = 0; i < expected; i++)
            out[i] = ppm_decode_byte_compact(p, &d, &pb);
    else
        for (size_t i = 0; i < expected; i++)
            out[i] = ppm_decode_byte_dense(p, &d, &pb);
    echo_dec_free(&d);
    *outlen = expected;
    return out;
}
