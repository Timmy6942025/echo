#include "aurora2.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define A2_MAGIC      0x32525541u   /* "AUR2" */
#define A2_MAXLEN     4096u
#define A2_MINMATCH   4u
#define A2_LIT_BITS   11u
#define A2_LIT_SIZE   (1u << A2_LIT_BITS)
#define A2_SEQ_BITS   9u
#define A2_SEQ_SIZE   (1u << A2_SEQ_BITS)
#define A2_LITRUN_SYMS 18u
#define A2_LEN_SYMS   32u
#define A2_DIST_SYMS  96u
#define A2_DIST_SYMS2 50u
#define A2_MAX_NCTX   32u
#define A2_MAX_DCTX   8u
#define A2_MAX_LENCTX 4u
#define A2_MAX_RUNCTX 4u
#define A2_RING       8192u
#define A2_RING_MASK  (A2_RING - 1u)
#define A2_CHUNK      1024u
#define A2_INF        0xFFFFFFFFu
#define A2_NIL        0xFFFFFFFFu

/* Fixed encoder configuration (the shipped Aurora profile). */
typedef struct {
    uint32_t nctx_log2;
    uint32_t ndctx;
    uint32_t depth;
    uint32_t nice;
    uint32_t iters;
    uint32_t block;
    uint32_t maxlen;
    uint32_t ctx_mode;
    uint32_t hashbits;
    uint32_t finder;
    uint32_t dist4;
    uint32_t lenctx;
    uint32_t runctx;
    uint32_t lencands;
    uint32_t token_pen;
    uint32_t ctxtrial;
    uint32_t gdepth, gnice, ghashbits;
    uint32_t dpdepth, dpnice, dphashbits;
    uint32_t fast_cands;
    uint32_t tail;
    uint32_t adaptive;
} A2Opt;
static const A2Opt a2_default_opt = { 4, 4, 48, 128, 3, 8u << 20, A2_MAXLEN, 2, 22, 1, 0, 2, 0, 0, 16, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
static const A2Opt a2_fast_opt = { 4, 4, 48, 128, 2, 8u << 20, A2_MAXLEN, 2, 22, 1, 0, 2, 0, 0, 16, 1, 8, 32, 18, 48, 128, 18, 1, 1, 1 };
static A2Opt a2_opt = { 4, 4, 48, 128, 3, 8u << 20, A2_MAXLEN, 2, 22, 1, 0, 2, 0, 0, 16, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0 };

void aurora2_set_fast(int on) {
    a2_opt = on ? a2_fast_opt : a2_default_opt;
}

/* ------------------------------------------------------------------ */
/* bit io                                                              */
/* ------------------------------------------------------------------ */
typedef struct { uint8_t *p, *end; uint64_t buf; uint32_t nbits; int err; } BW;
static inline void bw_init(BW *w, uint8_t *p, uint8_t *end) {
    w->p = p; w->end = end; w->buf = 0; w->nbits = 0; w->err = 0;
}
static inline void bw_put(BW *w, uint32_t v, uint32_t n) {
    if (n == 0) return;
    if (n < 32) v &= (1u << n) - 1u;
    w->buf |= (uint64_t)v << w->nbits;
    w->nbits += n;
    if (w->nbits >= 32) {
        if (w->p + 4 > w->end) { w->err = 1; return; }
        memcpy(w->p, &w->buf, 4);
        w->p += 4;
        w->buf >>= 32;
        w->nbits -= 32;
    }
}
static inline void bw_flush(BW *w) {
    while (w->nbits > 0) {
        if (w->p >= w->end) { w->err = 1; return; }
        *w->p++ = (uint8_t)(w->buf & 0xFF);
        w->buf >>= 8;
        w->nbits = w->nbits > 8 ? w->nbits - 8 : 0;
    }
}

typedef struct { const uint8_t *p, *start, *end; uint64_t buf; uint32_t nbits; int overrun; } BR;
static inline void br_refill(BR *b) {
    if (b->p > b->end + 8) { b->overrun = 1; b->p = b->end + 8; }
    uint64_t v;
    memcpy(&v, b->p, 8);
    b->buf |= v << b->nbits;
    b->p += (63 - b->nbits) >> 3;
    b->nbits |= 56;
}
static inline void br_refill_fast(BR *b) {
    uint64_t v;
    memcpy(&v, b->p, 8);
    b->buf |= v << b->nbits;
    b->p += (63 - b->nbits) >> 3;
    b->nbits |= 56;
}
static inline void br_init(BR *b, const uint8_t *p, size_t n) {
    b->p = b->start = p; b->end = p + n; b->buf = 0; b->nbits = 0; b->overrun = 0;
    br_refill(b);
}
static inline uint32_t br_get(BR *b, uint32_t n) {
    if (n == 0) return 0;
    uint32_t v = (uint32_t)(b->buf & ((1ull << n) - 1ull));
    b->buf >>= n;
    b->nbits -= n;
    return v;
}
static inline int br_overrun(const BR *b) {
    return (uint64_t)(b->p - b->start) * 8 > (uint64_t)(b->end - b->start) * 8 + b->nbits;
}

/* ------------------------------------------------------------------ */
/* huffman                                                             */
/* ------------------------------------------------------------------ */
static inline int heap_less(const uint64_t *w, int a, int b) {
    return w[a] < w[b] || (w[a] == w[b] && a < b);
}
static inline void heap_push(int *h, int *hn, const uint64_t *w, int v) {
    int i = (*hn)++;
    h[i] = v;
    while (i) {
        int p = (i - 1) >> 1;
        if (!heap_less(w, h[i], h[p])) break;
        int t = h[i]; h[i] = h[p]; h[p] = t; i = p;
    }
}
static inline int heap_pop(int *h, int *hn, const uint64_t *w) {
    int r = h[0];
    h[0] = h[--(*hn)];
    int i = 0;
    for (;;) {
        int l = 2 * i + 1, rr = l + 1, s = i;
        if (l < *hn && heap_less(w, h[l], h[s])) s = l;
        if (rr < *hn && heap_less(w, h[rr], h[s])) s = rr;
        if (s == i) break;
        int t = h[i]; h[i] = h[s]; h[s] = t; i = s;
    }
    return r;
}

static void huff_lengths(const uint32_t *freq, int n, int maxlen, uint8_t *lens) {
    if (n <= 0) return;
    int used = 0, only = -1;
    for (int i = 0; i < n; i++) if (freq[i]) { used++; only = i; }
    memset(lens, 0, (size_t)n);
    if (used == 0) { lens[0] = 1; return; }
    if (used == 1) { lens[only] = 1; return; }

    uint64_t w[2 * 256];
    int parent[2 * 256];
    int heap[2 * 256], hn = 0;
    for (int i = 0; i < n; i++) {
        if (freq[i]) {
            w[i] = freq[i]; parent[i] = -1;
            heap_push(heap, &hn, w, i);
        }
    }
    int next = n;
    while (hn > 1) {
        int a = heap_pop(heap, &hn, w);
        int b = heap_pop(heap, &hn, w);
        w[next] = w[a] + w[b];
        parent[next] = -1;
        parent[a] = parent[b] = next;
        heap_push(heap, &hn, w, next);
        next++;
    }
    int maxd = 0;
    for (int i = 0; i < n; i++) {
        if (!freq[i]) continue;
        int d = 0, p = i;
        while (parent[p] != -1) { d++; p = parent[p]; }
        lens[i] = (uint8_t)d;
        if (d > maxd) maxd = d;
    }
    if (maxd <= maxlen) return;

    for (int i = 0; i < n; i++)
        if (lens[i] > maxlen) lens[i] = (uint8_t)maxlen;
    uint64_t kraft = 0;
    for (int i = 0; i < n; i++)
        if (lens[i]) kraft += (uint64_t)1 << (maxlen - lens[i]);
    const uint64_t target = (uint64_t)1 << maxlen;

    while (kraft > target) {
        int best = -1;
        for (int i = 0; i < n; i++) {
            if (!freq[i] || lens[i] >= maxlen) continue;
            if (best < 0 || freq[i] < freq[best] ||
                (freq[i] == freq[best] && lens[i] > lens[best])) best = i;
        }
        if (best < 0) break;
        kraft -= (uint64_t)1 << (maxlen - lens[best] - 1);
        lens[best]++;
    }
    while (kraft < target) {
        int best = -1;
        for (int i = 0; i < n; i++) {
            if (!freq[i] || lens[i] <= 1) continue;
            uint64_t add = (uint64_t)1 << (maxlen - lens[i] + 1);
            if (add > target - kraft) continue;
            if (best < 0 || freq[i] > freq[best] ||
                (freq[i] == freq[best] && lens[i] < lens[best])) best = i;
        }
        if (best < 0) break;
        kraft += (uint64_t)1 << (maxlen - lens[best] + 1);
        lens[best]--;
    }
}

static inline uint32_t rev_bits(uint32_t v, int n) {
    uint32_t r = 0;
    while (n--) { r = (r << 1) | (v & 1); v >>= 1; }
    return r;
}

static void huff_codes(const uint8_t *lens, int n, uint16_t *codes) {
    int bl[16];
    memset(bl, 0, sizeof bl);
    for (int i = 0; i < n; i++) if (lens[i]) bl[lens[i]]++;
    bl[0] = 0;
    uint32_t nextc[16], code = 0;
    for (int b = 1; b <= 15; b++) { code = (code + (uint32_t)bl[b - 1]) << 1; nextc[b] = code; }
    for (int i = 0; i < n; i++) {
        int l = lens[i];
        codes[i] = l ? (uint16_t)rev_bits(nextc[l]++, l) : 0;
    }
}

/* Build a flat decode table. Returns 0 on valid lengths, -1 on corrupt. */
static int hdec_build(uint16_t *tab, int maxlen, const uint8_t *lens, int n) {
    uint32_t size = 1u << maxlen;
    uint64_t kraft = 0;
    int used = 0;
    for (int i = 0; i < n; i++) {
        int l = lens[i];
        if (l > maxlen) return -1;
        if (l) { kraft += (uint64_t)1 << (maxlen - l); used++; }
    }
    if (!used || kraft > ((uint64_t)1 << maxlen)) return -1;
    if (kraft < ((uint64_t)1 << maxlen)) {
        uint16_t def = (uint16_t)((0u << 4) | (uint32_t)maxlen);
        for (uint32_t i = 0; i < size; i++) tab[i] = def;
    }
    uint16_t codes[256];
    huff_codes(lens, n, codes);
    for (int s = 0; s < n; s++) {
        int l = lens[s];
        if (!l) continue;
        uint32_t c = codes[s];
        uint32_t step = 1u << l;
        uint16_t e = (uint16_t)(((uint32_t)s << 4) | (uint32_t)l);
        for (uint32_t x = c; x < size; x += step) tab[x] = e;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* symbol helpers                                                      */
/* ------------------------------------------------------------------ */
static inline uint32_t len_code(uint32_t len, uint32_t *extra, uint32_t *ebits) {
    if (len <= 17) { *extra = 0; *ebits = 0; return len - 2; }
    uint32_t L = len - 2;
    int k = 31 - __builtin_clz(L);
    uint32_t bit = (L >> (k - 1)) & 1u;
    uint32_t code = 16u + (uint32_t)(2 * (k - 4)) + bit;
    uint32_t base = (2u | bit) << (k - 1);
    *extra = L - base;
    *ebits = (uint32_t)(k - 1);
    return code;
}
static inline uint32_t len_decode(uint32_t code, uint32_t extra) {
    if (code < 16) return code + 2;
    uint32_t s = code - 16;
    int k = 4 + (int)(s >> 1);
    uint32_t bit = s & 1u;
    uint32_t base = (2u | bit) << (k - 1);
    return 2 + base + extra;
}
static inline uint32_t dist_code(uint32_t d, uint32_t *extra, uint32_t *ebits, uint32_t slots4) {
    if (d <= 3) { *extra = 0; *ebits = 0; return 3 + d; }
    int k = 31 - __builtin_clz(d);
    if (slots4) {
        uint32_t m = (d >> (k - 2)) & 3u;
        uint32_t slot = (uint32_t)(4 * (k - 2)) + m;
        uint32_t base = (4u | m) << (k - 2);
        *extra = d - base;
        *ebits = (uint32_t)(k - 2);
        return 7 + slot;
    }
    uint32_t bit = (d >> (k - 1)) & 1u;
    uint32_t slot = (uint32_t)(2 * (k - 2)) + bit;
    uint32_t base = (2u | bit) << (k - 1);
    *extra = d - base;
    *ebits = (uint32_t)(k - 1);
    return 7 + slot;
}
static inline uint32_t dist_decode(uint32_t code, uint32_t extra, uint32_t slots4) {
    if (code < 7) return code - 3;
    uint32_t slot = code - 7;
    if (slots4) {
        int k = 2 + (int)(slot >> 2);
        uint32_t m = slot & 3u;
        uint32_t base = (4u | m) << (k - 2);
        return base + extra;
    }
    int k = 2 + (int)(slot >> 1);
    uint32_t bit = slot & 1u;
    uint32_t base = (2u | bit) << (k - 1);
    return base + extra;
}
static inline uint32_t litrun_sym(uint32_t run) {
    if (run < 15) return run;
    if (run < 271) return 15;
    if (run < 65807) return 16;
    return 17;
}
static inline uint32_t litrun_extra_bits(uint32_t sym) {
    return sym == 15 ? 8 : sym == 16 ? 16 : sym == 17 ? 24 : 0;
}
static inline uint32_t prev_ctx(uint32_t prev_len, uint32_t prev_type, uint32_t mode) {
    if (mode == 0) return 0;
    if (mode == 1) return prev_type == 2 ? 1u : 0u;
    return prev_len <= 4 ? 0u : prev_len <= 8 ? 1u : prev_len <= 16 ? 2u : 3u;
}
static inline uint32_t byte_class(uint32_t c) {
    if (c >= 'a' && c <= 'z') return 0;
    if (c >= 'A' && c <= 'Z') return 1;
    if (c >= '0' && c <= '9') return 2;
    if (c == ' ') return 3;
    if (c == '\n' || c == '\r' || c == '\t') return 4;
    if (c == '.' || c == ',' || c == ';' || c == ':' || c == '!' || c == '?') return 5;
    if (c == '<' || c == '>' || c == '/' || c == '=' || c == '"' || c == '\'') return 6;
    if (c == '(' || c == ')' || c == '[' || c == ']' || c == '{' || c == '}' || c == '-' || c == '_') return 7;
    if (c >= 0x20 && c < 0x7F) return 8;
    if (c < 0x20) return 9;
    if (c < 0xA0) return 10;
    if (c < 0xC0) return 11;
    if (c < 0xE0) return 12;
    if (c < 0xF0) return 13;
    if (c < 0xFF) return 14;
    return 15;
}
static inline uint32_t dctx_of(uint32_t len, uint32_t ndctx) {
    uint32_t x = (len - 2) >> 3;
    return x < ndctx ? x : ndctx - 1;
}
static inline int rep_find(const uint32_t *reps, uint32_t d) {
    for (int i = 0; i < 4; i++) if (reps[i] == d) return i;
    return -1;
}
static inline void rep_move(uint32_t *reps, int r) {
    uint32_t t = reps[r];
    for (int i = r; i > 0; i--) reps[i] = reps[i - 1];
    reps[0] = t;
}
static inline void rep_shift(uint32_t *reps, uint32_t d) {
    reps[3] = reps[2]; reps[2] = reps[1]; reps[1] = reps[0]; reps[0] = d;
}

/* ------------------------------------------------------------------ */
/* match finder                                                        */
/* ------------------------------------------------------------------ */
typedef struct {
    uint32_t *head;
    uint32_t *prev;
    const uint8_t *src;
    uint32_t n;
    uint32_t mask;
    uint32_t depth;
    uint32_t nice;
    uint32_t maxlen;
} Finder;

static inline uint32_t fh4(const uint8_t *p, int hb) {
    uint32_t v;
    memcpy(&v, p, 4);
    return (v * 2654435761u) >> (32 - hb);
}
static inline uint32_t match_len_from(const uint8_t *a, const uint8_t *b, uint32_t l, uint32_t lim) {
    while (l + 8 <= lim) {
        uint64_t x, y;
        memcpy(&x, a + l, 8);
        memcpy(&y, b + l, 8);
        uint64_t d = x ^ y;
        if (d) return l + (uint32_t)(__builtin_ctzll(d) >> 3);
        l += 8;
    }
    while (l < lim && a[l] == b[l]) l++;
    return l;
}
static inline uint32_t match_len(const uint8_t *a, const uint8_t *b, uint32_t lim) {
    return match_len_from(a, b, 0, lim);
}
static int finder_init(Finder *f, const uint8_t *src, uint32_t n, int hb, uint32_t depth, uint32_t nice, uint32_t maxlen) {
    f->src = src; f->n = n;
    f->mask = (1u << hb) - 1u;
    f->depth = depth; f->nice = nice; f->maxlen = maxlen;
    f->head = (uint32_t *)malloc(((size_t)f->mask + 1) * sizeof(uint32_t));
    f->prev = (uint32_t *)malloc(((size_t)n + 1) * sizeof(uint32_t));
    if (!f->head || !f->prev) { free(f->head); free(f->prev); f->head = NULL; f->prev = NULL; return -1; }
    memset(f->head, 0xFF, ((size_t)f->mask + 1) * sizeof(uint32_t));
    return 0;
}
static void finder_free(Finder *f) { free(f->head); free(f->prev); f->head = NULL; f->prev = NULL; }
static inline uint32_t fhash(const Finder *f, const uint8_t *p) {
    uint32_t v;
    memcpy(&v, p, 4);
    uint32_t hb = (uint32_t)__builtin_ctz(f->mask + 1);
    return (v * 2654435761u) >> (32 - hb);
}
static inline void finder_insert2(Finder *f, uint32_t pos) {
    if (pos + 4 > f->n) return;
    uint32_t h = fhash(f, f->src + pos);
    f->prev[pos] = f->head[h];
    f->head[h] = pos;
}
static void find_best(Finder *f, uint32_t pos, uint32_t *best_len, uint32_t *best_dist) {
    *best_len = 0; *best_dist = 0;
    uint32_t maxlen = f->n - pos;
    if (maxlen > f->maxlen) maxlen = f->maxlen;
    if (maxlen < 4 || pos + 4 > f->n) return;
    uint32_t h = fhash(f, f->src + pos);
    uint32_t cand = f->head[h];
    uint32_t best = 0, bd = 0;
    uint32_t depth = f->depth;
    const uint8_t *s = f->src;
    while (cand != A2_NIL && depth--) {
        if (best == maxlen) break;
        if (s[cand + best] == s[pos + best]) {
            uint32_t l = match_len(s + cand, s + pos, maxlen);
            if (l > best) {
                best = l; bd = pos - cand;
                if (best >= f->nice) break;
            }
        }
        cand = f->prev[cand];
    }
    *best_len = best; *best_dist = bd;
}
static int find_frontier(Finder *f, uint32_t pos, uint32_t *lens, uint32_t *dists, int maxp) {
    uint32_t maxlen = f->n - pos;
    if (maxlen > f->maxlen) maxlen = f->maxlen;
    if (maxlen < 4 || pos + 4 > f->n) return 0;
    uint32_t h = fhash(f, f->src + pos);
    uint32_t cand = f->head[h];
    uint32_t best = 0;
    int np = 0;
    uint32_t depth = f->depth;
    const uint8_t *s = f->src;
    while (cand != A2_NIL && depth--) {
        if (best == maxlen) break;
        if (s[cand + best] == s[pos + best]) {
            uint32_t l = match_len(s + cand, s + pos, maxlen);
            if (l > best) {
                best = l;
                if (np < maxp) { lens[np] = l; dists[np] = pos - cand; np++; }
                else if (l > lens[np - 1]) { lens[np - 1] = l; dists[np - 1] = pos - cand; }
                if (best >= f->nice) break;
            }
        }
        cand = f->prev[cand];
    }
    return np;
}
static inline uint32_t rep_match_len(const uint8_t *src, uint32_t pos, uint32_t d, uint32_t lim) {
    if (d == 0 || d > pos) return 0;
    return match_len(src + pos - d, src + pos, lim);
}
static int best_rep(const uint8_t *src, uint32_t pos, uint32_t n, const uint32_t *reps,
                    uint32_t maxlen, uint32_t *len, uint32_t *idx) {
    uint32_t lim = n - pos;
    if (lim > maxlen) lim = maxlen;
    uint32_t bl = 0, bi = 0;
    for (uint32_t r = 0; r < 4; r++) {
        uint32_t d = reps[r];
        if (d == 0 || d > pos) continue;
        uint32_t l = match_len(src + pos - d, src + pos, lim);
        if (l >= 2 && l > bl) { bl = l; bi = r; }
    }
    *len = bl; *idx = bi;
    return bl >= 2;
}

/* ------------------------------------------------------------------ */
/* binary tree match finder (bt4)                                      */
/* ------------------------------------------------------------------ */
typedef struct {
    uint32_t *head;
    uint32_t *son;
    const uint8_t *src;
    uint32_t n;
    uint32_t mask;
    uint32_t depth;
    uint32_t nice;
    uint32_t maxlen;
} BtFinder;

static inline uint32_t bhash(const BtFinder *f, const uint8_t *p) {
    uint32_t v;
    memcpy(&v, p, 4);
    uint32_t hb = (uint32_t)__builtin_ctz(f->mask + 1);
    return (v * 2654435761u) >> (32 - hb);
}
static int bt_init(BtFinder *f, const uint8_t *src, uint32_t n, int hb, uint32_t depth, uint32_t nice, uint32_t maxlen) {
    f->src = src; f->n = n; f->mask = (1u << hb) - 1u;
    f->depth = depth; f->nice = nice; f->maxlen = maxlen;
    f->head = (uint32_t *)malloc(((size_t)f->mask + 1) * sizeof(uint32_t));
    f->son = (uint32_t *)malloc(((size_t)n * 2 + 2) * sizeof(uint32_t));
    if (!f->head || !f->son) { free(f->head); free(f->son); f->head = NULL; f->son = NULL; return -1; }
    memset(f->head, 0xFF, ((size_t)f->mask + 1) * sizeof(uint32_t));
    return 0;
}
static void bt_free(BtFinder *f) { free(f->head); free(f->son); f->head = NULL; f->son = NULL; }

static int bt_find_insert(BtFinder *f, uint32_t pos, uint32_t *lens, uint32_t *dists, int maxp) {
    uint32_t maxlen = f->n - pos;
    if (maxlen > f->maxlen) maxlen = f->maxlen;
    if (maxlen < 4 || pos + 4 > f->n) return 0;
    uint32_t h = bhash(f, f->src + pos);
    uint32_t cur = f->head[h];
    f->head[h] = pos;
    uint32_t *son = f->son;
    uint32_t *ptrL = &son[2 * pos];
    uint32_t *ptrR = &son[2 * pos + 1];
    uint32_t lenL = 0, lenR = 0;
    uint32_t best = 0;
    int np = 0, record = 1;
    uint32_t depth = f->depth;
    const uint8_t *s = f->src;
    while (cur != A2_NIL && depth--) {
        uint32_t len = match_len_from(s + cur, s + pos, lenL < lenR ? lenL : lenR, maxlen);
        if (len > best) {
            best = len;
            if (record) {
                if (np < maxp) { lens[np] = len; dists[np] = pos - cur; np++; }
                else if (len > lens[np - 1]) { lens[np - 1] = len; dists[np - 1] = pos - cur; }
                if (best >= f->nice) record = 0;
            }
        }
        if (len == maxlen) {
            *ptrL = son[2 * cur];
            *ptrR = son[2 * cur + 1];
            return np;
        }
        if (s[cur + len] < s[pos + len]) {
            *ptrL = cur;
            ptrL = &son[2 * cur + 1];
            cur = *ptrL;
            lenL = len;
        } else {
            *ptrR = cur;
            ptrR = &son[2 * cur];
            cur = *ptrR;
            lenR = len;
        }
    }
    *ptrL = A2_NIL;
    *ptrR = A2_NIL;
    return np;
}

/* ------------------------------------------------------------------ */
/* tokens / stats / tables                                             */
/* ------------------------------------------------------------------ */
typedef struct { uint32_t litrun, mlen, dist; } Token;

typedef struct {
    uint32_t lit_raw[256][256];
    uint32_t litrun[A2_MAX_RUNCTX][A2_LITRUN_SYMS];
    uint32_t len[A2_MAX_LENCTX][A2_LEN_SYMS];
    uint32_t dist[A2_MAX_DCTX][A2_DIST_SYMS];
} Stats;

typedef struct {
    uint8_t litrun_len[A2_MAX_RUNCTX][A2_LITRUN_SYMS]; uint16_t litrun_code[A2_MAX_RUNCTX][A2_LITRUN_SYMS];
    uint8_t len_len[A2_MAX_LENCTX][A2_LEN_SYMS]; uint16_t len_code[A2_MAX_LENCTX][A2_LEN_SYMS];
    uint8_t dist_len[A2_MAX_DCTX][A2_DIST_SYMS]; uint16_t dist_code[A2_MAX_DCTX][A2_DIST_SYMS];
    uint8_t lit_len[A2_MAX_NCTX][256]; uint16_t lit_code[A2_MAX_NCTX][256];
    uint8_t cmap[256];
    uint8_t lit_ctx_lut[256];
    uint32_t nrunctx, nlenctx, ndist_syms;
} Tables;

typedef struct {
    uint32_t lit[A2_MAX_NCTX][256];
    uint32_t len[A2_MAX_LENCTX][A2_MAXLEN + 1];
    uint32_t dist[A2_MAX_DCTX][A2_DIST_SYMS];
    uint32_t lit_amort;
    uint32_t run0[A2_MAX_RUNCTX];
} Prices;

static inline uint32_t raw_ctx_of(uint32_t prev, uint32_t ctx_mode) {
    return ctx_mode >= 2 ? prev : (prev >> 2);
}

static void count_tokens(const uint8_t *src, uint32_t n, const Token *toks, uint32_t nt,
                         uint32_t ndctx, Stats *st) {
    memset(st, 0, sizeof(*st));
    uint32_t pos = 0, reps[4] = { 0, 0, 0, 0 };
    uint32_t prev_len = 0, prev_type = 0;
    for (uint32_t i = 0; i < nt; i++) {
        uint32_t run = toks[i].litrun;
        uint32_t run_ctx = prev_ctx(prev_len, prev_type, a2_opt.runctx);
        st->litrun[run_ctx][litrun_sym(run)]++;
        for (uint32_t j = 0; j < run; j++) {
            uint32_t prev = pos ? src[pos - 1] : 0;
            uint32_t rc = raw_ctx_of(prev, a2_opt.ctx_mode);
            st->lit_raw[rc][src[pos]]++;
            pos++;
        }
        uint32_t len = toks[i].mlen;
        if (len) {
            uint32_t e, eb;
            uint32_t lc = len_code(len, &e, &eb);
            uint32_t len_ctx = prev_ctx(prev_len, prev_type, a2_opt.lenctx);
            st->len[len_ctx][lc]++;
            uint32_t d = toks[i].dist;
            int r = rep_find(reps, d);
            uint32_t dc = dctx_of(len, ndctx);
            if (r >= 0) {
                st->dist[dc][r]++;
                rep_move(reps, r);
                prev_type = 2;
            } else {
                uint32_t code = dist_code(d, &e, &eb, a2_opt.dist4);
                st->dist[dc][code]++;
                rep_shift(reps, d);
                prev_type = 1;
            }
            prev_len = len;
            pos += len;
        }
    }
    (void)n;
}

static void build_cmap(const uint32_t raw[256][256], uint32_t nctx_log2, uint8_t *cmap, uint8_t *lut) {
    uint32_t nctx = 1u << nctx_log2;
    uint32_t mode = a2_opt.ctx_mode;
    uint32_t raw_size = mode >= 2 ? 256 : 64;
    if (mode == 0) {
        uint32_t sh = 6 - nctx_log2;
        for (uint32_t r = 0; r < 64; r++) cmap[r] = (uint8_t)(r >> sh);
        for (uint32_t b = 0; b < 256; b++) lut[b] = cmap[b >> 2];
        return;
    }
    if (mode == 2) {
        uint32_t sh = nctx_log2 >= 4 ? 0 : 4 - nctx_log2;
        for (uint32_t b = 0; b < 256; b++) {
            uint32_t c = byte_class(b) >> sh;
            if (c >= nctx) c = nctx - 1;
            cmap[b] = (uint8_t)c;
            lut[b] = (uint8_t)c;
        }
        return;
    }
    if (nctx >= raw_size) {
        for (uint32_t r = 0; r < raw_size; r++) cmap[r] = (uint8_t)(r & (nctx - 1));
        for (uint32_t b = 0; b < 256; b++) lut[b] = cmap[raw_ctx_of(b, mode)];
        return;
    }
    uint32_t maxc = 0;
    for (uint32_t r = 0; r < raw_size; r++)
        for (int s = 0; s < 256; s++) if (raw[r][s] > maxc) maxc = raw[r][s];
    float *logt = (float *)malloc(((size_t)maxc + 2) * sizeof(float));
    if (!logt) {
        uint32_t sh = mode >= 2 ? (8 - nctx_log2) : (6 - nctx_log2);
        for (uint32_t r = 0; r < raw_size; r++) cmap[r] = (uint8_t)(r >> sh);
        for (uint32_t b = 0; b < 256; b++) lut[b] = cmap[raw_ctx_of(b, mode)];
        return;
    }
    logt[0] = 0.0f;
    for (uint32_t i = 1; i <= maxc + 1; i++) logt[i] = (float)log2((double)i);
    uint32_t sh = mode >= 2 ? (8 - nctx_log2) : (6 - nctx_log2);
    for (uint32_t r = 0; r < raw_size; r++) cmap[r] = (uint8_t)(r >> sh);
    uint32_t tab[A2_MAX_NCTX][256];
    uint64_t tot[A2_MAX_NCTX];
    for (int it = 0; it < 6; it++) {
        memset(tab, 0, sizeof(tab));
        memset(tot, 0, sizeof(tot));
        for (uint32_t r = 0; r < raw_size; r++) {
            uint32_t c = cmap[r];
            for (int s = 0; s < 256; s++) { tab[c][s] += raw[r][s]; tot[c] += raw[r][s]; }
        }
        float tlog[A2_MAX_NCTX];
        for (uint32_t c = 0; c < nctx; c++) tlog[c] = (float)log2((double)(tot[c] + 256));
        int changed = 0;
        for (uint32_t r = 0; r < raw_size; r++) {
            uint64_t rt = 0;
            for (int s = 0; s < 256; s++) rt += raw[r][s];
            if (!rt) continue;
            int bestc = (int)cmap[r];
            double bestcost = 1e300;
            for (uint32_t c = 0; c < nctx; c++) {
                double cost = 0;
                for (int s = 0; s < 256; s++) {
                    uint32_t v = raw[r][s];
                    if (!v) continue;
                    uint32_t tv = tab[c][s];
                    float lg = tv < maxc + 1 ? logt[tv + 1] : (float)log2((double)(tv + 1));
                    cost += (double)v * (tlog[c] - lg);
                }
                if (cost < bestcost) { bestcost = cost; bestc = (int)c; }
            }
            if (bestc != (int)cmap[r]) { cmap[r] = (uint8_t)bestc; changed = 1; }
        }
        if (!changed) break;
    }
    for (uint32_t c = 0; c < nctx; c++) {
        int found = 0;
        for (uint32_t r = 0; r < raw_size; r++) if (cmap[r] == c) { found = 1; break; }
        if (!found) {
            int bestr = -1; uint64_t besttot = 0;
            for (uint32_t r = 0; r < raw_size; r++) {
                int cnt = 0;
                for (uint32_t q = 0; q < raw_size; q++) if (cmap[q] == cmap[r]) cnt++;
                if (cnt <= 1) continue;
                uint64_t rt = 0;
                for (int s = 0; s < 256; s++) rt += raw[r][s];
                if (rt > besttot) { besttot = rt; bestr = (int)r; }
            }
            if (bestr >= 0) cmap[bestr] = (uint8_t)c;
        }
    }
    free(logt);
    for (uint32_t b = 0; b < 256; b++) lut[b] = cmap[raw_ctx_of(b, mode)];
}

static int build_tables(const Stats *st, uint32_t nctx_log2, uint32_t ndctx, Tables *t) {
    uint32_t nctx = 1u << nctx_log2;
    t->nrunctx = 1u << a2_opt.runctx;
    t->nlenctx = 1u << a2_opt.lenctx;
    t->ndist_syms = a2_opt.dist4 ? A2_DIST_SYMS : A2_DIST_SYMS2;
    for (uint32_t c = 0; c < t->nrunctx; c++) {
        huff_lengths(st->litrun[c], A2_LITRUN_SYMS, 9, t->litrun_len[c]);
        huff_codes(t->litrun_len[c], A2_LITRUN_SYMS, t->litrun_code[c]);
    }
    for (uint32_t c = 0; c < t->nlenctx; c++) {
        huff_lengths(st->len[c], A2_LEN_SYMS, 9, t->len_len[c]);
        huff_codes(t->len_len[c], A2_LEN_SYMS, t->len_code[c]);
    }
    for (uint32_t d = 0; d < ndctx; d++) {
        huff_lengths(st->dist[d], (int)t->ndist_syms, 9, t->dist_len[d]);
        huff_codes(t->dist_len[d], (int)t->ndist_syms, t->dist_code[d]);
    }
    build_cmap(st->lit_raw, nctx_log2, t->cmap, t->lit_ctx_lut);
    uint32_t lit[A2_MAX_NCTX][256];
    memset(lit, 0, sizeof(lit));
    uint32_t raw_size = a2_opt.ctx_mode >= 2 ? 256 : 64;
    for (uint32_t r = 0; r < raw_size; r++) {
        uint32_t c = t->cmap[r];
        for (int s = 0; s < 256; s++) lit[c][s] += st->lit_raw[r][s];
    }
    for (uint32_t c = 0; c < nctx; c++) {
        huff_lengths(lit[c], 256, A2_LIT_BITS, t->lit_len[c]);
        huff_codes(t->lit_len[c], 256, t->lit_code[c]);
    }
    return 0;
}

static void make_prices(const Tables *t, const Token *toks, uint32_t nt, uint32_t nctx,
                        uint32_t ndctx, Prices *pr) {
    for (uint32_t c = 0; c < nctx; c++)
        for (uint32_t s = 0; s < 256; s++) {
            uint32_t l = t->lit_len[c][s];
            pr->lit[c][s] = (l ? l : 15u) << 4;
        }
    for (uint32_t c = 0; c < t->nlenctx; c++)
        for (uint32_t L = 2; L <= A2_MAXLEN; L++) {
            uint32_t e, eb;
            uint32_t code = len_code(L, &e, &eb);
            uint32_t l = t->len_len[c][code];
            pr->len[c][L] = ((l ? l : 15u) + eb) << 4;
        }
    for (uint32_t d = 0; d < ndctx; d++)
        for (uint32_t c = 0; c < t->ndist_syms; c++) {
            uint32_t l = t->dist_len[d][c];
            pr->dist[d][c] = (l ? l : 15u) << 4;
        }
    for (uint32_t c = 0; c < t->nrunctx; c++) {
        uint32_t r0 = t->litrun_len[c][0] ? t->litrun_len[c][0] : 15u;
        pr->run0[c] = r0 << 4;
    }
    uint64_t bits = 0, lits = 0, base = 0;
    uint32_t reps[4] = { 0, 0, 0, 0 };
    uint32_t prev_len = 0, prev_type = 0;
    for (uint32_t i = 0; i < nt; i++) {
        uint32_t run = toks[i].litrun;
        uint32_t sym = litrun_sym(run);
        uint32_t rc = prev_ctx(prev_len, prev_type, a2_opt.runctx);
        uint32_t l = t->litrun_len[rc][sym];
        bits += (l ? l : 15u) + litrun_extra_bits(sym);
        base += pr->run0[rc] >> 4;
        lits += run;
        if (toks[i].mlen) {
            uint32_t d = toks[i].dist;
            int r = rep_find(reps, d);
            if (r >= 0) { rep_move(reps, r); prev_type = 2; }
            else { rep_shift(reps, d); prev_type = 1; }
            prev_len = toks[i].mlen;
        }
    }
    pr->lit_amort = (lits && bits > base) ? (uint32_t)(((bits - base) << 4) / lits) : 0;
}

/* ------------------------------------------------------------------ */
/* greedy parse                                                        */
/* ------------------------------------------------------------------ */
static uint32_t parse_greedy(const uint8_t *src, uint32_t n, Token *toks, uint32_t cap) {
    Finder f;
    uint32_t gd = a2_opt.gdepth ? a2_opt.gdepth : a2_opt.depth;
    uint32_t gn = a2_opt.gnice ? a2_opt.gnice : a2_opt.nice;
    int gh = (int)(a2_opt.ghashbits ? a2_opt.ghashbits : a2_opt.hashbits);
    if (finder_init(&f, src, n, gh, gd, gn, a2_opt.maxlen)) return 0;
    uint32_t nt = 0, pos = 0, litrun = 0;
    uint32_t reps[4] = { 0, 0, 0, 0 };
    while (pos < n) {
        uint32_t blen = 0, bdist = 0;
        find_best(&f, pos, &blen, &bdist);
        uint32_t rlen = 0, ridx = 0;
        best_rep(src, pos, n, reps, a2_opt.maxlen, &rlen, &ridx);
        uint32_t clen = 0, cdist = 0;
        int isrep = 0;
        if (rlen >= 2 && (blen < A2_MINMATCH || rlen + 1 >= blen)) {
            clen = rlen; cdist = reps[ridx]; isrep = 1;
        } else if (blen >= A2_MINMATCH) {
            clen = blen; cdist = bdist;
        }
        finder_insert2(&f, pos);
        if (clen) {
            if (pos + 1 < n && clen < f.nice) {
                uint32_t nblen = 0, nbdist = 0, nrlen = 0, nridx = 0;
                find_best(&f, pos + 1, &nblen, &nbdist);
                best_rep(src, pos + 1, n, reps, a2_opt.maxlen, &nrlen, &nridx);
                uint32_t nlen = 0;
                if (nrlen >= 2 && (nblen < A2_MINMATCH || nrlen + 1 >= nblen)) nlen = nrlen;
                else if (nblen >= A2_MINMATCH) nlen = nblen;
                if (nlen > clen + 1) { litrun++; pos++; continue; }
            }
            if (nt >= cap) { finder_free(&f); return 0; }
            toks[nt].litrun = litrun; toks[nt].mlen = clen; toks[nt].dist = cdist; nt++;
            litrun = 0;
            if (isrep) rep_move(reps, (int)ridx); else rep_shift(reps, cdist);
            for (uint32_t i = 1; i < clen; i++) finder_insert2(&f, pos + i);
            pos += clen;
        } else {
            litrun++; pos++;
        }
    }
    if (litrun) {
        if (nt >= cap) { finder_free(&f); return 0; }
        toks[nt].litrun = litrun; toks[nt].mlen = 0; toks[nt].dist = 0; nt++;
    }
    finder_free(&f);
    return nt;
}

/* ------------------------------------------------------------------ */
/* optimal parse (forward DP)                                          */
/* ------------------------------------------------------------------ */
typedef struct {
    uint32_t cost;
    uint32_t rep[4];
    uint32_t dist;
    uint16_t len;
    uint8_t type;   /* 0 literal, 1 normal, 2 rep */
    uint8_t ridx;
} DpNode;

static inline void dp_set2(DpNode *t, uint32_t nc, uint16_t len, uint32_t dist,
                           uint8_t type, uint8_t ridx, const uint32_t *nr) {
    if (nc >= t->cost) return;
    t->cost = nc; t->len = len; t->dist = dist; t->type = type; t->ridx = ridx;
    t->rep[0] = nr[0]; t->rep[1] = nr[1]; t->rep[2] = nr[2]; t->rep[3] = nr[3];
}
static inline void dp_set(DpNode *t, uint32_t nc, uint16_t len, uint32_t dist,
                          uint8_t type, uint8_t ridx, const uint32_t *reps) {
    if (nc >= t->cost) return;
    t->cost = nc; t->len = len; t->dist = dist; t->type = type; t->ridx = ridx;
    if (type == 2) {
        uint32_t tmp = reps[ridx];
        for (int z = (int)ridx; z > 0; z--) t->rep[z] = reps[z - 1];
        t->rep[0] = tmp;
        for (int z = (int)ridx + 1; z < 4; z++) t->rep[z] = reps[z];
    } else if (type == 1) {
        t->rep[0] = dist; t->rep[1] = reps[0]; t->rep[2] = reps[1]; t->rep[3] = reps[2];
    } else {
        t->rep[0] = reps[0]; t->rep[1] = reps[1]; t->rep[2] = reps[2]; t->rep[3] = reps[3];
    }
}

static const uint16_t len_cands[] = {
    2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
    18, 20, 24, 28, 32, 40, 48, 64, 80, 96, 128, 160, 192,
    256, 320, 384, 480, 511, 640, 768, 1024, 1536, 2048, 3072, 4096
};
#define N_LEN_CANDS ((int)(sizeof(len_cands) / sizeof(len_cands[0])))

static const uint16_t len_cands_base[] = {
    2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
    18, 20, 24, 28, 32, 40, 48, 64, 80, 96, 128, 160, 192,
    256, 320, 384, 480, 511, 640, 768, 1024, 1536, 2048, 3072, 4096
};
static const uint16_t len_cands_dense[] = {
    2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17,
    18, 19, 20, 22, 24, 26, 28, 32, 36, 40, 44, 48, 56, 64, 72, 80,
    96, 112, 128, 144, 160, 192, 224, 256, 288, 320, 384, 448, 512,
    640, 768, 896, 1024, 1280, 1536, 1792, 2048, 2560, 3072, 3584, 4096
};
static const uint16_t len_cands_fast[] = {
    2, 3, 4, 5, 6, 7, 8, 9, 10, 12, 14, 16, 20, 24, 32, 48, 64, 96,
    128, 192, 256, 384, 512, 768, 1024, 1536, 2048, 3072, 4096
};

static uint32_t parse_dp(const uint8_t *src, uint32_t n, const Prices *pr, Token *toks, uint32_t cap,
                         const Tables *t, uint32_t ndctx) {
    Finder f;
    BtFinder bf;
    int use_bt = a2_opt.finder == 1;
    uint32_t dd = a2_opt.dpdepth ? a2_opt.dpdepth : a2_opt.depth;
    uint32_t dn = a2_opt.dpnice ? a2_opt.dpnice : a2_opt.nice;
    int dh = (int)(a2_opt.dphashbits ? a2_opt.dphashbits : a2_opt.hashbits);
    if (use_bt) {
        if (bt_init(&bf, src, n, dh, dd, dn, a2_opt.maxlen)) return 0;
    } else {
        if (finder_init(&f, src, n, dh, dd, dn, a2_opt.maxlen)) return 0;
    }
    DpNode *dp = (DpNode *)malloc(A2_RING * sizeof(DpNode));
    uint32_t *rmeta = (uint32_t *)malloc(((size_t)n + 1) * sizeof(uint32_t));
    uint32_t *rdist = (uint32_t *)malloc(((size_t)n + 1) * sizeof(uint32_t));
    if (!dp || !rmeta || !rdist) {
        free(dp); free(rmeta); free(rdist);
        if (use_bt) bt_free(&bf); else finder_free(&f);
        return 0;
    }
    for (uint32_t i = 0; i < A2_RING; i++) dp[i].cost = A2_INF;
    dp[0].cost = 0;
    dp[0].rep[0] = dp[0].rep[1] = dp[0].rep[2] = dp[0].rep[3] = 0;
    dp[0].len = 0; dp[0].type = 0;
    const uint32_t maxlen = a2_opt.maxlen;
    const uint16_t *cands = a2_opt.lencands ? len_cands_dense
                          : (a2_opt.fast_cands ? len_cands_fast : len_cands_base);
    const int ncands = a2_opt.lencands
        ? (int)(sizeof(len_cands_dense) / sizeof(len_cands_dense[0]))
        : (a2_opt.fast_cands
            ? (int)(sizeof(len_cands_fast) / sizeof(len_cands_fast[0]))
            : (int)(sizeof(len_cands_base) / sizeof(len_cands_base[0])));
    uint32_t cand_lp[A2_MAX_LENCTX][64];
    uint8_t cand_dc[64];
    for (int ci = 0; ci < ncands; ci++) cand_dc[ci] = (uint8_t)dctx_of(cands[ci], ndctx);
    for (uint32_t lc = 0; lc < t->nlenctx; lc++)
        for (int ci = 0; ci < ncands; ci++) cand_lp[lc][ci] = pr->len[lc][cands[ci]];

    for (uint32_t q = 0; q < n; q++) {
        DpNode *cq = &dp[q & A2_RING_MASK];
        uint32_t cost = cq->cost;
        uint32_t prev_len = cq->len, prev_type = cq->type;
        if (q) {
            rmeta[q] = (uint32_t)cq->len | ((uint32_t)cq->type << 16) | ((uint32_t)cq->ridx << 18);
            rdist[q] = cq->dist;
        }
        const uint32_t reps[4] = { cq->rep[0], cq->rep[1], cq->rep[2], cq->rep[3] };
        uint32_t run_ctx = prev_ctx(prev_len, prev_type, a2_opt.runctx);
        uint32_t len_ctx = prev_ctx(prev_len, prev_type, a2_opt.lenctx);
        uint32_t run0 = pr->run0[run_ctx];
        const uint32_t *lp = cand_lp[len_ctx];

        /* literal */
        {
            uint32_t ctx = t->lit_ctx_lut[q ? src[q - 1] : 0];
            uint32_t nc = cost + pr->lit[ctx][src[q]] + pr->lit_amort;
            dp_set2(&dp[(q + 1) & A2_RING_MASK], nc, 1, 0, 0, 0, reps);
        }

        /* rep matches */
        for (uint32_t r = 0; r < 4; r++) {
            uint32_t d = reps[r];
            if (d == 0 || d > q) continue;
            uint32_t rlim = n - q;
            if (rlim > maxlen) rlim = maxlen;
            uint32_t l = rep_match_len(src, q, d, rlim);
            if (l < 2) continue;
            uint32_t nr[4];
            { uint32_t tmp = reps[r]; for (int z = (int)r; z > 0; z--) nr[z] = reps[z - 1]; nr[0] = tmp;
              for (int z = (int)r + 1; z < 4; z++) nr[z] = reps[z]; }
            for (int ci = 0; ci < ncands; ci++) {
                uint32_t L = cands[ci];
                if (L > l) break;
                uint32_t nc = cost + run0 + pr->dist[cand_dc[ci]][r] + lp[ci] + a2_opt.token_pen;
                dp_set2(&dp[(q + L) & A2_RING_MASK], nc, (uint16_t)L, d, 2, (uint8_t)r, nr);
            }
            if (l > 16) {
                uint32_t cand[3] = { l, l - 1, l - 2 };
                int ntail = a2_opt.tail ? (int)a2_opt.tail : 3;
                for (int j = 0; j < ntail; j++) {
                    uint32_t L = cand[j];
                    if (L < 2 || L > maxlen) continue;
                    uint32_t nc = cost + run0 + pr->dist[dctx_of(L, ndctx)][r] + pr->len[len_ctx][L] + a2_opt.token_pen;
                    dp_set2(&dp[(q + L) & A2_RING_MASK], nc, (uint16_t)L, d, 2, (uint8_t)r, nr);
                }
            }
        }

        /* normal matches */
        {
            uint32_t lens[8], dists[8];
            int np;
            if (use_bt) np = bt_find_insert(&bf, q, lens, dists, 8);
            else { np = find_frontier(&f, q, lens, dists, 8); finder_insert2(&f, q); }
            for (int i = 0; i < np; i++) {
                uint32_t L0 = lens[i], d = dists[i];
                uint32_t e, eb;
                uint32_t code = dist_code(d, &e, &eb, a2_opt.dist4);
                uint32_t eb_cost = eb << 4;
                uint32_t nr[4] = { d, reps[0], reps[1], reps[2] };
                for (int ci = 0; ci < ncands; ci++) {
                    uint32_t L = cands[ci];
                    if (L > L0) break;
                    if (L < A2_MINMATCH) continue;
                    uint32_t nc = cost + run0 + pr->dist[cand_dc[ci]][code] + eb_cost + lp[ci] + a2_opt.token_pen;
                    dp_set2(&dp[(q + L) & A2_RING_MASK], nc, (uint16_t)L, d, 1, 0, nr);
                }
                if (L0 > 16) {
                    uint32_t cand[3] = { L0, L0 - 1, L0 - 2 };
                    int ntail = a2_opt.tail ? (int)a2_opt.tail : 3;
                    for (int j = 0; j < ntail; j++) {
                        uint32_t L = cand[j];
                        if (L < A2_MINMATCH || L > maxlen) continue;
                        uint32_t nc = cost + run0 + pr->dist[dctx_of(L, ndctx)][code] + eb_cost + pr->len[len_ctx][L] + a2_opt.token_pen;
                        dp_set2(&dp[(q + L) & A2_RING_MASK], nc, (uint16_t)L, d, 1, 0, nr);
                    }
                }
            }
        }
        cq->cost = A2_INF;
    }
    {
        DpNode *t2 = &dp[n & A2_RING_MASK];
        rmeta[n] = (uint32_t)t2->len | ((uint32_t)t2->type << 16) | ((uint32_t)t2->ridx << 18);
        rdist[n] = t2->dist;
    }
    uint32_t nt = 0, lit_after = 0, q = n;
    int bad = 0;
    while (q > 0) {
        uint32_t meta = rmeta[q];
        uint32_t len = meta & 0xFFFFu;
        uint8_t type = (uint8_t)((meta >> 16) & 3);
        if (!len || len > q) { bad = 1; break; }
        if (type == 0) {
            lit_after++;
            q -= 1;
        } else {
            if (nt == 0 && lit_after) {
                if (nt >= cap) { bad = 1; break; }
                toks[nt].litrun = lit_after; toks[nt].mlen = 0; toks[nt].dist = 0; nt++;
                lit_after = 0;
            } else if (lit_after) {
                toks[nt - 1].litrun = lit_after;
                lit_after = 0;
            }
            if (nt >= cap) { bad = 1; break; }
            toks[nt].litrun = 0;
            toks[nt].mlen = len;
            toks[nt].dist = rdist[q];
            nt++;
            q -= len;
        }
    }
    if (!bad) {
        if (lit_after) {
            if (nt > 0) {
                toks[nt - 1].litrun = lit_after;
            } else {
                if (nt >= cap) bad = 1;
                else { toks[nt].litrun = lit_after; toks[nt].mlen = 0; toks[nt].dist = 0; nt++; }
            }
        }
        if (!bad) {
            for (uint32_t i = 0; i < nt / 2; i++) {
                Token tmp = toks[i]; toks[i] = toks[nt - 1 - i]; toks[nt - 1 - i] = tmp;
            }
        }
    }
    if (bad) nt = 0;
    free(dp); free(rmeta); free(rdist);
    if (use_bt) bt_free(&bf); else finder_free(&f);
    return nt;
}

/* ------------------------------------------------------------------ */
/* header serialization                                                */
/* ------------------------------------------------------------------ */
static size_t header_size(uint32_t nctx, uint32_t ndctx, const Tables *t, uint32_t ctx_mode) {
    size_t small_nibbles = (size_t)t->nrunctx * A2_LITRUN_SYMS + (size_t)t->nlenctx * A2_LEN_SYMS
                         + (size_t)ndctx * t->ndist_syms;
    size_t sz = 12 + (small_nibbles + 1) / 2;
    if (ctx_mode == 1) sz += 64;
    else if (ctx_mode == 3) sz += 256;
    for (uint32_t c = 0; c < nctx; c++) {
        uint32_t used = 0;
        for (int i = 0; i < 256; i++) if (t->lit_len[c][i]) used++;
        sz += 32 + (used + 1) / 2;
    }
    return sz;
}

static size_t write_header(uint8_t *dst, size_t cap, uint32_t nctx_log2, uint32_t ndctx,
                           const Tables *t, uint32_t cmd_size, uint32_t lit_size) {
    uint32_t nctx = 1u << nctx_log2;
    uint32_t ctx_mode = a2_opt.ctx_mode;
    size_t need = header_size(nctx, ndctx, t, ctx_mode);
    if (cap < need) return 0;
    dst[0] = 2;
    dst[1] = (uint8_t)nctx_log2;
    dst[2] = (uint8_t)ndctx;
    dst[3] = (uint8_t)((ctx_mode & 3) | ((a2_opt.dist4 & 1) << 2) |
                       ((a2_opt.lenctx & 3) << 3) | ((a2_opt.runctx & 3) << 5));
    memcpy(dst + 4, &cmd_size, 4);
    memcpy(dst + 8, &lit_size, 4);
    uint8_t *p = dst + 12;
    if (ctx_mode == 1) { memcpy(p, t->cmap, 64); p += 64; }
    else if (ctx_mode == 3) { memcpy(p, t->cmap, 256); p += 256; }
    size_t ni = 0;
#define PUTN(v) do { \
        uint8_t _v = (uint8_t)(v); \
        if (ni & 1) p[ni >> 1] |= (uint8_t)(_v << 4); \
        else p[ni >> 1] = _v; \
        ni++; \
    } while (0)
    for (uint32_t c = 0; c < t->nrunctx; c++)
        for (uint32_t i = 0; i < A2_LITRUN_SYMS; i++) PUTN(t->litrun_len[c][i]);
    for (uint32_t c = 0; c < t->nlenctx; c++)
        for (uint32_t i = 0; i < A2_LEN_SYMS; i++) PUTN(t->len_len[c][i]);
    for (uint32_t d = 0; d < ndctx; d++)
        for (uint32_t i = 0; i < t->ndist_syms; i++) PUTN(t->dist_len[d][i]);
#undef PUTN
    p += (ni + 1) / 2;
    for (uint32_t c = 0; c < nctx; c++) {
        uint8_t *bm = p;
        memset(bm, 0, 32);
        for (int i = 0; i < 256; i++)
            if (t->lit_len[c][i]) bm[i >> 3] |= (uint8_t)(1u << (i & 7));
        p += 32;
        size_t k = 0;
        for (int i = 0; i < 256; i++) {
            uint8_t l = t->lit_len[c][i];
            if (!l) continue;
            if (k & 1) p[k >> 1] |= (uint8_t)(l << 4);
            else p[k >> 1] = l;
            k++;
        }
        p += (k + 1) / 2;
    }
    return (size_t)(p - dst);
}

static size_t encode_block(const Tables *t, const Token *toks, uint32_t nt,
                           const uint8_t *src, uint32_t n, uint8_t *dst, size_t cap,
                           uint8_t *cmdbuf, uint8_t *litbuf, size_t bufsz,
                           uint32_t nctx_log2, uint32_t ndctx) {
    BW cmd, lit;
    bw_init(&cmd, cmdbuf, cmdbuf + bufsz);
    bw_init(&lit, litbuf, litbuf + bufsz);
    uint32_t pos = 0, reps[4] = { 0, 0, 0, 0 };
    uint32_t prev_len = 0, prev_type = 0;
    (void)nctx_log2;
    for (uint32_t i = 0; i < nt; i++) {
        uint32_t run = toks[i].litrun;
        uint32_t sym = litrun_sym(run);
        uint32_t rc = prev_ctx(prev_len, prev_type, a2_opt.runctx);
        bw_put(&cmd, t->litrun_code[rc][sym], t->litrun_len[rc][sym]);
        if (sym == 15) bw_put(&cmd, run - 15, 8);
        else if (sym == 16) bw_put(&cmd, run - 271, 16);
        else if (sym == 17) bw_put(&cmd, run - 65807, 24);
        for (uint32_t j = 0; j < run; j++) {
            uint32_t ctx = t->lit_ctx_lut[pos ? src[pos - 1] : 0];
            uint32_t s = src[pos];
            bw_put(&lit, t->lit_code[ctx][s], t->lit_len[ctx][s]);
            pos++;
        }
        uint32_t len = toks[i].mlen;
        if (len) {
            uint32_t e, eb;
            uint32_t lc = len_code(len, &e, &eb);
            uint32_t lctx = prev_ctx(prev_len, prev_type, a2_opt.lenctx);
            bw_put(&cmd, t->len_code[lctx][lc], t->len_len[lctx][lc]);
            if (eb) bw_put(&cmd, e, eb);
            uint32_t d = toks[i].dist;
            int r = rep_find(reps, d);
            uint32_t dc = dctx_of(len, ndctx);
            if (r >= 0) {
                bw_put(&cmd, t->dist_code[dc][r], t->dist_len[dc][r]);
                rep_move(reps, r);
                prev_type = 2;
            } else {
                uint32_t code = dist_code(d, &e, &eb, a2_opt.dist4);
                bw_put(&cmd, t->dist_code[dc][code], t->dist_len[dc][code]);
                if (eb) bw_put(&cmd, e, eb);
                rep_shift(reps, d);
                prev_type = 1;
            }
            prev_len = len;
            pos += len;
        }
    }
    bw_flush(&cmd);
    bw_flush(&lit);
    if (cmd.err || lit.err) return 0;
    size_t cs = (size_t)(cmd.p - cmdbuf);
    size_t ls = (size_t)(lit.p - litbuf);
    size_t hs = write_header(dst, cap, nctx_log2, ndctx, t, (uint32_t)cs, (uint32_t)ls);
    if (!hs || hs + cs + ls > cap) return 0;
    memcpy(dst + hs, cmdbuf, cs);
    memcpy(dst + hs + cs, litbuf, ls);
    (void)n;
    return hs + cs + ls;
}

static size_t compress_block(const uint8_t *src, uint32_t n, uint8_t *dst, size_t cap, size_t limit) {
    uint32_t nctx_log2 = a2_opt.nctx_log2;
    uint32_t nctx = 1u << nctx_log2;
    uint32_t ndctx = a2_opt.ndctx;
    uint32_t cap_tok = n / 2 + 16;
    Token *toksA = (Token *)malloc((size_t)cap_tok * sizeof(Token));
    Token *toksB = (Token *)malloc((size_t)cap_tok * sizeof(Token));
    Stats *st = (Stats *)malloc(sizeof(Stats));
    Tables *tabs = (Tables *)malloc(sizeof(Tables));
    Prices *pr = (Prices *)malloc(sizeof(Prices));
    size_t bufsz = (size_t)n * 3 / 2 + 65536;
    uint8_t *cmdbuf = (uint8_t *)malloc(bufsz);
    uint8_t *litbuf = (uint8_t *)malloc(bufsz);
    uint8_t *encbuf = (uint8_t *)malloc(bufsz);
    size_t best = 0;
    if (!toksA || !toksB || !st || !tabs || !pr || !cmdbuf || !litbuf || !encbuf) goto out;

    Token *cur = toksA, *next = toksB;
    uint32_t nt = parse_greedy(src, n, cur, cap_tok);
    if (!nt) goto out;
    uint32_t iters = a2_opt.iters;
    if (a2_opt.adaptive) {
        uint32_t printable = 0;
        for (uint32_t i = 0; i < n; i++) {
            uint8_t c = src[i];
            if ((c >= 32 && c <= 126) || c == 9 || c == 10 || c == 13) printable++;
        }
        if ((uint64_t)printable * 10 < (uint64_t)n * 9) iters = 3;
    }
    for (uint32_t it = 0; it < iters; it++) {
        count_tokens(src, n, cur, nt, ndctx, st);
        build_tables(st, nctx_log2, ndctx, tabs);
        size_t sz = encode_block(tabs, cur, nt, src, n, encbuf, bufsz, cmdbuf, litbuf, bufsz,
                                 nctx_log2, ndctx);
        if (sz && (!best || sz < best)) {
            if (sz > cap) goto out;
            memcpy(dst, encbuf, sz);
            best = sz;
        }
        if (it == 0 && limit && sz > limit) { best = 0; goto out; }
        if (it + 1 < iters) {
            make_prices(tabs, cur, nt, nctx, ndctx, pr);
            uint32_t nt2 = parse_dp(src, n, pr, next, cap_tok, tabs, ndctx);
            if (!nt2) break;
            Token *tmp = cur; cur = next; next = tmp; nt = nt2;
        }
    }
    if (a2_opt.ctx_mode == 2 && a2_opt.ctxtrial) {
        a2_opt.ctx_mode = 3;
        count_tokens(src, n, cur, nt, ndctx, st);
        build_tables(st, nctx_log2, ndctx, tabs);
        size_t sz = encode_block(tabs, cur, nt, src, n, encbuf, bufsz, cmdbuf, litbuf, bufsz,
                                 nctx_log2, ndctx);
        if (sz && (!best || sz < best)) {
            if (sz > cap) { a2_opt.ctx_mode = 2; goto out; }
            memcpy(dst, encbuf, sz);
            best = sz;
        }
        a2_opt.ctx_mode = 2;
    }
out:
    free(toksA); free(toksB); free(st); free(tabs); free(pr);
    free(cmdbuf); free(litbuf); free(encbuf);
    return best;
}

/* ------------------------------------------------------------------ */
/* container                                                           */
/* ------------------------------------------------------------------ */
size_t aurora2_compress_bound(size_t n) {
    return n + n / 8 + 65536 + 64;
}

size_t aurora2_compress_limit(const uint8_t *src, size_t n, uint8_t *dst, size_t cap, size_t limit) {
    if (cap < 16) return 0;
    if (n > 0xFFFFFFF0u) return 0;
    uint32_t block = a2_opt.block ? a2_opt.block : (8u << 20);
    if (block > (8u << 20)) block = 8u << 20;
    uint32_t nblocks = (uint32_t)((n + block - 1) / block);
    uint32_t magic = A2_MAGIC, orig = (uint32_t)n;
    memcpy(dst, &magic, 4);
    memcpy(dst + 4, &orig, 4);
    memcpy(dst + 8, &block, 4);
    memcpy(dst + 12, &nblocks, 4);
    size_t pos = 16, off = 0;
    for (uint32_t b = 0; b < nblocks; b++) {
        uint32_t usize = (uint32_t)((n - off > block) ? block : (n - off));
        if (pos + 8 > cap) return 0;
        size_t blim = 0;
        if (limit) {
            if (pos + 8 >= limit) return 0;
            blim = limit - pos - 8;
        }
        size_t c = compress_block(src + off, usize, dst + pos + 8, cap - pos - 8, blim);
        if (limit && (c == 0 || c >= usize)) return 0;
        if (c == 0 || c >= usize) {
            if (pos + 8 + usize > cap) return 0;
            uint32_t zero = 0;
            memcpy(dst + pos, &zero, 4);
            memcpy(dst + pos + 4, &usize, 4);
            memmove(dst + pos + 8, src + off, usize);
            pos += 8 + usize;
        } else {
            uint32_t cs = (uint32_t)c;
            memcpy(dst + pos, &cs, 4);
            memcpy(dst + pos + 4, &usize, 4);
            pos += 8 + c;
        }
        if (limit && pos > limit) return 0;
        off += usize;
    }
    return pos;
}

size_t aurora2_compress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    return aurora2_compress_limit(src, n, dst, cap, 0);
}

/* ------------------------------------------------------------------ */
/* block decode                                                        */
/* ------------------------------------------------------------------ */
static inline void copy_match(uint8_t *dst, uint32_t outpos, uint32_t src_off, uint32_t len, uint32_t usize) {
    uint8_t *p = dst + outpos;
    const uint8_t *s = dst + src_off;
    uint32_t d = outpos - src_off;
    if (d >= 16) {
        if (outpos + len + 15 <= usize) {
            do { memcpy(p, s, 16); p += 16; s += 16; len -= 16; } while ((int32_t)len > 0);
        } else {
            while (len >= 16) { memcpy(p, s, 16); p += 16; s += 16; len -= 16; }
            if (len) memcpy(p, s, len);
        }
    } else if (d >= 8) {
        if (outpos + len + 7 <= usize) {
            do { memcpy(p, s, 8); p += 8; s += 8; len -= 8; } while ((int32_t)len > 0);
        } else {
            while (len >= 8) { memcpy(p, s, 8); p += 8; s += 8; len -= 8; }
            if (len) memcpy(p, s, len);
        }
    } else if (d == 1) {
        memset(p, s[0], len);
    } else if (d == 2) {
        uint16_t v; memcpy(&v, s, 2);
        uint64_t pat = (uint64_t)v * 0x0001000100010001ULL;
        if (len >= 8) {
            uint32_t done = 0;
            do { memcpy(p + done, &pat, 8); done += 8; } while (done + 8 <= len);
            if (done < len) memcpy(p + done, &pat, len - done);
        } else {
            for (uint32_t i = 0; i < len; i++) p[i] = (uint8_t)(pat >> (8 * i));
        }
    } else if (d == 4) {
        uint32_t v; memcpy(&v, s, 4);
        uint64_t pat = (uint64_t)v | ((uint64_t)v << 32);
        if (len >= 8) {
            uint32_t done = 0;
            do { memcpy(p + done, &pat, 8); done += 8; } while (done + 8 <= len);
            if (done < len) memcpy(p + done, &pat, len - done);
        } else {
            for (uint32_t i = 0; i < len; i++) p[i] = (uint8_t)(pat >> (8 * i));
        }
    } else {
        uint32_t done = d;
        if (done > len) done = len;
        for (uint32_t i = 0; i < done; i++) p[i] = s[i];
        while (done < len) {
            uint32_t chunk = done;
            if (chunk > len - done) chunk = len - done;
            if (chunk >= 8) {
                uint32_t k = 0;
                while (k + 8 <= chunk) { memcpy(p + done + k, p + k, 8); k += 8; }
                if (k < chunk) memcpy(p + done + k, p + k, chunk - k);
            } else {
                for (uint32_t k = 0; k < chunk; k++) p[done + k] = p[k];
            }
            done += chunk;
        }
    }
}

typedef struct {
    uint64_t lbuf;
    uint32_t lnbits;
    const uint8_t *lp;
    const uint8_t *lend;
    uint32_t prev;
} A2LitState;

static __attribute__((noinline)) uint32_t a2_exec_chunk(uint8_t *dst, uint32_t exec_pos, uint32_t ntok,
        const uint64_t *tok_arr, A2LitState *ls, const uint16_t *lit_tab, const uint8_t *lit_ctx_lut, uint32_t usize) {
    uint64_t lbuf = ls->lbuf;
    uint32_t lnbits = ls->lnbits;
    const uint8_t *lp = ls->lp;
    const uint8_t *lend = ls->lend;
    uint32_t prev = ls->prev;
    const uint32_t lit_mask = A2_LIT_SIZE - 1;
#define LREFILL() do { if (lp > lend + 8) lp = lend + 128; uint64_t v_; memcpy(&v_, lp, 8); lbuf |= v_ << lnbits; lp += (63 - lnbits) >> 3; lnbits |= 56; } while (0)
    for (uint32_t i = 0; i < ntok; i++) {
        uint64_t tok = tok_arr[i];
        uint32_t run = (uint32_t)(tok & 0xFFFFFFu);
        uint32_t len = (uint32_t)((tok >> 24) & 0xFFFFu);
        uint32_t src_off = (uint32_t)(tok >> 40);
        __builtin_prefetch(dst + (uint32_t)(tok_arr[i + 3] >> 40));
        if (run) {
            do {
                if (lnbits < 16) LREFILL();
                uint32_t ctx = lit_ctx_lut[prev];
                uint32_t le = lit_tab[(ctx << A2_LIT_BITS) | (uint32_t)(lbuf & lit_mask)];
                uint32_t ll = le & 15;
                lbuf >>= ll; lnbits -= ll;
                uint32_t s = le >> 4;
                dst[exec_pos++] = (uint8_t)s;
                prev = s;
            } while (--run);
        }
        if (len) {
            copy_match(dst, exec_pos, src_off, len, usize);
            exec_pos += len;
            prev = dst[exec_pos - 1];
        }
    }
#undef LREFILL
    ls->lbuf = lbuf;
    ls->lnbits = lnbits;
    ls->lp = lp;
    ls->prev = prev;
    return exec_pos;
}

static size_t decompress_block(const uint8_t *src, size_t csize, uint8_t *dst, size_t usize) {
    if (csize < 12) return (size_t)-1;
    uint32_t nctx_log2 = src[1];
    uint32_t ndctx = src[2];
    uint32_t flags = src[3];
    uint32_t ctx_mode = flags & 3;
    uint32_t dist4 = (flags >> 2) & 1;
    uint32_t lenctx_mode = (flags >> 3) & 3;
    uint32_t runctx_mode = (flags >> 5) & 3;
    if (src[0] != 2 || nctx_log2 > 5 || ndctx < 1 || ndctx > A2_MAX_DCTX ||
        lenctx_mode > 2 || runctx_mode > 2 || dist4) return (size_t)-1;
    uint32_t cmd_size, lit_size;
    memcpy(&cmd_size, src + 4, 4);
    memcpy(&lit_size, src + 8, 4);
    uint32_t nctx = 1u << nctx_log2;
    uint32_t nlenctx = 1u << lenctx_mode;
    uint32_t nrunctx = 1u << runctx_mode;
    uint32_t ndist_syms = dist4 ? A2_DIST_SYMS : A2_DIST_SYMS2;
    const uint8_t *p = src + 12;
    const uint8_t *end = src + csize;

    uint8_t litrun_len[A2_MAX_RUNCTX][A2_LITRUN_SYMS], len_len[A2_MAX_LENCTX][A2_LEN_SYMS];
    uint8_t dist_len[A2_MAX_DCTX][A2_DIST_SYMS];
    uint8_t lit_len[A2_MAX_NCTX][256];
    uint8_t cmap[256];
    uint8_t lit_ctx_lut[256];
    memset(lit_len, 0, sizeof lit_len);
    memset(cmap, 0, sizeof cmap);
    if (ctx_mode == 1) {
        if ((size_t)(end - p) < 64) return (size_t)-1;
        memcpy(cmap, p, 64); p += 64;
        for (int i = 0; i < 64; i++) if (cmap[i] >= nctx) return (size_t)-1;
        for (int b = 0; b < 256; b++) lit_ctx_lut[b] = cmap[b >> 2];
    } else if (ctx_mode == 3) {
        if ((size_t)(end - p) < 256) return (size_t)-1;
        memcpy(cmap, p, 256); p += 256;
        for (int i = 0; i < 256; i++) if (cmap[i] >= nctx) return (size_t)-1;
        for (int b = 0; b < 256; b++) lit_ctx_lut[b] = cmap[b];
    } else if (ctx_mode == 0) {
        uint32_t sh = 6 - nctx_log2;
        for (uint32_t r = 0; r < 64; r++) cmap[r] = (uint8_t)(r >> sh);
        for (int b = 0; b < 256; b++) lit_ctx_lut[b] = cmap[b >> 2];
    } else {
        uint32_t sh = nctx_log2 >= 4 ? 0 : 4 - nctx_log2;
        for (int b = 0; b < 256; b++) {
            uint32_t c = byte_class((uint32_t)b) >> sh;
            if (c >= nctx) c = nctx - 1;
            lit_ctx_lut[b] = (uint8_t)c;
        }
    }
    size_t small_nibbles = (size_t)nrunctx * A2_LITRUN_SYMS + (size_t)nlenctx * A2_LEN_SYMS
                         + (size_t)ndctx * ndist_syms;
    size_t small_bytes = (small_nibbles + 1) / 2;
    if ((size_t)(end - p) < small_bytes) return (size_t)-1;
    size_t ni = 0;
#define GETN() ((ni & 1) ? (uint32_t)(p[ni >> 1] >> 4) : (uint32_t)(p[ni >> 1] & 15u))
    for (uint32_t c = 0; c < nrunctx; c++)
        for (uint32_t i = 0; i < A2_LITRUN_SYMS; i++) { litrun_len[c][i] = (uint8_t)GETN(); ni++; }
    for (uint32_t c = 0; c < nlenctx; c++)
        for (uint32_t i = 0; i < A2_LEN_SYMS; i++) { len_len[c][i] = (uint8_t)GETN(); ni++; }
    for (uint32_t d = 0; d < ndctx; d++)
        for (uint32_t i = 0; i < ndist_syms; i++) { dist_len[d][i] = (uint8_t)GETN(); ni++; }
#undef GETN
    p += small_bytes;
    for (uint32_t c = 0; c < nctx; c++) {
        if ((size_t)(end - p) < 32) return (size_t)-1;
        const uint8_t *bm = p;
        p += 32;
        uint32_t used = 0;
        for (int i = 0; i < 32; i++) used += (uint32_t)__builtin_popcount(bm[i]);
        size_t nb = (used + 1) / 2;
        if ((size_t)(end - p) < nb) return (size_t)-1;
        size_t k = 0;
        for (int i = 0; i < 256; i++) {
            if (!(bm[i >> 3] & (1u << (i & 7)))) continue;
            uint8_t l = (k & 1) ? (uint8_t)(p[k >> 1] >> 4) : (uint8_t)(p[k >> 1] & 15u);
            lit_len[c][i] = l;
            k++;
        }
        p += nb;
    }
    size_t hs = (size_t)(p - src);
    if (hs > csize || (uint64_t)hs + cmd_size + lit_size > csize) return (size_t)-1;

    uint16_t *lt_tab = (uint16_t *)malloc((size_t)nrunctx * A2_SEQ_SIZE * sizeof(uint16_t));
    uint16_t *len_tab = (uint16_t *)malloc((size_t)nlenctx * A2_SEQ_SIZE * sizeof(uint16_t));
    uint16_t *dist_tab = (uint16_t *)malloc((size_t)ndctx * A2_SEQ_SIZE * sizeof(uint16_t));
    uint16_t *lit_tab = (uint16_t *)malloc((size_t)nctx * A2_LIT_SIZE * sizeof(uint16_t));
    uint8_t *cmdbuf = (uint8_t *)malloc((size_t)cmd_size + 2048);
    uint8_t *litbuf = (uint8_t *)malloc((size_t)lit_size + 2048);
    size_t ret = (size_t)-1;
    if (!lt_tab || !len_tab || !dist_tab || !lit_tab || !cmdbuf || !litbuf) goto fail;

    for (uint32_t c = 0; c < nrunctx; c++)
        if (hdec_build(lt_tab + (size_t)c * A2_SEQ_SIZE, 9, litrun_len[c], A2_LITRUN_SYMS)) goto fail;
    for (uint32_t c = 0; c < nlenctx; c++)
        if (hdec_build(len_tab + (size_t)c * A2_SEQ_SIZE, 9, len_len[c], A2_LEN_SYMS)) goto fail;
    for (uint32_t d = 0; d < ndctx; d++)
        if (hdec_build(dist_tab + (size_t)d * A2_SEQ_SIZE, 9, dist_len[d], (int)ndist_syms)) goto fail;
    for (uint32_t c = 0; c < nctx; c++)
        if (hdec_build(lit_tab + (size_t)c * A2_LIT_SIZE, A2_LIT_BITS, lit_len[c], 256)) goto fail;

    memcpy(cmdbuf, src + hs, cmd_size);
    memset(cmdbuf + cmd_size, 0, 2048);
    memcpy(litbuf, src + hs + cmd_size, lit_size);
    memset(litbuf + lit_size, 0, 2048);

    {
        const uint8_t *cp = cmdbuf, *cend = cmdbuf + cmd_size;
        const uint8_t *lp = litbuf, *lend = litbuf + lit_size;
        uint64_t cbuf = 0, lbuf = 0;
        uint32_t cnbits = 0, lnbits = 0;
        {
            uint64_t v;
            memcpy(&v, cp, 8);
            cbuf |= v << cnbits;
            cp += (63 - cnbits) >> 3;
            cnbits |= 56;
            memcpy(&v, lp, 8);
            lbuf |= v << lnbits;
            lp += (63 - lnbits) >> 3;
            lnbits |= 56;
        }
        uint32_t outpos = 0, prev = 0;
        uint32_t reps[4] = { 0, 0, 0, 0 };
        uint32_t rhead = 0;
        uint32_t len_bucket = 0, rep_flag = 0;
        uint8_t ctx_pair[8];
        for (int i = 0; i < 8; i++) {
            uint32_t rf = (uint32_t)i >> 2, lb = (uint32_t)i & 3;
            uint32_t rc = runctx_mode == 0 ? 0u : (runctx_mode == 1 ? rf : lb);
            uint32_t lc = lenctx_mode == 0 ? 0u : (lenctx_mode == 1 ? rf : lb);
            ctx_pair[i] = (uint8_t)(rc | (lc << 4));
        }
        uint8_t lc_bucket[32];
        for (int i = 0; i < 32; i++) lc_bucket[i] = (uint8_t)((i > 2) + (i > 6) + (i > 14));
        const uint32_t seq_mask = A2_SEQ_SIZE - 1;
        uint32_t dist_base_tab[64];
        uint8_t dist_eb_tab[64];
        for (uint32_t s = 0; s < A2_DIST_SYMS2 - 7; s++) {
            uint32_t k = 2 + (s >> 1);
            uint32_t bit = s & 1u;
            dist_base_tab[s] = (2u | bit) << (k - 1);
            dist_eb_tab[s] = (uint8_t)(k - 1);
        }
        uint64_t tok_arr[A2_CHUNK + 4];
        uint32_t tick = 64;
        int done = (usize == 0);
        A2LitState ls = { lbuf, lnbits, lp, lend, prev };
#define CREFILL_FAST() do { uint64_t v_; memcpy(&v_, cp, 8); cbuf |= v_ << cnbits; cp += (63 - cnbits) >> 3; cnbits |= 56; } while (0)
#define CGET(n) ((uint32_t)(cbuf & ((1ull << (n)) - 1ull)))
        while (!done) {
            uint32_t chunk_start = outpos;
            uint32_t ntok = 0;
            while (ntok < A2_CHUNK) {
                uint32_t cp2 = ctx_pair[(rep_flag << 2) | len_bucket];
                uint32_t run_ctx = cp2 & 15;
                uint32_t len_ctx = cp2 >> 4;
                CREFILL_FAST();
                uint32_t e = lt_tab[(run_ctx << 9) | (uint32_t)(cbuf & seq_mask)];
                uint32_t l = e & 15;
                cbuf >>= l; cnbits -= l;
                uint32_t sym = e >> 4;
                uint32_t run;
                if (sym < 15) run = sym;
                else if (sym == 15) { run = 15 + CGET(8); cbuf >>= 8; cnbits -= 8; }
                else if (sym == 16) { run = 271 + CGET(16); cbuf >>= 16; cnbits -= 16; }
                else { run = 65807 + CGET(24); cbuf >>= 24; cnbits -= 24; }
                uint32_t rem = (uint32_t)usize - outpos;
                if (run > rem) goto fail_loop;
                if (run == rem) {
                    tok_arr[ntok++] = (uint64_t)run;
                    outpos += run;
                    done = 1;
                    break;
                }
                uint32_t e2 = len_tab[(len_ctx << 9) | (uint32_t)(cbuf & seq_mask)];
                uint32_t l2 = e2 & 15;
                cbuf >>= l2; cnbits -= l2;
                uint32_t lc = e2 >> 4;
                uint32_t len;
                if (lc < 16) len = lc + 2;
                else {
                    uint32_t s = lc - 16;
                    int k = 4 + (int)(s >> 1);
                    uint32_t bit = s & 1u;
                    uint32_t eb = (uint32_t)(k - 1);
                    uint32_t extra = CGET(eb);
                    cbuf >>= eb; cnbits -= eb;
                    len = 2 + ((2u | bit) << (k - 1)) + extra;
                }
                if (len > rem - run) goto fail_loop;
                if (cnbits < 32) CREFILL_FAST();
                uint32_t dc = (len - 2) >> 3;
                if (dc >= ndctx) dc = ndctx - 1;
                uint32_t e3 = dist_tab[(dc << 9) | (uint32_t)(cbuf & seq_mask)];
                uint32_t l3 = e3 & 15;
                cbuf >>= l3; cnbits -= l3;
                uint32_t dsym = e3 >> 4;
                uint32_t d;
                if (dsym >= 7) {
                    uint32_t slot = dsym - 7;
                    uint32_t eb = dist_eb_tab[slot];
                    uint32_t extra = CGET(eb);
                    cbuf >>= eb; cnbits -= eb;
                    d = dist_base_tab[slot] + extra;
                    rhead = (rhead - 1) & 3;
                    reps[rhead] = d;
                    rep_flag = 0;
                } else if (dsym >= 4) {
                    d = dsym - 3;
                    rhead = (rhead - 1) & 3;
                    reps[rhead] = d;
                    rep_flag = 0;
                } else {
                    uint32_t idx = (rhead + dsym) & 3;
                    d = reps[idx];
                    while (idx != rhead) {
                        reps[idx] = reps[(idx - 1) & 3];
                        idx = (idx - 1) & 3;
                    }
                    reps[rhead] = d;
                    if (d == 0) goto fail_loop;
                    rep_flag = 1;
                }
                if (d > outpos + run) goto fail_loop;
                uint32_t src_off = outpos + run - d;
                tok_arr[ntok++] = (uint64_t)run | ((uint64_t)len << 24) | ((uint64_t)src_off << 40);
                outpos += run + len;
                len_bucket = lc_bucket[lc];
                if (--tick == 0) {
                    tick = 64;
                    if (cp > cend + 64) goto fail_loop;
                }
                if (outpos == usize) { done = 1; break; }
            }
            tok_arr[ntok] = 0;
            tok_arr[ntok + 1] = 0;
            tok_arr[ntok + 2] = 0;
            a2_exec_chunk(dst, chunk_start, ntok, tok_arr, &ls, lit_tab, lit_ctx_lut, (uint32_t)usize);
            lp = ls.lp; lnbits = ls.lnbits; lbuf = ls.lbuf; prev = ls.prev;
            if (lp > lend + 64) goto fail_loop;
        }
        if (cp - cend > (ptrdiff_t)(cnbits >> 3)) goto fail_loop;
        if (lp - lend > (ptrdiff_t)(lnbits >> 3)) goto fail_loop;
        ret = usize;
    }
fail_loop:
fail:
    free(lt_tab); free(len_tab); free(dist_tab); free(lit_tab);
    free(cmdbuf); free(litbuf);
    return ret;
}

size_t aurora2_decompress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    if (n < 16) return (size_t)-1;
    uint32_t magic, orig, block, nblocks;
    memcpy(&magic, src, 4);
    memcpy(&orig, src + 4, 4);
    memcpy(&block, src + 8, 4);
    memcpy(&nblocks, src + 12, 4);
    if (magic != A2_MAGIC) return (size_t)-1;
    if (block == 0 || block > (8u << 20)) return (size_t)-1;
    if (orig > cap) return (size_t)-1;
    uint64_t want = ((uint64_t)orig + block - 1) / block;
    if (nblocks != want) return (size_t)-1;
    size_t pos = 16, off = 0;
    for (uint32_t b = 0; b < nblocks; b++) {
        if (pos + 8 > n) return (size_t)-1;
        uint32_t csize, usize;
        memcpy(&csize, src + pos, 4);
        memcpy(&usize, src + pos + 4, 4);
        pos += 8;
        if (usize == 0 || usize > block) return (size_t)-1;
        if (off + usize > orig) return (size_t)-1;
        if (csize == 0) {
            if (pos + usize > n) return (size_t)-1;
            memcpy(dst + off, src + pos, usize);
            pos += usize;
        } else {
            if (csize > n - pos) return (size_t)-1;
            size_t got = decompress_block(src + pos, csize, dst + off, usize);
            if (got != usize) return (size_t)-1;
            pos += csize;
        }
        off += usize;
    }
    if (off != orig) return (size_t)-1;
    return orig;
}
