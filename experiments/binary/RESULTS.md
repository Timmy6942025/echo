# Binary (ARM64 ELF) compression experiments

Goal: beat `zstd -19` on `binary.bin` (300,000 B, truncated AArch64 ELF)
without regressing `telemetry.txt` / `text.txt` by more than 2 %.
All work is confined to this directory; core files were only read/copied.

## Result

**Achieved.** The recommended variant compresses `binary.bin` to **124,350 B**,
i.e. **3,824 B (2.98 %) smaller than zstd -19 (128,174 B)** and 9,177 B
(6.87 %) smaller than the Echo baseline used at task start (133,527 B).
`telemetry.txt` is +0.66 % and `text.txt` +1.79 % versus that baseline
(+0.46 % / +1.03 % versus the concurrently edited core), both inside the
2 % budget. Every round-trip was checked byte-for-byte.

### Final measurement (3 runs each, best time; ARM64 Pi 4B, `-O3 -march=native`)

| codec | corpus | bytes | encode s (CLI) | wall s | round-trip |
|---|---|---:|---:|---:|---|
| core @ task start | binary.bin | 133,527 | 1.951 | 1.968 | byte-exact |
| core @ task start | telemetry.txt | 14,247 | 0.973 | 0.983 | byte-exact |
| core @ task start | text.txt | 42,638 | 2.330 | 2.343 | byte-exact |
| core @ 16:23 (parent's edits) | binary.bin | 134,251 | 1.819 | 1.827 | byte-exact |
| core @ 16:23 | telemetry.txt | 14,276 | 0.886 | 0.900 | byte-exact |
| core @ 16:23 | text.txt | 42,956 | 2.133 | 2.143 | byte-exact |
| **recommended variant** (rebased) | binary.bin | **124,350** | 1.930 | 1.945 | byte-exact |
| recommended variant | telemetry.txt | 14,341 | 0.948 | 0.954 | byte-exact |
| recommended variant | text.txt | 43,400 | 2.298 | 2.307 | byte-exact |
| zstd -19 | binary.bin | 128,174 | 0.388 | 0.388 | byte-exact |
| zstd -19 | telemetry.txt | 24,134 | 0.452 | 0.452 | byte-exact |
| zstd -19 | text.txt | 44,173 | 0.399 | 0.399 | byte-exact |

Encoding the ELF costs ~1.93 s (vs ~1.82 s for the current core and 0.39 s
for zstd -19). The variance between runs on this machine was a few percent;
the byte counts are deterministic.

## Why Echo lost on the ELF

`binary.bin` has Shannon entropy 6.519 bits/B, 47,527 zero bytes in 33,994
runs (longest 56), and 4-byte-aligned AArch64 instructions. Instrumentation
of the original predictor showed its two soft LZ models active on
109,554 / 164,566 bytes (mean match lengths 15.3 / 11.4), so matches were
already being found. Ablation on this file:

| configuration | binary.bin B |
|---|---:|
| both match models disabled | 139,938 |
| 8-byte match model only | 139,534 |
| 4-byte match model only | 134,947 |
| both (original) | 133,527 |

The 4-byte model is the main contributor. The mixer, however, had only
32 contexts (`bit position × 4 match-length states`): all bytes, aligned or
not, shared one set of model weights. That is the actual loss on code:
ARM64 bytes have strong position-mod-4 structure that was averaged away.

Things that did **not** help (measured, all byte-exact round-trips):

| experiment | binary.bin B | note |
|---|---:|---|
| hash-chain search (16 candidates) + LZMA-style repcodes | 134,002 | more, shorter matches; mixer over-trusts spurious short matches |
| hash chain without repcodes | 134,893 | same direction |
| 8 match-length states instead of 4 | 124,752 (with tuned mixer) | worse than 124,569 baseline of that sweep |
| match distance bucket in the flat match key | 124,554 | -15 B binary, +253 B text |
| extra aligned byte-pair entry model | 124,569 | no change |
| extra RLE entry model | 124,568 | -1 B |
| larger 8-byte hash table (`HIBITS=16`) on task-start core | 134,470 | worse |
| longer match verify (128/256 B) | 133,527 | no change |

What helped, in order of impact (sizes on the task-start core):

| change | binary.bin B | telemetry B | text B |
|---|---:|---:|---:|
| baseline | 133,527 | 14,247 | 42,638 |
| mixer context += `pos & 3` (128 ctx) | 126,738 | 14,455 | 43,284 |
| `+= prev byte == 0` (256 ctx) | 126,162 | 14,455 | 43,284 |
| `+= 4-class prev byte` (512 ctx) | 126,001 | 14,485 | 43,542 (over budget) |
| APM1 context += `pos & 1`, 256-ctx mixer | 125,025 | 14,462 | 43,565 |
| mixer learning shift 12 → 11 | 124,578 | 14,264 | 43,441 |
| flat counter limit 1023 → 64 | 124,139 | 14,315 | 43,109 |
| zero-run entry model | 124,569 | 14,219 | 43,392 |
| `MATCH_MARGIN=1`, 256-ctx mixer, counter limit 64 | **123,598** | 14,321 | 43,313 |

The last row is the size-optimal variant on the task-start core (4,576 B
below zstd, text +1.58 %). On the parent's 16:23 core the same idea gives
123,873 B; with `-DECHO_HIBITS=16` it gives 123,604 B (text 43,393). Those
variants leave only 34–97 B of headroom on the 2 % text budget, so the
recommended patch uses the slightly more conservative 256-context mixer
(1-bit previous-byte class) instead of the 512-context version.

## Exact diff of the recommended variant

Against the parent's core snapshot copied at 16:23 (`curbase/`), i.e. the
version with `ECHO_HIBITS=15`, `ECHO_MATCH_CANDS=3`, `ECHO_MATCH_BITS=16`,
`ECHO_APM1_SHIFT=1`. The patch leaves those settings untouched. Applied to
`echo.c` / `echo.h` in place, it produces `final3/`, which is what was
measured above. The same patch is stored in
`patches/recommended_echo.h.patch` and `patches/recommended_echo.c.patch`.

```diff
--- a/echo.h
+++ b/echo.h
@@ -10,14 +10,16 @@
 
 /* Byte-context models store all 8 bit-position counters for a context in
  * one 32-byte entry, so a whole byte costs a single cache line. */
-#define ECHO_NENTRY 12
+#define ECHO_NENTRY 13
 /* Per-bit models (order 0/1, prefix, match) are tiny and stay in L1. */
 #define ECHO_NFLAT 5
 #define ECHO_NMODELS (ECHO_NENTRY + ECHO_NFLAT)
 
-#define ECHO_MIXCTX 32
+/* Mixer context: (prev-byte class, position mod 4, bit position, match
+ * length state). ARM64 instructions are 4-byte aligned. */
+#define ECHO_MIXCTX 256
 #ifndef ECHO_MIX_SHIFT
-#define ECHO_MIX_SHIFT 12
+#define ECHO_MIX_SHIFT 11
 #endif
 #ifndef ECHO_WCLAMP
 #define ECHO_WCLAMP (1 << 20)
@@ -38,7 +40,7 @@
 #define ECHO_COUNT_BITS 10
 #define ECHO_COUNT_MAX 1023u
 #ifndef ECHO_COUNT_LIMIT
-#define ECHO_COUNT_LIMIT 1023u
+#define ECHO_COUNT_LIMIT 64u
 #endif
 #ifndef ECHO_ECOUNT_LIMIT
 #define ECHO_ECOUNT_LIMIT 12
@@ -50,7 +52,7 @@
 #define ECHO_PROB_MAX 4092u
 
 #ifndef ECHO_MATCH_MARGIN
-#define ECHO_MATCH_MARGIN 0
+#define ECHO_MATCH_MARGIN 1
 #endif
 #ifndef ECHO_MATCH_CANDS
 #define ECHO_MATCH_CANDS 3
@@ -84,6 +86,7 @@
 #define ECHO_PROFILE_LITE 2u   /* minimal model set — MCU / very slow CPU  */
 
 /* Model indices for drop masks. */
+#define ECHO_M_RUN     (1u << 12)
 #define ECHO_M_O2      (1u << 0)
 #define ECHO_M_O3      (1u << 1)
 #define ECHO_M_O4      (1u << 2)
@@ -96,11 +99,11 @@
 #define ECHO_M_SPARSE  (1u << 9)
 #define ECHO_M_IND     (1u << 10)
 #define ECHO_M_POS4    (1u << 11)
-#define ECHO_M_O0      (1u << 12)
-#define ECHO_M_O1      (1u << 13)
-#define ECHO_M_PREFIX  (1u << 14)
-#define ECHO_M_MATCH_A (1u << 15)
-#define ECHO_M_MATCH_B (1u << 16)
+#define ECHO_M_O0      (1u << 13)
+#define ECHO_M_O1      (1u << 14)
+#define ECHO_M_PREFIX  (1u << 15)
+#define ECHO_M_MATCH_A (1u << 16)
+#define ECHO_M_MATCH_B (1u << 17)
 
 #define ECHO_DROP_FAST  (ECHO_M_O5 | ECHO_M_O6 | ECHO_M_O7 | ECHO_M_O8 | \
                          ECHO_M_O10 | ECHO_M_POS4)
@@ -177,6 +180,9 @@
     int match_valid_s;
     int match_agree_s;
 
+    /* Zero-run length before the next byte (capped at 15). */
+    uint32_t run_zero;
+
     uint64_t word_hash;
     uint32_t pos;
     uint8_t *ind_tab;      /* order-2 context -> last byte that followed */
```

```diff
--- a/echo.c
+++ b/echo.c
@@ -41,7 +41,7 @@
 
 enum {
     M_O2 = 0, M_O3, M_O4, M_O5, M_O6, M_O7, M_O8, M_O10, M_WORD, M_SPARSE,
-    M_IND, M_POS4,
+    M_IND, M_POS4, M_RUN,
     M_O0, M_O1, M_PREFIX, M_MATCH_A, M_MATCH_B
 };
 
@@ -217,11 +217,13 @@
     p->match_agree_s = 0;
 
     p->word_hash = 0;
+    p->run_zero = 0;
     p->ind_tab = calloc(65536, 1);
     if (!p->ind_tab) abort();
     p->ind_pred = 0;
 
-    apm_init(&p->apm1, 2048 >> ECHO_APM1_SHIFT);
+    /* APM1 context also carries the low bit of the absolute position. */
+    apm_init(&p->apm1, 4096 >> ECHO_APM1_SHIFT);
     apm_init(&p->apm2, 64);
 
     memset(&p->bs, 0, sizeof(p->bs));
@@ -315,7 +317,9 @@
     uint32_t ml = p->match_valid ? p->match_len : 0;
     int mstate = ml >= 16 ? 3 : (ml >= 8 ? 2 : (ml > 0 ? 1 : 0));
     bs->mstate = mstate;
-    int mctx = (j << 2) | mstate;
+    uint8_t pv = p->prev[0];
+    int cls = pv == 0 ? 0 : 1;
+    int mctx = ((cls << 2) | (p->pos & 3)) << 5 | (j << 2) | mstate;
     bs->mix_ctx = mctx;
 
     int64_t acc = (int64_t)p->w[mctx][ECHO_NMODELS] * 256;   /* bias */
@@ -334,7 +338,8 @@
     bs->p_mix12 = (uint16_t)pr;
 
     /* ---- Two-stage APM chain. */
-    int c1 = ((p->prev[0] >> ECHO_APM1_SHIFT) << 3) | j;
+    int c1 = ((p->prev[0] >> ECHO_APM1_SHIFT) << 4) |
+             ((p->pos & 1) << 3) | j;
     int q = apm_pp(&p->apm1, c1, pr, &bs->a1_idx, &bs->a1_w);
     bs->a1_ctx = c1;
     pr = (pr + 3 * q) >> 2;
@@ -473,6 +478,9 @@
                              ((uint64_t)p->prev[3] << 24) |
                              ((uint64_t)p->prev[2] << 16) |
                              ((uint64_t)p->prev[1] << 8) | p->prev[0]);
+    if (b == 0) { if (p->run_zero < 15) p->run_zero++; }
+    else p->run_zero = 0;
+    p->ctx_h[M_RUN] = hash1(p->run_zero);
     p->ctx_h[M_WORD] = hash1(p->word_hash);
     p->ctx_h[M_SPARSE] = hash1(((uint64_t)p->prev[1] << 32) |
                                ((uint64_t)p->prev[2] << 24) |
```

The size-optimal alternative diff (4-class mixer, `ECHO_MIXCTX 512`,
`ECHO_APM1_SHIFT 0`) is in `patches/echo.h.patch` / `patches/echo.c.patch`
(applies cleanly to `curbase/`, source kept in `final2s0/`). On the 16:23
core it gives **123,873 B** on `binary.bin`, 14,340 B on `telemetry.txt` and
43,456 B on `text.txt` — 34 B inside the 2 % text budget, hence the more
conservative recommended patch above.

## Verification

* `codertest`: 400,000 coder cases, 0 failures.
* `prototest`, `sessiontest`, `test.py`, `numeric_test.py`: all pass with the
  patched sources.
* `stress.py`: 152 passed / 0 failed (3.29 MB); `stream_fuzz.py`: 45 passed /
  0 failed (truncation, bit flips, 65,540-frame sequence wrap).
* Byte-exact encode/decode SHA-256 checks on all three target corpora plus
  `random.bin`, `source.txt`, `csv.txt`, `json.txt`, `logs.txt`,
  `english.txt`, `segments.bin`, `bitstream.bin`, `numeric.bin`.
* No changes to the range coder, bit writer, framing, profiles API, or
  header format: encoder and decoder derive the new contexts from already
  decoded bytes only, so they cannot diverge.

## Reproduce

```sh
cd /home/timmy/echo/experiments/binary
gcc -O3 -march=native -std=c11 -Wall -Wextra -o echo_final3 \
    final3/echo.c final3/cli.c final3/proto.c final3/session.c final3/numeric.c -lm
python3 measure_rec.py          # byte counts, times, byte-exact round trips
python3 bench.py ./echo_final3 final max
```

Main artifacts: `final3/` (recommended source), `final/` (task-start snapshot
variant), `final2/` / `final2s0/` (rebased 4-class variants), `lab/` (experiment framework),
`echo_stats2` (match instrumentation), `measure_final.py`, `measure_rec.py`,
`bench.py`, `quick.py`, `patches/`, `tmp/*table.md`.
