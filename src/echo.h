#ifndef ECHO_H
#define ECHO_H

#include <stddef.h>
#include <stdint.h>

/* ------------------------------------------------------------------ */
/* Model configuration                                                 */
/* ------------------------------------------------------------------ */

/* Byte-context models store all 8 bit-position counters for a context in
 * one 32-byte entry, so a whole byte costs a single cache line. */
#define ECHO_NENTRY 13
/* Per-bit models (order 0/1, prefix, match) are tiny and stay in L1. */
#define ECHO_NFLAT 5
#define ECHO_NMODELS (ECHO_NENTRY + ECHO_NFLAT)

/* Mixer context: (prev-byte class, position mod 4, bit position, match
 * length state). ARM64 instructions are 4-byte aligned. */
#ifndef ECHO_MIXCTX
#define ECHO_MIXCTX 256
#endif
#ifndef ECHO_MIX_SHIFT
#define ECHO_MIX_SHIFT 11
#endif
/* Extra mixer context selector for 64/128-context text builds:
 * 0 = position, 1 = zero/nonzero previous byte, 2 = match agreement. */
#ifndef ECHO_MIX_LAYOUT
#define ECHO_MIX_LAYOUT 0
#endif
#ifndef ECHO_WCLAMP
#define ECHO_WCLAMP (1 << 20)
#endif

#ifndef ECHO_DROP
#define ECHO_DROP 0u
#endif
#ifndef ECHO_HIBITS
#define ECHO_HIBITS 15
#endif
/* High-order models see sparse contexts; a smaller table is cheaper. */
#ifndef ECHO_HIBITS_HI
#define ECHO_HIBITS_HI 11
#endif
/* Zero-run model table size; run_zero has 16 distinct values.  A 1-entry
 * table (0) makes every run-length change reset the counters. */
#ifndef ECHO_RUN_BITS
#define ECHO_RUN_BITS 4
#endif
/* Entry-table index bits to use from the 64-bit context hash.  0 is the
 * historical low-bits form; shifting selects better-mixed upper bits. */
#ifndef ECHO_ET_IDX_SHIFT
#define ECHO_ET_IDX_SHIFT 44
#endif
/* Use the top N bits of the context hash for an N-bit entry table. */
#ifndef ECHO_ET_IDX_TOP
#define ECHO_ET_IDX_TOP 0
#endif
/* Fold lower hash bits into the table index: 1 = XOR with bits 32+,
 * 2 = XOR with the next N bits below the selected slice. */
#ifndef ECHO_ET_IDX_FOLD
#define ECHO_ET_IDX_FOLD 0
#endif
/* Second APM stage: 0 = match state (32 of 64 contexts), 1 = plus zero /
 * nonzero previous byte, 2 = plus high bit of previous byte, 3 = plus
 * control/space class.  All four fit the allocated 64 rows. */
#ifndef ECHO_APM2_CTX
#define ECHO_APM2_CTX 2
#endif
/* First APM stage layout at the same 2048 rows: 0 = 7 bits of previous
 * byte + position low bit, 1 = all 8 previous-byte bits (no position),
 * 2 = 6 previous-byte bits + 2 position bits. */
#ifndef ECHO_APM1_CTX
#define ECHO_APM1_CTX 2
#endif
/* Per-stage adaptation rates. */
#ifndef ECHO_APM1_RATE
#define ECHO_APM1_RATE 11
#endif
#ifndef ECHO_APM2_RATE
#define ECHO_APM2_RATE 11
#endif
/* Optional third APM stage keyed by match agreement.  Blend 0 disables it. */
#ifndef ECHO_APM3_BLEND
#define ECHO_APM3_BLEND 0
#endif
#ifndef ECHO_APM3_RATE
#define ECHO_APM3_RATE 10
#endif
#ifndef ECHO_APM3_CTX
#define ECHO_APM3_CTX 0
#endif
#ifndef ECHO_APM3_ROWS
#define ECHO_APM3_ROWS 256
#endif

/* Flat counter layout: 22-bit probability | 10-bit observation count. */
#define ECHO_COUNT_BITS 10
#define ECHO_COUNT_MAX 1023u
#ifndef ECHO_COUNT_LIMIT
#define ECHO_COUNT_LIMIT 64u
#endif
#ifndef ECHO_ECOUNT_LIMIT
#define ECHO_ECOUNT_LIMIT 12
#endif
#ifndef ECHO_FRESH_P
#define ECHO_FRESH_P 2048
#endif
#define ECHO_P_INIT (((uint32_t)ECHO_FRESH_P << 20))
#define ECHO_P_MAX 4194303u

#define ECHO_PROB_MIN 4u
#define ECHO_PROB_MAX 4092u

#ifndef ECHO_MATCH_MARGIN
#define ECHO_MATCH_MARGIN 2
#endif
#ifndef ECHO_MATCH_CANDS
#define ECHO_MATCH_CANDS 3
#endif
#ifndef ECHO_MATCH_VMAX
#define ECHO_MATCH_VMAX 64
#endif
#ifndef ECHO_MATCH_BITS
#define ECHO_MATCH_BITS 16
#endif
#define ECHO_MATCH_SIZE (1u << ECHO_MATCH_BITS)
/* Match tables start at ECHO_MATCH_BITS and grow to ECHO_MATCH_BITS_BIG
 * once the input history reaches ECHO_MATCH_GATE bytes.  Inputs smaller
 * than the gate never allocate or touch the big tables, so their output
 * and RSS are exactly the shipped ones.  Both the encoder and the decoder
 * derive the switch from the history they have already seen, so no wire
 * format change is needed. */
#ifndef ECHO_MATCH_BITS_BIG
#define ECHO_MATCH_BITS_BIG 18
#endif
#ifndef ECHO_MATCH_GATE
#define ECHO_MATCH_GATE (1u << 22)   /* 4 MiB */
#endif
#define ECHO_MATCH_SIZE_BIG (1u << ECHO_MATCH_BITS_BIG)
#ifndef ECHO_HIST_MAX
#define ECHO_HIST_MAX (1u << 26)   /* 64 MB history cap */
#endif

#define ECHO_LUT_SIZE 4096
#define ECHO_LUT_OFFSET 2048
#define ECHO_APM_KNOTS 33
#ifndef ECHO_APM1_SHIFT
#define ECHO_APM1_SHIFT 1
#endif
/* Row counts.  Enlarged layouts override these. */
#ifndef ECHO_APM1_ROWS
#define ECHO_APM1_ROWS (4096 >> ECHO_APM1_SHIFT)
#endif
#ifndef ECHO_APM2_ROWS
#define ECHO_APM2_ROWS 64
#endif
#ifndef ECHO_APM_SHIFT
#define ECHO_APM_SHIFT 11
#endif
/* APM blend weights (out of 4): p = (p*(4-w) + q*w) / 4.  The default
 * pair is tuned for the full predictor; the text build overrides stage 1. */
#ifndef ECHO_APM_BLEND1
#define ECHO_APM_BLEND1 2
#endif
#ifndef ECHO_APM_BLEND2
#define ECHO_APM_BLEND2 1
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
/* Binary-tuned CM profile (opt-in, wire id 25): the MAX model set with
 * M_SPARSE/M_WORD/M_RUN switched to alignment-aware binary contexts
 * (stride-2 sparse, 16-bit word, general run length) and a wider run
 * table.  Auto only selects it when it beats the current best encoding. */
#define ECHO_PROFILE_BIN  25u
/* Long-range text profile (opt-in, wire id 30): the text-tuned CM with
 * larger match tables grown earlier, a longer rolling history and full
 * candidate verification.  The payload is one of two sub-encodings chosen
 * by the encoder and carried in the header's lanes field (1 = long CM,
 * 2 = PPM-lite), so it never loses to the current auto choice on prose. */
#define ECHO_PROFILE_LONG 30u
/* Fixed-column record profile (opt-in, wire id 31): for line-oriented
 * fixed-width records (Silesia nci).  M_POS4/M_SPARSE/M_WORD/M_RUN/M_IND
 * are re-keyed to (previous line length, column, previous lines'
 * same-column bytes) instead of their generic text contexts.  Everything
 * else is the MAX model set.  Existing profiles never set nci_mode, so
 * their contexts (and output) are unchanged. */
#define ECHO_PROFILE_NCI  31u
/* Fast record profile (opt-in, wire id 55, compact header only): the FAST
 * model set with the NCI column context on M_SPARSE, a field-aligned
 * previous-line context on M_IND, the column-class mixer/APM context and
 * a bounded sparse map (8,192 entries for M_SPARSE/M_IND).  Built for
 * small-message sessions and line-oriented records; existing profiles
 * never set rec_mode, so their contexts (and output) are unchanged. */
#define ECHO_PROFILE_FASTREC 55u
/* Fast record profile v2 (opt-in, wire id 56, compact header only): the
 * fastrec model set plus a same-key residual transform.  Lines are keyed
 * by their first two fields; for fields after the key, a digit position
 * where the same-key previous line has a digit is mapped through a
 * length-preserving involution (digit -> residual byte 0x80..0x89,
 * residual-range byte -> digit), so random-walk numeric fields code as
 * stationary residuals.  The transform is a bijection on all 256 bytes
 * (exact roundtrip for any input); cache misses and fields 0/1 are
 * byte-identical to profile 55.  Existing profiles never set rec_mode=3,
 * so their contexts (and output) are unchanged. */
#define ECHO_PROFILE_FASTREC2 56u
/* PPM v2 (opt-in, wire id 32, compact header only): the PPM model with
 * update exclusion (only contexts at or above the coding order learn)
 * and a lower rescale threshold.  Lanes 1 keeps the shipped PPM memory
 * footprint, lanes 2 selects a 2^21-entry table and 16 MB pool. */
#define ECHO_PROFILE_PPMV2 32u
/* Size-gated NCI (opt-in, wire id 33, compact header only): the NCI
 * contexts with the entry-table scale derived from the declared original
 * size instead of the fixed +ECHO_NCI_SCALE, so small inputs do not pay
 * the NCI memory.  The frame header carries the original size, so the
 * encoder and the decoder derive the same table geometry. */
#define ECHO_PROFILE_NCI_SG 33u
/* Prism structured-data transform (opt-in, wire id 35, compact header
 * only): CSV / key=value log / JSONL records are parsed into a columnar
 * PZ2 stream (skeleton + typed columns) and coded by the NCI_SG backend.
 * The transform is reversible; the decoder inverts the PZ2 stream after
 * decoding the backend payload. */
#define ECHO_PROFILE_PRISM 35u
/* Fixed-width lane delta (opt-in, wire id 36, compact header only): samples
 * the input for a fixed sample width w in {2,4,8} and lane count L, computes
 * per-lane zigzag-varint deltas (order 1 or 2, optional byte-plane transpose
 * for uniform varint lengths), and codes the lane-major transformed stream
 * with the MAX or text-tuned CM predictor.  The payload carries the transform
 * config so old streams are untouched; auto admits it strict-< only. */
#define ECHO_PROFILE_FWDELTA 36u
/* nci-profile table growth: the column/record-grammar contexts are opt-in,
 * so the profile pays for ECHO_NCI_SCALE extra entry-table bits on top of
 * the shipped size-gated geometry (see echo_predictor_set_profile). */
#define ECHO_NCI_SCALE 4
/* Long-profile model knobs: 2^21 match entries (4 tables x 8 MB), grown
 * at 1 MiB of history instead of 4 MiB, 255-byte candidate verification
 * and a 128 MB rolling history (the shipped cap is 64 MB). */
#define ECHO_LONG_MATCH_BITS 21
#define ECHO_LONG_MATCH_GATE (1u << 20)
#define ECHO_LONG_MATCH_VMAX 255
#define ECHO_LONG_HIST_MAX ((size_t)2 * ECHO_HIST_MAX)
/* PPM pool for the long profile's PPM candidate.  Still not saturated at
 * 128 MiB: the pool fills at ~229 MB of input at 64 MiB and ~450 MB here.
 * 1 GB enwik9: 202,611,221 B vs 204,612,390 at 64 MiB and 213,721,214 for
 * zstd -22. */
#define ECHO_LONG_PPM_POOL_MB 128
/* Context slots for the long profile's PPM candidate: hashbits 22 adds
 * -1.2..-1.4% over 20 at the same pool (the table grows 16 -> 64 MB). */
#define ECHO_LONG_PPM_HASHBITS 22

/* Wire profile id registry (the 5-bit frame header covers 0..31;
 * profile 32+ rides the compact container, whose profile field is a
 * full byte):
 *   0 max      1 fast     2 lite     3 numeric  4 raw      5 auto
 *   6 byte     7 lz       8 autofast 9 lzs     10 o5      11 lzsf
 *  12 text    13 adlz    14 fastx   15 inl    16 turbo   17 delta
 *  18 varint  19 local   20 small   21 zfast  22 block   23 zfblk
 *  24 zf4     25 bin     26 stride  27 bcj    28 zfca    29 ppm
 *  30 long    31 nci (opt-in fixed-column record profile)
 *  32 ppmv2 (PPM with update exclusion; compact header only)
 *  33 nci_sg (NCI with size-gated tables; compact header only)
 *  34 neural (text CM + node x prev-nibble APM2 SSE; compact header only)
 *  35 prism (structured-data transform + NCI_SG backend; compact only)
 *  36 fwdelta (fixed-width lane delta + MAX/TEXT; compact header only)
 *  49 fppm (fast PPM / LZ77+matched-literal codec; compact header only)
 *  55 fastrec (FAST + record contexts; compact header only)
 *  56 fastrec2 (fastrec + same-key residual transform; compact only)
 * The 5-bit 8-byte header is full; profiles 32+ always use the compact
 * container.  Keep this table current. */

/* Model indices for drop masks. */
#define ECHO_M_RUN     (1u << 12)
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
#define ECHO_M_O0      (1u << 13)
#define ECHO_M_O1      (1u << 14)
#define ECHO_M_PREFIX  (1u << 15)
#define ECHO_M_MATCH_A (1u << 16)
#define ECHO_M_MATCH_B (1u << 17)

#define ECHO_DROP_FAST  (ECHO_M_O5 | ECHO_M_O6 | ECHO_M_O7 | ECHO_M_O8 | \
                         ECHO_M_O10 | ECHO_M_POS4)
#define ECHO_DROP_LITE  (ECHO_DROP_FAST | ECHO_M_O4 | ECHO_M_WORD | \
                         ECHO_M_O1 | ECHO_M_PREFIX | ECHO_M_MATCH_B)

/* ------------------------------------------------------------------ */
/* Types                                                               */
/* ------------------------------------------------------------------ */

#ifndef ECHO_ST32
#define ECHO_ST32 1
#endif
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
    /* Runtime table geometry: bits = log2(entries), shift = 64 - bits
     * and shift2 = 64 - 2*bits are precomputed for the hash-slice index
     * forms (ECHO_ET_IDX_TOP).  Defaults come from entry_bits[]; a
     * size-gated policy may raise bits before the first byte is coded. */
    uint8_t bits;
    uint8_t shift;
    uint8_t shift2;
    /* Sparse mode (cap>0): probing hashmap of touched slots in map
     * (EchoSparseEntry, echo.c); e is NULL.  Semantics identical to
     * the dense array (same idx/fingerprint reset). */
    void *map;
    uint32_t cap;
    uint32_t nused;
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
    uint8_t *init;    /* row-initialised bitmap (lazy small-input mode) */
    int nctx;
    int lazy;
} EchoApm;

typedef struct {
    EchoEntry *eptr[ECHO_NENTRY];
    size_t fidx[ECHO_NFLAT];
    EchoSlot *fsl[ECHO_NFLAT];    /* cached flat slots (predict->update) */
    uint16_t p12[ECHO_NMODELS];
    uint16_t p_mix12;
    uint16_t p_int;
#if ECHO_ST32
    int32_t st[ECHO_NMODELS];
#else
    int16_t st[ECHO_NMODELS];
#endif
    int a1_w, a2_w, a3_w;
    const uint16_t *a1_row, *a2_row, *a3_row;
    int mix_ctx, mstate;
    int mctx_b, c1_b, c2_b;         /* per-byte context bases */
    int32_t *wrow;                 /* mixer weight row (predict -> update) */
    const uint16_t *a1_t, *a2_t;    /* per-byte APM row bases (ctx_base*33) */
    uint32_t pos3;                 /* per-byte p->pos & 3 (begin_byte) */
    uint32_t ml;                     /* per-byte match length (begin_byte) */
    uint8_t cls;                     /* per-byte prev-byte class */
    uint8_t mbA, mbB, mvA, mvB;       /* per-byte match cache (begin_byte) */
    uint32_t lbA, lbB;
} EchoBitState;

typedef struct {
    EchoEntryTable et[ECHO_NENTRY];
    EchoFlatTable ft[ECHO_NFLAT];
    int32_t w[ECHO_MIXCTX][ECHO_NMODELS + 1];   /* +1 bias input */
    uint8_t prev[32];   /* 16 live bytes; the NEON prev move stores 16 at +1 */
    uint64_t hist8;
    uint64_t ctx_h[ECHO_NENTRY];   /* per-byte context hashes */
    /* Entry-table indices for the next byte, computed by push_byte's
     * prefetch loop and reused by the next begin_byte (table geometry is
     * frozen once coding starts, so they cannot go stale mid-stream). */
    size_t next_idx[ECHO_NENTRY];

    /* LZ match models */
    uint8_t *hist;
    size_t hist_len, hist_cap;
    uint32_t *match_tab;
    uint32_t *match_tab2;
    uint32_t *match_tab3;
    uint32_t match_pos;
    uint32_t match_len;
    int match_valid;
    int match_agree;

    uint32_t *match_tab_s;
    uint32_t match_mask;    /* current match-table mask (grows at the gate) */
    int match_bits;         /* current match-table bits */
    /* Long-range profile knobs.  Defaults are the shipped constants, so
     * every existing profile is byte-identical by construction. */
    uint32_t match_target_bits;  /* table bits to grow to (default 18) */
    uint32_t match_gate;         /* history length that triggers growth */
    uint32_t match_vmax;         /* candidate verification cap */
    size_t hist_max;             /* rolling history cap (default 64 MB) */
    /* Sparse match tables (nonzero cap[t] = probing map in match_map[t];
     * indices 0..3 = match_tab, match_tab2, match_tab3, match_tab_s). */
    void *match_map[4];
    uint32_t match_cap[4];
    uint32_t match_nused[4];
    uint32_t match_pos_s;
    uint32_t match_len_s;
    int match_valid_s;
    int match_agree_s;

    /* Zero-run length before the next byte (capped at 15). */
    uint32_t run_zero;

    uint64_t word_hash;
    uint32_t pos;
    uint8_t *ind_tab;      /* order-2 context -> last byte that followed */
    uint32_t *ind_map;     /* sparse order-2 map for tiny inputs (key<<9 | val+1) */
    uint32_t ind_cap;
    uint32_t ind_nused;
    uint8_t ind_pred;
    uint8_t sparse_any;   /* any entry table in sparse mode (begin_byte dispatch) */
    uint8_t bin_mode;     /* binary profile: alignment-aware contexts */
    /* nci profile: fixed-column record state.  nci_col is the column of
     * the next byte; nci_cur/nci_prev/nci_prev2 hold the current and the
     * two previous lines (nci_prev_len / nci_prev2_len bytes valid). */
    uint8_t nci_mode;
    uint8_t nci_sg;      /* NCI profile whose table scale is size-gated */
    uint32_t nci_col, nci_prev_len, nci_prev2_len;
    uint8_t nci_cur[512], nci_prev[512], nci_prev2[512];
    /* fastrec profile: field-aligned record state.  rec_field is the
     * separator index within the current line, rec_fpos the position
     * inside that field; rec_cur/rec_prev hold the current and previous
     * lines and rec_fstart/rec_flen their field bounds. */
    uint8_t rec_mode;
    uint32_t sparse_cap;   /* max sparse entries for M_SPARSE/M_IND (0 = none) */
    /* fastrec2 (profile 56): same-key residual transform state.  rec_cache
     * is the previous original line per key (allocated lazily by
     * set_profile; NULL for every other profile); x_* tracks the current
     * line's original bytes, field bounds and key slot. */
    void *rec_cache;
    const uint8_t *x_pline;   /* previous-line field bytes for the current field */
    uint16_t x_plen;
    uint32_t x_fpos, x_keybase;
    uint8_t x_hit, x_slot, x_prev_hit, x_flat;
    uint8_t x_orig[256];
    uint16_t x_orig_len;
    uint16_t x_fstart[32], x_flen[32], x_nf;
    uint64_t x_key;
    uint16_t rec_field, rec_fpos, rec_cur_len, rec_prev_len, rec_nf, rec_pnf;
    uint8_t rec_cur[256], rec_prev[256];
    uint16_t rec_fstart[32], rec_flen[32], rec_pfstart[32], rec_pflen[32];

    EchoApm apm1;
    EchoApm apm2;
    EchoApm apm3;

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
extern int32_t echo_stretch_clut[ECHO_LUT_SIZE];
extern uint16_t echo_squash_lut[2 * ECHO_LUT_OFFSET];
extern uint16_t echo_rate_lut[ECHO_COUNT_MAX + 1];

void echo_init_tables(void);

void echo_predictor_init(EchoPredictor *p);
/* Same fresh state as echo_predictor_init followed by the first-message
 * sparse conversion when hint <= ECHO_SPARSE_MAX, without allocating the
 * dense tables only to free them.  Byte-identical output; used by the
 * session layer to defer predictor setup until the first message length
 * is known. */
void echo_predictor_init_hint(EchoPredictor *p, size_t hint);
void echo_predictor_free(EchoPredictor *p);
/* Size-gated entry-table scaling: enlarge the byte-context entry tables
 * for an input of inlen bytes.  Must be called before the first byte is
 * coded (p->pos == 0); a no-op below the configured threshold, so small
 * inputs keep the default tables and byte-identical output.  Encode and
 * decode must call it with the same length (inlen == expected_len).
 * Match tables are untouched: their growth gate is separate. */
void echo_predictor_scale_tables(EchoPredictor *p, size_t inlen);
/* Reset a live predictor to fresh-init state, reusing its table
 * allocations (chk-zero dense tables / fresh sparse maps, APM and
 * flat re-init in place).  State is identical to a fresh
 * echo_predictor_init; the caller re-applies any runtime profile
 * mask afterwards, exactly as after init. */
void echo_predictor_reset(EchoPredictor *p);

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
uint16_t echo_predictor_predict(EchoPredictor *p, int j, uint8_t byte_so_far, int32_t *pmix_out, uint32_t dm);
/* Phase 2: feed the actual bit (j = bit index 0..7). */
void echo_predictor_update(EchoPredictor *p, int j, int x, int32_t pmix, uint32_t dm);
/* Phase 2b: after the 8th update, commit the byte to the entry models. */
void echo_predictor_end_byte(EchoPredictor *p, uint8_t b);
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
/* Bounded encode for candidate trials: identical output to echo_encode
 * when the coded size stays within limit; returns NULL (freeing the
 * partial stream) as soon as the coded length exceeds limit.  The coded
 * length grows monotonically, so an aborted trial provably cannot win. */
uint8_t *echo_encode_limit(const uint8_t *in, size_t inlen, size_t *outlen,
                           EchoPredictor *p, size_t limit);
/* Continuation encode: encode a prefix without flushing, keep the
 * encoder+predictor state alive, then finish the remaining suffix.
 * The finished stream is byte-identical to echo_encode over the
 * concatenated input.  *prefix_len is the exact flushed length of
 * the prefix alone.  The predictor stays caller-owned. */
typedef struct {
    EchoEncoder enc;
    EchoPredictor *pred;
} EchoEncCont;
EchoEncCont *echo_encode_cont_begin(const uint8_t *in, size_t n, size_t total,
                                    EchoPredictor *p, size_t *prefix_len);
uint8_t *echo_encode_cont_finish(EchoEncCont *c, const uint8_t *in, size_t n,
                                 size_t *outlen, size_t limit);
void echo_encode_cont_abandon(EchoEncCont *c);
uint8_t *echo_decode(const uint8_t *in, size_t inlen, size_t *outlen,
                     EchoPredictor *p, size_t expected_len);

#endif
