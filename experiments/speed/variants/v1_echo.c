#include "echo.h"
#include "tables.h"

#include <stdlib.h>
#include <string.h>

int16_t echo_stretch_lut[ECHO_LUT_SIZE];
uint16_t echo_squash_lut[2 * ECHO_LUT_OFFSET];
uint16_t echo_rate_lut[ECHO_COUNT_MAX + 1];

/* ------------------------------------------------------------------ */
/* LUTs — frozen in tables.h, so no libm is needed at runtime.         */
/* ------------------------------------------------------------------ */

void echo_init_tables(void) {
    static int done = 0;
    if (done) return;
    done = 1;
    memcpy(echo_stretch_lut, echo_stretch_table, sizeof(echo_stretch_lut));
    memcpy(echo_squash_lut, echo_squash_table, sizeof(echo_squash_lut));
    memcpy(echo_rate_lut, echo_rate_table, sizeof(echo_rate_lut));
}

static inline uint64_t hash1(uint64_t k) {
    k *= 0x9E3779B97F4A7C15ULL;
    k ^= k >> 29;
    return k;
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
    M_IND, M_POS4,
    M_O0, M_O1, M_PREFIX, M_MATCH_A, M_MATCH_B
};

/* Entry-table sizes (log2 entries). */
static const int entry_bits[ECHO_NENTRY] = {
    ECHO_HIBITS,    ECHO_HIBITS,    ECHO_HIBITS,
    ECHO_HIBITS_HI, ECHO_HIBITS_HI, ECHO_HIBITS_HI,
    ECHO_HIBITS_HI, ECHO_HIBITS_HI,
    ECHO_HIBITS,    ECHO_HIBITS,    ECHO_HIBITS,
    ECHO_HIBITS_HI,
};

/* Flat-table sizes (log2 slots). */
static const int flat_bits[ECHO_NFLAT] = { 3, 11, 11, 12, 12 };

static const EchoEntry entry_fresh = {
    {2048,2048,2048,2048,2048,2048,2048,2048},
    {0,0,0,0,0,0,0,0}, 0, 0
};

/* Tables are calloc'd and initialised lazily: a zero checksum never matches
 * a real fingerprint (which is forced odd), so the first touch of a slot
 * resets it. Session start therefore costs no table writes at all. */
static void etable_init(EchoEntryTable *t, int bits) {
    size_t size = (size_t)1 << bits;
    t->mask = (uint32_t)(size - 1);
    t->e = calloc(size, sizeof(EchoEntry));
    if (!t->e) abort();
}

static void ftable_init(EchoFlatTable *t, int bits) {
    size_t size = (size_t)1 << bits;
    t->mask = (uint32_t)(size - 1);
    t->s = calloc(size, sizeof(EchoSlot));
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

static inline void ftable_update(EchoFlatTable *t, size_t idx, int bit) {
    uint32_t s = t->s[idx].t;
    uint32_t n = s & ECHO_COUNT_MAX;
    int32_t p = (int32_t)(s >> 10);
    int32_t target = bit ? (int32_t)ECHO_P_MAX : 0;
    p += (int32_t)(((int64_t)(target - p) * echo_rate_lut[n]) >> 16);
    if (p < 0) p = 0;
    if (p > (int32_t)ECHO_P_MAX) p = (int32_t)ECHO_P_MAX;
    if (n < ECHO_COUNT_LIMIT) n++;
    t->s[idx].t = ((uint32_t)p << 10) | n;
}

/* ------------------------------------------------------------------ */
/* APM (secondary symbol estimation)                                   */
/* ------------------------------------------------------------------ */

static void apm_init(EchoApm *a, int nctx) {
    a->nctx = nctx;
    a->t = malloc((size_t)nctx * ECHO_APM_KNOTS * sizeof(uint16_t));
    if (!a->t) abort();
    for (int c = 0; c < nctx; c++) {
        for (int i = 0; i < ECHO_APM_KNOTS; i++) {
            int v = i * 128;
            if (v > 4095) v = 4095;
            a->t[c * ECHO_APM_KNOTS + i] = (uint16_t)v;
        }
    }
}

static void apm_free(EchoApm *a) { free(a->t); }

static inline int apm_pp(const EchoApm *a, int ctx, int p12,
                         int *idx_out, int *w_out) {
    int i = p12 >> 7;
    int w = p12 & 127;
    *idx_out = i;
    *w_out = w;
    const uint16_t *row = a->t + (size_t)ctx * ECHO_APM_KNOTS + i;
    uint32_t v = ((uint32_t)row[0] * (128 - w) + (uint32_t)row[1] * w) >> 7;
    return (int)v;
}

static inline void apm_update(EchoApm *a, int ctx, int i, int w, int bit) {
    int target = bit ? 4095 : 0;
    uint16_t *row = a->t + (size_t)ctx * ECHO_APM_KNOTS + i;
    int v0 = row[0], v1 = row[1];
    v0 += ((target - v0) * (128 - w)) >> ECHO_APM_SHIFT;
    v1 += ((target - v1) * w) >> ECHO_APM_SHIFT;
    if (v0 < 0) v0 = 0;
    if (v0 > 4095) v0 = 4095;
    if (v1 < 0) v1 = 0;
    if (v1 > 4095) v1 = 4095;
    row[0] = (uint16_t)v0;
    row[1] = (uint16_t)v1;
}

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

int echo_predictor_set_profile(EchoPredictor *p, unsigned profile) {
    uint32_t mask;
    switch (profile) {
    case ECHO_PROFILE_MAX:  mask = ECHO_DROP; break;
    case ECHO_PROFILE_FAST: mask = ECHO_DROP | ECHO_DROP_FAST; break;
    case ECHO_PROFILE_LITE: mask = ECHO_DROP | ECHO_DROP_LITE; break;
    default: return -1;
    }
    echo_predictor_set_mask(p, mask);
    return 0;
}

uint32_t echo_predictor_drop_mask(const EchoPredictor *p) { return p->drop_mask; }
uint64_t echo_predictor_digest(const EchoPredictor *p) { return p->stream_digest; }

void echo_predictor_init(EchoPredictor *p) {
    for (int k = 0; k < ECHO_NENTRY; k++)
        etable_init(&p->et[k], entry_bits[k]);
    for (int k = 0; k < ECHO_NFLAT; k++)
        ftable_init(&p->ft[k], flat_bits[k]);
    for (int c = 0; c < ECHO_MIXCTX; c++)
        for (int k = 0; k <= ECHO_NMODELS; k++) p->w[c][k] = 0;

    memset(p->prev, 0, sizeof(p->prev));
    p->pos = 0;
    p->hist8 = 0;
    memset(p->ctx_h, 0, sizeof(p->ctx_h));
    p->hist = NULL;
    p->hist_len = 0;
    p->hist_cap = 0;

    p->match_tab = calloc(ECHO_MATCH_SIZE, sizeof(uint32_t));
    p->match_tab2 = calloc(ECHO_MATCH_SIZE, sizeof(uint32_t));
    p->match_tab3 = calloc(ECHO_MATCH_SIZE, sizeof(uint32_t));
    p->match_tab4 = calloc(ECHO_MATCH_SIZE, sizeof(uint32_t));
    p->match_tab_s = calloc(ECHO_MATCH_SIZE, sizeof(uint32_t));
    if (!p->match_tab || !p->match_tab2 || !p->match_tab3 ||
        !p->match_tab4 || !p->match_tab_s) abort();
    p->match_pos = 0; p->match_len = 0; p->match_valid = 0; p->match_agree = 0;
    p->match_pos_s = 0; p->match_len_s = 0; p->match_valid_s = 0;
    p->match_agree_s = 0;

    p->word_hash = 0;
    p->ind_tab = calloc(65536, 1);
    if (!p->ind_tab) abort();
    p->ind_pred = 0;

    apm_init(&p->apm1, 2048 >> ECHO_APM1_SHIFT);
    apm_init(&p->apm2, 64);

    memset(&p->bs, 0, sizeof(p->bs));
    p->stream_digest = 0xcbf29ce484222325ULL;
    echo_predictor_set_mask(p, ECHO_DROP);
}

void echo_predictor_free(EchoPredictor *p) {
    for (int k = 0; k < ECHO_NENTRY; k++) { free(p->et[k].e); p->et[k].e = NULL; }
    for (int k = 0; k < ECHO_NFLAT; k++) { free(p->ft[k].s); p->ft[k].s = NULL; }
    free(p->hist);          p->hist = NULL;
    free(p->match_tab);     p->match_tab = NULL;
    free(p->match_tab2);    p->match_tab2 = NULL;
    free(p->match_tab3);    p->match_tab3 = NULL;
    free(p->match_tab4);    p->match_tab4 = NULL;
    free(p->match_tab_s);   p->match_tab_s = NULL;
    free(p->ind_tab);       p->ind_tab = NULL;
    apm_free(&p->apm1);     p->apm1.t = NULL;
    apm_free(&p->apm2);     p->apm2.t = NULL;
}

void echo_predictor_begin_byte(EchoPredictor *p) {
    EchoBitState *bs = &p->bs;
    uint32_t dm = p->drop_mask;
    for (int k = 0; k < ECHO_NENTRY; k++) {
        if (dm & (1u << k)) { bs->eptr[k] = NULL; continue; }
        uint64_t h = p->ctx_h[k];
        size_t idx = (size_t)(h & p->et[k].mask);
        EchoEntry *e = &p->et[k].e[idx];
        uint32_t fp = (uint32_t)(h >> 32) | 1u;
        if (e->chk != fp) {
            *e = entry_fresh;
            e->chk = fp;
        }
        bs->eptr[k] = e;
    }
}

uint16_t echo_predictor_predict(EchoPredictor *p, int j, uint8_t byte_so_far) {
    EchoBitState *bs = &p->bs;
    uint32_t dm = p->drop_mask;
    bs->bitpos = j;

    /* ---- Byte-context models: one cache line holds all 8 bit positions. */
    for (int k = 0; k < ECHO_NENTRY; k++) {
        if (dm & (1u << k)) { bs->p12[k] = 2048; bs->st[k] = 0; continue; }
        EchoEntry *e = bs->eptr[k];
        uint32_t v = e->p[j];
        if (v < ECHO_PROB_MIN) v = ECHO_PROB_MIN;
        if (v > ECHO_PROB_MAX) v = ECHO_PROB_MAX;
        bs->p12[k] = (uint16_t)v;
        bs->st[k] = echo_stretch_lut[v];
    }

    /* ---- Per-bit models. */
    uint8_t prefix = byte_so_far;
    uint64_t key[ECHO_NFLAT] = {0};
    key[0] = (uint64_t)j;                                   /* order 0 */
    key[1] = ((uint64_t)j << 8) | p->prev[0];               /* order 1 */
    key[2] = ((uint64_t)j << 8) | prefix;                   /* prefix  */

    int pbA = 0;
    uint32_t lbA = 0, agA = 0;
    if (p->match_valid && p->match_pos < p->hist_len) {
        pbA = (p->hist[p->match_pos] >> (7 - j)) & 1;
        lbA = len_bucket(p->match_len);
        agA = (uint32_t)p->match_agree;
        if (agA > 7) agA = 7;
    }
    key[3] = ((uint64_t)j << 9) | (agA << 6) | ((uint64_t)lbA << 1) | (uint64_t)pbA;

    int pbB = 0;
    uint32_t lbB = 0, agB = 0;
    if (p->match_valid_s && p->match_pos_s < p->hist_len) {
        pbB = (p->hist[p->match_pos_s] >> (7 - j)) & 1;
        lbB = len_bucket(p->match_len_s);
        agB = (uint32_t)p->match_agree_s;
        if (agB > 7) agB = 7;
    }
    key[4] = ((uint64_t)j << 9) | (agB << 6) | ((uint64_t)lbB << 1) | (uint64_t)pbB;

    for (int m = 0; m < ECHO_NFLAT; m++) {
        int k = ECHO_NENTRY + m;
        if (dm & (1u << k)) { bs->p12[k] = 2048; bs->st[k] = 0; continue; }
        size_t idx = ftable_slot(&p->ft[m], key[m]);
        bs->fidx[m] = idx;
        bs->p12[k] = ftable_prob(&p->ft[m], idx);
        bs->st[k] = echo_stretch_lut[bs->p12[k]];
    }

    /* ---- Context-dependent logistic mixing. */
    uint32_t ml = p->match_valid ? p->match_len : 0;
    int mstate = ml >= 16 ? 3 : (ml >= 8 ? 2 : (ml > 0 ? 1 : 0));
    bs->mstate = mstate;
    int mctx = (j << 2) | mstate;
    bs->mix_ctx = mctx;

    int64_t acc = (int64_t)p->w[mctx][ECHO_NMODELS] * 256;   /* bias */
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
    bs->p_mix12 = (uint16_t)pr;

    /* ---- Two-stage APM chain. */
    int c1 = ((p->prev[0] >> ECHO_APM1_SHIFT) << 3) | j;
    int q = apm_pp(&p->apm1, c1, pr, &bs->a1_idx, &bs->a1_w);
    bs->a1_ctx = c1;
    pr = (pr + 3 * q) >> 2;

    int c2 = (mstate << 3) | j;
    q = apm_pp(&p->apm2, c2, pr, &bs->a2_idx, &bs->a2_w);
    bs->a2_ctx = c2;
    pr = (pr + 3 * q) >> 2;

    if (pr < 1) pr = 1;
    if (pr > 4094) pr = 4094;
    bs->p_int = (uint16_t)((pr << 4) | (pr >> 8));
    return bs->p_int;
}

void echo_predictor_update(EchoPredictor *p, int x) {
    EchoBitState *bs = &p->bs;
    uint32_t dm = p->drop_mask;
    int j = bs->bitpos;

    for (int k = 0; k < ECHO_NENTRY; k++) {
        if (dm & (1u << k)) continue;
        EchoEntry *e = bs->eptr[k];
        uint32_t n = e->n[j];
        int32_t pv = e->p[j];
        int32_t target = x ? 4095 : 0;
        pv += ((target - pv) * (int32_t)echo_rate_lut[n]) >> 16;
        if (pv < 0) pv = 0;
        if (pv > 4095) pv = 4095;
        e->p[j] = (uint16_t)pv;
        if (n < ECHO_ECOUNT_LIMIT) e->n[j] = (uint8_t)(n + 1);
    }
    for (int m = 0; m < ECHO_NFLAT; m++) {
        if (dm & (1u << (ECHO_NENTRY + m))) continue;
        ftable_update(&p->ft[m], bs->fidx[m], x);
    }

    /* Track whether the match prediction is still agreeing within this byte. */
    if (p->match_valid && p->match_pos < p->hist_len &&
        p->match_agree == j) {
        int pb = (p->hist[p->match_pos] >> (7 - j)) & 1;
        if (pb == x) p->match_agree++;
    }
    if (p->match_valid_s && p->match_pos_s < p->hist_len &&
        p->match_agree_s == j) {
        int pb = (p->hist[p->match_pos_s] >> (7 - j)) & 1;
        if (pb == x) p->match_agree_s++;
    }

    int32_t err = (x << 12) - (int32_t)bs->p_mix12;
    int mc = bs->mix_ctx;
    for (int k = 0; k < ECHO_NMODELS; k++) {
        if (dm & (1u << k)) continue;
        int64_t d = ((int64_t)err * bs->st[k]) >> ECHO_MIX_SHIFT;
        p->w[mc][k] += (int32_t)d;
        if (p->w[mc][k] > ECHO_WCLAMP) p->w[mc][k] = ECHO_WCLAMP;
        if (p->w[mc][k] < -ECHO_WCLAMP) p->w[mc][k] = -ECHO_WCLAMP;
    }
    int64_t db = ((int64_t)err * 256) >> (ECHO_MIX_SHIFT + 2);
    p->w[mc][ECHO_NMODELS] += (int32_t)db;
    if (p->w[mc][ECHO_NMODELS] > ECHO_WCLAMP) p->w[mc][ECHO_NMODELS] = ECHO_WCLAMP;
    if (p->w[mc][ECHO_NMODELS] < -ECHO_WCLAMP) p->w[mc][ECHO_NMODELS] = -ECHO_WCLAMP;

    apm_update(&p->apm1, bs->a1_ctx, bs->a1_idx, bs->a1_w, x);
    apm_update(&p->apm2, bs->a2_ctx, bs->a2_idx, bs->a2_w, x);
}

void echo_predictor_push_byte(EchoPredictor *p, uint8_t b) {
    p->stream_digest = (p->stream_digest ^ (uint64_t)b) * 1099511628211ULL;
    if (p->hist_len == p->hist_cap) {
        size_t nc = p->hist_cap ? p->hist_cap * 2 : 65536;
        if (nc > ECHO_HIST_MAX) nc = ECHO_HIST_MAX;
        if (nc == p->hist_cap) {
            memmove(p->hist, p->hist + ECHO_HIST_MAX / 2, ECHO_HIST_MAX / 2);
            p->hist_len = ECHO_HIST_MAX / 2;
            memset(p->match_tab, 0, ECHO_MATCH_SIZE * sizeof(uint32_t));
            memset(p->match_tab2, 0, ECHO_MATCH_SIZE * sizeof(uint32_t));
            memset(p->match_tab3, 0, ECHO_MATCH_SIZE * sizeof(uint32_t));
            memset(p->match_tab4, 0, ECHO_MATCH_SIZE * sizeof(uint32_t));
            memset(p->match_tab_s, 0, ECHO_MATCH_SIZE * sizeof(uint32_t));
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

    {
        uint32_t ih = (uint32_t)(hash1(((uint64_t)p->prev[1] << 8) | p->prev[0]) & 0xFFFF);
        p->ind_tab[ih] = b;
    }
    p->hist8 = (p->hist8 << 8) | b;
    memmove(&p->prev[1], &p->prev[0], 15);
    p->prev[0] = b;
    p->pos++;
    {
        uint32_t ih = (uint32_t)(hash1(((uint64_t)p->prev[1] << 8) | p->prev[0]) & 0xFFFF);
        p->ind_pred = p->ind_tab[ih];
    }

    if ((b >= 'a' && b <= 'z') || (b >= 'A' && b <= 'Z') ||
        (b >= '0' && b <= '9') || b == '_')
        p->word_hash = p->word_hash * 1099511628211ULL + b + 1;
    else
        p->word_hash = 0;

    p->ctx_h[M_O2] = hash1(((uint64_t)p->prev[1] << 8) | p->prev[0]);
    p->ctx_h[M_O3] = hash1(((uint64_t)p->prev[2] << 16) |
                           ((uint64_t)p->prev[1] << 8) | p->prev[0]);
    p->ctx_h[M_O4] = hash1(((uint64_t)p->prev[3] << 24) |
                           ((uint64_t)p->prev[2] << 16) |
                           ((uint64_t)p->prev[1] << 8) | p->prev[0]);
    p->ctx_h[M_O5] = hash1(((uint64_t)p->prev[4] << 32) |
                           ((uint64_t)p->prev[3] << 24) |
                           ((uint64_t)p->prev[2] << 16) |
                           ((uint64_t)p->prev[1] << 8) | p->prev[0]);
    p->ctx_h[M_O6] = hash1(((uint64_t)p->prev[5] << 40) |
                           ((uint64_t)p->prev[4] << 32) |
                           ((uint64_t)p->prev[3] << 24) |
                           ((uint64_t)p->prev[2] << 16) |
                           ((uint64_t)p->prev[1] << 8) | p->prev[0]);
    p->ctx_h[M_O7] = hash1(((uint64_t)p->prev[6] << 48) |
                           ((uint64_t)p->prev[5] << 40) |
                           ((uint64_t)p->prev[4] << 32) |
                           ((uint64_t)p->prev[3] << 24) |
                           ((uint64_t)p->prev[2] << 16) |
                           ((uint64_t)p->prev[1] << 8) | p->prev[0]);
    p->ctx_h[M_O8] = hash1(p->hist8);
    p->ctx_h[M_O10] = hash1(p->hist8 ^ hash1(((uint64_t)p->prev[9] << 8) |
                                             (uint64_t)p->prev[8]));
    p->ctx_h[M_IND] = hash1(((uint64_t)p->ind_pred << 8) | p->prev[0]);
    p->ctx_h[M_POS4] = hash1(((uint64_t)(p->pos & 3) << 32) |
                             ((uint64_t)p->prev[3] << 24) |
                             ((uint64_t)p->prev[2] << 16) |
                             ((uint64_t)p->prev[1] << 8) | p->prev[0]);
    p->ctx_h[M_WORD] = hash1(p->word_hash);
    p->ctx_h[M_SPARSE] = hash1(((uint64_t)p->prev[1] << 32) |
                               ((uint64_t)p->prev[2] << 24) |
                               ((uint64_t)p->prev[3] << 16) |
                               ((uint64_t)p->prev[4] << 8) | p->prev[5]);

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

        uint64_t hk = hash1(((uint64_t)h[-8] << 56) | ((uint64_t)h[-7] << 48) |
                            ((uint64_t)h[-6] << 40) | ((uint64_t)h[-5] << 32) |
                            ((uint64_t)h[-4] << 24) | ((uint64_t)h[-3] << 16) |
                            ((uint64_t)h[-2] << 8) | (uint64_t)h[-1]);
        uint32_t slot = (uint32_t)(hk & (ECHO_MATCH_SIZE - 1));
        uint32_t c1 = p->match_tab[slot];
        uint32_t c2 = p->match_tab2[slot];
        uint32_t c3 = p->match_tab3[slot];
        uint32_t c4 = p->match_tab4[slot];
        p->match_tab4[slot] = c3;
        p->match_tab3[slot] = c2;
        p->match_tab2[slot] = c1;
        p->match_tab[slot] = (uint32_t)(p->hist_len + 1);

        if (!continued) {
            uint32_t best_pos = 0, best_len = 0;
            uint32_t cands[4] = { c1, c2, c3, c4 };
            for (int t = 0; t < ECHO_MATCH_CANDS; t++) {
                if (cands[t] == 0) continue;
                uint32_t cand = cands[t] - 1;
                if (cand >= p->hist_len) continue;
                uint32_t ml = 0;
                while (ml < ECHO_MATCH_VMAX && cand > ml &&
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

        uint64_t hk_s = hash1(((uint64_t)h[-4] << 24) | ((uint64_t)h[-3] << 16) |
                              ((uint64_t)h[-2] << 8) | (uint64_t)h[-1]);
        uint32_t slot_s = (uint32_t)(hk_s & (ECHO_MATCH_SIZE - 1));
        uint32_t stored_s = p->match_tab_s[slot_s];
        p->match_tab_s[slot_s] = (uint32_t)(p->hist_len + 1);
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

int echo_dec_bit(EchoDecoder *d, uint16_t p1_int) {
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
/*                                                                      */
/* Fused per-byte predictor.                                            */
/*                                                                      */
/* The reference implementation calls begin_byte/predict/update once    */
/* per *bit* (8x per byte), re-reading the same 12 entry cache lines and  */
/* re-running the mixer/APM chains each time.  Everything that does not  */
/* depend on the current bit is hoisted into one pass per byte:          */
/*   - entry-model probabilities/stretches for all 8 bit positions are   */
/*     read from one cache line per model and kept in local arrays;      */
/*   - the fixed part of the mixer accumulation is computed once;        */
/*   - flat models 0/1 (order-0, order-1) are resolved once per byte.     */
/* The remaining per-bit work is small and the arithmetic is unchanged,  */
/* so the resulting bitstream is byte-for-byte identical to baseline.   */
/* ------------------------------------------------------------------ */

typedef struct {
    EchoEntry *ep[ECHO_NENTRY];
    uint16_t p12[8][ECHO_NMODELS];
    int16_t  st[8][ECHO_NMODELS];
    size_t   fidx[8][ECHO_NFLAT];
    int64_t  acc0[8];              /* mixer sum without the 3 prefix/match models */
    uint16_t p_mix[8], p_int[8];
    int mctx[8], pbA[8], pbB[8];
    int a1c[8], a1i[8], a1w[8];
    int a2c[8], a2i[8], a2w[8];
} FastByteState;

static inline void fast_begin_byte(EchoPredictor *p, FastByteState *fs) {
    uint32_t dm = p->drop_mask;

    for (int k = 0; k < ECHO_NENTRY; k++) {
        if (dm & (1u << k)) {
            fs->ep[k] = NULL;
            for (int j = 0; j < 8; j++) { fs->p12[j][k] = 2048; fs->st[j][k] = 0; }
            continue;
        }
        uint64_t h = p->ctx_h[k];
        EchoEntry *e = &p->et[k].e[h & p->et[k].mask];
        uint32_t fp = (uint32_t)(h >> 32) | 1u;
        if (e->chk != fp) { *e = entry_fresh; e->chk = fp; }
        fs->ep[k] = e;
        for (int j = 0; j < 8; j++) {
            uint32_t v = e->p[j];
            if (v < ECHO_PROB_MIN) v = ECHO_PROB_MIN;
            if (v > ECHO_PROB_MAX) v = ECHO_PROB_MAX;
            fs->p12[j][k] = (uint16_t)v;
            fs->st[j][k] = echo_stretch_lut[v];
        }
    }

    /* Flat models 0 and 1 depend only on j and prev[0]. */
    for (int j = 0; j < 8; j++) {
        uint64_t key[2] = { (uint64_t)j, ((uint64_t)j << 8) | p->prev[0] };
        for (int m = 0; m < 2; m++) {
            int k = ECHO_NENTRY + m;
            if (dm & (1u << k)) { fs->p12[j][k] = 2048; fs->st[j][k] = 0; continue; }
            size_t idx = ftable_slot(&p->ft[m], key[m]);
            fs->fidx[j][m] = idx;
            uint32_t v = ftable_prob(&p->ft[m], idx);
            fs->p12[j][k] = (uint16_t)v;
            fs->st[j][k] = echo_stretch_lut[v];
        }
    }

    uint32_t ml = p->match_valid ? p->match_len : 0;
    int mstate = ml >= 16 ? 3 : (ml >= 8 ? 2 : (ml > 0 ? 1 : 0));
    int validA = p->match_valid && p->match_pos < p->hist_len;
    int validB = p->match_valid_s && p->match_pos_s < p->hist_len;
    uint8_t mbA = validA ? p->hist[p->match_pos] : 0;
    uint8_t mbB = validB ? p->hist[p->match_pos_s] : 0;

    for (int j = 0; j < 8; j++) {
        int mc = (j << 2) | mstate;
        fs->mctx[j] = mc;
        /* -1 means "no match": the per-bit update must not count agreement. */
        fs->pbA[j] = validA ? ((mbA >> (7 - j)) & 1) : -1;
        fs->pbB[j] = validB ? ((mbB >> (7 - j)) & 1) : -1;
        fs->acc0[j] = (int64_t)p->w[mc][ECHO_NMODELS] * 256;
        for (int k = 0; k < ECHO_NMODELS - 3; k++)
            if (!(dm & (1u << k)))
                fs->acc0[j] += (int64_t)p->w[mc][k] * fs->st[j][k];
    }
    /* Match-model keys change as match_agree grows within the byte; they
     * are recomputed per bit in fast_prob(). */
}

static inline uint16_t fast_prob(EchoPredictor *p, FastByteState *fs,
                                 int j, uint8_t prefix) {
    uint32_t dm = p->drop_mask;
    int mc = fs->mctx[j];

    int va = fs->pbA[j] >= 0, vb = fs->pbB[j] >= 0;
    uint32_t agA = va && p->match_agree > 7 ? 7u : (va ? (uint32_t)p->match_agree : 0u);
    uint32_t agB = vb && p->match_agree_s > 7 ? 7u : (vb ? (uint32_t)p->match_agree_s : 0u);
    uint64_t lbA = va ? len_bucket(p->match_len) : 0;
    uint64_t lbB = vb ? len_bucket(p->match_len_s) : 0;
    uint64_t key[3] = {
        ((uint64_t)j << 8) | prefix,
        ((uint64_t)j << 9) | (agA << 6) | (lbA << 1) | (uint64_t)(va ? fs->pbA[j] : 0),
        ((uint64_t)j << 9) | (agB << 6) | (lbB << 1) | (uint64_t)(vb ? fs->pbB[j] : 0)
    };
    int64_t acc = fs->acc0[j];
    for (int t = 0; t < 3; t++) {
        int m = t + 2, k = ECHO_NENTRY + m;
        if (dm & (1u << k)) { fs->p12[j][k] = 2048; fs->st[j][k] = 0; continue; }
        size_t idx = ftable_slot(&p->ft[m], key[t]);
        fs->fidx[j][m] = idx;
        uint32_t v = ftable_prob(&p->ft[m], idx);
        fs->p12[j][k] = (uint16_t)v;
        fs->st[j][k] = echo_stretch_lut[v];
        acc += (int64_t)p->w[mc][k] * fs->st[j][k];
    }

    acc >>= 16;
    if (acc > 2047) acc = 2047;
    if (acc < -2047) acc = -2047;
    int pr = echo_squash_lut[(int)acc + ECHO_LUT_OFFSET];
    if (pr < 1) pr = 1;
    if (pr > 4094) pr = 4094;
    fs->p_mix[j] = (uint16_t)pr;

    int c1 = ((p->prev[0] >> ECHO_APM1_SHIFT) << 3) | j;
    int q = apm_pp(&p->apm1, c1, pr, &fs->a1i[j], &fs->a1w[j]);
    fs->a1c[j] = c1;
    pr = (pr + 3 * q) >> 2;
    int c2 = ((fs->mctx[j] & 3) << 3) | j;
    q = apm_pp(&p->apm2, c2, pr, &fs->a2i[j], &fs->a2w[j]);
    fs->a2c[j] = c2;
    pr = (pr + 3 * q) >> 2;
    if (pr < 1) pr = 1;
    if (pr > 4094) pr = 4094;
    fs->p_int[j] = (uint16_t)((pr << 4) | (pr >> 8));
    return fs->p_int[j];
}

static inline void fast_update_bit(EchoPredictor *p, FastByteState *fs,
                                   int j, int x) {
    uint32_t dm = p->drop_mask;
    for (int k = 0; k < ECHO_NENTRY; k++) {
        if (dm & (1u << k)) continue;
        EchoEntry *e = fs->ep[k];
        uint32_t n = e->n[j];
        int32_t pv = e->p[j];
        int32_t target = x ? 4095 : 0;
        pv += ((target - pv) * (int32_t)echo_rate_lut[n]) >> 16;
        if (pv < 0) pv = 0;
        if (pv > 4095) pv = 4095;
        e->p[j] = (uint16_t)pv;
        if (n < ECHO_ECOUNT_LIMIT) e->n[j] = (uint8_t)(n + 1);
    }
    for (int m = 0; m < ECHO_NFLAT; m++)
        if (!(dm & (1u << (ECHO_NENTRY + m))))
            ftable_update(&p->ft[m], fs->fidx[j][m], x);

    if (p->match_valid && p->match_agree == j && fs->pbA[j] == x) p->match_agree++;
    if (p->match_valid_s && p->match_agree_s == j && fs->pbB[j] == x) p->match_agree_s++;

    int32_t err = (x << 12) - (int32_t)fs->p_mix[j];
    int mc = fs->mctx[j];
    int32_t *w = p->w[mc];
    for (int k = 0; k < ECHO_NMODELS; k++) {
        if (dm & (1u << k)) continue;
        int64_t d = ((int64_t)err * fs->st[j][k]) >> ECHO_MIX_SHIFT;
        int32_t v = w[k] + (int32_t)d;
        if (v > ECHO_WCLAMP) v = ECHO_WCLAMP;
        if (v < -ECHO_WCLAMP) v = -ECHO_WCLAMP;
        w[k] = v;
    }
    int64_t db = ((int64_t)err * 256) >> (ECHO_MIX_SHIFT + 2);
    int32_t v = w[ECHO_NMODELS] + (int32_t)db;
    if (v > ECHO_WCLAMP) v = ECHO_WCLAMP;
    if (v < -ECHO_WCLAMP) v = -ECHO_WCLAMP;
    w[ECHO_NMODELS] = v;

    apm_update(&p->apm1, fs->a1c[j], fs->a1i[j], fs->a1w[j], x);
    apm_update(&p->apm2, fs->a2c[j], fs->a2i[j], fs->a2w[j], x);
}

static void encode_byte(EchoEncoder *e, EchoPredictor *p, uint8_t b) {
    FastByteState fs;
    fast_begin_byte(p, &fs);
    uint8_t cur = 0;
    for (int j = 0; j < 8; j++) {
        int x = (b >> (7 - j)) & 1;
        echo_enc_bit(e, fast_prob(p, &fs, j, cur), x);
        fast_update_bit(p, &fs, j, x);
        cur = (uint8_t)((cur << 1) | x);
    }
    echo_predictor_push_byte(p, b);
}

static uint8_t decode_byte(EchoDecoder *d, EchoPredictor *p) {
    FastByteState fs;
    fast_begin_byte(p, &fs);
    uint8_t cur = 0, out = 0;
    for (int j = 0; j < 8; j++) {
        int x = echo_dec_bit(d, fast_prob(p, &fs, j, cur));
        fast_update_bit(p, &fs, j, x);
        cur = (uint8_t)((cur << 1) | x);
        out = (uint8_t)((out << 1) | x);
    }
    echo_predictor_push_byte(p, out);
    return out;
}

uint8_t *echo_encode(const uint8_t *in, size_t inlen, size_t *outlen,
                     EchoPredictor *p) {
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

uint8_t *echo_decode(const uint8_t *in, size_t inlen, size_t *outlen,
                     EchoPredictor *p, size_t expected_len) {
    EchoDecoder d;
    echo_dec_init(&d, in, inlen);
    uint8_t *out = malloc(expected_len ? expected_len : 1);
    if (!out) abort();
    for (size_t i = 0; i < expected_len; i++) out[i] = decode_byte(&d, p);
    echo_dec_free(&d);
    *outlen = expected_len;
    return out;
}
