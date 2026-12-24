#include <stdio.h>
/* ZF1 lab prototype (see zfast.h).  Adapted building blocks: the
 * canonical-Huffman length builder / bit io below mirror fastlz.c's
 * (same codebase); the parse is an always-probe single-candidate
 * finder (hash4 + hash8 tables + 4 reps, reps-only lazy probe,
 * tail-only inserts) feeding a sequence store; LL/ML/OF symbols are
 * rANS-coded (freq scale 2^12, magic-reciprocal division with a
 * verified fallback) with extra bits in a separate forward stream. */
#include "zfast.h"
#include "zf5.h"
#if defined(__GNUC__) && !defined(__clang__)
#define ZF_NO_COALESCE __attribute__((optimize("no-tree-coalesce-vars")))
#else
#define ZF_NO_COALESCE
#endif
#include <stdlib.h>
#ifndef ZF_BEAT2
#define ZF_BEAT2 1
#endif
#ifndef ZF_SRCEND
#define ZF_SRCEND 1
#endif
#ifndef ZF_PEEL8
#define ZF_PEEL8 1
#endif
#ifndef ZF_LAZYEXIT2
#define ZF_LAZYEXIT2 1
#endif
#ifndef ZF_LAZYEXIT2_REPS
#define ZF_LAZYEXIT2_REPS 0
#endif
#ifndef ZF_DEFERC8
#define ZF_DEFERC8 1
#endif
#include <string.h>
#include <stdatomic.h>

static _Thread_local const char *g_zf_error = "ok";
const char *ZF_error(void) { return g_zf_error; }

#ifndef ZF_HB4
#define ZF_HB4 13
#endif
#ifndef ZF_HB8
#define ZF_HB8 14
#endif
#define ZF_MINMATCH 4
#define ZF_MAXSYM 64
#define RANS_SCALE 12
#ifndef ZF_PACKDEC
#define ZF_PACKDEC 0
#endif
#define RANS_L (1u << 24)
#define LIT_MAXBITS 11
#define LT_BITS 11
#define ZNLL 61
#define ZNML 52
#define ZNOF 33

typedef struct { uint32_t ll, ml, off; } ZSeq;

static inline uint32_t ld32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static inline uint64_t ld64(const uint8_t *p) { uint64_t v; memcpy(&v, p, 8); return v; }
static inline void st32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static inline uint32_t hash4f(uint32_t v, int bits) { return (v * 2654435761u) >> (32 - bits); }
static inline uint32_t hash8f(uint64_t v, int bits) {
    return (uint32_t)((v * 0x9E3779B185EBCA87ull) >> (64 - bits));
}
#ifndef ZF_MLENFAST
#define ZF_MLENFAST 1
#endif
#ifndef ZF_MLEN4
#define ZF_MLEN4 0
#endif
#ifndef ZF_MLEN4TAIL
#define ZF_MLEN4TAIL 1
#endif
static __attribute__((always_inline)) inline int mlen_cap(const uint8_t *a, const uint8_t *b, int max, int cap) {
    int lim = max < cap ? max : cap;
    int i = 0;
#if ZF_MLEN4
    /* Every call site has verified a[0..4) == b[0..4) (ld32 == p4). */
    if (lim <= 4) return lim;
    i = 4;
#endif
    while (i + 8 <= lim) {
        uint64_t x = ld64(a + i) ^ ld64(b + i);
        if (x) return i + (int)(__builtin_ctzll(x) >> 3);
        i += 8;
    }
#if ZF_MLENFAST
    if (i < lim && lim >= 8) {
        uint64_t x = ld64(a + lim - 8) ^ ld64(b + lim - 8);
        if (!x) return lim;
        return (lim - 8) + (int)(__builtin_ctzll(x) >> 3);
    }
#endif
#if ZF_MLEN4TAIL
    /* Byte tail is reached only when lim < 8 (the chunk loop and
     * the MLENFAST last-chunk path both need lim >= 8, and the
     * latter always returns), i.e. with i == 0.  Every call site
     * has verified a[0..4) == b[0..4) (ld32 == p4/p41), so the
     * first 4 bytes need no re-check. */
    if (i == 0) i = lim < 4 ? lim : 4;
#endif
    while (i < lim && a[i] == b[i]) i++;
    return i;
}
#ifndef ZF_FIRST8
#define ZF_FIRST8 0
#endif
/* mlen_cap with the candidate's first 8 bytes already loaded (b0);
 * identical results to mlen_cap when b0 == ld64(b). */
static inline int mlen_capb(const uint8_t *a, const uint8_t *b, int max, int cap, uint64_t b0) {
    int lim = max < cap ? max : cap;
    int i = 0;
    if (lim >= 8) {
        uint64_t x = ld64(a) ^ b0;
        if (x) return (int)(__builtin_ctzll(x) >> 3);
        i = 8;
        while (i + 8 <= lim) {
            uint64_t x2 = ld64(a + i) ^ ld64(b + i);
            if (x2) return i + (int)(__builtin_ctzll(x2) >> 3);
            i += 8;
        }
    }
#if ZF_MLENFAST
    if (i < lim && lim >= 8) {
        uint64_t x = ld64(a + lim - 8) ^ ld64(b + lim - 8);
        if (!x) return lim;
        return (lim - 8) + (int)(__builtin_ctzll(x) >> 3);
    }
#endif
    while (i < lim && a[i] == b[i]) i++;
    return i;
}
static inline int mlen_at(const uint8_t *a, const uint8_t *b, int max) {
    int i = 0;
    while (i + 8 <= max) {
        uint64_t x = ld64(a + i) ^ ld64(b + i);
        if (x) return i + (int)(__builtin_ctzll(x) >> 3);
        i += 8;
    }
    while (i < max && a[i] == b[i]) i++;
    return i;
}

/* ---- canonical Huffman (adapted from fastlz.c) ---- */
typedef struct { uint32_t packed[256]; } HuffEnc;
typedef struct {
    uint16_t table[1 << LT_BITS];
    int bits;
} HuffDec;
typedef struct { uint32_t w; int a, b, sym; } HNode;

static void huff_lengths_ws(const uint32_t *freq, int nsym, uint8_t *len, int maxBits,
                            HNode *nodes, int *heap, int *stack, int *depth) {
    int ns = 0;
    for (int i = 0; i < nsym; i++) if (freq[i]) ns++;
    if (ns == 0) { memset(len, 0, nsym); return; }
    if (ns == 1) {
        memset(len, 0, nsym);
        for (int i = 0; i < nsym; i++) if (freq[i]) len[i] = 1;
        return;
    }
    int heapn = 0;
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
        int sp = 0;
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
        int sp2 = 0;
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


static void huff_lengths(const uint32_t *freq, int nsym, uint8_t *len, int maxBits) {
    HNode nodes[512];
    int heap[512], stack[512], depth[512];
    huff_lengths_ws(freq, nsym, len, maxBits, nodes, heap, stack, depth);
}

static void huff_lengths_big(const uint32_t *freq, int nsym, uint8_t *len, int maxBits) {
    int ns = 0;
    for (int i = 0; i < nsym; i++) if (freq[i]) ns++;
    if (ns <= 1) {
        huff_lengths_ws(freq, nsym, len, maxBits, NULL, NULL, NULL, NULL);
        return;
    }
    HNode *nodes = (HNode *)malloc((size_t)(2 * ns) * sizeof(HNode));
    int *heap = (int *)malloc((size_t)ns * sizeof(int));
    int *stack = (int *)malloc((size_t)(2 * ns) * sizeof(int));
    int *depth = (int *)malloc((size_t)(2 * ns) * sizeof(int));
    if (!nodes || !heap || !stack || !depth) {
        free(nodes); free(heap); free(stack); free(depth);
        memset(len, 0, (size_t)nsym);
        return;
    }
    huff_lengths_ws(freq, nsym, len, maxBits, nodes, heap, stack, depth);
    free(nodes); free(heap); free(stack); free(depth);
}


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
/* Canonical codes (not bit-reversed) for the backward ZF5 stream: the
 * decoder reads the code bits MSB-first from the top of its window. */
static void huff_enc_init_canon(HuffEnc *h, const uint8_t *len, int nsym) {
    uint16_t count[32] = {0}, next[32] = {0};
    memset(h->packed, 0, sizeof(h->packed));
    int maxb = 0;
    for (int i = 0; i < nsym; i++) if (len[i]) { count[len[i]]++; if (len[i] > maxb) maxb = len[i]; }
    uint32_t code = 0;
    for (int b = 1; b <= maxb; b++) { next[b] = (uint16_t)code; code = (code + count[b]) << 1; }
    for (int s = 0; s < nsym; s++) if (len[s]) {
        uint16_t c = next[len[s]]++;
        h->packed[s] = ((uint32_t)len[s] << 16) | c;
    }
}
static void huff_dec_init(HuffDec *h, const uint8_t *len, int nsym, int bits) {
    h->bits = bits;
    memset(h->table, 0, sizeof(h->table));
    uint16_t count[32] = {0}, next[32] = {0};
    int maxb = 0;
    for (int i = 0; i < nsym; i++) if (len[i]) { count[len[i]]++; if (len[i] > maxb) maxb = len[i]; }
    uint32_t code = 0;
    for (int b = 1; b <= maxb; b++) { next[b] = (uint16_t)code; code = (code + count[b]) << 1; }
    uint32_t tsize = 1u << bits;
    for (int s = 0; s < nsym; s++) if (len[s] && len[s] <= bits) {
        uint16_t c = next[len[s]]++;
        uint32_t l = len[s], mask = (1u << l) - 1;
        uint32_t step = 1u << l;
        uint32_t rev = revbits(c, l);
        uint16_t e = (uint16_t)((s << 5) | l);
        for (uint32_t idx = rev & mask; idx < tsize; idx += step) h->table[idx] = e;
    }
}

/* ZF5 backward-stream Huffman table: the decoder reads the code bits from
 * the top of the 11-bit index, so each code fills a contiguous block. */
static void huff_dec_init_rev(uint16_t *table, const uint8_t *len, int nsym, int bits) {
    uint16_t count[32] = {0}, next[32] = {0};
    int maxb = 0;
    uint64_t kraft = 0;
    for (int i = 0; i < nsym; i++) if (len[i]) {
        if (len[i] > bits) { kraft = 0; break; }
        count[len[i]]++; if (len[i] > maxb) maxb = len[i];
        kraft += 1ull << (bits - len[i]);
    }
    if (kraft != (1ull << bits))
        for (uint32_t k = 0; k < (1u << bits); k++) table[k] = 0x001Fu;
    uint32_t code = 0;
    for (int b = 1; b <= maxb; b++) { next[b] = (uint16_t)code; code = (code + count[b]) << 1; }
    for (int s = 0; s < nsym; s++) if (len[s] && len[s] <= bits) {
        uint16_t c = next[len[s]]++;
        uint32_t l = len[s];
        uint32_t start = (uint32_t)c << (bits - l);
        uint32_t n = 1u << (bits - l);
        uint16_t e = (uint16_t)((s << 5) | l);
        for (uint32_t k = 0; k < n; k++) table[start + k] = e;
    }
}

/* Sequence-symbol table: entry = (extraBits << 10) | (sym << 4) | len.
 * len fits in 4 bits (max 11), sym in 6 bits (<= 60), extra in 5 bits. */
static void huff_dec_init_seq(uint16_t *table, const uint8_t *len, const uint8_t *extra,
                              int nsym, int bits) {
    uint16_t count[32] = {0}, next[32] = {0};
    int maxb = 0;
    uint64_t kraft = 0;
    for (int i = 0; i < nsym; i++) if (len[i]) {
        if (len[i] > bits) { kraft = 0; break; }
        count[len[i]]++; if (len[i] > maxb) maxb = len[i];
        kraft += 1ull << (bits - len[i]);
    }
    if (kraft != (1ull << bits))
        for (uint32_t k = 0; k < (1u << bits); k++) table[k] = 0x000Fu;
    uint32_t code = 0;
    for (int b = 1; b <= maxb; b++) { next[b] = (uint16_t)code; code = (code + count[b]) << 1; }
    for (int s = 0; s < nsym; s++) if (len[s] && len[s] <= bits) {
        uint16_t c = next[len[s]]++;
        uint32_t l = len[s];
        uint32_t start = (uint32_t)c << (bits - l);
        uint32_t n = 1u << (bits - l);
        uint16_t e = (uint16_t)((extra[s] << 10) | (s << 4) | l);
        for (uint32_t k = 0; k < n; k++) table[start + k] = e;
    }
}

/* Joint (LL, ML) Huffman table: 12-bit index, entry = (ml << 10) | (ll << 4) | len.
 * len fits in 4 bits (max 12), ll in 6 bits (<= 60), ml in 6 bits (<= 51). */
#define JT_BITS 12
#define ZNPAIR (ZNLL * ZNML)
typedef struct { uint32_t packed[ZNPAIR]; } HuffEncBig;
static void huff_enc_init_canon_big(HuffEncBig *h, const uint8_t *len, int nsym) {
    uint16_t count[32] = {0}, next[32] = {0};
    memset(h->packed, 0, sizeof(h->packed));
    int maxb = 0;
    for (int i = 0; i < nsym; i++) if (len[i]) { count[len[i]]++; if (len[i] > maxb) maxb = len[i]; }
    uint32_t code = 0;
    for (int b = 1; b <= maxb; b++) { next[b] = (uint16_t)code; code = (code + count[b]) << 1; }
    for (int s = 0; s < nsym; s++) if (len[s]) {
        uint16_t c = next[len[s]]++;
        h->packed[s] = ((uint32_t)len[s] << 16) | c;
    }
}
static int huff_dec_init_joint(uint16_t *tab, const uint8_t *len, int nsym, int bits) {
    uint16_t count[32] = {0}, next[32] = {0};
    int maxb = 0;
    uint64_t kraft = 0;
    for (int i = 0; i < nsym; i++) if (len[i]) {
        if (len[i] > bits) return -1;
        count[len[i]]++;
        if (len[i] > maxb) maxb = len[i];
        kraft += 1ull << (bits - len[i]);
    }
    if (kraft > (1ull << bits)) return -1;
    if (kraft != (1ull << bits))
        for (uint32_t k = 0; k < (1u << bits); k++) tab[k] = 0x000Fu;
    uint32_t code = 0;
    for (int b = 1; b <= maxb; b++) { next[b] = (uint16_t)code; code = (code + count[b]) << 1; }
    for (int s = 0; s < nsym; s++) if (len[s]) {
        uint16_t c = next[len[s]]++;
        uint32_t l = len[s];
        uint32_t start = (uint32_t)c << (bits - l);
        uint32_t n = 1u << (bits - l);
        uint32_t ll = (uint32_t)s / ZNML, ml = (uint32_t)s % ZNML;
        uint16_t e = (uint16_t)((ml << 10) | (ll << 4) | l);
        for (uint32_t k = 0; k < n; k++) tab[start + k] = e;
    }
    return 0;
}

/* ---- bit writer / reader (adapted from fastlz.c) ---- */
typedef struct { uint8_t *p, *end; uint64_t buf; int n; } BitW;
static inline void bw_put(BitW *b, uint32_t v, int n) {
    if (!n) return;
    b->buf |= (uint64_t)v << b->n;
    b->n += n;
    if (b->n >= 32) {
        if (b->p + 4 <= b->end) { st32(b->p, (uint32_t)b->buf); b->p += 4; }
        else { for (int k = 0; k < 4 && b->p < b->end; k++) *b->p++ = (uint8_t)(b->buf >> (8 * k)); }
        b->buf >>= 32; b->n -= 32;
    }
}
static inline void bw_sym(BitW *b, const HuffEnc *h, int s) {
    uint32_t v = h->packed[s];
    bw_put(b, v & 0xffffu, (int)(v >> 16));
}
static void bw_flush(BitW *b) {
    while (b->n > 0) {
        if (b->p < b->end) *b->p++ = (uint8_t)b->buf;
        b->buf >>= 8; b->n -= 8;
    }
}
typedef struct { const uint8_t *p, *lim; uint64_t buf; int n; } BitR;
static inline void br_fill(BitR *b) {
    while (b->n < 32 && b->p + 4 <= b->lim) {
        b->buf |= (uint64_t)ld32(b->p) << b->n; b->p += 4; b->n += 32;
    }
    while (b->n < 32 && b->p < b->lim) { b->buf |= (uint64_t)*b->p++ << b->n; b->n += 8; }
}
static inline uint32_t br_get(BitR *b, int n) {
    if (!n) return 0;
    if (b->n < n) br_fill(b);
    uint32_t v = (uint32_t)(b->buf & ((n == 32) ? 0xFFFFFFFFu : ((1u << n) - 1u)));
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

/* ---- extra-bit symbol coding: sym = highbit(v)+1 (v=0 -> sym 0) ---- */
static inline int sym_of(uint32_t v) { return v ? 32 - __builtin_clz(v) : 0; }
static inline int sym_bits(int s) { return s ? s - 1 : 0; }
static inline uint32_t sym_base(int s) { return s ? (1u << (s - 1)) : 0; }

/* ---- geared LL/ML tables (copied from fastlz.c) ---- */
static const uint32_t ZLL_BASE[ZNLL + 1] = {
    0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,
    16,18,20,22,24,28,32,40,48,64,96,128,192,256,384,512,768,
    1024,1536,2048,3072,4096,6144,8192,12288,16384,24576,32768,
    49152,65536,98304,131072,262144,524288,
    1048576,2097152,4194304,8388608,16777216,33554432,67108864,
    134217728,268435456,536870912,1073741824,2147483648u
};
static const uint32_t ZML_BASE[ZNML + 1] = {
    0,3,4,5,6,7,8,9,10,12,14,16,20,24,32,40,
    48,64,96,128,192,256,384,512,768,1024,1536,2048,3072,4096,
    6144,8192,12288,16384,24576,32768,49152,
    65536,131072,262144,524288,1048576,2097152,4194304,8388608,
    16777216,33554432,67108864,134217728,268435456,536870912,
    1073741824,2147483648u
};
static uint8_t ZLL_BITS[ZNLL], ZML_BITS[ZNML];
static const uint64_t ztab[ZNLL + ZNML] = {
    0x0000000000ull, 0x0000000001ull, 0x0000000002ull, 0x0000000003ull,
    0x0000000004ull, 0x0000000005ull, 0x0000000006ull, 0x0000000007ull,
    0x0000000008ull, 0x0000000009ull, 0x000000000aull, 0x000000000bull,
    0x000000000cull, 0x000000000dull, 0x000000000eull, 0x000000000full,
    0x0100000010ull, 0x0100000012ull, 0x0100000014ull, 0x0100000016ull,
    0x0200000018ull, 0x020000001cull, 0x0300000020ull, 0x0300000028ull,
    0x0400000030ull, 0x0500000040ull, 0x0500000060ull, 0x0600000080ull,
    0x06000000c0ull, 0x0700000100ull, 0x0700000180ull, 0x0800000200ull,
    0x0800000300ull, 0x0900000400ull, 0x0900000600ull, 0x0a00000800ull,
    0x0a00000c00ull, 0x0b00001000ull, 0x0b00001800ull, 0x0c00002000ull,
    0x0c00003000ull, 0x0d00004000ull, 0x0d00006000ull, 0x0e00008000ull,
    0x0e0000c000ull, 0x0f00010000ull, 0x0f00018000ull, 0x1100020000ull,
    0x1200040000ull, 0x1300080000ull, 0x1400100000ull, 0x1500200000ull,
    0x1600400000ull, 0x1700800000ull, 0x1801000000ull, 0x1902000000ull,
    0x1a04000000ull, 0x1b08000000ull, 0x1c10000000ull, 0x1d20000000ull,
    0x1e40000000ull,
    0x0200000000ull, 0x0000000003ull, 0x0000000004ull,
    0x0000000005ull, 0x0000000006ull, 0x0000000007ull, 0x0000000008ull,
    0x0000000009ull, 0x010000000aull, 0x010000000cull, 0x010000000eull,
    0x0200000010ull, 0x0200000014ull, 0x0300000018ull, 0x0300000020ull,
    0x0300000028ull, 0x0400000030ull, 0x0500000040ull, 0x0500000060ull,
    0x0600000080ull, 0x06000000c0ull, 0x0700000100ull, 0x0700000180ull,
    0x0800000200ull, 0x0800000300ull, 0x0900000400ull, 0x0900000600ull,
    0x0a00000800ull, 0x0a00000c00ull, 0x0b00001000ull, 0x0b00001800ull,
    0x0c00002000ull, 0x0c00003000ull, 0x0d00004000ull, 0x0d00006000ull,
    0x0e00008000ull, 0x0e0000c000ull, 0x1000010000ull, 0x1100020000ull,
    0x1200040000ull, 0x1300080000ull, 0x1400100000ull, 0x1500200000ull,
    0x1600400000ull, 0x1700800000ull, 0x1801000000ull, 0x1902000000ull,
    0x1a04000000ull, 0x1b08000000ull, 0x1c10000000ull, 0x1d20000000ull,
    0x1e40000000ull,
};
static int zll_sym_scan(uint32_t l) {
    if (l >= ZLL_BASE[ZNLL]) return ZNLL - 1;
    for (int i = 0; i < ZNLL; i++) if (l < ZLL_BASE[i + 1]) return i;
    return ZNLL - 1;
}
static int zml_sym_scan(uint32_t l) {
    if (l >= ZML_BASE[ZNML]) return ZNML - 1;
    for (int i = 1; i < ZNML; i++) if (l < ZML_BASE[i + 1]) return i;
    return ZNML - 1;
}
static uint8_t zll_lut_[1024], zml_lut_[1024];
static inline int zll_sym(uint32_t l) {
    return l < 1024 ? zll_lut_[l] : zll_sym_scan(l);
}
static inline int zml_sym(uint32_t l) {
    return l < 1024 ? zml_lut_[l] : zml_sym_scan(l);
}
static void zf_init_tables(void) {
    static _Atomic int state = 0;   /* 0 = uninit, 1 = filling, 2 = done */
    if (atomic_load_explicit(&state, memory_order_acquire) == 2) return;
    int expected = 0;
    if (atomic_compare_exchange_strong_explicit(&state, &expected, 1,
            memory_order_acq_rel, memory_order_acquire)) {
        for (int i = 0; i < ZNLL; i++) {
            uint32_t lo = ZLL_BASE[i], hi = ZLL_BASE[i + 1];
            if (lo >= 1024) break;
            if (hi > 1024) hi = 1024;
            for (uint32_t v = lo; v < hi; v++) zll_lut_[v] = (uint8_t)i;
        }
        for (uint32_t v = 0; v < 4 && v < 1024; v++) zml_lut_[v] = 1;
        for (int i = 2; i < ZNML; i++) {
            uint32_t lo = ZML_BASE[i], hi = ZML_BASE[i + 1];
            if (lo >= 1024) break;
            if (hi > 1024) hi = 1024;
            for (uint32_t v = lo; v < hi; v++) zml_lut_[v] = (uint8_t)i;
        }
        for (int i = 0; i < ZNLL; i++) { uint32_t d = ZLL_BASE[i+1]-ZLL_BASE[i]; int b=0; while ((1u<<b)<d) b++; ZLL_BITS[i]=(uint8_t)b; }
        for (int i = 0; i < ZNML; i++) { uint32_t d = ZML_BASE[i+1]-ZML_BASE[i]; int b=0; while ((1u<<b)<d) b++; ZML_BITS[i]=(uint8_t)b; }
        atomic_store_explicit(&state, 2, memory_order_release);
    } else {
        while (atomic_load_explicit(&state, memory_order_acquire) != 2) { }
    }
}
void ZF_init(void) { zf_init_tables(); }

/* ---- rANS ---- */
typedef struct {
    uint16_t freq[ZF_MAXSYM];
    uint16_t cum[ZF_MAXSYM];
    uint64_t inv[ZF_MAXSYM];
    uint8_t symof[1 << RANS_SCALE];
#if ZF_PACKDEC
    uint16_t freqslot[1 << RANS_SCALE];
    uint16_t cumslot[1 << RANS_SCALE];
    uint32_t packtab[1 << RANS_SCALE];
#endif
} RansTab;

static void rans_build(RansTab *t, const uint32_t *counts, int nsym) {
    memset(t, 0, sizeof(*t));
    uint64_t tot = 0;
    for (int i = 0; i < nsym; i++) tot += counts[i];
    const uint32_t T = 1u << RANS_SCALE;
    if (!tot) { t->freq[0] = (uint16_t)T; }
    else {
        uint32_t sum = 0;
        int big = 0;
        for (int i = 0; i < nsym; i++) if (counts[i]) {
            uint32_t f = (uint32_t)(((uint64_t)counts[i] * T) / tot);
            if (!f) f = 1;
            t->freq[i] = (uint16_t)f;
            sum += f;
            if (counts[i] > counts[big]) big = i;
        }
        /* adjust to exactly T on the most frequent symbol */
        if ((int32_t)sum < (int32_t)T) t->freq[big] += (uint16_t)(T - sum);
        else if (sum > T) t->freq[big] -= (uint16_t)(sum - T);
    }
    uint32_t c = 0;
    for (int i = 0; i < nsym; i++) {
        t->cum[i] = (uint16_t)c;
        uint32_t f = t->freq[i];
        if (f) t->inv[i] = (uint64_t)(((unsigned __int128)1 << 32) / f);
        for (uint32_t k = 0; k < f; k++) t->symof[c + k] = (uint8_t)i;
        c += f;
    }
#if ZF_PACKDEC
    for (uint32_t slot = 0; slot < (1u << RANS_SCALE); slot++) {
        uint32_t sy = t->symof[slot];
        t->freqslot[slot] = t->freq[sy];
        t->cumslot[slot] = t->cum[sy];
        t->packtab[slot] = sy | ((uint32_t)t->freq[sy] << 6) | ((uint32_t)t->cum[sy] << 19);
    }
#endif
}

static inline uint32_t div_magic(uint32_t x, uint32_t f, uint64_t inv) {
    /* inv = floor(2^32/f): q never exceeds x/f, and is at most one low. */
    uint32_t q = (uint32_t)(((uint64_t)x * inv) >> 32);
    uint32_t r = x - q * f;
    if (__builtin_expect(r >= f, 0)) q++;
    return q;
}

/* Encode syms[0..count) in reverse.  Emitted bytes are returned in
 * forward decode order (collected then reversed).  Returns final state. */
static void rans_encode2(const RansTab *t, const uint8_t *syms, size_t count,
                         uint8_t *out, size_t *outlen,
                         uint32_t *state0, uint32_t *state1) {
    uint32_t x[2] = {RANS_L, RANS_L};
    uint8_t *bp = out;
    for (size_t i = count; i-- > 0;) {
        int p = (int)(i & 1);
        uint32_t s = syms[i];
        uint32_t f = t->freq[s];
        uint64_t thresh = (uint64_t)f << 20;
        uint32_t xv = x[p];
        while ((uint64_t)xv >= thresh) { *bp++ = (uint8_t)xv; xv >>= 8; }
        uint32_t q = div_magic(xv, f, t->inv[s]);
        uint32_t r = xv - q * f;
        x[p] = (q << RANS_SCALE) + r + t->cum[s];
    }
    size_t m = (size_t)(bp - out);
    for (size_t i = 0; i < m / 2; i++) { uint8_t tmp = out[i]; out[i] = out[m - 1 - i]; out[m - 1 - i] = tmp; }
    *outlen = m;
    *state0 = x[0];
    *state1 = x[1];
}

static uint32_t rans_encode(const RansTab *t, const uint8_t *syms, size_t count,
                            uint8_t *out, size_t *outlen) {
    uint32_t x = RANS_L;
    uint8_t *bp = out;
    for (size_t i = count; i-- > 0;) {
        uint32_t s = syms[i];
        uint32_t f = t->freq[s];
        uint64_t thresh = (uint64_t)f << 20;
        while ((uint64_t)x >= thresh) { *bp++ = (uint8_t)x; x >>= 8; }
        uint32_t q = div_magic(x, f, t->inv[s]);
        uint32_t r = x - q * f;
        x = (q << RANS_SCALE) + r + t->cum[s];
    }
    size_t m = (size_t)(bp - out);
    for (size_t i = 0; i < m / 2; i++) { uint8_t tmp = out[i]; out[i] = out[m - 1 - i]; out[m - 1 - i] = tmp; }
    *outlen = m;
    return x;
}

typedef struct {
    const uint8_t *p, *lim;
    uint32_t x;
} RansDec;
static inline void rans_dec_init(RansDec *d, const uint8_t *p, size_t len, uint32_t x) {
    d->p = p; d->lim = p + len; d->x = x;
}
static inline int rans_decode(RansDec *d, const RansTab *t) {
    uint32_t x = d->x;
    uint32_t slot = x & ((1u << RANS_SCALE) - 1u);
    uint32_t s = t->symof[slot];
    x = (uint32_t)t->freq[s] * (x >> RANS_SCALE) + (slot - t->cum[s]);
    while (x < RANS_L) {
        x = (x << 8) | (d->p < d->lim ? *d->p++ : 0);
    }
    d->x = x;
    return (int)s;
}

/* ---- tANS (FSE-style) tables for ZF4 ----
 * Same normalized frequency tables as rANS (renormalized to L = 2^ZT_LBITS),
 * but decode is a single data-independent table lookup:
 * entry = sym | nb<<6 | base<<11.
 * The state transition is  u' = base(u) + read(nb(u))  and the inverse
 * encode table maps (sym, u') -> u so the encoder (which runs over the
 * sequence store in reverse) can emit nb(u) bits per symbol. */
#ifndef ZT_LBITS
#define ZT_LBITS 10      /* 4 KiB decode table per stream keeps 3 tables in L1 */
#endif
#define ZT_L (1u << ZT_LBITS)
typedef struct {
    uint32_t dec[ZT_L];
} TansTab;
/* encoder-only state: FSE compression transform + inverse table (A/B) */
typedef struct {
    uint64_t tt[ZF_MAXSYM];      /* deltaNbBits<<32 | deltaFindState */
    uint16_t stab[ZT_L];         /* state table sorted by symbol */
    uint16_t *enc;              /* [ZF_MAXSYM][ZT_L], heap (ZF4_DELTA=0 path) */
} TansEnc;

#ifndef ZF4_SPREAD
#define ZF4_SPREAD 1
#endif
static void tans_dec_fill(TansTab *t, const RansTab *rt) {
    /* renormalize the 12-bit header frequencies to ZT_L (identity when
     * ZT_L == 1<<RANS_SCALE) */
    uint32_t cnt[ZF_MAXSYM];
    uint32_t sum = 0;
    int big = 0;
    for (int s = 0; s < ZF_MAXSYM; s++) {
        cnt[s] = (uint32_t)(((uint64_t)rt->freq[s] * ZT_L) >> RANS_SCALE);
        if (rt->freq[s] && !cnt[s]) cnt[s] = 1;
        sum += cnt[s];
        if (rt->freq[s] > rt->freq[big]) big = s;
    }
    if (sum < ZT_L) cnt[big] += ZT_L - sum;
    else if (sum > ZT_L) cnt[big] -= sum - ZT_L;
#if ZF4_SPREAD
    /* FSE-style interleaved spread: low-probability symbols at the end of
     * the table, the rest placed with an odd stride.  Reduces the tANS
     * finite-state redundancy vs the contiguous rANS-derived assignment. */
    uint32_t next[ZF_MAXSYM];
    uint8_t symtab[ZT_L];
    int high = ZT_L - 1;
    for (int s = 0; s < ZF_MAXSYM; s++) {
        next[s] = cnt[s];
        if (cnt[s] == 1) symtab[high--] = (uint8_t)s;
    }
    uint32_t step = (ZT_L >> 1) + (ZT_L >> 3) + 3;
    uint32_t pos = 0;
    for (int s = 0; s < ZF_MAXSYM; s++) {
        if (cnt[s] == 1) continue;      /* placed at the end above */
        for (uint32_t i = 0; i < cnt[s]; i++) {
            symtab[pos] = (uint8_t)s;
            pos = (pos + step) & (ZT_L - 1);
            while ((int)pos > high) pos = (pos + step) & (ZT_L - 1);
        }
    }
    for (uint32_t u = 0; u < ZT_L; u++) {
        uint32_t s = symtab[u];
        uint32_t X = next[s]++;
        uint32_t nb = (uint32_t)(ZT_LBITS + __builtin_clz(X) - 31);
        uint32_t base = (X << nb) - ZT_L;
        t->dec[u] = s | (nb << 6) | (base << 11);
    }
#else
    uint32_t csum[ZF_MAXSYM];
    { uint32_t cc = 0; for (int s = 0; s < ZF_MAXSYM; s++) { csum[s] = cc; cc += cnt[s]; } }
    for (uint32_t u = 0; u < ZT_L; u++) {
        uint32_t s = 0;
        while (u >= csum[s] + cnt[s]) s++;
        uint32_t f = cnt[s], c = csum[s];
        uint32_t X = f + (u - c);
        uint32_t nb = (uint32_t)(ZT_LBITS + __builtin_clz(X) - 31);
        uint32_t base = (X << nb) - ZT_L;
        t->dec[u] = s | (nb << 6) | (base << 11);
    }
#endif
}

#ifndef ZF4_DELTA
#define ZF4_DELTA 1
#endif
static int tans_build(TansEnc *te, TansTab *t, const RansTab *rt) {
    memset(te, 0, sizeof(*te));
    tans_dec_fill(t, rt);
#if !ZF4_DELTA
    te->enc = (uint16_t *)calloc((size_t)ZF_MAXSYM * ZT_L, sizeof(uint16_t));
    if (!te->enc) return -1;
    memset(te->enc, 0xFF, (size_t)ZF_MAXSYM * ZT_L * sizeof(uint16_t));
    for (uint32_t u = 0; u < ZT_L; u++) {
        uint32_t e = t->dec[u];
        uint32_t s = e & 63u, nb = (e >> 6) & 31u, base = e >> 11;
        for (uint32_t k = 0; k < (1u << nb); k++) {
            uint16_t *slot = &te->enc[s * ZT_L + base + k];
            if (*slot != 0xFFFF) return -2;     /* tiling violated */
            *slot = (uint16_t)u;
        }
    }
#endif
    /* FSE-style compression transform: nbBitsOut = (w + deltaNbBits) >> 16,
     * u = stateTable[(w >> nbBitsOut) + deltaFindState].  My states are
     * [0, L) where FSE uses [L, 2L), hence the +ZT_L in deltaNbBits. */
    {
        uint32_t cumul = 0;
        int32_t total = 0;
        uint32_t cnt[ZF_MAXSYM];
        for (int s = 0; s < ZF_MAXSYM; s++) cnt[s] = 0;
        for (uint32_t u = 0; u < ZT_L; u++) cnt[t->dec[u] & 63u]++;
        for (int s = 0; s < ZF_MAXSYM; s++) {
            uint32_t f = cnt[s];
            if (!f) { te->tt[s] = 0; continue; }
            if (f == 1) {
                te->tt[s] = ((uint64_t)((ZT_LBITS << 16) - (1u << ZT_LBITS)) << 32) |
                            (uint32_t)(total - 1);
                total += 1;
            } else {
                uint32_t hb = 31 - (uint32_t)__builtin_clz(f - 1);
                uint32_t maxBitsOut = ZT_LBITS - hb;
                uint32_t minStatePlus = f << maxBitsOut;
                te->tt[s] = ((uint64_t)((maxBitsOut << 16) - minStatePlus) << 32) |
                            (uint32_t)(total - (int32_t)f);
                total += (int32_t)f;
            }
            cumul += f;
        }
        /* stateTable: u values sorted by symbol, in u order */
        {
            uint32_t pos[ZF_MAXSYM];
            uint32_t c2 = 0;
            for (int s = 0; s < ZF_MAXSYM; s++) { pos[s] = c2; c2 += cnt[s]; }
            for (uint32_t u = 0; u < ZT_L; u++) te->stab[pos[t->dec[u] & 63u]++] = (uint16_t)u;
        }
    }
    return 0;
}

/* Forward bit writer used by the ZF4 encoder (it walks the sequence store
 * in reverse), then the whole bit string is reversed so the decoder reads
 * fields in forward order.  Each field is emitted bit-reversed so that
 * after the global bit reversal its bits read LSB-first, as the decoder
 * extracts them. */
typedef struct { uint8_t *p, *end; uint64_t buf; int n; } RevW;
static const uint8_t zf_rev8[256] = {
    0x00, 0x80, 0x40, 0xc0, 0x20, 0xa0, 0x60, 0xe0, 0x10, 0x90, 0x50, 0xd0, 0x30, 0xb0, 0x70, 0xf0,
    0x08, 0x88, 0x48, 0xc8, 0x28, 0xa8, 0x68, 0xe8, 0x18, 0x98, 0x58, 0xd8, 0x38, 0xb8, 0x78, 0xf8,
    0x04, 0x84, 0x44, 0xc4, 0x24, 0xa4, 0x64, 0xe4, 0x14, 0x94, 0x54, 0xd4, 0x34, 0xb4, 0x74, 0xf4,
    0x0c, 0x8c, 0x4c, 0xcc, 0x2c, 0xac, 0x6c, 0xec, 0x1c, 0x9c, 0x5c, 0xdc, 0x3c, 0xbc, 0x7c, 0xfc,
    0x02, 0x82, 0x42, 0xc2, 0x22, 0xa2, 0x62, 0xe2, 0x12, 0x92, 0x52, 0xd2, 0x32, 0xb2, 0x72, 0xf2,
    0x0a, 0x8a, 0x4a, 0xca, 0x2a, 0xaa, 0x6a, 0xea, 0x1a, 0x9a, 0x5a, 0xda, 0x3a, 0xba, 0x7a, 0xfa,
    0x06, 0x86, 0x46, 0xc6, 0x26, 0xa6, 0x66, 0xe6, 0x16, 0x96, 0x56, 0xd6, 0x36, 0xb6, 0x76, 0xf6,
    0x0e, 0x8e, 0x4e, 0xce, 0x2e, 0xae, 0x6e, 0xee, 0x1e, 0x9e, 0x5e, 0xde, 0x3e, 0xbe, 0x7e, 0xfe,
    0x01, 0x81, 0x41, 0xc1, 0x21, 0xa1, 0x61, 0xe1, 0x11, 0x91, 0x51, 0xd1, 0x31, 0xb1, 0x71, 0xf1,
    0x09, 0x89, 0x49, 0xc9, 0x29, 0xa9, 0x69, 0xe9, 0x19, 0x99, 0x59, 0xd9, 0x39, 0xb9, 0x79, 0xf9,
    0x05, 0x85, 0x45, 0xc5, 0x25, 0xa5, 0x65, 0xe5, 0x15, 0x95, 0x55, 0xd5, 0x35, 0xb5, 0x75, 0xf5,
    0x0d, 0x8d, 0x4d, 0xcd, 0x2d, 0xad, 0x6d, 0xed, 0x1d, 0x9d, 0x5d, 0xdd, 0x3d, 0xbd, 0x7d, 0xfd,
    0x03, 0x83, 0x43, 0xc3, 0x23, 0xa3, 0x63, 0xe3, 0x13, 0x93, 0x53, 0xd3, 0x33, 0xb3, 0x73, 0xf3,
    0x0b, 0x8b, 0x4b, 0xcb, 0x2b, 0xab, 0x6b, 0xeb, 0x1b, 0x9b, 0x5b, 0xdb, 0x3b, 0xbb, 0x7b, 0xfb,
    0x07, 0x87, 0x47, 0xc7, 0x27, 0xa7, 0x67, 0xe7, 0x17, 0x97, 0x57, 0xd7, 0x37, 0xb7, 0x77, 0xf7,
    0x0f, 0x8f, 0x4f, 0xcf, 0x2f, 0xaf, 0x6f, 0xef, 0x1f, 0x9f, 0x5f, 0xdf, 0x3f, 0xbf, 0x7f, 0xff,
};
static inline uint32_t zf_rbit32(uint32_t v) {
#if defined(__aarch64__)
    uint32_t r;
    __asm__("rbit %w0, %w1" : "=r"(r) : "r"(v));
    return r;
#else
    return ((uint32_t)zf_rev8[v & 0xff] << 24) |
           ((uint32_t)zf_rev8[(v >> 8) & 0xff] << 16) |
           ((uint32_t)zf_rev8[(v >> 16) & 0xff] << 8) |
           ((uint32_t)zf_rev8[(v >> 24) & 0xff]);
#endif
}
static inline uint32_t zf_revbits(uint32_t v, int nb) {
    if (!nb) return 0;
    return zf_rbit32(v) >> (32 - nb);
}
static inline void revw_raw(RevW *w, uint32_t v, int nb) {
    if (!nb) return;
    w->buf |= (uint64_t)(v & ((1u << nb) - 1u)) << w->n;
    w->n += nb;
    while (w->n >= 32 && w->p + 4 <= w->end) {
        st32(w->p, (uint32_t)w->buf);
        w->p += 4;
        w->buf >>= 32;
        w->n -= 32;
    }
    while (w->n >= 8) {
        if (w->p < w->end) *w->p++ = (uint8_t)w->buf;
        w->buf >>= 8;
        w->n -= 8;
    }
}
static inline void revw_put(RevW *w, uint32_t v, int nb) {
    revw_raw(w, zf_revbits(v, nb), nb);
}
static void revw_flush(RevW *w) {
    while (w->n > 0) {
        if (w->p < w->end) *w->p++ = (uint8_t)w->buf;
        w->buf >>= 8;
        w->n -= 8;
    }
}
/* Reverse exactly nbits of src (LSB-first) into dst: output bit j is
 * input bit (nbits-1-j).  dst must not alias src.  Returns byte length. */
static size_t revstream(const uint8_t *src, size_t nbits, uint8_t *dst) {
    RevW w = { dst, dst + (nbits + 7) / 8, 0, 0 };
    size_t m = nbits >> 3;
    int r = (int)(nbits & 7);
    if (r) revw_raw(&w, zf_rev8[src[m]] >> (8 - r), r);
    for (size_t i = m; i-- > 0;)
        revw_raw(&w, zf_rev8[src[i]], 8);
    revw_flush(&w);
    return (size_t)(w.p - dst);
}

/* tANS encode step: given the next (decode) state, find the current state
 * and emit the state-transition bits. */
static inline void tans_put(RevW *w, const TansEnc *te, const TansTab *t,
                            uint32_t *state, int s) {
    uint32_t wstate = *state;
#if ZF4_DELTA
    uint64_t t_ = te->tt[s];
    uint32_t vs = wstate + ZT_L;
    uint32_t nb = (vs + (uint32_t)(t_ >> 32)) >> 16;
    revw_put(w, wstate, (int)nb);
    *state = te->stab[(vs >> nb) + (uint32_t)t_];
#else
    uint32_t u = te->enc[(size_t)s * ZT_L + wstate];
    uint32_t e = t->dec[u];
    uint32_t nb = (e >> 6) & 31u, base = e >> 11;
    revw_put(w, wstate - base, (int)nb);
    *state = u;
#endif
}

/* ZF4 shared container: interleave every LL/ML/OF symbol and its extra
 * bits, all three tANS states, and one bit buffer.  Encoded in reverse
 * decode order then bit-reversed. */
static void zf4_encode_shared(const ZSeq *seqs, size_t ns,
                              const uint8_t *llSyms, const uint8_t *mlSyms,
                              const uint8_t *ofSyms, const uint8_t *ofRk,
                              TansEnc *llE, TansEnc *mlE, TansEnc *ofE,
                              TansTab *llT, TansTab *mlT, TansTab *ofT,
                              uint8_t *buf, size_t bufCap, size_t *outLen,
                              uint16_t states[3]) {
    RevW w = { buf, buf + bufCap, 0, 0 };
    uint32_t lls = 0, mls = 0, ofs = 0;
    for (size_t i = ns; i-- > 0;) {
        int s;
        s = ofSyms[i];
        if (s == 0) revw_put(&w, ofRk[i], 2);
        else revw_put(&w, seqs[i].off - sym_base(s), sym_bits(s));
        tans_put(&w, ofE, ofT, &ofs, s);
        s = mlSyms[i];
        revw_put(&w, seqs[i].ml - ZML_BASE[s], ZML_BITS[s]);
        tans_put(&w, mlE, mlT, &mls, s);
        s = llSyms[i];
        revw_put(&w, seqs[i].ll - ZLL_BASE[s], ZLL_BITS[s]);
        tans_put(&w, llE, llT, &lls, s);
    }
    size_t nbits = (size_t)(w.p - buf) * 8 + (size_t)w.n;
    revw_flush(&w);
    {
        size_t bytes = (nbits + 7) / 8;
        uint8_t *tmp = (uint8_t *)malloc(bytes + 1);
        if (!tmp) { *outLen = 0; return; }
        size_t len = revstream(buf, nbits, tmp);
        memcpy(buf, tmp, len);
        free(tmp);
        *outLen = len;
    }
    states[0] = (uint16_t)lls; states[1] = (uint16_t)mls; states[2] = (uint16_t)ofs;
}

/* ZF5 sequence stream: joint (LL, ML) Huffman symbol + OF Huffman symbol +
 * raw extra bits.  Fields are emitted in reverse decode order: OF extra,
 * ML extra, LL extra, OF symbol, joint symbol.  The decoder reads the
 * joint symbol and OF symbol (top of the backward window), then extras. */
static void zf5_encode_shared_huff_sep(const ZSeq *seqs, size_t ns,
                                       const uint8_t *llSyms, const uint8_t *mlSyms,
                                       const uint8_t *ofSyms, const uint8_t *ofRk,
                                       const HuffEnc *llH, const HuffEnc *mlH,
                                       const HuffEnc *ofH,
                                       uint8_t *buf, size_t bufCap, size_t *outLen) {
    RevW w = { buf, buf + bufCap, 0, 0 };
    for (size_t i = ns; i-- > 0;) {
        int s;
        s = ofSyms[i];
        if (s == 0) revw_raw(&w, ofRk[i], 2);
        else revw_raw(&w, seqs[i].off - sym_base(s), sym_bits(s));
        s = mlSyms[i];
        revw_raw(&w, seqs[i].ml - ZML_BASE[s], ZML_BITS[s]);
        s = llSyms[i];
        revw_raw(&w, seqs[i].ll - ZLL_BASE[s], ZLL_BITS[s]);
        uint32_t v;
        v = ofH->packed[ofSyms[i]]; revw_raw(&w, v & 0xffffu, (int)(v >> 16));
        v = mlH->packed[mlSyms[i]]; revw_raw(&w, v & 0xffffu, (int)(v >> 16));
        v = llH->packed[llSyms[i]]; revw_raw(&w, v & 0xffffu, (int)(v >> 16));
    }
    revw_raw(&w, 1, 1);
    revw_flush(&w);
    *outLen = (size_t)(w.p - buf);
}
static void zf5_encode_shared_huff_joint(const ZSeq *seqs, size_t ns,
                                         const uint8_t *llSyms, const uint8_t *mlSyms,
                                         const uint8_t *ofSyms, const uint8_t *ofRk,
                                         const HuffEncBig *pairH, const HuffEnc *ofH,
                                         uint8_t *buf, size_t bufCap, size_t *outLen) {
    RevW w = { buf, buf + bufCap, 0, 0 };
    for (size_t i = ns; i-- > 0;) {
        int s;
        s = ofSyms[i];
        if (s == 0) revw_raw(&w, ofRk[i], 2);
        else revw_raw(&w, seqs[i].off - sym_base(s), sym_bits(s));
        s = mlSyms[i];
        revw_raw(&w, seqs[i].ml - ZML_BASE[s], ZML_BITS[s]);
        s = llSyms[i];
        revw_raw(&w, seqs[i].ll - ZLL_BASE[s], ZLL_BITS[s]);
        uint32_t v;
        v = ofH->packed[ofSyms[i]]; revw_raw(&w, v & 0xffffu, (int)(v >> 16));
        v = pairH->packed[(size_t)llSyms[i] * ZNML + mlSyms[i]];
        revw_raw(&w, v & 0xffffu, (int)(v >> 16));
    }
    revw_raw(&w, 1, 1);
    revw_flush(&w);
    *outLen = (size_t)(w.p - buf);
}

/* ZF5 code-length table encoding: 0=dense nibbles, 1=bitmap+nibbles,
 * 2=sparse (sym delta, len) pairs, 3=single symbol (0 bits/symbol). */
static uint8_t *zf5_put_lens(uint8_t *op, const uint8_t *lens, int nsym, int single) {
    if (single >= 0) { *op++ = 3; *op++ = (uint8_t)single; return op; }
    int cnt = 0;
    for (int i = 0; i < nsym; i++) if (lens[i]) cnt++;
    if (cnt == nsym) {
        *op++ = 0;
        for (int i = 0; i < nsym; i += 2) {
            int hi = (i + 1 < nsym) ? lens[i + 1] : 0;
            *op++ = (uint8_t)(lens[i] | (hi << 4));
        }
        return op;
    }
    int cBitmap = 1 + (nsym + 7) / 8 + (cnt + 1) / 2;
    int cDelta = 1 + 1 + 2 * cnt;
    if (cBitmap <= cDelta) {
        *op++ = 1;
        int bmbytes = (nsym + 7) / 8;
        uint8_t bm[32];
        memset(bm, 0, sizeof(bm));
        for (int i = 0; i < nsym; i++) if (lens[i]) bm[i >> 3] |= (uint8_t)(1u << (i & 7));
        memcpy(op, bm, (size_t)bmbytes); op += bmbytes;
        int hi = 0;
        for (int i = 0; i < nsym; i++) if (lens[i]) {
            if (!hi) { *op = lens[i]; hi = 1; }
            else { *op++ |= (uint8_t)(lens[i] << 4); hi = 0; }
        }
        if (hi) op++;
    } else {
        *op++ = 2;
        *op++ = (uint8_t)cnt;
        int prev = -1;
        for (int i = 0; i < nsym; i++) if (lens[i]) {
            *op++ = (uint8_t)(i - prev - 1);
            *op++ = lens[i];
            prev = i;
        }
    }
    return op;
}

/* ZF5 literals: 4 backward Huffman streams (zstd HUF 4X layout) for
 * totlit >= 4, single stream otherwise.  Each stream is written in reverse
 * symbol order with a sentinel bit; the decoder reads from the end. */
static size_t zf5_encode_literals(const uint8_t *litRaw, size_t totlit,
                                  const HuffEnc *huff, uint8_t *out, size_t outCap) {
    if (totlit == 0) return 0;
    if (totlit < 6) {
        RevW w = { out, out + outCap, 0, 0 };
        for (size_t k = totlit; k-- > 0;) {
            uint32_t v = huff->packed[litRaw[k]];
            uint32_t len = v >> 16;
            revw_raw(&w, zf_revbits(v & 0xffffu, (int)len), (int)len);
        }
        revw_raw(&w, 1, 1);
        revw_flush(&w);
        return (size_t)(w.p - out);
    }
    size_t seg = (totlit + 3) / 4;
    size_t lens[4];
    size_t off = 12;
    for (int j = 0; j < 4; j++) {
        size_t s0 = (size_t)j * seg;
        size_t len = (j < 3) ? seg : totlit - 3 * seg;
        RevW w = { out + off, out + outCap, 0, 0 };
        for (size_t k = len; k-- > 0;) {
            uint32_t v = huff->packed[litRaw[s0 + k]];
            uint32_t blen = v >> 16;
            revw_raw(&w, zf_revbits(v & 0xffffu, (int)blen), (int)blen);
        }
        revw_raw(&w, 1, 1);
        revw_flush(&w);
        lens[j] = (size_t)(w.p - (out + off));
        off += lens[j];
    }
    st32(out, (uint32_t)lens[0]);
    st32(out + 4, (uint32_t)lens[1]);
    st32(out + 8, (uint32_t)lens[2]);
    return off;
}


/* ---- parse ---- */
#ifndef ZF_LAZY_MODE
#define ZF_LAZY_MODE 3
#endif
#ifndef ZF_BEAT
#define ZF_BEAT 0
#endif
#ifndef ZF_INSLIMIT
#define ZF_INSLIMIT 3
#endif
#ifndef ZF_INSLIMIT8
#define ZF_INSLIMIT8 1
#endif
#ifndef ZF_NOSTEP
#define ZF_NOSTEP 1
#endif
#ifndef ZF_STEPSHIFT
#define ZF_STEPSHIFT 6
#endif
#ifndef ZF_MISSCAP
#define ZF_MISSCAP 4096
#endif
#ifndef ZF_LITCTX
#define ZF_LITCTX 0
#endif
/* Header v3 (ZF3): omit the last stream length (derived from the frame
 * size), delta/bitmap rANS table descriptions with the last frequency
 * implied, nibble-packed literal code lengths, and implied rANS states
 * for degenerate tables.  ZF2 streams still decode through the old path. */
#ifndef ZF_HDR3
#define ZF_HDR3 1
#endif
#ifndef ZF_TIEBREAK
#define ZF_TIEBREAK 0
#endif
#ifndef ZF_ROW
#define ZF_ROW 0
#endif
#ifndef ZF_ROWSTEPS
#define ZF_ROWSTEPS 8
#endif
#ifndef ZF_ROWPF
#define ZF_ROWPF 1
#endif
#ifndef ZF_ROWGATE
#define ZF_ROWGATE 0
#endif
#ifndef ZF_ROWLIT
#define ZF_ROWLIT 0
#endif
#ifndef ZF_SLOT2
#define ZF_SLOT2 0
#endif
#ifndef ZF_REPSEARLY
#define ZF_REPSEARLY 0
#endif
#ifndef ZF_TAB8SKIP
#define ZF_TAB8SKIP 24
#endif
#ifndef ZF_NOTAIL8
#define ZF_NOTAIL8 1
#endif
#ifndef ZF_TAB8ALWAYS
#define ZF_TAB8ALWAYS 0
#endif
#ifndef ZF_NOTAIL
#define ZF_NOTAIL 0
#endif
#ifndef ZF_MLENCAP
#define ZF_MLENCAP 65535
#endif
#ifndef ZF_LAZYCAPABS
#define ZF_LAZYCAPABS 65535
#endif
#ifndef ZF_REPSMAIN
#define ZF_REPSMAIN 4
#endif
#ifndef ZF_PREFETCH
#define ZF_PREFETCH 0
#endif
#ifndef ZF_LAZYSKIPBEST
#define ZF_LAZYSKIPBEST 16
#endif
/* MAXDEC: size-oriented probe gates.  PROBEGATE is the "best so far" length
 * above which the main finder stops evaluating tab4/tab8 candidates (was a
 * hard 24); ROWBREAK stops the row-chain walk once a match this long exists
 * (was a hard 32).  Both only buy size at encode cost. */
#ifndef ZF_PROBEGATE
#define ZF_PROBEGATE 24
#endif
#ifndef ZF_ROWBREAK
#define ZF_ROWBREAK 32
#endif
/* MAXDEC cache-aware row walk.
 * ZF_ROWWIN: stop the chain once the candidate is farther back than this
 *   many bytes (0 = unlimited).  The row chain runs newest -> oldest, so
 *   this bounds both the encoder's working set and the decoder's match
 *   source window.
 * ZF_ROWASSOC: stop when consecutive row probes keep landing on the same
 *   LLC set (stride a multiple of the 64 KiB set span, LLC = 1 MiB /
 *   16-way / 64 B lines on the Cortex-A72): that is the associativity
 *   thrash pattern, and every further probe is a guaranteed miss.
 * ZF_ROWPF_SRC / ZF_ROWPF_PREV: prefetch locality for the next row's
 *   source line (reused by later matches -> keep) and zprev entry
 *   (streaming -> no reuse). */
#ifndef ZF_ROWWIN
#define ZF_ROWWIN 0
#endif
/* Runtime match-window override for ZF_compress_win (0 = use ZF_ROWWIN).
 * The wire format already codes arbitrary offsets, so only the encoder's
 * search window changes; the default path stays byte-identical. */
static uint32_t g_zf_rowwin = ZF_ROWWIN;
#ifndef ZF_ROWWIN2
#define ZF_ROWWIN2 0
#endif
#ifndef ZF_FARMIN
#define ZF_FARMIN 0
#endif
#ifndef ZF_ROWASSOC
#define ZF_ROWASSOC 0
#endif
#ifndef ZF_ROWPF_SRC
#define ZF_ROWPF_SRC 0
#endif
#ifndef ZF_ROWPF_PREV
#define ZF_ROWPF_PREV 0
#endif
/* MAXDEC: full-finder lazy probe.  At a match, run the complete finder
 * (same candidate set as the main loop, including row chains) one byte
 * ahead and take the literal if that match is more than one byte longer.
 * ZF_LAZY_DEPTH repeats the probe up to N bytes ahead.  Encode-only:
 * the wire format and decoder are unchanged. */
#ifndef ZF_LAZY_FULL
#define ZF_LAZY_FULL 0
#endif
#ifndef ZF_LAZY_DEPTH
#define ZF_LAZY_DEPTH 1
#endif
#define ZF_INVALID 0xFFFFFFFFu
static inline int find_reps_only(const uint8_t *src, size_t n, size_t pos,
                                 const uint32_t *reps, int *repIdx, uint32_t *offOut) {
    int best = 0;
    uint32_t probe = ld32(src + pos);
    int max = (int)(n - pos);
    int nrep = (ZF_LAZY_MODE == 2) ? 1 : 4;
    for (int r = 0; r < nrep; r++) {
        uint32_t d = reps[r];
        if (d == 0 || d > pos) continue;
        if (ld32(src + pos - d) != probe) continue;
        int l = mlen_at(src + pos, src + pos - d, max);
        if (l > best) { best = l; *repIdx = r; *offOut = d; }
    }
    return best;
}

static int put_varint(uint8_t **pp, uint64_t v) {
    uint8_t *p = *pp;
    do {
        uint8_t b = (uint8_t)(v & 0x7F);
        v >>= 7;
        if (v) b |= 0x80;
        *p++ = b;
    } while (v);
    *pp = p;
    return 0;
}
static int get_varint(const uint8_t *p, size_t avail, uint64_t *v, size_t *used) {
    uint64_t x = 0;
    int sh = 0;
    size_t i = 0;
    while (i < avail && i < 10) {
        uint8_t b = p[i++];
        x |= (uint64_t)(b & 0x7F) << sh;
        if (!(b & 0x80)) { *v = x; *used = i; return 0; }
        sh += 7;
    }
    return -1;
}

static int zf5_varint_len(uint32_t v) {
    int n = 1;
    while (v >= 128) { v >>= 7; n++; }
    return n;
}
static uint8_t *zf5_put_joint_lens(uint8_t *op, const uint8_t *lens, int nsym, int single) {
    if (single >= 0) {
        *op++ = 3;
        *op++ = (uint8_t)(single & 0xff);
        *op++ = (uint8_t)((single >> 8) & 0xff);
        return op;
    }
    int cnt = 0;
    for (int i = 0; i < nsym; i++) if (lens[i]) cnt++;
    int bmbytes = (nsym + 7) / 8;
    int cBitmap = 1 + bmbytes + (cnt + 1) / 2;
    int cDelta = 1 + 2 + (cnt + 1) / 2;
    int prev = -1;
    for (int i = 0; i < nsym; i++) if (lens[i]) {
        cDelta += zf5_varint_len((uint32_t)(i - prev - 1));
        prev = i;
    }
    if (cBitmap <= cDelta) {
        *op++ = 1;
        uint8_t *bm = op;
        memset(bm, 0, (size_t)bmbytes);
        for (int i = 0; i < nsym; i++) if (lens[i]) bm[i >> 3] |= (uint8_t)(1u << (i & 7));
        op += bmbytes;
        int hi = 0;
        for (int i = 0; i < nsym; i++) if (lens[i]) {
            if (!hi) { *op = lens[i]; hi = 1; }
            else { *op++ |= (uint8_t)(lens[i] << 4); hi = 0; }
        }
        if (hi) op++;
    } else {
        *op++ = 2;
        *op++ = (uint8_t)(cnt & 0xff);
        *op++ = (uint8_t)((cnt >> 8) & 0xff);
        int hi = 0;
        for (int i = 0; i < nsym; i++) if (lens[i]) {
            if (!hi) { *op = lens[i]; hi = 1; }
            else { *op++ |= (uint8_t)(lens[i] << 4); hi = 0; }
        }
        if (hi) op++;
        prev = -1;
        for (int i = 0; i < nsym; i++) if (lens[i]) {
            put_varint(&op, (uint64_t)(i - prev - 1));
            prev = i;
        }
    }
    return op;
}
static int zf5_get_joint_lens(const uint8_t **pp, size_t *havail, uint8_t *lens,
                              int nsym, int maxBits, int *single) {
    const uint8_t *p = *pp;
    size_t avail = *havail;
    memset(lens, 0, (size_t)nsym);
    *single = -1;
    if (!avail) return -1;
    int mode = *p++; avail--;
    if (mode == 1) {
        int bmbytes = (nsym + 7) / 8;
        if (avail < (size_t)bmbytes) return -1;
        const uint8_t *bm = p;
        p += bmbytes; avail -= (size_t)bmbytes;
        int hi = 0; uint8_t cur = 0;
        for (int i = 0; i < nsym; i++) if ((bm[i >> 3] >> (i & 7)) & 1) {
            int l;
            if (!hi) {
                if (!avail) return -1;
                cur = *p++; avail--; l = cur & 15; hi = 1;
            } else { l = cur >> 4; hi = 0; }
            if (!l || l > maxBits) return -1;
            lens[i] = (uint8_t)l;
        }
    } else if (mode == 2) {
        if (avail < 2) return -1;
        int cnt = p[0] | (p[1] << 8);
        p += 2; avail -= 2;
        if (cnt <= 0 || cnt > nsym) return -1;
        int nbytes = (cnt + 1) / 2;
        if (avail < (size_t)nbytes) return -1;
        uint8_t vals[ZNPAIR];
        for (int i = 0; i < cnt; i++) {
            uint8_t b = p[i >> 1];
            vals[i] = (i & 1) ? (uint8_t)(b >> 4) : (uint8_t)(b & 15);
        }
        p += nbytes; avail -= nbytes;
        int prev = -1;
        for (int i = 0; i < cnt; i++) {
            uint64_t d = 0; size_t used = 0;
            if (get_varint(p, avail, &d, &used)) return -1;
            p += used; avail -= used;
            int l = vals[i];
            uint64_t s64 = (uint64_t)(prev + 1) + d;
            if (s64 >= (uint64_t)nsym || !l || l > maxBits) return -1;
            int s = (int)s64;
            lens[s] = (uint8_t)l; prev = s;
        }
    } else if (mode == 3) {
        if (avail < 2) return -1;
        int s = p[0] | (p[1] << 8);
        p += 2; avail -= 2;
        if (s >= nsym) return -1;
        *single = s;
    } else return -1;
    *pp = p; *havail = avail;
    return 0;
}

size_t ZF_compressBound(size_t n) { return n + n / 2 + n / 8 + 65536; }


static size_t zf_compress_impl(const uint8_t *src, size_t n, uint8_t *dst, size_t cap, int fmt) {
    g_zf_error = "ok";
    if (!src || !dst) { g_zf_error = "null"; return 0; }
    if (n >= 0x80000000u) { g_zf_error = "too large (lab cap 2^31)"; return 0; }
    if (cap < ZF_compressBound(n)) { g_zf_error = "dst too small"; return 0; }

    size_t seqCap = n / 4 + 8;
    ZSeq *seqs = (ZSeq *)malloc(seqCap * sizeof(ZSeq));
    uint32_t *tab4 = (uint32_t *)calloc((size_t)(ZF_SLOT2 ? 2 : 1) << ZF_HB4, sizeof(uint32_t));
    uint32_t *tab8 = (uint32_t *)calloc((size_t)1 << ZF_HB8, sizeof(uint32_t));
#if ZF_ROW
    size_t ringSize = 4096;
    while (ringSize < n && ringSize < (1u << 24)) ringSize <<= 1;
    uint32_t *zprev = (uint32_t *)malloc(ringSize * sizeof(uint32_t));
    size_t ringMask = ringSize - 1;
    if (!zprev) { free(seqs); free(tab4); free(tab8); g_zf_error = "oom prev"; return 0; }
    /* MAXDEC fix: entries are only written when a bucket head changes, so
     * an uninitialized ring lets chain walks follow heap garbage.  Fill with
     * ZF_INVALID (terminates every chain); ROW=0 shipped builds skip it. */
    memset(zprev, 0xFF, ringSize * sizeof(uint32_t));
#else
    uint32_t *zprev = NULL;
    size_t ringMask = 0;
    (void)zprev; (void)ringMask;
#endif
    if (!seqs || !tab4 || !tab8) { free(seqs); free(tab4); free(tab8); free(zprev); g_zf_error = "oom"; return 0; }

    zf_init_tables();
    uint32_t reps[4] = {1, 2, 4, 8};
    size_t ns = 0, ip = 0, anchor = 0;
    uint32_t misses = 0;
#if ZF_LAZY_FULL
    int mdx_probing = 0, mdx_nd = 0;
    int mdx_sbest[ZF_LAZY_DEPTH], mdx_srep[ZF_LAZY_DEPTH];
    uint32_t mdx_soff[ZF_LAZY_DEPTH];
    size_t mdx_sip[ZF_LAZY_DEPTH];
#endif
    while (ip + ZF_MINMATCH <= n) {
#if ZF_LAZY_FULL
    mdx_find: ;
#endif
        uint32_t p4 = ld32(src + ip);
        int best = 0, bestRep = -1;
        uint32_t bestOff = 0;
        int max = (int)(n - ip);
#if ZF_PREFETCH && !ZF_ROW && !ZF_SLOT2
        uint32_t h4 = hash4f(p4, ZF_HB4);
        uint32_t cand4 = tab4[h4];
        tab4[h4] = (uint32_t)ip + 1;
        if (cand4) __builtin_prefetch(src + cand4 - 1, 0, 0);
#endif
#ifndef ZF_NOREPS
#if !ZF_FIRST8 && !ZF_BEAT && !ZF_REPSEARLY && ZF_REPSMAIN == 4
#if ZF_BEAT2
#define ZF_REPTEST_MAIN(RI) do { uint32_t d = reps[RI]; if (d <= ip && ld32(src + ip - d) == p4 && !(best >= ZF_MINMATCH && best < max && src[ip + best] != src[ip - d + best])) { int l = mlen_cap(src + ip, src + ip - d, max, ZF_MLENCAP); if (l > best) { best = l; bestOff = d; bestRep = RI; } } } while (0)
#else
#define ZF_REPTEST_MAIN(RI) do { uint32_t d = reps[RI]; if (d <= ip && ld32(src + ip - d) == p4) { int l = mlen_cap(src + ip, src + ip - d, max, ZF_MLENCAP); if (l > best) { best = l; bestOff = d; bestRep = RI; } } } while (0)
#endif
#if ZF_PEEL8
#if ZF_BEAT2
#define ZF_REPTEST_MAIN2(RI) do { uint32_t d = reps[RI]; if (ld32(src + ip - d) == p4 && !(best >= ZF_MINMATCH && best < max && src[ip + best] != src[ip - d + best])) { int l = mlen_cap(src + ip, src + ip - d, max, ZF_MLENCAP); if (l > best) { best = l; bestOff = d; bestRep = RI; } } } while (0)
#else
#define ZF_REPTEST_MAIN2(RI) do { uint32_t d = reps[RI]; if (ld32(src + ip - d) == p4) { int l = mlen_cap(src + ip, src + ip - d, max, ZF_MLENCAP); if (l > best) { best = l; bestOff = d; bestRep = RI; } } } while (0)
#endif
        if (ip < 8) { ZF_REPTEST_MAIN(0); ZF_REPTEST_MAIN(1); ZF_REPTEST_MAIN(2); ZF_REPTEST_MAIN(3); }
        else { ZF_REPTEST_MAIN2(0); ZF_REPTEST_MAIN2(1); ZF_REPTEST_MAIN2(2); ZF_REPTEST_MAIN2(3); }
#undef ZF_REPTEST_MAIN2
#else
        ZF_REPTEST_MAIN(0); ZF_REPTEST_MAIN(1); ZF_REPTEST_MAIN(2); ZF_REPTEST_MAIN(3);
#endif
#undef ZF_REPTEST_MAIN
#else
        for (int r = 0; r < ZF_REPSMAIN; r++) {
#if ZF_REPSEARLY
            if (r && best >= ZF_REPSEARLY) break;
#endif
            uint32_t d = reps[r];
            if (d > ip) continue;
#if ZF_FIRST8
            uint64_t b0 = ld64(src + ip - d);
            if ((uint32_t)b0 != p4) continue;
#else
            if (ld32(src + ip - d) != p4) continue;
#endif
#if ZF_BEAT
            if (best >= ZF_MINMATCH && best < max && src[ip + best] != src[ip - d + best]) continue;
#endif
#if ZF_FIRST8
            int l = mlen_capb(src + ip, src + ip - d, max, ZF_MLENCAP, b0);
#else
            int l = mlen_cap(src + ip, src + ip - d, max, ZF_MLENCAP);
#endif
            if (l > best) { best = l; bestOff = d; bestRep = r; }
        }
#endif
#endif
#if !(ZF_PREFETCH && !ZF_ROW && !ZF_SLOT2)
        uint32_t h4 = hash4f(p4, ZF_HB4);
#if ZF_SLOT2
        uint32_t cand4 = tab4[h4 * 2];
        uint32_t cand4b = tab4[h4 * 2 + 1];
        if (cand4 != (uint32_t)ip + 1) { tab4[h4 * 2 + 1] = cand4; tab4[h4 * 2] = (uint32_t)ip + 1; }
#elif ZF_ROW
        uint32_t cand4 = tab4[h4];
        if (cand4 != (uint32_t)ip + 1) {
            zprev[ip & ringMask] = cand4 ? cand4 - 1 : ZF_INVALID;
            tab4[h4] = (uint32_t)ip + 1;
        }
#else
        uint32_t cand4 = tab4[h4];
        tab4[h4] = (uint32_t)ip + 1;
#endif
#endif
#ifdef ZF_NOTAB8
        int have8 = 0;
#else
        int have8 = max >= 8;
#endif
#ifndef ZF_LAZYH8
#define ZF_LAZYH8 0
#endif
#if ZF_LAZYH8
        uint32_t h8 = 0;
#else
        uint32_t h8 = have8 ? hash8f(ld64(src + ip), ZF_HB8) : 0;
#endif
        if (best < ZF_PROBEGATE) {
#if ZF_LAZYH8
            h8 = have8 ? hash8f(ld64(src + ip), ZF_HB8) : 0;
#endif
#if ZF_ROW && !ZF_ROWGATE
            {
                uint32_t cand = cand4 ? cand4 - 1 : ZF_INVALID;
                int steps = 0;
#if ZF_ROWASSOC
                int conflicts = 0;
                uint32_t prev = cand;
#endif
                while (cand != ZF_INVALID && steps < ZF_ROWSTEPS) {
                    if (cand >= ip || (size_t)cand + ringMask + 1 <= ip) break;
#if ZF_ROWWIN
                    if ((size_t)(ip - cand) > (size_t)g_zf_rowwin) {
#if ZF_FARMIN
                        /* keep walking for long far matches, but bound
                         * the far region too */
                        if (ZF_ROWWIN2 && (size_t)(ip - cand) > (size_t)ZF_ROWWIN2) break;
#else
                        break;
#endif
                    }
#endif
#if ZF_ROWASSOC
                    {
                        uint32_t d = cand > prev ? cand - prev : prev - cand;
                        /* same LLC set again? (set span = sets * line) */
                        if ((d & 0xFFFFu) < 64u) conflicts++; else conflicts = 0;
                        prev = cand;
                        if (conflicts >= ZF_ROWASSOC) break;
                    }
#endif
                    uint32_t nxt = zprev[cand & ringMask];
#if ZF_ROWPF
                    if (nxt != ZF_INVALID && nxt < ip) {
                        __builtin_prefetch(src + nxt, 0, ZF_ROWPF_SRC);
                        __builtin_prefetch(&zprev[nxt & ringMask], 0, ZF_ROWPF_PREV);
                    }
#endif
                    if (ld32(src + cand) == p4) {
                        int l = mlen_at(src + ip, src + cand, max);
                        if (l > best) { best = l; bestOff = (uint32_t)(ip - cand); bestRep = -1; }
                    }
                    cand = nxt;
                    steps++;
                    if (best >= ZF_ROWBREAK) break;
                }
            }
#elif defined(ZF_UNUSED)
            if (cand4) {
                size_t q = (size_t)cand4 - 1;
                if (ld32(src + q) == p4) {
                    int l = mlen_cap(src + ip, src + q, max, ZF_MLENCAP);
                    if (l > best) { best = l; bestOff = (uint32_t)(ip - q); bestRep = -1; }
                }
            }
#else
            if (cand4) {
                size_t q = (size_t)cand4 - 1;
#if ZF_FIRST8
                uint64_t b0 = ld64(src + q);
                if ((uint32_t)b0 == p4
#else
                if (ld32(src + q) == p4
#endif
#if ZF_BEAT || ZF_BEAT2
                    && !(best >= ZF_MINMATCH && best < max && src[ip + best] != src[q + best])
#endif
                    ) {
#if ZF_FIRST8
                    int l = mlen_capb(src + ip, src + q, max, ZF_MLENCAP, b0);
#else
                    int l = mlen_cap(src + ip, src + q, max, ZF_MLENCAP);
#endif
                    if (l > best) { best = l; bestOff = (uint32_t)(ip - q); bestRep = -1; }
#if ZF_TIEBREAK
                    else if (l == best && bestRep >= 0 && (uint32_t)(ip - q) < bestOff) { bestOff = (uint32_t)(ip - q); bestRep = -1; }
#endif
                }
            }
#endif
#if ZF_SLOT2
            if (best < ZF_PROBEGATE && cand4b) {
                size_t q = (size_t)cand4b - 1;
                if (ld32(src + q) == p4) {
                    int l = mlen_cap(src + ip, src + q, max, ZF_MLENCAP);
                    if (l > best) { best = l; bestOff = (uint32_t)(ip - q); bestRep = -1; }
                }
            }
#endif
#if ZF_DEFERC8 && !ZF_TAB8ALWAYS
            if (best < ZF_PROBEGATE) {
            uint32_t cand8 = have8 ? tab8[h8] : 0;
            if (cand8) {
#else
            uint32_t cand8 = have8 ? tab8[h8] : 0;
#if ZF_TAB8ALWAYS
            if (cand8) {
#else
            if (best < ZF_PROBEGATE && cand8) {
#endif
#endif
                size_t q = (size_t)cand8 - 1;
#if ZF_FIRST8
                uint64_t b0 = ld64(src + q);
                if ((uint32_t)b0 == p4
#else
                if (ld32(src + q) == p4
#endif
#if ZF_BEAT || ZF_BEAT2
                    && !(best >= ZF_MINMATCH && best < max && src[ip + best] != src[q + best])
#endif
                    ) {
#if ZF_FIRST8
                    int l = mlen_capb(src + ip, src + q, max, ZF_MLENCAP, b0);
#else
                    int l = mlen_cap(src + ip, src + q, max, ZF_MLENCAP);
#endif
                    if (l > best) { best = l; bestOff = (uint32_t)(ip - q); bestRep = -1; }
#if ZF_TIEBREAK
                    else if (l == best && bestRep >= 0 && (uint32_t)(ip - q) < bestOff) { bestOff = (uint32_t)(ip - q); bestRep = -1; }
#endif
                }
            }
#if ZF_DEFERC8 && !ZF_TAB8ALWAYS
            }
#endif
        }
#if ZF_ROW && ZF_ROWGATE
        if (best < ZF_ROWGATE && cand4 && (ip - anchor) >= (size_t)ZF_ROWLIT) {
            uint32_t cand = zprev[(cand4 - 1) & ringMask];
            int steps = 0;
            while (cand != ZF_INVALID && steps < ZF_ROWSTEPS) {
                if (cand >= ip || (size_t)cand + ringMask + 1 <= ip) break;
                uint32_t nxt = zprev[cand & ringMask];
#if ZF_ROWPF
                if (nxt != ZF_INVALID && nxt < ip) {
                    __builtin_prefetch(src + nxt, 0, 0);
                    __builtin_prefetch(&zprev[nxt & ringMask], 0, 0);
                }
#endif
                if (ld32(src + cand) == p4) {
                    int l = mlen_at(src + ip, src + cand, max);
                    if (l > best) { best = l; bestOff = (uint32_t)(ip - cand); bestRep = -1; }
                }
                cand = nxt;
                steps++;
                if (best >= ZF_ROWBREAK) break;
            }
        }
#endif
        if (have8 && best < ZF_TAB8SKIP) tab8[h8] = (uint32_t)ip + 1;
#if ZF_FARMIN
        /* Cache-aware acceptance: past the near window a match must be
         * long enough to amortize the cold source line it will touch at
         * decode time; otherwise drop it and emit literals. */
        if (best >= ZF_MINMATCH && ZF_ROWWIN && (size_t)bestOff > (size_t)g_zf_rowwin &&
            best < ZF_FARMIN) {
            best = 0; bestRep = -1; bestOff = 0;
        }
#endif
        if (best >= ZF_MINMATCH) {
#if ZF_LAZY_FULL
            if (!mdx_probing && ip + 1 + ZF_MINMATCH <= n) {
                mdx_probing = 1;
                mdx_sbest[mdx_nd] = best; mdx_srep[mdx_nd] = bestRep;
                mdx_soff[mdx_nd] = bestOff; mdx_sip[mdx_nd] = ip;
                mdx_nd++;
                ip++;
                goto mdx_find;
            }
            if (mdx_probing) {
                mdx_nd--;
                if (best > mdx_sbest[mdx_nd] + 1) {
                    /* the ip+1 match wins: keep it (tables already hold
                     * ip+1's insert, which is now a past position) */
                    if (mdx_nd < ZF_LAZY_DEPTH && ip + 1 + ZF_MINMATCH <= n) {
                        mdx_sbest[mdx_nd] = best; mdx_srep[mdx_nd] = bestRep;
                        mdx_soff[mdx_nd] = bestOff; mdx_sip[mdx_nd] = ip;
                        mdx_nd++;
                        ip++;
                        goto mdx_find;
                    }
                    mdx_probing = 0; mdx_nd = 0;
                } else {
                    ip = mdx_sip[mdx_nd];
                    best = mdx_sbest[mdx_nd]; bestRep = mdx_srep[mdx_nd]; bestOff = mdx_soff[mdx_nd];
                    max = (int)(n - ip);
                    mdx_probing = 0; mdx_nd = 0;
                }
            }
#endif
            if (best >= ZF_MLENCAP)
                best = mlen_at(src + ip, src + ip - bestOff, max);
#if !ZF_LAZY_FULL
#if ZF_LAZYSKIPBEST < 1000000
            if (best < ZF_LAZYSKIPBEST) {
#endif
#if ZF_LAZY_MODE == 4
            /* partial lazy: rep0 + tab4 head only at ip+1 */
            if (ip + 1 + ZF_MINMATCH <= n) {
                size_t p1 = ip + 1;
                uint32_t p41 = ld32(src + p1);
                int best2 = 0;
                int max2 = max - 1; /* p1 = ip+1 */
                if (reps[0] <= p1 && ld32(src + p1 - reps[0]) == p41) {
                    int l = mlen_at(src + p1, src + p1 - reps[0], max2);
                    if (l > best2) best2 = l;
                }
                if (best2 < 24) {
#if ZF_SLOT2
                    uint32_t cv = tab4[hash4f(p41, ZF_HB4) * 2];
#else
                    uint32_t cv = tab4[hash4f(p41, ZF_HB4)];
#endif
                    if (cv) { size_t q = (size_t)cv - 1;
#if ZF_FIRST8
                        uint64_t b0 = ld64(src + q);
                        if ((uint32_t)b0 == p41) {
                            int l = mlen_capb(src + p1, src + q, max2, (best + 2 < ZF_LAZYCAPABS ? best + 2 : ZF_LAZYCAPABS), b0);
#else
                        if (ld32(src + q) == p41) {
                            int l = mlen_cap(src + p1, src + q, max2, (best + 2 < ZF_LAZYCAPABS ? best + 2 : ZF_LAZYCAPABS));
#endif
                            if (l > best2) best2 = l;
                        } }
                }
                if (best2 > best + 1 && best2 >= ZF_MINMATCH) { ip++; misses = 0; continue; }
            }
#elif ZF_LAZY_MODE == 3 || ZF_LAZY_MODE == 5
            if (max > ZF_MINMATCH) { /* ip+1+MINMATCH <= n */
                size_t p1 = ip + 1;
                uint32_t p41 = ld32(src + p1);
                int best2 = 0;
                int max2 = max - 1; /* p1 = ip+1 */
#if !ZF_FIRST8 && !ZF_REPSEARLY && !ZF_LAZYEXIT && ZF_LAZY_MODE == 3
#if ZF_BEAT2
#define ZF_REPTEST_LAZY(RI) do { uint32_t d = reps[RI]; if (d <= p1 && ld32(src + p1 - d) == p41 && !(best2 >= ZF_MINMATCH && best2 < max2 && src[p1 + best2] != src[p1 - d + best2])) { int l = mlen_cap(src + p1, src + p1 - d, max2, (best + 2 < ZF_LAZYCAPABS ? best + 2 : ZF_LAZYCAPABS)); if (l > best2) best2 = l; } } while (0)
#else
#define ZF_REPTEST_LAZY(RI) do { uint32_t d = reps[RI]; if (d <= p1 && ld32(src + p1 - d) == p41) { int l = mlen_cap(src + p1, src + p1 - d, max2, (best + 2 < ZF_LAZYCAPABS ? best + 2 : ZF_LAZYCAPABS)); if (l > best2) best2 = l; } } while (0)
#endif
#if ZF_PEEL8
#if ZF_BEAT2
#define ZF_REPTEST_LAZY2(RI) do { uint32_t d = reps[RI]; if (ld32(src + p1 - d) == p41 && !(best2 >= ZF_MINMATCH && best2 < max2 && src[p1 + best2] != src[p1 - d + best2])) { int l = mlen_cap(src + p1, src + p1 - d, max2, (best + 2 < ZF_LAZYCAPABS ? best + 2 : ZF_LAZYCAPABS)); if (l > best2) best2 = l; } } while (0)
#else
#define ZF_REPTEST_LAZY2(RI) do { uint32_t d = reps[RI]; if (ld32(src + p1 - d) == p41) { int l = mlen_cap(src + p1, src + p1 - d, max2, (best + 2 < ZF_LAZYCAPABS ? best + 2 : ZF_LAZYCAPABS)); if (l > best2) best2 = l; } } while (0)
#endif
#if ZF_LAZYEXIT2 && ZF_LAZYEXIT2_REPS
                if (ip < 8) { ZF_REPTEST_LAZY(0); if (best2 <= best + 1) { ZF_REPTEST_LAZY(1); if (best2 <= best + 1) { ZF_REPTEST_LAZY(2); if (best2 <= best + 1) ZF_REPTEST_LAZY(3); } } }
                else { ZF_REPTEST_LAZY2(0); if (best2 <= best + 1) { ZF_REPTEST_LAZY2(1); if (best2 <= best + 1) { ZF_REPTEST_LAZY2(2); if (best2 <= best + 1) ZF_REPTEST_LAZY2(3); } } }
#else
                if (ip < 8) { ZF_REPTEST_LAZY(0); ZF_REPTEST_LAZY(1); ZF_REPTEST_LAZY(2); ZF_REPTEST_LAZY(3); }
                else { ZF_REPTEST_LAZY2(0); ZF_REPTEST_LAZY2(1); ZF_REPTEST_LAZY2(2); ZF_REPTEST_LAZY2(3); }
#endif
#undef ZF_REPTEST_LAZY2
#else
                ZF_REPTEST_LAZY(0); ZF_REPTEST_LAZY(1); ZF_REPTEST_LAZY(2); ZF_REPTEST_LAZY(3);
#endif
#undef ZF_REPTEST_LAZY
#else
                for (int r = 0; r < 4; r++) {
#if ZF_REPSEARLY
                    if (r && best2 >= ZF_REPSEARLY) break;
#endif
#if ZF_LAZY_MODE == 5
                    if (r && best >= 8) break;
#endif
                    uint32_t d = reps[r];
                    if (d > p1) continue;
#if ZF_FIRST8
                    uint64_t b0 = ld64(src + p1 - d);
                    if ((uint32_t)b0 != p41) continue;
                    int l = mlen_capb(src + p1, src + p1 - d, max2, (best + 2 < ZF_LAZYCAPABS ? best + 2 : ZF_LAZYCAPABS), b0);
#else
                    if (ld32(src + p1 - d) != p41) continue;
                    int l = mlen_cap(src + p1, src + p1 - d, max2, (best + 2 < ZF_LAZYCAPABS ? best + 2 : ZF_LAZYCAPABS));
#endif
                    if (l > best2) best2 = l;
#if ZF_LAZYEXIT
                    if (best2 > best + 1) break;
#endif
                }
#endif
                #if ZF_LAZYEXIT || ZF_LAZYEXIT2
                if (best2 <= best + 1 && best2 < 24) {
#else
                if (best2 < 24) {
#endif
#if ZF_SLOT2
                    uint32_t cv = tab4[hash4f(p41, ZF_HB4) * 2];
#else
                    uint32_t cv = tab4[hash4f(p41, ZF_HB4)];
#endif
                    if (cv) { size_t q = (size_t)cv - 1;
#if ZF_FIRST8
                        uint64_t b0 = ld64(src + q);
                        if ((uint32_t)b0 == p41) {
                            int l = mlen_capb(src + p1, src + q, max2, (best + 2 < ZF_LAZYCAPABS ? best + 2 : ZF_LAZYCAPABS), b0);
#else
                        if (ld32(src + q) == p41) {
                            int l = mlen_cap(src + p1, src + q, max2, (best + 2 < ZF_LAZYCAPABS ? best + 2 : ZF_LAZYCAPABS));
#endif
                            if (l > best2) best2 = l;
                        } }
#if ZF_LAZY_MODE == 5
                    if (best < 8 && best2 < 24 && p1 + 8 <= n) {
#else
                    if (best2 < 24 && max2 >= 8) {
#endif
                        uint32_t cv8 = tab8[hash8f(ld64(src + p1), ZF_HB8)];
                        if (cv8) { size_t q = (size_t)cv8 - 1;
#if ZF_FIRST8
                            uint64_t b0 = ld64(src + q);
                            if ((uint32_t)b0 == p41) {
                                int l = mlen_capb(src + p1, src + q, max2, (best + 2 < ZF_LAZYCAPABS ? best + 2 : ZF_LAZYCAPABS), b0);
#else
                            if (ld32(src + q) == p41) {
                                int l = mlen_cap(src + p1, src + q, max2, (best + 2 < ZF_LAZYCAPABS ? best + 2 : ZF_LAZYCAPABS));
#endif
                                if (l > best2) best2 = l;
                            } }
                    }
                }
                if (best2 > best + 1 && best2 >= ZF_MINMATCH) { ip++; misses = 0; continue; }
            }
#elif ZF_LAZY_MODE != 0
            /* lazy: reps-only probe at ip+1 */
            if (ip + 1 + ZF_MINMATCH <= n) {
                int ri2 = -1; uint32_t off2 = 0;
                int len2 = find_reps_only(src, n, ip + 1, reps, &ri2, &off2);
                if (len2 > best + 1 && len2 >= ZF_MINMATCH) { ip++; misses = 0; continue; }
            }
#endif
#if ZF_LAZYSKIPBEST < 1000000
            }
#endif
#endif /* !ZF_LAZY_FULL */
#ifndef ZF_INSORIG
#define ZF_INSORIG 0
#endif
#if ZF_LAZY_FULL
            mdx_emit: ;
#endif
            size_t ip0 = ip;
            (void)ip0;
            /* backward extension over the literal run */
#ifndef ZF_NOBACKEXT
            size_t q = ip - bestOff;
            while (ip > anchor && q > 0 && src[ip - 1] == src[q - 1]) { ip--; q--; best++; }
#endif
            seqs[ns].ll = (uint32_t)(ip - anchor);
            seqs[ns].ml = (uint32_t)best;
            seqs[ns].off = bestOff;
            ns++;
            if (bestRep < 0) {
                reps[3] = reps[2]; reps[2] = reps[1]; reps[1] = reps[0]; reps[0] = bestOff;
            } else if (bestRep > 0) {
#if ZF_REPSMAIN <= 4
                switch (bestRep) {
                case 1: { uint32_t v = reps[1]; reps[1] = reps[0]; reps[0] = v; break; }
                case 2: { uint32_t v = reps[2]; reps[2] = reps[1]; reps[1] = reps[0]; reps[0] = v; break; }
                default: { uint32_t v = reps[3]; reps[3] = reps[2]; reps[2] = reps[1]; reps[1] = reps[0]; reps[0] = v; break; }
                }
#else
                uint32_t v = reps[bestRep];
                for (int r = bestRep; r > 0; r--) reps[r] = reps[r - 1];
                reps[0] = v;
#endif
            }
#if ZF_INSLIMIT
            for (int k = 1; k <= ZF_INSLIMIT; k++) {
#if ZF_INSORIG
                size_t pos = ip0 + (size_t)k;
#else
                size_t pos = ip + (size_t)k;
#endif
                /* Guard: pos must stay strictly inside the emitted match
                 * (pos < ip + best).  At INSLIMIT <= 3 this is implied by
                 * best >= ZF_MINMATCH = 4; at INSLIMIT 4/5 a best == 4
                 * match would otherwise insert its own end position and
                 * the next iteration would read it back as a candidate
                 * with offset 0 (corrupt stream).  No-op for shipped. */
                if ((size_t)k < (size_t)best && pos + ZF_MINMATCH <= n) {
#if ZF_SLOT2
                    { uint32_t hh = hash4f(ld32(src + pos), ZF_HB4) * 2;
                      if (tab4[hh] != (uint32_t)pos + 1) { tab4[hh+1] = tab4[hh]; tab4[hh] = (uint32_t)pos + 1; } }
#elif ZF_ROW
                    { uint32_t hh = hash4f(ld32(src + pos), ZF_HB4);
                      if (tab4[hh] != (uint32_t)pos + 1) {
                          zprev[pos & ringMask] = tab4[hh] ? tab4[hh] - 1 : ZF_INVALID;
                          tab4[hh] = (uint32_t)pos + 1;
                      } }
#else
                    tab4[hash4f(ld32(src + pos), ZF_HB4)] = (uint32_t)pos + 1;
#endif
#if ZF_INSLIMIT8
                    if (pos + 8 <= n) tab8[hash8f(ld64(src + pos), ZF_HB8)] = (uint32_t)pos + 1;
#endif
                }
            }
#endif
            size_t end = ip + (size_t)best;
            ip = end;
            anchor = ip;
            misses = 0;
            /* tail inserts */
#if ZF_NOTAIL
            if (0)
#endif
            for (int k = 2; k >= 1; k--) {
                size_t pos = end - (size_t)k;
                if (pos + ZF_MINMATCH <= n && (size_t)k + ZF_INSLIMIT < (size_t)best) {
#if ZF_SLOT2
                    { uint32_t hh = hash4f(ld32(src + pos), ZF_HB4) * 2;
                      if (tab4[hh] != (uint32_t)pos + 1) { tab4[hh+1] = tab4[hh]; tab4[hh] = (uint32_t)pos + 1; } }
#elif ZF_ROW
                    { uint32_t hh = hash4f(ld32(src + pos), ZF_HB4);
                      if (tab4[hh] != (uint32_t)pos + 1) {
                          zprev[pos & ringMask] = tab4[hh] ? tab4[hh] - 1 : ZF_INVALID;
                          tab4[hh] = (uint32_t)pos + 1;
                      } }
#else
                    tab4[hash4f(ld32(src + pos), ZF_HB4)] = (uint32_t)pos + 1;
#endif
#if !ZF_NOTAIL8
                    if (pos + 8 <= n) tab8[hash8f(ld64(src + pos), ZF_HB8)] = (uint32_t)pos + 1;
#endif
                }
            }
        } else {
#if ZF_LAZY_FULL
            if (mdx_probing) {
                /* probe at ip found nothing: roll back to the saved
                 * match and emit it */
                mdx_probing = 0;
                mdx_nd--;
                ip = mdx_sip[mdx_nd];
                best = mdx_sbest[mdx_nd]; bestRep = mdx_srep[mdx_nd]; bestOff = mdx_soff[mdx_nd];
                max = (int)(n - ip);
                mdx_nd = 0;
                goto mdx_emit;
            }
#endif
#if ZF_NOSTEP
            ip += 1;
#else
            ip += 1 + (misses >> ZF_STEPSHIFT);
            if (misses < ZF_MISSCAP) misses++;
#endif
        }
    }

    /* counting + symbol arrays */
    uint8_t *llSyms = (uint8_t *)malloc(ns ? ns : 1);
    uint8_t *mlSyms = (uint8_t *)malloc(ns ? ns : 1);
    uint8_t *ofSyms = (uint8_t *)malloc(ns ? ns : 1);
    uint8_t *ofRk = (uint8_t *)malloc(ns ? ns : 1);
    uint32_t llCnt[ZF_MAXSYM] = {0}, mlCnt[ZF_MAXSYM] = {0}, ofCnt[ZF_MAXSYM] = {0};
    uint64_t sum_ml = 0;
    uint32_t litFreq[256] = {0};
    uint32_t litFreq0[256] = {0};
    if (!llSyms || !mlSyms || !ofSyms || !ofRk) {
        free(seqs); free(tab4); free(tab8); free(zprev); free(llSyms); free(mlSyms); free(ofSyms); free(ofRk);
        g_zf_error = "oom syms"; return 0;
    }
    {
        size_t pos = 0;
        uint32_t e0 = 1, e1 = 2, e2 = 4, e3 = 8;
        for (size_t i = 0; i < ns; i++) {
            int s;
            s = zll_sym(seqs[i].ll); llSyms[i] = (uint8_t)s; llCnt[s]++;
            s = zml_sym(seqs[i].ml); mlSyms[i] = (uint8_t)s; mlCnt[s]++;
            uint32_t offi = seqs[i].off;
            int rk = (e0 == offi) ? 0 : (e1 == offi) ? 1 : (e2 == offi) ? 2 : -1;
            if (rk >= 0) {
                ofSyms[i] = 0; ofCnt[0]++; ofRk[i] = (uint8_t)rk;
                if (rk == 1) { uint32_t v = e1; e1 = e0; e0 = v; }
                else if (rk == 2) { uint32_t v = e2; e2 = e1; e1 = e0; e0 = v; }
            } else {
                s = sym_of(offi); ofSyms[i] = (uint8_t)s; ofCnt[s]++;
                e3 = e2; e2 = e1; e1 = e0; e0 = offi;
            }
            if (ZF_LITCTX && i == 0) { for (uint32_t k = 0; k < seqs[i].ll; k++) litFreq0[src[pos + k]]++; }
            else { for (uint32_t k = 0; k < seqs[i].ll; k++) litFreq[src[pos + k]]++; }
            pos += seqs[i].ll + seqs[i].ml;
            sum_ml += seqs[i].ml;
        }
        {
            size_t tail0 = pos;
            for (; pos < n; pos++) {
#if ZF_LITCTX == 2
                if (pos - tail0 >= 8192) litFreq0[src[pos]]++;
                else
#endif
                litFreq[src[pos]]++;
            }
        }
    }

    RansTab llTab, mlTab, ofTab;
    if (fmt != 5) {
        rans_build(&llTab, llCnt, ZF_MAXSYM);
        rans_build(&mlTab, mlCnt, ZF_MAXSYM);
        rans_build(&ofTab, ofCnt, ZF_MAXSYM);
    }

    uint8_t litLenArr[256];
    HuffEnc huff;
    int singleLit = -1;
    if (fmt == 5) {
        int cnt = 0, last = 0;
        for (int i = 0; i < 256; i++) if (litFreq[i]) { cnt++; last = i; }
        if (cnt <= 1) {
            memset(litLenArr, 0, sizeof(litLenArr));
            memset(&huff, 0, sizeof(huff));
            singleLit = cnt ? last : 0;
        } else {
            huff_lengths(litFreq, 256, litLenArr, LIT_MAXBITS);
            huff_enc_init(&huff, litLenArr, 256);
        }
    } else {
        huff_lengths(litFreq, 256, litLenArr, LIT_MAXBITS);
        huff_enc_init(&huff, litLenArr, 256);
    }
    uint8_t litLenArr0[256];
    HuffEnc huff0;
    memset(&huff0, 0, sizeof(huff0));
    if (ZF_LITCTX) {
        huff_lengths(litFreq0, 256, litLenArr0, LIT_MAXBITS);
        huff_enc_init(&huff0, litLenArr0, 256);
    }
    uint8_t llLens[ZNLL], mlLens[ZNML], ofLens[ZNOF];
    HuffEnc llH, mlH, ofH;
    int singleLL = -1, singleML = -1, singleOF = -1;
    memset(&llH, 0, sizeof(llH)); memset(&mlH, 0, sizeof(mlH)); memset(&ofH, 0, sizeof(ofH));
    uint8_t *pairLens = NULL;
    HuffEncBig *pairH = NULL;
    int singlePair = -1;
    int seqMode = 0;
    if (fmt == 5) {
        int cnt, last;
        cnt = 0; last = 0; for (int i = 0; i < ZNLL; i++) if (llCnt[i]) { cnt++; last = i; }
        if (cnt <= 1) { memset(llLens, 0, sizeof(llLens)); singleLL = cnt ? last : 0; }
        else { huff_lengths(llCnt, ZNLL, llLens, LT_BITS); huff_enc_init_canon(&llH, llLens, ZNLL); }
        cnt = 0; last = 0; for (int i = 0; i < ZNML; i++) if (mlCnt[i]) { cnt++; last = i; }
        if (cnt <= 1) { memset(mlLens, 0, sizeof(mlLens)); singleML = cnt ? last : 0; }
        else { huff_lengths(mlCnt, ZNML, mlLens, LT_BITS); huff_enc_init_canon(&mlH, mlLens, ZNML); }
        cnt = 0; last = 0; for (int i = 0; i < ZNOF; i++) if (ofCnt[i]) { cnt++; last = i; }
        if (cnt <= 1) { memset(ofLens, 0, sizeof(ofLens)); singleOF = cnt ? last : 0; }
        else { huff_lengths(ofCnt, ZNOF, ofLens, LT_BITS); huff_enc_init_canon(&ofH, ofLens, ZNOF); }
        uint32_t *pairCnt = (uint32_t *)calloc(ZNPAIR, sizeof(uint32_t));
        pairLens = (uint8_t *)malloc(ZNPAIR);
        pairH = (HuffEncBig *)malloc(sizeof(HuffEncBig));
        if (!pairCnt || !pairLens || !pairH) {
            free(pairCnt); free(pairLens); free(pairH);
            free(seqs); free(tab4); free(tab8); free(zprev); free(llSyms); free(mlSyms); free(ofSyms); free(ofRk);
            g_zf_error = "oom pair tables"; return 0;
        }
        for (size_t i = 0; i < ns; i++) pairCnt[(size_t)llSyms[i] * ZNML + mlSyms[i]]++;
        cnt = 0; last = 0;
        for (int i = 0; i < ZNPAIR; i++) if (pairCnt[i]) { cnt++; last = i; }
        if (cnt <= 1) {
            memset(pairLens, 0, ZNPAIR);
            memset(pairH, 0, sizeof(HuffEncBig));
            singlePair = cnt ? last : 0;
        } else {
            huff_lengths_big(pairCnt, ZNPAIR, pairLens, JT_BITS);
            huff_enc_init_canon_big(pairH, pairLens, ZNPAIR);
        }
        free(pairCnt);
        /* ZF5 always uses the joint (LL,ML) sequence table. */
        seqMode = 1;
    }

    /* streams */
    size_t litCap = (fmt == 5) ? (n + n / 2 + 4096) : (n + n / 8 + 4096);
    uint8_t *litBuf = (uint8_t *)malloc(litCap);
    uint8_t *extraBuf = NULL, *llBuf = NULL, *mlBuf = NULL, *ofBuf = NULL;
    uint8_t *sharedBuf = NULL;
    uint8_t *litRaw = NULL;
    size_t sharedCap = 0;
    size_t totlit = n - (size_t)sum_ml;
    TansTab llT, mlT, ofT;
    /* Only the fmt-4/5 paths build these, but they are freed
     * unconditionally: without zero-init, fmt-3 streams free stack
     * garbage (latent UB that LTO happened to hide).  free(NULL) is a
     * no-op, so this changes no stream. */
    TansEnc llE = {0}, mlE = {0}, ofE = {0};
    if (fmt == 4 || fmt == 5) {
        /* worst case per sequence: 3 symbols (<=12 bits each) + extras
         * (<=31 bits each, +2 for a rep) = 131 bits; pad 16 B for the
         * branchless refill's 8-byte loads. */
        sharedCap = ns * 18 + 64;
        sharedBuf = (uint8_t *)malloc(sharedCap + 16);
        if (!litBuf || !sharedBuf) {
            free(seqs); free(tab4); free(tab8); free(zprev); free(llSyms); free(mlSyms); free(ofSyms); free(ofRk);
            free(pairLens); free(pairH);
            free(litBuf); free(sharedBuf);
            g_zf_error = "oom streams"; return 0;
        }
    } else {
        extraBuf = (uint8_t *)malloc(ns * 12 + 4096);
        size_t ransCap = ns * 2 + 4096;
        llBuf = (uint8_t *)malloc(ransCap);
        mlBuf = (uint8_t *)malloc(ransCap);
        ofBuf = (uint8_t *)malloc(ransCap);
        if (!litBuf || !extraBuf || !llBuf || !mlBuf || !ofBuf) {
            free(seqs); free(tab4); free(tab8); free(zprev); free(llSyms); free(mlSyms); free(ofSyms); free(ofRk);
            free(pairLens); free(pairH);
            free(litBuf); free(extraBuf); free(llBuf); free(mlBuf); free(ofBuf);
            g_zf_error = "oom streams"; return 0;
        }
    }
    size_t litLen = 0, extraLen = 0, llLen = 0, mlLen = 0, ofLen = 0, sharedLen = 0;
    uint32_t llState = 0, mlState = 0, ofState = 0;
    uint16_t tansStates[3] = {0, 0, 0};
    if (fmt == 5) {
        if (singleLit >= 0) {
            litLen = 0;
        } else {
            litRaw = (uint8_t *)malloc(totlit ? totlit : 1);
            if (!litRaw) {
                free(seqs); free(tab4); free(tab8); free(zprev); free(llSyms); free(mlSyms); free(ofSyms); free(ofRk);
                free(pairLens); free(pairH);
                free(litBuf); free(sharedBuf);
                g_zf_error = "oom litraw"; return 0;
            }
            size_t pos = 0, lw = 0;
            for (size_t i = 0; i < ns; i++) {
                for (uint32_t k = 0; k < seqs[i].ll; k++) litRaw[lw++] = src[pos + k];
                pos += seqs[i].ll + seqs[i].ml;
            }
            for (; pos < n; pos++) litRaw[lw++] = src[pos];
            litLen = zf5_encode_literals(litRaw, totlit, &huff, litBuf, litCap);
        }
    } else {
        BitW bw; bw.p = litBuf; bw.end = litBuf + (n + n / 8 + 4096); bw.buf = 0; bw.n = 0;
        size_t pos = 0;
        for (size_t i = 0; i < ns; i++) {
            const HuffEnc *he = (ZF_LITCTX && i == 0) ? &huff0 : &huff;
            for (uint32_t k = 0; k < seqs[i].ll; k++) bw_sym(&bw, he, src[pos + k]);
            pos += seqs[i].ll + seqs[i].ml;
        }
#if ZF_LITCTX == 2
        {
            size_t tail0 = pos;
            for (; pos < n; pos++)
                bw_sym(&bw, (pos - tail0 >= 8192) ? &huff0 : &huff, src[pos]);
        }
#else
        for (; pos < n; pos++) bw_sym(&bw, &huff, src[pos]);
#endif
        bw_flush(&bw);
        litLen = (size_t)(bw.p - litBuf);
    }
    if (fmt == 4) {
        if (tans_build(&llE, &llT, &llTab) || tans_build(&mlE, &mlT, &mlTab) || tans_build(&ofE, &ofT, &ofTab)) {
            g_zf_error = "tans build"; return 0;
        }
        zf4_encode_shared(seqs, ns, llSyms, mlSyms, ofSyms, ofRk,
                          &llE, &mlE, &ofE, &llT, &mlT, &ofT, sharedBuf, sharedCap,
                          &sharedLen, tansStates);
        /* 8 B of trailing zeros: the decoder's branchless 8-byte refill
         * loads may reach past the last consumed byte. */
        memset(sharedBuf + sharedLen, 0, 8);
        sharedLen += 8;
    } else if (fmt == 5) {
        if (seqMode == 1) {
            zf5_encode_shared_huff_joint(seqs, ns, llSyms, mlSyms, ofSyms, ofRk,
                                         pairH, &ofH, sharedBuf, sharedCap, &sharedLen);
        } else {
            zf5_encode_shared_huff_sep(seqs, ns, llSyms, mlSyms, ofSyms, ofRk,
                                       &llH, &mlH, &ofH, sharedBuf, sharedCap, &sharedLen);
        }
    } else {
    {
        BitW bw; bw.p = extraBuf; bw.end = extraBuf + (ns * 12 + 4096); bw.buf = 0; bw.n = 0;
        for (size_t i = 0; i < ns; i++) {
            int s = llSyms[i];
            bw_put(&bw, seqs[i].ll - ZLL_BASE[s], ZLL_BITS[s]);
            s = mlSyms[i];
            bw_put(&bw, seqs[i].ml - ZML_BASE[s], ZML_BITS[s]);
            if (ofSyms[i] == 0) {
                bw_put(&bw, (uint32_t)ofRk[i], 2);
            } else {
                s = ofSyms[i];
                bw_put(&bw, seqs[i].off - sym_base(s), sym_bits(s));
            }
        }
        bw_flush(&bw);
        extraLen = (size_t)(bw.p - extraBuf);
    }
    llState = rans_encode(&llTab, llSyms, ns, llBuf, &llLen);
    mlState = rans_encode(&mlTab, mlSyms, ns, mlBuf, &mlLen);
    ofState = rans_encode(&ofTab, ofSyms, ns, ofBuf, &ofLen);
    }

    /* header v2/v3: magic + varint lengths/count + tables + rANS states */
    uint8_t *op = dst;
#if ZF_HDR3
    /* v3: the OF stream length is the remainder of the frame, table
     * entries use delta/bitmap symbol lists with the last frequency
     * implied, literal lengths are nibble-packed, and degenerate
     * rANS tables imply their (unchanged) RANS_L state. */
    memcpy(op, fmt == 5 ? "ZF5\0" : (fmt == 4 ? "ZF4\0" : "ZF3\0"), 4); op += 4;
    put_varint(&op, n);
    put_varint(&op, ns);
    put_varint(&op, litLen);
    if (fmt == 5) {
        put_varint(&op, totlit);
        put_varint(&op, sharedLen);
    } else if (fmt != 4) {
    put_varint(&op, extraLen);
    put_varint(&op, llLen);
    put_varint(&op, mlLen);
    }
#if ZF_TWOPASS
    put_varint(&op, (uint64_t)n - sum_ml);
#endif
    if (fmt == 5) {
        *op++ = (uint8_t)seqMode;
        op = zf5_put_lens(op, litLenArr, 256, singleLit);
        if (seqMode == 1) {
            op = zf5_put_joint_lens(op, pairLens, ZNPAIR, singlePair);
        } else {
            op = zf5_put_lens(op, llLens, ZNLL, singleLL);
            op = zf5_put_lens(op, mlLens, ZNML, singleML);
        }
        op = zf5_put_lens(op, ofLens, ZNOF, singleOF);
    } else {
        const RansTab *tabs[3] = {&llTab, &mlTab, &ofTab};
        uint32_t states3[3] = {llState, mlState, ofState};
        int tabCnt3[3];
        for (int t = 0; t < 3; t++) {
            int cnt = 0;
            for (int i = 0; i < ZF_MAXSYM; i++) if (tabs[t]->freq[i]) cnt++;
            tabCnt3[t] = cnt;
            *op++ = (uint8_t)cnt;
            if (cnt == 0) continue;
            if (cnt == 1) {
                /* single symbol: freq is forced to 1<<RANS_SCALE and the
                 * state stays RANS_L, so only the symbol byte is stored */
                for (int i = 0; i < ZF_MAXSYM; i++) if (tabs[t]->freq[i]) { *op++ = (uint8_t)i; break; }
                continue;
            }
            if (cnt <= 8) {
                int prev = -1;
                for (int i = 0; i < ZF_MAXSYM; i++) if (tabs[t]->freq[i]) {
                    *op++ = (uint8_t)(i - prev - 1); prev = i;
                }
            } else {
                uint64_t bm = 0;
                for (int i = 0; i < ZF_MAXSYM; i++) if (tabs[t]->freq[i]) bm |= 1ull << i;
                for (int k = 0; k < 8; k++) *op++ = (uint8_t)(bm >> (8 * k));
            }
            int seen = 0;
            for (int i = 0; i < ZF_MAXSYM; i++) if (tabs[t]->freq[i]) {
                if (++seen == cnt) break;            /* last freq implied */
                put_varint(&op, tabs[t]->freq[i]);
            }
        }
        /* literal code lengths: 0=dense nibbles, 1=bitmap+nibbles,
         * 2=sparse (sym delta, len) pairs */
        for (int ctx = 0; ctx < (ZF_LITCTX ? 2 : 1); ctx++) {
            const uint8_t *lens = ctx == 0 ? litLenArr : litLenArr0;
            int cnt = 0;
            for (int i = 0; i < 256; i++) if (lens[i]) cnt++;
            int cDense = (cnt == 256) ? 1 + 128 : 0x7fffffff;
            int cBitmap = 1 + 32 + (cnt + 1) / 2;
            int cDelta = 1 + 1 + 2 * cnt;
            if (cDense <= cBitmap && cDense <= cDelta) {
                *op++ = 0;
                for (int i = 0; i < 256; i += 2) *op++ = (uint8_t)(lens[i] | (lens[i + 1] << 4));
            } else if (cBitmap <= cDelta) {
                *op++ = 1;
                uint8_t bm[32];
                memset(bm, 0, sizeof(bm));
                for (int i = 0; i < 256; i++) if (lens[i]) bm[i >> 3] |= (uint8_t)(1u << (i & 7));
                memcpy(op, bm, 32); op += 32;
                int hi = 0;
                for (int i = 0; i < 256; i++) if (lens[i]) {
                    if (!hi) { *op = lens[i]; hi = 1; }
                    else { *op++ |= (uint8_t)(lens[i] << 4); hi = 0; }
                }
                if (hi) op++;
            } else {
                *op++ = 2;
                *op++ = (uint8_t)cnt;
                int prev = -1;
                for (int i = 0; i < 256; i++) if (lens[i]) {
                    *op++ = (uint8_t)(i - prev - 1);
                    *op++ = lens[i];
                    prev = i;
                }
            }
        }
        for (int t = 0; t < 3; t++) {
            if (tabCnt3[t] >= 2) {
                if (fmt == 4 || fmt == 5) { op[0] = (uint8_t)tansStates[t]; op[1] = (uint8_t)(tansStates[t] >> 8); op += 2; }
                else { st32(op, states3[t]); op += 4; }
            }
        }
    }
#else
    memcpy(op, "ZF2\0", 4); op += 4;
    put_varint(&op, n);
    put_varint(&op, ns);
    put_varint(&op, litLen);
    put_varint(&op, extraLen);
    put_varint(&op, llLen);
    put_varint(&op, mlLen);
    put_varint(&op, ofLen);
#if ZF_TWOPASS
    put_varint(&op, (uint64_t)n - sum_ml);
#endif
    st32(op, llState); op += 4;
    st32(op, mlState); op += 4;
    st32(op, ofState); op += 4;
    /* sparse freq tables: u16 cnt + cnt*(u8 sym, u16 freq) per stream */
    const RansTab *tabs[3] = {&llTab, &mlTab, &ofTab};
    for (int t = 0; t < 3; t++) {
        int cnt = 0;
        for (int i = 0; i < ZF_MAXSYM; i++) if (tabs[t]->freq[i]) cnt++;
        op[0] = (uint8_t)cnt; op[1] = (uint8_t)(cnt >> 8); op += 2;
        if (cnt == 1) {
            /* single symbol: freq is forced to 1<<RANS_SCALE by the
             * normalization, so only the symbol byte is stored */
            for (int i = 0; i < ZF_MAXSYM; i++) if (tabs[t]->freq[i]) { *op++ = (uint8_t)i; break; }
        } else {
            for (int i = 0; i < ZF_MAXSYM; i++) if (tabs[t]->freq[i]) {
                *op++ = (uint8_t)i;
                op[0] = (uint8_t)tabs[t]->freq[i]; op[1] = (uint8_t)(tabs[t]->freq[i] >> 8); op += 2;
            }
        }
    }
    /* sparse literal code lengths: u16 cnt + cnt*(u8 sym, u8 len) */
    {
        int cnt = 0;
        for (int i = 0; i < 256; i++) if (litLenArr[i]) cnt++;
        op[0] = (uint8_t)cnt; op[1] = (uint8_t)(cnt >> 8); op += 2;
        for (int i = 0; i < 256; i++) if (litLenArr[i]) { *op++ = (uint8_t)i; *op++ = litLenArr[i]; }
    }
    if (ZF_LITCTX) {
        int cnt = 0;
        for (int i = 0; i < 256; i++) if (litLenArr0[i]) cnt++;
        op[0] = (uint8_t)cnt; op[1] = (uint8_t)(cnt >> 8); op += 2;
        for (int i = 0; i < 256; i++) if (litLenArr0[i]) { *op++ = (uint8_t)i; *op++ = litLenArr0[i]; }
    }
#endif
    memcpy(op, litBuf, litLen); op += litLen;
    if (fmt == 4) {
        memcpy(op, sharedBuf, sharedLen); op += sharedLen;
    } else if (fmt == 5) {
        memcpy(op, sharedBuf, sharedLen); op += sharedLen;
        memset(op, 0, 8); op += 8;
    } else {
    memcpy(op, extraBuf, extraLen); op += extraLen;
    memcpy(op, llBuf, llLen); op += llLen;
    memcpy(op, mlBuf, mlLen); op += mlLen;
    memcpy(op, ofBuf, ofLen); op += ofLen;
    }

    free(seqs); free(tab4); free(tab8); free(zprev);
    free(llSyms); free(mlSyms); free(ofSyms); free(ofRk);
    free(pairLens); free(pairH);
    free(litBuf); free(extraBuf); free(llBuf); free(mlBuf); free(ofBuf); free(sharedBuf);
    free(litRaw);
    free(llE.enc); free(mlE.enc); free(ofE.enc);
    return (size_t)(op - dst);
}

static uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }

static __attribute__((always_inline)) inline void zf_copy_match(uint8_t *out, const uint8_t *mp,
                                                    uint32_t ml, uint32_t off) {
    if (off >= 16) {
        const uint8_t *sp = mp;
        uint8_t *dp = out;
        uint32_t rem = ml;
#ifndef ZF_UNROLL64
#define ZF_UNROLL64 1
#endif
        while (ZF_UNROLL64 && off >= 64 && rem >= 64) {
            uint64_t a0,a1,a2,a3,b0,b1,b2,b3;
            memcpy(&a0, sp, 8); memcpy(&a1, sp + 8, 8);
            memcpy(&a2, sp + 16, 8); memcpy(&a3, sp + 24, 8);
            memcpy(&b0, sp + 32, 8); memcpy(&b1, sp + 40, 8);
            memcpy(&b2, sp + 48, 8); memcpy(&b3, sp + 56, 8);
            memcpy(dp, &a0, 8); memcpy(dp + 8, &a1, 8);
            memcpy(dp + 16, &a2, 8); memcpy(dp + 24, &a3, 8);
            memcpy(dp + 32, &b0, 8); memcpy(dp + 40, &b1, 8);
            memcpy(dp + 48, &b2, 8); memcpy(dp + 56, &b3, 8);
            sp += 64; dp += 64; rem -= 64;
        }
        while (rem >= 16) {
            uint64_t a, b;
            memcpy(&a, sp, 8); memcpy(&b, sp + 8, 8);
            memcpy(dp, &a, 8); memcpy(dp + 8, &b, 8);
            sp += 16; dp += 16; rem -= 16;
        }
#if ZF_TAIL8
        if (rem >= 8) {
            uint64_t a;
            memcpy(&a, sp, 8); memcpy(dp, &a, 8);
            sp += 8; dp += 8; rem -= 8;
        }
#endif
#if ZF_TAILTRICK
        if (rem && ml >= 16) {
            const uint8_t *s2 = mp + ml - 16;
            uint8_t *d2 = out + ml - 16;
            uint64_t a, b;
            memcpy(&a, s2, 8); memcpy(&b, s2 + 8, 8);
            memcpy(d2, &a, 8); memcpy(d2 + 8, &b, 8);
        } else
#endif
        if (rem >= 8) {
            uint64_t a, b;
            memcpy(&a, sp, 8); memcpy(&b, sp + rem - 8, 8);
            memcpy(dp, &a, 8); memcpy(dp + rem - 8, &b, 8);
        } else if (rem >= 4) {
            uint32_t a, b;
            memcpy(&a, sp, 4); memcpy(&b, sp + rem - 4, 4);
            memcpy(dp, &a, 4); memcpy(dp + rem - 4, &b, 4);
        } else if (rem >= 2) {
            uint16_t a, b;
            memcpy(&a, sp, 2); memcpy(&b, sp + rem - 2, 2);
            memcpy(dp, &a, 2); memcpy(dp + rem - 2, &b, 2);
        } else if (rem) { *dp = *sp; }
    } else if (off >= 8) {
        uint32_t k = 0;
        while (k + 8 <= ml) { uint64_t v; memcpy(&v, mp + k, 8); memcpy(out + k, &v, 8); k += 8; }
        while (k < ml) { out[k] = mp[k]; k++; }
    } else if (off == 1) {
        memset(out, mp[0], ml);
    } else {
        for (uint32_t k = 0; k < ml; k++) out[k] = mp[k];
    }
}

/* ---- ZF5 decoder ---- */
/* Left-aligned backward bit reader: the next unread bit is bit 63 of
 * `bits`; `consumed` counts bits taken from the current 8-byte window
 * (used only to move `ptr` back on reload).  Short streams (< 8 bytes)
 * are left-aligned into the window so the same read path works. */
typedef struct {
    const uint8_t *ptr;
    const uint8_t *end;
    uint64_t bits;
    int64_t avail;
    uint32_t consumed;
    int bad;
} ZF5BR;

static inline uint64_t zf5_ld64_left(const uint8_t *p, const uint8_t *end) {
    size_t n = (size_t)(end - p);
    if (n >= 8) return ld64(p);
    uint64_t v = 0;
    for (size_t i = 0; i < n; i++) v |= (uint64_t)p[i] << (8 * i);
    return v << (64 - 8 * n);
}
static inline void zf5_br_init(ZF5BR *b, const uint8_t *p, size_t n) {
    b->end = p + n;
    b->bad = 0;
    uint64_t v;
    if (n >= 8) {
        b->ptr = p + n - 8;
        b->avail = (int64_t)(n - 8);
        v = ld64(b->ptr);
    } else {
        b->ptr = p;
        b->avail = -1;
        v = 0;
        for (size_t i = 0; i < n; i++) v |= (uint64_t)p[i] << (8 * i);
        v <<= (64 - 8 * n);
    }
    uint8_t last = n ? p[n - 1] : 0;
    if (!last) { b->bad = 1; b->bits = 0; b->consumed = 64; return; }
    uint32_t hb = (uint32_t)(31 - __builtin_clz((unsigned)last));
    b->consumed = 8u - hb;
    b->bits = v << b->consumed;
}
static inline void zf5_br_reload(ZF5BR *b) {
    int64_t nb = (int64_t)(b->consumed >> 3);
    if (__builtin_expect(nb <= b->avail, 1)) {
        b->ptr -= nb;
        b->avail -= nb;
        b->consumed &= 7u;
        b->bits = ld64(b->ptr) << b->consumed;
    } else {
        if (b->avail > 0) {
            b->ptr -= b->avail;
            b->consumed -= (uint32_t)b->avail * 8u;
            b->avail = 0;
        }
        if (b->consumed >= 64) { b->bits = 0; b->consumed = 64; }
        else b->bits = zf5_ld64_left(b->ptr, b->end) << b->consumed;
    }
}
static inline uint32_t zf5_br_read(ZF5BR *b, uint32_t nb) {
    uint32_t v = (uint32_t)((b->bits >> 1) >> (63 - nb));
    b->bits <<= nb;
    b->consumed += nb;
    return v;
}
static inline void zf5_huf4(uint8_t **opp, ZF5BR *b, const uint16_t *ltab) {
    uint8_t *op = *opp;
    for (int k = 0; k < 4; k++) {
        uint16_t e = ltab[b->bits >> (64 - LT_BITS)];
        uint32_t len = e & 31u;
        *op++ = (uint8_t)(e >> 5);
        b->bits <<= len;
        b->consumed += len;
    }
    *opp = op;
}
static int zf5_huf_finish(ZF5BR *b, uint8_t **opp, uint8_t *oend, const uint16_t *ltab) {
    uint8_t *op = *opp;
    while (op < oend) {
        if (b->consumed >= 64) {
            if (b->avail > 0) zf5_br_reload(b);
            else { *opp = op; return -1; }
        }
        uint16_t e = ltab[b->bits >> (64 - LT_BITS)];
        uint32_t len = e & 31u;
        if (!len) { *opp = op; return -1; }
        *op++ = (uint8_t)(e >> 5);
        b->bits <<= len;
        b->consumed += len;
        if (b->consumed > 64) { *opp = op; return -1; }
    }
    *opp = op;
    return 0;
}
static __attribute__((noinline)) int zf5_huf_decode4(const uint8_t *lit, size_t litLen, uint8_t *out, size_t totlit, const uint16_t *ltab) {
    if (totlit == 0) return litLen == 0 ? 0 : -1;
    if (totlit < 6) {
        ZF5BR b; zf5_br_init(&b, lit, litLen);
        if (b.bad) return -1;
        uint8_t *op = out;
        if (zf5_huf_finish(&b, &op, out + totlit, ltab)) return -1;
        return op == out + totlit ? 0 : -1;
    }
    if (litLen < 12) return -1;
    size_t l1 = rd32(lit);
    size_t l2 = rd32(lit + 4);
    size_t l3 = rd32(lit + 8);
    if (l1 + l2 + l3 > litLen - 12) return -1;
    size_t l4 = litLen - 12 - l1 - l2 - l3;
    const uint8_t *s1 = lit + 12, *s2 = s1 + l1, *s3 = s2 + l2, *s4 = s3 + l3;
    size_t seg = (totlit + 3) / 4;
    uint8_t *o1 = out, *o2 = out + seg, *o3 = out + 2 * seg, *o4 = out + 3 * seg;
    uint8_t *e1 = o2, *e2 = o3, *e3 = o4, *e4 = out + totlit;
    ZF5BR b1, b2, b3, b4;
    zf5_br_init(&b1, s1, l1); zf5_br_init(&b2, s2, l2);
    zf5_br_init(&b3, s3, l3); zf5_br_init(&b4, s4, l4);
    if (b1.bad || b2.bad || b3.bad || b4.bad) return -1;
    while (o4 + 4 <= e4) {
        zf5_huf4(&o1, &b1, ltab);
        zf5_huf4(&o2, &b2, ltab);
        zf5_huf4(&o3, &b3, ltab);
        zf5_huf4(&o4, &b4, ltab);
        if (b1.consumed > 64 || b2.consumed > 64 || b3.consumed > 64 || b4.consumed > 64) return -1;
        zf5_br_reload(&b1); zf5_br_reload(&b2);
        zf5_br_reload(&b3); zf5_br_reload(&b4);
    }
    if (zf5_huf_finish(&b1, &o1, e1, ltab)) return -1;
    if (zf5_huf_finish(&b2, &o2, e2, ltab)) return -1;
    if (zf5_huf_finish(&b3, &o3, e3, ltab)) return -1;
    if (zf5_huf_finish(&b4, &o4, e4, ltab)) return -1;
    if (o1 != e1 || o2 != e2 || o3 != e3 || o4 != e4) return -1;
    return 0;
}
static inline void zf5_copy16(uint8_t *d, const uint8_t *s) {
    uint64_t a, b;
    memcpy(&a, s, 8); memcpy(&b, s + 8, 8);
    memcpy(d, &a, 8); memcpy(d + 8, &b, 8);
}
static inline void zf5_wildcopy16(uint8_t *d, const uint8_t *s, size_t n) {
    zf5_copy16(d, s);
    if (n <= 16) return;
    uint8_t *end = d + n;
    d += 16; s += 16;
    do {
        zf5_copy16(d, s);
        zf5_copy16(d + 16, s + 16);
        d += 32; s += 32;
    } while (d < end);
}
static inline void zf5_overlap_copy8(uint8_t **opp, const uint8_t **ipp, size_t off) {
    static const uint32_t dec32table[8] = {0, 1, 2, 1, 4, 4, 4, 4};
    static const int dec64table[8] = {8, 8, 8, 7, 8, 9, 10, 11};
    uint8_t *op = *opp;
    const uint8_t *ip = *ipp;
    if (off < 8) {
        int sub2 = dec64table[off];
        op[0] = ip[0]; op[1] = ip[1]; op[2] = ip[2]; op[3] = ip[3];
        ip += dec32table[off];
        memcpy(op + 4, ip, 4);
        ip -= sub2;
    } else {
        memcpy(op, ip, 8);
    }
    ip += 8; op += 8;
    *opp = op; *ipp = ip;
}
static inline void zf5_copy_match(uint8_t *dst, const uint8_t *src, size_t ml, size_t off) {
    if (off >= 16) {
        zf5_wildcopy16(dst, src, ml);
    } else {
        uint8_t *op = dst;
        const uint8_t *ip = src;
        zf5_overlap_copy8(&op, &ip, off);
        if (ml > 8) {
            size_t rem = ml - 8;
            uint8_t *end = op + rem;
            do {
                memcpy(op, ip, 8);
                op += 8; ip += 8;
            } while (op < end);
        }
    }
}
static const uint32_t zf5_mask[33] = {
    0, 1, 3, 7, 15, 31, 63, 127, 255, 511, 1023, 2047, 4095, 8191, 16383,
    32767, 65535, 131071, 262143, 524287, 1048575, 2097151, 4194303,
    8388607, 16777215, 33554431, 67108863, 134217727, 268435455,
    536870911, 1073741823, 2147483647, 4294967295u
};

typedef struct { size_t pos, litpos; uint32_t ll, ml, off; } ZSlowArgs;
static __attribute__((noinline)) int zf5_slow_seq(uint8_t *out, const uint8_t *lit,
                                                  size_t rawLen, size_t totlit,
                                                  const ZSlowArgs *a,
                                                  size_t *newpos, size_t *newlitpos) {
    size_t pos = a->pos, litpos = a->litpos;
    uint32_t ll = a->ll, ml = a->ml, off = a->off;
    if (off == 0 || ll > rawLen - pos || off > pos + ll ||
        ml > rawLen - pos - ll || litpos + ll > totlit) return -1;
    memcpy(out + pos, lit + litpos, ll);
    uint8_t *dp = out + pos + ll;
    const uint8_t *sp = dp - off;
    for (size_t k = 0; k < ml; k++) dp[k] = sp[k];
    *newpos = pos + ll + ml;
    *newlitpos = litpos + ll;
    return 0;
}

static size_t zf5_decode_huff_sep(const uint8_t *litP, size_t litLen,
                                  const uint8_t *seqP, size_t seqLen,
                                  uint8_t *dst, size_t rawLen, size_t totlit,
                                  size_t seqCount, int singleLit,
                                  const uint16_t *ltab,
                                  const uint16_t *lltab, const uint16_t *mltab,
                                  const uint16_t *oftab) {
    uint8_t *litbuf = (uint8_t *)malloc(totlit + 32);
    if (!litbuf) { g_zf_error = "oom litbuf"; return 0; }
    if (singleLit >= 0) {
        if (totlit) memset(litbuf, singleLit, totlit);
    } else if (zf5_huf_decode4(litP, litLen, litbuf, totlit, ltab)) {
        free(litbuf); g_zf_error = "bad literals"; return 0;
    }
    memset(litbuf + totlit, 0, 32);
    ZF5BR b;
    zf5_br_init(&b, seqP, seqLen);
    if (b.bad) { free(litbuf); g_zf_error = "bad seq stream"; return 0; }
    uint32_t r0 = 1, r1 = 2, r2 = 4;
    size_t pos = 0, litpos = 0;
    const uint8_t *lit = litbuf;
    uint8_t *out = dst;
    size_t oend_w = rawLen >= 32 ? rawLen - 32 : 0;
    for (size_t i = 0; i < seqCount; i++) {
        uint16_t e;
        uint32_t len, s_ll, s_ml, s_of, llb, mlb, ofb;
        e = lltab[b.bits >> (64 - LT_BITS)];
        len = e & 15u; s_ll = (e >> 4) & 63u; llb = e >> 10;
        b.bits <<= len; b.consumed += len;
        e = mltab[b.bits >> (64 - LT_BITS)];
        len = e & 15u; s_ml = (e >> 4) & 63u; mlb = e >> 10;
        b.bits <<= len; b.consumed += len;
        e = oftab[b.bits >> (64 - LT_BITS)];
        len = e & 15u; s_of = (e >> 4) & 63u; ofb = e >> 10;
        b.bits <<= len; b.consumed += len;
        uint32_t tot = llb + mlb + ofb;
        uint32_t ll, ml, off;
        if (__builtin_expect(b.consumed + tot < 64, 1)) {
            uint64_t x = (b.bits >> 1) >> (63 - tot);
            b.bits <<= tot;
            b.consumed += tot;
            uint32_t ofx = (uint32_t)x & zf5_mask[ofb];
            x >>= ofb;
            uint32_t mlx = (uint32_t)x & zf5_mask[mlb];
            x >>= mlb;
            ll = ZLL_BASE[s_ll] + (uint32_t)x;
            ml = ZML_BASE[s_ml] + mlx;
            if (s_of == 0) {
                uint32_t rk = ofx;
                if (rk > 2) { free(litbuf); g_zf_error = "bad rep"; return 0; }
                if (rk == 0) off = r0;
                else if (rk == 1) { off = r1; r1 = r0; r0 = off; }
                else { off = r2; r2 = r1; r1 = r0; r0 = off; }
            } else {
                off = (1u << ofb) + ofx;
                r2 = r1; r1 = r0; r0 = off;
            }
        } else {
            if (b.consumed > 64) { free(litbuf); g_zf_error = "seq overrun"; return 0; }
            if (b.consumed + llb > 64) zf5_br_reload(&b);
            ll = ZLL_BASE[s_ll] + zf5_br_read(&b, llb);
            if (b.consumed + mlb > 64) zf5_br_reload(&b);
            ml = ZML_BASE[s_ml] + zf5_br_read(&b, mlb);
            if (b.consumed + ofb > 64) zf5_br_reload(&b);
            if (s_of == 0) {
                uint32_t rk = zf5_br_read(&b, 2);
                if (rk > 2) { free(litbuf); g_zf_error = "bad rep"; return 0; }
                if (rk == 0) off = r0;
                else if (rk == 1) { off = r1; r1 = r0; r0 = off; }
                else { off = r2; r2 = r1; r1 = r0; r0 = off; }
            } else {
                off = (1u << ofb) + zf5_br_read(&b, ofb);
                r2 = r1; r1 = r0; r0 = off;
            }
            if (b.consumed > 64) { free(litbuf); g_zf_error = "seq overrun"; return 0; }
        }
        zf5_br_reload(&b);
        if (__builtin_expect((off > pos + ll) | (litpos + ll > totlit) | ((uint64_t)pos + ll + ml > oend_w), 0)) {
            ZSlowArgs a = { pos, litpos, ll, ml, off };
            size_t np, nl;
            if (zf5_slow_seq(out, lit, rawLen, totlit, &a, &np, &nl)) {
                free(litbuf); g_zf_error = "bad sequence"; return 0;
            }
            pos = np; litpos = nl;
            continue;
        }
        zf5_copy16(out + pos, lit + litpos);
        if (ll > 16) zf5_wildcopy16(out + pos + 16, lit + litpos + 16, ll - 16);
        uint8_t *dp = out + pos + ll;
        zf5_copy_match(dp, dp - off, ml, off);
        pos += ll + ml; litpos += ll;
    }
    if (pos > rawLen || litpos > totlit) { free(litbuf); g_zf_error = "bad tail"; return 0; }
    size_t rem = rawLen - pos;
    if (litpos + rem != totlit) { free(litbuf); g_zf_error = "bad tail"; return 0; }
    if (rem) memcpy(out + pos, lit + litpos, rem);
    free(litbuf);
    return rawLen;
}

static ZF_NO_COALESCE size_t zf5_decode_huff_joint(const uint8_t *litP, size_t litLen,
                                    const uint8_t *seqP, size_t seqLen,
                                    uint8_t *dst, size_t rawLen, size_t totlit,
                                    size_t seqCount, int singleLit,
                                    const uint16_t *ltab,
                                    const uint16_t *jtab,
                                    const uint16_t *oftab,
                                    uint8_t *scratch, size_t scratch_cap) {
    uint8_t *litbuf;
    int owned = 0;
    if (scratch && scratch_cap >= totlit + 32) {
        litbuf = scratch;
    } else {
        litbuf = (uint8_t *)malloc(totlit + 32);
        if (!litbuf) { g_zf_error = "oom litbuf"; return 0; }
        owned = 1;
    }
    if (singleLit >= 0) {
        if (totlit) memset(litbuf, singleLit, totlit);
    } else if (zf5_huf_decode4(litP, litLen, litbuf, totlit, ltab)) {
        if (owned) free(litbuf); g_zf_error = "bad literals"; return 0;
    }
    memset(litbuf + totlit, 0, 32);
    ZF5BR b;
    zf5_br_init(&b, seqP, seqLen);
    if (b.bad) { if (owned) free(litbuf); g_zf_error = "bad seq stream"; return 0; }
    uint32_t r0 = 1, r1 = 2, r2 = 4;
    uint8_t *op = dst;
    const uint8_t *lit = litbuf;
    uint32_t litrem = (uint32_t)totlit;
    size_t oend_off = rawLen >= 32 ? rawLen - 32 : 0;
    const uint64_t *ztp = ztab;
    uint32_t nseq = (uint32_t)seqCount;
    while (nseq--) {
        uint16_t e = jtab[b.bits >> (64 - JT_BITS)];
        uint32_t len = e & 15u, s_ll = (e >> 4) & 63u, s_ml = e >> 10;
        b.bits <<= len; b.consumed += len;
        uint64_t vll = ztp[s_ll], vml = ztp[ZNLL + s_ml];
        uint32_t llb = (uint32_t)(vll >> 32), mlb = (uint32_t)(vml >> 32);
        uint16_t e2 = oftab[b.bits >> (64 - LT_BITS)];
        uint32_t len2 = e2 & 15u, s_of = (e2 >> 4) & 63u, ofb = e2 >> 10;
        b.bits <<= len2; b.consumed += len2;
        uint32_t tot = llb + mlb + ofb;
        size_t ll, ml, off;
        if (__builtin_expect(b.consumed + tot < 64, 1)) {
            uint64_t x = (b.bits >> 1) >> (63 - tot);
            b.bits <<= tot; b.consumed += tot;
            uint32_t ofx = (uint32_t)x & zf5_mask[ofb];
            x >>= ofb;
            uint32_t mlx = (uint32_t)x & zf5_mask[mlb];
            x >>= mlb;
            ll = (uint32_t)vll + (uint32_t)x;
            ml = (uint32_t)vml + mlx;
            if (__builtin_expect(s_of != 0, 1)) {
                off = (1u << ofb) + ofx;
                r2 = r1; r1 = r0; r0 = off;
            } else {
                uint32_t rk = ofx;
                if (rk > 2) { if (owned) free(litbuf); g_zf_error = "bad rep"; return 0; }
                if (rk == 0) off = r0;
                else if (rk == 1) { off = r1; r1 = r0; r0 = off; }
                else { off = r2; r2 = r1; r1 = r0; r0 = off; }
            }
        } else {
            if (b.consumed > 64) { if (owned) free(litbuf); g_zf_error = "seq overrun"; return 0; }
            if (b.consumed + llb > 64) zf5_br_reload(&b);
            ll = (uint32_t)vll + zf5_br_read(&b, llb);
            if (b.consumed + mlb > 64) zf5_br_reload(&b);
            ml = (uint32_t)vml + zf5_br_read(&b, mlb);
            if (b.consumed + ofb > 64) zf5_br_reload(&b);
            if (__builtin_expect(s_of != 0, 1)) {
                off = (1u << ofb) + zf5_br_read(&b, ofb);
                r2 = r1; r1 = r0; r0 = off;
            } else {
                uint32_t rk = zf5_br_read(&b, 2);
                if (rk > 2) { if (owned) free(litbuf); g_zf_error = "bad rep"; return 0; }
                if (rk == 0) off = r0;
                else if (rk == 1) { off = r1; r1 = r0; r0 = off; }
                else { off = r2; r2 = r1; r1 = r0; r0 = off; }
            }
            if (b.consumed > 64) { if (owned) free(litbuf); g_zf_error = "seq overrun"; return 0; }
        }
        zf5_br_reload(&b);
        size_t pos = (size_t)(op - dst);
        size_t posll = pos + ll;
        if (__builtin_expect(posll + ml > oend_off || off > posll ||
                             ll > litrem, 0)) {
            ZSlowArgs a = { pos, (size_t)(lit - litbuf), ll, ml, off };
            size_t np, nl;
            if (zf5_slow_seq(dst, litbuf, rawLen, totlit, &a, &np, &nl)) {
                if (owned) free(litbuf); g_zf_error = "bad sequence"; return 0;
            }
            op = dst + np; lit = litbuf + nl; litrem = (uint32_t)(totlit - nl);
            continue;
        }
        zf5_copy16(op, lit);
        if (__builtin_expect(ll > 16, 0)) zf5_wildcopy16(op + 16, lit + 16, ll - 16);
        uint8_t *dp = op + ll;
        zf5_copy_match(dp, dp - off, ml, off);
        op = dp + ml;
        lit += ll;
        litrem -= ll;
    }
    {
        size_t pos = (size_t)(op - dst);
        if (pos > rawLen || litrem != rawLen - pos) { if (owned) free(litbuf); g_zf_error = "bad tail"; return 0; }
        if (litrem) memcpy(op, lit, litrem);
    }
    if (owned) free(litbuf);
    return rawLen;
}

#ifdef ZF_ILP2
#define ZF5_STEP(B, POS, LITPOS, R0, R1, R2, OUT) do { \
    uint16_t e; \
    uint32_t len, s_ll, s_ml, s_of, llb, mlb, ofb; \
    e = jtab[(B).bits >> (64 - JT_BITS)]; \
    len = e & 15u; s_ll = (e >> 4) & 63u; s_ml = e >> 10; \
    (B).bits <<= len; (B).consumed += len; \
    llb = ZLL_BITS[s_ll]; mlb = ZML_BITS[s_ml]; \
    e = oftab[(B).bits >> (64 - LT_BITS)]; \
    len = e & 15u; s_of = (e >> 4) & 63u; ofb = e >> 10; \
    (B).bits <<= len; (B).consumed += len; \
    uint32_t tot = llb + mlb + ofb; \
    uint32_t ll, ml, off; \
    if (__builtin_expect((B).consumed + tot < 64, 1)) { \
        uint64_t x = ((B).bits >> 1) >> (63 - tot); \
        (B).bits <<= tot; (B).consumed += tot; \
        uint32_t ofx = (uint32_t)x & zf5_mask[ofb]; \
        x >>= ofb; \
        uint32_t mlx = (uint32_t)x & zf5_mask[mlb]; \
        x >>= mlb; \
        ll = ZLL_BASE[s_ll] + (uint32_t)x; \
        ml = ZML_BASE[s_ml] + mlx; \
        if (s_of == 0) { \
            uint32_t rk = ofx; \
            if (rk > 2) goto fail; \
            if (rk == 0) off = R0; \
            else if (rk == 1) { off = R1; R1 = R0; R0 = off; } \
            else { off = R2; R2 = R1; R1 = R0; R0 = off; } \
        } else { \
            off = (1u << ofb) + ofx; \
            R2 = R1; R1 = R0; R0 = off; \
        } \
    } else { \
        if ((B).consumed > 64) goto fail; \
        if ((B).consumed + llb > 64) zf5_br_reload(&(B)); \
        ll = ZLL_BASE[s_ll] + zf5_br_read(&(B), llb); \
        if ((B).consumed + mlb > 64) zf5_br_reload(&(B)); \
        ml = ZML_BASE[s_ml] + zf5_br_read(&(B), mlb); \
        if ((B).consumed + ofb > 64) zf5_br_reload(&(B)); \
        if (s_of == 0) { \
            uint32_t rk = zf5_br_read(&(B), 2); \
            if (rk > 2) goto fail; \
            if (rk == 0) off = R0; \
            else if (rk == 1) { off = R1; R1 = R0; R0 = off; } \
            else { off = R2; R2 = R1; R1 = R0; R0 = off; } \
        } else { \
            off = (1u << ofb) + zf5_br_read(&(B), ofb); \
            R2 = R1; R1 = R0; R0 = off; \
        } \
        if ((B).consumed > 64) goto fail; \
    } \
    zf5_br_reload(&(B)); \
    if (__builtin_expect((off > (POS) + ll) | ((LITPOS) + ll > totlit) | ((uint64_t)(POS) + ll + ml > oend_w), 0)) { \
        ZSlowArgs a = { (POS), (LITPOS), ll, ml, off }; \
        size_t np, nl; \
        if (zf5_slow_seq(OUT, lit, rawLen, totlit, &a, &np, &nl)) goto fail; \
        (POS) = np; (LITPOS) = nl; \
    } else { \
        zf5_copy16((OUT) + (POS), lit + (LITPOS)); \
        if (ll > 16) zf5_wildcopy16((OUT) + (POS) + 16, lit + (LITPOS) + 16, ll - 16); \
        uint8_t *dp = (OUT) + (POS) + ll; \
        zf5_copy_match(dp, dp - off, ml, off); \
        (POS) += ll + ml; (LITPOS) += ll; \
    } \
} while (0)
static size_t zf5_decode_huff_joint2(const uint8_t *litP, size_t litLen,
                                     const uint8_t *seqP, size_t seqLen,
                                     uint8_t *dst, size_t rawLen, size_t totlit,
                                     size_t seqCount, int singleLit,
                                     const uint16_t *ltab,
                                     const uint16_t *jtab,
                                     const uint16_t *oftab) {
    uint8_t *litbuf = (uint8_t *)malloc(totlit + 32);
    uint8_t *dst2 = (uint8_t *)malloc(rawLen ? rawLen : 1);
    if (!litbuf || !dst2) { free(litbuf); free(dst2); g_zf_error = "oom"; return 0; }
    if (singleLit >= 0) {
        if (totlit) memset(litbuf, singleLit, totlit);
    } else if (zf5_huf_decode4(litP, litLen, litbuf, totlit, ltab)) {
        free(litbuf); free(dst2); g_zf_error = "bad literals"; return 0;
    }
    memset(litbuf + totlit, 0, 32);
    ZF5BR b0, b1;
    zf5_br_init(&b0, seqP, seqLen);
    zf5_br_init(&b1, seqP, seqLen);
    if (b0.bad || b1.bad) { free(litbuf); free(dst2); g_zf_error = "bad seq stream"; return 0; }
    uint32_t r00 = 1, r01 = 2, r02 = 4;
    uint32_t r10 = 1, r11 = 2, r12 = 4;
    size_t pos0 = 0, litpos0 = 0, pos1 = 0, litpos1 = 0;
    const uint8_t *lit = litbuf;
    uint8_t *out0 = dst, *out1 = dst2;
    size_t oend_w = rawLen >= 32 ? rawLen - 32 : 0;
    for (size_t i = 0; i < seqCount; i++) {
        ZF5_STEP(b0, pos0, litpos0, r00, r01, r02, out0);
        ZF5_STEP(b1, pos1, litpos1, r10, r11, r12, out1);
    }
    if (pos0 > rawLen || litpos0 > totlit || pos1 > rawLen || litpos1 > totlit) goto fail;
    size_t rem0 = rawLen - pos0, rem1 = rawLen - pos1;
    if (litpos0 + rem0 != totlit || litpos1 + rem1 != totlit) goto fail;
    if (rem0) memcpy(out0 + pos0, lit + litpos0, rem0);
    if (rem1) memcpy(out1 + pos1, lit + litpos1, rem1);
    free(litbuf); free(dst2);
    return rawLen;
fail:
    free(litbuf); free(dst2); g_zf_error = "bad sequence"; return 0;
}
#undef ZF5_STEP
#endif

static int zf5_kraft_ok(const uint8_t *len, int nsym, int bits) {
    uint64_t kraft = 0;
    for (int i = 0; i < nsym; i++) if (len[i]) kraft += 1ull << (bits - len[i]);
    return kraft <= (1ull << bits);
}
static int zf5_get_lens(const uint8_t **pp, size_t *havail, uint8_t *lens,
                        int nsym, int maxBits, int *single) {
    const uint8_t *p = *pp;
    size_t avail = *havail;
    memset(lens, 0, (size_t)nsym);
    *single = -1;
    if (!avail) return -1;
    int mode = *p++; avail--;
    if (mode == 0) {
        for (int i = 0; i < nsym; i += 2) {
            if (!avail) return -1;
            uint8_t v = *p++; avail--;
            int l0 = v & 15, l1 = v >> 4;
            if (!l0 || l0 > maxBits) return -1;
            lens[i] = (uint8_t)l0;
            if (i + 1 < nsym) {
                if (!l1 || l1 > maxBits) return -1;
                lens[i + 1] = (uint8_t)l1;
            }
        }
    } else if (mode == 1) {
        int bmbytes = (nsym + 7) / 8;
        if (avail < (size_t)bmbytes) return -1;
        uint8_t bm[32];
        memcpy(bm, p, (size_t)bmbytes); p += bmbytes; avail -= (size_t)bmbytes;
        int hi = 0; uint8_t cur = 0;
        for (int i = 0; i < nsym; i++) if ((bm[i >> 3] >> (i & 7)) & 1) {
            int l;
            if (!hi) {
                if (!avail) return -1;
                cur = *p++; avail--; l = cur & 15; hi = 1;
            } else { l = cur >> 4; hi = 0; }
            if (!l || l > maxBits) return -1;
            lens[i] = (uint8_t)l;
        }
    } else if (mode == 2) {
        if (!avail) return -1;
        int cnt = *p++; avail--;
        int prev = -1;
        for (int i = 0; i < cnt; i++) {
            if (avail < 2) return -1;
            int s = prev + 1 + p[0], l = p[1];
            p += 2; avail -= 2;
            if (s >= nsym || !l || l > maxBits) return -1;
            lens[s] = (uint8_t)l; prev = s;
        }
    } else if (mode == 3) {
        if (!avail) return -1;
        int s = *p++; avail--;
        if (s >= nsym) return -1;
        *single = s;
    } else return -1;
    *pp = p; *havail = avail;
    return 0;
}

size_t ZF_totlit(const uint8_t *src, size_t n) {
    if (!src || n < 8 || memcmp(src, "ZF5\0", 4) != 0) return 0;
    const uint8_t *p = src + 4;
    size_t havail = n - 4, used;
    uint64_t rawLen64, seqCount64, litLen64, totlit64;
    if (get_varint(p, havail, &rawLen64, &used)) return 0;
    p += used; havail -= used;
    if (get_varint(p, havail, &seqCount64, &used)) return 0;
    p += used; havail -= used;
    if (get_varint(p, havail, &litLen64, &used)) return 0;
    p += used; havail -= used;
    if (get_varint(p, havail, &totlit64, &used)) return 0;
    (void)rawLen64; (void)seqCount64; (void)litLen64;
    if (totlit64 > (uint64_t)n * 1024u + 1024u) return 0;
    return (size_t)totlit64;
}

static __attribute__((noinline)) size_t zf5_decode_fmt5_sep(const uint8_t *src, size_t n,
                                  const uint8_t *p, size_t havail,
                                  const uint8_t *litP, size_t litLen,
                                  const uint8_t *seqP, size_t seqLen,
                                  uint8_t *dst, size_t rawLen, size_t totlit,
                                  size_t seqCount, int singleLit,
                                  const uint8_t *litLens, uint8_t *ofLens) {
    uint8_t llLens[ZNLL], mlLens[ZNML];
    int singleLL = -1, singleML = -1, singleOF = -1;
    if (zf5_get_lens(&p, &havail, llLens, ZNLL, LT_BITS, &singleLL) ||
        zf5_get_lens(&p, &havail, mlLens, ZNML, LT_BITS, &singleML) ||
        zf5_get_lens(&p, &havail, ofLens, ZNOF, LT_BITS, &singleOF)) {
        g_zf_error = "bad lens"; return 0;
    }
    size_t hdrLen = (size_t)(p - src);
    if ((uint64_t)hdrLen + litLen + seqLen + 8 > n) { g_zf_error = "truncated streams"; return 0; }
    if (singleLit >= 0 && litLen != 0) { g_zf_error = "bad lit section"; return 0; }
    if (singleLit < 0 && !zf5_kraft_ok(litLens, 256, LT_BITS)) { g_zf_error = "bad lit table"; return 0; }
    if (singleLL < 0 && !zf5_kraft_ok(llLens, ZNLL, LT_BITS)) { g_zf_error = "bad ll table"; return 0; }
    if (singleML < 0 && !zf5_kraft_ok(mlLens, ZNML, LT_BITS)) { g_zf_error = "bad ml table"; return 0; }
    if (singleOF < 0 && !zf5_kraft_ok(ofLens, ZNOF, LT_BITS)) { g_zf_error = "bad of table"; return 0; }
    zf_init_tables();
    uint8_t llExtra[ZNLL], mlExtra[ZNML], ofExtra[ZNOF];
    for (int i = 0; i < ZNLL; i++) llExtra[i] = ZLL_BITS[i];
    for (int i = 0; i < ZNML; i++) mlExtra[i] = ZML_BITS[i];
    for (int i = 0; i < ZNOF; i++) ofExtra[i] = (uint8_t)(i == 0 ? 2 : i - 1);
    HuffDec litH, llH, mlH, ofH;
    if (singleLit >= 0) { for (uint32_t k = 0; k < (1u << LT_BITS); k++) litH.table[k] = (uint16_t)(singleLit << 5); }
    else huff_dec_init_rev(litH.table, litLens, 256, LT_BITS);
    if (singleLL >= 0) { uint16_t e = (uint16_t)((llExtra[singleLL] << 10) | (singleLL << 4)); for (uint32_t k = 0; k < (1u << LT_BITS); k++) llH.table[k] = e; }
    else huff_dec_init_seq(llH.table, llLens, llExtra, ZNLL, LT_BITS);
    if (singleML >= 0) { uint16_t e = (uint16_t)((mlExtra[singleML] << 10) | (singleML << 4)); for (uint32_t k = 0; k < (1u << LT_BITS); k++) mlH.table[k] = e; }
    else huff_dec_init_seq(mlH.table, mlLens, mlExtra, ZNML, LT_BITS);
    if (singleOF >= 0) { uint16_t e = (uint16_t)((ofExtra[singleOF] << 10) | (singleOF << 4)); for (uint32_t k = 0; k < (1u << LT_BITS); k++) ofH.table[k] = e; }
    else huff_dec_init_seq(ofH.table, ofLens, ofExtra, ZNOF, LT_BITS);
    return zf5_decode_huff_sep(p, litLen, p + litLen, seqLen, dst, rawLen, totlit, seqCount,
                               singleLit, litH.table, llH.table, mlH.table, ofH.table);
}

static __attribute__((noinline)) size_t zf5_decode_rans(const uint8_t *src, size_t n,
                                                        const uint8_t *p, size_t havail,
                                                        uint8_t *dst, uint32_t rawLen,
                                                        uint32_t seqCount, uint32_t litLen,
                                                        uint32_t extraLen, uint32_t llLen,
                                                        uint32_t mlLen, uint32_t ofLen,
                                                        uint32_t totlit, uint32_t seqLen,
                                                        int hdr3, int fmt4, int fmt5) {
    size_t used = 0;
    uint32_t llState = RANS_L, mlState = RANS_L, ofState = RANS_L;
    if (!hdr3) {
        if (havail < 12) { g_zf_error = "bad header"; return 0; }
        llState = rd32(p); mlState = rd32(p + 4); ofState = rd32(p + 8);
        p += 12; havail -= 12;
    }
    RansTab llTab, mlTab, ofTab;
    RansTab *tabs[3] = {&llTab, &mlTab, &ofTab};
    int tabCnt[3] = {0, 0, 0};
    for (int t = 0; t < 3; t++) {
        memset(tabs[t], 0, sizeof(RansTab));
        if (!hdr3) {
            if ((size_t)(src + n - p) < 2) { g_zf_error = "truncated freq"; return 0; }
            int cnt = p[0] | (p[1] << 8); p += 2;
            tabCnt[t] = cnt;
            uint32_t c = 0;
            for (int i = 0; i < cnt; i++) {
                if ((size_t)(src + n - p) < (cnt == 1 ? 1u : 3u)) { g_zf_error = "truncated freq"; return 0; }
                int s = *p++;
                uint32_t f;
                if (cnt == 1) f = 1u << RANS_SCALE;
                else { f = p[0] | (p[1] << 8); p += 2; }
                if (s >= ZF_MAXSYM || !f) { g_zf_error = "bad freq"; return 0; }
                tabs[t]->freq[s] = (uint16_t)f;
                tabs[t]->cum[s] = (uint16_t)c;
                if (c + f > (1u << RANS_SCALE)) { g_zf_error = "freq overflow"; return 0; }
                for (uint32_t k = 0; k < f; k++) tabs[t]->symof[c + k] = (uint8_t)s;
                c += f;
            }
            if (cnt == 0) { tabs[t]->freq[0] = 1; tabs[t]->symof[0] = 0; }
        } else {
            if (!havail) { g_zf_error = "truncated freq"; return 0; }
            int cnt = *p++; havail--;
            tabCnt[t] = cnt;
            if (cnt == 0) {
                tabs[t]->freq[0] = 1; tabs[t]->symof[0] = 0;
            } else if (cnt == 1) {
                if (!havail) { g_zf_error = "truncated freq"; return 0; }
                int s = *p++; havail--;
                if (s >= ZF_MAXSYM) { g_zf_error = "bad freq"; return 0; }
                tabs[t]->freq[s] = 1u << RANS_SCALE;
                for (uint32_t k = 0; k < (1u << RANS_SCALE); k++) tabs[t]->symof[k] = (uint8_t)s;
            } else {
                int syms[ZF_MAXSYM];
                int np = 0;
                if (cnt <= 8) {
                    int prev = -1;
                    for (int i = 0; i < cnt; i++) {
                        if (!havail) { g_zf_error = "truncated freq"; return 0; }
                        int s = prev + 1 + *p++; havail--;
                        if (s >= ZF_MAXSYM) { g_zf_error = "bad freq"; return 0; }
                        syms[np++] = s; prev = s;
                    }
                } else {
                    if (havail < 8) { g_zf_error = "truncated freq"; return 0; }
                    uint64_t bm = 0;
                    for (int k = 0; k < 8; k++) bm |= (uint64_t)p[k] << (8 * k);
                    p += 8; havail -= 8;
                    for (int i = 0; i < ZF_MAXSYM; i++) if ((bm >> i) & 1) syms[np++] = i;
                }
                if (np != cnt) { g_zf_error = "bad freq"; return 0; }
                uint32_t c = 0;
                for (int i = 0; i < np; i++) {
                    int s = syms[i];
                    uint32_t f;
                    if (i == np - 1) {
                        f = (1u << RANS_SCALE) - c;      /* last freq implied */
                    } else {
                        uint64_t fv;
                        if (get_varint(p, havail, &fv, &used)) { g_zf_error = "truncated freq"; return 0; }
                        p += used; havail -= used;
                        f = (uint32_t)fv;
                    }
                    if (!f || c + f > (1u << RANS_SCALE)) { g_zf_error = "freq overflow"; return 0; }
                    tabs[t]->freq[s] = (uint16_t)f;
                    tabs[t]->cum[s] = (uint16_t)c;
                    for (uint32_t k = 0; k < f; k++) tabs[t]->symof[c + k] = (uint8_t)s;
                    c += f;
                }
            }
        }
#if ZF_PACKDEC
        for (uint32_t slot = 0; slot < (1u << RANS_SCALE); slot++) {
            uint32_t sy = tabs[t]->symof[slot];
            tabs[t]->freqslot[slot] = tabs[t]->freq[sy];
            tabs[t]->cumslot[slot] = tabs[t]->cum[sy];
            tabs[t]->packtab[slot] = sy | ((uint32_t)tabs[t]->freq[sy] << 6) |
                                     ((uint32_t)tabs[t]->cum[sy] << 19);
        }
#endif
    }
    uint8_t litLens[256];
    memset(litLens, 0, sizeof(litLens));
    if (!hdr3) {
        if ((size_t)(src + n - p) < 2) { g_zf_error = "truncated lit table"; return 0; }
        int cnt = p[0] | (p[1] << 8); p += 2;
        for (int i = 0; i < cnt; i++) {
            if ((size_t)(src + n - p) < 2) { g_zf_error = "truncated lit table"; return 0; }
            int s = *p++, l = *p++;
            if (s >= 256 || l == 0 || l > LIT_MAXBITS) { g_zf_error = "bad lit len"; return 0; }
            litLens[s] = (uint8_t)l;
        }
    } else {
        /* 0=dense nibbles, 1=bitmap+nibbles, 2=sparse (delta, len) */
        if (!havail) { g_zf_error = "truncated lit table"; return 0; }
        int mode = *p++; havail--;
        if (mode == 0) {
            for (int i = 0; i < 256; i += 2) {
                if (!havail) { g_zf_error = "truncated lit table"; return 0; }
                uint8_t v = *p++; havail--;
                int l0 = v & 15, l1 = v >> 4;
                if (!l0 || l0 > LIT_MAXBITS || !l1 || l1 > LIT_MAXBITS) { g_zf_error = "bad lit len"; return 0; }
                litLens[i] = (uint8_t)l0; litLens[i + 1] = (uint8_t)l1;
            }
        } else if (mode == 1) {
            uint8_t bm[32];
            if (havail < 32) { g_zf_error = "truncated lit table"; return 0; }
            memcpy(bm, p, 32); p += 32; havail -= 32;
            int hi = 0; uint8_t cur = 0;
            for (int i = 0; i < 256; i++) if ((bm[i >> 3] >> (i & 7)) & 1) {
                int l;
                if (!hi) {
                    if (!havail) { g_zf_error = "truncated lit table"; return 0; }
                    cur = *p++; havail--; l = cur & 15; hi = 1;
                } else { l = cur >> 4; hi = 0; }
                if (!l || l > LIT_MAXBITS) { g_zf_error = "bad lit len"; return 0; }
                litLens[i] = (uint8_t)l;
            }
        } else if (mode == 2) {
            if (!havail) { g_zf_error = "truncated lit table"; return 0; }
            int cnt = *p++; havail--;
            int prev = -1;
            for (int i = 0; i < cnt; i++) {
                if (havail < 2) { g_zf_error = "truncated lit table"; return 0; }
                int s = prev + 1 + p[0], l = p[1];
                p += 2; havail -= 2;
                if (s >= 256 || l == 0 || l > LIT_MAXBITS) { g_zf_error = "bad lit len"; return 0; }
                litLens[s] = (uint8_t)l; prev = s;
            }
        } else { g_zf_error = "bad lit table"; return 0; }
    }
    uint8_t litLens0[256];
    memset(litLens0, 0, sizeof(litLens0));
    HuffDec huff0;
    if (ZF_LITCTX) {
        if (!hdr3) {
            if ((size_t)(src + n - p) < 2) { g_zf_error = "truncated lit0"; return 0; }
            int cnt = p[0] | (p[1] << 8); p += 2;
            for (int i = 0; i < cnt; i++) {
                if ((size_t)(src + n - p) < 2) { g_zf_error = "truncated lit0"; return 0; }
                int s = *p++, l = *p++;
                if (s >= 256 || l == 0 || l > LIT_MAXBITS) { g_zf_error = "bad lit0 len"; return 0; }
                litLens0[s] = (uint8_t)l;
            }
        } else {
            if (!havail) { g_zf_error = "truncated lit0"; return 0; }
            int mode = *p++; havail--;
            if (mode == 0) {
                for (int i = 0; i < 256; i += 2) {
                    if (!havail) { g_zf_error = "truncated lit0"; return 0; }
                    uint8_t v = *p++; havail--;
                    int l0 = v & 15, l1 = v >> 4;
                    if (!l0 || l0 > LIT_MAXBITS || !l1 || l1 > LIT_MAXBITS) { g_zf_error = "bad lit0 len"; return 0; }
                    litLens0[i] = (uint8_t)l0; litLens0[i + 1] = (uint8_t)l1;
                }
            } else if (mode == 1) {
                uint8_t bm[32];
                if (havail < 32) { g_zf_error = "truncated lit0"; return 0; }
                memcpy(bm, p, 32); p += 32; havail -= 32;
                int hi = 0; uint8_t cur = 0;
                for (int i = 0; i < 256; i++) if ((bm[i >> 3] >> (i & 7)) & 1) {
                    int l;
                    if (!hi) {
                        if (!havail) { g_zf_error = "truncated lit0"; return 0; }
                        cur = *p++; havail--; l = cur & 15; hi = 1;
                    } else { l = cur >> 4; hi = 0; }
                    if (!l || l > LIT_MAXBITS) { g_zf_error = "bad lit0 len"; return 0; }
                    litLens0[i] = (uint8_t)l;
                }
            } else if (mode == 2) {
                if (!havail) { g_zf_error = "truncated lit0"; return 0; }
                int cnt = *p++; havail--;
                int prev = -1;
                for (int i = 0; i < cnt; i++) {
                    if (havail < 2) { g_zf_error = "truncated lit0"; return 0; }
                    int s = prev + 1 + p[0], l = p[1];
                    p += 2; havail -= 2;
                    if (s >= 256 || l == 0 || l > LIT_MAXBITS) { g_zf_error = "bad lit0 len"; return 0; }
                    litLens0[s] = (uint8_t)l; prev = s;
                }
            } else { g_zf_error = "bad lit0 table"; return 0; }
        }
        huff_dec_init(&huff0, litLens0, 256, LT_BITS);
    }
    if (hdr3) {
        uint32_t st[3] = {RANS_L, RANS_L, RANS_L};
        if (fmt4 || fmt5) st[0] = st[1] = st[2] = 0;
        for (int t = 0; t < 3; t++) {
            if (tabCnt[t] >= 2) {
                if (fmt4 || fmt5) {
                    if (havail < 2) { g_zf_error = "bad header"; return 0; }
                    st[t] = (uint32_t)p[0] | ((uint32_t)p[1] << 8); p += 2; havail -= 2;
                    if (st[t] >= ZT_L) { g_zf_error = "bad state"; return 0; }
                } else {
                    if (havail < 4) { g_zf_error = "bad header"; return 0; }
                    st[t] = rd32(p); p += 4; havail -= 4;
                }
            }
        }
        llState = st[0]; mlState = st[1]; ofState = st[2];
        if (!fmt5) {
            uint64_t sum = (uint64_t)litLen + (fmt4 ? 0 : (extraLen + llLen + mlLen));
            uint64_t hl = (uint64_t)(p - src);
            if ((uint64_t)n < hl + sum) { g_zf_error = "truncated streams"; return 0; }
            ofLen = (uint32_t)((uint64_t)n - hl - sum);
        }
    }
    size_t hdrLen = (size_t)(p - src);
    if (fmt5) {
        if ((uint64_t)hdrLen + litLen + seqLen + 8 > n) {
            g_zf_error = "truncated streams"; return 0;
        }
    } else if (hdrLen + litLen + extraLen + llLen + mlLen + ofLen > n) {
        g_zf_error = "truncated streams"; return 0;
    }
    const uint8_t *litP = p;
    const uint8_t *extraP = litP + litLen;
    const uint8_t *llP = extraP + extraLen;
    const uint8_t *mlP = llP + llLen;
    const uint8_t *ofP = mlP + mlLen;

    HuffDec huff;
    huff_dec_init(&huff, litLens, 256, LT_BITS);
    zf_init_tables();
    uint8_t *out = dst;
    uint8_t *outEnd = dst + rawLen;
    uint32_t dreps[4] = {1, 2, 4, 8};
    /* Register-resident bit readers + rANS states for the hot loop. */
    const uint8_t *lp = litP, *llim = litP + litLen;
    const uint8_t *ep = extraP, *elim = extraP + extraLen;
    const uint8_t *lrp = llP, *lrlim = llP + llLen;
    const uint8_t *mrp = mlP, *mrlim = mlP + mlLen;
    const uint8_t *orp = ofP, *orlim = ofP + ofLen;
#if ZF_SRCEND
    /* Single end-of-input bound for every stream reader: on valid
     * streams consumption never crosses a segment boundary (the
     * hdrLen+segments check above bounds the segments), so output is
     * identical; on corrupt streams reads stay within the input
     * allocation (error paths may differ, memory safety does not). */
    {
        const uint8_t *srcEnd = src + n;
        llim = srcEnd; elim = srcEnd; lrlim = srcEnd; mrlim = srcEnd; orlim = srcEnd;
    }
#endif
    uint64_t lbuf = 0, ebuf = 0;
    int ln = 0, en = 0;
    uint32_t llx = llState, mlx = mlState, ofx = ofState;
#ifndef ZF_BLOCKDEC
#define ZF_BLOCKDEC 0
#endif
#ifndef ZF_DECPF
#define ZF_DECPF 0
#endif
#ifndef ZF_TAILTRICK
#define ZF_TAILTRICK 0
#endif
#ifndef ZF_TAIL8
#define ZF_TAIL8 0
#endif
#ifndef ZF_MLENFAST
#define ZF_MLENFAST 1
#endif
#ifndef ZF_LAZYEXIT
#define ZF_LAZYEXIT 0
#endif
#define ZF_REFILL_LIT do { while (ln < 32) { \
        if (lp + 4 <= llim) { lbuf |= (uint64_t)ld32(lp) << ln; lp += 4; ln += 32; } \
        else if (lp < llim) { lbuf |= (uint64_t)*lp++ << ln; ln += 8; } \
        else break; } } while (0)
#define ZF_REFILL_EXTRA do { while (en < 32) { \
        if (ep + 4 <= elim) { ebuf |= (uint64_t)ld32(ep) << en; ep += 4; en += 32; } \
        else if (ep < elim) { ebuf |= (uint64_t)*ep++ << en; en += 8; } \
        else break; } } while (0)
#define ZF_GETBITS(nb_, val_) do { \
        if (en < (nb_)) { ZF_REFILL_EXTRA; } \
        val_ = (uint32_t)(ebuf & (((nb_) >= 32) ? 0xFFFFFFFFu : ((1u << (nb_)) - 1u))); \
        ebuf >>= (nb_); en -= (nb_); } while (0)
#ifndef ZF_PACKDEC
#define ZF_PACKDEC 0
#endif
#if ZF_PACKDEC
#define ZF_RANSDEC(X_, P_, LIM_, TAB_, SYM_) do { \
        uint32_t slot_ = (X_) & ((1u << RANS_SCALE) - 1u); \
        uint32_t e_ = (TAB_).packtab[slot_]; \
        uint32_t s_ = e_ & 63u; \
        (X_) = (uint32_t)((e_ >> 6) & 8191u) * ((X_) >> RANS_SCALE) + (slot_ - (e_ >> 19)); \
        while ((X_) < RANS_L) (X_) = ((X_) << 8) | (P_ < (LIM_) ? *(P_)++ : 0); \
        SYM_ = (int)s_; } while (0)
#else
#define ZF_RANSDEC(X_, P_, LIM_, TAB_, SYM_) do { \
        uint32_t slot_ = (X_) & ((1u << RANS_SCALE) - 1u); \
        uint32_t s_ = (TAB_).symof[slot_]; \
        (X_) = (uint32_t)(TAB_).freq[s_] * ((X_) >> RANS_SCALE) + (slot_ - (TAB_).cum[s_]); \
        while ((X_) < RANS_L) (X_) = ((X_) << 8) | (P_ < (LIM_) ? *(P_)++ : 0); \
        SYM_ = (int)s_; } while (0)
/* Branchless renorm: one conditional byte is folded into the state with
 * cset/csel instead of an unpredictable branch.  When P_ is at the end of
 * the input the byte is clamped to LIM_-1 (always inside the buffer); the
 * remainder loop still pads zeros exactly like the branchy form.  On valid
 * streams P_ < LIM_ whenever a renorm is needed, so bytes consumed and the
 * resulting state are identical to ZF_RANSDEC. */
#define ZF_RENORM_BL(X_, P_, LIM_) do { \
        uint32_t need_ = (uint32_t)((X_) < RANS_L); \
        const uint8_t *q_ = ((P_) < (LIM_)) ? (P_) : ((LIM_) - 1); \
        uint32_t byte_ = *q_; \
        (X_) = ((X_) << (need_ << 3)) | (byte_ & (0u - need_)); \
        (P_) += need_; \
        while ((X_) < RANS_L) (X_) = ((X_) << 8) | ((P_) < (LIM_) ? *(P_)++ : 0); \
    } while (0)
#define ZF_RANSDEC_BL(X_, P_, LIM_, TAB_, SYM_) do { \
        uint32_t slot_ = (X_) & ((1u << RANS_SCALE) - 1u); \
        uint32_t s_ = (TAB_).symof[slot_]; \
        (X_) = (uint32_t)(TAB_).freq[s_] * ((X_) >> RANS_SCALE) + (slot_ - (TAB_).cum[s_]); \
        ZF_RENORM_BL(X_, P_, LIM_); \
        SYM_ = (int)s_; } while (0)
#endif
#ifndef ZF_TWOPASS
#define ZF_TWOPASS 0
#endif
    if (fmt4) {
        /* ---- ZF4: one shared bit container for all LL/ML/OF symbols,
         * extra bits and rep indices; three tANS states. ---- */
        uint32_t llx = llState, mlx = mlState, ofx = ofState;
        uint32_t dreps4[4] = {1, 2, 4, 8};
        uint8_t *out = dst, *outEnd = dst + rawLen;
        uint64_t lbuf = 0;
        int ln = 0;
        const uint8_t *lp = litP;
        const uint8_t *llim = src + n;
        const uint16_t *ltab = huff.table;
        TansTab tll, tml, tof;
        tans_dec_fill(&tll, &llTab);
        tans_dec_fill(&tml, &mlTab);
        tans_dec_fill(&tof, &ofTab);
#ifndef ZF4_WIN
#define ZF4_WIN 1
#endif
        static const uint64_t z4_mask[64] = {
            0,1,3,7,15,31,63,127,255,511,1023,2047,4095,8191,16383,32767,
            65535,131071,262143,524287,1048575,2097151,4194303,8388607,
            16777215,33554431,67108863,134217727,268435455,536870911,
            1073741823,2147483647,4294967295ull,8589934591ull,17179869183ull,
            34359738367ull,68719476735ull,137438953471ull,274877906943ull,
            549755813887ull,1099511627775ull,2199023255551ull,4398046511103ull,
            8796093022207ull,17592186044415ull,35184372088831ull,
            70368744177663ull,140737488355327ull,281474976710655ull,
            562949953421311ull,1125899906842623ull,2251799813685247ull,
            4503599627370495ull,9007199254740991ull,18014398509481983ull,
            36028797018963967ull,72057594037927935ull,144115188075855871ull,
            288230376151711743ull,576460752303423487ull,1152921504606846975ull,
            2305843009213693951ull,4611686018427387903ull,9223372036854775807ull,
            18446744073709551615ull
        };
#if ZF4_WIN
        /* Window container: one 64-bit register loaded per field group;
         * fields are extracted by shift, the pointer advances once per
         * group by the exact consumed byte count.  A group spans at most
         * 42 bits and the window starts with at most 7 bits consumed, so
         * every read stays inside the 64-bit register (correct for all
         * inputs, not just typical ones). */
        const uint8_t *zp = litP + litLen;
        const uint8_t *zlim = src + n - 8;   /* 8 B trailing pad in the stream */
        uint64_t zw = 0;
        uint32_t zoff = 0;
#define Z4_LOAD() do { \
        zp += zoff >> 3; zoff &= 7; \
        const uint8_t *q_ = zp < zlim ? zp : zlim; \
        zw = ld64(q_); } while (0)
#define Z4_BITS(NB, V) do { \
        (V) = (uint32_t)(zw >> zoff) & (uint32_t)z4_mask[(NB)]; \
        zoff += (NB); } while (0)
#define Z4_SYM(TAB, ST, S, V) do { \
        uint32_t e_ = (TAB).dec[ST]; \
        uint32_t nb_ = (e_ >> 6) & 31u; \
        (S) = (int)(e_ & 63u); \
        (V) = (uint32_t)(zw >> zoff) & (uint32_t)z4_mask[nb_]; \
        zoff += nb_; \
        (ST) = (e_ >> 11) + (V); } while (0)
#ifndef ZF4_CHK
#define ZF4_CHK 0
#endif
#if ZF4_CHK
#undef Z4_LOAD
#define Z4_LOAD() do { if (zoff > 22) { \
        zp += zoff >> 3; zoff &= 7; \
        const uint8_t *q_ = zp < zlim ? zp : zlim; \
        zw = ld64(q_); } } while (0)
#define Z4_INIT() do { \
        const uint8_t *q_ = zp < zlim ? zp : zlim; \
        zw = ld64(q_); } while (0)
#else
#define Z4_INIT() Z4_LOAD()
#endif
#else
        const uint8_t *zp = litP + litLen;
        const uint8_t *zlim = src + n - 8;   /* 8 B trailing pad in the stream */
        uint64_t zbuf = 0;
        int zbn = 0;
#define Z4_LOAD() do { \
        const uint8_t *q_ = zp < zlim ? zp : zlim; \
        zbuf |= ld64(q_) << zbn; \
        zp += (63 - zbn) >> 3; \
        zbn |= 56; } while (0)
#define Z4_BITS(NB, V) do { \
        (V) = (uint32_t)(zbuf & (((uint64_t)1 << (NB)) - 1)); \
        zbuf >>= (NB); zbn -= (NB); } while (0)
#define Z4_SYM(TAB, ST, S, V) do { \
        uint32_t e_ = (TAB).dec[ST]; \
        uint32_t nb_ = (e_ >> 6) & 31u; \
        (S) = (int)(e_ & 63u); \
        (V) = (uint32_t)(zbuf & ((1u << nb_) - 1u)); \
        zbuf >>= nb_; zbn -= nb_; \
        (ST) = (e_ >> 11) + (V); } while (0)
#endif
        Z4_INIT();
        for (uint32_t i = 0; i < seqCount; i++) {
            int s, s2, s3;
            uint32_t ll, ml, off, xv;
            Z4_SYM(tll, llx, s, xv);
            Z4_BITS(ZLL_BITS[s], xv); ll = ZLL_BASE[s] + xv;
            Z4_LOAD();
            Z4_SYM(tml, mlx, s2, xv);
            Z4_BITS(ZML_BITS[s2], xv); ml = ZML_BASE[s2] + xv;
            Z4_LOAD();
            Z4_SYM(tof, ofx, s3, xv);
            if (s3 == 0) {
                Z4_BITS(2, xv);
                if (xv > 2) { g_zf_error = "bad rep"; return 0; }
                off = dreps4[xv];
                uint32_t v = dreps4[xv];
                for (uint32_t k2 = xv; k2 > 0; k2--) dreps4[k2] = dreps4[k2 - 1];
                dreps4[0] = v;
            } else {
                Z4_BITS(sym_bits(s3), xv); off = sym_base(s3) + xv;
                dreps4[2] = dreps4[1]; dreps4[1] = dreps4[0]; dreps4[0] = off;
            }
            Z4_LOAD();
            if (ll > (uint32_t)(outEnd - out)) { g_zf_error = "lit overflow"; return 0; }
            for (uint32_t k = 0; k < ll; k++) {
                if (ln < 11) { ZF_REFILL_LIT; }
                uint16_t e = ltab[lbuf & ((1u << LT_BITS) - 1u)];
                int len = e & 31;
                *out++ = (uint8_t)(e >> 5);
                lbuf >>= len; ln -= len;
            }
            if ((uint32_t)(off - 1) >= (uint32_t)(out - dst) || ml > (uint32_t)(outEnd - out)) {
                g_zf_error = "bad match"; return 0;
            }
            zf_copy_match(out, out - off, ml, off);
            out += ml;
        }
#undef Z4_SYM
#undef Z4_BITS
#undef Z4_LOAD
        while (out < outEnd) {
            if (ln < 11) { ZF_REFILL_LIT; }
            uint16_t e = ltab[lbuf & ((1u << LT_BITS) - 1u)];
            int len = e & 31;
            *out++ = (uint8_t)(e >> 5);
            lbuf >>= len; ln -= len;
        }
        if (out != outEnd) { g_zf_error = "size mismatch"; return 0; }
        return (size_t)(out - dst);
    }
#if ZF_TWOPASS && !ZF_LITCTX
    {
        uint8_t *litbuf = NULL;
        int fail = 0;
        if (totlit > rawLen) fail = 1;
        if (!fail) {
            litbuf = (uint8_t *)malloc(totlit ? (size_t)totlit : 1);
            if (!litbuf) fail = 1;
        }
        if (!fail) {
            uint8_t *lw = litbuf;
            const uint16_t *ltab = huff.table;
            for (uint32_t k = 0; k < totlit; k++) {
                if (ln < 11) { ZF_REFILL_LIT; }
                uint16_t e = ltab[lbuf & ((1u << LT_BITS) - 1u)];
                int len = e & 31;
                *lw++ = (uint8_t)(e >> 5);
                lbuf >>= len; ln -= len;
            }
        }
        if (!fail) {
            const uint8_t *lr = litbuf;
            uint64_t litpos = 0;
            for (uint32_t i = 0; i < seqCount && !fail; i++) {
                int s, s2, s3, nb;
                uint32_t ll, ml, off, xv;
                ZF_RANSDEC(llx, lrp, lrlim, llTab, s);
                ll = ZLL_BASE[s];
                nb = ZLL_BITS[s];
                if (nb) { ZF_GETBITS(nb, xv); ll += xv; }
                ZF_RANSDEC(mlx, mrp, mrlim, mlTab, s2);
                ml = ZML_BASE[s2];
                nb = ZML_BITS[s2];
                if (nb) { ZF_GETBITS(nb, xv); ml += xv; }
                ZF_RANSDEC(ofx, orp, orlim, ofTab, s3);
                if (s3 == 0) {
                    ZF_GETBITS(2, xv);
                    if (xv > 2) { fail = 1; break; }
                    off = dreps[xv];
                    uint32_t v = dreps[xv];
                    for (uint32_t k2 = xv; k2 > 0; k2--) dreps[k2] = dreps[k2-1];
                    dreps[0] = v;
                } else {
                    off = sym_base(s3);
                    nb = sym_bits(s3);
                    ZF_GETBITS(nb, xv); off += xv;
                    dreps[3]=dreps[2]; dreps[2]=dreps[1]; dreps[1]=dreps[0]; dreps[0]=off;
                }
                if (ll > (uint32_t)(outEnd - out)) { fail = 1; break; }
                if (litpos + ll > totlit) { fail = 1; break; }
                if (ll) memcpy(out, lr, ll);
                lr += ll; litpos += ll; out += ll;
                if (off == 0 || off > (uint32_t)(out - dst) || ml > (uint32_t)(outEnd - out)) { fail = 1; break; }
                zf_copy_match(out, out - off, ml, off);
                out += ml;
            }
            if (!fail) {
                size_t rem = (size_t)(outEnd - out);
                if (rem) {
                    if (litpos + rem > totlit) fail = 1;
                    else { memcpy(out, lr, rem); out = outEnd; }
                }
            }
        }
        free(litbuf);
        if (fail) { g_zf_error = "twopass decode fail"; return 0; }
    }
#elif ZF_BLOCKDEC
    {
        struct ZBlk { uint32_t ll, ml, off; } blk[64];
        uint32_t bi = 0;
        while (bi < seqCount) {
            uint32_t bn = seqCount - bi < 64 ? seqCount - bi : 64;
            for (uint32_t j = 0; j < bn; j++) {
                int s, s2, s3, nb;
                uint32_t xv;
                ZF_RANSDEC(llx, lrp, lrlim, llTab, s);
                blk[j].ll = ZLL_BASE[s];
                nb = ZLL_BITS[s];
                if (nb) { ZF_GETBITS(nb, xv); blk[j].ll += xv; }
                ZF_RANSDEC(mlx, mrp, mrlim, mlTab, s2);
                blk[j].ml = ZML_BASE[s2];
                nb = ZML_BITS[s2];
                if (nb) { ZF_GETBITS(nb, xv); blk[j].ml += xv; }
                ZF_RANSDEC(ofx, orp, orlim, ofTab, s3);
                if (s3 == 0) {
                    ZF_GETBITS(2, xv);
                    if (xv > 2) { g_zf_error = "bad rep"; return 0; }
                    blk[j].off = dreps[xv];
                    uint32_t v = dreps[xv];
                    for (uint32_t k2 = xv; k2 > 0; k2--) dreps[k2] = dreps[k2-1];
                    dreps[0] = v;
                } else {
                    uint32_t off = sym_base(s3);
                    nb = sym_bits(s3);
                    ZF_GETBITS(nb, xv); off += xv;
                    blk[j].off = off;
                    dreps[3]=dreps[2]; dreps[2]=dreps[1]; dreps[1]=dreps[0]; dreps[0]=off;
                }
            }
            for (uint32_t j = 0; j < bn; j++) {
                uint32_t ll = blk[j].ll, ml = blk[j].ml, off = blk[j].off;
        #if ZF_DECPF
        __builtin_prefetch(out - off, 0, 0);
        if (ml > 64) __builtin_prefetch(out - off + 64, 0, 0);
#endif
        if (ll > (uint32_t)(outEnd - out)) { g_zf_error = "lit overflow"; return 0; }
                {
                    const HuffDec *ht = (ZF_LITCTX && (bi + j) == 0) ? &huff0 : &huff;
                    const uint16_t *ltab = ht->table;
                    for (uint32_t k = 0; k < ll; k++) {
                        if (ln < 11) { ZF_REFILL_LIT; }
                        uint16_t e = ltab[lbuf & ((1u << LT_BITS) - 1u)];
                        int len = e & 31;
                        *out++ = (uint8_t)(e >> 5);
                        lbuf >>= len; ln -= len;
                    }
                }
                if (off == 0 || off > (uint32_t)(out - dst) || ml > (uint32_t)(outEnd - out)) {
                    g_zf_error = "bad match"; return 0;
                }
                zf_copy_match(out, out - off, ml, off);
                out += ml;
            }
            bi += bn;
        }
    }
#else
    for (uint32_t i = 0; i < seqCount; i++) {
        int s, s2, s3, nb;
        uint32_t ll, ml, off, xv;
        ZF_RANSDEC(llx, lrp, lrlim, llTab, s);
        ll = ZLL_BASE[s];
        nb = ZLL_BITS[s];
        if (nb) { ZF_GETBITS(nb, xv); ll += xv; }
        ZF_RANSDEC_BL(mlx, mrp, mrlim, mlTab, s2);
        ml = ZML_BASE[s2];
        nb = ZML_BITS[s2];
        if (nb) { ZF_GETBITS(nb, xv); ml += xv; }
        ZF_RANSDEC_BL(ofx, orp, orlim, ofTab, s3);
        if (s3 == 0) {
            ZF_GETBITS(2, xv);
            if (xv > 2) { g_zf_error = "bad rep"; return 0; }
            off = dreps[xv];
            uint32_t v = dreps[xv];
            for (uint32_t k2 = xv; k2 > 0; k2--) dreps[k2] = dreps[k2-1];
            dreps[0] = v;
        } else {
            off = sym_base(s3);
            nb = sym_bits(s3);
            ZF_GETBITS(nb, xv); off += xv;
            dreps[2]=dreps[1]; dreps[1]=dreps[0]; dreps[0]=off;
        }
#if ZF_DECPF
        __builtin_prefetch(out - off, 0, 0);
        if (ml > 64) __builtin_prefetch(out - off + 64, 0, 0);
#endif
        if (ll > (uint32_t)(outEnd - out)) { g_zf_error = "lit overflow"; return 0; }
        {
            const HuffDec *ht = (ZF_LITCTX && i == 0) ? &huff0 : &huff;
            const uint16_t *ltab = ht->table;
            for (uint32_t k = 0; k < ll; k++) {
                if (ln < 11) { ZF_REFILL_LIT; }
                uint16_t e = ltab[lbuf & ((1u << LT_BITS) - 1u)];
                int len = e & 31;
                *out++ = (uint8_t)(e >> 5);
                lbuf >>= len; ln -= len;
            }
        }
        /* off >= 1 always (rep table entries are match offsets; for
         * s3 >= 1 sym_base is a power of two >= 1 and xv < sym_base),
         * so off == 0 || off > avail is exactly off - 1 >= avail
         * (avail < 2^32), one unsigned compare instead of two. */
        if ((uint32_t)(off - 1) >= (uint32_t)(out - dst) || ml > (uint32_t)(outEnd - out)) {
            g_zf_error = "bad match"; return 0;
        }
        zf_copy_match(out, out - off, ml, off);
        out += ml;
    }
#endif
#if ZF_LITCTX == 2
    {
        size_t tailn = 0;
        while (out < outEnd) {
            const HuffDec *ht = (tailn >= 8192) ? &huff0 : &huff;
            if (ln < 11) { ZF_REFILL_LIT; }
            uint16_t e = ht->table[lbuf & ((1u << LT_BITS) - 1u)];
            int len = e & 31;
            *out++ = (uint8_t)(e >> 5);
            lbuf >>= len; ln -= len;
            tailn++;
        }
    }
#else
    while (out < outEnd) {
        if (ln < 11) { ZF_REFILL_LIT; }
        uint16_t e = huff.table[lbuf & ((1u << LT_BITS) - 1u)];
        int len = e & 31;
        *out++ = (uint8_t)(e >> 5);
        lbuf >>= len; ln -= len;
    }
#endif
    if (out != outEnd) { g_zf_error = "size mismatch"; return 0; }
    return (size_t)(out - dst);
}

size_t ZF_decompress_scratch(const uint8_t *src, size_t n, uint8_t *dst, size_t cap,
                             uint8_t *scratch, size_t scratch_cap) {
    g_zf_error = "ok";
    if (!src || !dst) { g_zf_error = "null"; return 0; }
    if (n < 8) { g_zf_error = "bad magic"; return 0; }
    int hdr3, fmt4 = 0, fmt5 = 0;
    if (memcmp(src, "ZF2\0", 4) == 0) {
        if (n < 24) { g_zf_error = "bad magic"; return 0; }
        hdr3 = 0;
    } else if (memcmp(src, "ZF3\0", 4) == 0) {
        hdr3 = 1;
    } else if (memcmp(src, "ZF4\0", 4) == 0) {
        hdr3 = 1; fmt4 = 1;
    } else if (memcmp(src, "ZF5\0", 4) == 0) {
        hdr3 = 1; fmt5 = 1;
    } else { g_zf_error = "bad magic"; return 0; }
    const uint8_t *p = src + 4;
    uint64_t rawLen64 = 0, seqCount64 = 0, litLen64 = 0, extraLen64 = 0, llLen64 = 0, mlLen64 = 0, ofLen64 = 0, totlit64 = 0, seqLen64 = 0;
    size_t used;
    size_t havail = n - 4;
    if (get_varint(p, havail, &rawLen64, &used)) { g_zf_error = "bad header"; return 0; }
    p += used; havail -= used;
    if (get_varint(p, havail, &seqCount64, &used)) { g_zf_error = "bad header"; return 0; }
    p += used; havail -= used;
    if (get_varint(p, havail, &litLen64, &used)) { g_zf_error = "bad header"; return 0; }
    p += used; havail -= used;
    if (fmt5) {
        if (get_varint(p, havail, &totlit64, &used)) { g_zf_error = "bad header"; return 0; }
        p += used; havail -= used;
        if (get_varint(p, havail, &seqLen64, &used)) { g_zf_error = "bad header"; return 0; }
        p += used; havail -= used;
    } else {
    if (!fmt4) {
    if (get_varint(p, havail, &extraLen64, &used)) { g_zf_error = "bad header"; return 0; }
    p += used; havail -= used;
    if (get_varint(p, havail, &llLen64, &used)) { g_zf_error = "bad header"; return 0; }
    p += used; havail -= used;
    if (get_varint(p, havail, &mlLen64, &used)) { g_zf_error = "bad header"; return 0; }
    p += used; havail -= used;
    }
    if (!hdr3) {
        if (get_varint(p, havail, &ofLen64, &used)) { g_zf_error = "bad header"; return 0; }
        p += used; havail -= used;
    }
#if ZF_TWOPASS
    if (get_varint(p, havail, &totlit64, &used)) { g_zf_error = "bad header"; return 0; }
    p += used; havail -= used;
#else
    (void)totlit64;
#endif
    }
    uint32_t rawLen = (uint32_t)rawLen64, seqCount = (uint32_t)seqCount64;
    uint32_t litLen = (uint32_t)litLen64, extraLen = (uint32_t)extraLen64;
    uint32_t llLen = (uint32_t)llLen64, mlLen = (uint32_t)mlLen64, ofLen = (uint32_t)ofLen64;
    uint32_t totlit = (uint32_t)totlit64;
    uint32_t seqLen = (uint32_t)seqLen64;
    if (!fmt5) { (void)seqLen; }
#if ZF_TWOPASS
#else
    if (!fmt5) totlit = 0;
#endif
    if ((size_t)rawLen > cap) { g_zf_error = "dst too small"; return 0; }
    if (fmt5) {
        if (totlit > rawLen) { g_zf_error = "bad totlit"; return 0; }
        if (havail < 1) { g_zf_error = "bad header"; return 0; }
        int seqMode = *p++; havail--;
        int singleLit = -1, singleOF = -1;
        if (seqMode == 1) {
            uint8_t *tabmem;
            int tab_owned = 0;
            if (scratch && scratch_cap >= totlit + 32 + ZF5_SCRATCH_TABLES) {
                tabmem = scratch + ((totlit + 32 + 15) & ~(size_t)15);
            } else {
                tabmem = (uint8_t *)malloc(ZF5_SCRATCH_TABLES);
                if (!tabmem) { g_zf_error = "oom tables"; return 0; }
                tab_owned = 1;
            }
            uint8_t *litLens = tabmem;
            uint8_t *ofLens = litLens + 256;
            uint8_t *jointLens = ofLens + ZNOF;
            uint8_t *ofExtra = jointLens + ZNPAIR;
            uint8_t *tp = (uint8_t *)(((uintptr_t)(ofExtra + ZNOF) + 15) & ~(uintptr_t)15);
            uint16_t *litTab = (uint16_t *)tp; tp += (1u << LT_BITS) * 2;
            uint16_t *ofTab = (uint16_t *)tp; tp += (1u << LT_BITS) * 2;
            uint16_t *jtab = (uint16_t *)tp;
            if (zf5_get_lens(&p, &havail, litLens, 256, LIT_MAXBITS, &singleLit)) {
                if (tab_owned) free(tabmem);
                g_zf_error = "bad lens"; return 0;
            }
            int singleJoint = -1;
            if (zf5_get_joint_lens(&p, &havail, jointLens, ZNPAIR, JT_BITS, &singleJoint) ||
                zf5_get_lens(&p, &havail, ofLens, ZNOF, LT_BITS, &singleOF)) {
                if (tab_owned) free(tabmem);
                g_zf_error = "bad lens"; return 0;
            }
            size_t hdrLen = (size_t)(p - src);
            if ((uint64_t)hdrLen + litLen + seqLen + 8 > n) { if (tab_owned) free(tabmem); g_zf_error = "truncated streams"; return 0; }
            if (singleLit >= 0 && litLen != 0) { if (tab_owned) free(tabmem); g_zf_error = "bad lit section"; return 0; }
            if (singleLit < 0 && !zf5_kraft_ok(litLens, 256, LT_BITS)) { if (tab_owned) free(tabmem); g_zf_error = "bad lit table"; return 0; }
            if (singleOF < 0 && !zf5_kraft_ok(ofLens, ZNOF, LT_BITS)) { if (tab_owned) free(tabmem); g_zf_error = "bad of table"; return 0; }
            for (int i = 0; i < ZNOF; i++) ofExtra[i] = (uint8_t)(i == 0 ? 2 : i - 1);
            if (singleLit >= 0) { for (uint32_t k = 0; k < (1u << LT_BITS); k++) litTab[k] = (uint16_t)(singleLit << 5); }
            else huff_dec_init_rev(litTab, litLens, 256, LT_BITS);
            if (singleJoint >= 0) {
                uint32_t ll = (uint32_t)singleJoint / ZNML, ml = (uint32_t)singleJoint % ZNML;
                uint16_t e = (uint16_t)((ml << 10) | (ll << 4));
                for (uint32_t k = 0; k < (1u << JT_BITS); k++) jtab[k] = e;
            } else if (huff_dec_init_joint(jtab, jointLens, ZNPAIR, JT_BITS)) {
                if (tab_owned) free(tabmem);
                g_zf_error = "bad joint table"; return 0;
            }
            if (singleOF >= 0) { uint16_t e = (uint16_t)((ofExtra[singleOF] << 10) | (singleOF << 4)); for (uint32_t k = 0; k < (1u << LT_BITS); k++) ofTab[k] = e; }
            else huff_dec_init_seq(ofTab, ofLens, ofExtra, ZNOF, LT_BITS);
#ifdef ZF_ILP2
            size_t r = zf5_decode_huff_joint2(p, litLen, p + litLen, seqLen, dst, rawLen, totlit, seqCount,
                                              singleLit, litTab, jtab, ofTab);
#else
            size_t r = zf5_decode_huff_joint(p, litLen, p + litLen, seqLen, dst, rawLen, totlit, seqCount,
                                             singleLit, litTab, jtab, ofTab, scratch, scratch_cap);
#endif
            if (tab_owned) free(tabmem);
            return r;
        } else if (seqMode == 0) {
            uint8_t litLens[256], ofLens[ZNOF];
            if (zf5_get_lens(&p, &havail, litLens, 256, LIT_MAXBITS, &singleLit)) {
                g_zf_error = "bad lens"; return 0;
            }
            return zf5_decode_fmt5_sep(src, n, p, havail, p + litLen, litLen,
                                       p + litLen + seqLen, seqLen, dst, rawLen, totlit,
                                       seqCount, singleLit, litLens, ofLens);
        } else {
            g_zf_error = "bad seq mode"; return 0;
        }
    }
    return zf5_decode_rans(src, n, p, havail, dst, rawLen, seqCount, litLen, extraLen,
                           llLen, mlLen, ofLen, totlit, seqLen, hdr3, fmt4, fmt5);
}

size_t ZF_decompress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    return ZF_decompress_scratch(src, n, dst, cap, NULL, 0);
}

static const uint8_t zf_warm_stream[] = {90,70,53,0,132,32,132,1,251,5,204,7,145,2,1,1,215,255,79,81,191,247,255,183,191,247,255,253,255,255,255,151,23,139,219,249,212,166,83,172,190,238,184,45,213,13,103,247,170,154,170,153,149,170,136,170,154,170,170,148,168,121,138,135,136,102,167,135,137,138,169,169,168,154,119,168,168,167,168,168,153,120,152,153,170,167,169,170,101,101,100,102,149,87,86,101,88,84,117,166,167,170,154,168,154,170,170,154,154,169,170,170,154,170,170,170,152,170,170,170,170,170,154,168,170,170,154,169,137,138,169,153,170,138,170,170,170,170,154,153,2,78,0,84,101,85,102,86,87,101,119,103,119,119,118,103,119,117,119,119,119,119,119,86,119,119,119,119,118,117,119,119,119,119,119,119,119,119,119,87,119,119,2,0,0,0,0,1,0,0,1,0,1,38,1,1,2,5,0,37,0,0,0,1,0,2,1,41,0,0,2,13,31,0,6,44,1,0,1,46,0,1,47,0,5,2,41,2,7,40,9,41,0,18,31,0,0,7,1,39,3,47,0,4,1,3,39,1,0,0,152,1,0,7,41,11,92,103,0,71,253,1,1,251,31,0,0,0,102,103,37,51,50,117,248,0,0,0,174,0,0,0,162,0,0,0,95,228,143,130,48,29,180,240,50,16,244,124,193,225,120,70,194,74,89,19,161,139,210,139,134,48,161,71,36,158,83,126,239,121,223,158,220,45,27,250,246,181,143,45,189,120,114,228,255,145,117,186,34,39,205,167,253,251,154,209,134,141,21,190,156,183,241,235,107,183,93,125,236,106,119,227,179,87,31,95,63,184,61,71,171,157,63,191,238,59,251,178,197,88,119,133,39,51,111,124,252,223,171,143,253,234,185,243,143,126,188,254,233,157,247,45,205,187,55,237,196,167,137,199,61,92,249,231,85,167,63,54,177,237,214,165,193,225,133,127,192,246,115,111,58,114,229,225,243,15,63,41,254,254,178,87,39,108,250,168,15,191,6,127,250,125,47,153,186,243,253,155,218,122,216,239,15,246,159,124,234,109,114,243,226,242,199,15,94,185,251,201,235,239,58,181,244,232,169,63,204,187,87,46,94,252,241,242,217,196,175,81,239,116,10,189,121,52,48,243,133,62,108,214,103,7,103,127,251,53,239,252,116,235,228,192,253,91,187,231,227,255,28,122,238,210,176,28,104,232,141,17,60,209,12,250,64,198,8,84,184,224,180,0,30,144,100,76,117,24,120,117,12,89,2,101,84,145,76,1,203,51,137,60,36,105,185,154,140,108,69,14,197,161,8,206,26,26,150,141,129,209,158,67,175,57,57,141,92,41,26,67,32,234,36,196,64,109,55,56,9,44,104,181,217,234,245,74,189,94,169,186,143,169,202,223,22,47,90,119,89,44,57,116,170,165,87,192,40,199,35,134,161,164,76,145,221,198,82,20,158,12,129,226,51,93,42,195,48,183,160,206,153,195,192,229,185,227,182,48,170,244,176,220,218,92,99,148,13,180,80,9,61,25,2,39,135,132,3,210,47,63,63,132,137,14,202,226,142,59,249,118,228,219,199,87,219,173,0,150,108,132,145,50,19,22,3,231,36,12,141,6,129,218,99,91,96,238,137,169,185,197,178,198,40,103,150,169,125,81,134,66,86,160,212,140,190,141,57,73,166,75,99,180,108,115,108,65,200,9,21,207,227,9,54,55,235,134,222,58,107,195,22,78,206,25,138,76,137,75,29,39,75,59,186,21,231,67,108,89,140,141,141,203,243,202,117,84,177,184,163,80,24,195,53,134,162,111,91,13,151,4,196,72,97,165,243,59,23,136,141,49,54,43,129,58,45,86,48,27,99,192,149,78,121,32,22,27,67,132,56,143,172,48,83,135,194,197,8,227,58,32,70,30,75,222,104,40,148,43,125,69,168,170,211,153,96,160,117,206,198,200,22,1,194,202,217,172,105,12,138,171,166,59,8,149,8,129,58,141,145,33,66,136,224,228,157,96,162,100,166,195,6,69,75,35,172,36,122,83,67,161,61,246,133,149,96,37,49,108,242,194,238,74,234,252,10,8,35,84,10,27,97,132,132,33,220,137,102,186,20,192,220,73,98,44,131,233,82,10,146,76,7,33,239,123,82,24,99,92,113,26,99,170,214,43,213,122,165,142,140,149,224,164,37,18,70,198,152,173,87,42,170,194,12,69,133,120,84,237,49,220,58,41,160,42,122,231,2,49,128,169,74,106,209,69,167,57,136,39,162,45,159,232,90,249,176,235,156,42,157,243,136,231,17,80,36,41,197,236,172,133,238,141,213,62,67,59,3,159,13,138,66,202,172,171,97,4,83,85,99,63,5,194,234,123,153,188,113,131,38,78,188,223,121,89,220,197,92,246,123,5,155,29,234,98,136,255,207,9,108,162,130,172,118,2,12,61,10,26,145,34,211,10,53,12,157,15,123,200,25,88,114,218,37,190,234,146,154,57,81,56,80,88,208,73,75,3,114,21,73,87,246,193,102,9,160,115,205,227,119,111,191,201,96,207,157,92,237,184,167,212,73,84,42,118,15,169,2,6,153,145,198,9,152,4,192,157,97,82,30,30,227,53,5,218,81,134,87,25,5,129,124,128,69,234,78,180,4,132,0,137,175,122,35,250,227,26,26,155,12,204,245,49,226,200,155,81,4,146,83,106,220,18,56,26,28,155,16,175,226,93,180,2,109,21,248,11,235,200,232,105,113,110,56,64,52,111,15,213,20,114,200,6,31,168,144,178,125,189,91,9,108,35,225,10,50,251,56,2,90,138,58,0,120,223,93,137,155,114,158,130,196,45,128,57,213,25,44,195,138,150,138,129,185,44,181,253,227,218,205,130,148,85,105,245,33,119,161,189,143,117,102,220,79,150,147,223,62,170,115,38,181,127,110,87,197,47,131,167,66,18,254,31,0,0,0,0,0,0,0,0};
static uint8_t zf_warm_scratch[ZF5_SCRATCH_TABLES + 4096];

void ZF_warm(void) {
    const volatile uint64_t *z = ztab;
    const volatile uint32_t *m = zf5_mask;
    uint64_t s = z[0] + z[ZNLL + ZNML - 1];
    uint32_t t = m[0] + m[32];
    (void)s; (void)t;
    static uint8_t zf_warm_out[4096];
    (void)ZF_decompress_scratch(zf_warm_stream, sizeof(zf_warm_stream), zf_warm_out, sizeof(zf_warm_out),
                                zf_warm_scratch, sizeof(zf_warm_scratch));
}

/* ---- lab format selector ---- */

size_t ZF_compress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    return zf_compress_impl(src, n, dst, cap, 5);
}
size_t ZF_compress_fmt(const uint8_t *src, size_t n, uint8_t *dst, size_t cap, int fmt) {
    return zf_compress_impl(src, n, dst, cap, fmt);
}
size_t ZF_compress_win(const uint8_t *src, size_t n, uint8_t *dst, size_t cap, uint32_t win) {
    uint32_t saved = g_zf_rowwin;
    if (win) g_zf_rowwin = win;
    size_t r = zf_compress_impl(src, n, dst, cap, 5);
    g_zf_rowwin = saved;
    return r;
}
