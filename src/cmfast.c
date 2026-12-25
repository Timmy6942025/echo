/* CMFAST: fast PPM coder with a streak match model, record/column
 * contexts and optional BCJ filter (Echo profile 40, lab ECHO-26).
 *
 * Range coder: LZMA-style, reciprocal-multiply division, no hardware
 * divide.  Model: hashed 2-way inline-pair contexts, update exclusion,
 * exclusion with a generation tag array, dense order-0/1 counts with
 * 16-symbol block sums coded in numeric symbol order using incrementally
 * accumulated excluded mass.  Optional streak match model predicts long
 * repeats; optional record mode replaces the top two contexts with
 * column contexts keyed by previous line length, column, previous-line
 * byte(s) and the last two bytes.  Geometry and modes are derived from
 * the declared original length and the payload mode byte, so decoder
 * needs no side channel. */
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>
#include "cmfast.h"
#include "bcj.h"

typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;

#define MAXORD 8
#define TOP (1u << 24)
#define POOL_NONE 0xFFFFFFFFu
#define TOTMAX 4096
#define NCLS 7
#define MATCH_BITS 18
#define MATCH_ENGAGE 16
#define CF_MODE_BASE 0
#define CF_MODE_MATCH 1
#define CF_MODE_RECORD 2

static _Thread_local const char *g_cm_error = "ok";
const char *CMFAST_error(void) { return g_cm_error; }

static u32 divtab[8193];
static int g_tables_ready = 0;
static u16 invtab[64];
static u8 nsbtab[257];
static void init_tables(void) {
    if (g_tables_ready) return;
    g_tables_ready = 1;
    divtab[0] = 0;
    divtab[1] = 0xFFFFFFFFu;
    for (u32 t = 2; t <= 8192; t++) {
        u64 v = (u64)(4294967296.0 / (double)t);
        if (v * t > (1ULL << 32)) v--;
        divtab[t] = (u32)v;
    }
    for (int i = 0; i < 64; i++) invtab[i] = (u16)(65536u / (u32)(i + 2));
    for (u32 n = 1; n <= 256; n++) {
        u32 b;
        if (n <= 4) b = n - 1;
        else if (n <= 8) b = 4;
        else if (n <= 16) b = 5;
        else if (n <= 32) b = 6;
        else b = 7;
        nsbtab[n] = (u8)b;
    }
}
/* ---------------- range coder ---------------- */
typedef struct {
    u8 *buf; size_t len, cap; int over;
    u64 low; u32 range; u8 cache; u64 cacheSize;
    const u8 *in; size_t inlen, inpos; u32 code;
} RC;
static inline void rc_out(RC *r, u8 b) {
    if (r->len < r->cap) r->buf[r->len++] = b;
    else r->over = 1;
}
static inline void rc_shift_low(RC *r) {
    if ((u32)r->low < 0xFF000000u || (r->low >> 32) != 0) {
        u8 t = r->cache;
        u8 carry = (u8)(r->low >> 32);
        do { rc_out(r, (u8)(t + carry)); t = 0xFF; } while (--r->cacheSize != 0);
        r->cache = (u8)((u32)r->low >> 24);
    }
    r->cacheSize++;
    r->low = (u32)r->low << 8;
}
static inline void rc_renorm_enc(RC *r) { while (r->range < TOP) { r->range <<= 8; rc_shift_low(r); } }
static inline u8 rc_in(RC *r) { return r->inpos < r->inlen ? r->in[r->inpos++] : 0; }
static inline void rc_renorm_dec(RC *r) { while (r->range < TOP) { r->range <<= 8; r->code = (r->code << 8) | rc_in(r); } }
static void rc_enc_init(RC *r, u8 *buf, size_t cap) {
    memset(r, 0, sizeof *r);
    r->buf = buf; r->cap = cap;
    r->range = 0xFFFFFFFFu; r->cacheSize = 1;
}
static void rc_dec_init(RC *r, const u8 *in, size_t len) {
    memset(r, 0, sizeof *r);
    r->range = 0xFFFFFFFFu; r->in = in; r->inlen = len;
    for (int i = 0; i < 5; i++) r->code = (r->code << 8) | rc_in(r);
}
static void rc_flush(RC *r) { for (int i = 0; i < 5; i++) rc_shift_low(r); }
static inline void enc_bit(RC *r, int bit, u32 p1) {
    u32 bound = (r->range >> 12) * (4096 - p1);
    if (bit) { r->low += bound; r->range -= bound; } else r->range = bound;
    rc_renorm_enc(r);
}
static inline int dec_bit(RC *r, u32 p1) {
    u32 bound = (r->range >> 12) * (4096 - p1);
    int bit;
    if (r->code < bound) { r->range = bound; bit = 0; }
    else { r->code -= bound; r->range -= bound; bit = 1; }
    rc_renorm_dec(r);
    return bit;
}
static inline u32 sym_rd(const RC *r, u32 tot) { return (u32)(((u64)r->range * divtab[tot]) >> 32); }
static inline void enc_sym_rd(RC *r, u32 cum, u32 freq, u32 rd) {
    r->low += (u64)cum * rd; r->range = freq * rd; rc_renorm_enc(r);
}
static inline void dec_sym_done(RC *r, u32 cumprod, u32 freq, u32 rd) {
    r->code -= cumprod; r->range = freq * rd; rc_renorm_dec(r);
}

/* ---------------- model ---------------- */
typedef struct {
    u32 tag;
    u32 meta; /* total:16 | nsym:9 | cls:7 */
    union { u32 off; u16 inl[2]; } p;
    u32 pad;
} Ctx;
#define CTX_TOTAL(c) ((c)->meta & 0xFFFFu)
#define CTX_NSYM(c) (((c)->meta >> 16) & 0x1FFu)
#define CTX_CLS(c) ((c)->meta >> 25)
#define CTX_SET(c, t, n, cl) ((c)->meta = (u32)(t) | ((u32)(n) << 16) | ((u32)(cl) << 25))

#define ESC_NSB 8
#define ESC_TOTB 14
static const u16 nsb_rep[ESC_NSB] = { 1, 2, 3, 4, 6, 12, 24, 64 };
static const u16 totb_rep[ESC_TOTB] = { 0, 1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2048, 4096 };
static inline u32 tot_bucket_fast(u32 t) { return t ? 32u - (u32)__builtin_clz(t) : 0; }

typedef struct {
    Ctx *tab; u32 nbuckets, tabmask; u32 shift;
    u16 *pool; u32 pool_cap, pool_used; u32 free_head[NCLS];
    u16 *o1cnt;   /* 256*256 dense counts */
    u16 *o1blk;   /* 256*16 block sums */
    u8 *o1list;   /* 256*256 symbol order (for escape exclusion) */
    u32 o1n[256], o1tot[256];
    u16 o0cnt[256], o0blk[16];
    u32 o0n, o0tot;
    u32 H[MAXORD + 1];
    u8 prev1; u32 pos;
    u8 ex[256]; u32 gen;
    /* per-byte exclusion accumulators (reset each byte) */
    u32 ex0sum, ex1sum, ex1n;
    u16 ex0blk[16], ex1blk[16];
    u16 esc_p[(MAXORD+1) * ESC_NSB * ESC_TOTB];
    u8 esc_n[(MAXORD+1) * ESC_NSB * ESC_TOTB];
    u32 *mtab;
    u8 *hist;
    u64 last8;
    u32 mcand, mrun;
    int mactive;
    u16 mp_p[16];
    u8 mp_n[16];
    /* record/column state */
    u8 prevl[256], prevl2[256], curline[256];
    u32 col, cur_len, prev_len;
    int order, use_match, rec;
    u32 ring_mask;
} Model;
static inline u32 mix32(u32 x) {
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}
static inline u32 hash_last8(u64 v) {
    v *= 0x9E3779B97F4A7C15ull;
    return (u32)(v >> (64 - MATCH_BITS));
}
static inline int mbucket(u32 run) {
    if (run < 8) return (int)run;
    if (run < 16) return 8 + (int)((run - 8) >> 1);
    if (run < 32) return 12;
    if (run < 64) return 13;
    if (run < 128) return 14;
    return 15;
}
static inline int match_pred(Model *m, u32 *predp) {
    if (!m->mactive || m->mcand >= m->pos ||
        m->pos - m->mcand > m->ring_mask) { m->mactive = 0; return 0; }
    *predp = m->hist[m->mcand & m->ring_mask];
    return 1;
}
static inline void match_after(Model *m, int had_pred, u8 pred, u8 b) {
    u32 pos = m->pos;
    if (had_pred && pred == b) {
        m->mcand++;
        if (m->mrun < 255) m->mrun++;
        if (pos >= 8) {
            u32 h = hash_last8(m->last8);
            m->mtab[h] = pos;
        }
        return;
    }
    m->mrun = 0; m->mactive = 0;
    if (pos >= 8) {
        u32 h = hash_last8(m->last8);
        u32 hc = m->mtab[h];
        m->mtab[h] = pos;
        if (hc != 0 && hc < pos && pos - hc <= m->ring_mask) {
            m->mcand = hc; m->mactive = 1;
        }
    }
}
static inline void mp_update(Model *m, u32 idx, int hit) {
    int p = m->mp_p[idx];
    int delta = (hit ? 4095 : 0) - p;
    p += (delta * (int)invtab[m->mp_n[idx]]) >> 16;
    if (p < 8) p = 8;
    if (p > 4088) p = 4088;
    m->mp_p[idx] = (u16)p;
    if (m->mp_n[idx] < 63) m->mp_n[idx]++;
}

static int model_init(Model *m, u32 hb, u32 pool_pairs, int order,
                      int use_match, int rec, size_t n) {
    memset(m, 0, sizeof *m);
    m->order = order; m->use_match = use_match; m->rec = rec;
    m->nbuckets = 1u << hb; m->tabmask = m->nbuckets - 1; m->shift = 32 - hb;
    m->tab = (Ctx *)calloc((size_t)m->nbuckets * 2, sizeof(Ctx));
    m->pool = (u16 *)malloc((size_t)pool_pairs * sizeof(u16));
    m->o1cnt = (u16 *)calloc(256 * 256, sizeof(u16));
    m->o1blk = (u16 *)calloc(256 * 16, sizeof(u16));
    m->o1list = (u8 *)malloc(256 * 256);
    if (!m->tab || !m->pool || !m->o1cnt || !m->o1blk || !m->o1list) goto oom;
    if (use_match) {
        size_t rs = 1;
        while (rs < n && rs < (size_t)1 << 26) rs <<= 1;
        if (rs < 4096) rs = 4096;
        m->ring_mask = (u32)(rs - 1);
        m->mtab = (u32 *)calloc((size_t)1 << MATCH_BITS, sizeof(u32));
        m->hist = (u8 *)calloc(rs, 1);
        if (!m->mtab || !m->hist) goto oom;
        for (int i = 0; i < 16; i++) { m->mp_p[i] = 3482; m->mp_n[i] = 0; }
    }
    m->pool_cap = pool_pairs;
    for (int i = 0; i < NCLS; i++) m->free_head[i] = POOL_NONE;
    for (u32 k = 0; k <= MAXORD; k++)
        for (u32 nb = 0; nb < ESC_NSB; nb++)
            for (u32 tb = 0; tb < ESC_TOTB; tb++) {
                u32 idx = (k * ESC_NSB + nb) * ESC_TOTB + tb;
                u32 nr = nsb_rep[nb], tr = totb_rep[tb];
                u32 p = (u32)(((u64)(nr << 16) * divtab[nr + tr]) >> 32);
                if (p < 16) p = 16;
                if (p > 65520) p = 65520;
                m->esc_p[idx] = (u16)p;
                m->esc_n[idx] = 0;
            }
    return 0;
oom:
    free(m->tab); free(m->pool); free(m->o1cnt); free(m->o1blk); free(m->o1list);
    free(m->mtab); free(m->hist);
    memset(m, 0, sizeof *m);
    return -1;
}
static void model_free(Model *m) {
    free(m->tab); free(m->pool); free(m->o1cnt); free(m->o1blk); free(m->o1list);
    free(m->mtab); free(m->hist);
    memset(m, 0, sizeof *m);
}

static inline u32 pool_alloc(Model *m, int cls) {
    u32 fh = m->free_head[cls];
    if (fh != POOL_NONE) {
        u16 *p = m->pool + fh;
        m->free_head[cls] = (u32)p[0] | ((u32)p[1] << 16);
        return fh;
    }
    u32 need = 4u << cls;
    if (m->pool_used + need > m->pool_cap) return POOL_NONE;
    u32 off = m->pool_used; m->pool_used += need;
    return off;
}
static inline void pool_free(Model *m, int cls, u32 off) {
    u16 *p = m->pool + off;
    u32 h = m->free_head[cls];
    p[0] = (u16)h; p[1] = (u16)(h >> 16);
    m->free_head[cls] = off;
}
static inline void ctx_slot(const Model *m, int k, u32 *bucket, u32 *tag) {
    u32 h = m->H[k];
    *bucket = h >> m->shift;
    u32 t = h ^ ((u32)k * 0x85EBCA6Bu);
    *tag = t ? t : 1;
}
static inline Ctx *ctx_find(Model *m, u32 bucket, u32 tag, int create) {
    Ctx *a = &m->tab[(size_t)bucket << 1];
    if (a->tag == tag) return a;
    Ctx *b = a + 1;
    if (b->tag == tag) return b;
    if (!create) return NULL;
    Ctx *v = (CTX_TOTAL(a) <= CTX_TOTAL(b)) ? a : b;
    if (v->tag && CTX_NSYM(v) > 2) pool_free(m, (int)CTX_CLS(v), v->p.off);
    v->tag = tag; v->p.off = 0; v->meta = 0;
    return v;
}
static void ctx_rescale(Model *m, Ctx *c) {
    u32 n = CTX_NSYM(c), tot = 0;
    u16 *pl = (n <= 2) ? c->p.inl : m->pool + c->p.off;
    for (u32 i = 0; i < n; i++) {
        u32 v = pl[i];
        u32 cc = ((v >> 8) + 1) >> 1;
        pl[i] = (u16)((v & 0xFF) | (cc << 8));
        tot += cc;
    }
    CTX_SET(c, tot, n, CTX_CLS(c));
}
static void ctx_add_slow(Model *m, Ctx *c, u8 b) {
    u32 n = CTX_NSYM(c), tot = CTX_TOTAL(c);
    u16 v = (u16)(b | (1u << 8));
    if (n <= 2) {
        if (n == 0) c->p.inl[0] = v;
        else if (n == 1) c->p.inl[1] = v;
        else {
            u32 off = pool_alloc(m, 0);
            if (off == POOL_NONE) return;
            m->pool[off] = c->p.inl[0];
            m->pool[off + 1] = c->p.inl[1];
            m->pool[off + 2] = v;
            c->p.off = off;
        }
        c->meta += 0x10001;
        return;
    }
    int cls = (int)CTX_CLS(c);
    if (n == (4u << cls)) {
        if (cls + 1 >= NCLS) return;
        u32 off = pool_alloc(m, cls + 1);
        if (off == POOL_NONE) return;
        memcpy(m->pool + off, m->pool + c->p.off, n * sizeof(u16));
        pool_free(m, cls, c->p.off);
        c->p.off = off; cls++;
    }
    m->pool[c->p.off + n] = v;
    CTX_SET(c, tot + 1, n + 1, cls);
}
static inline void ctx_update(Model *m, Ctx *c, u8 b) {
    u32 n = CTX_NSYM(c);
    if (n == 0) { ctx_add_slow(m, c, b); return; }
    if (n == 1) {
        u32 v = c->p.inl[0];
        if ((v & 0xFF) == b) {
            if ((v >> 8) == 255 || CTX_TOTAL(c) >= TOTMAX) { ctx_rescale(m, c); v = c->p.inl[0]; }
            c->p.inl[0] = (u16)(v + 0x100);
            c->meta++;
        } else ctx_add_slow(m, c, b);
        return;
    }
    if (n == 2) {
        u32 v0 = c->p.inl[0], v1 = c->p.inl[1];
        if ((v0 & 0xFF) == b) {
            if ((v0 >> 8) == 255 || CTX_TOTAL(c) >= TOTMAX) { ctx_rescale(m, c); v0 = c->p.inl[0]; }
            c->p.inl[0] = (u16)(v0 + 0x100);
        } else if ((v1 & 0xFF) == b) {
            if ((v1 >> 8) == 255 || CTX_TOTAL(c) >= TOTMAX) { ctx_rescale(m, c); v1 = c->p.inl[1]; }
            c->p.inl[1] = (u16)(v1 + 0x100);
        } else { ctx_add_slow(m, c, b); return; }
        c->meta++;
        return;
    }
    u16 *pl = m->pool + c->p.off;
    for (u32 i = 0; i < n; i++) {
        u32 v = pl[i];
        if ((v & 0xFF) == b) {
            if ((v >> 8) == 255 || CTX_TOTAL(c) >= TOTMAX) { ctx_rescale(m, c); v = pl[i]; }
            pl[i] = (u16)(v + 0x100);
            c->meta++;
            return;
        }
    }
    ctx_add_slow(m, c, b);
}

static void o1_rescale(Model *m, u32 c1) {
    u16 *cnt = m->o1cnt + ((size_t)c1 << 8);
    u16 *blk = m->o1blk + ((size_t)c1 << 4);
    for (u32 j = 0; j < 16; j++) blk[j] = 0;
    for (u32 s = 0; s < 256; s++) {
        u32 cc = ((u32)cnt[s] + 1) >> 1;
        cnt[s] = (u16)cc;
        blk[s >> 4] = (u16)(blk[s >> 4] + cc);
    }
    m->o1tot[c1] = blk[0] + blk[1] + blk[2] + blk[3] + blk[4] + blk[5] + blk[6] + blk[7]
                 + blk[8] + blk[9] + blk[10] + blk[11] + blk[12] + blk[13] + blk[14] + blk[15];
}
static inline void o1_update(Model *m, u32 c1, u8 b) {
    u16 *cnt = m->o1cnt + ((size_t)c1 << 8);
    u32 cc = cnt[b];
    if (cc) {
        if (cc == 255 || m->o1tot[c1] >= TOTMAX) { o1_rescale(m, c1); cc = cnt[b]; }
        cnt[b] = (u16)(cc + 1);
    } else {
        u32 n = m->o1n[c1];
        if (n >= 256) return;
        m->o1list[((size_t)c1 << 8) + n] = b;
        m->o1n[c1] = n + 1;
        cnt[b] = 1;
    }
    m->o1blk[((size_t)c1 << 4) + (b >> 4)]++;
    m->o1tot[c1]++;
}
static void o0_rescale(Model *m) {
    u32 tot = 0;
    for (u32 j = 0; j < 16; j++) m->o0blk[j] = 0;
    for (u32 s = 0; s < 256; s++) {
        u32 cc = ((u32)m->o0cnt[s] + 1) >> 1;
        m->o0cnt[s] = (u16)cc;
        m->o0blk[s >> 4] = (u16)(m->o0blk[s >> 4] + cc);
        tot += cc;
    }
    m->o0tot = tot;
}
static inline void o0_update(Model *m, u8 b) {
    u32 cc = m->o0cnt[b];
    if (cc) {
        if (cc == 255 || m->o0tot >= TOTMAX) { o0_rescale(m); cc = m->o0cnt[b]; }
        m->o0cnt[b] = (u16)(cc + 1);
    } else {
        if (m->o0n < 256) m->o0n++;
        m->o0cnt[b] = 1;
    }
    m->o0blk[b >> 4]++;
    m->o0tot++;
}
static inline void push_byte(Model *m, u8 b) {
    if (m->use_match) {
        m->hist[m->pos & m->ring_mask] = b;
        m->last8 = (m->last8 << 8) | b;
    }
    int roll = m->rec ? 6 : m->order;
    int lim = (int)m->pos + 1;
    if (lim > roll) lim = roll;
    for (int k = lim; k >= 1; k--)
        m->H[k] = (m->H[k - 1] ^ (u32)b) * 0x9E3779B1u;
    if (m->rec) {
        if (b == '\n') {
            memcpy(m->prevl2, m->prevl, 256);
            memcpy(m->prevl, m->curline, 256);
            memset(m->curline, 0, 256);
            m->prev_len = m->cur_len > 255 ? 255 : m->cur_len;
            m->col = 0; m->cur_len = 0;
        } else {
            if (m->col < 255) m->curline[m->col] = b;
            if (m->col < 511) m->col++;
            if (m->cur_len < 255) m->cur_len++;
        }
        u32 colc = m->col > 255 ? 255 : m->col;
        u32 type = m->prev_len;
        u32 pc = m->prevl[colc];
        u32 pc2 = m->prevl2[colc];
        u32 c1 = mix32((type << 24) | (colc << 16) | (pc << 8) |
                       (b ^ (m->prev1 * 3)));
        u32 c2 = mix32((type << 24) | (colc << 16) | (pc << 8) | pc2);
        m->H[8] = c1;
        m->H[7] = c2;
    }
    m->prev1 = b; m->pos++;
}
static inline u32 esc_idx(int k, u32 n, u32 tot) {
    return ((u32)k * ESC_NSB + nsbtab[n]) * ESC_TOTB + tot_bucket_fast(tot);
}
static inline void esc_upd_idx(Model *m, u32 idx, int escaped) {
    int p = m->esc_p[idx];
    int delta = (escaped ? 65535 : 0) - p;
    p += (delta * (int)invtab[m->esc_n[idx]]) >> 16;
    if (p < 8) p = 8;
    if (p > 65527) p = 65527;
    m->esc_p[idx] = (u16)p;
    if (m->esc_n[idx] < 63) m->esc_n[idx]++;
}
static inline u32 esc_p12(u32 p16) { return (p16 + 8) >> 4; }

/* exclusion add for symbols excluded by orders >= 2: update tags and
 * both order accumulators (order-1 row is for prev1 = m->prev1). */
static inline void excl_add(Model *m, u32 sym) {
    u8 g = (u8)m->gen;
    if (m->ex[sym] == g) return;
    m->ex[sym] = g;
    u32 c0 = m->o0cnt[sym];
    m->ex0sum += c0;
    m->ex0blk[sym >> 4] = (u16)(m->ex0blk[sym >> 4] + c0);
    u32 c1 = m->o1cnt[((size_t)m->prev1 << 8) + sym];
    m->ex1sum += c1;
    m->ex1blk[sym >> 4] = (u16)(m->ex1blk[sym >> 4] + c1);
    m->ex1n += (c1 != 0);
}
/* exclusion add after order-1 escape: only order-0 accumulators matter */
static inline void excl_add_o0(Model *m, u32 sym) {
    u8 g = (u8)m->gen;
    if (m->ex[sym] == g) return;
    m->ex[sym] = g;
    u32 c0 = m->o0cnt[sym];
    m->ex0sum += c0;
    m->ex0blk[sym >> 4] = (u16)(m->ex0blk[sym >> 4] + c0);
}

/* ---------------- context scans ---------------- */
typedef struct { u32 tot, cum, cnt, neff; int found; } Scan;
static inline void scan_enc(Model *m, const u16 *pl, u32 n, u8 b, Scan *s) {
    u8 *ex = m->ex;
    u8 g = (u8)m->gen;
    const u16 *o1row = m->o1cnt + ((size_t)m->prev1 << 8);
    s->tot = 0; s->cum = 0; s->cnt = 0; s->neff = 0; s->found = 0;
    if (n == 1) {
        u32 v = pl[0], sym = v & 0xFF;
        if (ex[sym] == g) return;
        ex[sym] = g;
        u32 oc0 = m->o0cnt[sym];
        m->ex0sum += oc0; m->ex0blk[sym >> 4] = (u16)(m->ex0blk[sym >> 4] + oc0);
        u32 oc1 = o1row[sym];
        m->ex1sum += oc1; m->ex1blk[sym >> 4] = (u16)(m->ex1blk[sym >> 4] + oc1); m->ex1n += (oc1 != 0);
        u32 cc = v >> 8;
        s->tot = cc; s->neff = 1; s->cnt = cc;
        if (sym == b) s->found = 1;
        return;
    }
    if (n == 2) {
        u32 v0 = pl[0], v1 = pl[1];
        u32 s0 = v0 & 0xFF, s1 = v1 & 0xFF;
        if (ex[s0] != g) {
            ex[s0] = g;
            u32 oc0 = m->o0cnt[s0];
            m->ex0sum += oc0; m->ex0blk[s0 >> 4] = (u16)(m->ex0blk[s0 >> 4] + oc0);
            u32 oc1 = o1row[s0];
            m->ex1sum += oc1; m->ex1blk[s0 >> 4] = (u16)(m->ex1blk[s0 >> 4] + oc1); m->ex1n += (oc1 != 0);
            u32 c0 = v0 >> 8;
            if (s0 == b) { s->found = 1; s->cum = s->tot; s->cnt = c0; }
            s->tot += c0; s->neff++;
        }
        if (ex[s1] != g) {
            ex[s1] = g;
            u32 oc0 = m->o0cnt[s1];
            m->ex0sum += oc0; m->ex0blk[s1 >> 4] = (u16)(m->ex0blk[s1 >> 4] + oc0);
            u32 oc1 = o1row[s1];
            m->ex1sum += oc1; m->ex1blk[s1 >> 4] = (u16)(m->ex1blk[s1 >> 4] + oc1); m->ex1n += (oc1 != 0);
            u32 c1 = v1 >> 8;
            if (s1 == b) { s->found = 1; s->cum = s->tot; s->cnt = c1; }
            s->tot += c1; s->neff++;
        }
        return;
    }
    u32 tot = 0, neff = 0, cum = 0, cnt = 0, found = 0;
    for (u32 i = 0; i < n; i++) {
        u32 v = pl[i], sym = v & 0xFF, cc = v >> 8;
        u32 ok = (ex[sym] != g);
        if (ok) {
            ex[sym] = g;
            u32 oc0 = m->o0cnt[sym];
            m->ex0sum += oc0; m->ex0blk[sym >> 4] = (u16)(m->ex0blk[sym >> 4] + oc0);
            u32 oc1 = o1row[sym];
            m->ex1sum += oc1; m->ex1blk[sym >> 4] = (u16)(m->ex1blk[sym >> 4] + oc1); m->ex1n += (oc1 != 0);
        }
        u32 isb = ok & (u32)(sym == b);
        cum = isb ? tot : cum;
        cnt = isb ? cc : cnt;
        found |= isb;
        tot += cc & (0u - ok);
        neff += ok;
    }
    s->tot = tot; s->neff = neff; s->cum = cum; s->cnt = cnt; s->found = (int)found;
}
static inline void scan_dec_pre(const u16 *pl, u32 n, const u8 *ex, u8 g, u32 *totp, u32 *neffp) {
    if (n == 1) {
        u32 v = pl[0], sym = v & 0xFF;
        if (ex[sym] == g) { *totp = 0; *neffp = 0; return; }
        *totp = v >> 8; *neffp = 1;
        return;
    }
    if (n == 2) {
        u32 v0 = pl[0], v1 = pl[1];
        u32 tot = 0, ne = 0;
        if (ex[v0 & 0xFF] != g) { tot += v0 >> 8; ne++; }
        if (ex[v1 & 0xFF] != g) { tot += v1 >> 8; ne++; }
        *totp = tot; *neffp = ne;
        return;
    }
    u32 tot = 0, ne = 0;
    for (u32 i = 0; i < n; i++) {
        u32 v = pl[i];
        u32 ok = (ex[v & 0xFF] != g);
        tot += (v >> 8) & (0u - ok);
        ne += ok;
    }
    *totp = tot; *neffp = ne;
}
static inline u8 scan_dec_find(const RC *r, const u16 *pl, u32 n, const u8 *ex, u8 g, u32 tot, u32 *cumprod, u32 *freq) {
    u32 rd = sym_rd(r, tot);
    u32 diff = r->code, acc = 0;
    for (u32 i = 0; i < n; i++) {
        u32 v = pl[i], sym = v & 0xFF, cc = v >> 8;
        u32 ok = (ex[sym] != g);
        u32 step = cc * rd;
        u32 nacc = acc + step;
        if (ok & (u32)(diff < nacc)) { *cumprod = acc; *freq = cc; return (u8)sym; }
        acc += step & (0u - ok);
    }
    *cumprod = 0; *freq = 1;
    return 0;
}
static inline u8 only_sym(const u16 *pl, u32 n, const u8 *ex, u8 g) {
    for (u32 i = 0; i < n; i++) {
        u32 sym = pl[i] & 0xFF;
        if (ex[sym] != g) return (u8)sym;
    }
    return 0;
}
static inline u32 excl_count(const u8 *ex, u8 g) {
    u32 c = 0;
    for (u32 s = 0; s < 256; s++) c += (ex[s] == g);
    return c;
}

#define trf(...) ((void)0)

/* ---------------- encode ---------------- */
static void enc_byte(Model *m, RC *r, u8 b) {
    u8 g = (u8)++m->gen;
    if (!g) { memset(m->ex, 0, 256); g = (u8)(m->gen = 1); }
    u8 *ex = m->ex;
    m->ex0sum = m->ex1sum = m->ex1n = 0;
    memset(m->ex0blk, 0, sizeof(m->ex0blk));
    memset(m->ex1blk, 0, sizeof(m->ex1blk));
    u32 mpred = 0;
    int mhas = 0;
    if (m->use_match) mhas = match_pred(m, &mpred);
    if (mhas && m->mrun >= MATCH_ENGAGE) {
        int bucket = mbucket(m->mrun);
        u32 p12 = m->mp_p[bucket];
        int hit = (mpred == b);
        enc_bit(r, hit, p12);
        mp_update(m, (u32)bucket, hit);
        if (hit) {
            o0_update(m, b);
            if (m->pos >= 1) o1_update(m, m->prev1, b);
            push_byte(m, b);
            match_after(m, 1, (u8)mpred, b);
            return;
        }
        excl_add(m, mpred);
    }
    u32 c1 = m->prev1;
    int maxk = m->pos < (u32)m->order ? (int)m->pos : m->order;
    u32 bucket[MAXORD + 1], tag[MAXORD + 1];
    Ctx *chain[MAXORD + 1];
    for (int k = 0; k <= MAXORD; k++) chain[k] = NULL;
    for (int k = 2; k <= maxk; k++) {
        ctx_slot(m, k, &bucket[k], &tag[k]);
        __builtin_prefetch(&m->tab[(size_t)bucket[k] << 1], 0, 1);
    }
    int coded = 0, kc = 0;
    for (int k = maxk; k >= 2; k--) {
        Ctx *c = ctx_find(m, bucket[k], tag[k], 0);
        chain[k] = c;
        if (!c) continue;
        u32 n = CTX_NSYM(c);
        if (!n) continue;
        u16 *pl = (n <= 2) ? c->p.inl : m->pool + c->p.off;
        Scan s;
        scan_enc(m, pl, n, b, &s);
        if (!s.tot) continue;
        u32 idx = esc_idx(k, n, s.tot);
        int escaped = !s.found;
        enc_bit(r, escaped, esc_p12(m->esc_p[idx]));
        esc_upd_idx(m, idx, escaped);
        trf(m->pos, k, n, s.tot, s.neff, escaped, s.found ? b : 0);
        if (s.found) {
            if (s.neff > 1) enc_sym_rd(r, s.cum, s.cnt, sym_rd(r, s.tot));
            coded = 1; kc = k; break;
        }
    }
    if (!coded && m->pos >= 1) {
        u32 n = m->o1n[c1];
        if (n) {
            const u16 *cnt = m->o1cnt + ((size_t)c1 << 8);
            const u16 *blk = m->o1blk + ((size_t)c1 << 4);
            u32 tot = m->o1tot[c1] - m->ex1sum;
            if (tot) {
                u32 idx = esc_idx(1, n, tot);
                int found = (cnt[b] != 0) && (ex[b] != g);
                int escaped = !found;
                enc_bit(r, escaped, esc_p12(m->esc_p[idx]));
                esc_upd_idx(m, idx, escaped);
                trf(m->pos, 1, n, tot, n - m->ex1n, escaped, found ? b : 0);
                if (found) {
                    u32 bb = b >> 4, cum = 0;
                    for (u32 j = 0; j < bb; j++) cum += (u32)(blk[j] - m->ex1blk[j]);
                    for (u32 s = (bb << 4); s < b; s++) if (ex[s] != g) cum += cnt[s];
                    enc_sym_rd(r, cum, cnt[b], sym_rd(r, tot));
                    coded = 1;
                } else {
                    const u8 *list = m->o1list + ((size_t)c1 << 8);
                    for (u32 i = 0; i < n; i++) excl_add_o0(m, list[i]);
                }
            }
        }
    }
    if (!coded && m->o0n) {
        u32 tot = m->o0tot - m->ex0sum;
        if (tot) {
            u32 idx = esc_idx(0, m->o0n, tot);
            int found = (m->o0cnt[b] != 0) && (ex[b] != g);
            int escaped = !found;
            enc_bit(r, escaped, esc_p12(m->esc_p[idx]));
            esc_upd_idx(m, idx, escaped);
            trf(m->pos, 0, m->o0n, tot, 0, escaped, found ? b : 0);
            if (found) {
                u32 bb = b >> 4, cum = 0;
                for (u32 j = 0; j < bb; j++) cum += (u32)(m->o0blk[j] - m->ex0blk[j]);
                for (u32 s = (bb << 4); s < b; s++) if (ex[s] != g) cum += m->o0cnt[s];
                enc_sym_rd(r, cum, m->o0cnt[b], sym_rd(r, tot));
                coded = 1;
            }
        }
    }
    if (!coded) {
        u32 nexcl = excl_count(ex, g);
        u32 tot = 256u - nexcl;
        u32 rank = 0;
        for (u32 s = 0; s < 256; s++) {
            if (ex[s] == g) continue;
            if (s == b) break;
            rank++;
        }
        if (tot > 1) enc_sym_rd(r, rank, 1, sym_rd(r, tot));
        trf(m->pos, 9, nexcl, tot, 0, 0, b);
    }
    for (int k = 2; k <= maxk; k++)
        if (!chain[k]) chain[k] = ctx_find(m, bucket[k], tag[k], 1);
    o0_update(m, b);
    if (m->pos >= 1) o1_update(m, c1, b);
    for (int k = 2; k <= maxk; k++) {
        if (k < kc) continue;
        ctx_update(m, chain[k], b);
    }
    push_byte(m, b);
    if (m->use_match) match_after(m, mhas, (u8)mpred, b);
}

/* ---------------- decode ---------------- */
static u8 dec_byte(Model *m, RC *r) {
    u8 g = (u8)++m->gen;
    if (!g) { memset(m->ex, 0, 256); g = (u8)(m->gen = 1); }
    u8 *ex = m->ex;
    m->ex0sum = m->ex1sum = m->ex1n = 0;
    memset(m->ex0blk, 0, sizeof(m->ex0blk));
    memset(m->ex1blk, 0, sizeof(m->ex1blk));
    u32 mpred = 0;
    int mhas = 0;
    if (m->use_match) mhas = match_pred(m, &mpred);
    if (mhas && m->mrun >= MATCH_ENGAGE) {
        int bucket = mbucket(m->mrun);
        u32 p12 = m->mp_p[bucket];
        int hit = dec_bit(r, p12);
        mp_update(m, (u32)bucket, hit);
        if (hit) {
            u8 b = (u8)mpred;
            o0_update(m, b);
            if (m->pos >= 1) o1_update(m, m->prev1, b);
            push_byte(m, b);
            match_after(m, 1, b, b);
            return b;
        }
        excl_add(m, mpred);
    }
    u32 c1 = m->prev1;
    int maxk = m->pos < (u32)m->order ? (int)m->pos : m->order;
    u32 bucket[MAXORD + 1], tag[MAXORD + 1];
    Ctx *chain[MAXORD + 1];
    for (int k = 0; k <= MAXORD; k++) chain[k] = NULL;
    for (int k = 2; k <= maxk; k++) {
        ctx_slot(m, k, &bucket[k], &tag[k]);
        __builtin_prefetch(&m->tab[(size_t)bucket[k] << 1], 0, 1);
    }
    int out = -1, kc = 0;
    for (int k = maxk; k >= 2; k--) {
        Ctx *c = ctx_find(m, bucket[k], tag[k], 0);
        chain[k] = c;
        if (!c) continue;
        u32 n = CTX_NSYM(c);
        if (!n) continue;
        u16 *pl = (n <= 2) ? c->p.inl : m->pool + c->p.off;
        u32 tot, neff;
        scan_dec_pre(pl, n, ex, g, &tot, &neff);
        if (!tot) continue;
        u32 idx = esc_idx(k, n, tot);
        int escaped = dec_bit(r, esc_p12(m->esc_p[idx]));
        esc_upd_idx(m, idx, escaped);
        if (!escaped) {
            u32 sym, cumprod = 0, freq = 1;
            if (neff == 1) {
                sym = only_sym(pl, n, ex, g);
            } else if (n == 2) {
                u32 v0 = pl[0], v1 = pl[1];
                u32 s0 = v0 & 0xFF, s1 = v1 & 0xFF;
                u32 c0 = v0 >> 8, c1v = v1 >> 8;
                u32 rd = sym_rd(r, tot);
                if (r->code < c0 * rd) { sym = s0; dec_sym_done(r, 0, c0, rd); }
                else { sym = s1; dec_sym_done(r, c0 * rd, c1v, rd); }
            } else {
                u32 sym8 = scan_dec_find(r, pl, n, ex, g, tot, &cumprod, &freq);
                dec_sym_done(r, cumprod, freq, sym_rd(r, tot));
                sym = sym8;
            }
            trf(m->pos, k, n, tot, neff, 0, sym);
            out = (int)sym; kc = k;
            break;
        }
        trf(m->pos, k, n, tot, neff, 1, 0);
        for (u32 i = 0; i < n; i++) excl_add(m, pl[i] & 0xFF);
    }
    if (out < 0 && m->pos >= 1) {
        u32 n = m->o1n[c1];
        if (n) {
            const u16 *cnt = m->o1cnt + ((size_t)c1 << 8);
            const u16 *blk = m->o1blk + ((size_t)c1 << 4);
            u32 tot = m->o1tot[c1] - m->ex1sum;
            if (tot) {
                u32 idx = esc_idx(1, n, tot);
                int escaped = dec_bit(r, esc_p12(m->esc_p[idx]));
                esc_upd_idx(m, idx, escaped);
                if (!escaped) {
                    u32 rd = sym_rd(r, tot);
                    u32 rem = r->code, acc = 0;
                    u32 j;
                    for (j = 0; j < 16; j++) {
                        u32 step = (u32)(blk[j] - m->ex1blk[j]) * rd;
                        if (rem < step) break;
                        rem -= step; acc += step;
                    }
                    if (j >= 16) { j = 0; rem = 0; acc = 0; }
                    u32 s = j << 4, sym = s, cc = 0;
                    u32 send = s + 16;
                    for (; s < send; s++) {
                        if (ex[s] == g) continue;
                        cc = cnt[s];
                        if (!cc) continue;
                        u32 step = cc * rd;
                        if (rem < step) break;
                        rem -= step; acc += step;
                    }
                    if (s >= send) { sym = 0; cc = 1; acc = 0; }
                    else sym = s;
                    dec_sym_done(r, acc, cc, rd);
                    trf(m->pos, 1, n, tot, n - m->ex1n, 0, sym);
                    out = (int)sym;
                } else {
                    trf(m->pos, 1, n, tot, n - m->ex1n, 1, 0);
                    const u8 *list = m->o1list + ((size_t)c1 << 8);
                    for (u32 i = 0; i < n; i++) excl_add_o0(m, list[i]);
                }
            }
        }
    }
    if (out < 0 && m->o0n) {
        u32 tot = m->o0tot - m->ex0sum;
        if (tot) {
            u32 idx = esc_idx(0, m->o0n, tot);
            int escaped = dec_bit(r, esc_p12(m->esc_p[idx]));
            esc_upd_idx(m, idx, escaped);
            if (!escaped) {
                u32 rd = sym_rd(r, tot);
                u32 rem = r->code, acc = 0;
                u32 j;
                for (j = 0; j < 16; j++) {
                    u32 step = (u32)(m->o0blk[j] - m->ex0blk[j]) * rd;
                    if (rem < step) break;
                    rem -= step; acc += step;
                }
                if (j >= 16) { j = 0; rem = 0; acc = 0; }
                u32 s = j << 4, sym = s, cc = 0;
                u32 send = s + 16;
                for (; s < send; s++) {
                    if (ex[s] == g) continue;
                    cc = m->o0cnt[s];
                    if (!cc) continue;
                    u32 step = cc * rd;
                    if (rem < step) break;
                    rem -= step; acc += step;
                }
                if (s >= send) { sym = 0; cc = 1; acc = 0; }
                else sym = s;
                dec_sym_done(r, acc, cc, rd);
                trf(m->pos, 0, m->o0n, tot, 0, 0, sym);
                out = (int)sym;
            } else {
                trf(m->pos, 0, m->o0n, tot, 0, 1, 0);
            }
        }
    }
    if (out < 0) {
        u32 nexcl = excl_count(ex, g);
        u32 tot = 256u - nexcl;
        u32 sym = 0;
        if (tot == 1) {
            for (u32 s2 = 0; s2 < 256; s2++)
                if (ex[s2] != g) { sym = s2; break; }
        } else {
            u32 rd = sym_rd(r, tot);
            u32 diff = r->code, acc = 0;
            for (u32 s2 = 0; s2 < 256; s2++) {
                if (ex[s2] == g) continue;
                u32 nacc = acc + rd;
                if (diff < nacc) { sym = s2; dec_sym_done(r, acc, 1, rd); break; }
                acc = nacc;
            }
        }
        trf(m->pos, 9, nexcl, tot, 0, 0, sym);
        out = (int)sym;
    }
    u8 b = (u8)out;
    for (int k = 2; k <= maxk; k++)
        if (!chain[k]) chain[k] = ctx_find(m, bucket[k], tag[k], 1);
    o0_update(m, b);
    if (m->pos >= 1) o1_update(m, c1, b);
    for (int k = 2; k <= maxk; k++) {
        if (k < kc) continue;
        ctx_update(m, chain[k], b);
    }
    push_byte(m, b);
    if (m->use_match) match_after(m, mhas, (u8)mpred, b);
    return b;
}


/* ---------------- CRC32 (IEEE) ---------------- */
static const u32 crc32_tab[256] = {
    0x00000000u, 0x77073096u, 0xEE0E612Cu, 0x990951BAu, 0x076DC419u, 0x706AF48Fu, 0xE963A535u, 0x9E6495A3u,
    0x0EDB8832u, 0x79DCB8A4u, 0xE0D5E91Eu, 0x97D2D988u, 0x09B64C2Bu, 0x7EB17CBDu, 0xE7B82D07u, 0x90BF1D91u,
    0x1DB71064u, 0x6AB020F2u, 0xF3B97148u, 0x84BE41DEu, 0x1ADAD47Du, 0x6DDDE4EBu, 0xF4D4B551u, 0x83D385C7u,
    0x136C9856u, 0x646BA8C0u, 0xFD62F97Au, 0x8A65C9ECu, 0x14015C4Fu, 0x63066CD9u, 0xFA0F3D63u, 0x8D080DF5u,
    0x3B6E20C8u, 0x4C69105Eu, 0xD56041E4u, 0xA2677172u, 0x3C03E4D1u, 0x4B04D447u, 0xD20D85FDu, 0xA50AB56Bu,
    0x35B5A8FAu, 0x42B2986Cu, 0xDBBBC9D6u, 0xACBCF940u, 0x32D86CE3u, 0x45DF5C75u, 0xDCD60DCFu, 0xABD13D59u,
    0x26D930ACu, 0x51DE003Au, 0xC8D75180u, 0xBFD06116u, 0x21B4F4B5u, 0x56B3C423u, 0xCFBA9599u, 0xB8BDA50Fu,
    0x2802B89Eu, 0x5F058808u, 0xC60CD9B2u, 0xB10BE924u, 0x2F6F7C87u, 0x58684C11u, 0xC1611DABu, 0xB6662D3Du,
    0x76DC4190u, 0x01DB7106u, 0x98D220BCu, 0xEFD5102Au, 0x71B18589u, 0x06B6B51Fu, 0x9FBFE4A5u, 0xE8B8D433u,
    0x7807C9A2u, 0x0F00F934u, 0x9609A88Eu, 0xE10E9818u, 0x7F6A0DBBu, 0x086D3D2Du, 0x91646C97u, 0xE6635C01u,
    0x6B6B51F4u, 0x1C6C6162u, 0x856530D8u, 0xF262004Eu, 0x6C0695EDu, 0x1B01A57Bu, 0x8208F4C1u, 0xF50FC457u,
    0x65B0D9C6u, 0x12B7E950u, 0x8BBEB8EAu, 0xFCB9887Cu, 0x62DD1DDFu, 0x15DA2D49u, 0x8CD37CF3u, 0xFBD44C65u,
    0x4DB26158u, 0x3AB551CEu, 0xA3BC0074u, 0xD4BB30E2u, 0x4ADFA541u, 0x3DD895D7u, 0xA4D1C46Du, 0xD3D6F4FBu,
    0x4369E96Au, 0x346ED9FCu, 0xAD678846u, 0xDA60B8D0u, 0x44042D73u, 0x33031DE5u, 0xAA0A4C5Fu, 0xDD0D7CC9u,
    0x5005713Cu, 0x270241AAu, 0xBE0B1010u, 0xC90C2086u, 0x5768B525u, 0x206F85B3u, 0xB966D409u, 0xCE61E49Fu,
    0x5EDEF90Eu, 0x29D9C998u, 0xB0D09822u, 0xC7D7A8B4u, 0x59B33D17u, 0x2EB40D81u, 0xB7BD5C3Bu, 0xC0BA6CADu,
    0xEDB88320u, 0x9ABFB3B6u, 0x03B6E20Cu, 0x74B1D29Au, 0xEAD54739u, 0x9DD277AFu, 0x04DB2615u, 0x73DC1683u,
    0xE3630B12u, 0x94643B84u, 0x0D6D6A3Eu, 0x7A6A5AA8u, 0xE40ECF0Bu, 0x9309FF9Du, 0x0A00AE27u, 0x7D079EB1u,
    0xF00F9344u, 0x8708A3D2u, 0x1E01F268u, 0x6906C2FEu, 0xF762575Du, 0x806567CBu, 0x196C3671u, 0x6E6B06E7u,
    0xFED41B76u, 0x89D32BE0u, 0x10DA7A5Au, 0x67DD4ACCu, 0xF9B9DF6Fu, 0x8EBEEFF9u, 0x17B7BE43u, 0x60B08ED5u,
    0xD6D6A3E8u, 0xA1D1937Eu, 0x38D8C2C4u, 0x4FDFF252u, 0xD1BB67F1u, 0xA6BC5767u, 0x3FB506DDu, 0x48B2364Bu,
    0xD80D2BDAu, 0xAF0A1B4Cu, 0x36034AF6u, 0x41047A60u, 0xDF60EFC3u, 0xA867DF55u, 0x316E8EEFu, 0x4669BE79u,
    0xCB61B38Cu, 0xBC66831Au, 0x256FD2A0u, 0x5268E236u, 0xCC0C7795u, 0xBB0B4703u, 0x220216B9u, 0x5505262Fu,
    0xC5BA3BBEu, 0xB2BD0B28u, 0x2BB45A92u, 0x5CB36A04u, 0xC2D7FFA7u, 0xB5D0CF31u, 0x2CD99E8Bu, 0x5BDEAE1Du,
    0x9B64C2B0u, 0xEC63F226u, 0x756AA39Cu, 0x026D930Au, 0x9C0906A9u, 0xEB0E363Fu, 0x72076785u, 0x05005713u,
    0x95BF4A82u, 0xE2B87A14u, 0x7BB12BAEu, 0x0CB61B38u, 0x92D28E9Bu, 0xE5D5BE0Du, 0x7CDCEFB7u, 0x0BDBDF21u,
    0x86D3D2D4u, 0xF1D4E242u, 0x68DDB3F8u, 0x1FDA836Eu, 0x81BE16CDu, 0xF6B9265Bu, 0x6FB077E1u, 0x18B74777u,
    0x88085AE6u, 0xFF0F6A70u, 0x66063BCAu, 0x11010B5Cu, 0x8F659EFFu, 0xF862AE69u, 0x616BFFD3u, 0x166CCF45u,
    0xA00AE278u, 0xD70DD2EEu, 0x4E048354u, 0x3903B3C2u, 0xA7672661u, 0xD06016F7u, 0x4969474Du, 0x3E6E77DBu,
    0xAED16A4Au, 0xD9D65ADCu, 0x40DF0B66u, 0x37D83BF0u, 0xA9BCAE53u, 0xDEBB9EC5u, 0x47B2CF7Fu, 0x30B5FFE9u,
    0xBDBDF21Cu, 0xCABAC28Au, 0x53B39330u, 0x24B4A3A6u, 0xBAD03605u, 0xCDD70693u, 0x54DE5729u, 0x23D967BFu,
    0xB3667A2Eu, 0xC4614AB8u, 0x5D681B02u, 0x2A6F2B94u, 0xB40BBE37u, 0xC30C8EA1u, 0x5A05DF1Bu, 0x2D02EF8Du
};
static u32 crc32_i(u32 crc, const u8 *p, size_t n) {
    crc = ~crc;
    for (size_t i = 0; i < n; i++)
        crc = crc32_tab[(crc ^ p[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

/* ---------------- configuration/modes ---------------- */
typedef struct { u32 hb, pool_pairs, order, use_match, rec; } Cfg;

static inline int floor_log2_sz(size_t n) {
    int b = 0;
    while (b < 62 && ((size_t)1 << (b + 1)) <= n) b++;
    return b;
}
static void cfg_for(size_t n, int mode, int filter, Cfg *c) {
    c->rec = 0; c->use_match = 0;
    if (mode == CF_MODE_RECORD) {
        c->order = 8; c->rec = 1; c->use_match = 1;
        c->hb = 20; c->pool_pairs = 8u << 20;
    } else if (mode == CF_MODE_MATCH) {
        c->order = 8; c->use_match = 1;
        c->hb = 18; c->pool_pairs = 4u << 20;
    } else {
        if (n < (size_t)1 << 20) {
            if (n >= 262144) {
                c->order = 4; c->hb = 15; c->pool_pairs = 1u << 20;
            } else {
                c->order = 6;
                int lb = floor_log2_sz(n ? n : 1);
                int hb = lb - 2;
                if (hb < 12) hb = 12;
                if (hb > 17) hb = 17;
                c->hb = (u32)hb;
                size_t pairs = n * 4;
                if (pairs < 262144) pairs = 262144;
                if (pairs > 2097152) pairs = 2097152;
                c->pool_pairs = (u32)pairs;
            }
        } else if (filter != BCJ_FILTER_NONE) {
            c->order = 4; c->hb = 14; c->pool_pairs = 1u << 20;
        } else {
            c->order = 4; c->hb = 15; c->pool_pairs = 2u << 20;
        }
    }
}

/* Strict fixed-column record detector (Silesia nci-like): >=65% column
 * agreement between adjacent lines over 8 sample windows. */
static int record_like_strict(const u8 *in, size_t inlen) {
    if (inlen < 65536) return 0;
    enum { NW = 8, WL = 2048 };
    size_t agree = 0, tot = 0;
    for (int w = 0; w < NW; w++) {
        size_t off = 0, len = inlen;
        if (inlen > (size_t)NW * WL) {
            off = (size_t)w * (inlen - WL) / (NW - 1);
            len = WL;
        } else if (w) break;
        size_t line = 0, prev_start = 0, prev_len = 0;
        int have_prev = 0;
        for (size_t i = 0; i < len; i++) {
            if (in[off + i] != '\n') continue;
            size_t l = i - line;
            if (have_prev) {
                size_t m = l < prev_len ? l : prev_len;
                for (size_t col = 0; col < m && col < 256; col++) {
                    tot++;
                    agree += in[off + line + col] == in[off + prev_start + col];
                }
            }
            prev_start = line; prev_len = l;
            line = i + 1; have_prev = 1;
        }
    }
    return tot >= 4096 && agree * 100 >= tot * 65;
}

static size_t encode_stream(const u8 *data, size_t n, const Cfg *c,
                            u8 *out, size_t cap) {
    Model m;
    if (model_init(&m, c->hb, c->pool_pairs, (int)c->order,
                   (int)c->use_match, (int)c->rec, n) != 0) return SIZE_MAX;
    RC r;
    rc_enc_init(&r, out, cap);
    for (size_t i = 0; i < n; i++) enc_byte(&m, &r, data[i]);
    rc_flush(&r);
    size_t len = r.over ? SIZE_MAX : r.len;
    model_free(&m);
    return len;
}

static size_t trial_encode(const u8 *data, size_t n, const Cfg *c) {
    size_t cap = CMFAST_compressBound(n);
    u8 *buf = (u8 *)malloc(cap ? cap : 1);
    if (!buf) return SIZE_MAX;
    size_t len = encode_stream(data, n, c, buf, cap);
    free(buf);
    return len;
}

static int match_worth_it(const u8 *data, size_t n) {
    size_t s = n < 262144 ? n : 262144;
    Cfg cm;
    cm.hb = 18; cm.pool_pairs = 4u << 20; cm.order = 8; cm.rec = 0;
    cm.use_match = 0;
    size_t b0 = trial_encode(data, s, &cm);
    if (b0 == SIZE_MAX || b0 == 0) return 0;
    cm.use_match = 1;
    size_t b1 = trial_encode(data, s, &cm);
    if (b1 == SIZE_MAX || b1 == 0) return 0;
    return (u64)b1 * 100 <= (u64)b0 * 97;
}

/* ---------------- public codec API ---------------- */
size_t CMFAST_compressBound(size_t n) {
    if (n > (SIZE_MAX - 65536) / 3 * 2) return 0;
    return n + (n >> 1) + 65536;
}

size_t CMFAST_compress(const u8 *src, size_t n, u8 *dst, size_t cap) {
    init_tables();
    if (!src || !dst) { g_cm_error = "bad args"; return 0; }
    if (n > 0xFFFFFFFEu) { g_cm_error = "too large"; return 0; }
    if (cap < 5 + 16) { g_cm_error = "small cap"; return 0; }
    int filter = bcj_detect(src, n);
    const u8 *data = src;
    u8 *tmp = NULL;
    if (filter != BCJ_FILTER_NONE) {
        tmp = (u8 *)malloc(n ? n : 1);
        if (!tmp) { g_cm_error = "oom"; return 0; }
        if (n) memcpy(tmp, src, n);
        if (bcj_encode(filter, tmp, n) != 0) {
            free(tmp); g_cm_error = "bcj encode"; return 0;
        }
        data = tmp;
    }
    int mode = CF_MODE_BASE;
    if (record_like_strict(data, n)) mode = CF_MODE_RECORD;
    else if (n >= (size_t)1 << 20 && match_worth_it(data, n))
        mode = CF_MODE_MATCH;
    Cfg c;
    cfg_for(n, mode, filter, &c);
    u32 crc = crc32_i(0, src, n);
    dst[0] = (u8)(mode | (filter << 2));
    dst[1] = (u8)(crc & 0xFF);
    dst[2] = (u8)((crc >> 8) & 0xFF);
    dst[3] = (u8)((crc >> 16) & 0xFF);
    dst[4] = (u8)(crc >> 24);
    size_t len = encode_stream(data, n, &c, dst + 5, cap - 5);
    free(tmp);
    if (len == SIZE_MAX) { g_cm_error = "output overflow"; return 0; }
    g_cm_error = "ok";
    return 5 + len;
}

size_t CMFAST_decompress(const u8 *src, size_t clen, u8 *dst, size_t cap) {
    init_tables();
    if (!src || !dst) { g_cm_error = "bad args"; return 0; }
    if (clen < 5) { g_cm_error = "truncated"; return 0; }
    u8 flags = src[0];
    unsigned mode = flags & 3u;
    unsigned filter = (flags >> 2) & 7u;
    if (mode > CF_MODE_RECORD) { g_cm_error = "bad mode"; return 0; }
    if (filter > BCJ_FILTER_FLAG_MAX) { g_cm_error = "bad filter"; return 0; }
    if (cap > 0xFFFFFFFEu) { g_cm_error = "too large"; return 0; }
    u32 want = (u32)src[1] | ((u32)src[2] << 8) |
               ((u32)src[3] << 16) | ((u32)src[4] << 24);
    Cfg c;
    cfg_for(cap, (int)mode, (int)filter, &c);
    Model m;
    if (model_init(&m, c.hb, c.pool_pairs, (int)c.order,
                   (int)c.use_match, (int)c.rec, cap) != 0) {
        g_cm_error = "oom"; return 0;
    }
    RC r;
    rc_dec_init(&r, src + 5, clen - 5);
    for (size_t i = 0; i < cap; i++) dst[i] = dec_byte(&m, &r);
    model_free(&m);
    if (filter != BCJ_FILTER_NONE) {
        if (bcj_decode((int)filter, dst, cap) != 0) {
            g_cm_error = "bcj decode"; return 0;
        }
    }
    u32 got = crc32_i(0, dst, cap);
    if (got != want) { g_cm_error = "crc mismatch"; return 0; }
    g_cm_error = "ok";
    return cap;
}
