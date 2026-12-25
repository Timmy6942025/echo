/* FPPM: fast PPM codec (Echo profile 49, opt-in, codec 9).
 *
 * Two block modes, chosen by the encoder:
 *   mode 0: pure PPM over all bytes, orders 4 and 2 (plus order 1/0
 *           fallbacks) with update exclusion, 2-way order-4 hash table,
 *           direct order-2 table, 4 inline symbols per context and a
 *           symbol pool for larger contexts.
 *   mode 1: LZ77 parse (hash chain + lazy, 4 rep distances) with an
 *           LZMA-style matched-literal binary tree coder and adaptive
 *           bit-tree command coding.
 * Payload: [flags][crc32][range-coded stream].  flags bits 0-1 = mode,
 * bits 3-5 = BCJ filter id. */
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>
#include "fppm.h"
#include "bcj.h"
#if defined(__ARM_FEATURE_CRC32)
#include <arm_acle.h>
#endif

typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;

#define FP_TOTMAX 4095
#define FP_NCLS 4
#define FP_NIL 0xFFFFFFFFu
#define FP_TOP (1u << 24)
#define FP_HB4 14
#define FP_HB2 13
#define FP_POOL_CAP (1u << 18)

static _Thread_local const char *g_fp_error = "ok";
const char *FPPM_error(void) { return g_fp_error; }

static u32 divtab[4096];
static u16 invtab[64];
#if !defined(__ARM_FEATURE_CRC32)
static u32 g_crc_tab[256];
#endif
static int g_tables_ready = 0;
static void init_tables(void) {
    if (__atomic_load_n(&g_tables_ready, __ATOMIC_ACQUIRE)) return;
    divtab[0] = 0;
    divtab[1] = 0xFFFFFFFFu;
    for (u32 t = 2; t <= 4095; t++) {
        u64 v = (u64)(4294967296.0 / (double)t);
        if (v * t > (1ULL << 32)) v--;
        divtab[t] = (u32)v;
    }
    for (int i = 0; i < 64; i++) invtab[i] = (u16)(65536u / (u32)(i + 2));
#if !defined(__ARM_FEATURE_CRC32)
    for (u32 i = 0; i < 256; i++) {
        u32 c = i;
        for (int k = 0; k < 8; k++) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        g_crc_tab[i] = c;
    }
#endif
    __atomic_store_n(&g_tables_ready, 1, __ATOMIC_RELEASE);
}
/* Fill the tables before main() so parallel block decode workers and the
 * first FPPM call never race on the lazy init. */
__attribute__((constructor)) static void fppm_tables_ctor(void) { init_tables(); }

#if defined(__ARM_FEATURE_CRC32)
static u32 fp_crc32(const u8 *p, size_t n) {
    u32 crc = ~0u;
    while (n >= 8) { u64 v; memcpy(&v, p, 8); crc = __crc32d(crc, v); p += 8; n -= 8; }
    while (n--) crc = __crc32b(crc, *p++);
    return ~crc;
}
#else
static u32 fp_crc32(const u8 *p, size_t n) {
    u32 crc = ~0u;
    for (size_t i = 0; i < n; i++) crc = g_crc_tab[(crc ^ p[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}
#endif

/* ---------------- range coder ---------------- */
typedef struct {
    u8 *buf; size_t len, cap; int over;
    u64 low; u32 range; u8 cache; u64 cacheSize;
    const u8 *in; size_t inlen, inpos, inlim; u32 code; int err;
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
static inline void rc_renorm_enc(RC *r) { while (r->range < FP_TOP) { r->range <<= 8; rc_shift_low(r); } }
static inline u8 rc_in(RC *r) {
    if (r->inpos >= r->inlim) { r->err = 1; return 0; }
    return r->in[r->inpos++];
}
static inline void rc_renorm_dec(RC *r) { while (r->range < FP_TOP) { r->range <<= 8; r->code = (r->code << 8) | rc_in(r); } }
static void rc_enc_init(RC *r, u8 *buf, size_t cap) {
    memset(r, 0, sizeof *r);
    r->buf = buf; r->cap = cap; r->range = 0xFFFFFFFFu; r->cacheSize = 1;
}
static void rc_dec_init(RC *r, const u8 *in, size_t len) {
    memset(r, 0, sizeof *r);
    r->range = 0xFFFFFFFFu; r->in = in; r->inlen = len; r->inlim = len + 128;
    for (int i = 0; i < 5; i++) r->code = (r->code << 8) | rc_in(r);
}
static void rc_flush(RC *r) { for (int i = 0; i < 5; i++) rc_shift_low(r); }
static inline void rc_enc_bit(RC *r, u32 p1, int bit) {
    u32 bound = (r->range >> 12) * (4096 - p1);
    if (bit) { r->low += bound; r->range -= bound; } else r->range = bound;
    rc_renorm_enc(r);
}
static inline int rc_dec_bit(RC *r, u32 p1) {
    u32 bound = (r->range >> 12) * (4096 - p1);
    u32 bit = (r->code >= bound);
    r->range = bit ? r->range - bound : bound;
    r->code -= bit ? bound : 0;
    while (r->range < FP_TOP) { r->range <<= 8; r->code = (r->code << 8) | rc_in(r); }
    return (int)bit;
}
static inline u32 rc_sym_rd(const RC *r, u32 tot) { return (u32)(((u64)r->range * divtab[tot]) >> 32); }
static inline void rc_enc_sym(RC *r, u32 cum, u32 freq, u32 rd) {
    r->low += (u64)cum * rd; r->range = freq * rd; rc_renorm_enc(r);
}
static inline void rc_dec_sym_done(RC *r, u32 cumprod, u32 freq, u32 rd) {
    r->code -= cumprod; r->range = freq * rd; rc_renorm_dec(r);
}
static inline void rc_enc_direct(RC *r, u32 v, int nbits) {
    for (int i = nbits - 1; i >= 0; i--) {
        r->range >>= 1;
        if ((v >> i) & 1u) r->low += r->range;
        rc_renorm_enc(r);
    }
}
static inline u32 rc_dec_direct(RC *r, int nbits) {
    u32 v = 0;
    for (int i = 0; i < nbits; i++) {
        r->range >>= 1;
        v <<= 1;
        if (r->code >= r->range) { r->code -= r->range; v |= 1u; }
        rc_renorm_dec(r);
    }
    return v;
}

/* ---------------- PPM model ---------------- */
typedef struct { u16 tag; u16 meta; u16 inl[4]; } Slot;
static const u16 fp_blk_cap[FP_NCLS] = { 8, 16, 32, 64 };
static const u16 fp_blk_size[FP_NCLS] = { 9, 18, 36, 72 };
static const u16 fp_totb_rep[13] = { 0, 1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2048 };

typedef struct {
    Slot *tab4, *tab2;
    u16 *pool; u32 pool_cap, pool_used;
    u32 free_head[FP_NCLS];
    u16 o1cnt[256][256];
    u16 o1blk[256][16];
    u16 o1n[256]; u32 o1tot[256];
    u16 o0cnt[256]; u16 o0blk[16]; u32 o0n, o0tot;
    u16 esc_p[4 * 13];
    u8 prev1, prev2;
} FModel;

static inline u32 fs_tot(const Slot *s) { return s->meta & 0xFFFu; }
static inline u32 fs_code(const Slot *s) { return s->meta >> 12; }
static inline u32 fs_nsym(const Slot *s) { u32 c = s->meta >> 12; return c <= 4 ? c : s->inl[2]; }
static inline u16 *fs_pl(Slot *s, u32 code, u16 *pool) {
    return code <= 4 ? s->inl : pool + ((u32)s->inl[0] | ((u32)s->inl[1] << 16));
}
static inline u32 fp_totb(u32 t) { return t ? 32u - (u32)__builtin_clz(t) : 0; }
static const u8 fp_nsb_tab[65] = { 0,0,1,2,3,4,4,4,4,5,5,5,5,5,5,5,5,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7 };
static inline u32 fp_nsb(u32 n) { return fp_nsb_tab[n > 64 ? 64 : n]; }
static inline u32 fp_esc_idx(int k, u32 n, u32 tot) { (void)n; return (u32)k * 13 + fp_totb(tot); }
static inline void fp_esc_upd(FModel *m, u32 idx, int escaped) {
    int v = m->esc_p[idx];
    v += ((escaped ? 65535 : 0) - v) >> 5;
    m->esc_p[idx] = (u16)v;
}
static inline u32 fp_pool_alloc(FModel *m, int cls) {
    u32 fh = m->free_head[cls];
    if (fh != FP_NIL) {
        u16 *p = m->pool + fh;
        m->free_head[cls] = (u32)p[0] | ((u32)p[1] << 16);
        return fh;
    }
    u32 need = fp_blk_size[cls];
    if (m->pool_used + need > m->pool_cap) return FP_NIL;
    u32 off = m->pool_used; m->pool_used += need;
    return off;
}
static void fp_pool_free(FModel *m, int cls, u32 off) {
    u16 *p = m->pool + off;
    u32 h = m->free_head[cls];
    p[0] = (u16)h; p[1] = (u16)(h >> 16);
    m->free_head[cls] = off;
}
static void fp_ctx_rescale(Slot *s, u16 *pool) {
    u32 code = s->meta >> 12, nsym = fs_nsym(s);
    u16 *pl = fs_pl(s, code, pool);
    u32 tot = 0;
    if (code >= 5) {
        u32 cap = fp_blk_cap[code - 5];
        u16 *gs = pl + cap;
        u32 ng = (nsym + 7) >> 3;
        for (u32 g = 0; g < ng; g++) gs[g] = 0;
        for (u32 i = 0; i < nsym; i++) {
            u32 cc = ((pl[i] >> 8) + 1) >> 1;
            pl[i] = (u16)((pl[i] & 0xFF) | (cc << 8));
            gs[i >> 3] = (u16)(gs[i >> 3] + cc);
            tot += cc;
        }
    } else {
        for (u32 i = 0; i < nsym; i++) {
            u32 cc = ((pl[i] >> 8) + 1) >> 1;
            pl[i] = (u16)((pl[i] & 0xFF) | (cc << 8));
            tot += cc;
        }
    }
    s->meta = (u16)(tot | (code << 12));
}
static void fp_ctx_add(FModel *m, Slot *s, u8 b) {
    u32 meta = s->meta, tot = meta & 0xFFF, code = meta >> 12;
    if (tot >= FP_TOTMAX) { fp_ctx_rescale(s, m->pool); meta = s->meta; tot = meta & 0xFFF; }
    u16 v = (u16)(b | 0x100);
    if (code < 4) {
        s->inl[code] = v;
        s->meta = (u16)((tot + 1) | ((code + 1) << 12));
        return;
    }
    if (code == 4) {
        u32 off = fp_pool_alloc(m, 0);
        if (off == FP_NIL) return;
        u16 *pl = m->pool + off;
        pl[0] = s->inl[0]; pl[1] = s->inl[1]; pl[2] = s->inl[2]; pl[3] = s->inl[3]; pl[4] = v;
        pl[8] = (u16)(tot + 1);
        s->inl[0] = (u16)off; s->inl[1] = (u16)(off >> 16); s->inl[2] = 5; s->inl[3] = 0;
        s->meta = (u16)((tot + 1) | (5 << 12));
        return;
    }
    int cls = (int)(code - 5);
    u32 off = (u32)s->inl[0] | ((u32)s->inl[1] << 16);
    u32 nsym = s->inl[2];
    u32 cap = fp_blk_cap[cls];
    if (nsym >= cap) {
        if (cls + 1 >= FP_NCLS) {
            u16 *pl = m->pool + off;
            u32 mi = 0;
            for (u32 i = 1; i < nsym; i++) if ((pl[i] >> 8) < (pl[mi] >> 8)) mi = i;
            if ((pl[mi] >> 8) <= 1) pl[mi] = v;
            return;
        }
        u32 noff = fp_pool_alloc(m, cls + 1);
        if (noff == FP_NIL) return;
        u32 ncap = fp_blk_cap[cls + 1];
        u32 ng = (nsym + 7) >> 3;
        memcpy(m->pool + noff, m->pool + off, nsym * sizeof(u16));
        memcpy(m->pool + noff + ncap, m->pool + off + cap, ng * sizeof(u16));
        for (u32 g = ng; g < (ncap >> 3); g++) m->pool[noff + ncap + g] = 0;
        fp_pool_free(m, cls, off);
        off = noff; cls++;
        s->inl[0] = (u16)off; s->inl[1] = (u16)(off >> 16);
        cap = fp_blk_cap[cls];
    }
    (void)cap;
    m->pool[off + nsym] = v;
    m->pool[off + cap + (nsym >> 3)] = (u16)(m->pool[off + cap + (nsym >> 3)] + 1);
    s->inl[2] = (u16)(nsym + 1);
    s->meta = (u16)((tot + 1) | ((cls + 5) << 12));
}
static inline void fp_ctx_add_fast(FModel *m, Slot *s, u8 b) {
    u32 meta = s->meta, code = meta >> 12;
    if (code < 4 && (meta & 0xFFF) < FP_TOTMAX) {
        s->inl[code] = (u16)(b | 0x100);
        s->meta = (u16)(meta + 1 + (1 << 12));
        return;
    }
    fp_ctx_add(m, s, b);
}
static inline void fp_ctx_update(FModel *m, Slot *s, u16 *pl, u32 idx, u32 code) {
    u32 v = pl[idx];
    if ((v >> 8) >= 255 || (s->meta & 0xFFF) >= FP_TOTMAX) {
        fp_ctx_rescale(s, m->pool);
        pl = fs_pl(s, fs_code(s), m->pool);
        v = pl[idx];
    }
    pl[idx] = (u16)(v + 0x100);
    if (code >= 5) pl[fp_blk_cap[code - 5] + (idx >> 3)]++;
    s->meta = (u16)(s->meta + 1);
}
static inline Slot *fp_find4(FModel *m, u32 bucket, u16 tag, int create) {
    Slot *a = &m->tab4[(size_t)bucket << 1];
    if (a->tag == tag) return a;
    if (a[1].tag == tag) return &a[1];
    if (!create) return NULL;
    Slot *v = ((a->meta & 0xFFF) <= (a[1].meta & 0xFFF)) ? &a[0] : &a[1];
    if (v->tag && (v->meta >> 12) >= 5) fp_pool_free(m, (int)((v->meta >> 12) - 5), (u32)v->inl[0] | ((u32)v->inl[1] << 16));
    v->tag = tag; v->meta = 0;
    v->inl[0] = v->inl[1] = v->inl[2] = v->inl[3] = 0;
    return v;
}
static inline u32 fp_hash4(const u8 *p, u32 pos, u32 hb, u16 *tagp) {
    u32 v; memcpy(&v, p + pos - 4, 4);
    u32 h = v * 0x9E3779B1u;
    *tagp = (u16)((v >> 16) | 1u);
    return h >> (32 - hb);
}
static inline u32 fp_hash2(u32 v, u32 hb, u16 *tagp) {
    u32 h = v * 0x9E3779B1u;
    *tagp = (u16)((v >> 16) | 1u);
    return h >> (32 - hb);
}
static inline Slot *fp_find2(FModel *m, u32 bucket, u16 tag, int create) {
    Slot *a = &m->tab2[(size_t)bucket << 1];
    if (a->tag == tag) return a;
    if (a[1].tag == tag) return &a[1];
    if (!create) return NULL;
    Slot *v = ((a->meta & 0xFFF) <= (a[1].meta & 0xFFF)) ? &a[0] : &a[1];
    if (v->tag && (v->meta >> 12) >= 5) fp_pool_free(m, (int)((v->meta >> 12) - 5), (u32)v->inl[0] | ((u32)v->inl[1] << 16));
    v->tag = tag; v->meta = 0;
    v->inl[0] = v->inl[1] = v->inl[2] = v->inl[3] = 0;
    return v;
}
static inline void fp_o1_update(FModel *m, u32 c1, u8 b) {
    u16 *cnt = m->o1cnt[c1];
    u32 cc = cnt[b];
    if (cc == 255 || m->o1tot[c1] >= FP_TOTMAX) {
        u16 *blk = m->o1blk[c1];
        u32 t = 0;
        for (u32 j = 0; j < 16; j++) blk[j] = 0;
        for (u32 s = 0; s < 256; s++) { u32 x = ((u32)cnt[s] + 1) >> 1; cnt[s] = (u16)x; blk[s >> 4] = (u16)(blk[s >> 4] + x); t += x; }
        m->o1tot[c1] = t;
        cc = cnt[b];
    }
    if (cc) cnt[b] = (u16)(cc + 1);
    else {
        if (m->o1n[c1] < 256) m->o1n[c1]++;
        cnt[b] = 1;
    }
    m->o1blk[c1][b >> 4]++;
    m->o1tot[c1]++;
}
static inline void fp_o0_update(FModel *m, u8 b) {
    u32 cc = m->o0cnt[b];
    if (cc == 255 || m->o0tot >= FP_TOTMAX) {
        u32 t = 0;
        for (u32 j = 0; j < 16; j++) m->o0blk[j] = 0;
        for (u32 s = 0; s < 256; s++) { u32 x = ((u32)m->o0cnt[s] + 1) >> 1; m->o0cnt[s] = (u16)x; m->o0blk[s >> 4] = (u16)(m->o0blk[s >> 4] + x); t += x; }
        m->o0tot = t;
        cc = m->o0cnt[b];
    }
    if (cc) m->o0cnt[b] = (u16)(cc + 1);
    else {
        if (m->o0n < 256) m->o0n++;
        m->o0cnt[b] = 1;
    }
    m->o0blk[b >> 4]++;
    m->o0tot++;
}
static int fm_init(FModel *m, u32 n, int need_ppm) {
    memset(m, 0, sizeof *m);
    if (need_ppm) {
        m->tab4 = (Slot *)calloc((size_t)1 << (FP_HB4 + 1), sizeof(Slot));
        m->tab2 = (Slot *)calloc((size_t)1 << (FP_HB2 + 1), sizeof(Slot));
        size_t pc = (size_t)n * 2;
        if (pc < 65536) pc = 65536;
        if (pc > FP_POOL_CAP) pc = FP_POOL_CAP;
        m->pool_cap = (u32)pc;
        m->pool = (u16 *)malloc((size_t)pc * 2);
        if (!m->tab4 || !m->tab2 || !m->pool) return -1;
    }
    for (int i = 0; i < FP_NCLS; i++) m->free_head[i] = FP_NIL;
    for (int k = 0; k < 4; k++)
        for (int tb = 0; tb < 13; tb++) {
            u32 tr = fp_totb_rep[tb];
            u32 p = (u32)(((u64)(4u << 16) * divtab[4 + tr]) >> 32);
            if (p < 16) p = 16;
            if (p > 65519) p = 65519;
            m->esc_p[k * 13 + tb] = (u16)p;
        }
    return 0;
}
static void fm_free(FModel *m) {
    free(m->tab4); free(m->tab2); free(m->pool);
    m->tab4 = m->tab2 = NULL; m->pool = NULL;
}

/* ---------------- PPM byte coder (mode 0) ---------------- */
static int fp_dec_o1_o0(FModel *m, RC *r, u32 pos) {
    u32 c1 = m->prev1;
    if (pos >= 1) {
        u32 n = m->o1n[c1];
        if (n) {
            u32 tot = m->o1tot[c1];
            u32 ei = fp_esc_idx(2, n, tot);
            int pr = m->esc_p[ei];
            int escaped = rc_dec_bit(r, (u32)(((pr >> 4) | 1) & 4095));
            fp_esc_upd(m, ei, escaped);
            if (!escaped) {
                u32 rd = rc_sym_rd(r, tot);
                u32 diff = r->code, acc = 0;
                const u16 *cnt = m->o1cnt[c1];
                const u16 *blk = m->o1blk[c1];
                u32 j = 0;
                for (; j < 16; j++) {
                    u32 step = (u32)blk[j] * rd;
                    if (diff < step) break;
                    diff -= step; acc += step;
                }
                if (j >= 16) return -1;
                u32 s = j << 4, send = s + 16;
                for (; s < send; s++) {
                    u32 cc = cnt[s];
                    if (!cc) continue;
                    u32 step = cc * rd;
                    if (diff < step) break;
                    diff -= step; acc += step;
                }
                if (s >= send) return -1;
                rc_dec_sym_done(r, acc, cnt[s], rd);
                return (int)s;
            }
        }
    }
    if (m->o0n) {
        u32 tot = m->o0tot;
        u32 ei = fp_esc_idx(3, m->o0n, tot);
        int pr = m->esc_p[ei];
        int escaped = rc_dec_bit(r, (u32)(((pr >> 4) | 1) & 4095));
        fp_esc_upd(m, ei, escaped);
        if (!escaped) {
            u32 rd = rc_sym_rd(r, tot);
            u32 diff = r->code, acc = 0;
            u32 j = 0;
            for (; j < 16; j++) {
                u32 step = (u32)m->o0blk[j] * rd;
                if (diff < step) break;
                diff -= step; acc += step;
            }
            if (j >= 16) return -1;
            u32 s = j << 4, send = s + 16;
            for (; s < send; s++) {
                u32 cc = m->o0cnt[s];
                if (!cc) continue;
                u32 step = cc * rd;
                if (diff < step) break;
                diff -= step; acc += step;
            }
            if (s >= send) return -1;
            rc_dec_sym_done(r, acc, m->o0cnt[s], rd);
            return (int)s;
        }
    }
    u32 rd = rc_sym_rd(r, 256);
    u32 diff = r->code, acc = 0;
    u32 s = 0;
    for (; s < 256; s++) {
        if (diff < rd) break;
        diff -= rd; acc += rd;
    }
    if (s >= 256) return -1;
    rc_dec_sym_done(r, acc, 1, rd);
    return (int)s;
}
static void fp_enc_o1_o0(FModel *m, RC *r, u32 pos, u8 b) {
    u32 c1 = m->prev1;
    if (pos >= 1) {
        u32 n = m->o1n[c1];
        if (n) {
            u32 tot = m->o1tot[c1];
            u32 ei = fp_esc_idx(2, n, tot);
            int pr = m->esc_p[ei];
            int found = m->o1cnt[c1][b] > 0;
            rc_enc_bit(r, (u32)(((pr >> 4) | 1) & 4095), found ? 0 : 1);
            fp_esc_upd(m, ei, found ? 0 : 1);
            if (found) {
                u32 rd = rc_sym_rd(r, tot);
                const u16 *cnt = m->o1cnt[c1];
                const u16 *blk = m->o1blk[c1];
                u32 cum = 0;
                for (u32 j = 0; j < (b >> 4); j++) cum += blk[j];
                for (u32 s = (b & ~15u); s < b; s++) cum += cnt[s];
                rc_enc_sym(r, cum, cnt[b], rd);
                return;
            }
        }
    }
    if (m->o0n) {
        u32 tot = m->o0tot;
        u32 ei = fp_esc_idx(3, m->o0n, tot);
        int pr = m->esc_p[ei];
        int found = m->o0cnt[b] > 0;
        rc_enc_bit(r, (u32)(((pr >> 4) | 1) & 4095), found ? 0 : 1);
        fp_esc_upd(m, ei, found ? 0 : 1);
        if (found) {
            u32 rd = rc_sym_rd(r, tot);
            u32 cum = 0;
            for (u32 j = 0; j < (b >> 4); j++) cum += m->o0blk[j];
            for (u32 s = (b & ~15u); s < b; s++) cum += m->o0cnt[s];
            rc_enc_sym(r, cum, m->o0cnt[b], rd);
            return;
        }
    }
    u32 rd = rc_sym_rd(r, 256);
    rc_enc_sym(r, b, 1, rd);
}
static int fp_dec_byte(FModel *m, RC *r, const u8 *out, u32 pos) {
    if (r->inpos > r->inlen + 32) return -1;
    Slot *s4 = NULL, *s2 = NULL;
    u16 tag4 = 0, tag2 = 0; u32 bkt4 = 0, bkt2 = 0;
    if (pos >= 4) {
        u32 bucket = fp_hash4(out, pos, FP_HB4, &tag4);
        bkt4 = bucket;
        Slot *a = &m->tab4[(size_t)bucket << 1];
        if (a->tag == tag4) s4 = a;
        else if (a[1].tag == tag4) s4 = &a[1];
    }
    int outb = -1, kc = 0;
    Slot *kc_slot = NULL; u16 *kc_pl = NULL; u32 kc_idx = 0, kc_code = 0;
    if (s4) {
        u32 meta = s4->meta, tot = meta & 0xFFF;
        if (tot) {
            u32 code = meta >> 12, nsym = code <= 4 ? code : s4->inl[2];
            u16 *pl = fs_pl(s4, code, m->pool);
            u32 ei = fp_esc_idx(0, nsym, tot);
            int pr = m->esc_p[ei];
            int escaped = rc_dec_bit(r, (u32)(((pr >> 4) | 1) & 4095));
            fp_esc_upd(m, ei, escaped);
            if (!escaped) {
                u32 rd = rc_sym_rd(r, tot);
                u32 diff = r->code, acc = 0, i = 0, v;
                if (code <= 4) {
                    u32 s0 = (u32)(pl[0] >> 8) * rd, s1 = (u32)(pl[1] >> 8) * rd;
                    u32 s2 = (u32)(pl[2] >> 8) * rd;
                    u32 c1 = s0, c2 = c1 + s1, c3 = c2 + s2;
                    i = (u32)(diff >= c1) + (u32)(diff >= c2) + (u32)(diff >= c3);
                    acc = (i >= 1 ? c1 : 0) + (i >= 2 ? s1 : 0) + (i >= 3 ? s2 : 0);
                    if (i >= nsym) return -1;
                    v = pl[i];
                } else {
                    u32 cap = fp_blk_cap[code - 5];
                    const u16 *gs = pl + cap;
                    u32 ng = (nsym + 7) >> 3, g = 0;
                    for (; g < ng; g++) {
                        u32 step = (u32)gs[g] * rd;
                        if (diff < step) break;
                        diff -= step; acc += step;
                    }
                    if (g >= ng) return -1;
                    u32 base = g << 3, end = base + 8; if (end > nsym) end = nsym;
                    i = base;
                    for (; i < end; i++) {
                        v = pl[i]; u32 step = (u32)(v >> 8) * rd;
                        if (diff < step) break;
                        diff -= step; acc += step;
                    }
                    if (i >= end) return -1;
                }
                rc_dec_sym_done(r, acc, v >> 8, rd);
                outb = (int)(v & 0xFF);
                kc = 1; kc_slot = s4; kc_pl = pl; kc_idx = i; kc_code = code;
            }
        }
    }
    if (outb < 0 && pos >= 2) {
        u32 bucket = fp_hash2(((u32)m->prev2 << 8) | m->prev1, FP_HB2, &tag2);
        bkt2 = bucket;
        Slot *a = &m->tab2[(size_t)bucket << 1];
        if (a->tag == tag2) s2 = a;
        else if (a[1].tag == tag2) s2 = &a[1];
        if (s2) {
            u32 meta = s2->meta, tot = meta & 0xFFF;
            if (tot) {
                u32 code = meta >> 12, nsym = code <= 4 ? code : s2->inl[2];
                u16 *pl = fs_pl(s2, code, m->pool);
                u32 ei = fp_esc_idx(1, nsym, tot);
                int pr = m->esc_p[ei];
                int escaped = rc_dec_bit(r, (u32)(((pr >> 4) | 1) & 4095));
                fp_esc_upd(m, ei, escaped);
                if (!escaped) {
                    u32 rd = rc_sym_rd(r, tot);
                    u32 diff = r->code, acc = 0, i = 0, v;
                    if (code <= 4) {
                        u32 s0 = (u32)(pl[0] >> 8) * rd, s1 = (u32)(pl[1] >> 8) * rd;
                        u32 s2 = (u32)(pl[2] >> 8) * rd;
                        u32 c1 = s0, c2 = c1 + s1, c3 = c2 + s2;
                        i = (u32)(diff >= c1) + (u32)(diff >= c2) + (u32)(diff >= c3);
                        acc = (i >= 1 ? c1 : 0) + (i >= 2 ? s1 : 0) + (i >= 3 ? s2 : 0);
                        if (i >= nsym) return -1;
                        v = pl[i];
                    } else {
                        u32 cap = fp_blk_cap[code - 5];
                        const u16 *gs = pl + cap;
                        u32 ng = (nsym + 7) >> 3, g = 0;
                        for (; g < ng; g++) {
                            u32 step = (u32)gs[g] * rd;
                            if (diff < step) break;
                            diff -= step; acc += step;
                        }
                        if (g >= ng) return -1;
                        u32 base = g << 3, end = base + 8; if (end > nsym) end = nsym;
                        i = base;
                        for (; i < end; i++) {
                            v = pl[i]; u32 step = (u32)(v >> 8) * rd;
                            if (diff < step) break;
                            diff -= step; acc += step;
                        }
                        if (i >= end) return -1;
                    }
                    rc_dec_sym_done(r, acc, v >> 8, rd);
                    outb = (int)(v & 0xFF);
                    kc = 2; kc_slot = s2; kc_pl = pl; kc_idx = i; kc_code = code;
                }
            }
        }
    }
    if (outb < 0) {
        outb = fp_dec_o1_o0(m, r, pos);
        if (outb < 0) return -1;
    }
    u8 b = (u8)outb;
    if (kc) {
        fp_ctx_update(m, kc_slot, kc_pl, kc_idx, kc_code);
        if (kc == 2 && pos >= 4) {
            Slot *s = s4;
            if (!s || s->tag != tag4) s = fp_find4(m, bkt4, tag4, 1);
            fp_ctx_add_fast(m, s, b);
        }
    } else {
        if (pos >= 4) {
            Slot *s = s4;
            if (!s || s->tag != tag4) s = fp_find4(m, bkt4, tag4, 1);
            fp_ctx_add_fast(m, s, b);
        }
        if (pos >= 2) {
            Slot *s = s2;
            if (!s || s->tag != tag2) s = fp_find2(m, bkt2, tag2, 1);
            fp_ctx_add_fast(m, s, b);
        }
        fp_o0_update(m, b);
        if (pos >= 1) fp_o1_update(m, m->prev1, b);
    }
    m->prev2 = m->prev1; m->prev1 = b;
    return (int)b;
}
static void fp_enc_byte(FModel *m, RC *r, const u8 *src, u32 pos, u8 b) {
    Slot *s4 = NULL, *s2 = NULL;
    u16 tag4 = 0, tag2 = 0; u32 bkt4 = 0, bkt2 = 0;
    if (pos >= 4) {
        u32 bucket = fp_hash4(src, pos, FP_HB4, &tag4);
        bkt4 = bucket;
        Slot *a = &m->tab4[(size_t)bucket << 1];
        if (a->tag == tag4) s4 = a;
        else if (a[1].tag == tag4) s4 = &a[1];
    }
    int kc = 0;
    Slot *kc_slot = NULL; u16 *kc_pl = NULL; u32 kc_idx = 0, kc_code = 0;
    if (s4) {
        u32 meta = s4->meta, tot = meta & 0xFFF;
        if (tot) {
            u32 code = meta >> 12, nsym = code <= 4 ? code : s4->inl[2];
            u16 *pl = fs_pl(s4, code, m->pool);
            u32 ei = fp_esc_idx(0, nsym, tot);
            int pr = m->esc_p[ei];
            int idx = -1;
            for (u32 i = 0; i < nsym; i++) if ((pl[i] & 0xFF) == b) { idx = (int)i; break; }
            rc_enc_bit(r, (u32)(((pr >> 4) | 1) & 4095), idx >= 0 ? 0 : 1);
            fp_esc_upd(m, ei, idx >= 0 ? 0 : 1);
            if (idx >= 0) {
                u32 rd = rc_sym_rd(r, tot);
                u32 cum = 0;
                for (u32 i = 0; i < (u32)idx; i++) cum += pl[i] >> 8;
                rc_enc_sym(r, cum, pl[idx] >> 8, rd);
                kc = 1; kc_slot = s4; kc_pl = pl; kc_idx = (u32)idx; kc_code = code;
            }
        }
    }
    if (!kc && pos >= 2) {
        u32 bucket = fp_hash2(((u32)m->prev2 << 8) | m->prev1, FP_HB2, &tag2);
        bkt2 = bucket;
        Slot *a = &m->tab2[(size_t)bucket << 1];
        if (a->tag == tag2) s2 = a;
        else if (a[1].tag == tag2) s2 = &a[1];
        if (s2) {
            u32 meta = s2->meta, tot = meta & 0xFFF;
            if (tot) {
                u32 code = meta >> 12, nsym = code <= 4 ? code : s2->inl[2];
                u16 *pl = fs_pl(s2, code, m->pool);
                u32 ei = fp_esc_idx(1, nsym, tot);
                int pr = m->esc_p[ei];
                int idx = -1;
                for (u32 i = 0; i < nsym; i++) if ((pl[i] & 0xFF) == b) { idx = (int)i; break; }
                rc_enc_bit(r, (u32)(((pr >> 4) | 1) & 4095), idx >= 0 ? 0 : 1);
                fp_esc_upd(m, ei, idx >= 0 ? 0 : 1);
                if (idx >= 0) {
                    u32 rd = rc_sym_rd(r, tot);
                    u32 cum = 0;
                    for (u32 i = 0; i < (u32)idx; i++) cum += pl[i] >> 8;
                    rc_enc_sym(r, cum, pl[idx] >> 8, rd);
                    kc = 2; kc_slot = s2; kc_pl = pl; kc_idx = (u32)idx; kc_code = code;
                }
            }
        }
    }
    if (!kc) fp_enc_o1_o0(m, r, pos, b);
    if (kc) {
        fp_ctx_update(m, kc_slot, kc_pl, kc_idx, kc_code);
        if (kc == 2 && pos >= 4) {
            Slot *s = s4;
            if (!s || s->tag != tag4) s = fp_find4(m, bkt4, tag4, 1);
            fp_ctx_add_fast(m, s, b);
        }
    } else {
        if (pos >= 4) {
            Slot *s = s4;
            if (!s || s->tag != tag4) s = fp_find4(m, bkt4, tag4, 1);
            fp_ctx_add_fast(m, s, b);
        }
        if (pos >= 2) {
            Slot *s = s2;
            if (!s || s->tag != tag2) s = fp_find2(m, bkt2, tag2, 1);
            fp_ctx_add_fast(m, s, b);
        }
        fp_o0_update(m, b);
        if (pos >= 1) fp_o1_update(m, m->prev1, b);
    }
    m->prev2 = m->prev1; m->prev1 = b;
}

/* ---------------- mode 0: pure PPM ---------------- */
static size_t enc_mode0(const u8 *src, u32 n, u8 *dst, size_t cap) {
    FModel *m = (FModel *)malloc(sizeof(FModel));
    if (!m) return 0;
    if (fm_init(m, n, 1) != 0) { fm_free(m); free(m); return 0; }
    RC r;
    rc_enc_init(&r, dst, cap);
    for (u32 pos = 0; pos < n; pos++) fp_enc_byte(m, &r, src, pos, src[pos]);
    rc_flush(&r);
    size_t len = r.over ? 0 : r.len;
    fm_free(m); free(m);
    return len;
}
static size_t dec_mode0(const u8 *in, size_t inlen, u8 *dst, u32 n) {
    FModel *m = (FModel *)malloc(sizeof(FModel));
    if (!m) return 0;
    if (fm_init(m, n, 1) != 0) { fm_free(m); free(m); return 0; }
    RC r;
    rc_dec_init(&r, in, inlen);
    size_t ok = (size_t)n;
    for (u32 pos = 0; pos < n; pos++) {
        int b = fp_dec_byte(m, &r, dst, pos);
        if (b < 0 || r.err) { ok = 0; break; }
        dst[pos] = (u8)b;
    }
    fm_free(m); free(m);
    return ok;
}

/* ---------------- mode 1: LZ77 + matched-literal coder ---------------- */
typedef struct {
    u16 cr[4][64];
    u16 cl[8][32];
    u16 cd[4][64];
    u16 crep[4];
    u16 cridx[4][4];
} CmdP;
typedef struct {
    u16 probs[8][0x300];
} LitP;
static void cmd_init(CmdP *c) {
    for (size_t i = 0; i < sizeof(*c) / sizeof(u16); i++) ((u16 *)c)[i] = 2048;
}
static void lit_init(LitP *l) {
    for (size_t i = 0; i < sizeof(*l) / sizeof(u16); i++) ((u16 *)l)[i] = 2048;
}
static inline void bt_upd(u16 *p, int bit) {
    int pr = *p;
    pr += ((bit ? 4096 : 0) - pr) >> 5;
    if (pr < 32) pr = 32;
    if (pr > 4064) pr = 4064;
    *p = (u16)pr;
}
static inline void bt_enc(RC *r, u16 *p, int k, u32 s) {
    u32 node = 1;
    for (int i = k - 1; i >= 0; i--) {
        int bit = (int)((s >> i) & 1u);
        int pr = p[node];
        rc_enc_bit(r, (u32)pr, bit);
        bt_upd(&p[node], bit);
        node = (node << 1) | (u32)bit;
    }
}
static inline u32 bt_dec(RC *r, u16 *p, int k) {
    u32 node = 1, s = 0;
    for (int i = 0; i < k; i++) {
        int pr = p[node];
        int bit = rc_dec_bit(r, (u32)pr);
        bt_upd(&p[node], bit);
        node = (node << 1) | (u32)bit;
        s = (s << 1) | (u32)bit;
    }
    return s;
}
static inline void lit_enc(RC *r, u16 *probs, u8 b, int matched, u8 mb) {
    u32 sym = 1;
    if (matched) {
        do {
            u32 mbit = (mb >> 7) & 1; mb <<= 1;
            u32 bit = (b >> 7) & 1; b <<= 1;
            u16 *p = &probs[((1 + mbit) << 8) + sym];
            int pr = *p;
            rc_enc_bit(r, (u32)pr, (int)bit);
            bt_upd(p, (int)bit);
            sym = (sym << 1) | bit;
            if (mbit != bit) matched = 0;
        } while (sym < 0x100);
    } else {
        do {
            u32 bit = (b >> 7) & 1; b <<= 1;
            u16 *p = &probs[sym];
            int pr = *p;
            rc_enc_bit(r, (u32)pr, (int)bit);
            bt_upd(p, (int)bit);
            sym = (sym << 1) | bit;
        } while (sym < 0x100);
    }
}
static inline u8 lit_dec(RC *r, u16 *probs, int matched, u8 mb) {
    u32 sym = 1;
    if (matched) {
        do {
            u32 mbit = (mb >> 7) & 1; mb <<= 1;
            u16 *p = &probs[((1 + mbit) << 8) + sym];
            int bit = rc_dec_bit(r, (u32)*p);
            bt_upd(p, bit);
            sym = (sym << 1) | (u32)bit;
            if (mbit != (u32)bit) matched = 0;
        } while (sym < 0x100);
    } else {
        do {
            u16 *p = &probs[sym];
            int bit = rc_dec_bit(r, (u32)*p);
            bt_upd(p, bit);
            sym = (sym << 1) | (u32)bit;
        } while (sym < 0x100);
    }
    return (u8)sym;
}
static inline u32 litrun_sym(u32 r) { return r < 16 ? r : 16 + (31u - (u32)__builtin_clz(r)) - 4; }
static inline int litrun_eb(u32 s) { return (int)(s - 12); }
static inline u32 len_sym(u32 l) { return l < 16 ? l : 16 + (31u - (u32)__builtin_clz(l)) - 4; }
static inline int len_eb(u32 s) { return (int)(s - 12); }
static inline u32 dslot_of(u32 d) { return d < 4 ? d : 4 + (31 - (u32)__builtin_clz(d)); }
static inline int dslot_eb(u32 s) { return s >= 4 ? (int)(s - 4) : 0; }
static inline u32 rc_of(u32 prev_len, u32 prev_type) { return prev_type == 2 ? 1 : (prev_len <= 4 ? 0 : prev_len <= 8 ? 2 : 3); }
static inline u32 lc_of(u32 prev_len, u32 litrun) { return (prev_len <= 4 ? 0 : prev_len <= 8 ? 1 : prev_len <= 16 ? 2 : 3) + (litrun > 0 ? 4 : 0); }
static inline u32 dc_of(u32 len) { return len <= 4 ? 0 : len <= 8 ? 1 : len <= 16 ? 2 : 3; }
static inline int rep_find(const u32 *reps, u32 d) {
    for (int i = 0; i < 4; i++) if (reps[i] == d) return i;
    return -1;
}
static inline void rep_move(u32 *reps, int r) {
    u32 d = reps[r];
    for (int i = r; i > 0; i--) reps[i] = reps[i - 1];
    reps[0] = d;
}
static inline void rep_shift(u32 *reps, u32 d) {
    for (int i = 3; i > 0; i--) reps[i] = reps[i - 1];
    reps[0] = d;
}
static inline u32 fp_mlen(const u8 *a, const u8 *b, u32 lim) {
    u32 l = 0;
    while (l + 8 <= lim) { u64 x, y; memcpy(&x, a + l, 8); memcpy(&y, b + l, 8); if (x != y) break; l += 8; }
    while (l < lim && a[l] == b[l]) l++;
    return l;
}
static inline int len_price10(u32 l) {
    if (l < 8) return 30 + 10 * (int)l;
    if (l < 16) return 60;
    if (l < 32) return 70;
    if (l < 64) return 80;
    if (l < 128) return 90;
    if (l < 256) return 100;
    if (l < 512) return 110;
    if (l < 1024) return 120;
    return 130;
}
static inline int dist_price10(u32 d, const u32 *reps) {
    for (int i = 0; i < 4; i++) if (reps[i] == d) return 20 + 10 * i;
    u32 s = dslot_of(d);
    return 40 + 10 * (int)s + (s >= 4 ? 10 * (int)(s - 4) : 0);
}
#define FP_LITP10 45
#define FP_LZ_DEPTH 32
#define FP_LZ_NICE 64
#define FP_LZ_MAXLEN 4096
#define FP_LZ_MINM 4

static inline void st_lit(u32 *state) { *state = *state < 4 ? 0 : *state < 10 ? *state - 3 : *state - 6; }
static inline void st_match(u32 *state) { *state = *state < 7 ? 7 : 10; }
static inline void st_rep(u32 *state) { *state = *state < 7 ? 8 : 11; }

static size_t enc_mode1(const u8 *src, u32 n, u8 *dst, size_t cap) {
    FModel *m = (FModel *)malloc(sizeof(FModel));
    if (!m) return 0;
    if (fm_init(m, n, 0) != 0) { fm_free(m); free(m); return 0; }
    CmdP *cp = (CmdP *)malloc(sizeof(CmdP));
    LitP *lp = (LitP *)malloc(sizeof(LitP));
    u32 W = 64;
    while (W < n && W < (8u << 20)) W <<= 1;
    u32 wmask = W - 1;
    u32 *head = (u32 *)malloc((size_t)(1u << 20) * sizeof(u32));
    u32 *prev = (u32 *)malloc((size_t)W * sizeof(u32));
    if (!cp || !lp || !head || !prev) { free(cp); free(lp); free(head); free(prev); fm_free(m); free(m); return 0; }
    cmd_init(cp); lit_init(lp);
    for (u32 i = 0; i < (1u << 20); i++) head[i] = FP_NIL;
    RC r;
    rc_enc_init(&r, dst, cap);
    u32 reps[4] = { 0, 0, 0, 0 };
    u32 pos = 0, litrun = 0, outpos = 0, prev_len = 0, prev_type = 0, state = 0;
    while (pos < n) {
        u32 bl = 0, bd = 0; int bscore = 0;
        for (int ri = 0; ri < 4; ri++) {
            u32 d = reps[ri];
            if (d && d <= pos) {
                u32 lim = n - pos; if (lim > FP_LZ_MAXLEN) lim = FP_LZ_MAXLEN; if (lim > FP_LZ_NICE) lim = FP_LZ_NICE;
                u32 l = fp_mlen(src + pos - d, src + pos, lim);
                if (l >= FP_LZ_MINM) {
                    int sc = (int)l * FP_LITP10 - len_price10(l) - dist_price10(d, reps);
                    if (sc > bscore) { bscore = sc; bl = l; bd = d; }
                }
            }
        }
        if (pos + FP_LZ_MINM <= n) {
            u32 v; memcpy(&v, src + pos, 4);
            u32 h = (v * 0x9E3779B1u) >> 12;
            u32 cur = head[h];
            prev[pos & wmask] = cur;
            head[h] = pos;
            u32 lim = n - pos; if (lim > FP_LZ_MAXLEN) lim = FP_LZ_MAXLEN;
            u32 slim = lim > FP_LZ_NICE ? FP_LZ_NICE : lim;
            u32 steps = 0;
            while (cur != FP_NIL && cur < pos && pos - cur <= W && steps < FP_LZ_DEPTH) {
                u32 l = fp_mlen(src + cur, src + pos, slim);
                if (l >= FP_LZ_MINM) {
                    int sc = (int)l * FP_LITP10 - len_price10(l) - dist_price10(pos - cur, reps);
                    if (sc > bscore) { bscore = sc; bl = l; bd = pos - cur; if (l >= FP_LZ_NICE) break; }
                }
                u32 nx = prev[cur & wmask];
                if (nx >= cur) break;
                cur = nx; steps++;
            }
        }
        if (bl >= FP_LZ_MINM && bl < FP_LZ_NICE && pos + 1 + FP_LZ_MINM <= n) {
            u32 v; memcpy(&v, src + pos + 1, 4);
            u32 h2 = (v * 0x9E3779B1u) >> 12;
            u32 cur = head[h2];
            u32 lim = n - (pos + 1); if (lim > FP_LZ_MAXLEN) lim = FP_LZ_MAXLEN;
            u32 slim = lim > FP_LZ_NICE ? FP_LZ_NICE : lim;
            u32 steps = 0;
            while (cur != FP_NIL && cur < pos + 1 && pos + 1 - cur <= W && steps < FP_LZ_DEPTH) {
                u32 l = fp_mlen(src + cur, src + pos + 1, slim);
                if (l >= FP_LZ_MINM) {
                    int sc = (int)l * FP_LITP10 - len_price10(l) - dist_price10(pos + 1 - cur, reps);
                    if (sc > bscore + FP_LITP10) { bl = 0; break; }
                }
                u32 nx = prev[cur & wmask];
                if (nx >= cur) break;
                cur = nx; steps++;
            }
        }
        if (bl >= FP_LZ_MINM && bscore > 0) {
            u32 lim2 = n - pos; if (lim2 > FP_LZ_MAXLEN) lim2 = FP_LZ_MAXLEN;
            u32 l2 = fp_mlen(src + pos - bd, src + pos, lim2);
            if (l2 > bl) bl = l2;
            u32 rs = litrun_sym(litrun);
            u32 rc = rc_of(prev_len, prev_type);
            bt_enc(&r, cp->cr[rc], 6, rs);
            if (rs >= 16) rc_enc_direct(&r, litrun - (1u << litrun_eb(rs)), litrun_eb(rs));
            for (u32 i = 0; i < litrun; i++) {
                u32 p = outpos + i;
                u8 mb = (reps[0] && reps[0] <= p) ? src[p - reps[0]] : 0;
                lit_enc(&r, lp->probs[(m->prev1 >> 5) & 7], src[p], state >= 7, mb);
                st_lit(&state);
                m->prev2 = m->prev1; m->prev1 = src[p];
            }
            outpos += litrun;
            u32 ls = len_sym(bl);
            u32 lc = lc_of(prev_len, litrun);
            bt_enc(&r, cp->cl[lc], 5, ls);
            if (ls >= 16) rc_enc_direct(&r, bl - (1u << len_eb(ls)), len_eb(ls));
            int ri = rep_find(reps, bd);
            u32 dc = dc_of(bl);
            bt_enc(&r, &cp->crep[dc], 1, ri >= 0 ? 1u : 0u);
            if (ri >= 0) {
                bt_enc(&r, cp->cridx[dc], 2, (u32)ri);
                rep_move(reps, ri);
                prev_type = 2;
                st_rep(&state);
            } else {
                u32 ds = dslot_of(bd);
                bt_enc(&r, cp->cd[dc], 6, ds);
                int eb = dslot_eb(ds);
                if (eb) rc_enc_direct(&r, bd - (1u << eb), eb);
                rep_shift(reps, bd);
                prev_type = 1;
                st_match(&state);
            }
            prev_len = bl;
            for (u32 k = 1; k < bl && pos + k + FP_LZ_MINM <= n; k++) {
                u32 v; memcpy(&v, src + pos + k, 4);
                u32 h = (v * 0x9E3779B1u) >> 12;
                prev[(pos + k) & wmask] = head[h];
                head[h] = pos + k;
            }
            pos += bl;
            outpos += bl;
            m->prev1 = src[pos - 1];
            m->prev2 = pos >= 2 ? src[pos - 2] : 0;
            litrun = 0;
        } else {
            litrun++; pos++;
        }
    }
    if (litrun) {
        u32 rs = litrun_sym(litrun);
        u32 rc = rc_of(prev_len, prev_type);
        bt_enc(&r, cp->cr[rc], 6, rs);
        if (rs >= 16) rc_enc_direct(&r, litrun - (1u << litrun_eb(rs)), litrun_eb(rs));
        for (u32 i = 0; i < litrun; i++) {
            u32 p = outpos + i;
            u8 mb = (reps[0] && reps[0] <= p) ? src[p - reps[0]] : 0;
            lit_enc(&r, lp->probs[(m->prev1 >> 5) & 7], src[p], state >= 7, mb);
            st_lit(&state);
            m->prev2 = m->prev1; m->prev1 = src[p];
        }
        outpos += litrun;
    }
    rc_flush(&r);
    size_t len = r.over ? 0 : r.len;
    free(cp); free(lp); free(head); free(prev); fm_free(m); free(m);
    return len;
}
static inline void fp_copy_match(u8 *dst, u32 pos, u32 dist, u32 len) {
    u8 *d = dst + pos, *s = dst + pos - dist;
    if (dist >= 8) {
        while (len >= 8) { memcpy(d, s, 8); d += 8; s += 8; len -= 8; }
        while (len--) *d++ = *s++;
    } else {
        while (len--) *d++ = *s++;
    }
}
static size_t dec_mode1(const u8 *in, size_t inlen, u8 *dst, u32 n) {
    FModel *m = (FModel *)malloc(sizeof(FModel));
    if (!m) return 0;
    if (fm_init(m, n, 0) != 0) { fm_free(m); free(m); return 0; }
    CmdP *cp = (CmdP *)malloc(sizeof(CmdP));
    LitP *lp = (LitP *)malloc(sizeof(LitP));
    if (!cp || !lp) { free(cp); free(lp); fm_free(m); free(m); return 0; }
    cmd_init(cp); lit_init(lp);
    RC r;
    rc_dec_init(&r, in, inlen);
    u32 reps[4] = { 0, 0, 0, 0 };
    u32 outpos = 0, prev_len = 0, prev_type = 0, state = 0;
    int ok = 1;
    while (outpos < n) {
        if (r.err || r.inpos > inlen + 16) { ok = 0; break; }
        u32 rc = rc_of(prev_len, prev_type);
        u32 rs = bt_dec(&r, cp->cr[rc], 6);
        if (rs > 43) { ok = 0; break; }
        u32 litrun = rs;
        if (rs >= 16) {
            int eb = litrun_eb(rs);
            litrun = (1u << eb) + rc_dec_direct(&r, eb);
        }
        if (litrun > n - outpos) { ok = 0; break; }
        for (u32 i = 0; i < litrun; i++) {
            u32 p = outpos + i;
            u8 mb = (reps[0] && reps[0] <= p) ? dst[p - reps[0]] : 0;
            u8 b = lit_dec(&r, lp->probs[(m->prev1 >> 5) & 7], state >= 7, mb);
            if (r.err) { ok = 0; break; }
            st_lit(&state);
            dst[p] = b;
            m->prev2 = m->prev1; m->prev1 = b;
        }
        if (!ok) break;
        outpos += litrun;
        if (outpos >= n) break;
        u32 lc = lc_of(prev_len, litrun);
        u32 ls = bt_dec(&r, cp->cl[lc], 5);
        if (ls > 24) { ok = 0; break; }
        u32 mlen = ls;
        if (ls >= 16) {
            int eb = len_eb(ls);
            mlen = (1u << eb) + rc_dec_direct(&r, eb);
        }
        if (mlen < 1 || mlen > n - outpos) { ok = 0; break; }
        u32 dc = dc_of(mlen);
        u32 isrep = bt_dec(&r, &cp->crep[dc], 1);
        u32 dist;
        if (isrep) {
            u32 ri = bt_dec(&r, cp->cridx[dc], 2);
            dist = reps[ri];
            if (dist == 0 || dist > outpos) { ok = 0; break; }
            rep_move(reps, (int)ri);
            prev_type = 2;
            st_rep(&state);
        } else {
            u32 ds = bt_dec(&r, cp->cd[dc], 6);
            if (ds > 35) { ok = 0; break; }
            int eb = dslot_eb(ds);
            dist = ds;
            if (ds >= 4) dist = (1u << eb) + rc_dec_direct(&r, eb);
            if (dist == 0 || dist > outpos) { ok = 0; break; }
            rep_shift(reps, dist);
            prev_type = 1;
            st_match(&state);
        }
        if (r.err) { ok = 0; break; }
        fp_copy_match(dst, outpos, dist, mlen);
        outpos += mlen;
        m->prev1 = dst[outpos - 1];
        m->prev2 = outpos >= 2 ? dst[outpos - 2] : 0;
        prev_len = mlen;
    }
    free(cp); free(lp); fm_free(m); free(m);
    return ok ? (size_t)n : 0;
}

/* ---------------- public API ---------------- */
size_t FPPM_compressBound(size_t n) {
    if (n > (SIZE_MAX - 65536) / 2) return 0;
    return n + (n >> 1) + 65536;
}
size_t FPPM_compress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    init_tables();
    g_fp_error = "ok";
    if (!src || !dst) { g_fp_error = "bad args"; return 0; }
    if (n > 0xFFFFFFFEu) { g_fp_error = "too large"; return 0; }
    if (cap < 5) { g_fp_error = "small cap"; return 0; }
    int filter = bcj_detect(src, n);
    const u8 *data = src;
    u8 *tmp = NULL;
    if (filter != BCJ_FILTER_NONE) {
        tmp = (u8 *)malloc(n ? n : 1);
        if (!tmp) { g_fp_error = "oom"; return 0; }
        if (n) memcpy(tmp, src, n);
        if (bcj_encode(filter, tmp, n) != 0) { free(tmp); g_fp_error = "bcj encode"; return 0; }
        data = tmp;
    }
    u32 crc = fp_crc32(src, n);
    if (n == 0) {
        dst[0] = (u8)(filter << 3);
        dst[1] = (u8)(crc & 0xFF); dst[2] = (u8)((crc >> 8) & 0xFF);
        dst[3] = (u8)((crc >> 16) & 0xFF); dst[4] = (u8)((crc >> 24) & 0xFF);
        free(tmp);
        return 5;
    }
    size_t cap_stream = cap - 5;
    /* Mode trial: files up to 1 MiB encode both modes in full and keep
     * the smaller; larger files trial both modes on a 1 MiB middle
     * sample (a smaller sample under-counts LZ77's long-range matches
     * and picks mode 0 on samba/mozilla). */
    int mode;
    size_t slen;
    if (n <= 1048576u) {
        size_t s0 = enc_mode0(data, (u32)n, dst + 5, cap_stream);
        size_t tcap = FPPM_compressBound(n);
        u8 *tbuf = (u8 *)malloc(tcap ? tcap : 1);
        if (!tbuf) { free(tmp); g_fp_error = "oom"; return 0; }
        size_t s1 = enc_mode1(data, (u32)n, tbuf, tcap);
        if (s1 && s1 <= cap_stream && (!s0 || s1 < s0)) {
            memcpy(dst + 5, tbuf, s1); mode = 1; slen = s1;
        } else { mode = 0; slen = s0; }
        free(tbuf);
    } else {
        u32 sl = 1048576u;
        u32 soff = (u32)((n - sl) / 2);
        size_t tcap = FPPM_compressBound(sl);
        u8 *tbuf = (u8 *)malloc(tcap ? tcap : 1);
        if (!tbuf) { free(tmp); g_fp_error = "oom"; return 0; }
        size_t s0 = enc_mode0(data + soff, sl, tbuf, tcap);
        size_t s1 = enc_mode1(data + soff, sl, tbuf, tcap);
        free(tbuf);
        if (!s0 && !s1) { free(tmp); g_fp_error = "encode failed"; return 0; }
        mode = (s1 && (!s0 || s1 < s0)) ? 1 : 0;
        if (mode == 0) slen = enc_mode0(data, (u32)n, dst + 5, cap_stream);
        else slen = enc_mode1(data, (u32)n, dst + 5, cap_stream);
    }
    free(tmp);
    if (!slen) { g_fp_error = "encode failed"; return 0; }
    dst[0] = (u8)((mode & 3) | ((filter & 7) << 3));
    dst[1] = (u8)(crc & 0xFF); dst[2] = (u8)((crc >> 8) & 0xFF);
    dst[3] = (u8)((crc >> 16) & 0xFF); dst[4] = (u8)((crc >> 24) & 0xFF);
    return 5 + slen;
}
size_t FPPM_decompress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    init_tables();
    g_fp_error = "ok";
    if (!src || !dst) { g_fp_error = "bad args"; return 0; }
    if (n < 5) { g_fp_error = "short"; return 0; }
    u8 flags = src[0];
    int mode = flags & 3;
    int filter = (flags >> 3) & 7;
    if (mode > 1 || filter > BCJ_FILTER_FLAG_MAX) { g_fp_error = "bad flags"; return 0; }
    u32 crc = (u32)src[1] | ((u32)src[2] << 8) | ((u32)src[3] << 16) | ((u32)src[4] << 24);
    if (cap == 0) {
        if (crc != 0) { g_fp_error = "crc mismatch"; return 0; }
        return 0;
    }
    if (cap > 0xFFFFFFFEu) { g_fp_error = "too large"; return 0; }
    size_t slen = n - 5;
    u8 *pad = (u8 *)malloc(slen + 128);
    if (!pad) { g_fp_error = "oom"; return 0; }
    memcpy(pad, src + 5, slen);
    memset(pad + slen, 0, 128);
    size_t rl;
    if (mode == 0) rl = dec_mode0(pad, slen, dst, (u32)cap);
    else rl = dec_mode1(pad, slen, dst, (u32)cap);
    free(pad);
    if (rl != cap) { g_fp_error = "decode failed"; return 0; }
    if (filter != BCJ_FILTER_NONE) {
        if (bcj_decode(filter, dst, cap) != 0) { g_fp_error = "bcj decode"; return 0; }
    }
    if (fp_crc32(dst, cap) != crc) { g_fp_error = "crc mismatch"; return 0; }
    return cap;
}
