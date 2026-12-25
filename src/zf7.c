#include <stdio.h>
/* ZF7: ultra-fast LZ77 + 4-stream token Huffman codec (profile 51 /
 * block codec 10).  Same match finder as zf6 (hash4 + hash8 tables +
 * 4 reps, lazy probe, row-associative chains) with a 64 KiB window.
 * Stream format: "ZF7\0" + varints (rawLen, seqCount, recLen, extLen,
 * tailLen, ntok) + mode byte (bit 7 = rk3 fast-loop hint) + 3 hlen
 * varints (hlen[3] derived) + packed 4-bit code lengths + token table
 * + 4 interleaved Huffman token streams + interleaved offset/literal
 * records + escape extras + tail.  Decoder: 4-stream interleaved
 * 11-bit Huffman table (shift-8 entry = token value << 8 | length),
 * chunked token buffer, header-selected rk3-only or general fast loop
 * (direct offset encoding, no +1), 16-byte copies. */
#include "zfast.h"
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
#include <math.h>

static _Thread_local const char *g_zf_error = "ok";
const char *ZF_error(void) { return g_zf_error; }

#ifndef ZF_HB4
#define ZF_HB4 13
#endif
#ifndef ZF_HB8
#define ZF_HB8 14
#endif
#ifndef ZF_MINMATCH
#define ZF_MINMATCH 4
#endif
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
#ifndef ZF_MAXOFF
#define ZF_MAXOFF 65535
#endif
#ifndef ZF_REPBIAS
#define ZF_REPBIAS 0
#endif
#define ZF_BETTER(l, b, rep) ((l) > (b) + ((rep) >= 0 ? ZF_REPBIAS : 0))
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

size_t ZF_compressBound(size_t n) { return n + n / 2 + n / 8 + 65536; }



/* ---- ZF8 lab prototype: interleaved records + token Huffman ---- */
#define ZF6_LLMAX 254
#define ZF6_MLMAX 1023
typedef struct { uint32_t key, cnt, tok; } ZF8Ent;
static inline uint32_t zf6_hash(uint32_t k) { k ^= k >> 16; k *= 0x7feb352du; k ^= k >> 15; k *= 0x846ca68bu; k ^= k >> 16; return k; }
static int zf6_cmp_cnt(const void *a, const void *b) {
    uint32_t x = ((const ZF8Ent *)a)->cnt, y = ((const ZF8Ent *)b)->cnt;
    return x < y ? 1 : x > y ? -1 : 0;
}
static inline int zf6_vlen(uint32_t v) { int n = 1; while (v >= 128) { v >>= 7; n++; } return n; }
typedef struct { uint32_t w; int a, b, sym; } ZF8HNode;
static int zf6_huff_lengths(const uint32_t *freq, int nsym, uint8_t *len, int maxBits) {
    ZF8HNode nodes[8192]; int heap[8192], stack[8192], depth[8192];
    int ns = 0; for (int i = 0; i < nsym; i++) if (freq[i]) ns++;
    memset(len, 0, (size_t)nsym);
    if (ns == 0) return -1;
    if (ns == 1) { for (int i = 0; i < nsym; i++) if (freq[i]) len[i] = 1; return 0; }
    int alo = 0, ahi = 24;
    while (alo < ahi) {
        int attempt = (alo + ahi) >> 1; uint32_t bias = attempt ? (1u << (attempt - 1)) : 0;
        int next = 0, heapn = 0;
        for (int i = 0; i < nsym; i++) if (freq[i]) { nodes[next].w = freq[i] + bias; nodes[next].a = nodes[next].b = -1; nodes[next].sym = i; heap[heapn++] = next++; }
        for (int i = heapn / 2 - 1; i >= 0; i--) { int v = heap[i], j = i; while (2*j+1 < heapn) { int c = 2*j+1; if (c+1 < heapn && (nodes[heap[c+1]].w < nodes[heap[c]].w || (nodes[heap[c+1]].w == nodes[heap[c]].w && heap[c+1] < heap[c]))) c++; if (nodes[heap[c]].w >= nodes[v].w && !(nodes[heap[c]].w == nodes[v].w && heap[c] < v)) break; heap[j] = heap[c]; j = c; } heap[j] = v; }
#define ZF6_POP() ({ int r = heap[0]; int x = heap[--heapn]; if (heapn) { int j = 0; while (2*j+1 < heapn) { int c = 2*j+1; if (c+1 < heapn && (nodes[heap[c+1]].w < nodes[heap[c]].w || (nodes[heap[c+1]].w == nodes[heap[c]].w && heap[c+1] < heap[c]))) c++; if (nodes[heap[c]].w >= nodes[x].w && !(nodes[heap[c]].w == nodes[x].w && heap[c] < x)) break; heap[j] = heap[c]; j = c; } heap[j] = x; } r; })
        while (heapn > 1) { int a = ZF6_POP(), b = ZF6_POP(); nodes[next].w = nodes[a].w + nodes[b].w; nodes[next].a = a; nodes[next].b = b; nodes[next].sym = -1; int j = heapn++; heap[j] = next; while (j > 0) { int par = (j-1)>>1; if (nodes[heap[par]].w <= nodes[heap[j]].w && !(nodes[heap[par]].w == nodes[heap[j]].w && heap[par] > heap[j])) break; int t = heap[par]; heap[par] = heap[j]; heap[j] = t; j = par; } next++; }
        memset(len, 0, (size_t)nsym); int sp = 0; stack[sp] = heap[0]; depth[sp] = 0; sp++; int maxd = 0;
        while (sp) { sp--; int nd = stack[sp], d = depth[sp]; if (nodes[nd].sym >= 0) { len[nodes[nd].sym] = (uint8_t)(d ? d : 1); if (d > maxd) maxd = d; } else { stack[sp] = nodes[nd].a; depth[sp] = d+1; sp++; stack[sp] = nodes[nd].b; depth[sp] = d+1; sp++; } }
        if (maxd <= maxBits) ahi = attempt; else alo = attempt + 1;
    }
    if (alo >= 24) return -1;
    { uint32_t bias = alo ? (1u << (alo - 1)) : 0; int next = 0, heapn = 0;
      for (int i = 0; i < nsym; i++) if (freq[i]) { nodes[next].w = freq[i] + bias; nodes[next].a = nodes[next].b = -1; nodes[next].sym = i; heap[heapn++] = next++; }
      for (int i = heapn/2-1; i>=0; i--) { int v=heap[i],j=i; while(2*j+1<heapn){int c=2*j+1; if(c+1<heapn&&(nodes[heap[c+1]].w<nodes[heap[c]].w||(nodes[heap[c+1]].w==nodes[heap[c]].w&&heap[c+1]<heap[c])))c++; if(nodes[heap[c]].w>=nodes[v].w&&!(nodes[heap[c]].w==nodes[v].w&&heap[c]<v))break; heap[j]=heap[c];j=c;}heap[j]=v;}
      while (heapn > 1) { int a = ZF6_POP(), b = ZF6_POP(); nodes[next].w = nodes[a].w + nodes[b].w; nodes[next].a = a; nodes[next].b = b; nodes[next].sym = -1; int j = heapn++; heap[j] = next; while (j > 0) { int par = (j-1)>>1; if (nodes[heap[par]].w <= nodes[heap[j]].w && !(nodes[heap[par]].w == nodes[heap[j]].w && heap[par] > heap[j])) break; int t=heap[par];heap[par]=heap[j];heap[j]=t;j=par; } next++; }
      memset(len, 0, (size_t)nsym); int sp2 = 0; stack[sp2] = heap[0]; depth[sp2] = 0; sp2++;
      while (sp2) { sp2--; int nd = stack[sp2], d = depth[sp2]; if (nodes[nd].sym >= 0) len[nodes[nd].sym] = (uint8_t)(d ? d : 1); else { stack[sp2]=nodes[nd].a; depth[sp2]=d+1; sp2++; stack[sp2]=nodes[nd].b; depth[sp2]=d+1; sp2++; } }
    }
#undef ZF6_POP
    return 0;
}
typedef struct { uint8_t *buf; size_t cap, len; uint64_t bits; int nbits; } ZF8BW;
static inline void zf6_bw_put(ZF8BW *b, uint32_t v, int n) {
    b->bits = (b->bits << n) | v; b->nbits += n;
    while (b->nbits >= 8) { b->nbits -= 8; b->buf[b->len++] = (uint8_t)(b->bits >> b->nbits); }
    b->bits &= (b->nbits ? ((1ULL << b->nbits) - 1) : 0);
}
static inline void zf6_bw_flush(ZF8BW *b) { if (b->nbits) { b->buf[b->len++] = (uint8_t)(b->bits << (8 - b->nbits)); b->nbits = 0; } }

static size_t zf6_emit(const ZSeq *seqs, size_t ns, const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    uint8_t *repk = (uint8_t *)malloc(ns ? ns : 1);
    uint32_t *keys = (uint32_t *)malloc((ns ? ns : 1) * sizeof(uint32_t));
    uint16_t *tokid = (uint16_t *)malloc((ns ? ns : 1) * sizeof(uint16_t));
    if (!repk || !keys || !tokid) { free(repk); free(keys); free(tokid); g_zf_error = "oom"; return 0; }
    uint32_t e0 = 1, e1 = 2, e2 = 4;
    size_t totlit = 0, nonrep = 0, pos = 0;
    for (size_t i = 0; i < ns; i++) {
        uint32_t ll = seqs[i].ll, ml = seqs[i].ml, off = seqs[i].off;
        int rk;
        if (off == e0) rk = 0;
        else if (off == e1) { rk = 1; uint32_t v = e1; e1 = e0; e0 = v; }
        else if (off == e2) { rk = 2; uint32_t v = e2; e2 = e1; e1 = e0; e0 = v; }
        else { rk = 3; e2 = e1; e1 = e0; e0 = off; nonrep++; }
        repk[i] = (uint8_t)rk;
        keys[i] = (ll <= ZF6_LLMAX && ml <= ZF6_MLMAX) ? ((ll << 18) | (ml << 2) | (uint32_t)rk) : 0xFFFFFFFFu;
        totlit += ll;
        pos += ll + ml;
    }
    if (pos > n) { free(repk); free(keys); free(tokid); g_zf_error = "bad parse"; return 0; }
    size_t tailLen = n - pos;
    size_t hsz = 1 << 18;
    ZF8Ent *ht = (ZF8Ent *)calloc(hsz, sizeof(ZF8Ent));
    if (!ht) { free(repk); free(keys); free(tokid); g_zf_error = "oom"; return 0; }
    size_t distinct = 0;
    for (size_t i = 0; i < ns; i++) {
        uint32_t k = keys[i];
        if (k == 0xFFFFFFFFu) continue;
        uint32_t h = zf6_hash(k) & (hsz - 1);
        while (ht[h].cnt && ht[h].key != k) h = (h + 1) & (hsz - 1);
        if (!ht[h].cnt) { if (distinct >= hsz / 2) continue; ht[h].key = k; ht[h].cnt = 1; distinct++; }
        else ht[h].cnt++;
    }
    ZF8Ent *ents = (ZF8Ent *)malloc((distinct ? distinct : 1) * sizeof(ZF8Ent));
    if (!ents) { free(ht); free(repk); free(keys); free(tokid); g_zf_error = "oom"; return 0; }
    size_t ne = 0;
    for (size_t h = 0; h < hsz; h++) if (ht[h].cnt) ents[ne++] = ht[h];
    qsort(ents, ne, sizeof(ZF8Ent), zf6_cmp_cnt);
    uint32_t *freq = (uint32_t *)malloc(4096 * sizeof(uint32_t));
    uint8_t *lens = (uint8_t *)malloc(4096);
    uint32_t *codes = (uint32_t *)malloc(4096 * sizeof(uint32_t));
    uint8_t *bestLens = (uint8_t *)malloc(4096);
    uint32_t *bestCodes = (uint32_t *)malloc(4096 * sizeof(uint32_t));
    if (!freq || !lens || !codes || !bestLens || !bestCodes) { free(freq); free(lens); free(codes); free(bestLens); free(bestCodes); free(ents); free(ht); free(repk); free(keys); free(tokid); g_zf_error = "oom"; return 0; }
    size_t bestTotal = (size_t)-1;
    size_t bestNtok = 0; int bestMode = 0;
    size_t cands[] = { 32, 64, 128, 256, 512, 1024, 2048 };
    size_t lastNtok = 0;
    for (int ci = 0; ci < 7; ci++) {
        size_t ntok = cands[ci];
        if (ntok > distinct + 1) ntok = distinct + 1;
        if (ntok < 2) ntok = 2;
        if (ntok > 2048) ntok = 2048;
        if (ntok == lastNtok) continue;
        lastNtok = ntok;
        memset(ht, 0, hsz * sizeof(ZF8Ent));
        size_t nnorm = ntok - 1;
        if (nnorm > ne) nnorm = ne;
        for (size_t i = 0; i < nnorm; i++) {
            uint32_t k = ents[i].key;
            uint32_t h = zf6_hash(k) & (hsz - 1);
            while (ht[h].cnt && ht[h].key != k) h = (h + 1) & (hsz - 1);
            ht[h].key = k; ht[h].cnt = 1; ht[h].tok = (uint32_t)i;
        }
        memset(freq, 0, ntok * sizeof(uint32_t));
        size_t extLen2 = 0;
        for (size_t i = 0; i < ns; i++) {
            uint32_t k = keys[i];
            uint32_t t = (uint32_t)(ntok - 1);
            if (k != 0xFFFFFFFFu) {
                uint32_t h = zf6_hash(k) & (hsz - 1);
                while (ht[h].cnt && ht[h].key != k) h = (h + 1) & (hsz - 1);
                if (ht[h].cnt) t = ht[h].tok;
            }
            if (t == ntok - 1) extLen2 += 1 + (size_t)zf6_vlen(seqs[i].ll) + (size_t)zf6_vlen(seqs[i].ml);
            tokid[i] = (uint16_t)t;
            freq[t]++;
        }
        size_t recLen2 = nonrep * 2 + totlit;
        size_t hdrBase = 4 + (size_t)zf6_vlen((uint32_t)n) + (size_t)zf6_vlen((uint32_t)ns) +
                         (size_t)zf6_vlen((uint32_t)recLen2) + (size_t)zf6_vlen((uint32_t)extLen2) +
                         (size_t)zf6_vlen((uint32_t)tailLen) + (size_t)zf6_vlen((uint32_t)ntok) + 1 + ntok * 4;
        if (ntok <= 256) {
            size_t total = hdrBase + ns + recLen2 + extLen2 + tailLen + 32;
            if (total < bestTotal) { bestTotal = total; bestNtok = ntok; bestMode = 0; }
        }
        if (zf6_huff_lengths(freq, (int)ntok, lens, 11) == 0) {
            uint32_t code = 0; int prev = 0;
            for (int l = 1; l <= 11; l++) {
                code <<= (l - prev);
                for (size_t s = 0; s < ntok; s++) if (lens[s] == l) codes[s] = code++;
                prev = l;
            }
            size_t hbytes = 0, hvar = 0;
            for (int k = 0; k < 4; k++) {
                uint64_t bits = 0;
                for (size_t i = (size_t)k; i < ns; i += 4) bits += lens[tokid[i]];
                size_t bl = (size_t)((bits + 7) / 8);
                hbytes += bl;
                if (k < 3) hvar += (size_t)zf6_vlen((uint32_t)bl);
            }
            size_t total = hdrBase + (ntok + 1) / 2 + hvar + hbytes + recLen2 + extLen2 + tailLen + 32;
            if (total < bestTotal) {
                bestTotal = total; bestNtok = ntok; bestMode = 1;
                memcpy(bestLens, lens, ntok);
                memcpy(bestCodes, codes, ntok * sizeof(uint32_t));
            }
        }
    }
    if (bestTotal == (size_t)-1) { free(freq); free(lens); free(codes); free(bestLens); free(bestCodes); free(ents); free(ht); free(repk); free(keys); free(tokid); g_zf_error = "no mode"; return 0; }
    /* rebuild map for bestNtok */
    memset(ht, 0, hsz * sizeof(ZF8Ent));
    size_t nnorm = bestNtok - 1;
    if (nnorm > ne) nnorm = ne;
    for (size_t i = 0; i < nnorm; i++) {
        uint32_t k = ents[i].key;
        uint32_t h = zf6_hash(k) & (hsz - 1);
        while (ht[h].cnt && ht[h].key != k) h = (h + 1) & (hsz - 1);
        ht[h].key = k; ht[h].cnt = 1; ht[h].tok = (uint32_t)i;
    }
    size_t extLen = 0;
    for (size_t i = 0; i < ns; i++) {
        uint32_t k = keys[i];
        uint32_t t = (uint32_t)(bestNtok - 1);
        if (k != 0xFFFFFFFFu) {
            uint32_t h = zf6_hash(k) & (hsz - 1);
            while (ht[h].cnt && ht[h].key != k) h = (h + 1) & (hsz - 1);
            if (ht[h].cnt) t = ht[h].tok;
        }
        tokid[i] = (uint16_t)t;
        if (t == bestNtok - 1) extLen += 1 + (size_t)zf6_vlen(seqs[i].ll) + (size_t)zf6_vlen(seqs[i].ml);
    }
    uint8_t *hbuf[4] = {NULL, NULL, NULL, NULL};
    size_t hlen[4] = {0, 0, 0, 0};
    if (bestMode == 1) {
        for (int k = 0; k < 4; k++) {
            size_t nk = ns > (size_t)k ? (ns + 3 - (size_t)k) / 4 : 0;
            size_t cap2 = nk * 11 / 8 + 16;
            hbuf[k] = (uint8_t *)malloc(cap2 ? cap2 : 1);
            if (!hbuf[k]) { for (int j = 0; j < k; j++) free(hbuf[j]); free(freq); free(lens); free(codes); free(bestLens); free(bestCodes); free(ents); free(ht); free(repk); free(keys); free(tokid); g_zf_error = "oom"; return 0; }
            ZF8BW bw; bw.buf = hbuf[k]; bw.cap = cap2; bw.len = 0; bw.bits = 0; bw.nbits = 0;
            for (size_t i = (size_t)k; i < ns; i += 4) zf6_bw_put(&bw, bestCodes[tokid[i]], bestLens[tokid[i]]);
            zf6_bw_flush(&bw);
            hlen[k] = bw.len;
        }
    }
    size_t recLen = nonrep * 2 + totlit;
    size_t hdrLen = 4 + (size_t)zf6_vlen((uint32_t)n) + (size_t)zf6_vlen((uint32_t)ns) +
                    (size_t)zf6_vlen((uint32_t)recLen) + (size_t)zf6_vlen((uint32_t)extLen) +
                    (size_t)zf6_vlen((uint32_t)tailLen) + (size_t)zf6_vlen((uint32_t)bestNtok) + 1 + bestNtok * 4;
    if (bestMode == 1) { hdrLen += (bestNtok + 1) / 2; for (int k = 0; k < 3; k++) hdrLen += (size_t)zf6_vlen((uint32_t)hlen[k]); }
    size_t tokBytes = (bestMode == 1) ? (hlen[0] + hlen[1] + hlen[2] + hlen[3]) : ns;
    size_t total = hdrLen + tokBytes + recLen + extLen + tailLen + 32;
    if (total > cap) { for (int k = 0; k < 4; k++) free(hbuf[k]); free(freq); free(lens); free(codes); free(bestLens); free(bestCodes); free(ents); free(ht); free(repk); free(keys); free(tokid); g_zf_error = "dst too small"; return 0; }
    uint8_t *p = dst;
    memcpy(p, "ZF7\0", 4); p += 4;
    put_varint(&p, n); put_varint(&p, ns); put_varint(&p, recLen); put_varint(&p, extLen); put_varint(&p, tailLen); put_varint(&p, bestNtok);
    { uint8_t mb = (uint8_t)bestMode; if (bestMode == 1 && nonrep * 100 >= ns * 95) mb |= 0x80; *p++ = mb; }
    if (bestMode == 1) {
        for (int k = 0; k < 3; k++) put_varint(&p, hlen[k]);
        for (size_t i = 0; i < bestNtok; i += 2) *p++ = (uint8_t)(bestLens[i] | ((i + 1 < bestNtok ? bestLens[i + 1] : 0) << 4));
    }
    for (size_t i = 0; i < bestNtok; i++) {
        uint32_t e;
        if (i < nnorm) { uint32_t k = ents[i].key; uint32_t ll = k >> 18, ml = (k >> 2) & 0xffff, rk = k & 3; e = ll | (ml << 8) | (rk << 18); }
        else if (i == bestNtok - 1) e = 0xFFFFFu;
        else e = 4u << 8;
        st32(p, e); p += 4;
    }
    if (bestMode == 1) { for (int k = 0; k < 4; k++) { memcpy(p, hbuf[k], hlen[k]); p += hlen[k]; } }
    else { for (size_t i = 0; i < ns; i++) *p++ = (uint8_t)tokid[i]; }
    uint8_t *recp = p, *extp = recp + recLen;
    pos = 0;
    for (size_t i = 0; i < ns; i++) {
        uint32_t ll = seqs[i].ll, ml = seqs[i].ml, off = seqs[i].off;
        if (repk[i] == 3) { uint32_t o = off; recp[0] = (uint8_t)(o & 0xff); recp[1] = (uint8_t)(o >> 8); recp += 2; }
        if (ll) { memcpy(recp, src + pos, ll); recp += ll; }
        pos += ll + ml;
        if (tokid[i] == bestNtok - 1) { *extp++ = repk[i]; put_varint(&extp, ll); put_varint(&extp, ml); }
    }
    if (tailLen) memcpy(extp, src + pos, tailLen);
    memset(dst + total - 32, 0, 32);
    for (int k = 0; k < 4; k++) free(hbuf[k]);
    free(freq); free(lens); free(codes); free(bestLens); free(bestCodes); free(ents); free(ht); free(repk); free(keys); free(tokid);
    return total;
}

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

    uint32_t reps[4] = {1, 2, 4, 8};
    size_t ns = 0, ip = 0, anchor = 0;
    uint32_t misses = 0;
    (void)misses;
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
#define ZF_REPTEST_MAIN(RI) do { uint32_t d = reps[RI]; if (d <= ip && ld32(src + ip - d) == p4 && !(best >= ZF_MINMATCH && best < max && src[ip + best] != src[ip - d + best])) { int l = mlen_cap(src + ip, src + ip - d, max, ZF_MLENCAP); if (ZF_BETTER(l, best, bestRep)) { best = l; bestOff = d; bestRep = RI; } } } while (0)
#else
#define ZF_REPTEST_MAIN(RI) do { uint32_t d = reps[RI]; if (d <= ip && ld32(src + ip - d) == p4) { int l = mlen_cap(src + ip, src + ip - d, max, ZF_MLENCAP); if (ZF_BETTER(l, best, bestRep)) { best = l; bestOff = d; bestRep = RI; } } } while (0)
#endif
#if ZF_PEEL8
#if ZF_BEAT2
#define ZF_REPTEST_MAIN2(RI) do { uint32_t d = reps[RI]; if (ld32(src + ip - d) == p4 && !(best >= ZF_MINMATCH && best < max && src[ip + best] != src[ip - d + best])) { int l = mlen_cap(src + ip, src + ip - d, max, ZF_MLENCAP); if (ZF_BETTER(l, best, bestRep)) { best = l; bestOff = d; bestRep = RI; } } } while (0)
#else
#define ZF_REPTEST_MAIN2(RI) do { uint32_t d = reps[RI]; if (ld32(src + ip - d) == p4) { int l = mlen_cap(src + ip, src + ip - d, max, ZF_MLENCAP); if (ZF_BETTER(l, best, bestRep)) { best = l; bestOff = d; bestRep = RI; } } } while (0)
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
            if (ZF_BETTER(l, best, bestRep)) { best = l; bestOff = d; bestRep = r; }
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
                    if ((size_t)(ip - cand) > (size_t)ZF_ROWWIN) {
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
                        if (ZF_BETTER(l, best, bestRep)) { best = l; bestOff = (uint32_t)(ip - cand); bestRep = -1; }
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
                    if (ZF_BETTER(l, best, bestRep)) { best = l; bestOff = (uint32_t)(ip - q); bestRep = -1; }
                }
            }
#else
            if (cand4) {
                size_t q = (size_t)cand4 - 1;
#if ZF_FIRST8
                uint64_t b0 = ld64(src + q);
                if ((uint32_t)b0 == p4 && (uint32_t)(ip - q) <= ZF_MAXOFF
#else
                if (ld32(src + q) == p4 && (uint32_t)(ip - q) <= ZF_MAXOFF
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
                    if (ZF_BETTER(l, best, bestRep)) { best = l; bestOff = (uint32_t)(ip - q); bestRep = -1; }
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
                    if (ZF_BETTER(l, best, bestRep)) { best = l; bestOff = (uint32_t)(ip - q); bestRep = -1; }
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
                if ((uint32_t)b0 == p4 && (uint32_t)(ip - q) <= ZF_MAXOFF
#else
                if (ld32(src + q) == p4 && (uint32_t)(ip - q) <= ZF_MAXOFF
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
                    if (ZF_BETTER(l, best, bestRep)) { best = l; bestOff = (uint32_t)(ip - q); bestRep = -1; }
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
                    if (ZF_BETTER(l, best, bestRep)) { best = l; bestOff = (uint32_t)(ip - cand); bestRep = -1; }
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
        if (best >= ZF_MINMATCH && ZF_ROWWIN && (size_t)bestOff > (size_t)ZF_ROWWIN &&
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
                        if ((uint32_t)b0 == p41 && (uint32_t)(p1 - q) <= ZF_MAXOFF) {
                            int l = mlen_capb(src + p1, src + q, max2, (best + 2 < ZF_LAZYCAPABS ? best + 2 : ZF_LAZYCAPABS), b0);
#else
                        if (ld32(src + q) == p41 && (uint32_t)(p1 - q) <= ZF_MAXOFF) {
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
                        if ((uint32_t)b0 == p41 && (uint32_t)(p1 - q) <= ZF_MAXOFF) {
                            int l = mlen_capb(src + p1, src + q, max2, (best + 2 < ZF_LAZYCAPABS ? best + 2 : ZF_LAZYCAPABS), b0);
#else
                        if (ld32(src + q) == p41 && (uint32_t)(p1 - q) <= ZF_MAXOFF) {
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
                            if ((uint32_t)b0 == p41 && (uint32_t)(p1 - q) <= ZF_MAXOFF) {
                                int l = mlen_capb(src + p1, src + q, max2, (best + 2 < ZF_LAZYCAPABS ? best + 2 : ZF_LAZYCAPABS), b0);
#else
                            if (ld32(src + q) == p41 && (uint32_t)(p1 - q) <= ZF_MAXOFF) {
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
    if (fmt == 6) {
        size_t r = zf6_emit(seqs, ns, src, n, dst, cap);
        free(seqs); free(tab4); free(tab8); free(zprev);
        return r;
    }
    free(seqs); free(tab4); free(tab8); free(zprev);
    g_zf_error = "unsupported fmt";
    return 0;
}


size_t ZF_compress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    return zf_compress_impl(src, n, dst, cap, 6);
}
size_t ZF_compress_fmt(const uint8_t *src, size_t n, uint8_t *dst, size_t cap, int fmt) {
    return zf_compress_impl(src, n, dst, cap, fmt);
}

/* ---- ZF6 decoder: interleaved records + token Huffman ---- */
static inline uint64_t ld64be(const uint8_t *p) { uint64_t v; memcpy(&v, p, 8); return __builtin_bswap64(v); }
static inline void zf6_copy16(uint8_t *d, const uint8_t *s) {
    uint64_t a, b; memcpy(&a, s, 8); memcpy(&b, s + 8, 8); memcpy(d, &a, 8); memcpy(d + 8, &b, 8);
}
static inline __attribute__((always_inline)) void zf6_wildcopy16(uint8_t *d, const uint8_t *s, size_t n) {
    zf6_copy16(d, s);
    if (n <= 16) return;
    uint8_t *end = d + n;
    d += 16; s += 16;
    do { zf6_copy16(d, s); zf6_copy16(d + 16, s + 16); d += 32; s += 32; } while (d < end);
}
static inline void zf6_copy_exact(uint8_t *d, const uint8_t *s, size_t n) {
    if (n >= 16) {
        size_t k = 0;
        while (k + 16 < n) { zf6_copy16(d + k, s + k); k += 16; }
        zf6_copy16(d + n - 16, s + n - 16);
    } else if (n >= 8) {
        uint64_t v; memcpy(&v, s, 8); memcpy(d, &v, 8);
        memcpy(&v, s + n - 8, 8); memcpy(d + n - 8, &v, 8);
    } else if (n >= 4) {
        uint32_t v; memcpy(&v, s, 4); memcpy(d, &v, 4);
        memcpy(&v, s + n - 4, 4); memcpy(d + n - 4, &v, 4);
    } else if (n >= 2) {
        uint16_t v; memcpy(&v, s, 2); memcpy(d, &v, 2);
        memcpy(&v, s + n - 2, 2); memcpy(d + n - 2, &v, 2);
    } else if (n) d[0] = s[0];
}
static inline void zf6_overlap_copy(uint8_t *out, const uint8_t *mp, uint32_t ml, uint32_t off) {
    if (off >= 8) {
        uint32_t k = 0;
        while (k + 8 <= ml) { uint64_t v; memcpy(&v, mp + k, 8); memcpy(out + k, &v, 8); k += 8; }
        while (k < ml) { out[k] = mp[k]; k++; }
    } else if (off == 1) {
        memset(out, mp[0], ml);
    } else {
        for (uint32_t k = 0; k < ml; k++) out[k] = mp[k];
    }
}
typedef struct {
    const uint8_t *recp, *rec_end, *rec_safe;
    const uint32_t *tokp, *tok_end;
    const uint8_t *extp, *ext_end;
    uint8_t *op, *op_end, *op_safe, *dst;
    uint32_t r0, r1, r2;
    uint32_t rawLen;
} ZF8St;
#ifndef ZF7_CHUNK
#define ZF7_CHUNK 2048
#endif
static __attribute__((noinline)) int zf6_slow(ZF8St *st) {
    const uint32_t *tokp = st->tokp;
    uint32_t e = *tokp;
    uint32_t ll, ml, rk;
    const uint8_t *extp = st->extp, *ext_end = st->ext_end;
    if (__builtin_expect(e & 0x80000000u, 0)) {
        if (e == 0x80000000u) { g_zf_error = "bad token"; return -1; }
        uint32_t tv = (e >> 8) & 0xFFFFFu;
        if (tv == 0xFFFFFu) {
            if (extp >= ext_end) { g_zf_error = "bad escape"; return -1; }
            rk = *extp++;
            uint64_t v; size_t used;
            if (get_varint(extp, (size_t)(ext_end - extp), &v, &used)) { g_zf_error = "bad escape"; return -1; }
            ll = (uint32_t)v; extp += used;
            if (get_varint(extp, (size_t)(ext_end - extp), &v, &used)) { g_zf_error = "bad escape"; return -1; }
            ml = (uint32_t)v; extp += used;
            if (rk > 3 || ll > st->rawLen || ml > st->rawLen) { g_zf_error = "bad escape"; return -1; }
        } else {
            ll = tv & 255; ml = (tv >> 8) & 1023; rk = (tv >> 18) & 3;
        }
    } else {
        ll = (e >> 8) & 255; ml = (e >> 16) & 1023; rk = (e >> 26) & 3;
    }
    const uint8_t *recp = st->recp, *rec_end = st->rec_end;
    uint32_t off;
    if (rk == 3) {
        if (recp + 2 > rec_end) { g_zf_error = "bad offsets"; return -1; }
        off = ((uint32_t)recp[0] | ((uint32_t)recp[1] << 8));
        recp += 2;
        st->r2 = st->r1; st->r1 = st->r0; st->r0 = off;
    } else if (rk == 0) off = st->r0;
    else if (rk == 1) { off = st->r1; st->r1 = st->r0; st->r0 = off; }
    else { off = st->r2; st->r2 = st->r1; st->r1 = st->r0; st->r0 = off; }
    uint8_t *op = st->op, *op_end = st->op_end;
    size_t pos = (size_t)(op - st->dst);
    if (ll > (size_t)(rec_end - recp)) { g_zf_error = "bad literals"; return -1; }
    if (ll > (size_t)(op_end - op) || ml > (size_t)(op_end - op) - ll) { g_zf_error = "bad match"; return -1; }
    if (off == 0 || off > pos + ll) { g_zf_error = "bad offset"; return -1; }
    if (ll) zf6_copy_exact(op, recp, ll);
    op += ll; recp += ll;
    {
        uint8_t *dp = op; const uint8_t *sp = op - off;
        if (off >= 16) zf6_copy_exact(dp, sp, ml);
        else if (off >= 8) {
            if (ml >= 8) {
                size_t k = 0;
                while (k + 8 < ml) { uint64_t v; memcpy(&v, sp + k, 8); memcpy(dp + k, &v, 8); k += 8; }
                uint64_t v; memcpy(&v, sp + ml - 8, 8); memcpy(dp + ml - 8, &v, 8);
            } else if (ml >= 4) {
                uint32_t v; memcpy(&v, sp, 4); memcpy(dp, &v, 4);
                memcpy(&v, sp + ml - 4, 4); memcpy(dp + ml - 4, &v, 4);
            } else if (ml >= 2) {
                uint16_t v; memcpy(&v, sp, 2); memcpy(dp, &v, 2);
                memcpy(&v, sp + ml - 2, 2); memcpy(dp + ml - 2, &v, 2);
            } else dp[0] = sp[0];
        } else if (off == 1) memset(dp, sp[0], ml);
        else for (size_t k = 0; k < ml; k++) dp[k] = sp[k];
    }
    op += ml;
    st->op = op; st->recp = recp; st->extp = extp; st->tokp = tokp + 1;
    return 0;
}
#define ZF6_FAST_SEQ(IDX) do { \
    uint32_t e = tokp[IDX]; \
    size_t ll, ml, off; uint32_t rk; \
    if (__builtin_expect(e & 0x80000000u, 0)) { \
        if (e == 0x80000000u) { tokp += IDX; goto out; } \
        uint32_t tv = (e >> 8) & 0xFFFFFu; \
        if (__builtin_expect(tv == 0xFFFFFu, 0)) { \
            if (__builtin_expect(extp + 3 > ext_end, 0)) { tokp += IDX; goto out; } \
            rk = extp[0]; ll = extp[1]; ml = extp[2]; \
            if (__builtin_expect((ll | ml) & 0x80u, 0)) { tokp += IDX; goto out; } \
            if (__builtin_expect(rk > 3, 0)) { tokp += IDX; goto out; } \
            extp += 3; \
        } else { \
            ll = tv & 255; ml = (tv >> 8) & 1023; rk = (tv >> 18) & 3; \
        } \
        if (rk == 3) { \
            off = ((uint32_t)recp[0] | ((uint32_t)recp[1] << 8)); \
            recp += 2; \
            r2 = r1; r1 = r0; r0 = off; \
        } else if (rk == 0) off = r0; \
        else if (rk == 1) { off = r1; r1 = r0; r0 = off; } \
        else { off = r2; r2 = r1; r1 = r0; r0 = off; } \
    } else { \
        ll = (e >> 8) & 255; ml = (e >> 16) & 1023; \
        off = ((uint32_t)recp[0] | ((uint32_t)recp[1] << 8)); \
        recp += 2; \
        r2 = r1; r1 = r0; r0 = off; \
    } \
    zf6_copy16(op, recp); \
    if (__builtin_expect(ll > 16, 0)) zf6_wildcopy16(op + 16, recp + 16, ll - 16); \
    recp += ll; op += ll; \
    if (__builtin_expect(off >= 16, 1)) { \
        zf6_copy16(op, op - off); \
        if (__builtin_expect(ml > 16, 0)) zf6_wildcopy16(op + 16, op - off + 16, ml - 16); \
    } else { \
        zf6_overlap_copy(op, op - off, ml, off); \
    } \
    op += ml; \
} while (0)
static __attribute__((noinline)) void zf6_fast_rk3(ZF8St *st) {
    const uint8_t *recp = st->recp, *rec_safe = st->rec_safe;
    const uint32_t *tokp = st->tokp;
    uint8_t *op = st->op, *op_safe = st->op_safe;
    uint32_t r0 = st->r0, r1 = st->r1, r2 = st->r2;
    const uint8_t *extp = st->extp, *ext_end = st->ext_end;
    (void)ext_end;
    while (recp < rec_safe && op <= op_safe) {
        ZF6_FAST_SEQ(0);
        ZF6_FAST_SEQ(1);
        ZF6_FAST_SEQ(2);
        ZF6_FAST_SEQ(3);
        tokp += 4;
    }
out:
    st->recp = recp; st->tokp = tokp; st->op = op; st->r0 = r0; st->r1 = r1; st->r2 = r2;
    st->extp = extp;
}
#define ZF6_FAST_SEQ_GEN(IDX) do { \
    uint32_t e = tokp[IDX]; \
    size_t ll, ml; uint32_t rk; \
    if (__builtin_expect(e & 0x80000000u, 0)) { \
        if (e == 0x80000000u) { tokp += IDX; goto out; } \
        uint32_t tv = (e >> 8) & 0xFFFFFu; \
        if (__builtin_expect(tv == 0xFFFFFu, 0)) { \
            if (__builtin_expect(extp + 3 > ext_end, 0)) { tokp += IDX; goto out; } \
            rk = extp[0]; ll = extp[1]; ml = extp[2]; \
            if (__builtin_expect((ll | ml) & 0x80u, 0)) { tokp += IDX; goto out; } \
            if (__builtin_expect(rk > 3, 0)) { tokp += IDX; goto out; } \
            extp += 3; \
        } else { \
            ll = tv & 255; ml = (tv >> 8) & 1023; rk = (tv >> 18) & 3; \
        } \
    } else { \
        ll = (e >> 8) & 255; ml = (e >> 16) & 1023; rk = (e >> 26) & 3; \
    } \
    size_t off; \
    if (__builtin_expect(rk == 3, 1)) { \
        off = ((uint32_t)recp[0] | ((uint32_t)recp[1] << 8)); \
        recp += 2; \
        r2 = r1; r1 = r0; r0 = off; \
    } else if (rk == 0) off = r0; \
    else if (rk == 1) { off = r1; r1 = r0; r0 = off; } \
    else { off = r2; r2 = r1; r1 = r0; r0 = off; } \
    zf6_copy16(op, recp); \
    if (__builtin_expect(ll > 16, 0)) zf6_wildcopy16(op + 16, recp + 16, ll - 16); \
    recp += ll; op += ll; \
    if (__builtin_expect(off >= 16, 1)) { \
        zf6_copy16(op, op - off); \
        if (__builtin_expect(ml > 16, 0)) zf6_wildcopy16(op + 16, op - off + 16, ml - 16); \
    } else { \
        zf6_overlap_copy(op, op - off, ml, off); \
    } \
    op += ml; \
} while (0)
static __attribute__((noinline)) void zf6_fast_gen(ZF8St *st) {
    const uint8_t *recp = st->recp, *rec_safe = st->rec_safe;
    const uint32_t *tokp = st->tokp;
    uint8_t *op = st->op, *op_safe = st->op_safe;
    uint32_t r0 = st->r0, r1 = st->r1, r2 = st->r2;
    const uint8_t *extp = st->extp, *ext_end = st->ext_end;
    (void)ext_end;
    while (recp < rec_safe && op <= op_safe) {
        ZF6_FAST_SEQ_GEN(0);
        ZF6_FAST_SEQ_GEN(1);
        ZF6_FAST_SEQ_GEN(2);
        ZF6_FAST_SEQ_GEN(3);
        tokp += 4;
    }
out:
    st->recp = recp; st->tokp = tokp; st->op = op; st->r0 = r0; st->r1 = r1; st->r2 = r2;
    st->extp = extp;
}
/* ---- ZF7 chunked interleaved token decode ---- */
typedef struct { const uint8_t *p; uint64_t b; uint32_t c; size_t rem; const uint8_t *lim; } ZF7HS;
/* Fast unchecked chunk decoder: the caller guarantees hs[k].p + need <=
 * hs[k].lim for every stream, so no refill can read past the stream's
 * lookahead limit. */
static __attribute__((noinline)) void zf7_huff_chunk4(ZF7HS *hs, const uint32_t *tab, uint32_t *out, size_t m) {
    const uint8_t *p0 = hs[0].p, *p1 = hs[1].p, *p2 = hs[2].p, *p3 = hs[3].p;
    uint64_t b0 = hs[0].b, b1 = hs[1].b, b2 = hs[2].b, b3 = hs[3].b;
    uint32_t c0 = hs[0].c, c1 = hs[1].c, c2 = hs[2].c, c3 = hs[3].c;
    uint32_t *o0 = out, *o1 = out + 1, *o2 = out + 2, *o3 = out + 3;
    size_t m4 = m / 4;
    for (size_t i = 0; i < m4; i++) {
        uint32_t e, l;
        e = tab[b0 >> 53]; o0[0] = e; b0 <<= (e & 63); c0 += e;
        e = tab[b1 >> 53]; o1[0] = e; b1 <<= (e & 63); c1 += e;
        e = tab[b2 >> 53]; o2[0] = e; b2 <<= (e & 63); c2 += e;
        e = tab[b3 >> 53]; o3[0] = e; b3 <<= (e & 63); c3 += e;
        e = tab[b0 >> 53]; o0[4] = e; b0 <<= (e & 63); c0 += e;
        e = tab[b1 >> 53]; o1[4] = e; b1 <<= (e & 63); c1 += e;
        e = tab[b2 >> 53]; o2[4] = e; b2 <<= (e & 63); c2 += e;
        e = tab[b3 >> 53]; o3[4] = e; b3 <<= (e & 63); c3 += e;
        e = tab[b0 >> 53]; o0[8] = e; b0 <<= (e & 63); c0 += e;
        e = tab[b1 >> 53]; o1[8] = e; b1 <<= (e & 63); c1 += e;
        e = tab[b2 >> 53]; o2[8] = e; b2 <<= (e & 63); c2 += e;
        e = tab[b3 >> 53]; o3[8] = e; b3 <<= (e & 63); c3 += e;
        e = tab[b0 >> 53]; o0[12] = e; b0 <<= (e & 63); c0 += e;
        e = tab[b1 >> 53]; o1[12] = e; b1 <<= (e & 63); c1 += e;
        e = tab[b2 >> 53]; o2[12] = e; b2 <<= (e & 63); c2 += e;
        e = tab[b3 >> 53]; o3[12] = e; b3 <<= (e & 63); c3 += e;
        o0 += 16; o1 += 16; o2 += 16; o3 += 16;
        { uint32_t adv = (c0 & 255) >> 3; p0 += adv; c0 &= 7; b0 = ld64be(p0 - 8) << c0; }
        { uint32_t adv = (c1 & 255) >> 3; p1 += adv; c1 &= 7; b1 = ld64be(p1 - 8) << c1; }
        { uint32_t adv = (c2 & 255) >> 3; p2 += adv; c2 &= 7; b2 = ld64be(p2 - 8) << c2; }
        { uint32_t adv = (c3 & 255) >> 3; p3 += adv; c3 &= 7; b3 = ld64be(p3 - 8) << c3; }
    }
    size_t rem = m - 4 * m4;
    for (size_t k = 0; k < rem; k++) {
        uint32_t e, l;
        e = tab[b0 >> 53]; o0[4*k] = e; b0 <<= (e & 63); c0 += e;
        if ((c0 & 255) >= 32) { uint32_t adv = (c0 & 255) >> 3; p0 += adv; c0 &= 7; b0 = ld64be(p0 - 8) << c0; }
        e = tab[b1 >> 53]; o1[4*k] = e; b1 <<= (e & 63); c1 += e;
        if ((c1 & 255) >= 32) { uint32_t adv = (c1 & 255) >> 3; p1 += adv; c1 &= 7; b1 = ld64be(p1 - 8) << c1; }
        e = tab[b2 >> 53]; o2[4*k] = e; b2 <<= (e & 63); c2 += e;
        if ((c2 & 255) >= 32) { uint32_t adv = (c2 & 255) >> 3; p2 += adv; c2 &= 7; b2 = ld64be(p2 - 8) << c2; }
        e = tab[b3 >> 53]; o3[4*k] = e; b3 <<= (e & 63); c3 += e;
        if ((c3 & 255) >= 32) { uint32_t adv = (c3 & 255) >> 3; p3 += adv; c3 &= 7; b3 = ld64be(p3 - 8) << c3; }
    }
    hs[0].p = p0; hs[0].b = b0; hs[0].c = c0;
    hs[1].p = p1; hs[1].b = b1; hs[1].c = c1;
    hs[2].p = p2; hs[2].b = b2; hs[2].c = c2;
    hs[3].p = p3; hs[3].b = b3; hs[3].c = c3;
}
/* Checked tail decoder: one token per stream per iteration (4-way ILP),
 * every refill bounded by the stream's lookahead limit (ss[k] + hlen[k] +
 * 8); a refill past it means the stream is malformed and the decode
 * fails cleanly.  Used only for the last chunks of each stream. */
static __attribute__((noinline)) int zf7_huff_tail4(ZF7HS *hs, const uint32_t *tab, uint32_t *out, size_t m) {
    const uint8_t *p0 = hs[0].p, *p1 = hs[1].p, *p2 = hs[2].p, *p3 = hs[3].p;
    const uint8_t *l0 = hs[0].lim, *l1 = hs[1].lim, *l2 = hs[2].lim, *l3 = hs[3].lim;
    uint64_t b0 = hs[0].b, b1 = hs[1].b, b2 = hs[2].b, b3 = hs[3].b;
    uint32_t c0 = hs[0].c, c1 = hs[1].c, c2 = hs[2].c, c3 = hs[3].c;
    uint32_t *o0 = out, *o1 = out + 1, *o2 = out + 2, *o3 = out + 3;
    for (size_t i = 0; i < m; i++) {
        uint32_t e;
        e = tab[b0 >> 53]; o0[0] = e; b0 <<= (e & 63); c0 += e;
        e = tab[b1 >> 53]; o1[0] = e; b1 <<= (e & 63); c1 += e;
        e = tab[b2 >> 53]; o2[0] = e; b2 <<= (e & 63); c2 += e;
        e = tab[b3 >> 53]; o3[0] = e; b3 <<= (e & 63); c3 += e;
        o0 += 4; o1 += 4; o2 += 4; o3 += 4;
        if ((c0 & 255) >= 32) { uint32_t adv = (c0 & 255) >> 3; p0 += adv; c0 &= 7; if (p0 > l0) return 0; b0 = ld64be(p0 - 8) << c0; }
        if ((c1 & 255) >= 32) { uint32_t adv = (c1 & 255) >> 3; p1 += adv; c1 &= 7; if (p1 > l1) return 0; b1 = ld64be(p1 - 8) << c1; }
        if ((c2 & 255) >= 32) { uint32_t adv = (c2 & 255) >> 3; p2 += adv; c2 &= 7; if (p2 > l2) return 0; b2 = ld64be(p2 - 8) << c2; }
        if ((c3 & 255) >= 32) { uint32_t adv = (c3 & 255) >> 3; p3 += adv; c3 &= 7; if (p3 > l3) return 0; b3 = ld64be(p3 - 8) << c3; }
    }
    hs[0].p = p0; hs[0].b = b0; hs[0].c = c0;
    hs[1].p = p1; hs[1].b = b1; hs[1].c = c1;
    hs[2].p = p2; hs[2].b = b2; hs[2].c = c2;
    hs[3].p = p3; hs[3].b = b3; hs[3].c = c3;
    return 1;
}
static __attribute__((noinline)) int zf7_huff_chunk1(ZF7HS *h, const uint32_t *tab, uint32_t *out, size_t stride, size_t m) {
    const uint8_t *p = h->p, *lim = h->lim; uint64_t b = h->b; uint32_t c = h->c;
    for (size_t k = 0; k < m; k++) {
        uint32_t e = tab[b >> 53]; out[k * stride] = e; b <<= (e & 63); c += e;
        if ((c & 255) >= 32) { uint32_t adv = (c & 255) >> 3; p += adv; c &= 7; if (p > lim) return 0; b = ld64be(p - 8) << c; }
    }
    h->p = p; h->b = b; h->c = c;
    return 1;
}
size_t ZF_decompress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    g_zf_error = "ok";
    if (!src || !dst) { g_zf_error = "null"; return 0; }
    if (n < 40 || ld32(src) != 0x0037465au) { g_zf_error = "bad magic"; return 0; }
    const uint8_t *p = src + 4;
    size_t havail = n - 4, used;
    uint64_t rawLen64, seqCount64, recLen64, extLen64, tailLen64, ntok64;
    if (get_varint(p, havail, &rawLen64, &used)) { g_zf_error = "bad header"; return 0; }
    p += used; havail -= used;
    if (get_varint(p, havail, &seqCount64, &used)) { g_zf_error = "bad header"; return 0; }
    p += used; havail -= used;
    if (get_varint(p, havail, &recLen64, &used)) { g_zf_error = "bad header"; return 0; }
    p += used; havail -= used;
    if (get_varint(p, havail, &extLen64, &used)) { g_zf_error = "bad header"; return 0; }
    p += used; havail -= used;
    if (get_varint(p, havail, &tailLen64, &used)) { g_zf_error = "bad header"; return 0; }
    p += used; havail -= used;
    if (get_varint(p, havail, &ntok64, &used)) { g_zf_error = "bad header"; return 0; }
    p += used; havail -= used;
    if (havail < 1) { g_zf_error = "bad header"; return 0; }
    uint32_t tokModeRaw = *p++; havail--;
    uint32_t tokMode = tokModeRaw & 0x7fu;
    int rk3fast = (tokModeRaw & 0x80u) != 0;
    if (rawLen64 > cap || rawLen64 > 0x7fffffffu || seqCount64 > 0x7fffffffu ||
        recLen64 > 0x7fffffffu || extLen64 > 0x7fffffffu || tailLen64 > 0x7fffffffu ||
        ntok64 < 2 || ntok64 > 2048 || tokMode > 1) { g_zf_error = "bad header"; return 0; }
    if (tokMode == 0 && ntok64 > 256) { g_zf_error = "bad header"; return 0; }
    uint32_t rawLen = (uint32_t)rawLen64, seqCount = (uint32_t)seqCount64, ntok = (uint32_t)ntok64;
    size_t recLen = (size_t)recLen64, extLen = (size_t)extLen64, tailLen = (size_t)tailLen64;
    uint64_t hlen[4] = {0, 0, 0, 0};
    uint8_t lens[2048];
    if (tokMode == 1) {
        for (int k = 0; k < 3; k++) {
            if (get_varint(p, havail, &hlen[k], &used)) { g_zf_error = "bad header"; return 0; }
            p += used; havail -= used;
            if (hlen[k] > 0x7fffffffu) { g_zf_error = "bad header"; return 0; }
        }
        size_t clen = (ntok + 1) / 2;
        if (havail < clen) { g_zf_error = "bad header"; return 0; }
        for (uint32_t i = 0; i < ntok; i++) lens[i] = (i & 1) ? (p[i / 2] >> 4) : (p[i / 2] & 15);
        p += clen; havail -= clen;
        for (uint32_t i = 0; i < ntok; i++) if (lens[i] > 11) { g_zf_error = "bad huffman"; return 0; }
    }
    if (havail < (size_t)ntok * 4) { g_zf_error = "bad table"; return 0; }
    uint32_t ttab[2049];
    for (uint32_t i = 0; i < ntok; i++) { ttab[i] = ld32(p); p += 4; }
    for (uint32_t i = 0; i + 1 < ntok; i++) {
        uint32_t tv = ttab[i];
        if (tv > 0xFFFFEu || (tv & 255) > 254 || ((tv >> 8) & 1023) < 4 || ((tv >> 18) & 3) > 3) { g_zf_error = "bad table"; return 0; }
    }
    if (ttab[ntok - 1] != 0xFFFFFu) { g_zf_error = "bad table"; return 0; }
    size_t hdrLen = (size_t)(p - src);
    size_t fixed = hdrLen + recLen + extLen + tailLen + 32;
    if (fixed > n) { g_zf_error = "truncated"; return 0; }
    size_t tokBytes;
    if (tokMode == 1) {
        uint64_t sum = hlen[0] + hlen[1] + hlen[2];
        if (sum > (uint64_t)(n - fixed)) { g_zf_error = "truncated"; return 0; }
        hlen[3] = (uint64_t)(n - fixed) - sum;
        if (hlen[3] > 0x7fffffffu) { g_zf_error = "bad header"; return 0; }
        tokBytes = (size_t)(sum + hlen[3]);
    } else {
        if ((uint64_t)seqCount > (uint64_t)(n - fixed)) { g_zf_error = "truncated"; return 0; }
        tokBytes = (size_t)seqCount;
    }
    const uint8_t *tokstream = p;
    const uint8_t *rec_start = tokstream + tokBytes, *rec_end = rec_start + recLen;
    const uint8_t *ext_start = rec_end, *ext_end = ext_start + extLen;
    const uint8_t *tail_start = ext_end;
    uint32_t tab[2048];
    ZF7HS hs[4];
    const uint8_t *ss[4] = {NULL, NULL, NULL, NULL};
    if (tokMode == 1) {
        memset(tab, 0, sizeof(tab));
        int nsym1 = 0, single = -1, minLen = 12;
        uint64_t kraft = 0;
        for (uint32_t s = 0; s < ntok; s++) if (lens[s]) {
            nsym1++; single = (int)s;
            if (lens[s] < minLen) minLen = lens[s];
            kraft += 1ull << (11 - lens[s]);
        }
        if (nsym1 == 0 || kraft > 2048) { g_zf_error = "bad huffman"; return 0; }
        if (nsym1 == 1) {
            minLen = 1;
            uint32_t tv = ttab[single];
            uint32_t e = (tv << 8) | 1u;
            if (tv == 0xFFFFFu || (rk3fast && ((tv >> 18) & 3) != 3)) e |= 0x80000000u;
            for (uint32_t i = 0; i < 2048; i++) tab[i] = e;
        } else {
            uint32_t code = 0; int prev = 0;
            for (int l = 1; l <= 11; l++) {
                code <<= (l - prev);
                for (uint32_t s = 0; s < ntok; s++) if (lens[s] == l) {
                    uint32_t c = code++ << (11 - l);
                    uint32_t cnt = 1u << (11 - l);
                    uint32_t tv = ttab[s];
                    uint32_t e = (tv << 8) | (uint32_t)l;
                    if (tv == 0xFFFFFu || (rk3fast && ((tv >> 18) & 3) != 3)) e |= 0x80000000u;
                    for (uint32_t k = 0; k < cnt; k++) tab[c + k] = e;
                }
                prev = l;
            }
            for (uint32_t i = 0; i < 2048; i++) if (!tab[i]) { g_zf_error = "bad huffman"; return 0; }
        }
        const uint8_t *s0 = tokstream, *s1 = s0 + hlen[0], *s2 = s1 + hlen[1], *s3 = s2 + hlen[2];
        ss[0] = s0; ss[1] = s1; ss[2] = s2; ss[3] = s3;
        for (int k = 0; k < 4; k++) {
            uint64_t remk = seqCount > (uint64_t)k ? ((uint64_t)seqCount + 3 - (uint64_t)k) / 4 : 0;
            uint64_t need = (remk * (uint64_t)minLen + 7) / 8;
            if (hlen[k] < need) { g_zf_error = "bad huffman stream"; return 0; }
            hs[k].p = ss[k] + 8;
            hs[k].b = ld64be(ss[k]);
            hs[k].c = 0;
            hs[k].rem = (size_t)remk;
            hs[k].lim = ss[k] + hlen[k] + 8;
        }
    }
    ZF8St st;
    st.recp = rec_start; st.rec_end = rec_end;
    st.rec_safe = recLen > 1024 ? rec_end - 1024 : rec_start;
    st.extp = ext_start; st.ext_end = ext_end;
    st.op = dst; st.op_end = dst + rawLen;
    st.op_safe = rawLen > 5248 ? st.op_end - 5248 : dst;
    st.dst = dst;
    st.r0 = 1; st.r1 = 2; st.r2 = 4;
    st.rawLen = rawLen;
    uint8_t *dst64 = rawLen > 65536 ? dst + 65536 : st.op_end;
    uint32_t cbuf[4 * ZF7_CHUNK + 1];
    size_t done = 0;
    while (done < seqCount) {
        size_t chunk_n = seqCount - done;
        if (chunk_n > 4 * (size_t)ZF7_CHUNK) chunk_n = 4 * (size_t)ZF7_CHUNK;
        size_t m = chunk_n / 4, r = chunk_n % 4;
        if (tokMode == 1) {
            if (m) {
                size_t need = (m / 4) * 6 + 16;
                int fast = 1;
                for (int k = 0; k < 4; k++) if ((size_t)(hs[k].lim - hs[k].p) < need) fast = 0;
                if (fast) zf7_huff_chunk4(hs, tab, cbuf, m);
                else if (!zf7_huff_tail4(hs, tab, cbuf, m)) { g_zf_error = "bad huffman stream"; return 0; }
                for (int k = 0; k < 4; k++) hs[k].rem -= m;
            }
            for (size_t k = 0; k < r; k++) {
                if (!zf7_huff_chunk1(&hs[k], tab, cbuf + 4 * m + k, 1, 1)) { g_zf_error = "bad huffman stream"; return 0; }
                hs[k].rem -= 1;
            }
        } else {
            for (size_t i = 0; i < chunk_n; i++) {
                uint8_t t = tokstream[done + i];
                if (t >= ntok) { g_zf_error = "bad token"; return 0; }
                uint32_t tv = ttab[t];
                cbuf[i] = (tv << 8) | ((tv == 0xFFFFFu || (rk3fast && ((tv >> 18) & 3) != 3)) ? 0x80000000u : 0u);
            }
        }
        cbuf[chunk_n] = 0x80000000u;
        st.tokp = cbuf;
        st.tok_end = cbuf + chunk_n;
        while (st.tokp < st.tok_end && st.op < dst64) {
            if (zf6_slow(&st)) return 0;
        }
        for (;;) {
            if (rk3fast) zf6_fast_rk3(&st); else zf6_fast_gen(&st);
            if (st.tokp >= st.tok_end) break;
            if (zf6_slow(&st)) return 0;
        }
        done += chunk_n;
    }
    if (tokMode == 1) {
        for (int k = 0; k < 4; k++) {
            uint64_t bits = (uint64_t)(hs[k].p - ss[k] - 8) * 8 + (hs[k].c & 255);
            if (bits > hlen[k] * 8) { g_zf_error = "bad huffman stream"; return 0; }
        }
    }
    if ((size_t)(st.op_end - st.op) != tailLen) { g_zf_error = "bad tail"; return 0; }
    if (st.recp != rec_end) { g_zf_error = "bad records"; return 0; }
    if (st.extp != ext_end) { g_zf_error = "bad extras"; return 0; }
    if (tailLen) memcpy(st.op, tail_start, tailLen);
    return rawLen;
}
