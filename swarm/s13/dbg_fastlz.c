/* FastLZ -- self-contained, deterministic LZ77 + canonical Huffman codec.
 *
 * Design:
 *   - hash-table match finder (1..8 candidates, 4/8-byte hash)
 *   - greedy or lazy parsing with 0..8 repeat offsets
 *   - two passes: fast parse into a token buffer, then bit-pack with
 *     canonical Huffman codes for literals / literal lengths / match
 *     lengths / offset codes; numeric fields use fixed tables + extra bits.
 *
 * No dependency on any external compression library.
 */
#include "fastlz.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#ifdef FLZ_STATS
#include <time.h>
#endif

#define MAX_REPS      16
#define OF_EXACT_MAX  200
#define OF_Q_CODES    128
#define LIT_MAXBITS   11
#define SMALL_MAXBITS 10
#define LT_BITS       11      /* literal decode table bits */
#define ST_BITS       10      /* small-table decode bits */
#define MAX_MATCH_LEN 8192
#define BLOCK_SIZE    65536   /* one Huffman table set per 64 KiB block  */
#define TABLE_GAP     2048    /* reserved header area for global tables  */

static const char *g_error = "ok";
const char *FLZ_error(void) { return g_error; }

#ifdef FLZ_STATS
static uint64_t st_ll, st_lit, st_ml, st_of;
static uint64_t st_finds, st_reps, st_cands, st_inserts, st_lits;
void FLZ_stats(uint64_t *ll, uint64_t *lit, uint64_t *ml, uint64_t *of) {
    *ll = st_ll; *lit = st_lit; *ml = st_ml; *of = st_of;
    fprintf(stderr, "finds=%llu reps=%llu cands=%llu inserts=%llu litbytes=%llu\n",
            (unsigned long long)st_finds, (unsigned long long)st_reps,
            (unsigned long long)st_cands, (unsigned long long)st_inserts,
            (unsigned long long)st_lits);
}
#else
void FLZ_stats(uint64_t *ll, uint64_t *lit, uint64_t *ml, uint64_t *of) {
    *ll = *lit = *ml = *of = 0;
}
#endif

void FLZ_defaults(FLZParams *p) {
    p->hashBits = 15;
    p->candidates = 2;
    p->minMatch = 4;
    p->lazy = 1;
    p->reps = 4;
    p->litCtx = 1;
    p->insLimit = 32;
    p->hashBytes = 4;
    p->maxMatch = 2048;
    p->ofExact = 0;
    p->nearRep = 0;
}

/* Block tables need a little more headroom than the whole-file variant:
 * one extra literal-table pair per 64 KiB block. */
size_t FLZ_compressBound(size_t n) { return n + 4096 + 4096; }

/* ------------------------------------------------------------------ */
/* little-endian primitives                                            */
/* ------------------------------------------------------------------ */
static inline uint32_t ld32(const uint8_t *p) {
    uint32_t v; memcpy(&v, p, 4); return v;
}
static inline uint64_t ld64(const uint8_t *p) {
    uint64_t v; memcpy(&v, p, 8); return v;
}
static inline void st32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static inline uint32_t hash4(uint32_t v, int bits) {
    return (v * 2654435761u) >> (32 - bits);
}
static inline uint32_t hash8(uint64_t v, int bits) {
    return (uint32_t)((v * 0x9E3779B185EBCA87ull) >> (64 - bits));
}

/* ------------------------------------------------------------------ */
/* fixed extra-bit tables for literal lengths / match lengths          */
/* ------------------------------------------------------------------ */
#define NLL 49
#define NML 40
static const uint32_t LL_BASE[NLL + 1] = {
    0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,
    16,18,20,22,24,28,32,40,48,64,96,128,192,256,384,512,768,
    1024,1536,2048,3072,4096,6144,8192,12288,16384,24576,32768,
    49152,65536,98304,131072,262144,524288
};
static const uint16_t ML_BASE[NML + 1] = {
    0,3,4,5,6,7,8,9,10,12,14,16,20,24,32,40,
    48,64,96,128,192,256,384,512,768,1024,1536,2048,3072,4096,
    6144,8192,12288,16384,24576,32768,49152,65535,65535,65535,65535
};
static uint8_t LL_BITS[NLL], ML_BITS[NML];

static void init_tables(void) {
    static int done = 0;
    if (done) return;
    for (int i = 0; i < NLL; i++) {
        uint32_t d = LL_BASE[i + 1] - LL_BASE[i];
        int b = 0; while ((1u << b) < d) b++;
        LL_BITS[i] = (uint8_t)b;
    }
    for (int i = 0; i < NML; i++) {
        uint32_t d = ML_BASE[i + 1] - ML_BASE[i];
        int b = 0; while ((1u << b) < d) b++;
        ML_BITS[i] = (uint8_t)b;
    }
    done = 1;
}

static inline int ll_code(uint32_t l) {
    int hi = NLL - 1;
    if (l >= LL_BASE[NLL]) return NLL - 1;
    /* small linear scan; literal runs are short in practice */
    for (int i = 0; i < NLL; i++) if (l < LL_BASE[i + 1]) return i;
    (void)hi; return NLL - 1;
}
static inline int ml_code(uint32_t l) {
    if (l >= ML_BASE[NML]) return NML - 1;
    for (int i = 1; i < NML; i++) if (l < ML_BASE[i + 1]) return i;
    return NML - 1;
}
/* Offset code maps:
 *   mode 0: log2 buckets
 *   mode 1: exact offsets 1..200, then log2 buckets
 *   mode 2: 4-byte buckets for offsets 1..512, then log2 buckets
 *   mode 3: 8-byte buckets for offsets 1..1024, then log2 buckets
 */
static inline int of_base(int mode) {
    return mode == 1 ? OF_EXACT_MAX : (mode >= 2 ? OF_Q_CODES : 0);
}
static inline int of_shift(int nearRep) { return nearRep ? 4 : 0; }
static inline int of_code(uint32_t d, int isRep, int reps, int mode, int nr) {
    if (isRep) return d;                  /* d = rep index */
    d -= 1;                               /* 0-based new offset */
    int sh = of_shift(nr);
    if (mode == 1 && d < OF_EXACT_MAX) return reps + sh + (int)d;
    if (mode == 2 && d < 4u * OF_Q_CODES) return reps + sh + (int)(d >> 2);
    if (mode == 3 && d < 8u * OF_Q_CODES) return reps + sh + (int)(d >> 3);
    int b = 31 - __builtin_clz(d | 1u);
    return reps + sh + of_base(mode) + b;
}
static inline int of_nbits(int code, int reps, int mode, int nr) {
    if (code < reps) return 0;
    int base = reps + of_shift(nr) + of_base(mode);
    if (code < base) return mode >= 2 ? (mode == 2 ? 2 : 3) : 0;
    return code - base;
}

/* ------------------------------------------------------------------ */
/* canonical Huffman                                                   */
/* ------------------------------------------------------------------ */
typedef struct {
    uint16_t code[256];
    uint8_t  len[256];
    uint32_t packed[256];                 /* (len<<16)|code */
} HuffEnc;

typedef struct {
    uint16_t table[1 << LT_BITS];         /* (sym<<5)|len, 0 = invalid */
    uint16_t code[256];
    uint8_t  len[256];
    int      bits;                        /* decode table bits */
} HuffDec;

typedef struct { uint32_t w; int a, b, sym; } HNode;

/* Build Huffman code lengths with a hard maximum, via frequency biasing
 * (only used when a natural tree would be too deep). */
static void huff_lengths(const uint32_t *freq, int nsym, uint8_t *len, int maxBits) {
    int ns = 0;
    for (int i = 0; i < nsym; i++) if (freq[i]) ns++;
    if (ns == 0) { memset(len, 0, nsym); return; }
    if (ns == 1) {
        memset(len, 0, nsym);
        for (int i = 0; i < nsym; i++) if (freq[i]) len[i] = 1;
        return;
    }
    HNode nodes[512];
    int heap[512], heapn = 0;
    for (int attempt = 0; attempt < 16; attempt++) {
        uint32_t bias = attempt ? (1u << (attempt - 1)) : 0;
        int next = 0;
        heapn = 0;
        for (int i = 0; i < nsym; i++) if (freq[i]) {
            nodes[next].w = freq[i] + bias;
            nodes[next].a = nodes[next].b = -1;
            nodes[next].sym = i;
            heap[heapn++] = next++;
        }
        /* heapify by weight, then by node index for determinism */
        for (int i = heapn / 2 - 1; i >= 0; i--) {
            int v = heap[i];
            int j = i;
            while (2 * j + 1 < heapn) {
                int c = 2 * j + 1;
                if (c + 1 < heapn && (nodes[heap[c + 1]].w < nodes[heap[c]].w ||
                    (nodes[heap[c + 1]].w == nodes[heap[c]].w && heap[c + 1] < heap[c]))) c++;
                if (nodes[heap[c]].w >= nodes[v].w &&
                    !(nodes[heap[c]].w == nodes[v].w && heap[c] < v)) break;
                heap[j] = heap[c]; j = c;
            }
            heap[j] = v;
        }
#define POP() ({ int r = heap[0]; int x = heap[--heapn]; \
    if (heapn) { int j = 0; while (2*j+1 < heapn) { \
        int c = 2*j+1; \
        if (c+1 < heapn && (nodes[heap[c+1]].w < nodes[heap[c]].w || \
            (nodes[heap[c+1]].w == nodes[heap[c]].w && heap[c+1] < heap[c]))) c++; \
        if (nodes[heap[c]].w >= nodes[x].w && \
            !(nodes[heap[c]].w == nodes[x].w && heap[c] < x)) break; \
        heap[j] = heap[c]; j = c; } heap[j] = x; } r; })
        while (heapn > 1) {
            int a = POP(), b = POP();
            nodes[next].w = nodes[a].w + nodes[b].w;
            nodes[next].a = a; nodes[next].b = b; nodes[next].sym = -1;
            /* push */
            int j = heapn++;
            heap[j] = next;
            while (j > 0) {
                int par = (j - 1) >> 1;
                if (nodes[heap[par]].w <= nodes[heap[j]].w &&
                    !(nodes[heap[par]].w == nodes[heap[j]].w && heap[par] > heap[j])) break;
                int t = heap[par]; heap[par] = heap[j]; heap[j] = t; j = par;
            }
            next++;
        }
#undef POP
        /* compute depths by walking the tree */
        memset(len, 0, nsym);
        int stack[512], depth[512], sp = 0;
        stack[sp] = heap[0]; depth[sp] = 0; sp++;
        int maxd = 0;
        while (sp) {
            sp--;
            int nd = stack[sp], d = depth[sp];
            if (nodes[nd].sym >= 0) {
                len[nodes[nd].sym] = (uint8_t)(d ? d : 1);
                if (d > maxd) maxd = d;
            } else {
                stack[sp] = nodes[nd].a; depth[sp] = d + 1; sp++;
                stack[sp] = nodes[nd].b; depth[sp] = d + 1; sp++;
            }
        }
        if (maxd <= maxBits) return;
    }
    /* fallback: uniform lengths (never expected for n <= 256, maxBits >= 10) */
    memset(len, 0, nsym);
    int k = 1; while ((1 << k) < ns) k++;
    for (int i = 0; i < nsym; i++) if (freq[i]) len[i] = (uint8_t)k;
}

/* Canonical codes are prefix-free when read MSB-first, but our bit writer
 * emits values LSB-first.  Reverse each code once at table-build time so the
 * stream carries canonical codes in MSB-first order. */
static inline uint32_t revbits(uint32_t v, int n) {
    uint32_t r = 0;
    for (int i = 0; i < n; i++) { r = (r << 1) | (v & 1u); v >>= 1; }
    return r;
}

static void huff_enc_init(HuffEnc *h, const uint8_t *len, int nsym) {
    uint16_t count[32] = {0}, next[32] = {0};
    memset(h->code, 0, sizeof(h->code));
    memset(h->len, 0, sizeof(h->len));
    memset(h->packed, 0, sizeof(h->packed));
    int maxb = 0;
    for (int i = 0; i < nsym; i++) if (len[i]) { count[len[i]]++; if (len[i] > maxb) maxb = len[i]; }
    uint32_t code = 0;
    for (int b = 1; b <= maxb; b++) { next[b] = (uint16_t)code; code = (code + count[b]) << 1; }
    for (int s = 0; s < nsym; s++) if (len[s]) {
        uint16_t c = next[len[s]]++;
        h->code[s] = c; h->len[s] = len[s];
        h->packed[s] = ((uint32_t)len[s] << 16) | revbits(c, len[s]);
    }
}

static void huff_dec_init(HuffDec *h, const uint8_t *len, int nsym, int bits) {
    h->bits = bits;
    memset(h->table, 0, sizeof(h->table));
    memset(h->code, 0, sizeof(h->code));
    memset(h->len, 0, sizeof(h->len));
    uint16_t count[32] = {0}, next[32] = {0};
    int maxb = 0;
    for (int i = 0; i < nsym; i++) if (len[i]) { count[len[i]]++; if (len[i] > maxb) maxb = len[i]; }
    uint32_t code = 0;
    for (int b = 1; b <= maxb; b++) { next[b] = (uint16_t)code; code = (code + count[b]) << 1; }
    uint32_t tsize = 1u << bits;
    for (int s = 0; s < nsym; s++) if (len[s] && len[s] <= bits) {
        uint16_t c = next[len[s]]++;
        h->code[s] = c; h->len[s] = len[s];
        uint32_t l = len[s], mask = (1u << l) - 1;
        uint32_t step = 1u << l;
        uint32_t rev = revbits(c, l);
        uint16_t e = (uint16_t)((s << 5) | l);
        for (uint32_t idx = rev & mask; idx < tsize; idx += step) h->table[idx] = e;
    }
}

/* ------------------------------------------------------------------ */
/* bitstream                                                           */
/* ------------------------------------------------------------------ */
typedef struct { uint8_t *p, *end; uint64_t buf; int n; } BitW;
static inline void bw_put(BitW *b, uint32_t v, int n) {
    b->buf |= (uint64_t)v << b->n;
    b->n += n;
    while (b->n >= 8) {
        if (b->p < b->end) *b->p++ = (uint8_t)b->buf;
        b->buf >>= 8; b->n -= 8;
    }
}
static inline void bw_sym(BitW *b, const HuffEnc *h, int s) {
    uint32_t v = h->packed[s];
    bw_put(b, v & 0xffffu, (int)(v >> 16));
}
static void bw_flush(BitW *b) {
    if (b->n > 0) {
        if (b->p < b->end) *b->p++ = (uint8_t)b->buf;
        b->buf = 0; b->n = 0;
    }
}

typedef struct { const uint8_t *p, *lim; uint64_t buf; int n; } BitR;
static inline void br_fill(BitR *b) {
    /* Keep at most 63 bits buffered: load 4 bytes at a time while < 32. */
    while (b->n < 32 && b->p < b->lim) {
        uint64_t v = 0; int k = 0;
        while (k < 4 && b->p < b->lim) { v |= (uint64_t)*b->p++ << (8 * k); k++; }
        b->buf |= v << b->n;
        b->n += 8 * k;
    }
}
static inline uint32_t br_get(BitR *b, int n) {
    if (b->n < n) br_fill(b);
    uint32_t v = (uint32_t)(b->buf & ((1u << n) - 1u));
    b->buf >>= n; b->n -= n;
    return v;
}
static inline int br_sym(BitR *b, const HuffDec *h) {
    if (b->n < h->bits) br_fill(b);
    uint32_t idx = (uint32_t)(b->buf & ((1u << h->bits) - 1u));
    uint16_t e = h->table[idx];
    int len = e & 31;
    b->buf >>= len; b->n -= len;
    return e >> 5;
}

/* ------------------------------------------------------------------ */
/* parse                                                               */
/* ------------------------------------------------------------------ */
typedef struct {
    uint32_t litlen, ml, off;
    uint8_t  code, rep, ctx;
    int8_t   delta;                       /* near-rep delta, or 0 */
} Seq;

typedef struct {
    uint32_t lit[2][256];
    uint32_t ll[NLL], ml[NML], of[256];
    uint64_t nseq;
} Freqs;

static inline int match_len(const uint8_t *a, const uint8_t *b, int max) {
    int i = 0;
    while (i + 8 <= max) {
        uint64_t x = ld64(a + i) ^ ld64(b + i);
        if (x) return i + (__builtin_ctzll(x) >> 3);
        i += 8;
    }
    while (i < max && a[i] == b[i]) i++;
    return i;
}

typedef struct {
    const uint8_t *src;
    size_t n;
    uint32_t *tab;
    int C, HB, hb, minMatch, lazy, reps, insLimit, maxMatch;
    uint32_t repv[MAX_REPS];
} MatchCtx;

static inline void mc_insert(MatchCtx *m, size_t pos) {
#ifdef FLZ_STATS
    st_inserts++;
#endif
    if (pos + 4 > m->n) return;
    uint32_t h;
    if (m->hb == 8) h = hash8(ld64(m->src + pos), m->HB);
    else h = hash4(ld32(m->src + pos), m->HB);
    uint32_t *slot = m->tab + (size_t)h * m->C;
    for (int j = m->C - 1; j > 0; j--) slot[j] = slot[j - 1];
    slot[0] = (uint32_t)pos + 1;
}

/* Repetition-offset-only probe (cheap lazy check). */
static inline int mc_find_reps(MatchCtx *m, size_t pos, uint32_t *off, int *repIdx) {
    const uint8_t *s = m->src;
    int max = (int)(m->n - pos);
    if (max > m->maxMatch) max = m->maxMatch;
    int best = 0;
    uint32_t probe = ld32(s + pos);
    for (int r = 0; r < m->reps; r++) {
#ifdef FLZ_STATS
        st_reps++;
#endif
        uint32_t d = m->repv[r];
        if (d == 0 || d > pos) continue;
        if (ld32(s + pos - d) != probe) continue;
        int lim = max; if ((uint32_t)lim > d) lim = (int)d;
        int l = match_len(s + pos, s + pos - d, lim);
        if (l > best) { best = l; *off = d; *repIdx = r; }
    }
    return best;
}

/* Find longest match at pos; returns length and fills off/rep index. */
static inline int mc_find(MatchCtx *m, size_t pos, uint32_t *off, int *repIdx) {
#ifdef FLZ_STATS
    st_finds++;
#endif
    const uint8_t *s = m->src;
    int max = (int)(m->n - pos);
    if (max > m->maxMatch) max = m->maxMatch;
    int best = 0;
    uint32_t bestOff = 0; int bestRep = -1;
    uint32_t probe = ld32(s + pos);
    /* repeat offsets first */
    for (int r = 0; r < m->reps; r++) {
#ifdef FLZ_STATS
        st_reps++;
#endif
        uint32_t d = m->repv[r];
        if (__builtin_expect(d == 0 || d > pos, 0)) continue;
        if (ld32(s + pos - d) != probe) continue;
        int lim = max; if ((uint32_t)lim > d) lim = (int)d;
        int l = match_len(s + pos, s + pos - d, lim);
        if (l > best) { best = l; bestOff = d; bestRep = r; }
    }
    /* hash candidates; a long repeat match is usually good enough */
    if (best < 24 && pos + 4 <= m->n) {
        uint32_t h = (m->hb == 8) ? hash8(ld64(s + pos), m->HB)
                                  : hash4(ld32(s + pos), m->HB);
        const uint32_t *slot = m->tab + (size_t)h * m->C;
        for (int c = 0; c < m->C; c++) {
#ifdef FLZ_STATS
            st_cands++;
#endif
            uint32_t v = slot[c];
            if (!v) continue;
            size_t q = v - 1;
            if (q >= pos) continue;
            uint32_t d = (uint32_t)(pos - q);
            if (ld32(s + q) != probe) continue;
            int lim = max; if ((uint32_t)lim > d) lim = (int)d;
            int l = match_len(s + pos, s + q, lim);
            if (l > best || (l == best && l > 0 && bestRep >= 0 && d < bestOff)) {
                best = l; bestOff = d; bestRep = -1;
            }
        }
    }
    if (best >= m->minMatch) { *off = bestOff; *repIdx = bestRep; }
    return best;
}

static Seq *parse(const uint8_t *src, size_t n, const FLZParams *p,
                  uint8_t *lits, Freqs *fr, size_t *nlits) {
    init_tables();
    size_t seqCap = n / 2 + 8, ns = 0;
    Seq *seq = (Seq *)malloc(seqCap * sizeof(Seq));
    if (!seq) { g_error = "oom seq"; return NULL; }
    MatchCtx m;
    memset(&m, 0, sizeof(m));
    m.src = src; m.n = n; m.C = p->candidates; m.HB = p->hashBits;
    m.hb = p->hashBytes; m.minMatch = p->minMatch; m.lazy = p->lazy;
    m.reps = p->reps; m.insLimit = p->insLimit; m.maxMatch = p->maxMatch;
    for (int r = 0; r < MAX_REPS; r++) m.repv[r] = (uint32_t)(r ? (1u << (r > 20 ? 20 : r)) : 1u);
    if (m.reps > MAX_REPS) m.reps = MAX_REPS;
    size_t tabSize = ((size_t)1 << m.HB) * (size_t)m.C;
    m.tab = (uint32_t *)calloc(tabSize, sizeof(uint32_t));
    if (!m.tab) { free(seq); g_error = "oom hash"; return NULL; }

    memset(fr, 0, sizeof(*fr));
    size_t ip = 0, litStart = 0, nl = 0;
    int prevMatch = 0;
    while (ip + (size_t)m.minMatch <= n) {
        uint32_t off = 0; int ri = -1;
        int len = mc_find(&m, ip, &off, &ri);
        if (len >= m.minMatch && m.lazy && ip + 1 + (size_t)m.minMatch <= n) {
            uint32_t off2 = 0; int ri2 = -1;
            mc_insert(&m, ip);
            int len2 = (m.lazy == 3) ? mc_find_reps(&m, ip + 1, &off2, &ri2)
                                     : mc_find(&m, ip + 1, &off2, &ri2);
            int thresh = (m.lazy >= 2) ? 1 : 2;
            if (len2 - len >= thresh && len2 >= m.minMatch) {
                /* skip one byte; it stays in the pending literal run and is
                 * appended (once) when the next match is emitted */
                ip++;
                continue;
            }
        }
        if (len >= m.minMatch) {
            if (ns >= seqCap) {
                seqCap *= 2;
                Seq *tmp = (Seq *)realloc(seq, seqCap * sizeof(Seq));
                if (!tmp) { free(seq); free(m.tab); g_error = "oom seq2"; return NULL; }
                seq = tmp;
            }
            Seq *sq = &seq[ns++];
            sq->litlen = (uint32_t)(ip - litStart);
            sq->ml = (uint32_t)len;
            sq->off = off;
            sq->delta = 0;
            sq->code = (uint8_t)of_code(ri >= 0 ? (uint32_t)ri : off, ri >= 0,
                                       m.reps, p->ofExact, p->nearRep);
            if (p->nearRep && ri < 0) {
                int bestK = -1, bestAbs = 17;
                for (int k = 0; k < m.reps && k < 4; k++) {
                    int dd = (int)off - (int)m.repv[k];
                    int ab = dd < 0 ? -dd : dd;
                    if (dd != 0 && dd >= -16 && dd <= 15 && ab < bestAbs) {
                        bestAbs = ab; bestK = k; sq->delta = (int8_t)dd;
                    }
                }
                if (bestK >= 0) sq->code = (uint8_t)(m.reps + bestK);
            }
            sq->rep = (uint8_t)(ri >= 0 ? ri : 255);
            sq->ctx = (uint8_t)(prevMatch ? 1 : 0);
            int ctx = sq->ctx;
            for (size_t k = litStart; k < ip; k++) {
                lits[nl++] = src[k];
                fr->lit[ctx][src[k]]++;
            }
            fr->ll[ll_code(sq->litlen)]++;
            fr->ml[ml_code(sq->ml)]++;
            fr->of[sq->code]++;
            /* update repeat offsets */
            if (ri < 0) {
                for (int r = m.reps - 1; r > 0; r--) m.repv[r] = m.repv[r - 1];
                m.repv[0] = off;
            } else if (ri > 0) {
                uint32_t v = m.repv[ri];
                for (int r = ri; r > 0; r--) m.repv[r] = m.repv[r - 1];
                m.repv[0] = v;
            }
            /* insert positions covered by the match */
            int ins = m.insLimit;
            if (ins > len) ins = len;
            for (int k = 0; k < ins; k++) mc_insert(&m, ip + (size_t)k);
            ip += (size_t)len;
            litStart = ip;
            prevMatch = 1;
        } else {
            mc_insert(&m, ip);
            ip++;
        }
    }
    /* final literal run(s); split long runs so the LL code can represent them */
    while (litStart < n) {
        if (ns >= seqCap) {
            seqCap++;
            Seq *tmp = (Seq *)realloc(seq, seqCap * sizeof(Seq));
            if (!tmp) { free(seq); free(m.tab); g_error = "oom seq3"; return NULL; }
            seq = tmp;
        }
        size_t chunk = n - litStart;
        if (chunk > 8192) chunk = 8192;
        Seq *sq = &seq[ns++];
        sq->litlen = (uint32_t)chunk;
        sq->ml = 0; sq->off = 0; sq->code = 0; sq->rep = 255; sq->delta = 0;
        sq->ctx = (uint8_t)(prevMatch ? 1 : 0);
        int ctx = sq->ctx;
        for (size_t k = litStart; k < litStart + chunk; k++) {
            lits[nl++] = src[k];
            fr->lit[ctx][src[k]]++;
        }
        fr->ll[ll_code(sq->litlen)]++;
        fr->ml[0]++;                       /* ML code 0 = "no match follows" */
        litStart += chunk;
        prevMatch = 0;
    }
    free(m.tab);
    fr->nseq = ns;
    *nlits = nl;
    return seq;
}

/* ------------------------------------------------------------------ */
/* table serialization                                                 */
/* ------------------------------------------------------------------ */
static size_t put_table(uint8_t *p, const uint8_t *len, int nsym) {
    int cnt = 0;
    for (int i = 0; i < nsym; i++) if (len[i]) cnt++;
    p[0] = (uint8_t)cnt; p[1] = (uint8_t)((uint32_t)cnt >> 8); p += 2;  /* 16-bit count */
    for (int i = 0; i < nsym; i++) if (len[i]) { *p++ = (uint8_t)i; *p++ = len[i]; }
    return 2 + 2 * (size_t)cnt;
}
static size_t get_table(const uint8_t *p, uint8_t *len, int nsym, size_t cap) {
    if (cap < 2) return 0;
    int cnt = p[0] | (p[1] << 8); p += 2;
    if ((size_t)cnt * 2 + 2 > cap || cnt > nsym) { g_error = "bad table"; return (size_t)-1; }
    memset(len, 0, nsym);
    for (int i = 0; i < cnt; i++) {
        int sym = *p++, l = *p++;
        if (sym >= nsym || l == 0 || l > 11) { g_error = "bad symbol"; return (size_t)-1; }
        len[sym] = (uint8_t)l;
    }
    return 2 + 2 * (size_t)cnt;
}

/* Per-block tables are delta-encoded against the previous block's table:
 * 0 = unchanged (reuse), 1 = followed by a 16-bit change count and that many
 * (symbol,newlen) pairs.  A newlen of 0 removes the symbol. */
static size_t put_table_delta(uint8_t *p, const uint8_t *len,
                              const uint8_t *prev, int nsym) {
    int cnt = 0;
    for (int i = 0; i < nsym; i++) if (len[i] != prev[i]) cnt++;
    if (cnt == 0) { p[0] = 0; return 1; }
    p[0] = 1;
    st32(p + 1, (uint32_t)cnt);          /* low 16 bits used, high zero */
    p += 3;
    for (int i = 0; i < nsym; i++) if (len[i] != prev[i]) {
        *p++ = (uint8_t)i; *p++ = len[i];
    }
    return 3 + 2 * (size_t)cnt;
}

static size_t get_table_delta(const uint8_t *p, uint8_t *len,
                              const uint8_t *prev, int nsym, size_t cap) {
    if (cap < 1) return 0;
    if (p[0] == 0) { memcpy(len, prev, (size_t)nsym); return 1; }
    if (p[0] != 1 || cap < 3) { g_error = "bad delta table"; return (size_t)-1; }
    int cnt = p[1] | (p[2] << 8); p += 3;
    if ((size_t)cnt * 2 + 3 > cap || cnt > nsym) { g_error = "bad delta count"; return (size_t)-1; }
    memcpy(len, prev, (size_t)nsym);
    for (int i = 0; i < cnt; i++) {
        int sym = *p++, l = *p++;
        if (sym >= nsym || l > 11) { g_error = "bad delta symbol"; return (size_t)-1; }
        len[sym] = (uint8_t)l;
    }
    return 3 + 2 * (size_t)cnt;
}

/* ------------------------------------------------------------------ */
/* public compress                                                     */
/* ------------------------------------------------------------------ */
size_t FLZ_compress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap,
                    const FLZParams *p) {
    g_error = "ok";
#ifdef FLZ_STATS
    st_ll = st_lit = st_ml = st_of = 0;
#endif
    FLZParams local;
    if (!p) { FLZ_defaults(&local); p = &local; }
    if (cap < 32) { g_error = "small buffer"; return 0; }

    uint8_t *lits = (uint8_t *)malloc(BLOCK_SIZE + 1);
    if (!lits) { g_error = "oom lits"; return 0; }

    uint8_t *h = dst;
    memset(h, 0, 10 + TABLE_GAP);
    h[0] = 'F'; h[1] = 'L'; h[2] = 'Z'; h[3] = '2';
    st32(h + 4, (uint32_t)n);
    h[8] = (uint8_t)((p->litCtx ? 1 : 0) | ((p->ofExact & 3) << 1) |
                     ((p->nearRep ? 1 : 0) << 6));
    h[9] = (uint8_t)p->reps;

    /* Body starts after a reserved gap for the three global small tables.
     * The gap is patched in once all blocks have been parsed. */
    uint8_t *body = h + 10 + TABLE_GAP;
    if (body + 64 > dst + cap) { free(lits); g_error = "header space"; return 0; }
    uint8_t *out = body;

    uint8_t prev_l0[256] = {0}, prev_l1[256] = {0};
    HuffEnc ell, eml, eof;              /* global small-table encoders */
    int small_ready = 0;
    size_t pos = 0;

    while (pos < n) {
        size_t blen = n - pos;
        if (blen > BLOCK_SIZE) blen = BLOCK_SIZE;
        size_t nl = 0;
        Freqs fr;
#ifdef FLZ_STATS
        struct timespec tp0, tp1; clock_gettime(CLOCK_MONOTONIC, &tp0);
#endif
        Seq *seq = parse(src + pos, blen, p, lits, &fr, &nl);
#ifdef FLZ_STATS
        clock_gettime(CLOCK_MONOTONIC, &tp1);
        fprintf(stderr, "parse %.3f ms\n",
                (tp1.tv_sec-tp0.tv_sec)*1e3 + (tp1.tv_nsec-tp0.tv_nsec)/1e6);
#endif
        if (!seq) { free(lits); return 0; }

        /* The LL/ML/OF distributions are stationary; freeze them from the
         * first block so a single table set covers the whole stream. */
        if (!small_ready) {
            uint8_t lll[64] = {0}, mml[64] = {0}, ofl[256] = {0};
            huff_lengths(fr.ll, NLL, lll, SMALL_MAXBITS);
            huff_lengths(fr.ml, NML, mml, SMALL_MAXBITS);
            huff_lengths(fr.of, 256, ofl, SMALL_MAXBITS);
            huff_enc_init(&ell, lll, NLL);
            huff_enc_init(&eml, mml, NML);
            huff_enc_init(&eof, ofl, 256);
            small_ready = 1;
        }

        /* Per-block literal tables, delta-coded against the prior block. */
        uint8_t l0[256] = {0}, l1[256] = {0};
        huff_lengths(fr.lit[0], 256, l0, LIT_MAXBITS);
        if (p->litCtx) huff_lengths(fr.lit[1], 256, l1, LIT_MAXBITS);
        out += put_table_delta(out, l0, prev_l0, 256);
        if (p->litCtx) out += put_table_delta(out, l1, prev_l1, 256);
        memcpy(prev_l0, l0, 256);
        if (p->litCtx) memcpy(prev_l1, l1, 256);

        { uint32_t ck=0; for(int i=0;i<256;i++) ck = ck*33u + l0[i];
          fprintf(stderr, "ENC l0ck pos=%zu ck=%08x\\n", pos, ck); }
        HuffEnc eh0, eh1;
        huff_enc_init(&eh0, l0, 256);
        if (p->litCtx) huff_enc_init(&eh1, l1, 256);

        BitW bw = { out, dst + cap, 0, 0 };
        size_t litpos = 0;
        for (uint64_t i = 0; i < fr.nseq; i++) {
            const Seq *s = &seq[i];
            int lc = ll_code(s->litlen);
#ifdef FLZ_STATS
            st_ll += ell.packed[lc] >> 16; st_ll += LL_BITS[lc];
#endif
            bw_sym(&bw, &ell, lc);
            bw_put(&bw, s->litlen - LL_BASE[lc], LL_BITS[lc]);
            const HuffEnc *eh = (p->litCtx && s->ctx) ? &eh1 : &eh0;
            for (uint32_t k = 0; k < s->litlen; k++) {
#ifdef FLZ_STATS
                st_lit += eh->packed[lits[litpos]] >> 16;
#endif
                bw_sym(&bw, eh, lits[litpos++]);
            }
            if (s->ml == 0) {
#ifdef FLZ_STATS
                st_ml += eml.packed[0] >> 16;
#endif
                bw_sym(&bw, &eml, 0);
                continue;
            }
            int mc = ml_code(s->ml);
#ifdef FLZ_STATS
            st_ml += eml.packed[mc] >> 16; st_ml += ML_BITS[mc];
            st_of += eof.packed[s->code] >> 16;
            if (s->rep == 255) st_of += s->delta ? 5 : of_nbits(s->code, p->reps, p->ofExact, p->nearRep);
#endif
            bw_sym(&bw, &eml, mc);
            bw_put(&bw, s->ml - ML_BASE[mc], ML_BITS[mc]);
            bw_sym(&bw, &eof, s->code);
            if (s->rep == 255) {
                if (s->delta) {
                    bw_put(&bw, (uint32_t)(s->delta + 16) & 31u, 5);
                } else {
                    int nb = of_nbits(s->code, p->reps, p->ofExact, p->nearRep);
                    if (nb) bw_put(&bw, (s->off - 1) & ((1u << nb) - 1u), nb);
                }
            }
        }
        { size_t cover=0; for (uint64_t j=0;j<fr.nseq;j++) cover += seq[j].litlen + (seq[j].ml ? seq[j].ml : 0);
          fprintf(stderr, "COVER pos=%zu blen=%zu cover=%zu nseq=%llu\n", pos, blen, cover, (unsigned long long)fr.nseq); }
        { size_t cover = 0; for (uint64_t j = 0; j < fr.nseq; j++)
            cover += seq[j].litlen + (seq[j].ml ? seq[j].ml : 0);
          fprintf(stderr, "COVER pos=%zu blen=%zu cover=%zu nseq=%llu\n",
                  pos, blen, cover, (unsigned long long)fr.nseq); }
        fprintf(stderr, "ENC block pos=%zu blen=%zu nseq=%llu final:", pos, blen, (unsigned long long)fr.nseq);
        for (long j = (long)fr.nseq - 4; j < (long)fr.nseq; j++) if (j >= 0) {
            const Seq *ss = &seq[j];
            fprintf(stderr, " [lit=%u ml=%u code=%u ctx=%u]", ss->litlen, ss->ml, ss->code, ss->ctx);
        }
        fprintf(stderr, "\n");
        { uint8_t *Before = out; size_t tblen = (size_t)(Before - body); (void)tblen;
          bw_flush(&bw);
          fprintf(stderr, "ENCEND pos=%zu stream_bytes=%zu bw_end_delta=%ld\n", pos, (size_t)(bw.p - Before), (long)(bw.p - dst));
        }
        out = bw.p;
        free(seq);
        pos += blen;
    }

    /* Patch the global small tables into the reserved header gap. */
    if (!small_ready) {                 /* n == 0 */
        free(lits);
        memset(h + 10, 0, 5);
        return 10 + 5;
    }
    uint8_t small[TABLE_GAP], *sp = small;
    /* huff_enc_init stored lengths in h->len; read them back. */
    {
        uint8_t lll[64] = {0}, mml[64] = {0}, ofl[256] = {0};
        memcpy(lll, ell.len, NLL);
        memcpy(mml, eml.len, NML);
        memcpy(ofl, eof.len, 256);
        sp += put_table(sp, lll, NLL);
        sp += put_table(sp, mml, NML);
        sp += put_table(sp, ofl, 256);
    }
    size_t small_len = (size_t)(sp - small);
    if (small_len > TABLE_GAP) { g_error = "table gap"; free(lits); return 0; }
    size_t body_len = (size_t)(out - body);
    memmove(h + 10 + small_len, body, body_len);
    memcpy(h + 10, small, small_len);
    free(lits);
    return 10 + small_len + body_len;
}

/* ------------------------------------------------------------------ */
/* public decompress                                                   */
/* ------------------------------------------------------------------ */
size_t FLZ_decompress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    g_error = "ok";
    init_tables();
    if (n < 16 || src[0] != 'F' || src[1] != 'L' || src[2] != 'Z' || src[3] != '2') {
        g_error = "bad magic"; return 0;
    }
    uint32_t raw = (uint32_t)(src[4] | (src[5] << 8) | (src[6] << 16) | ((uint32_t)src[7] << 24));
    if (raw > cap) { g_error = "dst too small"; return 0; }
    int litCtx = src[8] & 1;
    int ofmode = (src[8] >> 1) & 3;
    int nearRep = (src[8] >> 6) & 1;
    int reps = src[9];
    if (reps < 0 || reps > MAX_REPS) { g_error = "bad reps"; return 0; }

    uint8_t *padded = (uint8_t *)malloc(n + 32);
    if (!padded) { g_error = "oom padded"; return 0; }
    memcpy(padded, src, n);
    memset(padded + n, 0, 32);

    uint8_t lll[64] = {0}, mml[64] = {0}, ofl[256] = {0};
    size_t boff = 10, remain = n - 10, r;
    r = get_table(src + boff, lll, NLL, remain); if (r == (size_t)-1) goto fail; boff += r; remain -= r;
    r = get_table(src + boff, mml, NML, remain); if (r == (size_t)-1) goto fail; boff += r; remain -= r;
    r = get_table(src + boff, ofl, 256, remain); if (r == (size_t)-1) goto fail; boff += r; remain -= r;

    HuffDec dll, dml, dof;
    huff_dec_init(&dll, lll, NLL, ST_BITS);
    huff_dec_init(&dml, mml, NML, ST_BITS);
    huff_dec_init(&dof, ofl, 256, ST_BITS);

    uint8_t prev_l0[256] = {0}, prev_l1[256] = {0};
    size_t out = 0;
    while (out < raw) {
        size_t blen = raw - out;
        if (blen > BLOCK_SIZE) blen = BLOCK_SIZE;
        size_t btarget = out + blen;

        fprintf(stderr, "BLOCK start out=%zu boff=%zu blen=%zu\n", out, boff, blen);
        uint8_t l0[256] = {0}, l1[256] = {0};
        r = get_table_delta(src + boff, l0, prev_l0, 256, n - boff);
        if (r == (size_t)-1) goto fail; boff += r;
        if (litCtx) {
            r = get_table_delta(src + boff, l1, prev_l1, 256, n - boff);
            if (r == (size_t)-1) goto fail; boff += r;
        }
        memcpy(prev_l0, l0, 256);
        if (litCtx) memcpy(prev_l1, l1, 256);

        { uint32_t ck=0; for(int i=0;i<256;i++) ck = ck*33u + l0[i];
          fprintf(stderr, "DEC l0ck out=%zu ck=%08x\\n", out, ck); }
        HuffDec dh0, dh1;
        huff_dec_init(&dh0, l0, 256, LT_BITS);
        if (litCtx) huff_dec_init(&dh1, l1, 256, LT_BITS);

        uint8_t *bstart = padded + boff;
        BitR br = { bstart, padded + n + 32, 0, 0 };
        uint32_t repv[MAX_REPS];
        for (int i = 0; i < MAX_REPS; i++)
            repv[i] = (uint32_t)(i ? (1u << (i > 20 ? 20 : i)) : 1u);
        int ctx = 0;                       /* reset at every block edge */

        while (out < btarget) {
            int lc = br_sym(&br, &dll);
            if (lc >= NLL) { g_error = "bad LL"; goto fail; }
            uint32_t litlen = LL_BASE[lc] + br_get(&br, LL_BITS[lc]);
            if (litlen > btarget - out) { g_error = "lit overflow"; goto fail; }
            const HuffDec *lt = (litCtx && ctx) ? &dh1 : &dh0;
            for (uint32_t k = 0; k < litlen; k++) dst[out++] = (uint8_t)br_sym(&br, lt);
            /* The encoder always emits an ML symbol (0 for a terminal
             * literal-only sequence).  Consume it so block bit accounting
             * stays exact across block boundaries. */
            int mc = br_sym(&br, &dml);
            if (out + 200 >= btarget && out < btarget) fprintf(stderr, "  tail out=%zu btarget=%zu litlen=%u mc=%d\n", out, btarget, litlen, mc);
            if (mc >= NML) { g_error = "bad ML"; goto fail; }
            if (mc == 0) {
                if (litlen == 0) { g_error = "empty sequence"; goto fail; }
                ctx = 0; continue;         /* literal-only sequence */
            }
            uint32_t ml = ML_BASE[mc] + br_get(&br, ML_BITS[mc]);
            if (ml == 0 || ml > btarget - out) { g_error = "ml overflow"; goto fail; }
            int code = br_sym(&br, &dof);
            uint32_t d;
            if (code < reps) {
                d = repv[code];
                uint32_t v = d;
                for (int i = code; i > 0; i--) repv[i] = repv[i - 1];
                repv[0] = v;
            } else if (nearRep && code < reps + 4) {
                uint32_t v = br_get(&br, 5);
                int k = code - reps;
                int nd = (int)repv[k] + (int)v - 16;
                d = nd > 0 ? (uint32_t)nd : 1;
                for (int i = reps - 1; i > 0; i--) repv[i] = repv[i - 1];
                repv[0] = d;
            } else {
                int shift = nearRep ? 4 : 0;
                if (code < reps + shift + of_base(ofmode)) {
                    int nb = of_nbits(code, reps, ofmode, nearRep);
                    uint32_t v = br_get(&br, nb);
                    if (ofmode == 1) d = (uint32_t)(code - reps - shift + 1);
                    else d = ((uint32_t)(code - reps - shift) << (ofmode == 2 ? 2 : 3)) + v + 1;
                    for (int i = reps - 1; i > 0; i--) repv[i] = repv[i - 1];
                    repv[0] = d;
                } else {
                    int nb = code - reps - shift - of_base(ofmode);
                    if (nb < 0 || nb > 31) { g_error = "bad OF"; goto fail; }
                    uint32_t v = br_get(&br, nb);
                    d = (1u << nb) + v + 1;
                    for (int i = reps - 1; i > 0; i--) repv[i] = repv[i - 1];
                    repv[0] = d;
                }
            }
            if (d == 0 || d > out) { g_error = "bad distance"; goto fail; }
            for (uint32_t k = 0; k < ml; k++) dst[out + k] = dst[out + k - d];
            out += ml;
            ctx = 1;
        }
        /* advance past this block's byte-aligned bitstream */
        size_t bits = (size_t)(br.p - bstart) * 8 - (size_t)br.n;
        fprintf(stderr, "BLOCK end out=%zu bits=%zu boff_before=%zu boff_after=%zu\n", out, bits, boff, boff + (bits+7)/8);
        boff += (bits + 7) / 8;
        if (boff > n) { g_error = "stream overrun"; goto fail; }
    }
    free(padded);
    return out;
fail:
    fprintf(stderr, "FAIL at out=%zu boff=%zu err=%s\n", out, boff, g_error);
    free(padded);
    return out;
}

