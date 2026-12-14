# Echo numeric-model experiments — results

All numbers below are **measured file sizes in bytes**, including the 8-byte
Echo header, from the binaries built in this directory. `zstd -19` on
`walk16.bin` is **54,059 B**; the stated Shannon floor is ~25,000 B
(200,000 independent ±1 steps ≈ 1 bit each, plus the first 16-bit value).

## Answer to the goal

**Yes.** The target of ≤27,000 B on `walk16.bin` was reached by variants
**v2–v9**. The best overall variant is **v8** at **25,763 B**, i.e.
**2.098× smaller than zstd -19** (54,059 / 25,763) and **1.031× the entropy
floor**. The delta-model-only change alone (v2) gives 25,762 B (2.098×).

## Variants built

| Variant | What changed vs. the original copy |
|---|---|
| v0 | Unmodified copy of the core sources (baseline). |
| v1 | Prefix-filtered delta candidates, but prefix compared as `byte_so_far >> (8-j)` — **wrong bit alignment**, regression. |
| v2 | v1 corrected: `byte_so_far` carries the first *j* bits in its **low** *j* bits; integer (not `double`) weighting. **Delta-only change.** |
| v3 | v2 + widen delta probability clamp from `[4,4092]` to `[1,4095]`. |
| v4 | v2 + byte phase added to mixer context (`ECHO_MIXCTX` 32→64). |
| v5 | v2 + halve delta counts every 65,536 completed values. |
| v6 | v2 + bypass mixer/APM whenever all consistent candidates agree on the bit. |
| v7 | v2 + bypass only when exactly one candidate remains and it holds >50% of total delta weight. |
| v8 | v2 + fix the prefix-model context bug: `prefix = byte_so_far` (the original `>> (8-j)` collapsed the prefix to 0 for j<8). **Best overall — kept.** |
| v9 | v8 + wide clamp `[1,4095]` (same extra change as v3). |

## Measured sizes (bytes) — walk16 + the four main corpora

| Variant | walk16.bin | telemetry.txt | tele2.txt | json.txt | text.txt | Total |
|---|---:|---:|---:|---:|---:|---:|
| zstd -19 | 54,059 | 24,134 | 75,792 | 50,896 | 44,173 | 249,054 |
| v0 (baseline) | 33,675 | 14,896 | 55,366 | 31,852 | 46,973 | 182,762 |
| v1 | 34,899 | 14,814 | 54,751 | 31,535 | 46,621 | 182,620 |
| **v2** | **25,762** | 14,773 | 54,840 | 31,473 | 46,573 | 173,421 |
| v3 | 25,619 | 14,780 | 54,896 | 31,498 | 46,605 | 173,398 |
| v4 | 25,655 | 14,784 | 55,056 | 31,672 | 46,779 | 173,946 |
| v5 | 25,761 | 14,773 | 54,839 | 31,475 | 46,574 | 173,422 |
| v6 | 25,721 | 126,110 | 283,353 | 270,207 | 281,811 | 987,202 |
| v7 | 25,768 | 19,204 | 73,008 | 55,685 | 46,582 | 220,247 |
| **v8 (kept)** | **25,763** | **14,235** | **50,663** | **29,741** | **42,684** | **163,086** |
| v9 | 25,745 | 14,241 | 50,712 | 29,774 | 42,702 | 163,174 |

### walk16 ratios

| Variant | B | bits / 16-bit value | vs zstd -19 | vs 25,000 B floor |
|---|---:|---:|---:|---:|
| v0 | 33,675 | 1.347 | 1.605× | 1.347× |
| v2 | 25,762 | 1.030 | 2.098× | 1.030× |
| v8 | 25,763 | 1.031 | 2.098× | 1.031× |
| v9 | 25,745 | 1.030 | 2.100× | 1.030× |

### Extended corpora (v0 → v2 → v8), for regression checking

| File | v0 | v2 | v8 |
|---|---:|---:|---:|
| logs.txt | 109,946 | 108,845 | 101,203 |
| csv.txt | 217,184 | 216,278 | 206,229 |
| source.txt | 60,491 | 60,061 | 54,978 |
| english.txt | 67,741 | 67,514 | 65,861 |
| binary.bin | 143,319 | 142,760 | 133,582 |
| random.bin | 201,499 | 201,436 | 201,425 |
| numeric.bin | 115,673 | 115,754 | 108,462 |
| segments.bin | 371,766 | 363,864 | 363,138 |
| bitstream.bin | 156,884 | 156,850 | 156,857 |
| **All 14 files** | **1,627,265** | **1,606,783** | **1,554,821** |

The delta-only fix v2 improves every corpus except `numeric.bin` (+81 B,
+0.07 %). v8 improves all of them; no material regression anywhere.

## Round-trip verification

For **every variant** and **every file** in the tables above, `bench.py`
performed `enc` → `dec` → byte-for-byte `cmp` against the original input.
All checks passed (`rt=True` in the script output). No variant was accepted
with a failed round trip. v6 and v7 round-trip correctly too; they are
rejected only because they are much larger on text corpora.

## Diagnosis of the win

`walk16.bin` is a fair ±1 random walk: 100,143 `+1` and 99,856 `−1` steps,
no other deltas, negligible autocorrelation. The original delta model averaged
all seven hypotheses `{-3..+3}` **without using the already-decoded prefix**,
so it could not collapse to the single surviving candidate and spent ~1.35
bits per value. Conditioning each hypothesis on (a) the known low byte in the
high-byte phase, (b) the decoded prefix of the current byte, and (c) integer
count weights makes the first differing bit decisive: the delta model's
standalone log-loss drops from 6.66 bits/byte to 0.511 bits/byte (1.022 bits
per value), essentially the 1-bit-per-step entropy floor. The mixer/APM chain
adds only ~0.004 bits/byte on top of that.

v1 shows the trap: comparing the prefix at the wrong bit alignment filters
out the *true* candidate and leaves confidently wrong ones (6.66 bits/byte).
v6/v7 show that bypassing the mixer/APM for "confident" delta predictions is
unsafe on text, where deltas outside ±3 are common.

## Preserved files

- `echo.c`, `echo.h` — the **kept best variant (v8)**; `echo_exp` is built
  from them.
- `variants/v0_* … v9_*` — exact source snapshots of every variant.
- `patches/v2_delta_only_vs_v0.patch` — the value-model-only change.
- `patches/v8_vs_v0.patch` — the complete diff of the kept variant.
- `bench.py`, `probe*.c`, `verify.py` — measurement / diagnostic harnesses.
  `bench.py VARIANT` and `bench.py --all VARIANT` rebuild and re-measure any
  snapshot.

## Exact diff of the best variant (v8) from the original

No header changes were needed (`echo.h` is byte-identical to `v0_echo.h`).
The complete `echo.c` diff follows (also saved as
`patches/v8_vs_v0.patch`):

```diff
--- variants/v0_echo.c
+++ variants/v8_echo.c
@@ -283,7 +283,7 @@
     }
 
     /* ---- Per-bit models. */
-    uint8_t prefix = (uint8_t)(byte_so_far >> (8 - j));
+    uint8_t prefix = byte_so_far;  /* first j bits live in the low j bits */
     uint64_t key[ECHO_NFLAT];
     key[0] = (uint64_t)j;                                   /* order 0 */
     key[1] = ((uint64_t)j << 8) | p->prev[0];               /* order 1 */
@@ -318,21 +318,27 @@
         bs->st[k] = echo_stretch_lut[bs->p12[k]];
     }
 
-    /* ---- 16-bit LE value-delta model. ---- */
+    /* ---- 16-bit LE value-delta model.
+     * A candidate value is consistent only if its already-known bytes and the
+     * decoded prefix of the current byte agree.  Filtering before averaging
+     * lets one decisive bit collapse the whole hypothesis set. ---- */
     int kd = M_DELTA;
     if (p->drop_mask & ECHO_M_DELTA) {
         bs->p12[kd] = 2048; bs->st[kd] = 0;
     } else {
         int phase = (int)(p->pos & 1);
-        double pw = 0.0;
+        uint64_t wone = 0, wtot = 0;
         for (int di = 0; di < 7; di++) {
-            int d = di - 3;
-            uint16_t cand = (uint16_t)(p->val_prev + (uint16_t)d);
+            uint16_t cand = (uint16_t)(p->val_prev + (uint16_t)(di - 3));
+            if (phase && (uint8_t)cand != p->prev[0]) continue;
             uint8_t cb = (uint8_t)(cand >> (8 * phase));
-            pw += ((double)p->delta_cnt[di] / (double)p->delta_total) *
-                  ((cb >> (7 - j)) & 1);
+            /* byte_so_far holds the first j decoded bits in its low j bits. */
+            if (j > 0 && (cb >> (8 - j)) != byte_so_far) continue;
+            uint32_t w = p->delta_cnt[di];
+            wtot += w;
+            if ((cb >> (7 - j)) & 1) wone += w;
         }
-        int pv = (int)(pw * 4096.0 + 0.5);
+        int pv = wtot ? (int)(((wone << 12) + wtot / 2) / wtot) : 2048;
         if (pv < ECHO_PROB_MIN) pv = ECHO_PROB_MIN;
         if (pv > ECHO_PROB_MAX) pv = ECHO_PROB_MAX;
         bs->p12[kd] = (uint16_t)pv;
```

If you want **only** the numeric/value-model port (no prefix-model fix), use
`patches/v2_delta_only_vs_v0.patch`, which is the same diff minus the first
hunk. That variant alone already reaches 25,762 B on `walk16.bin`.
