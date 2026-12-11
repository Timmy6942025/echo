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
#ifdef FLZ_ADLIT
#include "adlit.h"
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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
    p->accel = 0;
    p->overlap = 0;
}

size_t FLZ_compressBound(size_t n) { return n + 4096; }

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

/* Precomputed bucket codes for the common (short) lengths.  Generated from
 * LL_BASE/ML_BASE by run-length expansion; the table covers 0..1023, which
 * includes virtually all literal runs and match lengths in practice.  Longer
 * values fall back to the original scan below. */
#define R2(x)   x, x
#define R4(x)   R2(x), R2(x)
#define R8(x)   R4(x), R4(x)
#define R16(x)  R8(x), R8(x)
#define R32(x)  R16(x), R16(x)
#define R64(x)  R32(x), R32(x)
#define R128(x) R64(x), R64(x)
#define R256(x) R128(x), R128(x)
#define LT_SIZE 1024
static const uint8_t LL_CODE[LT_SIZE] = {
     0, 1, 2, 3, 4, 5, 6, 7, 8, 9,10,11,12,13,14,15,
     R2(16),R2(17),R2(18),R2(19), R4(20),R4(21), R8(22),R8(23),
     R16(24), R32(25),R32(26), R64(27),R64(28),
     R128(29),R128(30), R256(31),R256(32)
};
static const uint8_t ML_CODE[LT_SIZE] = {
     R4(1), 2,3,4,5,6,7, R2(8),R2(9),R2(10),
     R4(11),R4(12), R8(13),R8(14),R8(15), R16(16),
     R32(17),R32(18), R64(19),R64(20), R128(21),R128(22),
     R256(23),R256(24)
};
#undef R2
#undef R4
#undef R8
#undef R16
#undef R32
#undef R64
#undef R128
#undef R256

/* Table lookup for the hot path, original scan as a fallback for rare long
 * lengths.  Semantics are byte-for-byte identical to the old linear scans. */
static inline int ll_code(uint32_t l) {
    if (l < LT_SIZE) return LL_CODE[l];
    if (l >= LL_BASE[NLL]) return NLL - 1;
    for (int i = 0; i < NLL; i++) if (l < LL_BASE[i + 1]) return i;
    return NLL - 1;
}
static inline int ml_code(uint32_t l) {
    if (l < LT_SIZE) return ML_CODE[l];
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
/* Only the reversed canonical code and its length are needed at encode time;
 * they are held in one word so bw_sym() needs a single load.  The old code[]
 * and len[] mirrors were write-only and are gone. */
typedef struct {
    uint32_t packed[256];                 /* (len<<16)|revbits(code,len) */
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
    /* Binary search over bias levels instead of linear retry: depth is
     * monotonically non-increasing with bias, so log2(16)=4 builds suffice. */
    int alo = 0, ahi = 16;
    while (alo < ahi) {
        int attempt = (alo + ahi) >> 1;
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
/* POP stays defined */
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
        if (maxd <= maxBits) { ahi = attempt; }
        else { alo = attempt + 1; }
    }
    /* final build at the found bias level */
    {
        uint32_t bias = alo ? (1u << (alo - 1)) : 0;
        int next = 0; heapn = 0;
        for (int i = 0; i < nsym; i++) if (freq[i]) {
            nodes[next].w = freq[i] + bias;
            nodes[next].a = nodes[next].b = -1;
            nodes[next].sym = i;
            heap[heapn++] = next++;
        }
        for (int i = heapn/2-1; i>=0; i--) { /* heapify */
            int v=heap[i],j=i;
            while(2*j+1<heapn){int c=2*j+1;
              if(c+1<heapn&&(nodes[heap[c+1]].w<nodes[heap[c]].w||(nodes[heap[c+1]].w==nodes[heap[c]].w&&heap[c+1]<heap[c])))c++;
              if(nodes[heap[c]].w>=nodes[v].w&&!(nodes[heap[c]].w==nodes[v].w&&heap[c]<v))break;
              heap[j]=heap[c];j=c;}heap[j]=v;}
        while (heapn > 1) {
            int a = POP(), b = POP();
            nodes[next].w = nodes[a].w + nodes[b].w;
            nodes[next].a = a; nodes[next].b = b; nodes[next].sym = -1;
            int j = heapn++;
            heap[j] = next;
            while (j > 0) { int par = (j-1)>>1;
              if (nodes[heap[par]].w <= nodes[heap[j]].w &&
                  !(nodes[heap[par]].w == nodes[heap[j]].w && heap[par] > heap[j])) break;
              int t=heap[par];heap[par]=heap[j];heap[j]=t;j=par; }
            next++;
        }
        memset(len, 0, nsym);
        int stack[512], depth[512], sp2 = 0;
        stack[sp2] = heap[0]; depth[sp2] = 0; sp2++;
        while (sp2) { sp2--; int nd = stack[sp2], d = depth[sp2];
          if (nodes[nd].sym >= 0) len[nodes[nd].sym] = (uint8_t)(d ? d : 1);
          else { stack[sp2]=nodes[nd].a; depth[sp2]=d+1; sp2++;
                 stack[sp2]=nodes[nd].b; depth[sp2]=d+1; sp2++; }
        }
        return;
    }
    /* fallback: uniform lengths (never expected for n <= 256, maxBits >= 10) */
    memset(len, 0, nsym);
    int k = 1; while ((1 << k) < ns) k++;
    for (int i = 0; i < nsym; i++) if (freq[i]) len[i] = (uint8_t)k;
#undef POP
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
    memset(h->packed, 0, sizeof(h->packed));
    int maxb = 0;
    for (int i = 0; i < nsym; i++) if (len[i]) { count[len[i]]++; if (len[i] > maxb) maxb = len[i]; }
    uint32_t code = 0;
    for (int b = 1; b <= maxb; b++) { next[b] = (uint16_t)code; code = (code + count[b]) << 1; }
    for (int s = 0; s < nsym; s++) if (len[s]) {
        uint16_t c = next[len[s]]++;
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
/* Store 4 buffered bytes with a single 32-bit write when space allows.
 * The slow path degrades to the original byte-at-a-time behaviour (dropping
 * bytes once p == end), so output bytes are identical in every case. */
static inline void bw_store32(BitW *b, uint32_t v) {
    uint8_t *p = b->p;
    if (__builtin_expect(p + 4 <= b->end, 1)) {
        st32(p, v);
        b->p = p + 4;
    } else {
        for (int k = 0; k < 4; k++) {
            if (p < b->end) *p++ = (uint8_t)v;
            v >>= 8;
        }
        b->p = p;
    }
}
/* Flush whole 32-bit words instead of single bytes.  After a put the buffer
 * holds <32 bits (we drain whenever it reaches 32), and the largest single
 * put is 18 extra bits, so one 32-bit drain always suffices. */
static inline void bw_put(BitW *b, uint32_t v, int n) {
    uint64_t buf = b->buf | ((uint64_t)v << b->n);
    int nb = b->n + n;
    if (nb >= 32) {
        bw_store32(b, (uint32_t)buf);
        buf >>= 32; nb -= 32;
    }
    b->buf = buf; b->n = nb;
}
static inline void bw_sym(BitW *b, const HuffEnc *h, int s) {
    uint32_t v = h->packed[s];
    bw_put(b, v & 0xffffu, (int)(v >> 16));
}
static void bw_flush(BitW *b) {
    int n = b->n;
    if (n > 0) {
        uint64_t buf = b->buf;
        uint8_t *p = b->p;
        do {
            if (p < b->end) *p++ = (uint8_t)buf;
            buf >>= 8; n -= 8;
        } while (n > 0);
        b->buf = 0; b->n = 0; b->p = p;
    }
}

typedef struct { const uint8_t *p, *lim; uint64_t buf; int n; } BitR;
static inline void br_fill(BitR *b) {
    /* One 32-bit load instead of four byte loads in the common case. */
    while (b->n < 32 && b->p + 4 <= b->lim) {
        uint32_t v = ld32(b->p); b->p += 4;
        b->buf |= (uint64_t)v << b->n;
        b->n += 32;
    }
    while (b->n < 32 && b->p < b->lim) {
        b->buf |= (uint64_t)*b->p++ << b->n;
        b->n += 8;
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
    int8_t   delta;
} Seq;

/* Structure-of-arrays token container for cache-friendly parse/entropy. */
typedef struct {
    uint32_t *ll, *ml, *of;
    uint8_t  *code, *rep, *ctx;
    int8_t   *delta;
    size_t n;
} SeqSoA;
static void soa_free(SeqSoA *t) {
    free(t->ll); free(t->ml); free(t->of);
    free(t->code); free(t->rep); free(t->ctx); free(t->delta);
    memset(t, 0, sizeof(*t));
}
static int soa_alloc(SeqSoA *t, size_t cap) {
    memset(t, 0, sizeof(*t));
    t->ll = malloc(cap*4); t->ml = malloc(cap*4); t->of = malloc(cap*4);
    t->code = malloc(cap); t->rep = malloc(cap); t->ctx = malloc(cap); t->delta = malloc(cap);
    return t->ll && t->ml && t->of && t->code && t->rep && t->ctx && t->delta;
}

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
    uint32_t *tab8;
    int C, HB, hb, minMatch, lazy, reps, insLimit, maxMatch, accel;
    int overlap, ofmode;
    uint32_t repv[MAX_REPS];
} MatchCtx;

static inline void mc_insert(MatchCtx *m, size_t pos) {
#ifdef FLZ_STATS
    st_inserts++;
#endif
    if (pos + 4 > m->n) return;
    uint32_t p4 = ld32(m->src + pos);
    uint32_t h4 = hash4(p4, m->HB);
    m->tab[h4] = (uint32_t)pos + 1;
    if (m->C > 1 && pos + 8 <= m->n) {
        uint32_t h8 = (uint32_t)(hash8(ld64(m->src + pos), m->HB));
        m->tab8[h8] = (uint32_t)pos + 1;
    }
}

/* Insert variants for the hot match-emit loop, where the "second table
 * exists" test is loop-invariant and is unswitched by the caller. */
static inline void mc_insert4(MatchCtx *m, size_t pos) {
    if (pos + 4 > m->n) return;
    uint32_t p4 = ld32(m->src + pos);
    m->tab[hash4(p4, m->HB)] = (uint32_t)pos + 1;
}
static inline void mc_insert8(MatchCtx *m, size_t pos) {
    if (pos + 4 > m->n) return;
    if (pos + 8 <= m->n) {
        /* one 8-byte load feeds both hashes (the 4-byte hash is its low word) */
        uint64_t p8 = ld64(m->src + pos);
        m->tab[hash4((uint32_t)p8, m->HB)] = (uint32_t)pos + 1;
        m->tab8[(uint32_t)hash8(p8, m->HB)] = (uint32_t)pos + 1;
    } else {
        uint32_t p4 = ld32(m->src + pos);
        m->tab[hash4(p4, m->HB)] = (uint32_t)pos + 1;
    }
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
        int lim = max; if (!m->overlap && (uint32_t)lim > d) lim = (int)d;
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
        int lim = max; if (!m->overlap && (uint32_t)lim > d) lim = (int)d;
        int l = match_len(s + pos, s + pos - d, lim);
        if (l > best) { best = l; bestOff = d; bestRep = r; }
    }
    /* hash candidates; a long repeat match is usually good enough.
     * The candidate list has exactly two slots (tab and tab8), so the
     * loop's true maximum trip count is 2 and it is peeled by hand:
     * tab first, then tab8 only when a second table exists and the
     * position is long enough to index it.  The body is identical for
     * both slots; v == 0 needs no special case because q = v-1 then
     * fails the q < pos test. */
    int capOff = !m->overlap;
    if (best < 24 && pos + 4 <= m->n) {
        uint32_t h = (m->hb == 8) ? hash8(ld64(s + pos), m->HB)
                                  : hash4(ld32(s + pos), m->HB);
#define FLZ_TRY_CAND(vv) do { \
            uint32_t v_ = (vv); \
            if (v_) { \
                size_t q = v_ - 1; \
                if (q < pos) { \
                    uint32_t d = (uint32_t)(pos - q); \
                    /* Plain offset 1 is unencodable in offset mode 0:
                     * buckets b=0 covers offsets 1..2 with 0 extra bits,
                     * and the decoder maps that code to offset 2.  The
                     * legacy len<=offset cap made offset-1 matches
                     * impossible to form, hiding this; with overlap on
                     * they must be skipped as plain candidates
                     * (repeat-encoded offset 1 remains valid). */ \
                    if (ld32(s + q) == probe && !(m->overlap && !m->ofmode && d == 1)) { \
                        int lim = max; if (capOff && (uint32_t)lim > d) lim = (int)d; \
                        int l = match_len(s + pos, s + q, lim); \
                        if (l > best || (l == best && l > 0 && bestRep >= 0 && d < bestOff)) { \
                            best = l; bestOff = d; bestRep = -1; \
                        } \
                    } \
                } \
            } \
        } while (0)
#ifdef FLZ_STATS
        st_cands += (m->C > 1 && pos + 8 <= m->n) ? 2 : 1;
#endif
        FLZ_TRY_CAND(m->tab[h]);
        if (m->C > 1 && pos + 8 <= m->n)
            FLZ_TRY_CAND(m->tab8[(uint32_t)hash8(ld64(s + pos), m->HB)]);
#undef FLZ_TRY_CAND
    }
    if (best >= m->minMatch) { *off = bestOff; *repIdx = bestRep; }
    return best;
}

/* Inlined single-candidate match finder for greedy/single-hash profiles. */
static inline int find_fast(uint32_t *tab, const uint8_t *s, size_t n,
                            size_t ip, uint32_t *off, int reps, uint32_t *repv,
                            int maxMatch, int overlap, int ofmode) {
    uint32_t p4 = ld32(s + ip);
    uint32_t h = hash4(p4, 13);  /* caller ensures HB=13 for this path */
    uint32_t v = tab[h];
    tab[h] = (uint32_t)ip + 1;
    int best = 0; uint32_t bestOff = 0;
    int max = (int)(n - ip); if (max > maxMatch) max = maxMatch;
    for (int r = 0; r < reps; r++) {
        uint32_t d = repv[r];
        if (__builtin_expect(!d || d > ip, 0)) continue;
        if (ld32(s + ip - d) != p4) continue;
        int lim = max; if (!overlap && (uint32_t)lim > d) lim = (int)d;
        int l = match_len(s + ip, s + ip - d, lim);
        if (l > best) { best = l; bestOff = d; }
    }
    if (best < 24 && v && v - 1 < ip && ld32(s + v - 1) == p4) {
        uint32_t d = (uint32_t)(ip - (v - 1));
        if (overlap && !ofmode && d == 1) { /* plain d=1 unencodable in mode 0 */ }
        else {
        int lim = max; if (!overlap && (uint32_t)lim > d) lim = (int)d;
        int l = match_len(s + ip, s + v - 1, lim);
        if (l > best) { best = l; bestOff = d; }
        }
    }
    if (best >= 4) *off = bestOff;
    return best;
}

static Seq *parse(const uint8_t *src, size_t n, const FLZParams *p,
                  uint8_t *lits, Freqs *fr, size_t *nlits, SeqSoA *soa) {
    init_tables();
    /* A sequence covers at least MINMATCH bytes, so n/4 is a safe upper
     * bound; text typically needs ~n/12. Start smaller to cut RSS. */
    size_t seqCap = n / 4 + 8, ns = 0;
    if (!soa_alloc(soa, seqCap)) { g_error = "oom soa"; return NULL; }
    MatchCtx m;
    memset(&m, 0, sizeof(m));
    m.src = src; m.n = n; m.C = p->candidates; m.HB = p->hashBits;
    m.hb = p->hashBytes; m.minMatch = p->minMatch; m.lazy = p->lazy;
    m.reps = p->reps; m.insLimit = p->insLimit; m.maxMatch = p->maxMatch;
    m.overlap = p->overlap; m.ofmode = p->ofExact;
    for (int r = 0; r < MAX_REPS; r++) m.repv[r] = (uint32_t)(r ? (1u << (r > 20 ? 20 : r)) : 1u);
    if (m.reps > MAX_REPS) m.reps = MAX_REPS;
    /* Both tables are indexed by an HB-bit hash; the extra factor of C was
     * vestigial and only wasted zeroed memory. */
    size_t tabSize = (size_t)1 << m.HB;
    m.tab = (uint32_t *)calloc(tabSize, sizeof(uint32_t));
    /* The second table is only probed when candidates > 1; skipping its
     * allocation saves 64 KB of zeroed RSS for the common fast profiles. */
    m.tab8 = (m.C > 1) ? (uint32_t *)calloc(tabSize, sizeof(uint32_t)) : NULL;
    if (!m.tab || (m.C > 1 && !m.tab8)) { soa_free(soa); g_error = "oom hash"; return NULL; }

    memset(fr, 0, sizeof(*fr));
    size_t ip = 0, litStart = 0, nl = 0;
    int prevMatch = 0;
    while (ip + (size_t)m.minMatch <= n) {
        uint32_t off = 0; int ri = -1;
        int len;
        if (m.C == 1 && m.HB == 13 && !m.lazy && !m.accel) {
            len = find_fast(m.tab, src, n, ip, &off, m.reps, m.repv, m.maxMatch, m.overlap, m.ofmode);
            if (len >= m.minMatch) {
                ri = -1;
                for (int r = 0; r < m.reps; r++) if (m.repv[r] == off) { ri = r; break; }
            }
        } else
            len = mc_find(&m, ip, &off, &ri);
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
        if (len >= m.minMatch && !(m.overlap && !p->ofExact && ri < 0 && off == 1)) {
            /* Split overlong pending literal runs into literal-only
             * sequences: a single seq's litlen must stay below
             * LL_BASE[NLL] (the top LL code saturates there and the
             * extra-bits write would truncate, corrupting the stream). */
            while (ip - litStart > LL_BASE[NLL] - 1) {
                size_t chunk = LL_BASE[NLL] - 1;
                if (ns >= seqCap) { g_error="seq overflow"; soa_free(soa); free(m.tab); free(m.tab8); return NULL; }
                size_t q = ns++;
                soa->ll[q] = (uint32_t)chunk;
                soa->ml[q] = 0; soa->of[q] = 0; soa->code[q] = 0; soa->rep[q] = 255; soa->delta[q] = 0;
                soa->ctx[q] = (uint8_t)(prevMatch ? 1 : 0);
                int ctx = soa->ctx[q];
                for (size_t k = litStart; k < litStart + chunk; k++) {
                    lits[nl++] = src[k];
                    fr->lit[p->litCtx ? ctx : 0][src[k]]++;
                }
                fr->ll[ll_code(soa->ll[q])]++;
                fr->ml[0]++;            /* ML code 0 = "no match follows" */
                litStart += chunk;
                prevMatch = 0;
            }
            if (ns >= seqCap) { g_error="seq overflow"; soa_free(soa); free(m.tab); free(m.tab8); return NULL; }
            size_t q = ns++;
            soa->ll[q] = (uint32_t)(ip - litStart);
            soa->ml[q] = (uint32_t)len;
            soa->of[q] = off;
            soa->delta[q] = 0;
            uint8_t code_ = (uint8_t)of_code(ri >= 0 ? (uint32_t)ri : off, ri >= 0,
                                       m.reps, p->ofExact, p->nearRep);
            if (p->nearRep && ri < 0) {
                int bestK = -1, bestAbs = 17;
                for (int k = 0; k < m.reps && k < 4; k++) {
                    int dd = (int)off - (int)m.repv[k];
                    int ab = dd < 0 ? -dd : dd;
                    if (dd != 0 && dd >= -16 && dd <= 15 && ab < bestAbs) {
                        bestAbs = ab; bestK = k; soa->delta[q] = (int8_t)dd;
                    }
                }
                if (bestK >= 0) code_ = (uint8_t)(m.reps + bestK);
            }
            soa->code[q] = code_;
            soa->rep[q] = (uint8_t)(ri >= 0 ? ri : 255);
            soa->ctx[q] = (uint8_t)(prevMatch ? 1 : 0);
            int ctx = soa->ctx[q];
            for (size_t k = litStart; k < ip; k++) {
                lits[nl++] = src[k];
                fr->lit[p->litCtx ? ctx : 0][src[k]]++;
            }
            fr->ll[ll_code(soa->ll[q])]++;
            fr->ml[ml_code(soa->ml[q])]++;
            fr->of[code_]++;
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
            if (m.C > 1) {
                for (int k = 0; k < ins; k++) mc_insert8(&m, ip + (size_t)k);
            } else {
                for (int k = 0; k < ins; k++) mc_insert4(&m, ip + (size_t)k);
            }
            ip += (size_t)len;
            if (m.accel && len < 16) {
                size_t skip = (size_t)(len >> 2);
                if (skip > (size_t)m.accel) skip = (size_t)m.accel;
                while (skip-- && ip < n) { mc_insert(&m, ip); ip++; }
            }
            litStart = ip;
            prevMatch = 1;
        } else {
            mc_insert(&m, ip);
            ip++;
        }
    }
    /* final literal run(s); split long runs so the LL code can represent them */
    while (litStart < n) {
        size_t chunk = n - litStart;
        if (chunk > 8192) chunk = 8192;
        if (ns >= seqCap) { g_error="overflow"; soa_free(soa); return NULL; }
        size_t q = ns++;
        soa->ll[q] = (uint32_t)chunk;
        soa->ml[q] = 0; soa->of[q] = 0; soa->code[q] = 0; soa->rep[q] = 255; soa->delta[q] = 0;
        soa->ctx[q] = (uint8_t)(prevMatch ? 1 : 0);
        int ctx = soa->ctx[q];
        for (size_t k = litStart; k < litStart + chunk; k++) {
            lits[nl++] = src[k];
            fr->lit[p->litCtx ? ctx : 0][src[k]]++;
        }
        fr->ll[ll_code(soa->ll[q])]++;
        fr->ml[0]++;                       /* ML code 0 = "no match follows" */
        litStart += chunk;
        prevMatch = 0;
    }
    free(m.tab); free(m.tab8);
    soa->n = ns;
    fr->nseq = ns;
    *nlits = nl;
    return (Seq*)soa;  /* opaque caller: use soa->n */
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
    uint8_t *lits = (uint8_t *)malloc(n + 1);
    if (!lits) { g_error = "oom lits"; return 0; }
    size_t nl = 0;
    Freqs fr;
#ifdef FLZ_STATS
    struct timespec tp0, tp1; clock_gettime(CLOCK_MONOTONIC, &tp0);
#endif
    SeqSoA soa;
    Seq *seq = parse(src, n, p, lits, &fr, &nl, &soa);
#ifdef FLZ_STATS
    clock_gettime(CLOCK_MONOTONIC, &tp1);
    fprintf(stderr, "parse %.3f ms\n", (tp1.tv_sec-tp0.tv_sec)*1e3 + (tp1.tv_nsec-tp0.tv_nsec)/1e6);
#endif
    if (!seq) { free(lits); return 0; }

    uint8_t l0[256] = {0}, l1[256] = {0}, lll[64] = {0}, mml[64] = {0}, ofl[256] = {0};
    huff_lengths(fr.lit[0], 256, l0, LIT_MAXBITS);
    if (p->litCtx) huff_lengths(fr.lit[1], 256, l1, LIT_MAXBITS);
    huff_lengths(fr.ll, NLL, lll, SMALL_MAXBITS);
    huff_lengths(fr.ml, NML, mml, SMALL_MAXBITS);
    huff_lengths(fr.of, 256, ofl, SMALL_MAXBITS);

    HuffEnc eh0, eh1, ell, eml, eof;
    huff_enc_init(&eh0, l0, 256);
    huff_enc_init(&eh1, l1, 256);
    huff_enc_init(&ell, lll, NLL);
    huff_enc_init(&eml, mml, NML);
    huff_enc_init(&eof, ofl, 256);

    uint8_t *h = dst;
    memset(h, 0, 16);
    h[0] = 'F'; h[1] = 'L'; h[2] = 'Z'; h[3] = '1';
    st32(h + 4, (uint32_t)n);
    h[8] = (uint8_t)((p->litCtx ? 1 : 0) | ((p->ofExact & 3) << 1) | ((p->nearRep ? 1 : 0) << 6));
#ifdef FLZ_ADLIT
    h[9] = (uint8_t)(p->reps | 0x80);   /* bit 7 = adaptive literals */
#else
    h[9] = (uint8_t)p->reps;
#endif
    uint8_t *q = h + 10;
#ifdef FLZ_ADLIT
    q += 8;   /* reserve 8 bytes: adlen(4) + nl(4) */
#endif
    if (q + 4096 > dst + cap) { soa_free(&soa); free(lits); g_error = "header space"; return 0; }
    q += put_table(q, l0, 256);
    if (p->litCtx) q += put_table(q, l1, 256);
    q += put_table(q, lll, NLL);
    q += put_table(q, mml, NML);
    q += put_table(q, ofl, 256);

#ifdef FLZ_ADLIT
    /* Adaptive literal stream: encode all literals into a scratch buffer,
     * append after Huffman tables, record length in header. */
    size_t adcap = nl + nl / 4 + 256;   /* adaptive coder can expand incompressible data */
    uint8_t *adbuf = malloc(adcap);
    size_t adlen = adlit_encode(lits, nl, adbuf, adcap);
    st32(h + 10, (uint32_t)adlen);
    st32(h + 14, (uint32_t)nl);
    if (q + adlen > dst + cap) { free(adbuf); soa_free(&soa); free(lits); return 0; }
    memcpy(q, adbuf, adlen); q += adlen; free(adbuf);
    size_t litpos = 0;
#endif
    BitW bw = { q, dst + cap, 0, 0 };
#ifndef FLZ_ADLIT
    size_t litpos = 0;
#endif
    for (uint64_t i = 0; i < fr.nseq; i++) {
        uint32_t litlen = soa.ll[i];
        uint32_t mlen_  = soa.ml[i];
        uint32_t off_   = soa.of[i];
        uint8_t  ec     = soa.code[i];
        uint8_t  rp     = soa.rep[i];
        int8_t   dl     = soa.delta[i];
        int lc = ll_code(litlen);
#ifdef FLZ_STATS
        st_ll += ell.packed[lc] >> 16; st_ll += LL_BITS[lc];
#endif
        bw_sym(&bw, &ell, lc);
        bw_put(&bw, litlen - LL_BASE[lc], LL_BITS[lc]);
        const HuffEnc *eh = (p->litCtx && soa.ctx[i]) ? &eh1 : &eh0;
        for (uint32_t k = 0; k < litlen; k++) {
#ifdef FLZ_STATS
            st_lit += eh->packed[lits[litpos]] >> 16;
#endif
#ifdef FLZ_ADLIT
            (void)eh; litpos++;
#else
            bw_sym(&bw, eh, lits[litpos++]);
#endif
        }
        if (mlen_ == 0) {
#ifdef FLZ_STATS
            st_ml += eml.packed[0] >> 16;
#endif
            bw_sym(&bw, &eml, 0);
            continue;
        }
        int mc = ml_code(mlen_);
#ifdef FLZ_STATS
        st_ml += eml.packed[mc] >> 16; st_ml += ML_BITS[mc];
        st_of += eof.packed[ec] >> 16;
        if (rp == 255) st_of += dl ? 5 : of_nbits(ec, p->reps, p->ofExact, p->nearRep);
#endif
        bw_sym(&bw, &eml, mc);
        bw_put(&bw, mlen_ - ML_BASE[mc], ML_BITS[mc]);
        bw_sym(&bw, &eof, ec);
        if (rp == 255) {
            if (dl) {
                bw_put(&bw, (uint32_t)(dl + 16) & 31u, 5);
            } else {
                int nb = of_nbits(ec, p->reps, p->ofExact, p->nearRep);
                if (nb) bw_put(&bw, (off_ - 1) & ((1u << nb) - 1u), nb);
            }
        }
    }
    bw_flush(&bw);
#ifdef FLZ_STATS
    { struct timespec tp2; clock_gettime(CLOCK_MONOTONIC, &tp2);
      fprintf(stderr, "entropy %.3f ms\n", (tp2.tv_sec-tp1.tv_sec)*1e3 + (tp2.tv_nsec-tp1.tv_nsec)/1e6); }
#endif
    size_t cs = (size_t)(bw.p - dst);
    soa_free(&soa);
    free(lits);
    return cs;
}

/* ------------------------------------------------------------------ */
/* public decompress                                                   */
/* ------------------------------------------------------------------ */
size_t FLZ_decompress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    g_error = "ok";
    init_tables();
    if (n < 16 || src[0] != 'F' || src[1] != 'L' || src[2] != 'Z' || src[3] != '1') {
        g_error = "bad magic"; return 0;
    }
    uint32_t raw = (uint32_t)(src[4] | (src[5] << 8) | (src[6] << 16) | ((uint32_t)src[7] << 24));
    if (raw > cap) { g_error = "dst too small"; return 0; }
    int litCtx = src[8] & 1;
#ifdef FLZ_ADLIT
    int adlit = src[9] & 0x80;
#endif
    int reps = src[9] & 0x7F;
    if (reps < 0 || reps > MAX_REPS) { g_error = "bad reps"; return 0; }
    uint8_t *padded = (uint8_t *)malloc(n + 32);
    if (!padded) { g_error = "oom padded"; return 0; }
    memcpy(padded, src, n);
    memset(padded + n, 0, 32);

    uint8_t l0[256] = {0}, l1[256] = {0}, lll[64] = {0}, mml[64] = {0}, ofl[256] = {0};
    int ofmode = (src[8] >> 1) & 3;
    int nearRep = (src[8] >> 6) & 1;
    const uint8_t *q = src + 10;
#ifdef FLZ_ADLIT
    uint32_t nl = 0;
    uint32_t adlen = 0;
    if (adlit) {
        adlen = (uint32_t)(q[0] | (q[1] << 8) | (q[2] << 16) | ((uint32_t)q[3] << 24));
        nl = (uint32_t)(q[4] | (q[5] << 8) | (q[6] << 16) | ((uint32_t)q[7] << 24));
        q += 8;
    }
#endif
    size_t remain = n - 10;
    size_t r;
    r = get_table(q, l0, 256, remain); if (r == (size_t)-1) goto fail; q += r; remain -= r;
    if (litCtx) { r = get_table(q, l1, 256, remain); if (r == (size_t)-1) goto fail; q += r; remain -= r; }
    r = get_table(q, lll, NLL, remain); if (r == (size_t)-1) goto fail; q += r; remain -= r;
    r = get_table(q, mml, NML, remain); if (r == (size_t)-1) goto fail; q += r; remain -= r;
    r = get_table(q, ofl, 256, remain); if (r == (size_t)-1) goto fail; q += r; remain -= r;

    HuffDec dh0, dh1, dll, dml, dof;
    huff_dec_init(&dh0, l0, 256, LT_BITS);
    if (litCtx) huff_dec_init(&dh1, l1, 256, LT_BITS);
    huff_dec_init(&dll, lll, NLL, ST_BITS);
    huff_dec_init(&dml, mml, NML, ST_BITS);
    huff_dec_init(&dof, ofl, 256, ST_BITS);

#ifdef FLZ_ADLIT
    /* Decode the adaptive literal stream into a scratch buffer. */
    uint8_t *lits = NULL; size_t litpos = 0;
    if (adlit) {
        lits = malloc(raw + 8);
        if (!lits) goto fail;
        if (nl > raw || adlen > remain || adlit_decode(q, adlen, lits, nl) != nl) { free(lits); goto fail; }
        q += adlen; remain -= adlen;
    }
#endif
    BitR br = { padded + (q - src), padded + n + 32, 0, 0 };
    uint32_t repv[MAX_REPS];
    for (int i = 0; i < MAX_REPS; i++) repv[i] = (uint32_t)(i ? (1u << (i > 20 ? 20 : i)) : 1u);
    size_t out = 0;
    int ctx = 0;                           /* 1 if previous token was a match */
    while (out < raw) {
        int lc = br_sym(&br, &dll);
        if (lc >= NLL) { g_error = "bad LL"; goto fail; }
        uint32_t litlen = LL_BASE[lc] + br_get(&br, LL_BITS[lc]);
        if (litlen > raw - out) { g_error = "lit overflow"; goto fail; }
        const HuffDec *lt = (litCtx && ctx) ? &dh1 : &dh0;
#ifdef FLZ_ADLIT
        if (adlit) {
            if (litpos + litlen > raw) { free(lits); goto fail; }
            memcpy(dst + out, lits + litpos, litlen); litpos += litlen; out += litlen;
        } else
#endif
        for (uint32_t k = 0; k < litlen; k++) dst[out++] = (uint8_t)br_sym(&br, lt);
        if (out == raw) break;
        int mc = br_sym(&br, &dml);
        if (mc >= NML) { g_error = "bad ML"; goto fail; }
        if (mc == 0) {
            if (litlen == 0) { g_error = "empty sequence"; goto fail; }
            ctx = 0; continue;                 /* literal-only sequence */
        }
        uint32_t ml = ML_BASE[mc] + br_get(&br, ML_BITS[mc]);
        if (ml == 0 || ml > raw - out) { g_error = "ml overflow"; goto fail; }
        int code = br_sym(&br, &dof);
        uint32_t d;
        if (code < reps) {
            d = repv[code];
            uint32_t v = d;
            for (int r = code; r > 0; r--) repv[r] = repv[r - 1];
            repv[0] = v;
        } else if (nearRep && code < reps + 4) {
            uint32_t v = br_get(&br, 5);
            int k = code - reps;
            int nd = (int)repv[k] + (int)v - 16;
            d = nd > 0 ? (uint32_t)nd : 1;
            for (int r = reps - 1; r > 0; r--) repv[r] = repv[r - 1];
            repv[0] = d;
        } else {
            int shift = nearRep ? 4 : 0;
            if (code < reps + shift + of_base(ofmode)) {
                int nb = of_nbits(code, reps, ofmode, nearRep);
                uint32_t v = br_get(&br, nb);
                if (ofmode == 1) d = (uint32_t)(code - reps - shift + 1);
                else d = ((uint32_t)(code - reps - shift) << (ofmode == 2 ? 2 : 3)) + v + 1;
                for (int r = reps - 1; r > 0; r--) repv[r] = repv[r - 1];
                repv[0] = d;
            } else {
                int nb = code - reps - shift - of_base(ofmode);
                if (nb < 0 || nb > 31) { g_error = "bad OF"; goto fail; }
                uint32_t v = br_get(&br, nb);
                d = (1u << nb) + v + 1;
                for (int r = reps - 1; r > 0; r--) repv[r] = repv[r - 1];
                repv[0] = d;
            }
        }
        if (d == 0 || d > out) {
            g_error = "bad distance"; goto fail;
        }
        {
            uint8_t *op = dst + out;
            const uint8_t *mp = op - d;
            if (d >= 8) {
                uint32_t k = 0;
                while (k + 8 <= ml) {
                    uint64_t v; memcpy(&v, mp + k, 8); memcpy(op + k, &v, 8);
                    k += 8;
                }
                while (k < ml) op[k] = mp[k], k++;
            } else if (d == 1) {
                memset(op, mp[0], ml);
            } else {
                for (uint32_t k = 0; k < ml; k++) op[k] = mp[k];
            }
        }
        out += ml;
        ctx = 1;
    }
    free(padded);
#ifdef FLZ_ADLIT
    free(lits);
#endif
    return out;
fail:
    free(padded);
    return 0;
}
