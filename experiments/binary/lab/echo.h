#ifndef ECHO_H
#define ECHO_H

#include <stddef.h>
#include <stdint.h>

/* ------------------------------------------------------------------ */
/* Model configuration                                                 */
/* ------------------------------------------------------------------ */

/* Byte-context models store all 8 bit-position counters for a context in
 * one 32-byte entry, so a whole byte costs a single cache line. */
#define ECHO_NENTRY 15
/* Per-bit models (order 0/1, prefix, match) are tiny and stay in L1. */
#define ECHO_NFLAT 5
#define ECHO_NMODELS (ECHO_NENTRY + ECHO_NFLAT)

#ifndef ECHO_MIXCTX
#define ECHO_MIXCTX 32
#endif
#ifndef ECHO_CLS_BITS
#define ECHO_CLS_BITS 0
#endif
#ifndef ECHO_POS_BITS
#define ECHO_POS_BITS 0
#endif
#ifndef ECHO_MATCH_DIST
#define ECHO_MATCH_DIST 0
#endif
#ifndef ECHO_MSTATE_BITS
#define ECHO_MSTATE_BITS 2
#endif
#undef ECHO_MIXCTX
#define ECHO_MIXCTX (32 * (1 << ECHO_CLS_BITS) * (1 << ECHO_POS_BITS) * (1 << (ECHO_MSTATE_BITS - 2)))
#ifndef ECHO_APM1_POS
#define ECHO_APM1_POS 0
#endif
#ifndef ECHO_APM2_POS
#define ECHO_APM2_POS 0
#endif
#ifndef ECHO_MIX_SHIFT
#define ECHO_MIX_SHIFT 12
#endif
#ifndef ECHO_WCLAMP
#define ECHO_WCLAMP (1 << 20)
#endif

#ifndef ECHO_CHAIN_SEARCH
#define ECHO_CHAIN_SEARCH 0
#endif
#ifndef ECHO_CHAIN_CANDS
#define ECHO_CHAIN_CANDS 16
#endif
#ifndef ECHO_CHAIN_VMAX
#define ECHO_CHAIN_VMAX 128
#endif
#ifndef ECHO_USE_REP
#define ECHO_USE_REP 1
#endif
#ifndef ECHO_EXTRA_MODELS
#define ECHO_EXTRA_MODELS 1
#endif
#ifndef ECHO_DROP
#define ECHO_DROP ( ((ECHO_EXTRA_MODELS & 1) ? 0u : ECHO_M_RUN) | \
                    ((ECHO_EXTRA_MODELS & 2) ? 0u : ECHO_M_RLE) | \
                    ((ECHO_EXTRA_MODELS & 4) ? 0u : ECHO_M_ALIGN) )
#endif
#ifndef ECHO_RUN_BITS
#define ECHO_RUN_BITS 11
#endif
#ifndef ECHO_RLE_BITS
#define ECHO_RLE_BITS 16
#endif
#ifndef ECHO_ALIGN_BITS
#define ECHO_ALIGN_BITS 16
#endif
#ifndef ECHO_HIBITS
#define ECHO_HIBITS 16
#endif
/* High-order models see sparse contexts; a smaller table is cheaper. */
#ifndef ECHO_HIBITS_HI
#define ECHO_HIBITS_HI 11
#endif

/* Flat counter layout: 22-bit probability | 10-bit observation count. */
#define ECHO_COUNT_BITS 10
#define ECHO_COUNT_MAX 1023u
#ifndef ECHO_COUNT_LIMIT
#define ECHO_COUNT_LIMIT 1023u
#endif
#ifndef ECHO_ECOUNT_LIMIT
#define ECHO_ECOUNT_LIMIT 12
#endif
#define ECHO_P_INIT (((uint32_t)1 << 21) << 10)
#define ECHO_P_MAX 4194303u

#define ECHO_PROB_MIN 4u
#define ECHO_PROB_MAX 4092u

#ifndef ECHO_MATCH_MARGIN
#define ECHO_MATCH_MARGIN 0
#endif
#ifndef ECHO_MATCH_CANDS
#define ECHO_MATCH_CANDS 4
#endif
#ifndef ECHO_MATCH_VMAX
#define ECHO_MATCH_VMAX 64
#endif
#define ECHO_MATCH_BITS 19
#define ECHO_MATCH_SIZE (1u << ECHO_MATCH_BITS)
#define ECHO_HIST_MAX (1u << 26)   /* 64 MB history cap */

#define ECHO_LUT_SIZE 4096
#define ECHO_LUT_OFFSET 2048
#define ECHO_APM_KNOTS 33
#ifndef ECHO_APM1_SHIFT
#define ECHO_APM1_SHIFT 0
#endif
#ifndef ECHO_APM_SHIFT
#define ECHO_APM_SHIFT 11
#endif

/* ------------------------------------------------------------------ */
/* Runtime profiles                                                    */
/* ------------------------------------------------------------------ */

/* Profiles are selected at session start and agreed by both endpoints.
 * They only disable models; the probability arithmetic is unchanged, so a
 * profile switch never affects determinism. */
#define ECHO_PROFILE_MAX  0u   /* all 17 models — best ratio              */
#define ECHO_PROFILE_FAST 1u   /* drop O5..O10, POS4 — ~25% faster         */
#define ECHO_PROFILE_LITE 2u   /* minimal model set — MCU / very slow CPU  */

/* Model indices for drop masks. */
#define ECHO_M_O2      (1u << 0)
#define ECHO_M_O3      (1u << 1)
#define ECHO_M_O4      (1u << 2)
#define ECHO_M_O5      (1u << 3)
#define ECHO_M_O6      (1u << 4)
#define ECHO_M_O7      (1u << 5)
#define ECHO_M_O8      (1u << 6)
#define ECHO_M_O10     (1u << 7)
#define ECHO_M_WORD    (1u << 8)
#define ECHO_M_SPARSE  (1u << 9)
#define ECHO_M_IND     (1u << 10)
#define ECHO_M_POS4    (1u << 11)
#define ECHO_M_RUN     (1u << 12)
#define ECHO_M_RLE     (1u << 13)
#define ECHO_M_ALIGN   (1u << 14)
#define ECHO_M_O0      (1u << 15)
#define ECHO_M_O1      (1u << 16)
#define ECHO_M_PREFIX  (1u << 17)
#define ECHO_M_MATCH_A (1u << 18)
#define ECHO_M_MATCH_B (1u << 19)

#define ECHO_DROP_FAST  (ECHO_M_O5 | ECHO_M_O6 | ECHO_M_O7 | ECHO_M_O8 | \
                         ECHO_M_O10 | ECHO_M_POS4)
#define ECHO_DROP_LITE  (ECHO_DROP_FAST | ECHO_M_O4 | ECHO_M_WORD | \
                         ECHO_M_O1 | ECHO_M_PREFIX | ECHO_M_MATCH_B)

/* ------------------------------------------------------------------ */
/* Types                                                               */
/* ------------------------------------------------------------------ */

/* One byte-context: independent counter per bit position. */
typedef struct {
    uint16_t p[8];    /* 12-bit probability of bit == 1 */
    uint8_t n[8];     /* observation count */
    uint32_t chk;     /* context fingerprint */
    uint32_t pad;
} EchoEntry;

typedef struct {
    EchoEntry *e;
    uint32_t mask;
} EchoEntryTable;

/* Flat table for per-bit contexts. */
typedef struct {
    uint32_t t;       /* (p22 << 10) | count */
    uint32_t chk;     /* context fingerprint */
} EchoSlot;

typedef struct {
    EchoSlot *s;
    uint32_t mask;
} EchoFlatTable;

typedef struct {
    uint16_t *t;      /* nctx * ECHO_APM_KNOTS */
    int nctx;
} EchoApm;

typedef struct {
    EchoEntry *eptr[ECHO_NENTRY];
    size_t fidx[ECHO_NFLAT];
    uint16_t p12[ECHO_NMODELS];
    uint16_t p_mix12;
    uint16_t p_int;
    int16_t st[ECHO_NMODELS];
    int a1_ctx, a1_idx, a1_w;
    int a2_ctx, a2_idx, a2_w;
    int mix_ctx, mstate, bitpos;
} EchoBitState;

typedef struct {
    EchoEntryTable et[ECHO_NENTRY];
    EchoFlatTable ft[ECHO_NFLAT];
    int32_t w[ECHO_MIXCTX][ECHO_NMODELS + 1];   /* +1 bias input */
    uint8_t prev[16];
    uint64_t hist8;
    uint64_t ctx_h[ECHO_NENTRY];   /* per-byte context hashes */

    /* LZ match models */
    uint8_t *hist;
    size_t hist_len, hist_cap;
    uint32_t *match_tab;
    uint32_t *match_tab2;
    uint32_t *match_tab3;
    uint32_t *match_tab4;
    uint32_t match_pos;
    uint32_t match_len;
    int match_valid;
    int match_agree;

    uint32_t *chain_prev;
    size_t chain_cap;
    uint32_t rep[4];
    uint32_t *match_tab_s;
    uint32_t match_pos_s;
    uint32_t match_len_s;
    int match_valid_s;
    int match_agree_s;

    /* run-length contexts for ELF-style padding/zero fields */
    uint32_t run_zero, run_same;
    uint8_t run_byte;

    uint64_t word_hash;
    uint32_t pos;
    uint8_t *ind_tab;      /* order-2 context -> last byte that followed */
    uint8_t ind_pred;

    EchoApm apm1;
    EchoApm apm2;

    /* Runtime profile: active model list (entry models first) and the
     * inverse map. Both endpoints must configure the same mask. */
    uint8_t amap[ECHO_NMODELS];
    uint8_t apos[ECHO_NMODELS];
    int nactive, nactive_entry;
    uint32_t drop_mask;

    /* Rolling digest of every byte pushed into the predictor. Used by the
     * protocol to detect silent decoder divergence. */
    uint64_t stream_digest;

    EchoBitState bs;
} EchoPredictor;

typedef struct {
    uint8_t *data;
    size_t len, cap;
    int bitbuf, nbits;
} EchoBitWriter;

typedef struct {
    const uint8_t *data;
    size_t len, pos;
    int bitbuf, nbits;
} EchoBitReader;

typedef struct {
    uint32_t low, high;
    int pending;
    EchoBitWriter bw;
} EchoEncoder;

typedef struct {
    uint32_t low, high, code;
    int pending;
    EchoBitReader br;
} EchoDecoder;

extern int16_t echo_stretch_lut[ECHO_LUT_SIZE];
extern uint16_t echo_squash_lut[2 * ECHO_LUT_OFFSET];
extern uint16_t echo_rate_lut[ECHO_COUNT_MAX + 1];

void echo_init_tables(void);

void echo_predictor_init(EchoPredictor *p);
void echo_predictor_free(EchoPredictor *p);

/* Select a runtime model profile. Must be called on both endpoints before
 * any byte is coded. Returns 0 on success, -1 for an unknown profile. */
int echo_predictor_set_profile(EchoPredictor *p, unsigned profile);
/* Direct drop-mask control (used by the tuning scripts and tests). */
void echo_predictor_set_mask(EchoPredictor *p, uint32_t drop_mask);
uint32_t echo_predictor_drop_mask(const EchoPredictor *p);
uint64_t echo_predictor_digest(const EchoPredictor *p);

/* Phase 0: resolve the byte-context entries once per byte. */
void echo_predictor_begin_byte(EchoPredictor *p);
/* Phase 1: probability of bit=1 scaled by 65536. */
uint16_t echo_predictor_predict(EchoPredictor *p, int j, uint8_t byte_so_far);
/* Phase 2: feed the actual bit. */
void echo_predictor_update(EchoPredictor *p, int x);
/* Phase 3: after a full byte, advance byte history and match models. */
void echo_predictor_push_byte(EchoPredictor *p, uint8_t b);

void echo_bw_init(EchoBitWriter *bw);
void echo_bw_free(EchoBitWriter *bw);
void echo_bw_bit(EchoBitWriter *bw, int bit);
void echo_bw_align(EchoBitWriter *bw);

void echo_br_init(EchoBitReader *br, const uint8_t *data, size_t len);
int echo_br_bit(EchoBitReader *br);

void echo_enc_init(EchoEncoder *e);
void echo_enc_bit(EchoEncoder *e, uint16_t p1_int, int bit);
void echo_enc_flush(EchoEncoder *e);
void echo_enc_free(EchoEncoder *e);

void echo_dec_init(EchoDecoder *d, const uint8_t *data, size_t len);
int echo_dec_bit(EchoDecoder *d, uint16_t p1_int);
void echo_dec_free(EchoDecoder *d);

uint8_t *echo_encode(const uint8_t *in, size_t inlen, size_t *outlen,
                     EchoPredictor *p);
uint8_t *echo_decode(const uint8_t *in, size_t inlen, size_t *outlen,
                     EchoPredictor *p, size_t expected_len);

#endif
