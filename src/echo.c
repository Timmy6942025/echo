#include "echo.h"
#include "tables.h"

#include <stdlib.h>
#ifndef ECHO_AGCALC
#define ECHO_AGCALC 1
#endif
#ifndef ECHO_ST32
#define ECHO_ST32 1
#endif
#ifndef ECHO_APMCSE
#define ECHO_APMCSE 1
#endif
#ifndef ECHO_PROF7
#define ECHO_PROF7 1
#endif
#ifndef ECHO_FLATFAST
#define ECHO_FLATFAST 1
#endif
#include <string.h>
#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
#define ECHO_NEON 1
#endif

/* fastrec2 (profile 56) is only compiled into the main predictor object
 * (echo.o / echo_text.o); the text/small/neural variants never select it,
 * so excluding it there keeps the LTO binary compact. */
#if !defined(TXT_BUILD) && !defined(SMALL_BUILD)
#define ECHO_REC2 1
#else
#define ECHO_REC2 0
#endif

/* ------------------------------------------------------------------ */
/* Aligned table allocation                                            */
/* ------------------------------------------------------------------ */
/* calloc only guarantees 16-byte alignment, so with 32-byte EchoEntry
 * records half of the entry tables start at 16 mod 32 and every other
 * entry straddles a 64-byte cache line.  Over-allocate, round the base up
 * to ECHO_TBL_ALIGN, and keep the raw pointer in the word just before the
 * aligned block so tbl_free() can hand it back to free().  The block is
 * still calloc'd, so pages stay lazily zeroed exactly as before; the only
 * cost is at most ECHO_TBL_ALIGN + 8 bytes per table.  With
 * ECHO_TBL_HUGEPAGE the large blocks also get an MADV_HUGEPAGE hint. */
#ifndef ECHO_TBL_ALIGN
#define ECHO_TBL_ALIGN 64
#endif
#ifdef ECHO_TBL_HUGEPAGE
/* Declared here rather than via <sys/mman.h>: the strict -std=c11 build
 * hides madvise()/MADV_HUGEPAGE behind glibc's __USE_MISC. */
extern int madvise(void *, size_t, int);
#ifndef MADV_HUGEPAGE
#define MADV_HUGEPAGE 14
#endif
#endif
#ifndef ECHO_TBL_HP_MIN
#define ECHO_TBL_HP_MIN (2u << 20)
#endif

static void *tbl_alloc(size_t nmemb, size_t size) {
    size_t bytes = nmemb * size;
    void *raw = calloc(1, bytes + ECHO_TBL_ALIGN + sizeof(void *));
    if (!raw) return NULL;
    uintptr_t base = (uintptr_t)raw + sizeof(void *);
    uintptr_t aligned = (base + (ECHO_TBL_ALIGN - 1)) &
                        ~(uintptr_t)(ECHO_TBL_ALIGN - 1);
    ((void **)aligned)[-1] = raw;
#ifdef ECHO_TBL_HUGEPAGE
    if (bytes >= ECHO_TBL_HP_MIN) {
        uintptr_t s = (aligned + 4095) & ~(uintptr_t)4095;
        uintptr_t e = (aligned + bytes) & ~(uintptr_t)4095;
        if (e > s) madvise((void *)s, e - s, MADV_HUGEPAGE);
    }
#endif
    return (void *)aligned;
}

static void tbl_free(void *p) {
    if (p) free(((void **)p)[-1]);
}

int16_t echo_stretch_lut[ECHO_LUT_SIZE];
int32_t echo_stretch_clut[ECHO_LUT_SIZE];
uint16_t echo_squash_lut[2 * ECHO_LUT_OFFSET];
uint16_t echo_rate_lut[ECHO_COUNT_MAX + 1];
/* Saturating count increments n + (n < limit), precomputed.  The per-bit
 * update loops replace "cmp; cinc" (entry) / "tst; and; cinc" (flat) with
 * a single indexed load. */
static uint8_t echo_next_ecount[256];
static uint16_t echo_next_fcount[ECHO_COUNT_MAX + 1];
static uint32_t echo_flat_lut[ECHO_COUNT_MAX + 1];
#if ECHO_NEON && ECHO_ECOUNT_LIMIT <= 31
/* Byte planes of the rate LUT, for a two-plane NEON table gather.  Only
 * indices 0..ECHO_ECOUNT_LIMIT are ever used (counts saturate there). */
static uint8_t echo_rate_b0[32], echo_rate_b1[32];
/* 8-lane target vectors (4095 where the byte's bit is 1) for the entry
 * counter update: the byte fully determines them, so one load per byte
 * replaces five NEON ops per entry. */
static uint16_t echo_target_lut[256][8];
#endif

/* ------------------------------------------------------------------ */
/* LUTs — frozen in tables.h, so no libm is needed at runtime.         */
/* ------------------------------------------------------------------ */

void echo_init_tables(void) {
    static int done = 0;
    if (done) return;
    done = 1;
    memcpy(echo_stretch_lut, echo_stretch_table, sizeof(echo_stretch_lut));
    /* Clamp-folded stretch LUT: clut[i] == stretch[clamp(i, MIN, MAX)],
     * so predict needs no per-model probability clamps. */
    for (int i = 0; i < ECHO_LUT_SIZE; i++) {
        int v = i < ECHO_PROB_MIN ? ECHO_PROB_MIN
                                  : (i > ECHO_PROB_MAX ? ECHO_PROB_MAX : i);
        echo_stretch_clut[i] = echo_stretch_lut[v];
    }
    memcpy(echo_squash_lut, echo_squash_table, sizeof(echo_squash_lut));
    memcpy(echo_rate_lut, echo_rate_table, sizeof(echo_rate_lut));
#if ECHO_NEON && ECHO_ECOUNT_LIMIT <= 31
    for (unsigned i = 0; i < 32; i++) {
        uint16_t r = i <= ECHO_ECOUNT_LIMIT ? echo_rate_lut[i] : 0;
        echo_rate_b0[i] = (uint8_t)r;
        echo_rate_b1[i] = (uint8_t)(r >> 8);
    }
    for (unsigned b = 0; b < 256; b++)
        for (int j = 0; j < 8; j++)
            echo_target_lut[b][j] = (b & (0x80u >> j)) ? 4095 : 0;
#endif
    for (unsigned i = 0; i < 256; i++)
        echo_next_ecount[i] = (uint8_t)(i + (i < ECHO_ECOUNT_LIMIT));
    for (unsigned i = 0; i <= ECHO_COUNT_MAX; i++)
        echo_next_fcount[i] = (uint16_t)(i + (i < ECHO_COUNT_LIMIT));
    for (unsigned i = 0; i <= ECHO_COUNT_MAX; i++)
        echo_flat_lut[i] = (uint32_t)echo_rate_lut[i] | ((uint32_t)echo_next_fcount[i] << 16);
}

static inline uint64_t hash1(uint64_t k) {
    k *= 0x9E3779B97F4A7C15ULL;
    k ^= k >> 29;
    return k;
}

/* Little-endian 64-bit window of the previous-byte ring: prev[0] is the
 * newest byte, so the low N bytes of this load are exactly the N-byte
 * context prev[N-1]..prev[0]. */
static inline uint64_t prev_window(const uint8_t *prev) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    uint64_t v;
    memcpy(&v, prev, sizeof(v));
    return v;
#else
    uint64_t v = 0;
    for (int i = 7; i >= 0; i--) v = (v << 8) | prev[i];
    return v;
#endif
}

static inline uint32_t len_bucket(uint32_t ml) {
    if (ml < 16) return ml;
    if (ml < 32) return 16 + ((ml - 16) >> 2);   /* 16..19 */
    if (ml < 64) return 20 + ((ml - 32) >> 3);   /* 20..23 */
    if (ml < 256) return 24 + ((ml - 64) >> 5);  /* 24..29 */
    return 31;
}

/* ------------------------------------------------------------------ */
/* Tables                                                              */
/* ------------------------------------------------------------------ */

enum {
    M_O2 = 0, M_O3, M_O4, M_O5, M_O6, M_O7, M_O8, M_O10, M_WORD, M_SPARSE,
    M_IND, M_POS4, M_RUN,
    M_O0, M_O1, M_PREFIX, M_MATCH_A, M_MATCH_B
};

/* Entry-table sizes (log2 entries). */
static const int entry_bits[ECHO_NENTRY] = {
    ECHO_HIBITS,    ECHO_HIBITS,    ECHO_HIBITS,
    ECHO_HIBITS_HI, ECHO_HIBITS_HI, ECHO_HIBITS_HI,
    ECHO_HIBITS_HI, ECHO_HIBITS_HI,
    ECHO_HIBITS,    ECHO_HIBITS,    ECHO_HIBITS,
    ECHO_HIBITS_HI, ECHO_RUN_BITS,
};

/* Size-gated entry-table scaling.  Above ECHO_SCALE_MIN input bytes the
 * entry tables grow by ECHO_SCALE_EXTRA bits (ECHO_SCALE_EXTRA_HI for
 * the small high-order tables), optionally a second step at
 * ECHO_SCALE_MIN2.  Everything is capped.  Below ECHO_SCALE_MIN nothing
 * changes, so small inputs stay byte-identical.  Match tables have their
 * own history-based gate (ECHO_MATCH_GATE) and are not touched here. */
#ifndef ECHO_SPARSE_MAX
/* Inputs up to this size use sparse entry tables: the dense tables are
 * mostly empty at these sizes and the sparse map is a pure key->entry
 * store, so output is identical. */
#define ECHO_SPARSE_MAX 32768
#endif
#ifndef ECHO_LAZY_APM_MAX
/* Inputs up to this size initialise APM rows lazily: the tables are
 * mostly untouched at tiny sizes, and the lazy path is byte-identical.
 * Larger inputs keep the eager fill and the check-free hot path. */
#define ECHO_LAZY_APM_MAX 65536
#endif
#ifndef ECHO_SCALE_MIN
/* Aligned with the match-table growth gate (ECHO_MATCH_GATE, 4 MiB):
 * entry tables only grow for genuinely large inputs.  At 2 MiB the
 * +2-bit scaling already costs eventlog 360 B while enwik gains are
 * data-dependent, and a length gate cannot tell the two apart. */
#define ECHO_SCALE_MIN ECHO_MATCH_GATE
#endif
#ifndef ECHO_SCALE_MIN2
#define ECHO_SCALE_MIN2 0
#endif
#ifndef ECHO_SCALE_EXTRA
#define ECHO_SCALE_EXTRA 2
#endif
#ifndef ECHO_SCALE_EXTRA2
#define ECHO_SCALE_EXTRA2 4
#endif
#ifndef ECHO_SCALE_EXTRA_HI
#define ECHO_SCALE_EXTRA_HI ECHO_SCALE_EXTRA
#endif
#ifndef ECHO_SCALE_MAXBITS
#define ECHO_SCALE_MAXBITS 21
#endif

/* Cold-start mixer prior/bias (per-object overridable; defaults are the
 * shipped values, so existing objects encode byte-identically). */
#ifndef ECHO_MIX_PRIOR
#define ECHO_MIX_PRIOR 131072
#endif
#ifndef ECHO_MIX_BIAS
#define ECHO_MIX_BIAS 16384
#endif

/* Flat-table sizes (log2 slots). */
#ifdef ECHO_SMALL_FLAT
static const int flat_bits[ECHO_NFLAT] = { 3, 10, 10, 11, 11 };
#else
static const int flat_bits[ECHO_NFLAT] = { 3, 11, 11, 12, 12 };
#endif

static const EchoEntry entry_fresh = {
    {ECHO_FRESH_P,ECHO_FRESH_P,ECHO_FRESH_P,ECHO_FRESH_P,
     ECHO_FRESH_P,ECHO_FRESH_P,ECHO_FRESH_P,ECHO_FRESH_P},
    {0,0,0,0,0,0,0,0}, 0, 0
};

/* Tables are calloc'd and initialised lazily: a zero checksum never matches
 * a real fingerprint (which is forced odd), so the first touch of a slot
 * resets it. Session start therefore costs no table writes at all. */

/* Dense-path entry reset: a fresh entry is a uniform pattern (p=2048,
 * n=0, chk=fp, pad untouched at its calloc'd 0), so two NEON stores
 * replace the 32-byte struct copy.  Byte-identical state. */
static inline void entry_reset(EchoEntry *e, uint32_t fp) {
#if ECHO_NEON
    vst1q_u16(e->p, vdupq_n_u16(ECHO_FRESH_P));
    vst1_u8(e->n, vdup_n_u8(0));
#else
    for (int j = 0; j < 8; j++) { e->p[j] = ECHO_FRESH_P; e->n[j] = 0; }
#endif
    e->chk = fp;
}

static void etable_init(EchoEntryTable *t, int bits) {
    size_t size = (size_t)1 << bits;
    t->mask = (uint32_t)(size - 1);
    t->bits = (uint8_t)bits;
    t->shift = (uint8_t)(64 - bits);
    t->shift2 = (uint8_t)(bits <= 32 ? 64 - 2 * bits : 0);
    t->e = tbl_alloc(size, sizeof(EchoEntry));
    if (!t->e) abort();
    t->map = NULL; t->cap = 0; t->nused = 0;
}

/* Entry-table slot for a context hash.  The table geometry is runtime
 * (size-gated scaling), so the slice shift comes from the table; the
 * mask load was already on the hot path. */
static inline size_t etable_index(const EchoEntryTable *t, uint64_t h) {
#if ECHO_ET_IDX_TOP && ECHO_ET_IDX_FOLD == 1
    return (size_t)(((h >> t->shift) ^ (h >> 32)) & t->mask);
#elif ECHO_ET_IDX_TOP && ECHO_ET_IDX_FOLD == 2
    return (size_t)(((h >> t->shift) ^ (h >> t->shift2)) & t->mask);
#elif ECHO_ET_IDX_TOP
    return (size_t)((h >> t->shift) & t->mask);
#else
    return (size_t)((h >> ECHO_ET_IDX_SHIFT) & t->mask);
#endif
}

/* Sparse entry map: a packed array of EchoEntry (nused entries) plus a
 * compact uint16_t open-addressed index (entry_index + 1, 0 = empty).
 * The entry's unused `pad` field stores the dense-table index, so the
 * per-entry footprint is the same 32 bytes as the dense table instead of
 * 36 bytes, and the index is 2 bytes per slot.  Semantics are identical
 * to the dense array: same idx/fingerprint reset, same entry values. */
typedef struct {
    EchoEntry *ent;
    uint16_t *idx;
    uint32_t ecap, icap, nused;
    EchoEntry overflow;   /* shared entry once a capped map is full */
} EchoSparseMap;

static void etable_sparse_free(EchoEntryTable *t) {
    EchoSparseMap *m = (EchoSparseMap *)t->map;
    if (m) { free(m->ent); free(m->idx); free(m); }
    t->map = NULL; t->cap = 0; t->nused = 0;
}

static void etable_sparse_init(EchoEntryTable *t, uint32_t ecap, uint32_t icap) {
    EchoSparseMap *m = calloc(1, sizeof(*m));
    if (!m) abort();
    m->ecap = ecap; m->icap = icap;
    m->ent = calloc(ecap, sizeof(EchoEntry));
    m->idx = calloc(icap, sizeof(uint16_t));
    if (!m->ent || !m->idx) abort();
    m->overflow = entry_fresh;
    t->map = m; t->cap = 1; t->nused = 0;
}

static void etable_sparse_grow_entries(EchoSparseMap *m) {
    uint32_t ncap = m->ecap ? m->ecap + (m->ecap >> 2) : 256;
    EchoEntry *ne = realloc(m->ent, (size_t)ncap * sizeof(EchoEntry));
    if (!ne) abort();
    m->ent = ne; m->ecap = ncap;
}

static void etable_sparse_grow_index(EchoSparseMap *m) {
    uint32_t nicap = m->icap ? m->icap << 1 : 512;
    uint16_t *ni = calloc(nicap, sizeof(uint16_t));
    if (!ni) abort();
    uint32_t mask = nicap - 1;
    for (uint32_t i = 0; i < m->nused; i++) {
        uint32_t idx = m->ent[i].pad;
        uint32_t s = (idx * 2654435761u) & mask;
        while (ni[s]) s = (s + 1) & mask;
        ni[s] = (uint16_t)(i + 1);
    }
    free(m->idx); m->idx = ni; m->icap = nicap;
}

static void etable_densify(EchoPredictor *p, int k) {
    EchoEntryTable *t = &p->et[k];
    uint32_t slots = t->mask + 1;
    EchoEntry *dense = tbl_alloc(slots, sizeof(EchoEntry));
    if (!dense) abort();
    EchoSparseMap *m = (EchoSparseMap *)t->map;
    for (uint32_t i = 0; i < m->nused; i++) {
        uint32_t idx = m->ent[i].pad;
        dense[idx] = m->ent[i];
        dense[idx].pad = 0;
    }
    etable_sparse_free(t);
    t->e = dense;
    p->sparse_any = 0;
    for (int j = 0; j < ECHO_NENTRY; j++) if (p->et[j].cap) { p->sparse_any = 1; break; }
}

/* Growth of a sparse map is safe for pointers returned earlier in the
 * same byte: each table is resolved exactly once per begin_byte, and only
 * that table's map moves.  The map is a pure key->entry store; its size
 * never changes what is stored, so output is identical to the dense
 * table's. */
static inline EchoEntry *etable_sparse_ensure(EchoPredictor *p, int k, uint32_t idx, uint32_t fp) {
    EchoEntryTable *t = &p->et[k];
    EchoSparseMap *m = (EchoSparseMap *)t->map;
    if (p->sparse_cap && (k == M_SPARSE || k == M_IND) && m->nused >= p->sparse_cap)
        return &m->overflow;
    if (m->nused >= 65535 ||
        m->nused + (m->icap >> 4) >= t->mask + 1) {
        /* Densify once the packed sparse map (entries + index) would be
         * larger than the dense table. */
        etable_densify(p, k);
        EchoEntry *e = &t->e[idx];
        if (e->chk != fp) { *e = entry_fresh; e->chk = fp; }
        return e;
    }
    if ((m->nused + 1) * 4 > m->icap * 3)
        etable_sparse_grow_index(m);
    uint32_t mask = m->icap - 1;
    uint32_t s = (idx * 2654435761u) & mask;
    for (;;) {
        uint16_t v = m->idx[s];
        if (v == 0) {
            if (m->nused == m->ecap) etable_sparse_grow_entries(m);
            uint32_t ei = m->nused++;
            EchoEntry *e = &m->ent[ei];
            *e = entry_fresh; e->chk = fp; e->pad = idx;
            m->idx[s] = (uint16_t)(ei + 1);
            t->nused = m->nused;
            return e;
        }
        EchoEntry *e = &m->ent[v - 1];
        if (e->pad == idx) {
            if (e->chk != fp) { *e = entry_fresh; e->chk = fp; e->pad = idx; }
            return e;
        }
        s = (s + 1) & mask;
    }
}

/* Sparse match map: packed uint32_t entries, (slot << 16) | val, 0 =
 * empty.  Sparse mode is only used for inputs <= ECHO_SPARSE_MAX (32768
 * bytes), where positions (val = hist_len + 1) fit in 16 bits; a session
 * that grows past 65535 bytes densifies the maps first (push_byte).  The
 * slot is 16 bits (match tables are 2^16 slots), so slot 0 with val > 0
 * is the nonzero value val itself and decodes as slot 0. */
static uint32_t *match_dense_ptr(EchoPredictor *p, int t) {
    return t == 0 ? p->match_tab : t == 1 ? p->match_tab2 : t == 2 ? p->match_tab3 : p->match_tab_s;
}
static void match_tables_grow(EchoPredictor *p);

static __attribute__((noinline)) void match_tab_densify(EchoPredictor *p, int t) {
    uint32_t *dense = tbl_alloc((size_t)p->match_mask + 1, sizeof(uint32_t));
    if (!dense) abort();
    uint32_t *mp = (uint32_t *)p->match_map[t];
    for (uint32_t i = 0; i < p->match_cap[t]; i++) {
        uint32_t v = mp[i];
        if (!v || !(v & 0xFFFF)) continue;
        dense[v >> 16] = v & 0xFFFF;
    }
    free(mp);
    p->match_map[t] = NULL; p->match_cap[t] = 0; p->match_nused[t] = 0;
    switch (t) {
        case 0: p->match_tab = dense; break;
        case 1: p->match_tab2 = dense; break;
        case 2: p->match_tab3 = dense; break;
        default: p->match_tab_s = dense; break;
    }
}

static __attribute__((noinline)) void match_tab_grow(EchoPredictor *p, int t) {
    uint32_t ncap = p->match_cap[t] << 1;
    uint32_t *nmap = calloc(ncap, sizeof(uint32_t));
    if (!nmap) abort();
    uint32_t *mp = (uint32_t *)p->match_map[t];
    uint32_t mask = ncap - 1;
    uint32_t nused = 0;
    for (uint32_t i = 0; i < p->match_cap[t]; i++) {
        uint32_t v = mp[i];
        if (!v || !(v & 0xFFFF)) continue;
        uint32_t slot = v >> 16;
        uint32_t s = (slot * 2654435761u) & mask;
        while (nmap[s]) s = (s + 1) & mask;
        nmap[s] = v;
        nused++;
    }
    free(mp);
    p->match_map[t] = nmap;
    p->match_cap[t] = ncap;
    p->match_nused[t] = nused;
}

static inline uint32_t mtab_get(EchoPredictor *p, int t, uint32_t slot) {
    if (!p->match_map[t]) return match_dense_ptr(p, t)[slot];
    uint32_t *mp = (uint32_t *)p->match_map[t];
    uint32_t capm = p->match_cap[t] - 1;
    uint32_t s = (slot * 2654435761u) & capm;
    for (;;) {
        uint32_t v = mp[s];
        if (v == 0) return 0;
        if ((v >> 16) == slot) return v & 0xFFFF;
        s = (s + 1) & capm;
    }
}

static inline void mtab_set(EchoPredictor *p, int t, uint32_t slot, uint32_t val) {
    if (!p->match_map[t]) { match_dense_ptr(p, t)[slot] = val; return; }
    uint32_t *mp = (uint32_t *)p->match_map[t];
    uint32_t capm = p->match_cap[t] - 1;
    uint32_t s = (slot * 2654435761u) & capm;
    uint32_t first_tomb = UINT32_MAX;
    for (;;) {
        uint32_t v = mp[s];
        if (v == 0) {
            if (!val) return;
            if ((p->match_nused[t] + 1) * 4 > p->match_cap[t] * 3) {
                if (p->match_cap[t] * 2 <= p->match_mask + 1) {
                    match_tab_grow(p, t);
                    mp = (uint32_t *)p->match_map[t];
                    capm = p->match_cap[t] - 1;
                    s = (slot * 2654435761u) & capm;
                    first_tomb = UINT32_MAX;
                    continue;
                }
                match_tab_densify(p, t);
                match_dense_ptr(p, t)[slot] = val;
                return;
            }
            uint32_t at = first_tomb != UINT32_MAX ? first_tomb : s;
            mp[at] = (slot << 16) | val;
            if (at == s) p->match_nused[t]++;
            return;
        }
        if ((v >> 16) == slot) { mp[s] = (slot << 16) | val; return; }
        if ((v & 0xFFFF) == 0 && first_tomb == UINT32_MAX) first_tomb = s;
        s = (s + 1) & capm;
    }
}

static __attribute__((noinline)) void ind_map_grow(EchoPredictor *p) {
    uint32_t ncap = p->ind_cap << 1;
    uint32_t *nmap = calloc(ncap, sizeof(uint32_t));
    if (!nmap) abort();
    uint32_t mask = ncap - 1;
    for (uint32_t i = 0; i < p->ind_cap; i++) {
        uint32_t v = p->ind_map[i];
        if (!v) continue;
        uint32_t key = v >> 9;
        uint32_t s = (key * 2654435761u) & mask;
        while (nmap[s]) s = (s + 1) & mask;
        nmap[s] = v;
    }
    free(p->ind_map);
    p->ind_map = nmap;
    p->ind_cap = ncap;
}

static inline uint8_t ind_get(const EchoPredictor *p, uint32_t key) {
    if (!p->ind_map) return p->ind_tab[key];
    uint32_t mask = p->ind_cap - 1;
    uint32_t s = (key * 2654435761u) & mask;
    for (;;) {
        uint32_t v = p->ind_map[s];
        if (!v) return 0;
        if ((v >> 9) == key) return (uint8_t)((v & 0x1FF) - 1);
        s = (s + 1) & mask;
    }
}

static inline void ind_set(EchoPredictor *p, uint32_t key, uint8_t val) {
    if (!p->ind_map) { p->ind_tab[key] = val; return; }
    uint32_t mask = p->ind_cap - 1;
    uint32_t s = (key * 2654435761u) & mask;
    uint32_t entry = (key << 9) | ((uint32_t)val + 1);
    for (;;) {
        uint32_t v = p->ind_map[s];
        if (!v) {
            if ((p->ind_nused + 1) * 4 > p->ind_cap * 3) {
                ind_map_grow(p);
                mask = p->ind_cap - 1;
                s = (key * 2654435761u) & mask;
                continue;
            }
            p->ind_map[s] = entry;
            p->ind_nused++;
            return;
        }
        if ((v >> 9) == key) { p->ind_map[s] = entry; return; }
        s = (s + 1) & mask;
    }
}

static void etable_sparse_convert(EchoPredictor *p, size_t hint) {
    (void)hint;
    for (int k = 0; k < ECHO_NENTRY; k++) {
        EchoEntryTable *t = &p->et[k];
        if (t->cap || !t->e) continue;   /* sparse already / lazily released */
        uint32_t slots = t->mask + 1;
        if (slots <= 1024) continue;
        tbl_free(t->e); t->e = NULL;
        etable_sparse_init(t, 256, 512);   /* grown on demand */
    }
    for (int j = 0; j < ECHO_NENTRY; j++) if (p->et[j].cap) { p->sparse_any = 1; break; }
    for (int t = 0; t < 4; t++) {
        if (p->match_map[t]) continue;
        uint32_t cap = 1024;   /* grown on demand, see mtab_set */
        tbl_free(match_dense_ptr(p, t));
        switch (t) {
            case 0: p->match_tab = NULL; break;
            case 1: p->match_tab2 = NULL; break;
            case 2: p->match_tab3 = NULL; break;
            default: p->match_tab_s = NULL; break;
        }
        p->match_map[t] = calloc(cap, sizeof(uint32_t));
        if (!p->match_map[t]) abort();
        p->match_cap[t] = cap; p->match_nused[t] = 0;
    }
    if (p->ind_tab) {
        tbl_free(p->ind_tab); p->ind_tab = NULL;
    }
    if (!p->ind_map) {
        p->ind_map = calloc(1024, sizeof(uint32_t));
        if (!p->ind_map) abort();
        p->ind_cap = 1024; p->ind_nused = 0;
    }
}

static void ftable_init(EchoFlatTable *t, int bits) {
    size_t size = (size_t)1 << bits;
    t->mask = (uint32_t)(size - 1);
    t->s = tbl_alloc(size, sizeof(EchoSlot));
    if (!t->s) abort();
}

static inline size_t ftable_slot(EchoFlatTable *t, uint64_t key) {
    size_t idx = (size_t)(key & t->mask);
    uint32_t fp = (uint32_t)key | 1u;
    EchoSlot *sl = &t->s[idx];
    if (sl->chk != fp) {
        sl->chk = fp;
        sl->t = ECHO_P_INIT;
    }
    return idx;
}

static inline uint16_t ftable_prob(const EchoFlatTable *t, size_t idx) {
    uint32_t p = t->s[idx].t >> 20;
    if (p < ECHO_PROB_MIN) p = ECHO_PROB_MIN;
    if (p > ECHO_PROB_MAX) p = ECHO_PROB_MAX;
    return (uint16_t)p;
}

static inline void ftable_update_ptr(EchoSlot *sl, int32_t target) {
    uint32_t s = sl->t;
    uint32_t n = s & ECHO_COUNT_MAX;
    int32_t p = (int32_t)(s >> 10);
    uint32_t rn = echo_flat_lut[n];
    p += (int32_t)(((int64_t)(target - p) * (int32_t)(rn & 0xFFFF)) >> 16);
    sl->t = ((uint32_t)p << 10) | (rn >> 16);
}
static inline void ftable_update(EchoFlatTable *t, size_t idx, int32_t target) {
    ftable_update_ptr(&t->s[idx], target);
}

/* ------------------------------------------------------------------ */
/* APM (secondary symbol estimation)                                   */
/* ------------------------------------------------------------------ */

static inline void apm_row_fill(uint16_t *row) {
    for (int i = 0; i < ECHO_APM_KNOTS; i++) {
        int v = i * 128;
        if (v > 4095) v = 4095;
        row[i] = (uint16_t)v;
    }
}
static inline void apm_ensure(EchoApm *a, int ctx) {
    uint8_t bit = (uint8_t)(1u << (ctx & 7));
    if (a->init[ctx >> 3] & bit) return;
    apm_row_fill(a->t + (size_t)ctx * ECHO_APM_KNOTS);
    a->init[ctx >> 3] |= bit;
}
static __attribute__((noinline)) void apm_ensure_byte(EchoApm *a, int base) {
    for (int j = 0; j < 8; j++) apm_ensure(a, base + j);
}
static void apm_fill(EchoApm *a) {
    /* Lazy fresh state: rows are initialised on first access, so small
     * inputs never touch the whole table.  Byte-identical to filling
     * every row with the ramp up front. */
    memset(a->init, 0, (size_t)(a->nctx + 7) / 8);
    a->lazy = 1;
}
static void apm_fill_all(EchoApm *a) {
    /* Eager fresh state for large inputs: fill every row once and drop
     * the per-access lazy check from the hot path. */
    apm_row_fill(a->t);
    for (int c = 1; c < a->nctx; c++)
        memcpy(a->t + (size_t)c * ECHO_APM_KNOTS, a->t,
               ECHO_APM_KNOTS * sizeof(uint16_t));
    memset(a->init, 0xFF, (size_t)(a->nctx + 7) / 8);
    a->lazy = 0;
}
static void apm_init(EchoApm *a, int nctx) {
    a->nctx = nctx;
    a->t = tbl_alloc((size_t)nctx * ECHO_APM_KNOTS, sizeof(uint16_t));
    if (!a->t) abort();
    a->init = calloc((size_t)(nctx + 7) / 8, 1);
    if (!a->init) abort();
    apm_fill(a);
}

static void apm_free(EchoApm *a) { tbl_free(a->t); free(a->init); a->init = NULL; }

static inline __attribute__((always_inline)) int apm_pp(EchoApm *a, int ctx, int p12,
                         int *w_out, const uint16_t **row_out) {
    if (a->lazy) apm_ensure(a, ctx);
    int i = p12 >> 7;
    int w = p12 & 127;
    const uint16_t *row = a->t + (size_t)ctx * ECHO_APM_KNOTS + i;
    *w_out = w;
    *row_out = row;
    /* a + ((b - a) * w >> 7) is exactly (a * (128 - w) + b * w) >> 7:
     * 128*a is a multiple of 128, and the shift floors the remainder. */
    return (int)((uint32_t)row[0] +
                 (uint32_t)(((int)row[1] - (int)row[0]) * w >> 7));
}

/* Same interpolation, but the caller already holds the row base for
 * context bits above j (base + j*33 is added here).  The eager variant
 * has no lazy check: begin_byte() ensures all eight rows of the byte's
 * base context when the table is lazy, so the hot path stays branchless
 * for the MAX/NCI builds (record corpora). */
static inline __attribute__((always_inline)) int apm_pp_b_eager(const uint16_t *tbase, int j, int p12,
                                 int *w_out, const uint16_t **row_out) {
    int i = p12 >> 7;
    int w = p12 & 127;
    const uint16_t *row = tbase + (size_t)j * ECHO_APM_KNOTS + i;
    *w_out = w;
    *row_out = row;
    return (int)((uint32_t)row[0] +
                 (uint32_t)(((int)row[1] - (int)row[0]) * w >> 7));
}
static inline __attribute__((always_inline)) int apm_pp_b_lazy(EchoApm *a, int base_ctx, int j, int p12,
                                int *w_out, const uint16_t **row_out) {
    int ctx = base_ctx + j;
    apm_ensure(a, ctx);
    int i = p12 >> 7;
    int w = p12 & 127;
    const uint16_t *row = a->t + (size_t)ctx * ECHO_APM_KNOTS + i;
    *w_out = w;
    *row_out = row;
    return (int)((uint32_t)row[0] +
                 (uint32_t)(((int)row[1] - (int)row[0]) * w >> 7));
}

static inline void apm_update_row(uint16_t *row, int w, int bit, int rate) {
    int target = bit ? 4095 : 0;
    int v0 = row[0], v1 = row[1];
    v0 += ((target - v0) * (128 - w)) >> rate;
    v1 += ((target - v1) * w) >> rate;
    /* No clamp needed: w <= 127 and rate >= 10 in all shipped objects,
     * so each step is at most 1/8 of the distance to target. */
    row[0] = (uint16_t)v0;
    row[1] = (uint16_t)v1;
}

#if ECHO_NEON
/* apm_update_two reads a1_w and a2_w with one 64-bit load. */
_Static_assert(offsetof(EchoBitState, a2_w) ==
               offsetof(EchoBitState, a1_w) + (size_t)sizeof(int),
               "a1_w/a2_w must be adjacent");
/* Update two APM rows at once: four 32-bit lanes [A0, A1, B0, B1] with
 * weights [128-wA, wA, 128-wB, wB].  Every lane is an independent copy of
 * the scalar 32-bit arithmetic above, including the arithmetic shift, so
 * the result is bit-exact.  a1_w/a2_w are adjacent ints, so one 64-bit
 * load brings in both weights; the two 32-bit stores each rewrite exactly
 * row[0..1] (rows are uint16-aligned, which aarch64 allows for normal
 * memory). */
static inline void apm_update_two(uint16_t *rowA, uint16_t *rowB,
                                  const int *w2, int bit) {
    int32_t target = bit ? 4095 : 0;
    uint32x2_t vw = vld1_u32((const uint32_t *)w2);      /* [wA, wB] */
    uint32x4_t wc = vcombine_u32(vw, vw);                /* [wA, wB] x2 */
    uint32x4_t v = vcombine_u32(vget_low_u32(vmovl_u16(vld1_u16(rowA))),
                               vget_low_u32(vmovl_u16(vld1_u16(rowB))));
    int32x4_t d = vsubq_s32(vdupq_n_s32(target), vreinterpretq_s32_u32(v));
    int32x4_t wv = vreinterpretq_s32_u32(vzip1q_u32(
        vsubq_u32(vdupq_n_u32(128), wc), wc));
    int32x4_t prod = vmulq_s32(d, wv);
#if ECHO_APM1_RATE == ECHO_APM2_RATE
    prod = vshrq_n_s32(prod, ECHO_APM1_RATE);
#else
    prod = vshlq_s32(prod, vcombine_s32(vdup_n_s32(-ECHO_APM1_RATE),
                                       vdup_n_s32(-ECHO_APM2_RATE)));
#endif
    int16x4_t res = vmovn_s32(vaddq_s32(vreinterpretq_s32_u32(v), prod));
    uint32x2_t packed = vreinterpret_u32_s16(res);
    /* Rows are uint16-aligned, not 4-byte aligned: store through memcpy
     * (a single unaligned STR on aarch64) instead of a 32-bit store,
     * which is C-level UB even where the hardware tolerates it. */
    uint32_t p0 = vget_lane_u32(packed, 0);
    uint32_t p1 = vget_lane_u32(packed, 1);
    memcpy(rowA, &p0, sizeof p0);
    memcpy(rowB, &p1, sizeof p1);
}
#endif

/* ------------------------------------------------------------------ */
/* Predictor                                                           */
/* ------------------------------------------------------------------ */

void echo_predictor_set_mask(EchoPredictor *p, uint32_t drop_mask) {
    int n = 0, ne = 0;
    memset(p->apos, 0xFF, sizeof(p->apos));
    for (int k = 0; k < ECHO_NMODELS; k++) {
        /* MATCH_A/B may be disabled at compile time for tiny builds. */
        if (drop_mask & (1u << k)) continue;
        p->amap[n] = (uint8_t)k;
        p->apos[k] = (uint8_t)n;
        if (k < ECHO_NENTRY) ne++;
        n++;
    }
    p->nactive = n;
    p->nactive_entry = ne;
    p->drop_mask = drop_mask;
    for (int k = 0; k < ECHO_NMODELS; k++) {
        if (p->apos[k] == 0xFF) { p->bs.p12[k] = 2048; p->bs.st[k] = 0; }
    }
}

static void etable_resize(EchoEntryTable *t, int bits);

#if ECHO_REC2
#define ECHO_REC_SLOTS 32
#define ECHO_REC_LINE  256
typedef struct {
    uint64_t key;
    uint16_t len, nf;
    uint16_t fstart[32], flen[32];
    int8_t pdot[32];
    uint8_t line[ECHO_REC_LINE];
} EchoRecSlot;
#endif

int echo_predictor_set_profile(EchoPredictor *p, unsigned profile) {
    uint32_t mask;
    p->bin_mode = 0;
    p->nci_mode = 0;
    p->nci_sg = 0;
    p->rec_mode = 0;
    p->sparse_cap = 0;
    /* Long-range knobs: shipped constants unless the profile says
     * otherwise.  Both endpoints negotiate the profile before coding, so
     * the choice is deterministic without any wire field. */
    p->match_target_bits = ECHO_MATCH_BITS_BIG;
    p->match_gate = ECHO_MATCH_GATE;
    p->match_vmax = ECHO_MATCH_VMAX;
    p->hist_max = ECHO_HIST_MAX;
    switch (profile) {
    case ECHO_PROFILE_MAX:  mask = ECHO_DROP; break;
    case ECHO_PROFILE_LONG:
        mask = ECHO_DROP;
        p->match_target_bits = ECHO_LONG_MATCH_BITS;
        p->match_gate = ECHO_LONG_MATCH_GATE;
        p->match_vmax = ECHO_LONG_MATCH_VMAX;
        p->hist_max = ECHO_LONG_HIST_MAX;
        break;
    case ECHO_PROFILE_FAST: mask = ECHO_DROP | ECHO_DROP_FAST; break;
    case ECHO_PROFILE_LITE: mask = ECHO_DROP | ECHO_DROP_LITE; break;
    case ECHO_PROFILE_BIN:
        /* Binary/executable data: the full MAX model set (same fast-path
         * decode) with alignment-aware contexts in push_byte.  Dropping
         * the low-value models was measured slower: a non-ECHO_DROP mask
         * leaves the unrolled fast path and costs +7% instructions. */
        mask = ECHO_DROP;
        p->bin_mode = 1;
        /* The general run context hashes (byte, run length); 16 entries
         * would collapse.  Profiles are negotiated before coding starts,
         * so resizing here is deterministic on both endpoints. */
        etable_resize(&p->et[M_RUN], 10);
        break;
    case ECHO_PROFILE_FASTREC:
        mask = ECHO_DROP | ECHO_DROP_FAST;
        p->rec_mode = 1;
        p->sparse_cap = 8192;
        break;
#if ECHO_REC2
    case ECHO_PROFILE_FASTREC2:
        mask = ECHO_DROP | ECHO_DROP_FAST;
        p->rec_mode = 3;
        p->sparse_cap = 8192;
        if (!p->rec_cache) {
            p->rec_cache = calloc(ECHO_REC_SLOTS, sizeof(EchoRecSlot));
            if (!p->rec_cache) abort();
        }
        break;
#endif
    case ECHO_PROFILE_NCI:
    case ECHO_PROFILE_NCI_SG:
        /* Fixed-column record data (Silesia nci): MAX model set with the
         * column/record contexts of push_byte, the long-range match knobs
         * (cross-record repeats) and wider entry tables.  Opt-in only.
         * The size-gated variant leaves the entry-table scale to
         * echo_predictor_scale_tables: it runs at pos 0 on both encode and
         * decode and derives the scale from the declared original size. */
        mask = ECHO_DROP;
        p->nci_mode = 1;
        if (profile == ECHO_PROFILE_NCI_SG) p->nci_sg = 1;
        p->match_target_bits = ECHO_LONG_MATCH_BITS;
        p->match_gate = ECHO_LONG_MATCH_GATE;
        p->match_vmax = ECHO_LONG_MATCH_VMAX;
        p->hist_max = ECHO_LONG_HIST_MAX;
        if (p->pos == 0) {
            etable_resize(&p->et[M_POS4], 16);
            etable_resize(&p->et[M_SPARSE], 18);
            etable_resize(&p->et[M_WORD], 18);
            etable_resize(&p->et[M_RUN], 12);
            if (!p->nci_sg) {
                /* Same geometry the size-gated policy would give at
                 * ECHO_NCI_SCALE extra bits (the profile owns the memory). */
                for (int k = 0; k < ECHO_NENTRY; k++) {
                    if (k == M_RUN) continue;
                    int bits = entry_bits[k] + ECHO_NCI_SCALE;
                    if (bits > ECHO_SCALE_MAXBITS) bits = ECHO_SCALE_MAXBITS;
                    etable_resize(&p->et[k], bits);
                }
            }
        }
        break;
    default: return -1;
    }
    uint32_t old = p->drop_mask;
    echo_predictor_set_mask(p, mask);
    /* Tables of disabled models are never touched: release them while the
     * predictor is still fresh, and recreate any table a later profile
     * re-enables (fresh state == a fresh predictor, so output is
     * unchanged).  Mid-stream the tables hold live state: no-op. */
    if (p->pos == 0 && old != mask) {
        for (int k = 0; k < ECHO_NENTRY; k++) {
            EchoEntryTable *t = &p->et[k];
            if (mask & (1u << k)) {
                if (t->e && !t->cap) { tbl_free(t->e); t->e = NULL; }
                if (t->cap) etable_sparse_free(t);
            } else if (!t->e && !t->map) {
                etable_init(t, entry_bits[k]);
            }
        }
        for (int k = 0; k < ECHO_NFLAT; k++) {
            EchoFlatTable *t = &p->ft[k];
            if (mask & (1u << (ECHO_NENTRY + k))) {
                if (t->s) { tbl_free(t->s); t->s = NULL; }
            } else if (!t->s) {
                ftable_init(t, flat_bits[k]);
            }
        }
        p->sparse_any = 0;
        for (int j = 0; j < ECHO_NENTRY; j++) if (p->et[j].cap) { p->sparse_any = 1; break; }
    }
    return 0;
}

uint32_t echo_predictor_drop_mask(const EchoPredictor *p) { return p->drop_mask; }
uint64_t echo_predictor_digest(const EchoPredictor *p) { return p->stream_digest; }

/* Grow one dense entry table to `bits` entries.  Sparse maps (small inputs)
 * and uninitialised tables are left alone: scaling only applies before the
 * first byte, when tables are dense calloc'd arrays. */
static void etable_resize(EchoEntryTable *t, int bits) {
    if (t->cap || !t->e) return;
    if ((int)t->bits >= bits) return;
    tbl_free(t->e);
    etable_init(t, bits);
}

/* Size-gated NCI entry-table scale: extra bits by declared original size.
 * Below the shipped scaling gate the trial keeps a small geometry (+1 bit
 * is +0.098% on the 19-file core survey at 35 MB peak instead of 102 MB on
 * a 400 KB file); at and above it the full ECHO_NCI_SCALE reproduces the
 * `nci` profile exactly, so large record streams keep its ratio. */
static int nci_sg_extra(size_t inlen) {
    return inlen >= (size_t)ECHO_SCALE_MIN ? ECHO_NCI_SCALE : 1;
}

void echo_predictor_scale_tables(EchoPredictor *p, size_t inlen) {
    if (p->pos != 0) return;   /* tables are frozen once coding starts */
    int extra, extra_hi;
    if (p->nci_sg) {
        extra = extra_hi = nci_sg_extra(inlen);
    } else {
        if (inlen < (size_t)ECHO_SCALE_MIN) return;   /* small: untouched */
        extra = ECHO_SCALE_EXTRA;
        extra_hi = ECHO_SCALE_EXTRA_HI;
#if ECHO_SCALE_MIN2 > 0
        if (inlen >= (size_t)ECHO_SCALE_MIN2) extra = ECHO_SCALE_EXTRA2;
#endif
    }
    for (int k = 0; k < ECHO_NENTRY; k++) {
        if (k == M_RUN) continue;
        int base = entry_bits[k];
        int add = (base < ECHO_HIBITS) ? extra_hi : extra;
        if (add <= 0) continue;
        int bits = base + add;
        if (bits > ECHO_SCALE_MAXBITS) bits = ECHO_SCALE_MAXBITS;
        if (bits > base) etable_resize(&p->et[k], bits);
    }
}


static void rec_state_reset(EchoPredictor *p) {
    p->rec_field = 0; p->rec_fpos = 0; p->rec_cur_len = 0;
    p->rec_prev_len = 0;
    p->rec_nf = 0; p->rec_pnf = 0;
    memset(p->rec_cur, 0, sizeof(p->rec_cur));
    memset(p->rec_prev, 0, sizeof(p->rec_prev));
    memset(p->rec_fstart, 0, sizeof(p->rec_fstart));
    memset(p->rec_flen, 0, sizeof(p->rec_flen));
    memset(p->rec_pfstart, 0, sizeof(p->rec_pfstart));
    memset(p->rec_pflen, 0, sizeof(p->rec_pflen));
#if ECHO_REC2
    p->x_hit = 0; p->x_slot = 0; p->x_fpos = 0;
    p->x_prev_hit = 0; p->x_orig_len = 0; p->x_nf = 0; p->x_key = 0;
    p->x_pline = NULL; p->x_plen = 0; p->x_keybase = 0; p->x_flat = 0;
    memset(p->x_orig, 0, sizeof(p->x_orig));
    memset(p->x_fstart, 0, sizeof(p->x_fstart));
    memset(p->x_flen, 0, sizeof(p->x_flen));
    if (p->rec_cache) memset(p->rec_cache, 0, sizeof(EchoRecSlot) * ECHO_REC_SLOTS);
#endif
}

#if ECHO_REC2
/* fastrec2 (profile 56) residual transform: an involution on each byte of
 * a field whose same-key previous line has a digit at the same position.
 * Digits map to residual bytes 0x80..0x89 and residual-range bytes map to
 * digits; all other bytes are fixed, so the map is a bijection on all 256
 * bytes and the stream length is unchanged.  The decoder applies the same
 * map to recover the original byte. */
static const uint8_t xform_mod10[20] = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9
};
static const uint8_t xform_special[256] = {
    ['\n'] = 1, [','] = 2, ['='] = 2
};

static inline __attribute__((always_inline)) uint8_t xform_map(const EchoPredictor *p, uint8_t x) {
    if (p->x_pline && p->x_fpos < p->x_plen) {
        uint8_t pc = p->x_pline[p->x_fpos];
        if (pc >= '0' && pc <= '9') {
            uint32_t d = (uint32_t)(pc - '0');
            if (x >= 0x80 && x <= 0x89)
                return (uint8_t)('0' + xform_mod10[x - 0x80 + d]);
            if (x >= '0' && x <= '9')
                return (uint8_t)(0x80 + xform_mod10[x - '0' + 10 - d]);
        }
    }
    return x;
}

/* Precompute each field's numeric shape once per line (at '\n'): pdot is
 * -2 for fields 0/1 and non-numeric fields, -1 for all-digit fields, or
 * the '.' position.  The per-byte class path is then O(1). */
static void rec_slot_store(EchoRecSlot *sl, const EchoPredictor *p) {
    sl->key = p->x_key;
    sl->len = p->x_orig_len;
    sl->nf = p->x_nf;
    memcpy(sl->line, p->x_orig, p->x_orig_len);
    memcpy(sl->fstart, p->x_fstart, p->x_nf * sizeof(uint16_t));
    memcpy(sl->flen, p->x_flen, p->x_nf * sizeof(uint16_t));
    for (uint32_t f = 0; f < p->x_nf; f++) {
        if (f < 2) { sl->pdot[f] = -2; continue; }
        uint32_t fs = p->x_fstart[f], fl = p->x_flen[f];
        int pdot = -1, ok = 1;
        for (uint32_t i = 0; i < fl; i++) {
            uint8_t c = p->x_orig[fs + i];
            if (c == '.') {
                if (pdot >= 0) { ok = 0; break; }
                pdot = (int)i;
            } else if ((uint8_t)(c - '0') > 9) { ok = 0; break; }
        }
        sl->pdot[f] = (int8_t)(ok ? pdot : -2);
    }
}

static inline __attribute__((always_inline)) void xform_commit(EchoPredictor *p, uint8_t orig) {
    uint8_t sp = xform_special[orig];
    if (__builtin_expect(sp, 0)) {
        if (sp == 1) {
            if (p->x_nf < 32) {
                p->x_flen[p->x_nf] = (uint16_t)(p->x_orig_len - p->x_fstart[p->x_nf]);
                p->x_nf++;
            }
            if (p->x_key && p->rec_cache) {
                EchoRecSlot *c = (EchoRecSlot *)p->rec_cache;
                uint32_t s = (uint32_t)(p->x_key & (ECHO_REC_SLOTS - 1));
                uint32_t ins = s;
                for (int probe = 0; probe < 8; probe++) {
                    if (c[s].key == p->x_key || c[s].key == 0) { ins = s; break; }
                    s = (s + 1) & (ECHO_REC_SLOTS - 1);
                    ins = s;
                }
                rec_slot_store(&c[ins], p);
            }
            p->x_prev_hit = p->x_hit;
            p->x_orig_len = 0; p->x_nf = 0; p->x_hit = 0; p->x_fpos = 0; p->x_key = 0;
            p->x_fstart[0] = 0;
            p->x_pline = NULL; p->x_plen = 0;
            return;
        }
        if (p->x_nf < 32) {
            p->x_flen[p->x_nf] = (uint16_t)(p->x_orig_len - p->x_fstart[p->x_nf]);
            p->x_nf++;
        }
        p->x_orig[p->x_orig_len] = orig;
        if (p->x_orig_len < 255) p->x_orig_len++;
        if (p->x_nf < 32) p->x_fstart[p->x_nf] = p->x_orig_len;
        p->x_fpos = 0;
        if (p->x_nf == 2) {
            uint64_t k = 1469598103934665603ULL;
            for (int f = 0; f < 2; f++) {
                uint32_t l = p->x_flen[f];
                k = (k ^ l) * 1099511628211ULL;
                for (uint32_t i = 0; i < l; i++)
                    k = (k ^ p->x_orig[p->x_fstart[f] + i]) * 1099511628211ULL;
                k = (k ^ 0xFFu) * 1099511628211ULL;
            }
            p->x_key = k ? k : 1;
            p->x_hit = 0;
            if (p->rec_cache) {
                EchoRecSlot *c = (EchoRecSlot *)p->rec_cache;
                uint32_t s = (uint32_t)(p->x_key & (ECHO_REC_SLOTS - 1));
                for (int probe = 0; probe < 8; probe++) {
                    if (c[s].key == p->x_key) { p->x_hit = 1; p->x_slot = (uint8_t)s; break; }
                    if (c[s].key == 0) break;
                    s = (s + 1) & (ECHO_REC_SLOTS - 1);
                }
            }
        }
        if (p->x_hit && p->x_nf >= 2 && p->x_nf < 32) {
            const EchoRecSlot *sl = &((const EchoRecSlot *)p->rec_cache)[p->x_slot];
            uint32_t f = p->x_nf;
            if (f < sl->nf && sl->flen[f] &&
                (uint32_t)sl->fstart[f] + sl->flen[f] <= sl->len) {
                p->x_pline = sl->line + sl->fstart[f];
                p->x_plen = sl->flen[f];
            } else {
                p->x_pline = NULL; p->x_plen = 0;
            }
        } else {
            p->x_pline = NULL; p->x_plen = 0;
        }
        return;
    }
    p->x_orig[p->x_orig_len] = orig;
    if (p->x_orig_len < 255) p->x_orig_len++;
    p->x_fpos++;
}

static inline __attribute__((always_inline)) uint8_t xform_dec(EchoPredictor *p, uint8_t tb) {
    uint8_t b = xform_map(p, tb);
    xform_commit(p, b);
    return b;
}

#endif

static void rec_push(EchoPredictor *p, uint8_t b) {
    if (b == '\n') {
        if (p->rec_nf < 32) {
            p->rec_fstart[p->rec_nf] = p->rec_cur_len;
            p->rec_flen[p->rec_nf] = 0;
            p->rec_nf++;
        }
        memcpy(p->rec_prev, p->rec_cur, sizeof(p->rec_prev));
        memcpy(p->rec_pfstart, p->rec_fstart, sizeof(p->rec_pfstart));
        memcpy(p->rec_pflen, p->rec_flen, sizeof(p->rec_pflen));
        p->rec_pnf = p->rec_nf;
        p->rec_prev_len = p->rec_cur_len;
        p->rec_field = 0; p->rec_fpos = 0; p->rec_cur_len = 0; p->rec_nf = 0;
        memset(p->rec_cur, 0, sizeof(p->rec_cur));
    } else if (b == ',' || b == '=') {
        if (p->rec_nf < 32) {
            p->rec_fstart[p->rec_nf] = p->rec_cur_len;
            p->rec_flen[p->rec_nf] = p->rec_fpos;
            p->rec_nf++;
        }
        p->rec_field++;
        p->rec_fpos = 0;
        if (p->rec_cur_len < 255) p->rec_cur[p->rec_cur_len++] = b;
    } else {
        if (p->rec_cur_len < 255) p->rec_cur[p->rec_cur_len++] = b;
        p->rec_fpos++;
    }
}

void echo_predictor_init(EchoPredictor *p) {
    echo_init_tables();
    for (int k = 0; k < ECHO_NENTRY; k++)
        etable_init(&p->et[k], entry_bits[k]);
    for (int k = 0; k < ECHO_NFLAT; k++)
        ftable_init(&p->ft[k], flat_bits[k]);
#if ECHO_FLATFAST && !ECHO_SMALL_FLAT
    /* Injective keys (see predict): pre-initialise so predict can use
     * idx==key directly without the chk reset check. */
    for (int m = 0; m < ECHO_NFLAT; m++) {
        size_t sz = (size_t)1 << flat_bits[m];
        for (size_t i = 0; i < sz; i++) {
            p->ft[m].s[i].t = ECHO_P_INIT;
            p->ft[m].s[i].chk = (uint32_t)i | 1u;
        }
    }
#endif
    /* Start the mixer at a strengthened equal-weight average of the model
     * predictions instead of a zero vector, which starts at p=0.5 (see the
     * SPEC cold-start entries): numerator 131072 (2x the plain average) in
     * both objects (the text object previously used 196608/3x), plus a
     * small positive bias weight (16384, an acc shift of +64).  The text
     * object also drops the POS4 model at compile time (ECHO_DROP=2048 in
     * the Makefile) and the max object drops O7|O8 (ECHO_DROP=96); `dm`
     * below ORs ECHO_DROP into the runtime mask so the loops const-fold
     * the skips and the NEON mixer path stays enabled.  (O7|O8 are
     * already inside ECHO_DROP_FAST/LITE, so those profiles are
     * unaffected.)  This cuts the cold-start cost on short inputs and,
     * for the reduced models, is ~7-12 % faster at equal-or-smaller
     * sizes (see SPEC). */
    for (int c = 0; c < ECHO_MIXCTX; c++) {
        for (int k = 0; k < ECHO_NMODELS; k++)
#if ECHO_MIXCTX == 512
            p->w[c][k] = ECHO_MIX_PRIOR / ECHO_NMODELS;
#else
            p->w[c][k] = ECHO_MIX_PRIOR / ECHO_NMODELS;
#endif
        p->w[c][ECHO_NMODELS] = ECHO_MIX_BIAS;
    }

    memset(p->prev, 0, sizeof(p->prev));
    p->pos = 0;
    p->hist8 = 0;
    memset(p->ctx_h, 0, sizeof(p->ctx_h));
    p->hist = NULL;
    p->hist_len = 0;
    p->hist_cap = 0;
    p->sparse_any = 0;
    for (int t = 0; t < 4; t++) { p->match_map[t] = NULL; p->match_cap[t] = 0; p->match_nused[t] = 0; }

    p->match_tab = tbl_alloc(ECHO_MATCH_SIZE, sizeof(uint32_t));
    p->match_tab2 = tbl_alloc(ECHO_MATCH_SIZE, sizeof(uint32_t));
    p->match_tab3 = tbl_alloc(ECHO_MATCH_SIZE, sizeof(uint32_t));
    p->match_tab_s = tbl_alloc(ECHO_MATCH_SIZE, sizeof(uint32_t));
    if (!p->match_tab || !p->match_tab2 || !p->match_tab3 ||        !p->match_tab_s) abort();
    p->match_mask = ECHO_MATCH_SIZE - 1;
    p->match_bits = ECHO_MATCH_BITS;
    p->match_target_bits = ECHO_MATCH_BITS_BIG;
    p->match_gate = ECHO_MATCH_GATE;
    p->match_vmax = ECHO_MATCH_VMAX;
    p->hist_max = ECHO_HIST_MAX;
    p->match_pos = 0; p->match_len = 0; p->match_valid = 0; p->match_agree = 0;
    p->match_pos_s = 0; p->match_len_s = 0; p->match_valid_s = 0;
    p->match_agree_s = 0;

    p->word_hash = 0;
    p->run_zero = 0;
    p->bin_mode = 0;
    p->nci_mode = 0;
    p->nci_sg = 0;
    p->nci_col = 0; p->nci_prev_len = 0; p->nci_prev2_len = 0;
    memset(p->nci_cur, 0, sizeof(p->nci_cur));
    memset(p->nci_prev, 0, sizeof(p->nci_prev));
    memset(p->nci_prev2, 0, sizeof(p->nci_prev2));
    p->ind_tab = tbl_alloc(65536, 1);
    if (!p->ind_tab) abort();
    p->ind_map = NULL; p->ind_cap = 0; p->ind_nused = 0;
    p->ind_pred = 0;

    /* APM1 context also carries the low bit of the absolute position. */
    apm_init(&p->apm1, ECHO_APM1_ROWS);
    apm_init(&p->apm2, ECHO_APM2_ROWS);
#if ECHO_APM3_BLEND > 0
    apm_init(&p->apm3, ECHO_APM3_ROWS);
#endif

    memset(&p->bs, 0, sizeof(p->bs));
    p->stream_digest = 0xcbf29ce484222325ULL;
    p->rec_mode = 0;
    p->sparse_cap = 0;
    p->rec_cache = NULL;
    rec_state_reset(p);
    echo_predictor_set_mask(p, ECHO_DROP);
}

void echo_predictor_init_hint(EchoPredictor *p, size_t hint) {
    if (hint > (size_t)ECHO_SPARSE_MAX) {
        echo_predictor_init(p);
        return;
    }
    echo_init_tables();
    for (int k = 0; k < ECHO_NENTRY; k++) {
        size_t slots = (size_t)1 << entry_bits[k];
        if (slots <= 1024) {
            etable_init(&p->et[k], entry_bits[k]);
        } else {
            EchoEntryTable *t = &p->et[k];
            t->mask = (uint32_t)(slots - 1);
            t->bits = (uint8_t)entry_bits[k];
            t->shift = (uint8_t)(64 - entry_bits[k]);
            t->shift2 = (uint8_t)(entry_bits[k] <= 32 ? 64 - 2 * entry_bits[k] : 0);
            t->e = NULL;
            etable_sparse_init(t, 256, 512);
        }
    }
    p->sparse_any = 0;
    for (int j = 0; j < ECHO_NENTRY; j++) if (p->et[j].cap) { p->sparse_any = 1; break; }
    for (int k = 0; k < ECHO_NFLAT; k++)
        ftable_init(&p->ft[k], flat_bits[k]);
#if ECHO_FLATFAST && !ECHO_SMALL_FLAT
    for (int m = 0; m < ECHO_NFLAT; m++) {
        size_t sz = (size_t)1 << flat_bits[m];
        for (size_t i = 0; i < sz; i++) {
            p->ft[m].s[i].t = ECHO_P_INIT;
            p->ft[m].s[i].chk = (uint32_t)i | 1u;
        }
    }
#endif
    for (int c = 0; c < ECHO_MIXCTX; c++) {
        for (int k = 0; k < ECHO_NMODELS; k++)
            p->w[c][k] = ECHO_MIX_PRIOR / ECHO_NMODELS;
        p->w[c][ECHO_NMODELS] = ECHO_MIX_BIAS;
    }
    memset(p->prev, 0, sizeof(p->prev));
    p->pos = 0;
    p->hist8 = 0;
    memset(p->ctx_h, 0, sizeof(p->ctx_h));
    p->hist = NULL;
    p->hist_len = 0;
    p->hist_cap = 0;
    p->match_tab = NULL;
    p->match_tab2 = NULL;
    p->match_tab3 = NULL;
    p->match_tab_s = NULL;
    for (int t = 0; t < 4; t++) {
        p->match_map[t] = calloc(1024, sizeof(uint32_t));
        if (!p->match_map[t]) abort();
        p->match_cap[t] = 1024;
        p->match_nused[t] = 0;
    }
    p->match_mask = ECHO_MATCH_SIZE - 1;
    p->match_bits = ECHO_MATCH_BITS;
    p->match_target_bits = ECHO_MATCH_BITS_BIG;
    p->match_gate = ECHO_MATCH_GATE;
    p->match_vmax = ECHO_MATCH_VMAX;
    p->hist_max = ECHO_HIST_MAX;
    p->match_pos = 0; p->match_len = 0; p->match_valid = 0; p->match_agree = 0;
    p->match_pos_s = 0; p->match_len_s = 0; p->match_valid_s = 0;
    p->match_agree_s = 0;
    p->word_hash = 0;
    p->run_zero = 0;
    p->bin_mode = 0;
    p->nci_mode = 0;
    p->nci_sg = 0;
    p->nci_col = 0; p->nci_prev_len = 0; p->nci_prev2_len = 0;
    memset(p->nci_cur, 0, sizeof(p->nci_cur));
    memset(p->nci_prev, 0, sizeof(p->nci_prev));
    memset(p->nci_prev2, 0, sizeof(p->nci_prev2));
    p->ind_tab = NULL;
    p->ind_map = calloc(1024, sizeof(uint32_t));
    if (!p->ind_map) abort();
    p->ind_cap = 1024; p->ind_nused = 0;
    p->ind_pred = 0;
    apm_init(&p->apm1, ECHO_APM1_ROWS);
    apm_init(&p->apm2, ECHO_APM2_ROWS);
#if ECHO_APM3_BLEND > 0
    apm_init(&p->apm3, ECHO_APM3_ROWS);
#endif
    memset(&p->bs, 0, sizeof(p->bs));
    p->stream_digest = 0xcbf29ce484222325ULL;
    p->rec_mode = 0;
    p->sparse_cap = 0;
    p->rec_cache = NULL;
    rec_state_reset(p);
    echo_predictor_set_mask(p, ECHO_DROP);
}

#if !defined(TXT_BUILD) && !defined(SMALL_BUILD)
void echo_predictor_reset(EchoPredictor *p) {
    for (int k = 0; k < ECHO_NENTRY; k++) {
        EchoEntryTable *t = &p->et[k];
        /* Disabled models' tables may have been released at profile
         * negotiation; they are recreated when re-enabled. */
        if (p->drop_mask & (1u << k)) continue;
        /* Restore the fresh-init geometry: a grown table shrinks back and a
         * sparse map densifies, so the reset predictor matches a fresh one
         * (the documented contract) no matter what the previous stream did. */
        if (t->cap || t->bits != entry_bits[k] || !t->e) {
            tbl_free(t->e);
            t->e = NULL;
            etable_sparse_free(t);
            etable_init(t, entry_bits[k]);
        } else {
            uint32_t slots = t->mask + 1;
            tbl_free(t->e);
            t->e = tbl_alloc(slots, sizeof(EchoEntry));
            if (!t->e) abort();
            t->map = NULL;
        }
        t->nused = 0;
    }
    p->sparse_any = 0;
    for (int j = 0; j < ECHO_NENTRY; j++) if (p->et[j].cap) { p->sparse_any = 1; break; }
    for (int m = 0; m < ECHO_NFLAT; m++) {
        /* Disabled models' tables may have been released at profile
         * negotiation; they are recreated when re-enabled. */
        if (p->drop_mask & (1u << (ECHO_NENTRY + m))) continue;
#if ECHO_FLATFAST && !ECHO_SMALL_FLAT
        size_t sz = (size_t)1 << flat_bits[m];
        for (size_t i = 0; i < sz; i++) {
            p->ft[m].s[i].t = ECHO_P_INIT;
            p->ft[m].s[i].chk = (uint32_t)i | 1u;
        }
#else
        memset(p->ft[m].s, 0, ((size_t)1 << flat_bits[m]) * sizeof(EchoSlot));
#endif
    }
    for (int c = 0; c < ECHO_MIXCTX; c++) {
        for (int k = 0; k < ECHO_NMODELS; k++)
            p->w[c][k] = ECHO_MIX_PRIOR / ECHO_NMODELS;
        p->w[c][ECHO_NMODELS] = ECHO_MIX_BIAS;
    }
    memset(p->prev, 0, sizeof(p->prev));
    p->pos = 0;
    p->hist8 = 0;
    memset(p->ctx_h, 0, sizeof(p->ctx_h));
    p->hist_len = 0;
    if (p->match_bits > ECHO_MATCH_BITS) {
        /* Drop grown tables so the reset predictor is byte-identical to a
         * fresh one (and small inputs keep the shipped RSS). */
        for (int t = 0; t < 4; t++) {
            tbl_free(match_dense_ptr(p, t));
            uint32_t *nt = tbl_alloc(ECHO_MATCH_SIZE, sizeof(uint32_t));
            if (!nt) abort();
            switch (t) {
                case 0: p->match_tab = nt; break;
                case 1: p->match_tab2 = nt; break;
                case 2: p->match_tab3 = nt; break;
                default: p->match_tab_s = nt; break;
            }
        }
        p->match_mask = ECHO_MATCH_SIZE - 1;
        p->match_bits = ECHO_MATCH_BITS;
    } else
    for (int t = 0; t < 4; t++) {
        if (p->match_map[t]) {
            memset(p->match_map[t], 0, p->match_cap[t] * sizeof(uint32_t));
            p->match_nused[t] = 0;
        } else {
            memset(match_dense_ptr(p, t), 0, ((size_t)p->match_mask + 1) * sizeof(uint32_t));
        }
    }
    p->match_pos = 0; p->match_len = 0; p->match_valid = 0; p->match_agree = 0;
    p->match_pos_s = 0; p->match_len_s = 0; p->match_valid_s = 0;
    p->match_agree_s = 0;
    p->word_hash = 0;
    p->run_zero = 0;
    p->bin_mode = 0;
    p->nci_mode = 0;
    p->nci_sg = 0;
    p->rec_mode = 0;
    p->sparse_cap = 0;
#if ECHO_REC2
    if (p->rec_cache) { free(p->rec_cache); p->rec_cache = NULL; }
#endif
    p->nci_col = 0; p->nci_prev_len = 0; p->nci_prev2_len = 0;
    memset(p->nci_cur, 0, sizeof(p->nci_cur));
    memset(p->nci_prev, 0, sizeof(p->nci_prev));
    memset(p->nci_prev2, 0, sizeof(p->nci_prev2));
    rec_state_reset(p);
    if (p->ind_map) {
        free(p->ind_map); p->ind_map = NULL; p->ind_cap = 0; p->ind_nused = 0;
        p->ind_tab = tbl_alloc(65536, 1);
        if (!p->ind_tab) abort();
    }
    memset(p->ind_tab, 0, 65536);
    p->ind_pred = 0;
    apm_fill(&p->apm1);
    apm_fill(&p->apm2);
#if ECHO_APM3_BLEND > 0
    apm_fill(&p->apm3);
#endif
    memset(&p->bs, 0, sizeof(p->bs));
    p->stream_digest = 0xcbf29ce484222325ULL;
    /* Re-enable exactly the models whose tables are live: a released table
     * must stay marked dropped so begin_byte never dereferences NULL, and a
     * later set_profile() re-creates it when the mask changes. */
    uint32_t dm = ECHO_DROP;
    for (int k = 0; k < ECHO_NENTRY; k++)
        if (!p->et[k].e && !p->et[k].cap) dm |= 1u << k;
    for (int m = 0; m < ECHO_NFLAT; m++)
        if (!p->ft[m].s) dm |= 1u << (ECHO_NENTRY + m);
    echo_predictor_set_mask(p, dm);
}

#endif

void echo_predictor_free(EchoPredictor *p) {
    for (int k = 0; k < ECHO_NENTRY; k++) { tbl_free(p->et[k].e); p->et[k].e = NULL; etable_sparse_free(&p->et[k]); }
    for (int k = 0; k < ECHO_NFLAT; k++) { tbl_free(p->ft[k].s); p->ft[k].s = NULL; }
    free(p->hist);          p->hist = NULL;
    tbl_free(p->match_tab);     p->match_tab = NULL;
    tbl_free(p->match_tab2);    p->match_tab2 = NULL;
    tbl_free(p->match_tab3);    p->match_tab3 = NULL;
    tbl_free(p->match_tab_s);   p->match_tab_s = NULL;
    for (int t = 0; t < 4; t++) { free(p->match_map[t]); p->match_map[t] = NULL; p->match_cap[t] = 0; p->match_nused[t] = 0; }
    tbl_free(p->ind_tab);   p->ind_tab = NULL;
    free(p->ind_map);       p->ind_map = NULL;
#if ECHO_REC2
    free(p->rec_cache);     p->rec_cache = NULL;
#endif
    apm_free(&p->apm1);     p->apm1.t = NULL;
    apm_free(&p->apm2);     p->apm2.t = NULL;
#if ECHO_APM3_BLEND > 0
    apm_free(&p->apm3);     p->apm3.t = NULL;
#endif
}

__attribute__((always_inline)) void echo_predictor_begin_byte(EchoPredictor *p) {
    EchoBitState *bs = &p->bs;
    bs->pos3 = p->pos & 3;
    if (p->pos == 0) {
        /* First byte (fresh or reset predictor): push_byte has not run
         * yet, so seed the indices begin_byte reuses afterwards. */
        for (int k = 0; k < ECHO_NENTRY; k++)
            p->next_idx[k] = etable_index(&p->et[k], p->ctx_h[k]);
    }
    uint32_t dm = p->drop_mask | ECHO_DROP;
    if (dm == ECHO_DROP) {
        /* Fast path (MAX profile): only compile-time drops are inactive,
         * so the per-model drop test const-folds.  Same as predict/update. */
        if (__builtin_expect(p->sparse_any, 0)) {
            for (int k = 0; k < ECHO_NENTRY; k++) {
                if (ECHO_DROP & (1u << k)) { bs->eptr[k] = NULL; continue; }
                uint64_t h = p->ctx_h[k];
                size_t idx = p->next_idx[k];
                uint32_t fp = (uint32_t)(h >> 32) | 1u;
                EchoEntry *e;
                if (p->et[k].cap) {
                    e = etable_sparse_ensure(p, k, (uint32_t)idx, fp);
                } else {
                    e = &p->et[k].e[idx];
                    if (e->chk != fp) entry_reset(e, fp);
                }
                bs->eptr[k] = e;
            }
        } else {
            for (int k = 0; k < ECHO_NENTRY; k++) {
                if (ECHO_DROP & (1u << k)) { bs->eptr[k] = NULL; continue; }
                uint64_t h = p->ctx_h[k];
                size_t idx = p->next_idx[k];
                EchoEntry *e = &p->et[k].e[idx];
                uint32_t fp = (uint32_t)(h >> 32) | 1u;
                if (e->chk != fp) entry_reset(e, fp);
                bs->eptr[k] = e;
            }
        }
    } else if (__builtin_expect(p->sparse_any, 0)) {
        for (int k = 0; k < ECHO_NENTRY; k++) {
            if (dm & (1u << k)) { bs->eptr[k] = NULL; continue; }
            uint64_t h = p->ctx_h[k];
            size_t idx = p->next_idx[k];
            uint32_t fp = (uint32_t)(h >> 32) | 1u;
            EchoEntry *e;
            if (p->et[k].cap) {
                e = etable_sparse_ensure(p, k, (uint32_t)idx, fp);
            } else {
                e = &p->et[k].e[idx];
                if (e->chk != fp) entry_reset(e, fp);
            }
            bs->eptr[k] = e;
        }
    } else {
        for (int k = 0; k < ECHO_NENTRY; k++) {
            if (dm & (1u << k)) { bs->eptr[k] = NULL; continue; }
            uint64_t h = p->ctx_h[k];
            size_t idx = p->next_idx[k];
            EchoEntry *e = &p->et[k].e[idx];
            uint32_t fp = (uint32_t)(h >> 32) | 1u;
            if (e->chk != fp) entry_reset(e, fp);
            bs->eptr[k] = e;
        }
    }
    /* Cache this byte's match state: match byte, length bucket and
     * validity are constant across the 8 bit positions. */
    bs->mbA = 0; bs->lbA = 0; bs->mvA = 0;
    if (p->match_valid && p->match_pos < p->hist_len) {
        bs->mbA = p->hist[p->match_pos];
        bs->lbA = len_bucket(p->match_len);
        bs->mvA = 1;
    }
    bs->mbB = 0; bs->lbB = 0; bs->mvB = 0;
    if (p->match_valid_s && p->match_pos_s < p->hist_len) {
        bs->mbB = p->hist[p->match_pos_s];
        bs->lbB = len_bucket(p->match_len_s);
        bs->mvB = 1;
    }
    /* Mixer/APM context inputs that are constant for the whole byte:
     * match length state, match length and previous-byte class. */
    uint32_t ml0 = p->match_valid ? p->match_len : 0;
    bs->ml = ml0;
    bs->mstate = ml0 >= 16 ? 3 : (ml0 >= 8 ? 2 : (ml0 > 0 ? 1 : 0));
    bs->cls = p->prev[0] == 0 ? 0 : 1;
    /* j-independent parts of the mixer/APM context indices (all shipped
     * layouts end their index with | j, so base | rest == the original). */
#if ECHO_MIXCTX == 256 && ECHO_MIX_LAYOUT == 58
    if (__builtin_expect(p->nci_mode || p->rec_mode, 0)) {
        /* Column class: coordinate fields (0-9/10-19/20-29) vs the
         * atom/bond token fields.  For 21-byte bond lines this separates
         * atom1/atom2/type too. */
        uint32_t c = p->nci_mode ? p->nci_col : p->rec_cur_len;
        uint32_t cc = c < 10 ? 0 : c < 20 ? 1 : c < 30 ? 2 : 3;
        bs->mctx_b = (int)((bs->cls << 7) | (cc << 3));
    } else
    bs->mctx_b = (int)((bs->cls << 7) | (bs->pos3 << 3));
#elif ECHO_MIXCTX == 512 && ECHO_MIX_LAYOUT == 9
    bs->mctx_b = (int)(bs->mstate << 7);
#else
    bs->mctx_b = 0;
#endif
#if ECHO_APM1_CTX == 2
    if (__builtin_expect(p->nci_mode || p->rec_mode, 0)) {
        uint32_t c = p->nci_mode ? p->nci_col : p->rec_cur_len;
        uint32_t cc = c < 10 ? 0 : c < 20 ? 1 : c < 30 ? 2 : 3;
        bs->c1_b = (int)(((p->prev[0] >> 2) << 5) | (cc << 3));
    } else
    bs->c1_b = (int)(((p->prev[0] >> 2) << 5) | (bs->pos3 << 3));
#elif ECHO_APM1_CTX == 15
    bs->c1_b = (int)((p->prev[0] >> 1) << 5);
#else
    bs->c1_b = 0;
#endif
#if ECHO_APM2_CTX == 2
    bs->c2_b = (int)((bs->mstate << 4) | (((p->prev[0] >> 7) & 1) << 3));
#elif ECHO_APM2_CTX == 28
    bs->c2_b = (int)((bs->mstate << 8) | ((bs->ml < 31 ? bs->ml : 31) << 3));
#else
    bs->c2_b = 0;
#endif
#if ECHO_APM1_CTX == 2
    if (p->apm1.lazy) {
        apm_ensure_byte(&p->apm1, bs->c1_b);
#if ECHO_APM2_CTX == 2
        apm_ensure_byte(&p->apm2, bs->c2_b);
#endif
    }
    bs->a1_t = p->apm1.t + (size_t)bs->c1_b * ECHO_APM_KNOTS;
#endif
#if ECHO_APM2_CTX == 2
#if ECHO_APM1_CTX != 2
    if (p->apm2.lazy) apm_ensure_byte(&p->apm2, bs->c2_b);
#endif
    bs->a2_t = p->apm2.t + (size_t)bs->c2_b * ECHO_APM_KNOTS;
#elif ECHO_APM2_CTX == 28
    bs->a2_t = p->apm2.t + (size_t)bs->c2_b * ECHO_APM_KNOTS;
#endif
}

__attribute__((always_inline)) uint16_t echo_predictor_predict(EchoPredictor *p, int j, uint8_t byte_so_far, int32_t *pmix_out, uint32_t dm) {
    EchoBitState *bs = &p->bs;

    /* ---- Byte-context models: one cache line holds all 8 bit positions. */
    if (dm == ECHO_DROP) {
        /* Fast path (MAX profile): only compile-time drops are inactive;
         * their st[] entries stay 0 from set_mask. */
        for (int k = 0; k < ECHO_NENTRY; k++) {
            if (ECHO_DROP & (1u << k)) continue;
            EchoEntry *e = bs->eptr[k];
            uint32_t v = e->p[j];
            /* p is invariant in [0,4095] (fresh 2048; each update moves
             * toward 0 or 4095), so the old &4095 mask was a no-op. */
            bs->st[k] = echo_stretch_clut[v];
        }
    } else
    for (int k = 0; k < ECHO_NENTRY; k++) {
        if (dm & (1u << k)) { bs->p12[k] = 2048; bs->st[k] = 0; continue; }
        EchoEntry *e = bs->eptr[k];
        uint32_t v = e->p[j];
        /* bs->p12[k] intentionally not stored: nothing reads the entry
         * models' p12 (only st[] feeds the mixer).  The clamp-folded
         * LUT applies the [ECHO_PROB_MIN, ECHO_PROB_MAX] clamp. */
        bs->st[k] = echo_stretch_clut[v & 4095u];
    }

    /* ---- Per-bit models. */
    uint8_t prefix = byte_so_far;
    uint32_t key[ECHO_NFLAT] = {0};
    key[0] = (uint32_t)j;                                   /* order 0 */
    key[1] = ((uint32_t)j << 8) | p->prev[0];               /* order 1 */
    key[2] = ((uint32_t)j << 8) | prefix;                   /* prefix  */

    int pbA = (bs->mbA >> (7 - j)) & 1;
    uint32_t lbA = bs->lbA, agA = 0;
#if ECHO_AGCALC
    if (bs->mvA) {
        uint32_t diff = (uint32_t)((bs->mbA >> (8 - j)) ^ byte_so_far);
        agA = diff ? (uint32_t)(__builtin_clz(diff) - (32 - j)) : (uint32_t)j;
    }
#else
    if (bs->mvA) {
        agA = (uint32_t)p->match_agree;
        if (agA > 7) agA = 7;
    }
#endif
    key[3] = ((uint32_t)j << 9) | (agA << 6) | (lbA << 1) | (uint32_t)pbA;
#if ECHO_REC2
    if (__builtin_expect(p->x_flat, 0)) {
        if (p->x_flat == 1) {
            uint32_t off;
            if (j <= 4) off = (uint32_t)j;
            else if (j == 5) off = 5u + (prefix & 1u);
            else if (j == 6) off = 7u + (prefix & 3u);
            else off = 11u + (prefix & 7u);
            key[3] = p->x_keybase + off;
        } else {
            uint32_t k3 = key[3];
            key[3] = 2337u + (((k3 >> 2) & 0x3F0u) | (k3 & 0xFu));
        }
    }
#endif

    int pbB = (bs->mbB >> (7 - j)) & 1;
    uint32_t lbB = bs->lbB, agB = 0;
#if ECHO_AGCALC
    if (bs->mvB) {
        uint32_t diff = (uint32_t)((bs->mbB >> (8 - j)) ^ byte_so_far);
        agB = diff ? (uint32_t)(__builtin_clz(diff) - (32 - j)) : (uint32_t)j;
    }
#else
    if (bs->mvB) {
        agB = (uint32_t)p->match_agree_s;
        if (agB > 7) agB = 7;
    }
#endif
    key[4] = ((uint32_t)j << 9) | (agB << 6) | (lbB << 1) | (uint32_t)pbB;

    if (dm == ECHO_DROP) {
        for (int m = 0; m < ECHO_NFLAT; m++) {
            int k = ECHO_NENTRY + m;
            if (ECHO_DROP & (1u << k)) continue;
#if ECHO_FLATFAST && !ECHO_SMALL_FLAT
            EchoSlot *sl = &p->ft[m].s[(size_t)key[m]];
            bs->fsl[m] = sl;
            bs->st[k] = echo_stretch_clut[sl->t >> 20];
#else
            size_t idx = ftable_slot(&p->ft[m], key[m]);
            bs->fidx[m] = idx;
            bs->st[k] = echo_stretch_clut[p->ft[m].s[idx].t >> 20];
#endif
        }
    } else
    for (int m = 0; m < ECHO_NFLAT; m++) {
        int k = ECHO_NENTRY + m;
        if (dm & (1u << k)) { bs->p12[k] = 2048; bs->st[k] = 0; continue; }
#if ECHO_FLATFAST && !ECHO_SMALL_FLAT
        EchoSlot *sl = &p->ft[m].s[(size_t)key[m]];
        bs->fsl[m] = sl;
        /* Flat p12 store dropped (unread, like the entry path); the
         * clamp-folded LUT indexes the raw probability. */
        bs->st[k] = echo_stretch_clut[sl->t >> 20];
#else
        size_t idx = ftable_slot(&p->ft[m], key[m]);
        bs->fidx[m] = idx;
        /* Flat p12 store dropped (unread, like the entry path); the
         * clamp-folded LUT indexes the raw probability. */
        bs->st[k] = echo_stretch_clut[p->ft[m].s[idx].t >> 20];
#endif
    }

    /* ---- Context-dependent logistic mixing. */
    uint32_t ml = bs->ml;
    int mstate = bs->mstate;
    uint8_t pv = p->prev[0];
    int cls = bs->cls;
    (void)ml; (void)pv;   /* read only by some APM/mixer context configs */
#if ECHO_MIXCTX <= 32
    int mctx = (j << 2) | mstate;
    (void)cls;
#elif ECHO_MIXCTX == 64
#if ECHO_MIX_LAYOUT == 1
    int mctx = (mstate << 4) | (cls << 3) | j;
#elif ECHO_MIX_LAYOUT == 2
    int mctx = (mstate << 4) | ((agA & 1) << 3) | j;
#else
    int mctx = (mstate << 4) | ((p->pos & 1) << 3) | j;
#endif
#elif ECHO_MIXCTX == 128
#if ECHO_MIX_LAYOUT == 1
    int mctx = (mstate << 5) | (cls << 4) | ((p->pos & 1) << 3) | j;
#elif ECHO_MIX_LAYOUT == 2
    int mctx = (mstate << 5) | ((agA & 3) << 3) | j;
#elif ECHO_MIX_LAYOUT == 3
    int mctx = ((bs->pos3) << 5) | ((agA & 3) << 3) | j;
#else
    int mctx = (mstate << 5) | ((bs->pos3) << 3) | j;
#endif
#elif ECHO_MIXCTX == 256
#if ECHO_MIX_LAYOUT == 4
    int mctx = ((bs->pos3) << 6) | ((agA & 7) << 3) | j;
#elif ECHO_MIX_LAYOUT == 5
    int mctx = (mstate << 6) | ((agA & 7) << 3) | j;
#elif ECHO_MIX_LAYOUT == 13
    int mctx = ((agA & 7) << 5) | ((agB & 3) << 3) | j;
#elif ECHO_MIX_LAYOUT == 58
    int mctx = bs->mctx_b | ((agA >= 4 ? 1 : 0) << 6) |
               (((agB >> 1) & 1) << 5) | j;
#else
    int mctx = ((cls << 2) | (bs->pos3)) << 5 | (j << 2) | mstate;
#endif
#elif ECHO_MIXCTX == 512
#if ECHO_MIX_LAYOUT == 12
    int mctx = ((agA & 7) << 6) | ((agB & 7) << 3) | j;
#elif ECHO_MIX_LAYOUT == 6
    int mctx = (mstate << 7) | ((agA & 7) << 4) | ((p->pos & 1) << 3) | j;
#elif ECHO_MIX_LAYOUT == 7
    int mctx = (mstate << 7) | ((agA & 7) << 4) | (cls << 3) | j;
#elif ECHO_MIX_LAYOUT == 8
    int mctx = (mstate << 7) | ((agA & 7) << 4) | ((p->match_valid_s ? 1 : 0) << 3) | j;
#elif ECHO_MIX_LAYOUT == 9
    int mctx = bs->mctx_b | ((agA & 7) << 4) | ((agB & 1) << 3) | j;
#elif ECHO_MIX_LAYOUT == 16
    int mctx = (mstate << 7) | ((agA & 7) << 4) | (((agB >> 1) & 1) << 3) | j;
#elif ECHO_MIX_LAYOUT == 17
    int mctx = (mstate << 7) | ((agA & 7) << 4) | (((agB >> 2) & 1) << 3) | j;
#elif ECHO_MIX_LAYOUT == 18
    int mctx = (mstate << 7) | ((agA & 7) << 4) | ((agB >= 4 ? 1 : 0) << 3) | j;
#elif ECHO_MIX_LAYOUT == 19
    int mctx = (mstate << 7) | ((agA & 7) << 4) | ((agB >= 1 ? 1 : 0) << 3) | j;
#elif ECHO_MIX_LAYOUT == 20
    int mctx = (mstate << 7) | ((agA & 7) << 4) | ((p->match_len >= 32 ? 1 : 0) << 3) | j;
#elif ECHO_MIX_LAYOUT == 21
    int mctx = (mstate << 7) | ((agA & 7) << 4) | ((p->match_len_s >= 8 ? 1 : 0) << 3) | j;
#elif ECHO_MIX_LAYOUT == 22
    int mctx = (mstate << 7) | ((agA & 7) << 4) | (((p->match_len_s >= 16 ? 3 : (p->match_len_s > 0 ? 1 : 0))) << 3) | j;
#else
    int mctx = (mstate << 7) | ((agA & 7) << 4) | ((p->pos & 1) << 3) | j;
#endif
#elif ECHO_MIXCTX == 1024
#if ECHO_MIX_LAYOUT == 10
    int mctx = (mstate << 8) | ((agA & 7) << 5) | ((agB & 3) << 3) | j;
#else
    int mctx = (mstate << 8) | ((agA & 7) << 5) | ((bs->pos3) << 3) | j;
#endif
#elif ECHO_MIXCTX == 2048
    int mctx = (mstate << 9) | ((agA & 7) << 6) | ((agB & 7) << 3) | j;
#else
    int mctx = ((cls << 2) | (bs->pos3)) << 5 | (j << 2) | mstate;
#endif
    int32_t *wrow = p->w[mctx];
    bs->wrow = wrow;

    int64_t acc = (int64_t)wrow[ECHO_NMODELS] * 256;   /* bias */
#if ECHO_NEON
    if (ECHO_DROP || !dm) {  /* compile-time-dropped models have st==0 */
        /* int32 x int32 -> int64 lane-wise multiply-accumulate. Products fit
         * int32 (|w| <= 2^20, |st| <= 2047); the 64-bit lanes cannot overflow
         * with 18 terms. Results are bit-identical to the scalar loop. */
        int64x2_t vacc = vdupq_n_s64(0);
        for (int k = 0; k + 3 < ECHO_NMODELS; k += 4) {
#if ECHO_ST32
            int32x4_t sx = vld1q_s32(&bs->st[k]);
#else
            int32x4_t sx = vmovl_s16(vld1_s16(&bs->st[k]));
#endif
            vacc = vmlal_s32(vacc, vld1_s32(&wrow[k]), vget_low_s32(sx));
            vacc = vmlal_s32(vacc, vld1_s32(&wrow[k + 2]), vget_high_s32(sx));
        }
#if ECHO_NMODELS % 4 == 2
        {   /* last pair: fold into the same accumulator.  Integer adds are
             * associative and the int64 lanes cannot overflow, so this is
             * exactly the previous two-lane sum. */
            int k = ECHO_NMODELS - 2;
#if ECHO_ST32
            int32x4_t sx = vld1q_s32(&bs->st[k]);
#else
            int32x4_t sx = vmovl_s16(vld1_s16(&bs->st[k]));
#endif
            vacc = vmlal_s32(vacc, vld1_s32(&wrow[k]), vget_low_s32(sx));
        }
#else
        for (int k = ECHO_NMODELS & ~3; k < ECHO_NMODELS; k++)
            acc += (int64_t)p->w[mctx][k] * bs->st[k];
#endif
        acc += vaddvq_s64(vacc);
    } else
#endif
    for (int k = 0; k < ECHO_NMODELS; k++) {
        if (dm & (1u << k)) continue;
        acc += (int64_t)p->w[mctx][k] * bs->st[k];
    }
    acc >>= 16;
    if (acc > 2047) acc = 2047;
    if (acc < -2047) acc = -2047;
    int t = (int)acc;

    int pr = echo_squash_lut[t + ECHO_LUT_OFFSET];
    if (pr < 1) pr = 1;
    if (pr > 4094) pr = 4094;
    *pmix_out = pr;   /* mixer probability, consumed by update */

    /* ---- Two-stage APM chain. */
#if ECHO_APM1_CTX == 1
    int c1 = (p->prev[0] << 3) | j;
#elif ECHO_APM1_CTX == 2
    /* c1 is not needed: apm_pp_b uses the cached row base below. */
#elif ECHO_APM1_CTX == 3
    int c1 = (p->prev[0] << 4) | ((p->pos & 1) << 3) | j;
#elif ECHO_APM1_CTX == 4
    int c1 = (p->prev[0] << 5) | ((bs->pos3) << 3) | j;
#elif ECHO_APM1_CTX == 5
    int c1 = (p->prev[0] << 4) | (((p->prev[1] >> 7) & 1) << 3) | j;
#elif ECHO_APM1_CTX == 6
    int c1 = (p->prev[0] << 4) | ((agA & 1) << 3) | j;
#elif ECHO_APM1_CTX == 7
    int c1 = (p->prev[0] << 4) | (((agA >> 1) & 1) << 3) | j;
#elif ECHO_APM1_CTX == 8
    int c1 = (p->prev[0] << 4) | ((agA >= 4 ? 1 : 0) << 3) | j;
#elif ECHO_APM1_CTX == 9
    int c1 = (p->prev[0] << 4) | ((agA == 7 ? 1 : 0) << 3) | j;
#elif ECHO_APM1_CTX == 10
    int c1 = (p->prev[0] << 5) | ((agA & 3) << 3) | j;
#elif ECHO_APM1_CTX == 11
    int c1 = (p->prev[0] << 5) | ((agA & 1) << 4) | ((agB & 1) << 3) | j;
#elif ECHO_APM1_CTX == 12
    int c1 = (p->prev[0] << 6) | ((agA & 7) << 3) | j;
#elif ECHO_APM1_CTX == 13
    int c1 = ((p->prev[0] >> 1) << 6) | ((agA & 7) << 3) | j;
#elif ECHO_APM1_CTX == 14
    int c1 = ((p->prev[0] >> 2) << 7) | ((agA & 7) << 4) | ((agB & 1) << 3) | j;
#elif ECHO_APM1_CTX == 15
    int c1 = bs->c1_b | ((agA & 3) << 3) | j;
#elif ECHO_APM1_CTX == 16
    int c1 = ((p->prev[0] >> 2) << 6) | ((agA & 7) << 3) | j;
#elif ECHO_APM1_CTX == 17
    int c1 = ((p->prev[0] >> 3) << 7) | ((agA & 7) << 4) | ((agB & 1) << 3) | j;
#elif ECHO_APM1_CTX == 18
    int c1 = ((p->prev[0] >> 1) << 4) | ((agA & 1) << 3) | j;
#elif ECHO_APM1_CTX == 19
    int c1 = ((p->prev[0] >> 2) << 5) | ((agA & 3) << 3) | j;
#elif ECHO_APM1_CTX == 20
    int c1 = ((p->prev[0] >> 3) << 6) | ((agA & 7) << 3) | j;
#else
    int c1 = ((p->prev[0] >> ECHO_APM1_SHIFT) << 4) |
             ((p->pos & 1) << 3) | j;
#endif
#if ECHO_APM1_CTX == 2
    int q = apm_pp_b_eager(bs->a1_t, j, pr, &bs->a1_w, &bs->a1_row);
#else
    int q = apm_pp(&p->apm1, c1, pr, &bs->a1_w, &bs->a1_row);
#endif
    pr = (pr * (4 - ECHO_APM_BLEND1) + q * ECHO_APM_BLEND1) >> 2;
#if ECHO_APM_BLEND1 < 4
    /* pr,q <= 4094/4095: the blend is <= 4094, so the upper clamp below
     * can never fire for this stage; only the lower one is live. */
#endif

#if ECHO_APM2_CTX == 0
    int c2 = (mstate << 3) | j;
#elif ECHO_APM2_CTX == 1
    int c2 = (mstate << 4) | (cls << 3) | j;
#elif ECHO_APM2_CTX == 2
    int c2 = bs->c2_b | j;
#elif ECHO_APM2_CTX == 3
    int c2 = (mstate << 4) | ((pv < 32) << 3) | j;
#elif ECHO_APM2_CTX == 4
    int c2 = (mstate << 4) | ((p->pos & 1) << 3) | j;
#elif ECHO_APM2_CTX == 5
    int c2 = (mstate << 5) | (((pv >> 6) & 3) << 3) | j;
#elif ECHO_APM2_CTX == 6
    int c2 = (mstate << 5) | ((cls << 4) | (((pv >> 7) & 1) << 3)) | j;
#elif ECHO_APM2_CTX == 7
    int c2 = (mstate << 5) | (((pv >= 32) + (pv >= 128)) << 3) | j;
#elif ECHO_APM2_CTX == 8
    int c2 = (mstate << 6) | (cls << 5) | (((pv >> 6) & 3) << 3) | j;
#elif ECHO_APM2_CTX == 9
    int c2 = (mstate << 5) | ((bs->pos3) << 3) | j;
#elif ECHO_APM2_CTX == 10
    int c2 = (mstate << 6) | (((pv >> 5) & 7) << 3) | j;
#elif ECHO_APM2_CTX == 11
    int c2 = (mstate << 6) | ((((pv >> 6) & 3) << 1) | (p->pos & 1)) << 3 | j;
#elif ECHO_APM2_CTX == 12
    int c2 = (mstate << 5) | ((ml & 3) << 3) | j;
#elif ECHO_APM2_CTX == 13
    int c2 = (mstate << 6) | ((ml & 7) << 3) | j;
#elif ECHO_APM2_CTX == 14
    int c2 = (mstate << 6) | ((((ml & 3) << 1) | ((pv >> 7) & 1)) << 3) | j;
#elif ECHO_APM2_CTX == 15
    int c2 = (mstate << 5) | (((ml >> 3) & 3) << 3) | j;
#elif ECHO_APM2_CTX == 16
    int c2 = (mstate << 7) | ((ml & 15) << 3) | j;
#elif ECHO_APM2_CTX == 17
    int c2 = (mstate << 7) | ((((ml & 7) << 1) | ((pv >> 7) & 1)) << 3) | j;
#elif ECHO_APM2_CTX == 18
    int c2 = (mstate << 8) | ((ml & 15) << 4) | (((pv >> 7) & 1) << 3) | j;
#elif ECHO_APM2_CTX == 19
    int c2 = (mstate << 7) | ((ml & 7) << 4) | ((p->pos & 1) << 3) | j;
#elif ECHO_APM2_CTX == 20
    int c2 = (mstate << 6) | ((ml < 7 ? ml : 7) << 3) | j;
#elif ECHO_APM2_CTX == 21
    int c2 = (mstate << 8) | ((ml & 31) << 3) | j;
#elif ECHO_APM2_CTX == 22
    int c2 = (mstate << 9) | ((ml & 63) << 3) | j;
#elif ECHO_APM2_CTX == 23
    int c2 = (mstate << 8) | ((ml < 15 ? ml : 15) << 4) | (((pv >> 7) & 1) << 3) | j;
#elif ECHO_APM2_CTX == 24
    int c2 = (mstate << 7) | ((ml < 15 ? ml : 15) << 3) | j;
#elif ECHO_APM2_CTX == 25
    int c2 = (mstate << 8) | ((ml < 15 ? ml : 15) << 4) | j;
#elif ECHO_APM2_CTX == 26
    int c2 = (mstate << 4) | ((ml < 7 ? ml : 7) << 3) | j;
#elif ECHO_APM2_CTX == 27
    int c2 = (mstate << 10) | ((ml & 127) << 3) | j;
#elif ECHO_APM2_CTX == 28
    int c2 = bs->c2_b | j;
#elif ECHO_APM2_CTX == 29
    int c2 = (mstate << 9) | ((ml < 63 ? ml : 63) << 3) | j;
#elif ECHO_APM2_CTX == 30
    int c2 = (mstate << 9) | ((ml < 31 ? ml : 31) << 4) | (((pv >> 7) & 1) << 3) | j;
#elif ECHO_APM2_CTX == 31
    int c2 = (mstate << 9) | ((ml < 31 ? ml : 31) << 4) | (cls << 3) | j;
#elif ECHO_APM2_CTX == 32
    int c2 = (mstate << 9) | ((ml < 31 ? ml : 31) << 4) | ((p->pos & 1) << 3) | j;
#elif ECHO_APM2_CTX == 33
    int c2 = (mstate << 8) | ((agA & 7) << 5) | ((ml & 3) << 3) | j;
#elif ECHO_APM2_CTX == 34
    int c2 = (mstate << 9) | ((agA & 7) << 6) | ((ml & 7) << 3) | j;
#elif ECHO_APM2_CTX == 35
    int c2 = (mstate << 6) | ((agA & 7) << 3) | j;
#elif ECHO_APM2_CTX == 36
    int c2 = (mstate << 7) | ((agA & 7) << 4) | (((pv >> 7) & 1) << 3) | j;
#elif ECHO_APM2_CTX == 37
    int c2 = (mstate << 7) | ((agA & 7) << 4) | (cls << 3) | j;
#elif ECHO_APM2_CTX == 38
    int c2 = (mstate << 7) | ((agA & 7) << 4) | ((ml & 1) << 3) | j;
#elif ECHO_APM2_CTX == 64
    /* Partial-byte tree node x previous-byte high nibble: the classic
     * PAQ SSE context.  Used by the opt-in neural/nonlinear-SSE profile;
     * existing profiles keep their own APM2 context. */
    int c2 = (((1 << j) | byte_so_far) << 4) | (pv >> 4);
#else
    int c2 = (mstate << 4) | ((p->pos & 1) << 3) | j;
#endif
#if ECHO_APM2_CTX == 2
    q = apm_pp_b_eager(bs->a2_t, j, pr, &bs->a2_w, &bs->a2_row);
#elif ECHO_APM2_CTX == 28
    q = apm_pp_b_lazy(&p->apm2, bs->c2_b, j, pr, &bs->a2_w, &bs->a2_row);
#else
    q = apm_pp(&p->apm2, c2, pr, &bs->a2_w, &bs->a2_row);
#endif
    pr = (pr * (4 - ECHO_APM_BLEND2) + q * ECHO_APM_BLEND2) >> 2;
#if ECHO_APM_BLEND2 >= 4
    if (pr > 4094) pr = 4094;
#endif

#if ECHO_APM3_BLEND > 0
#if ECHO_APM3_CTX == 1
    int c3 = (mstate << 5) | ((agA & 3) << 3) | j;
#elif ECHO_APM3_CTX == 2
    int c3 = (mstate << 7) | ((agA & 7) << 4) | ((agB & 1) << 3) | j;
#elif ECHO_APM3_CTX == 3
    int c3 = (mstate << 6) | ((agA & 3) << 4) | ((agB & 1) << 3) | j;
#else
    int c3 = (mstate << 6) | ((agA & 7) << 3) | j;
#endif
    q = apm_pp(&p->apm3, c3, pr, &bs->a3_w, &bs->a3_row);
    pr = (pr * (4 - ECHO_APM3_BLEND) + q * ECHO_APM3_BLEND) >> 2;
#endif

    if (pr < 1) pr = 1;
#if ECHO_APM_BLEND2 >= 4 || ECHO_APM3_BLEND >= 4
    if (pr > 4094) pr = 4094;
#endif
    return (uint16_t)((pr << 4) | (pr >> 8));
}

/* One byte's worth of counter update for one entry model: load the 8
 * probabilities and 8 counts once, update all eight independent lanes in
 * registers, store once.  Lane j's arithmetic is exactly the per-bit
 * scalar form, and lanes never feed back into each other within a byte. */
#if ECHO_NEON && ECHO_ECOUNT_LIMIT <= 31
/* NEON form: the rate gather uses two byte-plane table lookups (counts
 * saturate at ECHO_ECOUNT_LIMIT <= 31), the probability step is exact
 * 32-bit arithmetic, and the saturating count increment is min(n+1, limit).
 *
 * Exactness of the multiply: rate < 65536 is unsigned, but vmull_s16 sees
 * it as signed.  For lanes with rate >= 32768 the signed product equals
 * delta*rate - delta*65536, so (product >> 16) + delta recovers the
 * unsigned result exactly; other lanes need no correction. */
static inline void entry_update_8(EchoEntry *e, uint16x8_t vt,
                                  uint8x16x2_t rlo, uint8x16x2_t rhi) {
    uint16x8_t vp = vld1q_u16(e->p);
    uint8x8_t vn = vld1_u8(e->n);
    uint16x8_t vr = vreinterpretq_u16_u8(
        vcombine_u8(vzip1_u8(vqtbl2_u8(rlo, vn), vqtbl2_u8(rhi, vn)),
                    vzip2_u8(vqtbl2_u8(rlo, vn), vqtbl2_u8(rhi, vn))));
    int16x8_t vd = vsubq_s16(vreinterpretq_s16_u16(vt),
                            vreinterpretq_s16_u16(vp));
    /* 16-bit signed high multiply, then the unsigned correction. */
    int32x4_t lo = vmull_s16(vget_low_s16(vd), vget_low_s16(vreinterpretq_s16_u16(vr)));
    int32x4_t hi = vmull_s16(vget_high_s16(vd), vget_high_s16(vreinterpretq_s16_u16(vr)));
    int16x8_t vsh = vshrn_high_n_s32(vshrn_n_s32(lo, 16), hi, 16);
    uint16x8_t vcorr = vandq_u16(vcgtq_u16(vr, vdupq_n_u16(32767)),
                                vreinterpretq_u16_s16(vd));
    vp = vaddq_u16(vp, vreinterpretq_u16_s16(vaddq_s16(vsh,
                                                      vreinterpretq_s16_u16(vcorr))));
    vn = vmin_u8(vadd_u8(vn, vdup_n_u8(1)), vdup_n_u8(ECHO_ECOUNT_LIMIT));
    vst1q_u16(e->p, vp);
    vst1_u8(e->n, vn);
}
#else
static inline void entry_update_8(EchoEntry *e, uint8_t xb) {
    for (int j = 0; j < 8; j++) {
        uint32_t n = e->n[j];
        int32_t pv = e->p[j];
        int32_t target = (xb & (0x80u >> j)) ? 4095 : 0;
        pv += ((target - pv) * (int32_t)echo_rate_lut[n]) >> 16;
        e->p[j] = (uint16_t)pv;
#if ECHO_APMCSE
        e->n[j] = echo_next_ecount[n];
#else
        if (n < ECHO_ECOUNT_LIMIT) e->n[j] = (uint8_t)(n + 1);
#endif
    }
}
#endif

static inline void entry_update_byte(EchoPredictor *p, uint8_t byte) {
    EchoBitState *bs = &p->bs;
    uint32_t dm = p->drop_mask | ECHO_DROP;
#if ECHO_NEON && ECHO_ECOUNT_LIMIT <= 31
    uint16x8_t vt = vld1q_u16(echo_target_lut[byte]);
    uint8x16x2_t rlo = vld1q_u8_x2(echo_rate_b0);
    uint8x16x2_t rhi = vld1q_u8_x2(echo_rate_b1);
    if (dm == ECHO_DROP) {
#pragma GCC unroll 16
        for (int k = 0; k < ECHO_NENTRY; k++) {
            if (ECHO_DROP & (1u << k)) continue;
            entry_update_8(bs->eptr[k], vt, rlo, rhi);
        }
    } else {
        for (int k = 0; k < ECHO_NENTRY; k++) {
            if (dm & (1u << k)) continue;
            entry_update_8(bs->eptr[k], vt, rlo, rhi);
        }
    }
#else
    uint8_t xb = byte;
    if (dm == ECHO_DROP) {
        for (int k = 0; k < ECHO_NENTRY; k++) {
            if (ECHO_DROP & (1u << k)) continue;
            entry_update_8(bs->eptr[k], xb);
        }
    } else {
        for (int k = 0; k < ECHO_NENTRY; k++) {
            if (dm & (1u << k)) continue;
            entry_update_8(bs->eptr[k], xb);
        }
    }
#endif
}

__attribute__((always_inline)) void echo_predictor_update(EchoPredictor *p, int j, int x, int32_t pmix, uint32_t dm) {
    EchoBitState *bs = &p->bs;
    int32_t target = x ? (int32_t)ECHO_P_MAX : 0;
    if (dm == ECHO_DROP) {
        for (int m = 0; m < ECHO_NFLAT; m++) {
            if (ECHO_DROP & (1u << (ECHO_NENTRY + m))) continue;
#if ECHO_FLATFAST && !ECHO_SMALL_FLAT
            ftable_update_ptr(bs->fsl[m], target);
#else
            ftable_update(&p->ft[m], bs->fidx[m], target);
#endif
        }
    } else
    for (int m = 0; m < ECHO_NFLAT; m++) {
        if (dm & (1u << (ECHO_NENTRY + m))) continue;
#if ECHO_FLATFAST && !ECHO_SMALL_FLAT
        ftable_update_ptr(bs->fsl[m], target);
#else
        ftable_update(&p->ft[m], bs->fidx[m], target);
#endif
    }

#if !ECHO_AGCALC
    /* Track whether the match prediction is still agreeing within this byte. */
    if (p->match_valid && p->match_pos < p->hist_len &&
        p->match_agree == j) {
        int pb = (bs->mbA >> (7 - j)) & 1;
        if (pb == x) p->match_agree++;
    }
    if (p->match_valid_s && p->match_pos_s < p->hist_len &&
        p->match_agree_s == j) {
        int pb = (bs->mbB >> (7 - j)) & 1;
        if (pb == x) p->match_agree_s++;
    }
#endif

    int32_t err = (x << 12) - pmix;
    int32_t *wr = bs->wrow;
#if ECHO_NEON
    if (ECHO_DROP || !dm) {  /* compile-time-dropped models have st==0 */
        /* |err| <= 4096, |st| <= 2047 -> int32 product cannot overflow;
         * arithmetic shift and clamp are identical to the scalar path. */
        int32x4_t hi = vdupq_n_s32(ECHO_WCLAMP);
        int32x4_t lo = vdupq_n_s32(-ECHO_WCLAMP);
        for (int k = 0; k + 3 < ECHO_NMODELS; k += 4) {
#if ECHO_ST32
            int32x4_t sx = vld1q_s32(&bs->st[k]);
#else
            int32x4_t sx = vmovl_s16(vld1_s16(&bs->st[k]));
#endif
            int32x4_t d = vshrq_n_s32(vmulq_n_s32(sx, err), ECHO_MIX_SHIFT);
            int32x4_t w = vaddq_s32(vld1q_s32(&wr[k]), d);
            vst1q_s32(&wr[k], vminq_s32(vmaxq_s32(w, lo), hi));
        }
#if ECHO_NMODELS % 4 == 2
        {   /* last pair via NEON; only the low two lanes are stored */
            int k = ECHO_NMODELS - 2;
#if ECHO_ST32
            int32x4_t sx = vld1q_s32(&bs->st[k]);
#else
            int32x4_t sx = vmovl_s16(vld1_s16(&bs->st[k]));
#endif
            int32x4_t d = vshrq_n_s32(vmulq_n_s32(sx, err), ECHO_MIX_SHIFT);
            int32x4_t w = vaddq_s32(vcombine_s32(vld1_s32(&wr[k]),
                                                  vdup_n_s32(0)), d);
            vst1_s32(&wr[k], vget_low_s32(vminq_s32(vmaxq_s32(w, lo), hi)));
        }
#else
        for (int k = ECHO_NMODELS & ~3; k < ECHO_NMODELS; k++) {
            int32_t d = (int32_t)(((int64_t)err * bs->st[k]) >> ECHO_MIX_SHIFT);
            wr[k] += d;
            if (wr[k] > ECHO_WCLAMP) wr[k] = ECHO_WCLAMP;
            if (wr[k] < -ECHO_WCLAMP) wr[k] = -ECHO_WCLAMP;
        }
#endif
    } else
#endif
    for (int k = 0; k < ECHO_NMODELS; k++) {
        if (dm & (1u << k)) continue;
        int64_t d = ((int64_t)err * bs->st[k]) >> ECHO_MIX_SHIFT;
        wr[k] += (int32_t)d;
        if (wr[k] > ECHO_WCLAMP) wr[k] = ECHO_WCLAMP;
        if (wr[k] < -ECHO_WCLAMP) wr[k] = -ECHO_WCLAMP;
    }
#if ECHO_MIX_SHIFT >= 6
    /* (err * 256) >> (SHIFT+2) == err >> (SHIFT-6) for arithmetic shift;
     * exact for every int32 err. */
    int32_t db = err >> (ECHO_MIX_SHIFT - 6);
#else
    int64_t db = ((int64_t)err * 256) >> (ECHO_MIX_SHIFT + 2);
#endif
    wr[ECHO_NMODELS] += (int32_t)db;
    if (wr[ECHO_NMODELS] > ECHO_WCLAMP) wr[ECHO_NMODELS] = ECHO_WCLAMP;
    if (wr[ECHO_NMODELS] < -ECHO_WCLAMP) wr[ECHO_NMODELS] = -ECHO_WCLAMP;

#if ECHO_NEON
    apm_update_two((uint16_t *)bs->a1_row, (uint16_t *)bs->a2_row,
                   &bs->a1_w, x);
#else
    apm_update_row((uint16_t *)bs->a1_row, bs->a1_w, x, ECHO_APM1_RATE);
    apm_update_row((uint16_t *)bs->a2_row, bs->a2_w, x, ECHO_APM2_RATE);
#endif
#if ECHO_APM3_BLEND > 0
    apm_update_row((uint16_t *)bs->a3_row, bs->a3_w, x, ECHO_APM3_RATE);
#endif
}

/* Called once per byte, after the 8th update: all eight entry lanes are
 * decided, and the entry pointers stay valid until the next begin_byte. */
void echo_predictor_end_byte(EchoPredictor *p, uint8_t b) {
    entry_update_byte(p, b);
}

static __attribute__((noinline)) void match_maps_densify(EchoPredictor *p) {
    /* Packed sparse match values are 16-bit positions; a session that
     * outgrows them densifies to the full 2^16-slot tables (same
     * slots/values, so the model is unchanged). */
    for (int t = 0; t < 4; t++)
        if (p->match_map[t]) match_tab_densify(p, t);
}


#if ECHO_REC2
/* fastrec2 residual class: returns 0..122 when the current byte is a
 * transformed digit position (the same-key previous line has a digit at
 * this field/position), else -1.  Classes: L (last fractional digit)
 * 0..79 = field*40 + carry*10 + prev_digit; T (first fractional digit)
 * 80..99 = 80 + field*10 + prev_next_digit; U (units) 100..119 =
 * 100 + field*10 + prev_tenths; I (integer digits) 120..121; ok field
 * 122. */
static inline __attribute__((always_inline)) int xform_class(const EchoPredictor *p, const EchoRecSlot *sl,
                              uint32_t f, uint32_t fpos) {
    if (!sl || f >= sl->nf || fpos >= sl->flen[f]) return -1;
    int pdot = sl->pdot[f];
    if (pdot == -2) return -1;
    uint32_t fs = sl->fstart[f], fl = sl->flen[f];
    const uint8_t *pt = sl->line + fs;
    uint8_t c = pt[fpos];
    if ((uint8_t)(c - '0') > 9) return -1;
    uint32_t fb = f >= 4 ? 1u : 0u;
    if (pdot < 0) return (int)(f == 7 ? 122 : 120 + fb);
    uint32_t pd = (uint32_t)pdot;
    uint32_t ndec = fl - pd - 1;
    if (fpos > pd) {
        uint32_t k = fpos - pd;
        if (k == ndec) {
            uint32_t ppos = (ndec == 1) ? pd - 1 : fpos - 1;
            uint32_t dl = (uint32_t)(c - '0');
            if (ppos >= fl) return (int)(80 + fb * 10 + dl);
            uint32_t dprev = (uint32_t)(pt[ppos] - '0');
            uint32_t cstart = p->rec_cur_len - fpos;
            uint8_t tb = p->rec_cur[cstart + ppos];
            uint32_t cprev = (tb >= 0x80 && tb <= 0x89)
                                 ? (uint32_t)xform_mod10[tb - 0x80 + dprev] : dprev;
            uint32_t diff = xform_mod10[cprev + 10 - dprev];
            uint32_t carry = diff == 0 ? 0 : diff == 1 ? 1 : diff == 9 ? 2 : 3;
            return (int)(fb * 40 + carry * 10 + dl);
        }
        if (k == 1) {
            uint32_t dn = (fpos + 1 < fl) ? (uint32_t)(pt[fpos + 1] - '0') : 0;
            return (int)(80 + fb * 10 + dn);
        }
        return (int)(80 + fb * 10);
    }
    if (fpos == pd - 1) {
        uint32_t dt = (pd + 1 < fl) ? (uint32_t)(pt[pd + 1] - '0') : 0;
        return (int)(100 + fb * 10 + dt);
    }
    return (int)(120 + fb);
}

#endif

__attribute__((noinline)) void echo_predictor_push_byte(EchoPredictor *p, uint8_t b) {
    p->stream_digest = (p->stream_digest ^ (uint64_t)b) * 1099511628211ULL;
    if (p->hist_len == p->hist_cap) {
        size_t nc = p->hist_cap ? p->hist_cap * 2 : 65536;
        if (nc > p->hist_max) nc = p->hist_max;
        if (nc == p->hist_cap) {
            memmove(p->hist, p->hist + p->hist_max / 2, p->hist_max / 2);
            p->hist_len = p->hist_max / 2;
            for (int t = 0; t < 4; t++) {
                if (p->match_map[t]) { memset(p->match_map[t], 0, p->match_cap[t] * sizeof(uint32_t)); p->match_nused[t] = 0; }
                else memset(match_dense_ptr(p, t), 0, ((size_t)p->match_mask + 1) * sizeof(uint32_t));
            }
            p->match_valid = 0;
            p->match_valid_s = 0;
        } else {
            uint8_t *nh = realloc(p->hist, nc);
            if (!nh) abort();
            p->hist = nh;
            p->hist_cap = nc;
        }
    }
    p->hist[p->hist_len++] = b;
    if (p->hist_len >= 65535 && (p->match_map[0] || p->match_map[1] || p->match_map[2] || p->match_map[3])) match_maps_densify(p);
    if (p->match_bits < (int)p->match_target_bits && p->hist_len >= p->match_gate)
        match_tables_grow(p);
    uint64_t mhk = 0;
    uint32_t mslot = 0;
    if (p->hist_len >= 8) {
        const uint8_t *mh = p->hist + p->hist_len;
        mhk = hash1(((uint64_t)mh[-8] << 56) | ((uint64_t)mh[-7] << 48) |
                    ((uint64_t)mh[-6] << 40) | ((uint64_t)mh[-5] << 32) |
                    ((uint64_t)mh[-4] << 24) | ((uint64_t)mh[-3] << 16) |
                    ((uint64_t)mh[-2] << 8) | (uint64_t)mh[-1]);
        mslot = (uint32_t)(mhk & p->match_mask);
        if (!p->match_map[0] && !p->match_map[1] && !p->match_map[2] && !p->match_map[3]) {
            __builtin_prefetch(&p->match_tab[mslot], 0, 1);
            __builtin_prefetch(&p->match_tab2[mslot], 0, 1);
            __builtin_prefetch(&p->match_tab3[mslot], 0, 1);
            __builtin_prefetch(&p->match_tab_s[mslot], 0, 1);
        }
    }

    {
        uint32_t ih = (uint32_t)(hash1(((uint64_t)p->prev[1] << 8) | p->prev[0]) & 0xFFFF);
        ind_set(p, ih, b);
    }
    p->hist8 = (p->hist8 << 8) | b;
#if ECHO_NEON
    vst1q_u8(&p->prev[1], vld1q_u8(&p->prev[0]));   /* 15-byte move, 16-byte op */
#else
    memmove(&p->prev[1], &p->prev[0], 15);
#endif
    p->prev[0] = b;
    p->pos++;
    if (__builtin_expect(p->nci_mode, 0)) {
        if (b == '\n') {
            uint32_t L = p->nci_col < (uint32_t)sizeof(p->nci_prev)
                             ? p->nci_col : (uint32_t)sizeof(p->nci_prev);
            memcpy(p->nci_prev2, p->nci_prev, p->nci_prev_len);
            p->nci_prev2_len = p->nci_prev_len;
            memcpy(p->nci_prev, p->nci_cur, L);
            p->nci_prev_len = L;
            p->nci_col = 0;
        } else {
            if (p->nci_col < (uint32_t)sizeof(p->nci_cur))
                p->nci_cur[p->nci_col] = b;
            p->nci_col++;
        }
    }
    if (__builtin_expect(p->rec_mode, 0)) rec_push(p, b);
    uint64_t pairh;
    {
        pairh = hash1(((uint64_t)p->prev[1] << 8) | p->prev[0]);
        uint32_t ih = (uint32_t)(pairh & 0xFFFF);
        p->ind_pred = ind_get(p, ih);
    }

    if ((b >= 'a' && b <= 'z') || (b >= 'A' && b <= 'Z') ||
        (b >= '0' && b <= '9') || b == '_')
        p->word_hash = p->word_hash * 1099511628211ULL + b + 1;
    else
        p->word_hash = 0;

#if ECHO_PROF7
    p->ctx_h[M_O2] = pairh;
#else
    p->ctx_h[M_O2] = hash1(((uint64_t)p->prev[1] << 8) | p->prev[0]);
#endif
    uint64_t pw = prev_window(p->prev);
    p->ctx_h[M_O3] = hash1(pw & 0xFFFFFFu);
#if ECHO_PROF7
    uint64_t lo32 = (uint32_t)pw;
    p->ctx_h[M_O4] = hash1(lo32);
#else
    p->ctx_h[M_O4] = hash1((uint32_t)pw);
#endif
    p->ctx_h[M_O5] = hash1(pw & 0xFFFFFFFFFFULL);
    p->ctx_h[M_O6] = hash1(pw & 0xFFFFFFFFFFFFULL);
    p->ctx_h[M_O7] = hash1(pw & 0xFFFFFFFFFFFFFFULL);
    p->ctx_h[M_O8] = hash1(p->hist8);
    p->ctx_h[M_O10] = hash1(p->hist8 ^ hash1(((uint64_t)p->prev[9] << 8) |
                                             (uint64_t)p->prev[8]));
    p->ctx_h[M_IND] = hash1(((uint64_t)p->ind_pred << 8) | p->prev[0]);
#if ECHO_PROF7
    p->ctx_h[M_POS4] = hash1(((uint64_t)(p->pos & 3) << 32) | lo32);
#else
    p->ctx_h[M_POS4] = hash1(((uint64_t)(p->pos & 3) << 32) |
                             ((uint64_t)p->prev[3] << 24) |
                             ((uint64_t)p->prev[2] << 16) |
                             ((uint64_t)p->prev[1] << 8) | p->prev[0]);
#endif
    if (p->bin_mode) {
        /* Binary profile: general run length, 16-bit word and stride-2
         * sparse contexts replace the text/stride-1 ones. */
        if (b == p->prev[1]) { if (p->run_zero < 31) p->run_zero++; }
        else p->run_zero = 1;
        p->ctx_h[M_RUN] = hash1(((uint64_t)b << 8) | p->run_zero);
        p->ctx_h[M_WORD] = hash1(((uint64_t)p->prev[1] << 9) |
                                 ((uint64_t)p->prev[0] << 1) | (p->pos & 1));
        p->ctx_h[M_SPARSE] = hash1(((uint64_t)p->prev[1] << 16) |
                                   ((uint64_t)p->prev[3] << 8) | p->prev[5]);
    } else {
        if (b == 0) { if (p->run_zero < 15) p->run_zero++; }
        else p->run_zero = 0;
        p->ctx_h[M_RUN] = hash1(p->run_zero);
        p->ctx_h[M_WORD] = hash1(p->word_hash);
        p->ctx_h[M_SPARSE] = hash1(((uint64_t)p->prev[1] << 32) |
                                   ((uint64_t)p->prev[2] << 24) |
                                   ((uint64_t)p->prev[3] << 16) |
                                   ((uint64_t)p->prev[4] << 8) | p->prev[5]);
    }
    if (__builtin_expect(p->nci_mode, 0)) {
        /* Fixed-column record contexts: column of the next byte keyed by
         * the previous line's length (line type), plus the previous
         * lines' bytes at / before the same column (record grammar). */
        uint32_t col = p->nci_col > 255 ? 255 : p->nci_col;
        uint32_t type = p->nci_prev_len > 255 ? 255 : p->nci_prev_len;
        uint32_t pc  = col < p->nci_prev_len ? p->nci_prev[col] : 0;
        uint32_t pc1 = (col > 0 && col - 1 < p->nci_prev_len) ? p->nci_prev[col - 1] : 0;
        uint32_t p2  = col < p->nci_prev2_len ? p->nci_prev2[col] : 0;
        uint64_t base = ((uint64_t)type << 40) | ((uint64_t)col << 32);
        p->ctx_h[M_POS4]   = hash1(base | 0x11);
        p->ctx_h[M_SPARSE] = hash1(base | ((uint64_t)pc << 8) | 0x22);
        p->ctx_h[M_WORD]   = hash1(base | ((uint64_t)pc << 16) |
                                   ((uint64_t)pc1 << 8) | p->prev[0]);
        p->ctx_h[M_RUN]    = hash1(base | ((uint64_t)pc << 24) |
                                   ((uint64_t)pc1 << 16) |
                                   ((uint64_t)p->prev[0] << 8) | p->prev[1]);
        p->ctx_h[M_IND]    = hash1(base | ((uint64_t)pc << 24) |
                                   ((uint64_t)p->prev[0] << 16) |
                                   ((uint64_t)p->prev[1] << 8) | p2);
    }
    if (__builtin_expect(p->rec_mode, 0)) {
#if ECHO_REC2
        if (p->rec_mode == 3) {
            const EchoRecSlot *sl = NULL;
            int hit = p->x_hit;
            if (hit) sl = &((const EchoRecSlot *)p->rec_cache)[p->x_slot];
            int rclass = hit ? xform_class(p, sl, p->x_nf, p->x_fpos) : -1;
            if (p->x_prev_hit) {
                if (rclass >= 0) { p->x_keybase = (uint32_t)rclass * 19u; p->x_flat = 1; }
                else { p->x_keybase = 2337u; p->x_flat = 2; }
            } else { p->x_keybase = 0; p->x_flat = 0; }
            uint32_t f = p->x_nf, fpos = p->x_fpos;
            if (rclass >= 0) {
                p->ctx_h[M_IND] = hash1(((uint64_t)f << 48) |
                                        ((uint64_t)fpos << 40) |
                                        ((uint64_t)rclass << 32) | 0x61);
                p->ctx_h[M_SPARSE] = hash1(((uint64_t)f << 48) |
                                           ((uint64_t)fpos << 40) |
                                           ((uint64_t)rclass << 32) |
                                           ((uint64_t)p->prev[0] << 8) | 0x62);
                p->ctx_h[M_WORD] = hash1(((uint64_t)f << 48) |
                                         ((uint64_t)fpos << 40) |
                                         ((uint64_t)p->prev[0] << 32) |
                                         ((uint64_t)p->prev[1] << 24) |
                                         ((uint64_t)p->prev[2] << 16) | 0x63);
            } else {
                uint32_t col = p->rec_cur_len > 255 ? 255 : p->rec_cur_len;
                const uint8_t *rline; uint32_t rlen, rnf;
                const uint16_t *rfstart, *rflen;
                if (hit) {
                    rline = sl->line; rlen = sl->len; rnf = sl->nf;
                    rfstart = sl->fstart; rflen = sl->flen;
                } else {
                    rline = p->rec_prev; rlen = p->rec_prev_len; rnf = p->rec_pnf;
                    rfstart = p->rec_pfstart; rflen = p->rec_pflen;
                }
                uint32_t type = rlen > 255 ? 255 : rlen;
                uint32_t pc = col < rlen ? rline[col] : 0;
                uint64_t base = ((uint64_t)type << 40) | ((uint64_t)col << 32);
                p->ctx_h[M_SPARSE] = hash1(base | ((uint64_t)pc << 8) | 0x22);
                uint32_t fpc = 0, fpc1 = 0, fpc2 = 0;
                if (hit) {
                    if (f < rnf) {
                        uint32_t fstart = (uint32_t)rfstart[f];
                        uint32_t pos = fstart + fpos;
                        if (fpos < rflen[f]) fpc = rline[pos];
                        if (fpos > 0 && fpos - 1 < rflen[f]) fpc1 = rline[pos - 1];
                        if (fpos + 1 < rflen[f]) fpc2 = rline[pos + 1];
                    }
                    p->ctx_h[M_IND] = hash1(((uint64_t)f << 48) |
                                            ((uint64_t)fpos << 40) |
                                            ((uint64_t)fpc << 32) |
                                            ((uint64_t)fpc1 << 24) |
                                            ((uint64_t)fpc2 << 16) |
                                            ((uint64_t)p->prev[0] << 8) | p->prev[1]);
                    p->ctx_h[M_WORD] = hash1(((uint64_t)f << 48) |
                                             ((uint64_t)fpos << 40) |
                                             ((uint64_t)p->prev[0] << 32) |
                                             ((uint64_t)p->prev[1] << 24) |
                                             ((uint64_t)p->prev[2] << 16) |
                                             ((uint64_t)p->prev[3] << 8) | 0x57);
                } else {
                    if (f == 1 && p->x_prev_hit) {
                        if (f < rnf) {
                            uint32_t fstart = (uint32_t)rfstart[f] - rflen[f];
                            uint32_t pos = fstart + fpos;
                            if (fpos < rflen[f] && pos < rlen) fpc = rline[pos];
                            if (fpos > 0 && fpos - 1 < rflen[f] && pos > 0 && pos - 1 < rlen)
                                fpc1 = rline[pos - 1];
                            if (fpos + 1 < rflen[f] && pos + 1 < rlen) fpc2 = rline[pos + 1];
                        }
                        p->ctx_h[M_IND] = hash1(((uint64_t)f << 48) |
                                                ((uint64_t)fpos << 40) |
                                                ((uint64_t)fpc << 32) |
                                                ((uint64_t)fpc1 << 24) |
                                                ((uint64_t)fpc2 << 16) |
                                                ((uint64_t)p->prev[0] << 8) | p->prev[1]);
                    } else {
                        /* Cache miss: keep the profile-55 field-aligned
                         * context byte-identical (logs/json/text never hit
                         * the cache). */
                        if (f < rnf) {
                            uint32_t pos = (uint32_t)rfstart[f] + fpos;
                            if (fpos < rflen[f] && pos < 256) fpc = rline[pos];
                            if (fpos > 0 && fpos - 1 < rflen[f] && pos > 0 && pos - 1 < 256)
                                fpc1 = rline[pos - 1];
                        }
                        p->ctx_h[M_IND] = hash1(((uint64_t)f << 48) |
                                                ((uint64_t)fpos << 40) |
                                                ((uint64_t)fpc << 24) |
                                                ((uint64_t)fpc1 << 16) |
                                                ((uint64_t)p->prev[0] << 8) | p->prev[1]);
                    }
                    p->ctx_h[M_WORD] = hash1(p->word_hash);
                }
            }
        } else
#endif
        {
        /* Fast record contexts: the column of the next byte keyed by the
         * previous line's length and same-column byte (M_SPARSE), and a
         * field-aligned previous-line context (M_IND) that survives
         * variable-length fields. */
        uint32_t col = p->rec_cur_len > 255 ? 255 : p->rec_cur_len;
        uint32_t type = p->rec_prev_len > 255 ? 255 : p->rec_prev_len;
        uint32_t pc  = col < p->rec_prev_len ? p->rec_prev[col] : 0;
        uint64_t base = ((uint64_t)type << 40) | ((uint64_t)col << 32);
        p->ctx_h[M_SPARSE] = hash1(base | ((uint64_t)pc << 8) | 0x22);
        uint32_t fpc = 0, fpc1 = 0;
        if (p->rec_field < p->rec_pnf) {
            uint32_t pos = (uint32_t)p->rec_pfstart[p->rec_field] + p->rec_fpos;
            if (p->rec_fpos < p->rec_pflen[p->rec_field] && pos < 256)
                fpc = p->rec_prev[pos];
            if (p->rec_fpos > 0 && p->rec_fpos - 1 < p->rec_pflen[p->rec_field] &&
                pos > 0 && pos - 1 < 256)
                fpc1 = p->rec_prev[pos - 1];
        }
        p->ctx_h[M_IND] = hash1(((uint64_t)p->rec_field << 48) |
                                ((uint64_t)p->rec_fpos << 40) |
                                ((uint64_t)fpc << 24) |
                                ((uint64_t)fpc1 << 16) |
                                ((uint64_t)p->prev[0] << 8) | p->prev[1]);
        }
    }

    /* Next byte's contexts are already known: prefetch those cache lines so
     * the following begin_byte's random loads hit L1. */
    if (__builtin_expect(p->sparse_any, 0)) {
        for (int k = 0; k < ECHO_NENTRY; k++) {
            size_t idx = etable_index(&p->et[k], p->ctx_h[k]);
            p->next_idx[k] = idx;
            if (p->et[k].cap) {
                EchoSparseMap *m = (EchoSparseMap *)p->et[k].map;
                __builtin_prefetch(&m->idx[(idx * 2654435761u) & (m->icap - 1)], 0, 1);
            } else {
                __builtin_prefetch(&p->et[k].e[idx], 0, 1);
            }
        }
    } else {
        for (int k = 0; k < ECHO_NENTRY; k++) {
            size_t idx = etable_index(&p->et[k], p->ctx_h[k]);
            p->next_idx[k] = idx;
            __builtin_prefetch(&p->et[k].e[idx], 0, 1);
        }
    }

    p->match_agree = 0;
    p->match_agree_s = 0;

    /* Continue an existing match if it predicted the byte just seen. */
    int continued = 0;
    if (p->match_valid && p->match_pos + 1 < p->hist_len &&
        p->hist[p->match_pos] == b) {
        p->match_pos++;
        if (p->match_len < 255) p->match_len++;
        continued = 1;
    } else {
        p->match_valid = 0;
    }

    int continued_s = 0;
    if (p->match_valid_s && p->match_pos_s + 1 < p->hist_len &&
        p->hist[p->match_pos_s] == b) {
        p->match_pos_s++;
        if (p->match_len_s < 255) p->match_len_s++;
        continued_s = 1;
    } else {
        p->match_valid_s = 0;
    }

    if (p->hist_len >= 8) {
        const uint8_t *h = p->hist + p->hist_len;

#if ECHO_PROF7
        uint64_t hk = p->ctx_h[M_O8];
        uint32_t slot = (uint32_t)(hk & p->match_mask);
#else
        uint64_t hk = mhk;
        uint32_t slot = mslot;
#endif
        uint32_t c1 = mtab_get(p, 0, slot);
        uint32_t c2 = mtab_get(p, 1, slot);
        uint32_t c3 = mtab_get(p, 2, slot);
        mtab_set(p, 2, slot, c2);
        mtab_set(p, 1, slot, c1);
        mtab_set(p, 0, slot, (uint32_t)(p->hist_len + 1));

        if (!continued) {
            uint32_t best_pos = 0, best_len = 0;
            uint32_t cands[3] = { c1, c2, c3 };
            int ncands = ECHO_MATCH_CANDS < 3 ? ECHO_MATCH_CANDS : 3;
            for (int t = 0; t < ncands; t++) {
                if (cands[t] == 0) continue;
                uint32_t cand = cands[t] - 1;
                if (cand >= p->hist_len) continue;
                uint32_t ml = 0;
                while (ml < p->match_vmax && cand > ml &&
                       p->hist[cand - 1 - ml] == p->hist[p->hist_len - 1 - ml])
                    ml++;
                if (ml > best_len + ECHO_MATCH_MARGIN) { best_len = ml; best_pos = cand; }
            }
            if (best_len > 0) {
                p->match_pos = best_pos;
                p->match_len = best_len;
                p->match_valid = 1;
            }
        }

#if ECHO_PROF7
        /* Last 4 bytes == M_O4's context (prev[3..0]), already hashed. */
        uint64_t hk_s = p->ctx_h[M_O4];
#else
        uint64_t hk_s = hash1(((uint64_t)h[-4] << 24) | ((uint64_t)h[-3] << 16) |
                              ((uint64_t)h[-2] << 8) | (uint64_t)h[-1]);
#endif
        uint32_t slot_s = (uint32_t)(hk_s & p->match_mask);
        uint32_t stored_s = mtab_get(p, 3, slot_s);
        mtab_set(p, 3, slot_s, (uint32_t)(p->hist_len + 1));
        if (!continued_s && stored_s != 0) {
            uint32_t cand = stored_s - 1;
            if (cand < p->hist_len) {
                uint32_t ml = 0;
                while (ml < 255 && cand > ml &&
                       p->hist[cand - 1 - ml] == p->hist[p->hist_len - 1 - ml])
                    ml++;
                if (ml > 0) {
                    p->match_pos_s = cand;
                    p->match_len_s = ml;
                    p->match_valid_s = 1;
                }
            }
        }
    }
}

/* Grow the four match tables to ECHO_MATCH_BITS_BIG once the history
 * reaches ECHO_MATCH_GATE.  The enlarged tables are rebuilt by replaying
 * the history through the same insert/rotate sequence push_byte uses, so
 * their state is exactly what it would have been had the tables been this
 * size from the start: only memory changes, not the model.  push_byte
 * calls this at the same history length on both the encoder and the
 * decoder, so the switch is deterministic without any wire-format change.
 * Inputs below the gate never call it: their output and memory use are
 * exactly the shipped ones. */
static void match_tables_grow(EchoPredictor *p) {
    uint32_t nsize = 1u << p->match_target_bits;
    uint32_t nmask = nsize - 1;
    uint32_t *nt[4];
    /* Only small inputs use sparse maps; while any table is sparse this
     * must be a no-op, checked before allocating anything (it runs on
     * every byte once the history gate is passed). */
    for (int t = 0; t < 4; t++)
        if (p->match_map[t]) return;
    for (int t = 0; t < 4; t++) {
        nt[t] = tbl_alloc(nsize, sizeof(uint32_t));
        if (!nt[t]) abort();
    }
    for (uint32_t L = 8; L < p->hist_len; L++) {
        const uint8_t *h = p->hist + L;
        uint64_t hk = hash1(((uint64_t)h[-8] << 56) | ((uint64_t)h[-7] << 48) |
                            ((uint64_t)h[-6] << 40) | ((uint64_t)h[-5] << 32) |
                            ((uint64_t)h[-4] << 24) | ((uint64_t)h[-3] << 16) |
                            ((uint64_t)h[-2] << 8) | (uint64_t)h[-1]);
        uint32_t slot = (uint32_t)(hk & nmask);
        uint32_t c1 = nt[0][slot], c2 = nt[1][slot];
        nt[2][slot] = c2;
        nt[1][slot] = c1;
        nt[0][slot] = L + 1;
        uint64_t hk_s = hash1(((uint64_t)h[-4] << 24) | ((uint64_t)h[-3] << 16) |
                              ((uint64_t)h[-2] << 8) | (uint64_t)h[-1]);
        nt[3][(uint32_t)(hk_s & nmask)] = L + 1;
    }
    for (int t = 0; t < 4; t++) {
        tbl_free(match_dense_ptr(p, t));
        switch (t) {
            case 0: p->match_tab = nt[0]; break;
            case 1: p->match_tab2 = nt[1]; break;
            case 2: p->match_tab3 = nt[2]; break;
            default: p->match_tab_s = nt[3]; break;
        }
    }
    p->match_mask = nmask;
    p->match_bits = (int)p->match_target_bits;
}

/* ------------------------------------------------------------------ */
/* Bit writer / reader                                                 */
/* ------------------------------------------------------------------ */

void echo_bw_init(EchoBitWriter *bw) {
    bw->data = NULL; bw->len = 0; bw->cap = 0; bw->bitbuf = 0; bw->nbits = 0;
}
void echo_bw_free(EchoBitWriter *bw) { free(bw->data); bw->data = NULL; }

static void bw_push(EchoBitWriter *bw, uint8_t b) {
    if (bw->len == bw->cap) {
        size_t nc = bw->cap ? bw->cap * 2 : 4096;
        uint8_t *nd = realloc(bw->data, nc);
        if (!nd) abort();
        bw->data = nd;
        bw->cap = nc;
    }
    bw->data[bw->len++] = b;
}

void echo_bw_bit(EchoBitWriter *bw, int bit) {
    bw->bitbuf = (bw->bitbuf << 1) | (bit & 1);
    if (++bw->nbits == 8) {
        bw_push(bw, (uint8_t)bw->bitbuf);
        bw->bitbuf = 0; bw->nbits = 0;
    }
}

void echo_bw_align(EchoBitWriter *bw) {
    if (bw->nbits > 0) {
        bw->bitbuf <<= (8 - bw->nbits);
        bw_push(bw, (uint8_t)bw->bitbuf);
        bw->bitbuf = 0; bw->nbits = 0;
    }
}

void echo_br_init(EchoBitReader *br, const uint8_t *data, size_t len) {
    br->data = data; br->len = len; br->pos = 0; br->bitbuf = 0; br->nbits = 0;
}

int echo_br_bit(EchoBitReader *br) {
    if (br->nbits == 0) {
        uint8_t b = (br->pos < br->len) ? br->data[br->pos++] : 0;
        br->bitbuf = b; br->nbits = 8;
    }
    br->nbits--;
    return (br->bitbuf >> br->nbits) & 1;
}

/* ------------------------------------------------------------------ */
/* Range coder                                                         */
/* ------------------------------------------------------------------ */

#define RC_HALF      0x80000000u
#define RC_QUARTER   0x40000000u
#define RC_3QUARTER  0xC0000000u

void echo_enc_init(EchoEncoder *e) {
    e->low = 0; e->high = 0xFFFFFFFFu; e->pending = 0;
    echo_bw_init(&e->bw);
}

static void enc_emit(EchoEncoder *e, int bit) {
    echo_bw_bit(&e->bw, bit);
    while (e->pending > 0) {
        echo_bw_bit(&e->bw, !bit);
        e->pending--;
    }
}

void echo_enc_bit(EchoEncoder *e, uint16_t p1_int, int bit) {
    uint64_t range = (uint64_t)(e->high - e->low) + 1;
    /* Lower interval = bit 0, size (1 - p1); upper = bit 1, size p1. */
    uint32_t split = (uint32_t)(e->low + ((range * (65536u - p1_int)) >> 16));
    if (bit) e->low = split;
    else e->high = split - 1;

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

void echo_enc_flush(EchoEncoder *e) {
    /* Emit one disambiguating bit plus all pending bits (LZMA-style flush). */
    e->pending++;
    if (e->low < RC_QUARTER) enc_emit(e, 0);
    else enc_emit(e, 1);
    echo_bw_align(&e->bw);
}

void echo_enc_free(EchoEncoder *e) { echo_bw_free(&e->bw); }

void echo_dec_init(EchoDecoder *d, const uint8_t *data, size_t len) {
    d->low = 0; d->high = 0xFFFFFFFFu; d->pending = 0;
    echo_br_init(&d->br, data, len);
    d->code = 0;
    for (int i = 0; i < 32; i++) d->code = (d->code << 1) | echo_br_bit(&d->br);
}

__attribute__((always_inline)) inline int echo_dec_bit(EchoDecoder *d, uint16_t p1_int) {
    uint64_t range = (uint64_t)(d->high - d->low) + 1;
    uint32_t split = (uint32_t)(d->low + ((range * (65536u - p1_int)) >> 16));
    int bit;
    if (d->code < split) { d->high = split - 1; bit = 0; }
    else { d->low = split; bit = 1; }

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
        d->code = (d->code << 1) | echo_br_bit(&d->br);
    }
    return bit;
}

void echo_dec_free(EchoDecoder *d) { (void)d; }

/* ------------------------------------------------------------------ */
/* High-level                                                          */
/* ------------------------------------------------------------------ */

__attribute__((noinline)) static void encode_byte(EchoEncoder *e, EchoPredictor *p, uint8_t b) {
#if ECHO_REC2
    uint8_t orig = b;
    if (__builtin_expect(p->rec_mode == 3, 0)) b = xform_map(p, b);
#endif
    uint8_t cur = 0;
    const uint32_t dm = p->drop_mask | ECHO_DROP;   /* constant per byte */
    echo_predictor_begin_byte(p);
    for (int j = 0; j < 8; j++) {
        int x = (b >> (7 - j)) & 1;
        int32_t pmix;
        uint16_t prob = echo_predictor_predict(p, j, cur, &pmix, dm);
        echo_enc_bit(e, prob, x);
        echo_predictor_update(p, j, x, pmix, dm);
        cur = (uint8_t)((cur << 1) | x);
    }
    entry_update_byte(p, b);
#if ECHO_REC2
    if (__builtin_expect(p->rec_mode == 3, 0)) xform_commit(p, orig);
#endif
    echo_predictor_push_byte(p, b);
}

__attribute__((noinline)) static uint8_t decode_byte(EchoDecoder *d, EchoPredictor *p) {
    uint8_t cur = 0;
    const uint32_t dm = p->drop_mask | ECHO_DROP;   /* constant per byte */
    echo_predictor_begin_byte(p);
#pragma GCC unroll 4
    for (int j = 0; j < 8; j++) {
        int32_t pmix;
        uint16_t prob = echo_predictor_predict(p, j, cur, &pmix, dm);
        int x = echo_dec_bit(d, prob);
        echo_predictor_update(p, j, x, pmix, dm);
        cur = (uint8_t)((cur << 1) | x);
    }
    entry_update_byte(p, cur);
#if ECHO_REC2
    uint8_t out = cur;
    if (__builtin_expect(p->rec_mode == 3, 0)) out = xform_dec(p, cur);
    echo_predictor_push_byte(p, cur);
    return out;
#else
    echo_predictor_push_byte(p, cur);
    return cur;
#endif
}

static void predictor_prepare_apm(EchoPredictor *p, size_t inlen) {
    if (p->pos != 0 || inlen <= (size_t)ECHO_LAZY_APM_MAX) return;
    apm_fill_all(&p->apm1);
    apm_fill_all(&p->apm2);
#if ECHO_APM3_BLEND > 0
    apm_fill_all(&p->apm3);
#endif
}

uint8_t *echo_encode(const uint8_t *in, size_t inlen, size_t *outlen,
                     EchoPredictor *p) {
    if (p->pos == 0) echo_predictor_scale_tables(p, inlen);
    predictor_prepare_apm(p, inlen);
    if (inlen <= (size_t)ECHO_SPARSE_MAX && p->pos == 0) etable_sparse_convert(p, inlen);
    EchoEncoder e;
    echo_enc_init(&e);
    for (size_t i = 0; i < inlen; i++) encode_byte(&e, p, in[i]);
    echo_enc_flush(&e);
    *outlen = e.bw.len;
    uint8_t *out = e.bw.data;
    e.bw.data = NULL;
    echo_enc_free(&e);
    return out;
}

uint8_t *echo_encode_limit(const uint8_t *in, size_t inlen, size_t *outlen,
                           EchoPredictor *p, size_t limit) {
    if (p->pos == 0) echo_predictor_scale_tables(p, inlen);
    predictor_prepare_apm(p, inlen);
    if (inlen <= (size_t)ECHO_SPARSE_MAX && p->pos == 0) etable_sparse_convert(p, inlen);
    EchoEncoder e;
    echo_enc_init(&e);
    for (size_t i = 0; i < inlen; i++) {
        encode_byte(&e, p, in[i]);
        if ((i & 1023) == 1023 && e.bw.len > limit) {
            free(e.bw.data);
            e.bw.data = NULL;
            echo_enc_free(&e);
            return NULL;
        }
    }
    echo_enc_flush(&e);
    if (e.bw.len > limit) {
        free(e.bw.data);
        e.bw.data = NULL;
        echo_enc_free(&e);
        return NULL;
    }
    *outlen = e.bw.len;
    uint8_t *out = e.bw.data;
    e.bw.data = NULL;
    echo_enc_free(&e);
    return out;
}

EchoEncCont *echo_encode_cont_begin(const uint8_t *in, size_t n, size_t total,
                                    EchoPredictor *p, size_t *prefix_len) {
    if (p->pos == 0) echo_predictor_scale_tables(p, total);
    predictor_prepare_apm(p, total);
    if (total <= (size_t)ECHO_SPARSE_MAX && p->pos == 0) etable_sparse_convert(p, total);
    EchoEncCont *c = malloc(sizeof(*c));
    if (!c) abort();
    echo_enc_init(&c->enc);
    c->pred = p;
    for (size_t i = 0; i < n; i++) encode_byte(&c->enc, p, in[i]);
    /* Exact flushed length: bw.len completed bytes plus the bytes
     * echo_enc_flush would append (pending+2 bits incl. the
     * disambiguating bit, then align). */
    *prefix_len = c->enc.bw.len +
        (size_t)((c->enc.bw.nbits + c->enc.pending + 2 + 7) >> 3);
    return c;
}

uint8_t *echo_encode_cont_finish(EchoEncCont *c, const uint8_t *in, size_t n,
                                 size_t *outlen, size_t limit) {
    for (size_t i = 0; i < n; i++) {
        encode_byte(&c->enc, c->pred, in[i]);
        if ((i & 1023) == 1023 && c->enc.bw.len > limit) {
            echo_encode_cont_abandon(c);
            return NULL;
        }
    }
    echo_enc_flush(&c->enc);
    if (c->enc.bw.len > limit) {
        echo_encode_cont_abandon(c);
        return NULL;
    }
    *outlen = c->enc.bw.len;
    uint8_t *out = c->enc.bw.data;
    c->enc.bw.data = NULL;
    echo_encode_cont_abandon(c);
    return out;
}

void echo_encode_cont_abandon(EchoEncCont *c) {
    if (!c) return;
    echo_enc_free(&c->enc);
    free(c);
}

uint8_t *echo_decode(const uint8_t *in, size_t inlen, size_t *outlen,
                     EchoPredictor *p, size_t expected_len) {
    if (p->pos == 0) echo_predictor_scale_tables(p, expected_len);
    predictor_prepare_apm(p, expected_len);
    if (expected_len <= (size_t)ECHO_SPARSE_MAX && p->pos == 0) etable_sparse_convert(p, expected_len);
    EchoDecoder d;
    echo_dec_init(&d, in, inlen);
    uint8_t *out = malloc(expected_len ? expected_len : 1);
    if (!out) abort();
    for (size_t i = 0; i < expected_len; i++) out[i] = decode_byte(&d, p);
    echo_dec_free(&d);
    *outlen = expected_len;
    return out;
}

#ifdef TXT_BUILD
/* Self-contained wrappers for the text-tuned build: allocate the predictor
 * with this translation unit's own struct layout and expose opaque buffers. */
uint8_t *txt_encode_buf(const uint8_t *src, size_t n, size_t *outlen) {
    echo_init_tables();
    EchoPredictor p;
    echo_predictor_init(&p);
    echo_predictor_set_profile(&p, ECHO_PROFILE_MAX);
    uint8_t *r = echo_encode(src, n, outlen, &p);
    echo_predictor_free(&p);
    return r;
}
uint8_t *txt_encode_buf_limit(const uint8_t *src, size_t n, size_t *outlen,
                              size_t limit) {
    echo_init_tables();
    EchoPredictor p;
    echo_predictor_init(&p);
    echo_predictor_set_profile(&p, ECHO_PROFILE_MAX);
    uint8_t *r = echo_encode_limit(src, n, outlen, &p, limit);
    echo_predictor_free(&p);
    return r;
}
EchoEncCont *txt_cont_begin(const uint8_t *in, size_t n, size_t total,
                            size_t *prefix_len) {
    echo_init_tables();
    EchoPredictor *p = malloc(sizeof(EchoPredictor));
    if (!p) abort();
    echo_predictor_init(p);
    echo_predictor_set_profile(p, ECHO_PROFILE_MAX);
    EchoEncCont *c = echo_encode_cont_begin(in, n, total, p, prefix_len);
    return c;
}
uint8_t *txt_cont_finish(EchoEncCont *c, const uint8_t *in, size_t n,
                         size_t *outlen, size_t limit) {
    EchoPredictor *p = c->pred;
    uint8_t *out = echo_encode_cont_finish(c, in, n, outlen, limit);
    echo_predictor_free(p);
    free(p);
    return out;
}
void txt_cont_abandon(EchoEncCont *c) {
    EchoPredictor *p = c->pred;
    echo_encode_cont_abandon(c);
    echo_predictor_free(p);
    free(p);
}
uint8_t *txt_decode_buf(const uint8_t *src, size_t n, size_t *outlen, size_t want) {
    echo_init_tables();
    EchoPredictor p;
    echo_predictor_init(&p);
    echo_predictor_set_profile(&p, ECHO_PROFILE_MAX);
    uint8_t *r = echo_decode(src, n, outlen, &p, want);
    echo_predictor_free(&p);
    return r;
}
/* Long-range profile (wire id 30): the text-tuned model with the LONG
 * knobs.  `limit` bounds the encode; a completed bounded encode is
 * byte-identical to the unbounded one. */
uint8_t *txt_encode_buf_long(const uint8_t *src, size_t n, size_t *outlen,
                            size_t limit) {
    echo_init_tables();
    EchoPredictor p;
    echo_predictor_init(&p);
    echo_predictor_set_profile(&p, ECHO_PROFILE_LONG);
    uint8_t *r = echo_encode_limit(src, n, outlen, &p, limit);
    echo_predictor_free(&p);
    return r;
}
uint8_t *txt_decode_buf_long(const uint8_t *src, size_t n, size_t *outlen,
                            size_t want) {
    echo_init_tables();
    EchoPredictor p;
    echo_predictor_init(&p);
    echo_predictor_set_profile(&p, ECHO_PROFILE_LONG);
    uint8_t *r = echo_decode(src, n, outlen, &p, want);
    echo_predictor_free(&p);
    return r;
}
#endif

#ifdef SMALL_BUILD
/* Small-input specialist wrappers (same shape as the text build above;
 * this translation unit is compiled with the tuned constants). */
uint8_t *sm_encode_buf(const uint8_t *src, size_t n, size_t *outlen) {
    echo_init_tables();
    EchoPredictor p;
    echo_predictor_init(&p);
    echo_predictor_set_profile(&p, ECHO_PROFILE_MAX);
    uint8_t *r = echo_encode(src, n, outlen, &p);
    echo_predictor_free(&p);
    return r;
}
uint8_t *sm_encode_buf_limit(const uint8_t *src, size_t n, size_t *outlen,
                             size_t limit) {
    echo_init_tables();
    EchoPredictor p;
    echo_predictor_init(&p);
    echo_predictor_set_profile(&p, ECHO_PROFILE_MAX);
    uint8_t *r = echo_encode_limit(src, n, outlen, &p, limit);
    echo_predictor_free(&p);
    return r;
}
uint8_t *sm_decode_buf(const uint8_t *src, size_t n, size_t *outlen, size_t want) {
    echo_init_tables();
    EchoPredictor p;
    echo_predictor_init(&p);
    echo_predictor_set_profile(&p, ECHO_PROFILE_MAX);
    uint8_t *r = echo_decode(src, n, outlen, &p, want);
    echo_predictor_free(&p);
    return r;
}
#endif
