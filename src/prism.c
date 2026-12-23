/* Prism: reversible structured-data transforms (profile 35).
 *
 * The transform parses line-oriented structured text (CSV, key=value logs,
 * JSONL) into a columnar byte stream: records are grouped into shapes,
 * constant fields are folded into the shape skeleton, variable key=value
 * keys share one key column per shape, and each column is encoded with the
 * smallest of several reversible codecs (text, dictionary, hex, numeric
 * with delta/varint/byte-plane/bitpack/decimal-digit encodings, common
 * prefix/suffix + numeric, constant, and ranked key permutations).
 *
 * The output is a self-describing PZ2 stream; the CLI compresses it with
 * the NCI_SG backend and stores the backend payload inside profile 35.
 * Every transform is byte-exact reversible; malformed input is rejected
 * with bounds checks and never crashes. */
#include "prism.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Growable byte buffer                                                */
/* ------------------------------------------------------------------ */
typedef struct {
    uint8_t *data;
    size_t len, cap;
} Buf;

static void buf_init(Buf *b) { b->data = NULL; b->len = b->cap = 0; }
static void buf_free(Buf *b) { free(b->data); b->data = NULL; b->len = b->cap = 0; }

static int buf_reserve(Buf *b, size_t extra) {
    if (extra > SIZE_MAX - b->len) return -1;
    size_t need = b->len + extra;
    if (need <= b->cap) return 0;
    size_t cap = b->cap ? b->cap : 64;
    while (cap < need) {
        if (cap > SIZE_MAX / 2) { cap = need; break; }
        cap *= 2;
    }
    uint8_t *p = realloc(b->data, cap);
    if (!p) return -1;
    b->data = p;
    b->cap = cap;
    return 0;
}

static int buf_put(Buf *b, uint8_t c) {
    if (buf_reserve(b, 1)) return -1;
    b->data[b->len++] = c;
    return 0;
}

static int buf_append(Buf *b, const uint8_t *p, size_t n) {
    if (n == 0) return 0;
    if (buf_reserve(b, n)) return -1;
    memcpy(b->data + b->len, p, n);
    b->len += n;
    return 0;
}

static int buf_put_varint(Buf *b, uint64_t v) {
    uint8_t tmp[10];
    size_t n = 0;
    while (v >= 0x80) {
        tmp[n++] = (uint8_t)((v & 0x7f) | 0x80);
        v >>= 7;
    }
    tmp[n++] = (uint8_t)v;
    return buf_append(b, tmp, n);
}

static int buf_put_bytes(Buf *b, const uint8_t *p, size_t n) {
    if (buf_put_varint(b, n)) return -1;
    return buf_append(b, p, n);
}

/* Bounds-checked reader over a byte range. */
typedef struct {
    const uint8_t *p;
    size_t len, pos;
    int err;
} Rd;

static void rd_init(Rd *r, const uint8_t *p, size_t len) {
    r->p = p; r->len = len; r->pos = 0; r->err = 0;
}

static uint8_t rd_u8(Rd *r) {
    if (r->pos >= r->len) { r->err = 1; return 0; }
    return r->p[r->pos++];
}

static int rd_varint(Rd *r, uint64_t *out) {
    uint64_t x = 0;
    unsigned shift = 0;
    for (int i = 0; i < 10; i++) {
        if (r->pos >= r->len) { r->err = 1; return -1; }
        uint8_t b = r->p[r->pos++];
        if (shift >= 64 || (shift == 63 && (b & 0x7e))) { r->err = 1; return -1; }
        x |= (uint64_t)(b & 0x7f) << shift;
        if (!(b & 0x80)) { *out = x; return 0; }
        shift += 7;
    }
    r->err = 1;
    return -1;
}

static int rd_bytes(Rd *r, const uint8_t **p, size_t *n) {
    uint64_t v;
    if (rd_varint(r, &v)) return -1;
    if (v > r->len - r->pos) { r->err = 1; return -1; }
    *p = r->p + r->pos;
    *n = (size_t)v;
    r->pos += (size_t)v;
    return 0;
}

static uint64_t zz_enc(int64_t v) {
    return v >= 0 ? ((uint64_t)v << 1) : (((uint64_t)(-(v + 1)) << 1) | 1);
}

static int64_t zz_dec(uint64_t v) {
    return (v & 1) ? -(int64_t)(v >> 1) - 1 : (int64_t)(v >> 1);
}

/* ------------------------------------------------------------------ */
/* Fixed-point log2 and KT adaptive order-0 code length (Q12 bits)     */
/* ------------------------------------------------------------------ */
static const uint16_t log2_q12[128] = {
       0,   46,   92,  137,  182,  226,  271,  315,
     358,  402,  445,  487,  530,  572,  613,  655,
     696,  737,  778,  818,  858,  898,  937,  977,
    1016, 1054, 1093, 1131, 1169, 1207, 1244, 1282,
    1319, 1355, 1392, 1428, 1465, 1500, 1536, 1572,
    1607, 1642, 1677, 1712, 1746, 1780, 1814, 1848,
    1882, 1915, 1949, 1982, 2015, 2047, 2080, 2112,
    2145, 2177, 2208, 2240, 2272, 2303, 2334, 2365,
    2396, 2427, 2457, 2488, 2518, 2548, 2578, 2608,
    2637, 2667, 2696, 2725, 2754, 2783, 2812, 2841,
    2869, 2897, 2926, 2954, 2982, 3009, 3037, 3065,
    3092, 3119, 3146, 3174, 3200, 3227, 3254, 3280,
    3307, 3333, 3359, 3386, 3412, 3437, 3463, 3489,
    3514, 3540, 3565, 3590, 3615, 3640, 3665, 3690,
    3715, 3739, 3764, 3788, 3812, 3836, 3861, 3885,
    3908, 3932, 3956, 3979, 4003, 4026, 4050, 4073,
};

static uint64_t ilog2_q12(uint64_t x) {
    if (x == 0) return 0;
    unsigned e = 63u - (unsigned)__builtin_clzll(x);
    unsigned m = (unsigned)((x << (63 - e)) >> 56);
    return ((uint64_t)e << 12) + log2_q12[m - 128];
}

/* KT adaptive order-0 code length in Q12 bits. */
static uint64_t est_bits_q12(const uint8_t *p, size_t n) {
    if (n == 0) return 0;
    uint32_t cnt[256];
    memset(cnt, 0, sizeof(cnt));
    uint64_t total = 0, bits = 0;
    for (size_t i = 0; i < n; i++) {
        uint8_t b = p[i];
        bits += ilog2_q12(2 * (total + 128)) - ilog2_q12(2 * (uint64_t)cnt[b] + 1);
        cnt[b]++;
        total++;
    }
    return bits;
}

/* ------------------------------------------------------------------ */
/* Slices, vectors, string interning                                   */
/* ------------------------------------------------------------------ */
typedef struct {
    const uint8_t *p;
    size_t n;
} Slice;

typedef struct {
    Slice *v;
    size_t n, cap;
} SliceVec;

static void sv_init(SliceVec *sv) { sv->v = NULL; sv->n = sv->cap = 0; }
static void sv_free(SliceVec *sv) { free(sv->v); sv->v = NULL; sv->n = sv->cap = 0; }

static int sv_push(SliceVec *sv, Slice s) {
    if (sv->n == sv->cap) {
        size_t cap = sv->cap ? sv->cap * 2 : 16;
        Slice *p = realloc(sv->v, cap * sizeof(Slice));
        if (!p) return -1;
        sv->v = p;
        sv->cap = cap;
    }
    sv->v[sv->n++] = s;
    return 0;
}

typedef struct {
    uint8_t **p;
    size_t *n;
    size_t count, cap;
    uint32_t *ht;
    size_t hcap;
} StrTable;

static void st_init(StrTable *t) {
    t->p = NULL; t->n = NULL; t->count = t->cap = 0;
    t->ht = NULL; t->hcap = 0;
}
static void st_free(StrTable *t) {
    for (size_t i = 0; i < t->count; i++) free(t->p[i]);
    free(t->p); free(t->n); free(t->ht);
    t->p = NULL; t->n = NULL; t->count = t->cap = 0;
    t->ht = NULL; t->hcap = 0;
}

static uint32_t st_hash(const uint8_t *p, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
    return h;
}

static int st_rehash(StrTable *t, size_t hcap) {
    uint32_t *ht = calloc(hcap, sizeof(uint32_t));
    if (!ht) return -1;
    for (size_t i = 0; i < t->count; i++) {
        uint32_t h = st_hash(t->p[i], t->n[i]);
        size_t j = h & (hcap - 1);
        while (ht[j]) j = (j + 1) & (hcap - 1);
        ht[j] = (uint32_t)(i + 1);
    }
    free(t->ht);
    t->ht = ht;
    t->hcap = hcap;
    return 0;
}

static int st_intern(StrTable *t, const uint8_t *p, size_t n, uint32_t *id) {
    if (t->hcap) {
        uint32_t h = st_hash(p, n);
        size_t j = h & (t->hcap - 1);
        while (t->ht[j]) {
            uint32_t idx = t->ht[j] - 1;
            if (t->n[idx] == n && (n == 0 || memcmp(t->p[idx], p, n) == 0)) {
                *id = idx;
                return 0;
            }
            j = (j + 1) & (t->hcap - 1);
        }
    }
    if (t->count >= 65536) return -1;
    if (t->count == t->cap) {
        size_t cap = t->cap ? t->cap * 2 : 32;
        uint8_t **np = realloc(t->p, cap * sizeof(uint8_t *));
        if (!np) return -1;
        t->p = np;
        size_t *nn = realloc(t->n, cap * sizeof(size_t));
        if (!nn) return -1;
        t->n = nn;
        t->cap = cap;
    }
    if (t->count * 2 >= t->hcap) {
        size_t hcap = t->hcap ? t->hcap * 2 : 64;
        if (st_rehash(t, hcap)) return -1;
    }
    uint8_t *copy = malloc(n ? n : 1);
    if (!copy) return -1;
    if (n) memcpy(copy, p, n);
    t->p[t->count] = copy;
    t->n[t->count] = n;
    uint32_t h = st_hash(copy, n);
    size_t j = h & (t->hcap - 1);
    while (t->ht[j]) j = (j + 1) & (t->hcap - 1);
    t->ht[j] = (uint32_t)(t->count + 1);
    *id = (uint32_t)t->count;
    t->count++;
    return 0;
}

/* ------------------------------------------------------------------ */
/* Numeric parsing / rendering                                         */
/* ------------------------------------------------------------------ */
#define NUM_MODE_DEC 0
#define NUM_MODE_ZPAD 1

typedef struct {
    int mode;
    int S;
    int width;
    int has_decs;
    uint8_t *decs;      /* n bytes if has_decs */
    int64_t *mants;     /* n */
    size_t n;
} NumInfo;

static void num_info_free(NumInfo *ni) {
    free(ni->decs);
    free(ni->mants);
    ni->decs = NULL;
    ni->mants = NULL;
}

static int is_digit(uint8_t c) { return c >= '0' && c <= '9'; }

/* Parse canonical decimal or fixed-width zero-padded integer. */
static int parse_num(const SliceVec *vals, NumInfo *out) {
    memset(out, 0, sizeof(*out));
    size_t n = vals->n;
    if (n == 0) return -1;
    /* zero-padded fixed-width integers? */
    int all_int = 1, same_width = 1, has_lead0 = 0;
    size_t width = 0;
    for (size_t i = 0; i < n; i++) {
        const uint8_t *p = vals->v[i].p;
        size_t len = vals->v[i].n;
        size_t j = 0;
        if (j < len && p[j] == '-') j++;
        if (j >= len) { all_int = 0; break; }
        for (size_t k = j; k < len; k++) if (!is_digit(p[k])) { all_int = 0; break; }
        if (!all_int) break;
        size_t w = len - j;
        if (i == 0) width = w;
        else if (w != width) same_width = 0;
        if (w > 1 && p[j] == '0') has_lead0 = 1;
    }
    if (all_int && same_width && has_lead0 && width <= 18) {
        out->mode = NUM_MODE_ZPAD;
        out->S = 0;
        out->width = (int)width;
        out->mants = malloc(n * sizeof(int64_t));
        if (!out->mants) return -1;
        for (size_t i = 0; i < n; i++) {
            const uint8_t *p = vals->v[i].p;
            size_t len = vals->v[i].n;
            int neg = 0;
            size_t j = 0;
            if (p[j] == '-') { neg = 1; j++; }
            uint64_t m = 0;
            for (; j < len; j++) {
                m = m * 10 + (uint64_t)(p[j] - '0');
                if (m > (uint64_t)INT64_MAX) { num_info_free(out); return -1; }
            }
            int64_t v = neg ? -(int64_t)m : (int64_t)m;
            /* verify render */
            char tmp[32];
            int tl = 0;
            if (v < 0) tmp[tl++] = '-';
            uint64_t a = v < 0 ? (uint64_t)(-(v + 1)) + 1 : (uint64_t)v;
            char digits[24];
            int dl = 0;
            do { digits[dl++] = (char)('0' + (a % 10)); a /= 10; } while (a);
            while (dl < (int)width) digits[dl++] = '0';
            for (int k = dl - 1; k >= 0; k--) tmp[tl++] = digits[k];
            if ((size_t)tl != len || memcmp(tmp, p, len) != 0) {
                num_info_free(out);
                return -1;
            }
            out->mants[i] = v;
        }
        out->n = n;
        return 0;
    }
    /* canonical decimals */
    int S = 0;
    int64_t *mants = malloc(n * sizeof(int64_t));
    uint8_t *decs = malloc(n);
    if (!mants || !decs) { free(mants); free(decs); return -1; }
    for (size_t i = 0; i < n; i++) {
        const uint8_t *p = vals->v[i].p;
        size_t len = vals->v[i].n;
        size_t j = 0;
        int neg = 0;
        if (j < len && p[j] == '-') { neg = 1; j++; }
        if (j >= len) goto fail;
        /* integer part: 0 or [1-9][0-9]* */
        size_t ip_start = j;
        if (p[j] == '0') {
            j++;
            if (j < len && is_digit(p[j])) goto fail;
        } else if (p[j] >= '1' && p[j] <= '9') {
            while (j < len && is_digit(p[j])) j++;
        } else goto fail;
        size_t ip_end = j;
        int d = 0;
        size_t fp_start = j;
        if (j < len && p[j] == '.') {
            j++;
            fp_start = j;
            while (j < len && is_digit(p[j])) j++;
            d = (int)(j - fp_start);
            if (d == 0) goto fail;
        }
        if (j != len) goto fail;
        if (d > 9) goto fail;
        uint64_t m = 0;
        for (size_t k = ip_start; k < ip_end; k++) {
            m = m * 10 + (uint64_t)(p[k] - '0');
            if (m > (uint64_t)INT64_MAX / 10) goto fail;
        }
        for (size_t k = fp_start; k < fp_start + (size_t)d; k++) {
            m = m * 10 + (uint64_t)(p[k] - '0');
            if (m > (uint64_t)INT64_MAX / 10) goto fail;
        }
        if (m > (uint64_t)INT64_MAX) goto fail;
        int64_t v = neg ? -(int64_t)m : (int64_t)m;
        mants[i] = v;
        decs[i] = (uint8_t)d;
        if (d > S) S = d;
    }
    /* scale to common S and verify render */
    for (size_t i = 0; i < n; i++) {
        int d = decs[i];
        int64_t m = mants[i];
        for (int k = d; k < S; k++) {
            if (m > INT64_MAX / 10 || m < INT64_MIN / 10) goto fail;
            m *= 10;
        }
        mants[i] = m;
        /* verify render of original (m / 10^(S-d), d) */
        int64_t orig = m;
        for (int k = d; k < S; k++) orig /= 10;
        char tmp[64];
        int tl = 0;
        if (orig < 0) tmp[tl++] = '-';
        uint64_t a = orig < 0 ? (uint64_t)(-(orig + 1)) + 1 : (uint64_t)orig;
        uint64_t pw = 1;
        for (int k = 0; k < d; k++) pw *= 10;
        uint64_t q = a / pw, r = a % pw;
        char digits[32];
        int dl = 0;
        do { digits[dl++] = (char)('0' + (q % 10)); q /= 10; } while (q);
        for (int k = dl - 1; k >= 0; k--) tmp[tl++] = digits[k];
        if (d > 0) {
            tmp[tl++] = '.';
            char fd[16];
            for (int k = d - 1; k >= 0; k--) { fd[k] = (char)('0' + (r % 10)); r /= 10; }
            for (int k = 0; k < d; k++) tmp[tl++] = fd[k];
        }
        if ((size_t)tl != vals->v[i].n || memcmp(tmp, vals->v[i].p, vals->v[i].n) != 0)
            goto fail;
    }
    int constd = 1;
    for (size_t i = 1; i < n; i++) if (decs[i] != decs[0]) { constd = 0; break; }
    out->mode = NUM_MODE_DEC;
    out->S = S;
    out->width = 0;
    out->has_decs = constd ? 0 : 1;
    out->decs = constd ? NULL : decs;
    if (constd) free(decs);
    out->mants = mants;
    out->n = n;
    return 0;
fail:
    free(mants);
    free(decs);
    return -1;
}

static int render_num(int64_t mant, int mode, int S, int width, int d, Buf *out) {
    (void)S;
    char tmp[64];
    int tl = 0;
    if (mant < 0) tmp[tl++] = '-';
    uint64_t a = mant < 0 ? (uint64_t)(-(mant + 1)) + 1 : (uint64_t)mant;
    if (mode == NUM_MODE_ZPAD) {
        char digits[32];
        int dl = 0;
        do { digits[dl++] = (char)('0' + (a % 10)); a /= 10; } while (a);
        while (dl < width) digits[dl++] = '0';
        for (int k = dl - 1; k >= 0; k--) tmp[tl++] = digits[k];
    } else {
        uint64_t pw = 1;
        for (int k = 0; k < d; k++) pw *= 10;
        uint64_t q = a / pw, r = a % pw;
        char digits[32];
        int dl = 0;
        do { digits[dl++] = (char)('0' + (q % 10)); q /= 10; } while (q);
        for (int k = dl - 1; k >= 0; k--) tmp[tl++] = digits[k];
        if (d > 0) {
            tmp[tl++] = '.';
            char fd[16];
            for (int k = d - 1; k >= 0; k--) { fd[k] = (char)('0' + (r % 10)); r /= 10; }
            for (int k = 0; k < d; k++) tmp[tl++] = fd[k];
        }
    }
    return buf_append(out, (const uint8_t *)tmp, (size_t)tl);
}

/* ------------------------------------------------------------------ */
/* Bit packing (LSB-first, matching the prototype)                     */
/* ------------------------------------------------------------------ */
static void pack_bits(Buf *out, const uint64_t *vals, size_t n, unsigned width) {
    if (width > 56) {
        /* Wide values cannot share the 64-bit accumulator safely: store
         * each value as 8 little-endian bytes (decoder mirrors this). */
        for (size_t i = 0; i < n; i++)
            for (unsigned b = 0; b < 8; b++)
                buf_put(out, (uint8_t)(vals[i] >> (8 * b)));
        return;
    }
    uint64_t acc = 0;
    unsigned nb = 0;
    for (size_t i = 0; i < n; i++) {
        acc |= vals[i] << nb;
        nb += width;
        while (nb >= 8) {
            buf_put(out, (uint8_t)(acc & 0xff));
            acc >>= 8;
            nb -= 8;
        }
    }
    if (nb) buf_put(out, (uint8_t)(acc & 0xff));
}

static int unpack_bits(Rd *r, uint64_t *out, size_t n, unsigned width) {
    if (width > 56) {
        for (size_t i = 0; i < n; i++) {
            uint64_t v = 0;
            for (unsigned b = 0; b < 8; b++) {
                if (r->pos >= r->len) { r->err = 1; return -1; }
                v |= (uint64_t)r->p[r->pos++] << (8 * b);
            }
            out[i] = v;
        }
        return 0;
    }
    uint64_t acc = 0;
    unsigned nb = 0;
    uint64_t mask = width ? ((1ULL << width) - 1) : 0;
    for (size_t i = 0; i < n; i++) {
        while (nb < width) {
            if (r->pos >= r->len) { r->err = 1; return -1; }
            acc |= (uint64_t)r->p[r->pos++] << nb;
            nb += 8;
        }
        out[i] = acc & mask;
        acc >>= width;
        nb -= width;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Numeric column codec                                                */
/* ------------------------------------------------------------------ */
#define PRED_RAW 0
#define PRED_DELTA 1
#define PRED_DELTA2 2
#define ENC_VARINT 0
#define ENC_PLANES 1
#define ENC_BITPACK 2
#define ENC_CONST 3
#define ENC_DIGITS 4

typedef struct {
    Buf blob;
    uint64_t est;   /* Q12 bits */
} ColCand;

static int num_encode(const SliceVec *vals, Buf *out, uint64_t *est_out) {
    NumInfo ni;
    if (parse_num(vals, &ni)) return -1;
    size_t n = ni.n;
    int64_t *zs = malloc((n ? n : 1) * sizeof(int64_t));
    int64_t *head = malloc(3 * sizeof(int64_t));
    uint64_t *us = malloc((n ? n : 1) * sizeof(uint64_t));
    if (!zs || !head || !us) { free(zs); free(head); free(us); num_info_free(&ni); return -1; }
    int have_best = 0;
    uint64_t best_est = 0;
    Buf best;
    buf_init(&best);
    for (int pred = PRED_RAW; pred <= PRED_DELTA2; pred++) {
        if (pred == PRED_DELTA2 && n < 3) continue;
        size_t nhead = 0, m = 0;
        if (pred == PRED_RAW) {
            nhead = 0;
            m = n;
            for (size_t i = 0; i < n; i++) zs[i] = ni.mants[i];
        } else if (pred == PRED_DELTA) {
            nhead = n ? 1 : 0;
            if (n) head[0] = ni.mants[0];
            m = n - nhead;
            for (size_t i = 0; i < m; i++) zs[i] = ni.mants[i + 1] - ni.mants[i];
        } else {
            nhead = n < 2 ? n : 2;
            for (size_t i = 0; i < nhead; i++) head[i] = ni.mants[i];
            m = n - nhead;
            for (size_t i = 0; i < m; i++) {
                int64_t d = ni.mants[i + 2] - ni.mants[i + 1];
                int64_t dp = ni.mants[i + 1] - ni.mants[i];
                zs[i] = d - dp;
            }
        }
        int64_t base = 0;
        if (m) {
            base = zs[0];
            for (size_t i = 1; i < m; i++) if (zs[i] < base) base = zs[i];
        }
        uint64_t mx = 0;
        for (size_t i = 0; i < m; i++) {
            us[i] = (uint64_t)(zs[i] - base);
            if (us[i] > mx) mx = us[i];
        }
        /* header builder */
        Buf hdr;
        buf_init(&hdr);
        buf_put(&hdr, (uint8_t)ni.mode);
        buf_put(&hdr, (uint8_t)ni.S);
        buf_put(&hdr, (uint8_t)ni.width);
        buf_put(&hdr, (uint8_t)ni.has_decs);
        buf_put(&hdr, (uint8_t)pred);
        if (mx == 0) {
            buf_put(&hdr, ENC_CONST);
            buf_put_varint(&hdr, n);
            if (ni.has_decs) buf_append(&hdr, ni.decs, n);
            buf_put_varint(&hdr, nhead);
            for (size_t i = 0; i < nhead; i++) buf_put_varint(&hdr, zz_enc(head[i]));
            buf_put_varint(&hdr, zz_enc(base));
            uint64_t e = est_bits_q12(hdr.data, hdr.len) + (uint64_t)32 * 4096;
            if (!have_best || e < best_est) {
                buf_free(&best);
                best = hdr;
                best_est = e;
                have_best = 1;
            } else buf_free(&hdr);
            continue;
        }
        /* candidate data buffers */
        Buf vb, planes, packed, digits;
        buf_init(&vb); buf_init(&planes); buf_init(&packed); buf_init(&digits);
        for (size_t i = 0; i < m; i++) buf_put_varint(&vb, zz_enc(zs[i]));
        unsigned W = 0;
        { uint64_t t = mx; while (t) { W++; t >>= 8; } }
        for (unsigned pl = 0; pl < W; pl++) {
            unsigned sh = 8 * pl;
            for (size_t i = 0; i < m; i++) buf_put(&planes, (uint8_t)((us[i] >> sh) & 0xff));
        }
        unsigned w = 0;
        { uint64_t t = mx; while (t) { w++; t >>= 1; } }
        pack_bits(&packed, us, m, w);
        /* decimal digits, most significant first */
        int ndig = 0;
        { uint64_t t = mx; do { ndig++; t /= 10; } while (t); }
        uint8_t dflags[24];
        Buf dplanes;
        buf_init(&dplanes);
        uint64_t dest = 0;
        for (int di = 0; di < ndig; di++) {
            uint64_t pw = 1;
            for (int k = 0; k < ndig - 1 - di; k++) pw *= 10;
            int any = 0;
            Buf pl;
            buf_init(&pl);
            for (size_t i = 0; i < m; i++) {
                uint8_t d = (uint8_t)((us[i] / pw) % 10);
                if (d) any = 1;
                buf_put(&pl, d);
            }
            if (any) {
                dflags[di] = 1;
                buf_append(&dplanes, pl.data, pl.len);
                dest += est_bits_q12(pl.data, pl.len);
            } else dflags[di] = 0;
            buf_free(&pl);
        }
        buf_put(&digits, (uint8_t)ndig);
        buf_append(&digits, dflags, (size_t)ndig);
        buf_append(&digits, dplanes.data, dplanes.len);
        buf_free(&dplanes);
        /* evaluate candidates */
        struct { int enc; Buf *data; uint64_t est; } cands[4];
        cands[0].enc = ENC_VARINT; cands[0].data = &vb;
        cands[0].est = est_bits_q12(vb.data, vb.len);
        cands[1].enc = ENC_PLANES; cands[1].data = &planes;
        cands[1].est = 0;
        for (unsigned pl = 0; pl < W; pl++)
            cands[1].est += est_bits_q12(planes.data + (size_t)pl * m, m);
        cands[2].enc = ENC_BITPACK; cands[2].data = &packed;
        cands[2].est = (uint64_t)packed.len * 8 * 4096;
        cands[3].enc = ENC_DIGITS; cands[3].data = &digits;
        cands[3].est = ndig <= 19 ? dest : ((uint64_t)1 << 62);
        for (int ci = 0; ci < 4; ci++) {
            Buf body;
            buf_init(&body);
            buf_put(&body, (uint8_t)ni.mode);
            buf_put(&body, (uint8_t)ni.S);
            buf_put(&body, (uint8_t)ni.width);
            buf_put(&body, (uint8_t)ni.has_decs);
            buf_put(&body, (uint8_t)pred);
            buf_put(&body, (uint8_t)cands[ci].enc);
            buf_put_varint(&body, n);
            if (ni.has_decs) buf_append(&body, ni.decs, n);
            buf_put_varint(&body, nhead);
            for (size_t i = 0; i < nhead; i++) buf_put_varint(&body, zz_enc(head[i]));
            buf_put_varint(&body, zz_enc(base));
            buf_put_varint(&body, mx);
            if (cands[ci].enc == ENC_PLANES) buf_put(&body, (uint8_t)W);
            else if (cands[ci].enc == ENC_BITPACK) buf_put(&body, (uint8_t)w);
            uint64_t hdr_est = est_bits_q12(body.data, body.len);
            buf_append(&body, cands[ci].data->data, cands[ci].data->len);
            uint64_t e = cands[ci].est + hdr_est + (uint64_t)32 * 4096;
            if (!have_best || e < best_est) {
                buf_free(&best);
                best = body;
                best_est = e;
                have_best = 1;
            } else buf_free(&body);
        }
        buf_free(&vb); buf_free(&planes); buf_free(&packed); buf_free(&digits);
    }
    free(zs); free(head); free(us);
    num_info_free(&ni);
    if (!have_best) { buf_free(&best); return -1; }
    int rc = buf_append(out, best.data, best.len);
    buf_free(&best);
    if (rc) return -1;
    *est_out = best_est;
    return 0;
}

/* Decode a numeric column body into rendered values appended to out_vals
 * (each value is appended to arena and recorded in offs/lens). */
typedef struct {
    Buf arena;
    uint32_t *off;
    uint32_t *len;
    size_t n, cap;
} DCol;

static void dcol_init(DCol *c) {
    buf_init(&c->arena);
    c->off = NULL; c->len = NULL; c->n = c->cap = 0;
}
static void dcol_free(DCol *c) {
    buf_free(&c->arena);
    free(c->off); free(c->len);
    c->off = NULL; c->len = NULL; c->n = c->cap = 0;
}
static int dcol_push(DCol *c, const uint8_t *p, size_t n) {
    if (c->n == c->cap) {
        size_t cap = c->cap ? c->cap * 2 : 16;
        uint32_t *no = realloc(c->off, cap * sizeof(uint32_t));
        if (!no) return -1;
        c->off = no;
        uint32_t *nl = realloc(c->len, cap * sizeof(uint32_t));
        if (!nl) return -1;
        c->len = nl;
        c->cap = cap;
    }
    if (c->arena.len + n > UINT32_MAX) return -1;
    uint32_t off = (uint32_t)c->arena.len;
    if (buf_append(&c->arena, p, n)) return -1;
    c->off[c->n] = off;
    c->len[c->n] = (uint32_t)n;
    c->n++;
    return 0;
}

/* Push a copy of bytes already in the column arena (safe across realloc). */
static int dcol_push_arena(DCol *c, uint32_t off, uint32_t len) {
    if (c->n == c->cap) {
        size_t cap = c->cap ? c->cap * 2 : 16;
        uint32_t *no = realloc(c->off, cap * sizeof(uint32_t));
        if (!no) return -1;
        c->off = no;
        uint32_t *nl = realloc(c->len, cap * sizeof(uint32_t));
        if (!nl) return -1;
        c->len = nl;
        c->cap = cap;
    }
    if (c->arena.len + len > UINT32_MAX) return -1;
    if (buf_reserve(&c->arena, len)) return -1;
    const uint8_t *src = c->arena.data + off;
    uint32_t newoff = (uint32_t)c->arena.len;
    memmove(c->arena.data + newoff, src, len);
    c->arena.len += len;
    c->off[c->n] = newoff;
    c->len[c->n] = len;
    c->n++;
    return 0;
}

static int num_decode(Rd *r, DCol *out, size_t budget) {
    uint8_t mode = rd_u8(r);
    uint8_t S = rd_u8(r);
    uint8_t width = rd_u8(r);
    uint8_t has_decs = rd_u8(r);
    uint8_t pred = rd_u8(r);
    uint8_t enc = rd_u8(r);
    if (r->err || mode > 1 || S > 9 || pred > 2 || enc > 4) { r->err = 1; return -1; }
    if (mode == NUM_MODE_ZPAD && (width == 0 || width > 32)) { r->err = 1; return -1; }
    if (mode == NUM_MODE_DEC && width != 0) { r->err = 1; return -1; }
    uint64_t n64;
    if (rd_varint(r, &n64)) return -1;
    if (n64 > (uint64_t)1 << 32 || n64 > budget) { r->err = 1; return -1; }
    size_t n = (size_t)n64;
    const uint8_t *decs = NULL;
    if (has_decs) {
        if (n > r->len - r->pos) { r->err = 1; return -1; }
        decs = r->p + r->pos;
        r->pos += n;
    }
    uint64_t nh64;
    if (rd_varint(r, &nh64)) return -1;
    if (nh64 > 2 || nh64 > n) { r->err = 1; return -1; }
    size_t nhead = (size_t)nh64;
    if (pred == PRED_RAW && nhead != 0) { r->err = 1; return -1; }
    if (pred == PRED_DELTA && nhead != (n ? 1 : 0)) { r->err = 1; return -1; }
    if (pred == PRED_DELTA2 && nhead != 2) { r->err = 1; return -1; }
    int64_t head[2] = {0, 0};
    for (size_t i = 0; i < nhead; i++) {
        uint64_t v;
        if (rd_varint(r, &v)) return -1;
        head[i] = zz_dec(v);
    }
    uint64_t bv;
    if (rd_varint(r, &bv)) return -1;
    int64_t base = zz_dec(bv);
    size_t m = n - nhead;
    uint64_t *zs = malloc((m ? m : 1) * sizeof(uint64_t));
    if (!zs) { r->err = 1; return -1; }
    if (enc == ENC_CONST) {
        for (size_t i = 0; i < m; i++) zs[i] = (uint64_t)base;
    } else {
        uint64_t mx;
        if (rd_varint(r, &mx)) { free(zs); return -1; }
        if (enc == ENC_VARINT) {
            for (size_t i = 0; i < m; i++) {
                uint64_t v;
                if (rd_varint(r, &v)) { free(zs); return -1; }
                zs[i] = (uint64_t)zz_dec(v);
            }
        } else if (enc == ENC_PLANES) {
            uint8_t W = rd_u8(r);
            if (r->err || W > 8 || (uint64_t)W * m > r->len - r->pos) { free(zs); r->err = 1; return -1; }
            for (size_t i = 0; i < m; i++) zs[i] = 0;
            for (unsigned pl = 0; pl < W; pl++) {
                const uint8_t *plane = r->p + r->pos;
                r->pos += m;
                unsigned sh = 8 * pl;
                for (size_t i = 0; i < m; i++) zs[i] |= (uint64_t)plane[i] << sh;
            }
            for (size_t i = 0; i < m; i++) zs[i] = (uint64_t)((int64_t)zs[i] + base);
        } else if (enc == ENC_BITPACK) {
            uint8_t w = rd_u8(r);
            if (r->err || w > 64) { free(zs); r->err = 1; return -1; }
            uint64_t *us = malloc((m ? m : 1) * sizeof(uint64_t));
            if (!us) { free(zs); r->err = 1; return -1; }
            if (unpack_bits(r, us, m, w)) { free(us); free(zs); return -1; }
            for (size_t i = 0; i < m; i++) zs[i] = (uint64_t)((int64_t)us[i] + base);
            free(us);
        } else if (enc == ENC_DIGITS) {
            uint8_t ndig = rd_u8(r);
            if (r->err || ndig > 19 || ndig > r->len - r->pos) { free(zs); r->err = 1; return -1; }
            const uint8_t *flags = r->p + r->pos;
            r->pos += ndig;
            uint64_t *us = calloc(m ? m : 1, sizeof(uint64_t));
            if (!us) { free(zs); r->err = 1; return -1; }
            for (int di = 0; di < ndig; di++) {
                uint64_t pw = 1;
                for (int k = 0; k < ndig - 1 - di; k++) pw *= 10;
                if (flags[di]) {
                    if (m > r->len - r->pos) { free(us); free(zs); r->err = 1; return -1; }
                    const uint8_t *plane = r->p + r->pos;
                    r->pos += m;
                    for (size_t i = 0; i < m; i++) {
                        if (plane[i] > 9) { free(us); free(zs); r->err = 1; return -1; }
                        us[i] += (uint64_t)plane[i] * pw;
                    }
                }
            }
            for (size_t i = 0; i < m; i++) zs[i] = (uint64_t)((int64_t)us[i] + base);
            free(us);
        } else { free(zs); r->err = 1; return -1; }
    }
    /* reconstruct mantissas */
    int64_t *mants = malloc((n ? n : 1) * sizeof(int64_t));
    if (!mants) { free(zs); r->err = 1; return -1; }
    if (pred == PRED_RAW) {
        for (size_t i = 0; i < n; i++) mants[i] = (int64_t)zs[i];
    } else if (pred == PRED_DELTA) {
        int64_t prev = nhead ? head[0] : 0;
        if (nhead) mants[0] = prev;
        for (size_t i = 0; i < m; i++) {
            prev += (int64_t)zs[i];
            mants[nhead + i] = prev;
        }
    } else {
        for (size_t i = 0; i < nhead; i++) mants[i] = head[i];
        int64_t p1 = nhead ? head[nhead - 1] : 0;
        int64_t p2 = nhead > 1 ? head[1] - head[0] : 0;
        for (size_t i = 0; i < m; i++) {
            int64_t d = (int64_t)zs[i] + p2;
            int64_t v = d + p1;
            p2 = d;
            p1 = v;
            mants[nhead + i] = v;
        }
    }
    free(zs);
    /* render */
    int rc = 0;
    for (size_t i = 0; i < n; i++) {
        int d = decs ? decs[i] : S;
        if (d > S) { rc = -1; break; }
        int64_t m = mants[i];
        if (d < S) {
            int64_t div = 1;
            for (int k = 0; k < S - d; k++) div *= 10;
            m /= div;
        }
        Buf tmp;
        buf_init(&tmp);
        if (render_num(m, mode, S, width, d, &tmp) || dcol_push(out, tmp.data, tmp.len)) {
            buf_free(&tmp);
            rc = -1;
            break;
        }
        buf_free(&tmp);
    }
    free(mants);
    if (rc) { r->err = 1; return -1; }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Column codecs                                                       */
/* ------------------------------------------------------------------ */
#define C_TEXT 0
#define C_DICT 1
#define C_HEX 2
#define C_NUM 3
#define C_PREFIX 4
#define C_CONST 5
#define C_KEYRANK 6

static int is_hex_char(uint8_t c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
}

static int col_text_encode(const SliceVec *vals, Buf *out, uint64_t *est) {
    int hasnl = 0;
    for (size_t i = 0; i < vals->n; i++) {
        if (memchr(vals->v[i].p, '\n', vals->v[i].n)) { hasnl = 1; break; }
    }
    buf_put(out, (uint8_t)hasnl);
    buf_put_varint(out, vals->n);
    size_t data_start = out->len;
    if (hasnl) {
        for (size_t i = 0; i < vals->n; i++) {
            if (buf_put_bytes(out, vals->v[i].p, vals->v[i].n)) return -1;
        }
    } else {
        for (size_t i = 0; i < vals->n; i++) {
            if (i && buf_put(out, '\n')) return -1;
            if (buf_append(out, vals->v[i].p, vals->v[i].n)) return -1;
        }
    }
    *est = est_bits_q12(out->data + data_start, out->len - data_start) + (uint64_t)32 * 4096;
    return 0;
}

static int col_text_decode(Rd *r, DCol *out, size_t budget) {
    uint8_t hasnl = rd_u8(r);
    uint64_t n64;
    if (r->err || rd_varint(r, &n64)) return -1;
    if (n64 > (uint64_t)1 << 32 || n64 > budget) { r->err = 1; return -1; }
    size_t n = (size_t)n64;
    if (n == 0) return 0;
    if (hasnl) {
        for (size_t i = 0; i < n; i++) {
            const uint8_t *p; size_t len;
            if (rd_bytes(r, &p, &len)) return -1;
            if (dcol_push(out, p, len)) { r->err = 1; return -1; }
        }
    } else {
        /* values joined by '\n' until the end of the column blob; the
         * caller passes the blob as a bounded Rd, so split to r->len. */
        const uint8_t *p = r->p + r->pos;
        size_t rem = r->len - r->pos;
        size_t start = 0, cnt = 0;
        for (size_t i = 0; i < rem && cnt < n - 1; i++) {
            if (p[i] == '\n') {
                if (dcol_push(out, p + start, i - start)) { r->err = 1; return -1; }
                start = i + 1;
                cnt++;
            }
        }
        if (dcol_push(out, p + start, rem - start)) { r->err = 1; return -1; }
        r->pos = r->len;
    }
    return 0;
}

static int col_dict_encode(const SliceVec *vals, Buf *out, uint64_t *est) {
    /* dictionary in first-occurrence order */
    StrTable dict;
    st_init(&dict);
    uint32_t *ids = malloc((vals->n ? vals->n : 1) * sizeof(uint32_t));
    if (!ids) { st_free(&dict); return -1; }
    for (size_t i = 0; i < vals->n; i++) {
        uint32_t id;
        if (st_intern(&dict, vals->v[i].p, vals->v[i].n, &id)) { free(ids); st_free(&dict); return -1; }
        ids[i] = id;
    }
    size_t nd = dict.count;
    buf_put_varint(out, nd);
    Buf dblob;
    buf_init(&dblob);
    for (size_t i = 0; i < nd; i++) {
        buf_put_bytes(out, dict.p[i], dict.n[i]);
        buf_put_bytes(&dblob, dict.p[i], dict.n[i]);
    }
    buf_put_varint(out, vals->n);
    size_t id_start = out->len;
    if (nd <= 256) {
        buf_put(out, 1);
        for (size_t i = 0; i < vals->n; i++) buf_put(out, (uint8_t)ids[i]);
    } else {
        buf_put(out, 0);
        for (size_t i = 0; i < vals->n; i++) buf_put_varint(out, ids[i]);
    }
    *est = est_bits_q12(dblob.data, dblob.len) + est_bits_q12(out->data + id_start, out->len - id_start)
           + (uint64_t)64 * 4096;
    buf_free(&dblob);
    free(ids);
    st_free(&dict);
    return 0;
}

static int col_dict_decode(Rd *r, DCol *out, size_t budget) {
    uint64_t nd64;
    if (rd_varint(r, &nd64)) return -1;
    if (nd64 > 65536) { r->err = 1; return -1; }
    size_t nd = (size_t)nd64;
    uint32_t *doff = malloc((nd ? nd : 1) * sizeof(uint32_t));
    uint32_t *dlen = malloc((nd ? nd : 1) * sizeof(uint32_t));
    if (!doff || !dlen) { free(doff); free(dlen); r->err = 1; return -1; }
    for (size_t i = 0; i < nd; i++) {
        const uint8_t *p; size_t len;
        if (rd_bytes(r, &p, &len)) { free(doff); free(dlen); return -1; }
        if (out->arena.len + len > UINT32_MAX) { free(doff); free(dlen); r->err = 1; return -1; }
        doff[i] = (uint32_t)out->arena.len;
        dlen[i] = (uint32_t)len;
        if (buf_append(&out->arena, p, len)) { free(doff); free(dlen); r->err = 1; return -1; }
    }
    uint64_t n64;
    if (rd_varint(r, &n64)) { free(doff); free(dlen); return -1; }
    if (n64 > (uint64_t)1 << 32 || n64 > budget) { free(doff); free(dlen); r->err = 1; return -1; }
    size_t n = (size_t)n64;
    uint8_t mode = rd_u8(r);
    if (r->err) { free(doff); free(dlen); return -1; }
    for (size_t i = 0; i < n; i++) {
        uint64_t id;
        if (mode == 1) id = rd_u8(r);
        else if (rd_varint(r, &id)) { free(doff); free(dlen); return -1; }
        if (r->err || id >= nd) { free(doff); free(dlen); r->err = 1; return -1; }
        if (dcol_push_arena(out, doff[id], dlen[id])) {
            free(doff); free(dlen); r->err = 1; return -1;
        }
    }
    free(doff); free(dlen);
    return 0;
}

static int col_hex_encode(const SliceVec *vals, Buf *out, uint64_t *est) {
    size_t L = vals->v[0].n;
    buf_put_varint(out, L);
    buf_put_varint(out, vals->n);
    uint8_t acc = 0;
    int nb = 0;
    for (size_t i = 0; i < vals->n; i++) {
        for (size_t k = 0; k < L; k++) {
            uint8_t ch = vals->v[i].p[k];
            uint8_t nib = (uint8_t)(ch <= '9' ? ch - '0' : ch - 'a' + 10);
            acc = (uint8_t)((acc << 4) | nib);
            nb++;
            if (nb == 2) { buf_put(out, acc); acc = 0; nb = 0; }
        }
    }
    if (nb) buf_put(out, (uint8_t)(acc << 4));
    *est = (uint64_t)vals->n * L * 4 * 4096 + (uint64_t)64 * 4096;
    return 0;
}

static int col_hex_decode(Rd *r, DCol *out, size_t budget) {
    uint64_t L64, n64;
    if (rd_varint(r, &L64) || rd_varint(r, &n64)) return -1;
    if (L64 > 64 || n64 > (uint64_t)1 << 32 || n64 > budget) { r->err = 1; return -1; }
    size_t L = (size_t)L64, n = (size_t)n64;
    size_t nb = (n * L + 1) / 2;
    if (nb > r->len - r->pos) { r->err = 1; return -1; }
    const uint8_t *raw = r->p + r->pos;
    r->pos += nb;
    for (size_t i = 0; i < n; i++) {
        uint8_t tmp[64];
        for (size_t k = 0; k < L; k++) {
            size_t bit = i * L + k;
            uint8_t byte = raw[bit >> 1];
            uint8_t nib = (bit & 1) ? (byte & 0xf) : (byte >> 4);
            tmp[k] = (uint8_t)(nib < 10 ? nib + '0' : nib + 'a' - 10);
        }
        if (dcol_push(out, tmp, L)) { r->err = 1; return -1; }
    }
    return 0;
}

static int col_const_encode(const SliceVec *vals, Buf *out, uint64_t *est) {
    buf_put_varint(out, vals->n);
    buf_put_bytes(out, vals->v[0].p, vals->v[0].n);
    *est = est_bits_q12(out->data, out->len) + (uint64_t)16 * 4096;
    return 0;
}

static int col_const_decode(Rd *r, DCol *out, size_t budget) {
    uint64_t n64;
    if (rd_varint(r, &n64)) return -1;
    if (n64 > (uint64_t)1 << 32 || n64 > budget) { r->err = 1; return -1; }
    const uint8_t *p; size_t len;
    if (rd_bytes(r, &p, &len)) return -1;
    if (out->arena.len + len > UINT32_MAX) { r->err = 1; return -1; }
    uint32_t off = (uint32_t)out->arena.len;
    if (buf_append(&out->arena, p, len)) { r->err = 1; return -1; }
    for (uint64_t i = 0; i < n64; i++) {
        if (dcol_push_arena(out, off, (uint32_t)len)) { r->err = 1; return -1; }
    }
    return 0;
}

static uint64_t perm_count(unsigned D, unsigned k) {
    uint64_t r = 1;
    for (unsigned i = 0; i < k; i++) r *= (D - i);
    return r;
}

static int col_keyrank_encode(const SliceVec *vals, unsigned k, Buf *out, uint64_t *est) {
    if (k == 0 || vals->n % k) return -1;
    size_t n = vals->n / k;
    StrTable dict;
    st_init(&dict);
    uint32_t *ids = malloc((vals->n ? vals->n : 1) * sizeof(uint32_t));
    if (!ids) { st_free(&dict); return -1; }
    for (size_t i = 0; i < vals->n; i++) {
        uint32_t id;
        if (st_intern(&dict, vals->v[i].p, vals->v[i].n, &id)) { free(ids); st_free(&dict); return -1; }
        ids[i] = id;
    }
    unsigned D = (unsigned)dict.count;
    if (D < k || D > 64 || k > 8) { free(ids); st_free(&dict); return -1; }
    uint64_t P = perm_count(D, k);
    if (P == 0 || P > ((uint64_t)1 << 40)) { free(ids); st_free(&dict); return -1; }
    uint64_t *ranks = malloc((n ? n : 1) * sizeof(uint64_t));
    if (!ranks) { free(ids); st_free(&dict); return -1; }
    for (size_t r = 0; r < n; r++) {
        uint8_t used[64];
        memset(used, 0, D);
        uint64_t rank = 0;
        for (unsigned i = 0; i < k; i++) {
            uint32_t x = ids[r * k + i];
            if (x >= D || used[x]) { free(ranks); free(ids); st_free(&dict); return -1; }
            unsigned pos = 0;
            for (unsigned j = 0; j < x; j++) if (!used[j]) pos++;
            rank += (uint64_t)pos * perm_count(D - i - 1, k - i - 1);
            used[x] = 1;
        }
        ranks[r] = rank;
    }
    unsigned w = 0;
    { uint64_t t = P - 1; while (t) { w++; t >>= 1; } }
    buf_put_varint(out, D);
    buf_put_varint(out, k);
    buf_put_varint(out, n);
    Buf dblob;
    buf_init(&dblob);
    for (unsigned i = 0; i < D; i++) {
        buf_put_bytes(out, dict.p[i], dict.n[i]);
        buf_put_bytes(&dblob, dict.p[i], dict.n[i]);
    }
    buf_put(out, (uint8_t)w);
    if (w) pack_bits(out, ranks, n, w);
    *est = (uint64_t)n * w * 4096 + est_bits_q12(dblob.data, dblob.len) + (uint64_t)64 * 4096;
    buf_free(&dblob);
    free(ranks);
    free(ids);
    st_free(&dict);
    return 0;
}

static int col_keyrank_decode(Rd *r, DCol *out, size_t budget) {
    uint64_t D64, k64, n64;
    if (rd_varint(r, &D64) || rd_varint(r, &k64) || rd_varint(r, &n64)) return -1;
    if (D64 > 64 || k64 > 8 || k64 == 0 || D64 < k64 || n64 > (uint64_t)1 << 32) { r->err = 1; return -1; }
    unsigned D = (unsigned)D64, k = (unsigned)k64;
    if (n64 > budget / k) { r->err = 1; return -1; }
    size_t n = (size_t)n64;
    uint32_t *doff = malloc(D * sizeof(uint32_t));
    uint32_t *dlen = malloc(D * sizeof(uint32_t));
    if (!doff || !dlen) { free(doff); free(dlen); r->err = 1; return -1; }
    for (unsigned i = 0; i < D; i++) {
        const uint8_t *p; size_t len;
        if (rd_bytes(r, &p, &len)) { free(doff); free(dlen); return -1; }
        if (out->arena.len + len > UINT32_MAX) { free(doff); free(dlen); r->err = 1; return -1; }
        doff[i] = (uint32_t)out->arena.len;
        dlen[i] = (uint32_t)len;
        if (buf_append(&out->arena, p, len)) { free(doff); free(dlen); r->err = 1; return -1; }
    }
    uint8_t w = rd_u8(r);
    if (r->err || w > 40) { free(doff); free(dlen); r->err = 1; return -1; }
    uint64_t *ranks = malloc((n ? n : 1) * sizeof(uint64_t));
    if (!ranks) { free(doff); free(dlen); r->err = 1; return -1; }
    if (w) {
        if (unpack_bits(r, ranks, n, w)) { free(ranks); free(doff); free(dlen); return -1; }
    } else {
        for (size_t i = 0; i < n; i++) ranks[i] = 0;
    }
    uint64_t P = perm_count(D, k);
    for (size_t ri = 0; ri < n; ri++) {
        uint64_t rank = ranks[ri];
        if (rank >= P) { free(ranks); free(doff); free(dlen); r->err = 1; return -1; }
        uint8_t used[64];
        memset(used, 0, D);
        for (unsigned i = 0; i < k; i++) {
            uint64_t cnt = perm_count(D - i - 1, k - i - 1);
            unsigned pos = (unsigned)(rank / cnt);
            rank %= cnt;
            unsigned idx = 0, seen = 0;
            for (unsigned j = 0; j < D; j++) {
                if (!used[j]) {
                    if (seen == pos) { idx = j; break; }
                    seen++;
                }
            }
            if (idx >= D || used[idx]) { free(ranks); free(doff); free(dlen); r->err = 1; return -1; }
            used[idx] = 1;
            if (dcol_push_arena(out, doff[idx], dlen[idx])) {
                free(ranks); free(doff); free(dlen); r->err = 1; return -1;
            }
        }
    }
    free(ranks); free(doff); free(dlen);
    return 0;
}

static int col_prefix_encode(const SliceVec *vals, Buf *out, uint64_t *est) {
    if (vals->n < 2) return -1;
    /* common prefix */
    const uint8_t *v0 = vals->v[0].p;
    size_t pre = vals->v[0].n;
    for (size_t i = 1; i < vals->n && pre; i++) {
        const uint8_t *p = vals->v[i].p;
        size_t m = vals->v[i].n < pre ? vals->v[i].n : pre;
        size_t j = 0;
        while (j < m && v0[j] == p[j]) j++;
        pre = j;
    }
    /* common suffix of remainders */
    size_t suf = 0;
    {
        const uint8_t *r0 = vals->v[0].p + pre;
        size_t r0n = vals->v[0].n - pre;
        suf = r0n;
        for (size_t i = 1; i < vals->n && suf; i++) {
            const uint8_t *p = vals->v[i].p + pre;
            size_t pn = vals->v[i].n - pre;
            size_t m = pn < suf ? pn : suf;
            size_t j = 0;
            while (j < m && r0[r0n - 1 - j] == p[pn - 1 - j]) j++;
            suf = j;
        }
    }
    if (pre == 0 && suf == 0) return -1;
    SliceVec mids;
    sv_init(&mids);
    for (size_t i = 0; i < vals->n; i++) {
        size_t len = vals->v[i].n;
        if (len < pre + suf) { sv_free(&mids); return -1; }
        Slice s = { vals->v[i].p + pre, len - pre - suf };
        if (s.n == 0 || sv_push(&mids, s)) { sv_free(&mids); return -1; }
    }
    Buf nbody;
    buf_init(&nbody);
    uint64_t nest = 0;
    if (num_encode(&mids, &nbody, &nest)) { buf_free(&nbody); sv_free(&mids); return -1; }
    sv_free(&mids);
    buf_put_bytes(out, vals->v[0].p, pre);
    buf_put_bytes(out, vals->v[0].p + vals->v[0].n - suf, suf);
    buf_put_bytes(out, nbody.data, nbody.len);
    *est = nest + est_bits_q12(vals->v[0].p, pre) + est_bits_q12(vals->v[0].p + vals->v[0].n - suf, suf)
           + (uint64_t)48 * 4096;
    buf_free(&nbody);
    return 0;
}

static int col_prefix_decode(Rd *r, DCol *out, size_t budget) {
    const uint8_t *pre, *suf, *nbody;
    size_t pren, sufn, nbody_len;
    if (rd_bytes(r, &pre, &pren) || rd_bytes(r, &suf, &sufn) || rd_bytes(r, &nbody, &nbody_len))
        return -1;
    Rd nr;
    rd_init(&nr, nbody, nbody_len);
    DCol mids;
    dcol_init(&mids);
    if (num_decode(&nr, &mids, budget) || nr.pos != nr.len) { dcol_free(&mids); r->err = 1; return -1; }
    for (size_t i = 0; i < mids.n; i++) {
        Buf tmp;
        buf_init(&tmp);
        const uint8_t *mp = mids.arena.data + mids.off[i];
        size_t mn = mids.len[i];
        if (buf_append(&tmp, pre, pren) || buf_append(&tmp, mp, mn) || buf_append(&tmp, suf, sufn)
            || dcol_push(out, tmp.data, tmp.len)) {
            buf_free(&tmp); dcol_free(&mids); r->err = 1; return -1;
        }
        buf_free(&tmp);
    }
    dcol_free(&mids);
    return 0;
}

static int col_is_hex(const SliceVec *vals) {
    if (vals->n == 0) return 0;
    size_t L = vals->v[0].n;
    if (L < 4 || L > 64) return 0;
    int all_digits = 1;
    for (size_t i = 0; i < vals->n; i++) {
        if (vals->v[i].n != L) return 0;
        for (size_t k = 0; k < L; k++) {
            uint8_t c = vals->v[i].p[k];
            if (!is_hex_char(c)) return 0;
            if (c > '9') all_digits = 0;
        }
    }
    return !all_digits;
}

static int col_all_equal(const SliceVec *vals) {
    if (vals->n == 0) return 0;
    for (size_t i = 1; i < vals->n; i++) {
        if (vals->v[i].n != vals->v[0].n ||
            (vals->v[i].n && memcmp(vals->v[i].p, vals->v[0].p, vals->v[i].n) != 0))
            return 0;
    }
    return 1;
}

/* Encode one column; returns a malloc'd blob (codec byte + body) and its
 * estimated compressed size in Q12 bits. */
static uint8_t *encode_col(const SliceVec *vals, unsigned key_k, size_t *blob_len, uint64_t *est_out) {
    /* constant column fast path */
    if (col_all_equal(vals)) {
        Buf b;
        buf_init(&b);
        buf_put(&b, C_CONST);
        uint64_t est = 0;
        if (col_const_encode(vals, &b, &est)) { buf_free(&b); return NULL; }
        *blob_len = b.len;
        *est_out = est;
        return b.data;
    }
    int have = 0;
    uint64_t best_est = 0;
    Buf best;
    buf_init(&best);
    /* candidate order: TEXT, DICT, KEYRANK, HEX, NUM, PREFIX */
    {
        Buf b; buf_init(&b); buf_put(&b, C_TEXT);
        uint64_t est = 0;
        if (col_text_encode(vals, &b, &est) == 0) {
            best = b; best_est = est; have = 1;
        } else buf_free(&b);
    }
    if (vals->n >= 2) {
        /* distinct count cap */
        StrTable st;
        st_init(&st);
        int ok = 1;
        for (size_t i = 0; i < vals->n; i++) {
            uint32_t id;
            if (st_intern(&st, vals->v[i].p, vals->v[i].n, &id)) { ok = 0; break; }
            if (st.count > 4096 || st.count * 2 > vals->n + 16) { ok = 0; break; }
        }
        st_free(&st);
        if (ok) {
            Buf b; buf_init(&b); buf_put(&b, C_DICT);
            uint64_t est = 0;
            if (col_dict_encode(vals, &b, &est) == 0) {
                if (!have || est < best_est) { buf_free(&best); best = b; best_est = est; have = 1; }
                else buf_free(&b);
            } else buf_free(&b);
        }
    }
    if (key_k > 0 && vals->n >= key_k && vals->n % key_k == 0) {
        Buf b; buf_init(&b); buf_put(&b, C_KEYRANK);
        uint64_t est = 0;
        if (col_keyrank_encode(vals, key_k, &b, &est) == 0) {
            if (!have || est < best_est) { buf_free(&best); best = b; best_est = est; have = 1; }
            else buf_free(&b);
        } else buf_free(&b);
    }
    if (col_is_hex(vals)) {
        Buf b; buf_init(&b); buf_put(&b, C_HEX);
        uint64_t est = 0;
        if (col_hex_encode(vals, &b, &est) == 0) {
            if (!have || est < best_est) { buf_free(&best); best = b; best_est = est; have = 1; }
            else buf_free(&b);
        } else buf_free(&b);
    }
    {
        Buf b; buf_init(&b); buf_put(&b, C_NUM);
        uint64_t est = 0;
        if (num_encode(vals, &b, &est) == 0) {
            if (!have || est < best_est) { buf_free(&best); best = b; best_est = est; have = 1; }
            else buf_free(&b);
        } else buf_free(&b);
    }
    {
        Buf b; buf_init(&b); buf_put(&b, C_PREFIX);
        uint64_t est = 0;
        if (col_prefix_encode(vals, &b, &est) == 0) {
            if (!have || est < best_est) { buf_free(&best); best = b; best_est = est; have = 1; }
            else buf_free(&b);
        } else buf_free(&b);
    }
    if (!have) { buf_free(&best); return NULL; }
    *blob_len = best.len;
    *est_out = best_est;
    return best.data;
}

static int decode_col(const uint8_t *blob, size_t blob_len, DCol *out,
                      size_t budget) {
    if (blob_len == 0) return -1;
    uint8_t cid = blob[0];
    Rd r;
    rd_init(&r, blob + 1, blob_len - 1);
    int rc = -1;
    switch (cid) {
    case C_TEXT: rc = col_text_decode(&r, out, budget); break;
    case C_DICT: rc = col_dict_decode(&r, out, budget); break;
    case C_HEX: rc = col_hex_decode(&r, out, budget); break;
    case C_NUM: rc = num_decode(&r, out, budget); break;
    case C_PREFIX: rc = col_prefix_decode(&r, out, budget); break;
    case C_CONST: rc = col_const_decode(&r, out, budget); break;
    case C_KEYRANK: rc = col_keyrank_decode(&r, out, budget); break;
    default: return -1;
    }
    if (rc || r.err) return -1;
    return 0;
}

/* ------------------------------------------------------------------ */
/* Parsed records (encoder side)                                       */
/* ------------------------------------------------------------------ */
#define P_BARE 0
#define P_KEY 1
#define P_KEYED 2
#define P_FIXED 3

typedef struct {
    Slice val;
    uint32_t label;
    uint8_t type;
} Field;

typedef struct {
    uint32_t *rec_skel;
    uint32_t *rec_foff;
    uint32_t *rec_nf;
    Field *fields;
    size_t nrec, cap_rec;
    size_t nfields, cap_fields;
    size_t rec_start;
    StrTable skels;
    StrTable labels;
} Parsed;

static void parsed_init(Parsed *P) {
    memset(P, 0, sizeof(*P));
    st_init(&P->skels);
    st_init(&P->labels);
}
static void parsed_free(Parsed *P) {
    free(P->rec_skel); free(P->rec_foff); free(P->rec_nf); free(P->fields);
    st_free(&P->skels);
    st_free(&P->labels);
    memset(P, 0, sizeof(*P));
}

static int parsed_add_rec(Parsed *P, const uint8_t *skel, size_t skel_len,
                          const Field *fields, size_t nf) {
    if (nf > 65535) return -1;
    if (P->nrec == P->cap_rec) {
        size_t cap = P->cap_rec ? P->cap_rec * 2 : 256;
        uint32_t *a = realloc(P->rec_skel, cap * sizeof(uint32_t));
        if (!a) return -1;
        P->rec_skel = a;
        uint32_t *b = realloc(P->rec_foff, cap * sizeof(uint32_t));
        if (!b) return -1;
        P->rec_foff = b;
        uint32_t *c = realloc(P->rec_nf, cap * sizeof(uint32_t));
        if (!c) return -1;
        P->rec_nf = c;
        P->cap_rec = cap;
    }
    if (P->nfields + nf > P->cap_fields) {
        size_t cap = P->cap_fields ? P->cap_fields * 2 : 1024;
        while (cap < P->nfields + nf) cap *= 2;
        Field *f = realloc(P->fields, cap * sizeof(Field));
        if (!f) return -1;
        P->fields = f;
        P->cap_fields = cap;
    }
    uint32_t sid;
    if (st_intern(&P->skels, skel, skel_len, &sid)) return -1;
    P->rec_skel[P->nrec] = sid;
    P->rec_foff[P->nrec] = (uint32_t)P->nfields;
    P->rec_nf[P->nrec] = (uint32_t)nf;
    if (nf) memcpy(P->fields + P->nfields, fields, nf * sizeof(Field));
    P->nfields += nf;
    P->nrec++;
    return 0;
}

static int looks_numeric(Slice s) {
    if (s.n == 0) return 0;
    size_t i = 0;
    if (s.p[i] == '-') i++;
    if (i >= s.n) return 0;
    if (s.p[i] == '0') {
        i++;
        if (i < s.n && is_digit(s.p[i])) return 0;
    } else if (s.p[i] >= '1' && s.p[i] <= '9') {
        while (i < s.n && is_digit(s.p[i])) i++;
    } else return 0;
    if (i < s.n && s.p[i] == '.') {
        i++;
        if (i >= s.n || !is_digit(s.p[i])) return 0;
        while (i < s.n && is_digit(s.p[i])) i++;
    }
    return i == s.n;
}

static int headerish(Slice s) {
    if (s.n == 0) return 0;
    uint8_t c = s.p[0];
    if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_')) return 0;
    for (size_t i = 1; i < s.n; i++) {
        c = s.p[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || is_digit(c) ||
              c == '_' || c == ' ' || c == '.' || c == '-')) return 0;
    }
    return 1;
}

/* CSV: split lines by '\n', fields by ','; optional header row. */
static int parse_csv(const uint8_t *in, size_t inlen, Parsed *P, Buf *pre) {
    uint32_t pos_label[256];
    int have_labels = 0;
    size_t pos = 0;
    Field *tmp = NULL;
    size_t tmp_cap = 0;
    while (pos < inlen) {
        size_t end = pos;
        while (end < inlen && in[end] != '\n') end++;
        if (end < inlen) end++;
        size_t body_end = end;
        if (body_end > pos && in[body_end - 1] == '\n') body_end--;
        if (body_end > pos && in[body_end - 1] == '\r') body_end--;
        /* split body by ',' */
        size_t nf = 1;
        for (size_t i = pos; i < body_end; i++) if (in[i] == ',') nf++;
        if (nf > 255) { free(tmp); return -1; }
        if (nf > tmp_cap) {
            Field *nt = realloc(tmp, nf * sizeof(Field));
            if (!nt) { free(tmp); return -1; }
            tmp = nt;
            tmp_cap = nf;
        }
        if (!have_labels) {
            for (size_t k = 0; k < 256; k++) {
                char num[16];
                int nl = 0;
                size_t v = k;
                char rev[16];
                do { rev[nl++] = (char)('0' + (v % 10)); v /= 10; } while (v);
                for (int j = 0; j < nl; j++) num[j] = rev[nl - 1 - j];
                uint32_t id;
                if (st_intern(&P->labels, (const uint8_t *)num, (size_t)nl, &id)) {
                    free(tmp); return -1;
                }
                pos_label[k] = id;
            }
            have_labels = 1;
        }
        size_t fi = 0, fstart = pos;
        for (size_t i = pos; i <= body_end; i++) {
            if (i == body_end || in[i] == ',') {
                tmp[fi].val.p = in + fstart;
                tmp[fi].val.n = i - fstart;
                tmp[fi].label = pos_label[fi];
                tmp[fi].type = P_BARE;
                fi++;
                fstart = i + 1;
            }
        }
        /* skeleton: \0,\0,...,\0 + terminator */
        Buf skel;
        buf_init(&skel);
        for (size_t k = 0; k < nf; k++) {
            if (k) buf_put(&skel, ',');
            buf_put(&skel, 0);
        }
        buf_append(&skel, in + body_end, end - body_end);
        if (parsed_add_rec(P, skel.data, skel.len, tmp, nf)) {
            buf_free(&skel); free(tmp); return -1;
        }
        buf_free(&skel);
        pos = end;
    }
    free(tmp);
    /* header detection: first row all headerish, second row has a numeric */
    if (P->nrec >= 2) {
        size_t f0 = P->rec_foff[0], n0 = P->rec_nf[0];
        size_t f1 = P->rec_foff[1], n1 = P->rec_nf[1];
        int hdr = (n0 == n1 && n0 > 0);
        for (size_t i = 0; i < n0 && hdr; i++)
            if (!headerish(P->fields[f0 + i].val)) hdr = 0;
        int num = 0;
        for (size_t i = 0; i < n1 && hdr; i++)
            if (looks_numeric(P->fields[f1 + i].val)) num = 1;
        if (hdr && num) {
            /* record 0's raw line is the prefix */
            size_t e = 0;
            while (e < inlen && in[e] != '\n') e++;
            if (e < inlen) e++;
            if (buf_append(pre, in, e)) return -1;
            P->rec_start = 1;
        }
    }
    return 0;
}

/* Log / key=value tokenizer. */
enum { T_LIT = 0, T_NUM, T_HEX, T_IDENT, T_QUOTED };
typedef struct { uint8_t kind; const uint8_t *p; size_t n; } Tok;

typedef struct { Tok *v; size_t n, cap; } TokVec;

static int tv_push(TokVec *tv, uint8_t kind, const uint8_t *p, size_t n) {
    if (tv->n == tv->cap) {
        size_t cap = tv->cap ? tv->cap * 2 : 32;
        Tok *nt = realloc(tv->v, cap * sizeof(Tok));
        if (!nt) return -1;
        tv->v = nt;
        tv->cap = cap;
    }
    tv->v[tv->n].kind = kind;
    tv->v[tv->n].p = p;
    tv->v[tv->n].n = n;
    tv->n++;
    return 0;
}

static int is_ident_start(uint8_t c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}
static int is_ident_char(uint8_t c) { return is_ident_start(c) || is_digit(c); }
static int is_hex_digit(uint8_t c) {
    return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

static int tokenize_line(const uint8_t *rec, size_t len, TokVec *tv) {
    tv->n = 0;
    size_t i = 0, lit_start = 0;
    while (i < len) {
        uint8_t c = rec[i];
        if (c == '"') {
            if (i > lit_start && tv_push(tv, T_LIT, rec + lit_start, i - lit_start)) return -1;
            size_t j = i + 1;
            while (j < len) {
                if (rec[j] == '\\' && j + 1 < len) { j += 2; continue; }
                if (rec[j] == '"') { j++; break; }
                j++;
            }
            if (tv_push(tv, T_QUOTED, rec + i, j - i)) return -1;
            i = j;
            lit_start = i;
            continue;
        }
        if (is_hex_digit(c)) {
            size_t j = i;
            int has_alpha = 0;
            while (j < len && is_hex_digit(rec[j])) {
                if (rec[j] > '9') has_alpha = 1;
                j++;
            }
            if (has_alpha && j - i >= 6) {
                int prev_ok = (i == 0) || !is_ident_char(rec[i - 1]);
                int next_ok = (j == len) || !is_ident_char(rec[j]);
                if (prev_ok && next_ok) {
                    if (i > lit_start && tv_push(tv, T_LIT, rec + lit_start, i - lit_start)) return -1;
                    if (tv_push(tv, T_HEX, rec + i, j - i)) return -1;
                    i = j;
                    lit_start = i;
                    continue;
                }
            }
        }
        if (is_digit(c) || (c == '-' && i + 1 < len && is_digit(rec[i + 1]) &&
                            (i == 0 || !is_ident_char(rec[i - 1])))) {
            size_t j = i;
            if (rec[j] == '-') j++;
            while (j < len && is_digit(rec[j])) j++;
            if (j < len && rec[j] == '.') {
                size_t k = j + 1;
                if (k < len && is_digit(rec[k])) {
                    while (k < len && is_digit(rec[k])) k++;
                    j = k;
                }
            }
            if (i > lit_start && tv_push(tv, T_LIT, rec + lit_start, i - lit_start)) return -1;
            if (tv_push(tv, T_NUM, rec + i, j - i)) return -1;
            i = j;
            lit_start = i;
            continue;
        }
        if (is_ident_start(c)) {
            size_t j = i + 1;
            while (j < len && is_ident_char(rec[j])) j++;
            if (i > lit_start && tv_push(tv, T_LIT, rec + lit_start, i - lit_start)) return -1;
            if (tv_push(tv, T_IDENT, rec + i, j - i)) return -1;
            i = j;
            lit_start = i;
            continue;
        }
        i++;
    }
    if (len > lit_start) {
        if (tv_push(tv, T_LIT, rec + lit_start, len - lit_start)) return -1;
    }
    return 0;
}

static int intern_bare_label(Parsed *P, Slice prev_lit, uint32_t bare_idx, uint32_t *out) {
    uint8_t tmp[64];
    size_t n = 0;
    if (prev_lit.n > 48) prev_lit.p += prev_lit.n - 48, prev_lit.n = 48;
    uint32_t l = (uint32_t)prev_lit.n;
    tmp[n++] = (uint8_t)l; tmp[n++] = (uint8_t)(l >> 8);
    tmp[n++] = (uint8_t)(l >> 16); tmp[n++] = (uint8_t)(l >> 24);
    if (prev_lit.n) { memcpy(tmp + n, prev_lit.p, prev_lit.n); n += prev_lit.n; }
    tmp[n++] = (uint8_t)bare_idx; tmp[n++] = (uint8_t)(bare_idx >> 8);
    tmp[n++] = (uint8_t)(bare_idx >> 16); tmp[n++] = (uint8_t)(bare_idx >> 24);
    return st_intern(&P->labels, tmp, n, out);
}

static int parse_log(const uint8_t *in, size_t inlen, Parsed *P) {
    TokVec tv;
    memset(&tv, 0, sizeof(tv));
    Field *fields = NULL;
    size_t fcap = 0;
    size_t pos = 0;
    while (pos < inlen) {
        size_t end = pos;
        while (end < inlen && in[end] != '\n') end++;
        if (end < inlen) end++;
        const uint8_t *rec = in + pos;
        size_t len = end - pos;
        if (tokenize_line(rec, len, &tv)) { free(tv.v); free(fields); return -1; }
        Buf skel;
        buf_init(&skel);
        size_t nf = 0;
        Slice prev_lit = { NULL, 0 };
        uint32_t bare_idx = 0;
        size_t i = 0;
        while (i < tv.n) {
            Tok t = tv.v[i];
            if (t.kind == T_LIT) {
                if (buf_append(&skel, t.p, t.n)) goto fail;
                prev_lit.p = t.p; prev_lit.n = t.n;
                i++;
                continue;
            }
            if (t.kind == T_IDENT && i + 1 < tv.n && tv.v[i + 1].kind == T_LIT &&
                tv.v[i + 1].n > 0 && tv.v[i + 1].p[0] == '=') {
                /* key=value */
                if (nf == fcap) {
                    size_t cap = fcap ? fcap * 2 : 16;
                    Field *nfp = realloc(fields, cap * sizeof(Field));
                    if (!nfp) goto fail;
                    fields = nfp; fcap = cap;
                }
                fields[nf].val = (Slice){ t.p, t.n };
                fields[nf].label = 0;
                fields[nf].type = P_KEY;
                nf++;
                if (buf_put(&skel, 0) || buf_put(&skel, '=')) goto fail;
                Tok lit = tv.v[i + 1];
                const uint8_t *rest = lit.p + 1;
                size_t rest_n = lit.n - 1;
                i += 2;
                if (rest_n) {
                    if (buf_append(&skel, rest, rest_n)) goto fail;
                    prev_lit.p = rest; prev_lit.n = rest_n;
                } else {
                    static const uint8_t eq[1] = { '=' };
                    prev_lit.p = eq; prev_lit.n = 1;
                }
                if (i < tv.n && tv.v[i].kind != T_LIT) {
                    if (nf == fcap) {
                        size_t cap = fcap ? fcap * 2 : 16;
                        Field *nfp = realloc(fields, cap * sizeof(Field));
                        if (!nfp) goto fail;
                        fields = nfp; fcap = cap;
                    }
                    uint32_t lab;
                    if (st_intern(&P->labels, t.p, t.n, &lab)) goto fail;
                    fields[nf].val = (Slice){ tv.v[i].p, tv.v[i].n };
                    fields[nf].label = lab;
                    fields[nf].type = P_KEYED;
                    nf++;
                    if (buf_put(&skel, 0)) goto fail;
                    i++;
                }
                continue;
            }
            /* bare field */
            if (nf == fcap) {
                size_t cap = fcap ? fcap * 2 : 16;
                Field *nfp = realloc(fields, cap * sizeof(Field));
                if (!nfp) goto fail;
                fields = nfp; fcap = cap;
            }
            uint32_t lab;
            if (intern_bare_label(P, prev_lit, bare_idx, &lab)) goto fail;
            fields[nf].val = (Slice){ t.p, t.n };
            fields[nf].label = lab;
            fields[nf].type = P_BARE;
            nf++;
            bare_idx++;
            if (buf_put(&skel, 0)) goto fail;
            i++;
        }
        if (parsed_add_rec(P, skel.data, skel.len, fields, nf)) goto fail;
        buf_free(&skel);
        pos = end;
        continue;
    fail:
        buf_free(&skel);
        free(tv.v);
        free(fields);
        return -1;
    }
    free(tv.v);
    free(fields);
    return 0;
}

/* ------------------------------------------------------------------ */
/* JSON / JSONL parser                                                 */
/* ------------------------------------------------------------------ */
static size_t jskip_ws(const uint8_t *b, size_t len, size_t i) {
    while (i < len && (b[i] == ' ' || b[i] == '\t' || b[i] == '\r' || b[i] == '\n')) i++;
    return i;
}

static size_t jscan_string(const uint8_t *b, size_t len, size_t i) {
    if (i >= len || b[i] != '"') return 0;
    i++;
    while (i < len) {
        uint8_t c = b[i];
        if (c == '\\') { i += 2; continue; }
        if (c == '"') return i + 1;
        i++;
    }
    return 0;
}

static size_t jscan_number(const uint8_t *b, size_t len, size_t i) {
    size_t j = i;
    if (j < len && b[j] == '-') j++;
    if (j >= len) return 0;
    if (b[j] == '0') j++;
    else if (b[j] >= '1' && b[j] <= '9') { while (j < len && is_digit(b[j])) j++; }
    else return 0;
    if (j < len && b[j] == '.') {
        size_t k = j + 1;
        if (k >= len || !is_digit(b[k])) return 0;
        while (k < len && is_digit(b[k])) k++;
        j = k;
    }
    if (j < len && (b[j] == 'e' || b[j] == 'E')) {
        size_t k = j + 1;
        if (k < len && (b[k] == '+' || b[k] == '-')) k++;
        if (k >= len || !is_digit(b[k])) return 0;
        while (k < len && is_digit(b[k])) k++;
        j = k;
    }
    return j;
}

static size_t jskip_value(const uint8_t *b, size_t len, size_t i, int depth) {
    if (depth > 200) return 0;
    i = jskip_ws(b, len, i);
    if (i >= len) return 0;
    uint8_t c = b[i];
    if (c == '{') {
        i = jskip_ws(b, len, i + 1);
        if (i < len && b[i] == '}') return i + 1;
        for (;;) {
            i = jskip_ws(b, len, i);
            size_t e = jscan_string(b, len, i);
            if (!e) return 0;
            i = jskip_ws(b, len, e);
            if (i >= len || b[i] != ':') return 0;
            i = jskip_value(b, len, i + 1, depth + 1);
            if (!i) return 0;
            i = jskip_ws(b, len, i);
            if (i >= len) return 0;
            if (b[i] == ',') { i++; continue; }
            if (b[i] == '}') return i + 1;
            return 0;
        }
    }
    if (c == '[') {
        i = jskip_ws(b, len, i + 1);
        if (i < len && b[i] == ']') return i + 1;
        for (;;) {
            i = jskip_value(b, len, i, depth + 1);
            if (!i) return 0;
            i = jskip_ws(b, len, i);
            if (i >= len) return 0;
            if (b[i] == ',') { i++; continue; }
            if (b[i] == ']') return i + 1;
            return 0;
        }
    }
    if (c == '"') return jscan_string(b, len, i);
    if (len - i >= 4 && memcmp(b + i, "true", 4) == 0) return i + 4;
    if (len - i >= 5 && memcmp(b + i, "false", 5) == 0) return i + 5;
    if (len - i >= 4 && memcmp(b + i, "null", 4) == 0) return i + 4;
    return jscan_number(b, len, i);
}

typedef struct {
    Field *v;
    size_t n, cap;
} FieldVec;

static int fv_push(FieldVec *fv, Slice val, uint32_t label, uint8_t type) {
    if (fv->n == fv->cap) {
        size_t cap = fv->cap ? fv->cap * 2 : 16;
        Field *nf = realloc(fv->v, cap * sizeof(Field));
        if (!nf) return -1;
        fv->v = nf;
        fv->cap = cap;
    }
    fv->v[fv->n].val = val;
    fv->v[fv->n].label = label;
    fv->v[fv->n].type = type;
    fv->n++;
    return 0;
}

static int json_walk(const uint8_t *b, size_t len, size_t i, Buf *path, Buf *skel,
                     FieldVec *fv, Parsed *P, int depth) {
    if (depth > 200) return -1;
    size_t ws = jskip_ws(b, len, i);
    if (buf_append(skel, b + i, ws - i)) return -1;
    i = ws;
    if (i >= len) return -1;
    uint8_t c = b[i];
    if (c == '{') {
        if (buf_put(skel, '{')) return -1;
        i = jskip_ws(b, len, i + 1);
        if (buf_append(skel, b + ws + 1, i - (ws + 1))) return -1;
        if (i < len && b[i] == '}') { if (buf_put(skel, '}')) return -1; return (int)(i + 1); }
        for (;;) {
            i = jskip_ws(b, len, i);
            size_t ke = jscan_string(b, len, i);
            if (!ke) return -1;
            if (buf_append(skel, b + i, ke - i)) return -1;
            size_t j = jskip_ws(b, len, ke);
            if (j >= len || b[j] != ':') return -1;
            if (buf_append(skel, b + ke, j + 1 - ke)) return -1;
            size_t plen = path->len;
            if (buf_put(path, '.') || buf_append(path, b + i + 1, ke - i - 2)) return -1;
            int e = json_walk(b, len, j + 1, path, skel, fv, P, depth + 1);
            path->len = plen;
            if (e < 0) return -1;
            i = (size_t)e;
            size_t w2 = jskip_ws(b, len, i);
            if (buf_append(skel, b + i, w2 - i)) return -1;
            i = w2;
            if (i >= len) return -1;
            if (b[i] == ',') {
                if (buf_put(skel, ',')) return -1;
                i++;
                size_t w3 = jskip_ws(b, len, i);
                if (buf_append(skel, b + i, w3 - i)) return -1;
                i = w3;
                continue;
            }
            if (b[i] == '}') { if (buf_put(skel, '}')) return -1; return (int)(i + 1); }
            return -1;
        }
    }
    if (c == '[') {
        if (buf_put(skel, '[')) return -1;
        i = jskip_ws(b, len, i + 1);
        if (buf_append(skel, b + ws + 1, i - (ws + 1))) return -1;
        if (i < len && b[i] == ']') { if (buf_put(skel, ']')) return -1; return (int)(i + 1); }
        for (;;) {
            size_t plen = path->len;
            if (buf_append(path, (const uint8_t *)"[]", 2)) return -1;
            int e = json_walk(b, len, i, path, skel, fv, P, depth + 1);
            path->len = plen;
            if (e < 0) return -1;
            i = (size_t)e;
            size_t w2 = jskip_ws(b, len, i);
            if (buf_append(skel, b + i, w2 - i)) return -1;
            i = w2;
            if (i >= len) return -1;
            if (b[i] == ',') { if (buf_put(skel, ',')) return -1; i++; continue; }
            if (b[i] == ']') { if (buf_put(skel, ']')) return -1; return (int)(i + 1); }
            return -1;
        }
    }
    size_t e;
    if (c == '"') e = jscan_string(b, len, i);
    else if (len - i >= 4 && memcmp(b + i, "true", 4) == 0) e = i + 4;
    else if (len - i >= 5 && memcmp(b + i, "false", 5) == 0) e = i + 5;
    else if (len - i >= 4 && memcmp(b + i, "null", 4) == 0) e = i + 4;
    else e = jscan_number(b, len, i);
    if (!e) return -1;
    if (buf_put(skel, 0)) return -1;
    uint32_t lab;
    if (st_intern(&P->labels, path->data, path->len, &lab)) return -1;
    if (fv_push(fv, (Slice){ b + i, e - i }, lab, P_BARE)) return -1;
    return (int)e;
}

static int json_parse_rec_ex(const uint8_t *rec, size_t len, Parsed *P,
                             const uint8_t *pre, size_t pre_len,
                             const uint8_t *suf, size_t suf_len) {
    Buf path, skel;
    buf_init(&path);
    buf_init(&skel);
    FieldVec fv;
    memset(&fv, 0, sizeof(fv));
    if (buf_put(&path, '$')) goto fail;
    int e = json_walk(rec, len, 0, &path, &skel, &fv, P, 0);
    if (e < 0) goto fail;
    size_t w = jskip_ws(rec, len, (size_t)e);
    if (w != len) goto fail;
    if (buf_append(&skel, rec + e, len - (size_t)e)) goto fail;
    if (pre_len || suf_len) {
        Buf full;
        buf_init(&full);
        if ((pre_len && buf_append(&full, pre, pre_len)) ||
            buf_append(&full, skel.data, skel.len) ||
            (suf_len && buf_append(&full, suf, suf_len))) {
            buf_free(&full);
            goto fail;
        }
        if (parsed_add_rec(P, full.data, full.len, fv.v, fv.n)) {
            buf_free(&full);
            goto fail;
        }
        buf_free(&full);
    } else if (parsed_add_rec(P, skel.data, skel.len, fv.v, fv.n)) goto fail;
    buf_free(&path); buf_free(&skel); free(fv.v);
    return 0;
fail:
    buf_free(&path); buf_free(&skel); free(fv.v);
    return -1;
}

static int json_parse_rec(const uint8_t *rec, size_t len, Parsed *P) {
    return json_parse_rec_ex(rec, len, P, NULL, 0, NULL, 0);
}

static int parse_json(const uint8_t *in, size_t inlen, Parsed *P) {
    /* JSONL: every non-empty line is a standalone JSON value */
    int jsonl = 1, any = 0;
    size_t pos = 0;
    while (pos < inlen) {
        size_t end = pos;
        while (end < inlen && in[end] != '\n') end++;
        if (end < inlen) end++;
        size_t s = jskip_ws(in + pos, end - pos, 0);
        if (s < end - pos) {
            any = 1;
            size_t e = jskip_value(in + pos, end - pos, s, 0);
            if (!e) { jsonl = 0; break; }
            size_t w = jskip_ws(in + pos, end - pos, e);
            if (w != end - pos) { jsonl = 0; break; }
        }
        pos = end;
    }
    if (jsonl && any) {
        pos = 0;
        while (pos < inlen) {
            size_t end = pos;
            while (end < inlen && in[end] != '\n') end++;
            if (end < inlen) end++;
            if (json_parse_rec(in + pos, end - pos, P)) return -1;
            pos = end;
        }
        return 0;
    }
    /* single JSON document */
    size_t s = jskip_ws(in, inlen, 0);
    size_t e = jskip_value(in, inlen, s, 0);
    if (!e) return -1;
    if (jskip_ws(in, inlen, e) != inlen) return -1;
    if (s >= inlen || in[s] != '[') {
        return json_parse_rec(in, inlen, P);
    }
    /* top-level array: split elements, attach the comma to the previous;
     * the opening bracket + leading whitespace rides on the first record
     * and the closing bracket + trailing whitespace on the last, so the
     * record skeletons concatenate back to the exact input. */
    size_t i = jskip_ws(in, inlen, s + 1);
    if (i < inlen && in[i] == ']') return json_parse_rec(in, inlen, P);
    int first = 1;
    for (;;) {
        size_t st = i;
        size_t ee = jskip_value(in, inlen, i, 0);
        if (!ee) return -1;
        size_t j = jskip_ws(in, inlen, ee);
        const uint8_t *pre = first ? in : NULL;
        size_t pre_len = first ? st : 0;
        if (j < inlen && in[j] == ',') {
            if (json_parse_rec_ex(in + st, j + 1 - st, P, pre, pre_len, NULL, 0)) return -1;
            first = 0;
            i = j + 1;
            continue;
        }
        size_t k = jskip_ws(in, inlen, ee);
        if (json_parse_rec_ex(in + st, k - st, P, pre, pre_len, in + k, inlen - k)) return -1;
        return 0;
    }
}

/* ------------------------------------------------------------------ */
/* Bundle builder (encoder)                                            */
/* ------------------------------------------------------------------ */
typedef struct {
    uint32_t *recs;
    size_t n, cap;
} Group;

typedef struct {
    uint8_t type;
    uint32_t col;
} Desc;

typedef struct {
    uint8_t *skel;
    size_t skel_len;
    Desc *desc;
    size_t ndesc;
    uint8_t *const_flag;
    Slice *const_val;
    uint32_t kci;
    unsigned key_k;
} Shape;

static const Parsed *g_sort_parsed;

static int rec_cmp(const void *a, const void *b) {
    uint32_t ia = *(const uint32_t *)a, ib = *(const uint32_t *)b;
    const Parsed *P = g_sort_parsed;
    if (P->rec_skel[ia] != P->rec_skel[ib])
        return P->rec_skel[ia] < P->rec_skel[ib] ? -1 : 1;
    uint32_t na = P->rec_nf[ia], nb = P->rec_nf[ib];
    if (na != nb) return na < nb ? -1 : 1;
    const Field *fa = P->fields + P->rec_foff[ia];
    const Field *fb = P->fields + P->rec_foff[ib];
    for (uint32_t i = 0; i < na; i++)
        if (fa[i].type != fb[i].type) return fa[i].type < fb[i].type ? -1 : 1;
    return 0;
}

static int slice_eq(Slice a, Slice b) {
    return a.n == b.n && (a.n == 0 || memcmp(a.p, b.p, a.n) == 0);
}

static int group_push(Group *g, uint32_t ri) {
    if (g->n == g->cap) {
        size_t cap = g->cap ? g->cap * 2 : 64;
        uint32_t *nr = realloc(g->recs, cap * sizeof(uint32_t));
        if (!nr) return -1;
        g->recs = nr;
        g->cap = cap;
    }
    g->recs[g->n++] = ri;
    return 0;
}

static int group_same(const Parsed *P, uint32_t ia, uint32_t ib) {
    if (P->rec_skel[ia] != P->rec_skel[ib]) return 0;
    uint32_t na = P->rec_nf[ia], nb = P->rec_nf[ib];
    if (na != nb) return 0;
    const Field *fa = P->fields + P->rec_foff[ia];
    const Field *fb = P->fields + P->rec_foff[ib];
    for (uint32_t i = 0; i < na; i++) if (fa[i].type != fb[i].type) return 0;
    return 1;
}

typedef struct {
    uint32_t label;
    uint32_t col;
} KeyMapEnt;

typedef struct {
    SliceVec *cols;
    unsigned *col_key_k;
    size_t ncols, cap_cols;
} ColSet;

static int colset_new(ColSet *cs, unsigned key_k) {
    if (cs->ncols >= 65536) return -1;
    if (cs->ncols == cs->cap_cols) {
        size_t cap = cs->cap_cols ? cs->cap_cols * 2 : 16;
        SliceVec *nc = realloc(cs->cols, cap * sizeof(SliceVec));
        if (!nc) return -1;
        cs->cols = nc;
        unsigned *nk = realloc(cs->col_key_k, cap * sizeof(unsigned));
        if (!nk) return -1;
        cs->col_key_k = nk;
        cs->cap_cols = cap;
    }
    sv_init(&cs->cols[cs->ncols]);
    cs->col_key_k[cs->ncols] = key_k;
    return (int)cs->ncols++;
}

static void colset_free(ColSet *cs) {
    for (size_t i = 0; i < cs->ncols; i++) sv_free(&cs->cols[i]);
    free(cs->cols);
    free(cs->col_key_k);
    memset(cs, 0, sizeof(*cs));
}

static int build_bundle(Parsed *P, Buf *out, uint64_t *est_out) {
    int rc = -1;
    size_t nrec = P->nrec - P->rec_start;
    if (nrec == 0) return -1;
    uint32_t *idx = malloc(nrec * sizeof(uint32_t));
    if (!idx) return -1;
    for (size_t i = 0; i < nrec; i++) idx[i] = (uint32_t)(P->rec_start + i);
    g_sort_parsed = P;
    qsort(idx, nrec, sizeof(uint32_t), rec_cmp);
    /* initial groups */
    Group *groups = NULL;
    size_t ngroups = 0, gcap = 0;
    for (size_t i = 0; i < nrec; i++) {
        if (ngroups == 0 || !group_same(P, groups[ngroups - 1].recs[0], idx[i])) {
            if (ngroups == gcap) {
                size_t cap = gcap ? gcap * 2 : 16;
                Group *ng = realloc(groups, cap * sizeof(Group));
                if (!ng) { free(idx); free(groups); return -1; }
                groups = ng;
                gcap = cap;
            }
            memset(&groups[ngroups], 0, sizeof(Group));
            ngroups++;
        }
        if (group_push(&groups[ngroups - 1], idx[i])) { free(idx); goto fail_groups; }
    }
    free(idx);
    if (ngroups > 4096) goto fail_groups;
    /* refine: split on binary fields that unlock a constant field or are keys */
    for (size_t gi = 0; gi < ngroups; gi++) {
        for (;;) {
            if (ngroups >= 60 || groups[gi].n < 16) break;
            Group *g = &groups[gi];
            uint32_t r0 = g->recs[0];
            uint32_t nf = P->rec_nf[r0];
            const Field *f0 = P->fields + P->rec_foff[r0];
            int split_p = -1;
            Slice v0 = { NULL, 0 }, v1 = { NULL, 0 };
            for (uint32_t p = 0; p < nf; p++) {
                if (f0[p].type == P_KEYED) continue;
                v0 = f0[p].val;
                int have_v1 = 0, three = 0;
                for (size_t k = 1; k < g->n; k++) {
                    Slice v = P->fields[P->rec_foff[g->recs[k]] + p].val;
                    if (slice_eq(v, v0)) continue;
                    if (!have_v1) { v1 = v; have_v1 = 1; }
                    else if (!slice_eq(v, v1)) { three = 1; break; }
                }
                if (!have_v1 || three) continue;
                /* split into g0/g1 */
                uint32_t *r0s = malloc(g->n * sizeof(uint32_t));
                uint32_t *r1s = malloc(g->n * sizeof(uint32_t));
                if (!r0s || !r1s) { free(r0s); free(r1s); goto fail_groups; }
                size_t n0 = 0, n1 = 0;
                for (size_t k = 0; k < g->n; k++) {
                    Slice v = P->fields[P->rec_foff[g->recs[k]] + p].val;
                    if (slice_eq(v, v0)) r0s[n0++] = g->recs[k];
                    else r1s[n1++] = g->recs[k];
                }
                if (n0 < 8 || n1 < 8) { free(r0s); free(r1s); continue; }
                /* unlock check */
                int unlock = (f0[p].type == P_KEY);
                if (!unlock) {
                    for (uint32_t q = 0; q < nf && !unlock; q++) {
                        if (q == p) continue;
                        Slice q0 = P->fields[P->rec_foff[r0s[0]] + q].val;
                        int all0 = 1;
                        for (size_t k = 1; k < n0; k++) {
                            if (!slice_eq(P->fields[P->rec_foff[r0s[k]] + q].val, q0)) { all0 = 0; break; }
                        }
                        if (all0) { unlock = 1; break; }
                        Slice q1 = P->fields[P->rec_foff[r1s[0]] + q].val;
                        int all1 = 1;
                        for (size_t k = 1; k < n1; k++) {
                            if (!slice_eq(P->fields[P->rec_foff[r1s[k]] + q].val, q1)) { all1 = 0; break; }
                        }
                        if (all1) unlock = 1;
                    }
                }
                if (!unlock) { free(r0s); free(r1s); continue; }
                /* replace g with g0, append g1 */
                if (ngroups == gcap) {
                    size_t cap = gcap ? gcap * 2 : 16;
                    Group *ng = realloc(groups, cap * sizeof(Group));
                    if (!ng) { free(r0s); free(r1s); goto fail_groups; }
                    groups = ng;
                    gcap = cap;
                }
                Group *ng1 = &groups[ngroups];
                memset(ng1, 0, sizeof(Group));
                ng1->recs = r1s;
                ng1->n = n1;
                ng1->cap = n1;
                ngroups++;
                free(groups[gi].recs);
                groups[gi].recs = r0s;
                groups[gi].n = n0;
                groups[gi].cap = n0;
                split_p = (int)p;
                break;
            }
            if (split_p < 0) break;
        }
    }
    /* sort groups by first record index */
    for (size_t i = 1; i < ngroups; i++) {
        Group tmp = groups[i];
        size_t j = i;
        while (j > 0 && groups[j - 1].recs[0] > tmp.recs[0]) {
            groups[j] = groups[j - 1];
            j--;
        }
        groups[j] = tmp;
    }
    /* record -> shape */
    uint32_t *rec_shape = malloc(P->nrec * sizeof(uint32_t));
    if (!rec_shape) goto fail_groups;
    for (size_t si = 0; si < ngroups; si++)
        for (size_t k = 0; k < groups[si].n; k++)
            rec_shape[groups[si].recs[k]] = (uint32_t)si;
    /* shapes */
    Shape *shapes = calloc(ngroups, sizeof(Shape));
    if (!shapes) { free(rec_shape); goto fail_groups; }
    int32_t *bare_map = malloc(P->labels.count * sizeof(int32_t));
    int32_t *keyed_map = malloc(P->labels.count * sizeof(int32_t));
    uint8_t *keymap_flag = calloc(P->labels.count ? P->labels.count : 1, 1);
    if (!bare_map || !keyed_map || !keymap_flag) {
        free(bare_map); free(keyed_map); free(keymap_flag);
        free(shapes); free(rec_shape); goto fail_groups;
    }
    for (size_t i = 0; i < P->labels.count; i++) bare_map[i] = keyed_map[i] = -1;
    ColSet cs;
    memset(&cs, 0, sizeof(cs));
    KeyMapEnt *keymap = NULL;
    size_t nkeymap = 0, kmcap = 0;
    for (size_t si = 0; si < ngroups; si++) {
        Group *g = &groups[si];
        uint32_t r0 = g->recs[0];
        uint32_t nf = P->rec_nf[r0];
        const Field *f0 = P->fields + P->rec_foff[r0];
        Shape *sh = &shapes[si];
        sh->const_flag = calloc(nf ? nf : 1, 1);
        sh->const_val = calloc(nf ? nf : 1, sizeof(Slice));
        if (!sh->const_flag || !sh->const_val) goto done;
        for (uint32_t p = 0; p < nf; p++) {
            Slice v = f0[p].val;
            int same = 1;
            for (size_t k = 1; k < g->n; k++) {
                if (!slice_eq(P->fields[P->rec_foff[g->recs[k]] + p].val, v)) { same = 0; break; }
            }
            if (same) { sh->const_flag[p] = 1; sh->const_val[p] = v; }
        }
        unsigned key_k = 0;
        for (uint32_t p = 0; p < nf; p++)
            if (f0[p].type == P_KEY && !sh->const_flag[p]) key_k++;
        sh->key_k = key_k;
        sh->kci = UINT32_MAX;
        if (key_k) {
            int ci = colset_new(&cs, key_k);
            if (ci < 0) goto done;
            sh->kci = (uint32_t)ci;
        }
        /* new skeleton + descriptors */
        const uint8_t *oskel = P->skels.p[P->rec_skel[r0]];
        size_t oskel_len = P->skels.n[P->rec_skel[r0]];
        Buf nskel;
        buf_init(&nskel);
        Desc *desc = NULL;
        size_t ndesc = 0, dcap = 0;
        size_t sp = 0;
        int has_last_const = 0;
        for (uint32_t p = 0; p < nf; p++) {
            size_t z = sp;
            while (z < oskel_len && oskel[z] != 0) z++;
            if (z >= oskel_len) { buf_free(&nskel); free(desc); goto done; }
            if (buf_append(&nskel, oskel + sp, z - sp)) { buf_free(&nskel); free(desc); goto done; }
            sp = z + 1;
            if (sh->const_flag[p]) {
                if (buf_append(&nskel, sh->const_val[p].p, sh->const_val[p].n)) {
                    buf_free(&nskel); free(desc); goto done;
                }
                if (f0[p].type == P_KEY) { has_last_const = 1; }
            } else {
                if (buf_put(&nskel, 0)) { buf_free(&nskel); free(desc); goto done; }
                if (ndesc == dcap) {
                    size_t cap = dcap ? dcap * 2 : 8;
                    Desc *nd = realloc(desc, cap * sizeof(Desc));
                    if (!nd) { buf_free(&nskel); free(desc); goto done; }
                    desc = nd;
                    dcap = cap;
                }
                Desc d = { 0, 0 };
                if (f0[p].type == P_BARE) {
                    uint32_t lab = f0[p].label;
                    int ci = bare_map[lab];
                    if (ci < 0) {
                        ci = colset_new(&cs, 0);
                        if (ci < 0) { buf_free(&nskel); free(desc); goto done; }
                        bare_map[lab] = ci;
                    }
                    d.type = P_BARE; d.col = (uint32_t)ci;
                } else if (f0[p].type == P_KEY) {
                    d.type = P_KEY; d.col = sh->kci;
                    has_last_const = 0;
                } else {
                    uint32_t lab = f0[p].label;
                    if (has_last_const) {
                        int ci = keyed_map[lab];
                        if (ci < 0) {
                            ci = colset_new(&cs, 0);
                            if (ci < 0) { buf_free(&nskel); free(desc); goto done; }
                            keyed_map[lab] = ci;
                        }
                        d.type = P_FIXED; d.col = (uint32_t)ci;
                    } else {
                        d.type = P_KEYED; d.col = sh->kci;
                    }
                }
                desc[ndesc++] = d;
            }
        }
        if (buf_append(&nskel, oskel + sp, oskel_len - sp)) { buf_free(&nskel); free(desc); goto done; }
        sh->skel = nskel.data;
        sh->skel_len = nskel.len;
        sh->desc = desc;
        sh->ndesc = ndesc;
    }
    /* column values in record order */
    for (size_t ri = P->rec_start; ri < P->nrec; ri++) {
        uint32_t si = rec_shape[ri];
        Shape *sh = &shapes[si];
        const Field *f = P->fields + P->rec_foff[ri];
        uint32_t nf = P->rec_nf[ri];
        size_t di = 0;
        for (uint32_t p = 0; p < nf; p++) {
            if (sh->const_flag[p]) continue;
            Desc d = sh->desc[di];
            if (f[p].type == P_BARE || f[p].type == P_KEY) {
                if (sv_push(&cs.cols[d.col], f[p].val)) goto done;
                di++;
            } else {
                if (d.type == P_FIXED) {
                    if (sv_push(&cs.cols[d.col], f[p].val)) goto done;
                } else {
                    uint32_t lab = f[p].label;
                    int ci = keyed_map[lab];
                    if (ci < 0) {
                        ci = colset_new(&cs, 0);
                        if (ci < 0) goto done;
                        keyed_map[lab] = ci;
                    }
                    if (!keymap_flag[lab]) {
                        keymap_flag[lab] = 1;
                        if (nkeymap == kmcap) {
                            size_t cap = kmcap ? kmcap * 2 : 16;
                            KeyMapEnt *nk = realloc(keymap, cap * sizeof(KeyMapEnt));
                            if (!nk) goto done;
                            keymap = nk;
                            kmcap = cap;
                        }
                        keymap[nkeymap].label = lab;
                        keymap[nkeymap].col = (uint32_t)ci;
                        nkeymap++;
                    }
                    if (sv_push(&cs.cols[ci], f[p].val)) goto done;
                }
                di++;
            }
        }
    }
    /* serialize */
    if (buf_put_varint(out, ngroups)) goto done;
    for (size_t si = 0; si < ngroups; si++) {
        Shape *sh = &shapes[si];
        if (buf_put_bytes(out, sh->skel, sh->skel_len)) goto done;
        if (buf_put_varint(out, sh->ndesc)) goto done;
        for (size_t k = 0; k < sh->ndesc; k++) {
            if (buf_put(out, sh->desc[k].type) || buf_put_varint(out, sh->desc[k].col)) goto done;
        }
    }
    if (buf_put_varint(out, nrec)) goto done;
    if (ngroups <= 256) {
        if (buf_put(out, 1)) goto done;
        for (size_t ri = P->rec_start; ri < P->nrec; ri++)
            if (buf_put(out, (uint8_t)rec_shape[ri])) goto done;
    } else {
        if (buf_put(out, 0)) goto done;
        for (size_t ri = P->rec_start; ri < P->nrec; ri++)
            if (buf_put_varint(out, rec_shape[ri])) goto done;
    }
    if (buf_put_varint(out, nkeymap)) goto done;
    for (size_t k = 0; k < nkeymap; k++) {
        uint32_t lab = keymap[k].label;
        if (buf_put_bytes(out, P->labels.p[lab], P->labels.n[lab])) goto done;
        if (buf_put_varint(out, keymap[k].col)) goto done;
    }
    if (cs.ncols > 65536) goto done;
    size_t hdr_len = out->len;
    if (buf_put_varint(out, cs.ncols)) goto done;
    uint64_t total_est = est_bits_q12(out->data, hdr_len);
    for (size_t ci = 0; ci < cs.ncols; ci++) {
        size_t blob_len = 0;
        uint64_t est = 0;
        uint8_t *blob = encode_col(&cs.cols[ci], cs.col_key_k[ci], &blob_len, &est);
        if (!blob) goto done;
        int werr = buf_put_bytes(out, blob, blob_len);
        free(blob);
        if (werr) goto done;
        total_est += est;
    }
    *est_out = total_est;
    rc = 0;
done:
    free(bare_map); free(keyed_map); free(keymap_flag); free(keymap);
    colset_free(&cs);
    for (size_t si = 0; si < ngroups; si++) {
        free(shapes[si].skel);
        free(shapes[si].desc);
        free(shapes[si].const_flag);
        free(shapes[si].const_val);
    }
    free(shapes);
    free(rec_shape);
fail_groups:
    for (size_t i = 0; i < ngroups; i++) free(groups[i].recs);
    free(groups);
    return rc;
}

/* ------------------------------------------------------------------ */
/* Bundle decoder + expander                                           */
/* ------------------------------------------------------------------ */
typedef struct {
    uint8_t *skel;
    size_t skel_len;
    Desc *desc;
    size_t ndesc;
} DShape;

typedef struct {
    uint8_t *key;
    size_t key_len;
    uint32_t col;
} DKeyMap;

static void free_dshapes(DShape *shapes, size_t n) {
    if (!shapes) return;
    for (size_t i = 0; i < n; i++) {
        free(shapes[i].skel);
        free(shapes[i].desc);
    }
    free(shapes);
}

static int parse_bundle(Rd *r, const uint8_t *pre, size_t pre_len,
                        size_t orig_len, uint8_t **outp, size_t *outlenp) {
    uint64_t nsh64;
    if (rd_varint(r, &nsh64)) return -1;
    if (nsh64 == 0 || nsh64 > 4096) { r->err = 1; return -1; }
    size_t nsh = (size_t)nsh64;
    DShape *shapes = calloc(nsh, sizeof(DShape));
    if (!shapes) { r->err = 1; return -1; }
    int rc = -1;
    for (size_t si = 0; si < nsh; si++) {
        const uint8_t *sk; size_t skn;
        if (rd_bytes(r, &sk, &skn)) goto done;
        shapes[si].skel = malloc(skn ? skn : 1);
        if (!shapes[si].skel) { r->err = 1; goto done; }
        if (skn) memcpy(shapes[si].skel, sk, skn);
        shapes[si].skel_len = skn;
        uint64_t nd64;
        if (rd_varint(r, &nd64)) goto done;
        if (nd64 > 65535) { r->err = 1; goto done; }
        size_t nd = (size_t)nd64;
        shapes[si].desc = calloc(nd ? nd : 1, sizeof(Desc));
        if (!shapes[si].desc) { r->err = 1; goto done; }
        shapes[si].ndesc = nd;
        for (size_t k = 0; k < nd; k++) {
            uint8_t t = rd_u8(r);
            uint64_t col;
            if (r->err || t > P_FIXED || rd_varint(r, &col)) { r->err = 1; goto done; }
            if (col > UINT32_MAX) { r->err = 1; goto done; }
            shapes[si].desc[k].type = t;
            shapes[si].desc[k].col = (uint32_t)col;
        }
    }
    uint64_t nrec64;
    if (rd_varint(r, &nrec64)) goto done;
    if (nrec64 > (uint64_t)1 << 32) { r->err = 1; goto done; }
    size_t nrec = (size_t)nrec64;
    uint32_t *shape_ids = malloc((nrec ? nrec : 1) * sizeof(uint32_t));
    if (!shape_ids) { r->err = 1; goto done; }
    uint8_t idmode = rd_u8(r);
    if (r->err) { free(shape_ids); goto done; }
    for (size_t i = 0; i < nrec; i++) {
        uint64_t id;
        if (idmode == 1) id = rd_u8(r);
        else if (rd_varint(r, &id)) { free(shape_ids); goto done; }
        if (r->err || id >= nsh) { free(shape_ids); r->err = 1; goto done; }
        shape_ids[i] = (uint32_t)id;
    }
    uint64_t nk64;
    if (rd_varint(r, &nk64)) { free(shape_ids); goto done; }
    if (nk64 > 65536) { free(shape_ids); r->err = 1; goto done; }
    size_t nk = (size_t)nk64;
    DKeyMap *keymap = calloc(nk ? nk : 1, sizeof(DKeyMap));
    if (!keymap) { free(shape_ids); r->err = 1; goto done; }
    for (size_t k = 0; k < nk; k++) {
        const uint8_t *kp; size_t kn;
        uint64_t col;
        if (rd_bytes(r, &kp, &kn) || rd_varint(r, &col)) {
            for (size_t j = 0; j < k; j++) free(keymap[j].key);
            free(keymap); free(shape_ids); goto done;
        }
        if (col > UINT32_MAX) {
            for (size_t j = 0; j < k; j++) free(keymap[j].key);
            free(keymap); free(shape_ids); r->err = 1; goto done;
        }
        keymap[k].key = malloc(kn ? kn : 1);
        if (!keymap[k].key) {
            for (size_t j = 0; j < k; j++) free(keymap[j].key);
            free(keymap); free(shape_ids); r->err = 1; goto done;
        }
        if (kn) memcpy(keymap[k].key, kp, kn);
        keymap[k].key_len = kn;
        keymap[k].col = (uint32_t)col;
    }
    uint64_t nc64;
    if (rd_varint(r, &nc64)) {
        for (size_t j = 0; j < nk; j++) free(keymap[j].key);
        free(keymap); free(shape_ids); goto done;
    }
    if (nc64 > 65536) {
        for (size_t j = 0; j < nk; j++) free(keymap[j].key);
        free(keymap); free(shape_ids); r->err = 1; goto done;
    }
    size_t ncols = (size_t)nc64;
    DCol *cols = calloc(ncols ? ncols : 1, sizeof(DCol));
    if (!cols) {
        for (size_t j = 0; j < nk; j++) free(keymap[j].key);
        free(keymap); free(shape_ids); r->err = 1; goto done;
    }
    for (size_t ci = 0; ci < ncols; ci++) dcol_init(&cols[ci]);
    /* Every column value expands to at least one output byte (or one
     * separator), so the total element count is bounded by the declared
     * output size; this stops a tiny frame from expanding a column to
     * billions of entries before the output check runs. */
    size_t budget = orig_len > (SIZE_MAX - 1024) / 2 ? SIZE_MAX : orig_len * 2 + 1024;
    size_t used = 0;
    int cols_ok = 1;
    for (size_t ci = 0; ci < ncols; ci++) {
        const uint8_t *blob; size_t blen;
        if (rd_bytes(r, &blob, &blen)) { cols_ok = 0; break; }
        if (decode_col(blob, blen, &cols[ci], budget - used)) { cols_ok = 0; break; }
        used += cols[ci].n;
    }
    if (!cols_ok) {
        for (size_t ci = 0; ci < ncols; ci++) dcol_free(&cols[ci]);
        free(cols);
        for (size_t j = 0; j < nk; j++) free(keymap[j].key);
        free(keymap); free(shape_ids); r->err = 1; goto done;
    }
    /* validate column references */
    int refs_ok = 1;
    for (size_t si = 0; si < nsh && refs_ok; si++) {
        for (size_t k = 0; k < shapes[si].ndesc; k++) {
            if (shapes[si].desc[k].col >= ncols) { refs_ok = 0; break; }
        }
    }
    for (size_t k = 0; k < nk && refs_ok; k++)
        if (keymap[k].col >= ncols) refs_ok = 0;
    if (!refs_ok) {
        for (size_t ci = 0; ci < ncols; ci++) dcol_free(&cols[ci]);
        free(cols);
        for (size_t j = 0; j < nk; j++) free(keymap[j].key);
        free(keymap); free(shape_ids); r->err = 1; goto done;
    }
    /* expand */
    uint8_t *out = malloc(orig_len ? orig_len : 1);
    size_t *cur = calloc(ncols ? ncols : 1, sizeof(size_t));
    if (!out || !cur) {
        free(out); free(cur);
        for (size_t ci = 0; ci < ncols; ci++) dcol_free(&cols[ci]);
        free(cols);
        for (size_t j = 0; j < nk; j++) free(keymap[j].key);
        free(keymap); free(shape_ids); r->err = 1; goto done;
    }
    size_t opos = 0;
    int expand_ok = 1;
    if (pre_len > orig_len) expand_ok = 0;
    if (expand_ok && pre_len) { memcpy(out, pre, pre_len); opos = pre_len; }
    for (size_t ri = 0; ri < nrec && expand_ok; ri++) {
        DShape *sh = &shapes[shape_ids[ri]];
        size_t di = 0;
        Slice last_key = { NULL, 0 };
        for (size_t bi = 0; bi < sh->skel_len && expand_ok; bi++) {
            uint8_t c = sh->skel[bi];
            if (c != 0) {
                if (opos >= orig_len) { expand_ok = 0; break; }
                out[opos++] = c;
                continue;
            }
            if (di >= sh->ndesc) { expand_ok = 0; break; }
            Desc d = sh->desc[di++];
            uint32_t vci;
            if (d.type == P_BARE || d.type == P_FIXED) {
                vci = d.col;
            } else if (d.type == P_KEY) {
                vci = d.col;
                if (cur[vci] >= cols[vci].n) { expand_ok = 0; break; }
                Slice kv = { cols[vci].arena.data + cols[vci].off[cur[vci]], cols[vci].len[cur[vci]] };
                if (opos + kv.n > orig_len) { expand_ok = 0; break; }
                memcpy(out + opos, kv.p, kv.n);
                opos += kv.n;
                cur[vci]++;
                last_key = kv;
                continue;
            } else if (d.type == P_KEYED) {
                int found = -1;
                for (size_t k = 0; k < nk; k++) {
                    if (keymap[k].key_len == last_key.n &&
                        (last_key.n == 0 || memcmp(keymap[k].key, last_key.p, last_key.n) == 0)) {
                        found = (int)k;
                        break;
                    }
                }
                if (found < 0) { expand_ok = 0; break; }
                vci = keymap[found].col;
            } else { expand_ok = 0; break; }
            if (cur[vci] >= cols[vci].n) { expand_ok = 0; break; }
            const uint8_t *vp = cols[vci].arena.data + cols[vci].off[cur[vci]];
            size_t vn = cols[vci].len[cur[vci]];
            if (opos + vn > orig_len) { expand_ok = 0; break; }
            memcpy(out + opos, vp, vn);
            opos += vn;
            cur[vci]++;
        }
        if (expand_ok && di != sh->ndesc) expand_ok = 0;
    }
    if (expand_ok) {
        if (opos != orig_len) expand_ok = 0;
        for (size_t ci = 0; ci < ncols && expand_ok; ci++)
            if (cur[ci] != cols[ci].n) expand_ok = 0;
    }
    free(cur);
    for (size_t ci = 0; ci < ncols; ci++) dcol_free(&cols[ci]);
    free(cols);
    for (size_t j = 0; j < nk; j++) free(keymap[j].key);
    free(keymap);
    free(shape_ids);
    if (!expand_ok) { free(out); r->err = 1; goto done; }
    *outp = out;
    *outlenp = opos;
    rc = 0;
done:
    free_dshapes(shapes, nsh);
    return rc;
}

/* ------------------------------------------------------------------ */
/* Top-level transform                                                 */
/* ------------------------------------------------------------------ */
/* Inputs above this size skip the transform: the parser holds every
 * field slice and both CSV/log candidate bundles in memory, so the cap
 * bounds peak RSS (~30 MB per MiB of input) and auto-trial time on large
 * record files (Silesia nci/samba stay on the NCI_SG path). */
#define PRISM_MAX_INPUT (4u << 20)

uint8_t *prism_transform_encode(const uint8_t *in, size_t inlen, size_t *outlen) {
    if (inlen < 64 || inlen > PRISM_MAX_INPUT || memchr(in, 0, inlen)) return NULL;
    size_t s = 0;
    while (s < inlen && (in[s] == ' ' || in[s] == '\t' || in[s] == '\r' || in[s] == '\n')) s++;
    if (s < inlen && (in[s] == '{' || in[s] == '[')) {
        Parsed P;
        parsed_init(&P);
        Buf body;
        buf_init(&body);
        uint64_t est = 0;
        if (parse_json(in, inlen, &P) == 0 && build_bundle(&P, &body, &est) == 0) {
            Buf out;
            buf_init(&out);
            int ok = buf_append(&out, (const uint8_t *)"PZ2", 3) == 0 &&
                     buf_put(&out, 3) == 0 && buf_put(&out, 0) == 0 &&
                     buf_append(&out, body.data, body.len) == 0;
            parsed_free(&P);
            buf_free(&body);
            if (ok) { *outlen = out.len; return out.data; }
            buf_free(&out);
            return NULL;
        }
        parsed_free(&P);
        buf_free(&body);
    }
    /* CSV and log candidates */
    Parsed Pc, Pl;
    parsed_init(&Pc);
    parsed_init(&Pl);
    Buf pre, bc, bl;
    buf_init(&pre); buf_init(&bc); buf_init(&bl);
    uint64_t est_c = 0, est_l = 0;
    int ok_c = (parse_csv(in, inlen, &Pc, &pre) == 0 && build_bundle(&Pc, &bc, &est_c) == 0);
    int ok_l = (parse_log(in, inlen, &Pl) == 0 && build_bundle(&Pl, &bl, &est_l) == 0);
    if (ok_c) est_c += est_bits_q12(pre.data, pre.len);
    Buf out;
    buf_init(&out);
    int ok = 0;
    if (ok_c && (!ok_l || est_c <= est_l)) {
        ok = buf_append(&out, (const uint8_t *)"PZ2", 3) == 0 &&
             buf_put(&out, 1) == 0 && buf_put(&out, 0) == 0 &&
             buf_put_bytes(&out, pre.data, pre.len) == 0 &&
             buf_append(&out, bc.data, bc.len) == 0;
    } else if (ok_l) {
        ok = buf_append(&out, (const uint8_t *)"PZ2", 3) == 0 &&
             buf_put(&out, 2) == 0 && buf_put(&out, 0) == 0 &&
             buf_append(&out, bl.data, bl.len) == 0;
    }
    parsed_free(&Pc);
    parsed_free(&Pl);
    buf_free(&pre); buf_free(&bc); buf_free(&bl);
    if (!ok) { buf_free(&out); return NULL; }
    *outlen = out.len;
    return out.data;
}

uint8_t *prism_transform_decode(const uint8_t *in, size_t inlen, size_t orig_len,
                                size_t *outlen) {
    if (inlen < 5 || memcmp(in, "PZ2", 3) != 0) return NULL;
    uint8_t kind = in[3];
    Rd r;
    rd_init(&r, in + 5, inlen - 5);
    if (kind == 0) {
        if (r.len != orig_len) return NULL;
        uint8_t *out = malloc(orig_len ? orig_len : 1);
        if (!out) return NULL;
        if (orig_len) memcpy(out, r.p, orig_len);
        *outlen = orig_len;
        return out;
    }
    const uint8_t *pre = NULL;
    size_t pre_len = 0;
    if (kind == 1) {
        if (rd_bytes(&r, &pre, &pre_len)) return NULL;
    } else if (kind != 2 && kind != 3) return NULL;
    uint8_t *out = NULL;
    size_t olen = 0;
    if (parse_bundle(&r, pre, pre_len, orig_len, &out, &olen)) return NULL;
    if (r.pos != r.len) { free(out); return NULL; }
    *outlen = olen;
    return out;
}
