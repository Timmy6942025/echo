# Echo per-session memory reduction — measured results

## Answer

**Yes.** `v10_h15_3m16` keeps every compressed size within +1.12% of the full model (worst corpus; cap 2%) and needs **7,992,856 B = 7.62 MiB** of fixed footprint (heap tables + LUTs + mixer + predictor struct), versus **23,789,080 B = 22.69 MiB** baseline — a 2.98x reduction. Combined compressed size on the five corpora: **272,741 B** vs **270,775 B** baseline (+0.73%).

Among all variants that meet both constraints, `v10_h15_3m16` has the best combined ratio. The history buffer is unchanged (still grows to 67,108,864 B for very long streams); it is dynamic, not part of the fixed footprint.

## Method

- Only `/home/timmy/echo/experiments/memory/` was written. Core sources (`echo.c`, `echo.h`, `tables.h`, `proto.*`, `session.*`, `numeric.*`, `cli.c`, `Makefile`) were copied there unchanged; every variant is a self-contained copy under `variants/<name>/`.
- Exact allocation accounting: `memprobe.c` is linked with `--wrap=malloc,--wrap=calloc,--wrap=realloc`; a counter is snapshotted around `echo_predictor_init()`. This counts requested heap bytes, not allocator overhead. `mallinfo2().uordblks` and `/proc/self/status` (`VmSize`, `VmRSS`, `RssAnon`) are printed independently at each stage.
- Compressed sizes include the CLI's 8-byte big-endian header. For every variant and every corpus, `enc` → `dec` → byte-for-byte comparison with the original input was performed; all runs passed.
- Build command per variant: `CFLAGS="<flags>" make -s clean && CFLAGS="<flags>" make -s echo_mem memprobe` inside the variant directory.

## Fixed-footprint arithmetic (bytes, per predictor)

```
entry_big      = 6 * 2^ECHO_HIBITS    * sizeof(EchoEntry=32)
entry_small    = 6 * 2^ECHO_HIBITS_HI * 32
match_tables   = 5 (or 3) * 2^ECHO_MATCH_BITS * 4   (+ short-match table)
flat           = (2^3+2^11+2^11+2^12+2^12) * sizeof(EchoSlot=8) = 98,368
ind            = 65,536
apm1           = (2048 >> ECHO_APM1_SHIFT) * 33 * 2
apm2           = 64 * 33 * 2 = 4,224
static         = LUTs 18,432 + mixer 32*18*4 = 2,304 + struct 3,160
```

## Measured results

The heap columns exclude the static 23,896 B; `total fixed` adds it. `worst` is the largest per-file size increase vs the full baseline.

| variant | heap at init B | peak fixed heap B | total fixed B (MiB) | VmRSS after tele2 (KiB) | telemetry | tele2 | json | text | binary.bin | sum | vs base | worst | RT |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|
| v3_h14_m15 | 4,497,600 | 4,497,600 | 4,521,496 (4.31) | 6,520 | 14,308 | 51,205 | 30,439 | 42,973 | 134,965 | 273,890 | +1.15% | +2.12% | PASS |
| v6_h14_m16 | 5,085,376 | 5,085,376 | 5,109,272 (4.87) | 7,096 | 14,334 | 51,240 | 30,337 | 43,032 | 134,883 | 273,826 | +1.13% | +1.77% | PASS |
| v11_h14_3m17 | 5,871,808 | 5,871,808 | 5,895,704 (5.62) | 7,844 | 14,301 | 51,216 | 30,288 | 43,028 | 134,749 | 273,582 | +1.04% | +1.61% | PASS |
| v12_h14_m17_hash2 | 6,396,096 | 6,396,096 | 6,419,992 (6.12) | 8,352 | 14,289 | 51,691 | 30,316 | 42,997 | 135,215 | 274,508 | +1.38% | +2.25% | PASS |
| v8_h14_m17 | 6,396,096 | 6,396,096 | 6,419,992 (6.12) | 8,376 | 14,329 | 51,121 | 30,256 | 42,989 | 134,735 | 273,430 | +0.98% | +1.50% | PASS |
| v14_h15_m15_share | 6,527,168 | 6,527,168 | 6,551,064 (6.25) | 8,296 | 14,306 | 51,162 | 30,268 | 43,032 | 134,455 | 273,223 | +0.90% | +1.54% | PASS |
| v9_h15_m15_apm3 | 7,525,056 | 7,525,056 | 7,548,952 (7.20) | 8,860 | 14,554 | 51,830 | 30,453 | 43,269 | 135,397 | 275,503 | +1.75% | +2.52% | PASS |
| v15_lazy_drop | 792,704 | 7,575,744 | 7,599,640 (7.25) | 8,948 | 14,306 | 51,159 | 30,266 | 43,020 | 134,419 | 273,170 | +0.88% | +1.54% | PASS |
| v4_h15_m15 | 7,575,744 | 7,575,744 | 7,599,640 (7.25) | 8,944 | 14,306 | 51,159 | 30,266 | 43,020 | 134,419 | 273,170 | +0.88% | +1.54% | PASS |
| v10_h15_3m16 | 7,968,960 | 7,968,960 | 7,992,856 (7.62) | 9,312 | 14,276 | 51,121 | 30,137 | 42,956 | 134,251 | 272,741 | +0.73% | +1.12% | PASS |
| v5_h15_m16 | 8,231,104 | 8,231,104 | 8,255,000 (7.87) | 9,572 | 14,300 | 51,035 | 30,132 | 42,926 | 134,233 | 272,626 | +0.68% | +1.09% | PASS |
| v13_h15_3m17 | 9,017,536 | 9,017,536 | 9,041,432 (8.62) | 10,324 | 14,271 | 51,002 | 30,053 | 42,926 | 134,126 | 272,378 | +0.59% | +0.88% | PASS |
| v7_h15_m17 | 9,541,824 | 9,541,824 | 9,565,720 (9.12) | 10,852 | 14,296 | 50,908 | 30,054 | 42,894 | 134,114 | 272,266 | +0.55% | +0.83% | PASS |
| v1_match15 | 13,934,784 | 13,934,784 | 13,958,680 (13.31) | 13,500 | 14,260 | 50,903 | 30,104 | 42,796 | 133,867 | 271,930 | +0.43% | +0.99% | PASS |
| v2_match16 | 14,590,144 | 14,590,144 | 14,614,040 (13.94) | 14,168 | 14,251 | 50,766 | 29,963 | 42,713 | 133,709 | 271,402 | +0.23% | +0.52% | PASS |
| v0_base | 23,765,184 | 23,765,184 | 23,789,080 (22.69) | 23,100 | 14,247 | 50,555 | 29,808 | 42,638 | 133,527 | 270,775 | +0.00% | +0.00% | PASS |

Baseline row `v0_base` is an unmodified copy of the core sources. `VmRSS after tele2` is measured after coding the 373,835 B telemetry file: the lazy calloc pages that are actually touched are resident; the rest of the fixed tables remain untouched zero pages.

`v15_lazy_drop` is the one variant whose init allocation differs from its eventual footprint: it starts at 792,704 B and allocates 6,783,040 B more on first use of the entry/flat tables (`memprobe --touch`), reaching 7,575,744 B — exactly the same peak as `v4_h15_m15` with all 17 models active. Its peak is used in the qualification test and the table above.

## Which levers mattered

- **Match-table size alone** (`v1_match15`, `v2_match16`): removing 9 MiB of match tables costs only ~0.4% total ratio. This confirms the earlier finding that match-table size has little effect below 2^19.
- **Three match tables** (`v10_h15_3m16`, `v11_h14_3m17`, `v13_h15_3m17`): dropping the 4th candidate is cheap when the remaining tables are enlarged; compare with the five-table variants at equal match-table bytes.
- **Byte-context table bits**: `ECHO_HIBITS` 16→15 is the smallest change that brings the 6 big entry tables from 12 MiB to 6 MiB. 14 saves another 3 MiB but, with small match tables (`v3_h14_m15`), pushes json.txt to +2.12% — outside the cap; it stays inside the cap only when the match tables are enlarged (`v8_h14_m17`, +1.50% worst) and then gives a slightly worse combined ratio than the recommended variant.
- **APM trim**: `ECHO_APM1_SHIFT=1` halves apm1 from 135,168 B to 67,584 B with a negligible ratio effect; `=3` trims further but starts to cost ratio.
- **Shared tables** (`v14_h15_m15_share`): O2 and WORD share one entry table, saving one 2 MiB table. Fingerprints keep the contexts distinct, but the two models evict each other's counters more often.
- **Lazy per-model allocation** (`v15_lazy_drop`): tables are allocated on first active use. With the full profile every model is active, so the footprint is the same; it matters only for `fast`/`lite` profiles, where the dropped models' tables are never allocated.
- **Compensated hashing** (`v12_h14_m17_hash2`): a second avalanche round on the byte-context hashes, tested against the plain hash at identical table sizes.

## Recommended variant — exact diff

Variant: `v10_h15_3m16`. Compile flags: `-DECHO_HIBITS=15 -DECHO_APM1_SHIFT=1`. Source changes relative to the unmodified `v0_base` copy:

```diff
--- variants/v0_base/echo.h	2026-11-28 14:43:06.068323118 +0000
+++ variants/v10_h15_3m16/echo.h	2026-11-28 15:07:58.225916661 +0000
@@ -53,12 +53,12 @@
 #define ECHO_MATCH_MARGIN 0
 #endif
 #ifndef ECHO_MATCH_CANDS
-#define ECHO_MATCH_CANDS 4
+#define ECHO_MATCH_CANDS 3
 #endif
 #ifndef ECHO_MATCH_VMAX
 #define ECHO_MATCH_VMAX 64
 #endif
-#define ECHO_MATCH_BITS 19
+#define ECHO_MATCH_BITS 16
 #define ECHO_MATCH_SIZE (1u << ECHO_MATCH_BITS)
 #define ECHO_HIST_MAX (1u << 26)   /* 64 MB history cap */
```

```diff
--- variants/v0_base/echo.c	2026-11-28 14:43:06.069592978 +0000
+++ variants/v10_h15_3m16/echo.c	2026-11-28 15:07:58.228803617 +0000
@@ -210,10 +210,9 @@
     p->match_tab = calloc(ECHO_MATCH_SIZE, sizeof(uint32_t));
     p->match_tab2 = calloc(ECHO_MATCH_SIZE, sizeof(uint32_t));
     p->match_tab3 = calloc(ECHO_MATCH_SIZE, sizeof(uint32_t));
-    p->match_tab4 = calloc(ECHO_MATCH_SIZE, sizeof(uint32_t));
     p->match_tab_s = calloc(ECHO_MATCH_SIZE, sizeof(uint32_t));
     if (!p->match_tab || !p->match_tab2 || !p->match_tab3 ||
-        !p->match_tab4 || !p->match_tab_s) abort();
+        !p->match_tab_s) abort();
     p->match_pos = 0; p->match_len = 0; p->match_valid = 0; p->match_agree = 0;
     p->match_pos_s = 0; p->match_len_s = 0; p->match_valid_s = 0;
     p->match_agree_s = 0;
@@ -238,7 +237,6 @@
     free(p->match_tab);     p->match_tab = NULL;
     free(p->match_tab2);    p->match_tab2 = NULL;
     free(p->match_tab3);    p->match_tab3 = NULL;
-    free(p->match_tab4);    p->match_tab4 = NULL;
     free(p->match_tab_s);   p->match_tab_s = NULL;
     free(p->ind_tab);       p->ind_tab = NULL;
     apm_free(&p->apm1);     p->apm1.t = NULL;
@@ -416,7 +414,6 @@
             memset(p->match_tab, 0, ECHO_MATCH_SIZE * sizeof(uint32_t));
             memset(p->match_tab2, 0, ECHO_MATCH_SIZE * sizeof(uint32_t));
             memset(p->match_tab3, 0, ECHO_MATCH_SIZE * sizeof(uint32_t));
-            memset(p->match_tab4, 0, ECHO_MATCH_SIZE * sizeof(uint32_t));
             memset(p->match_tab_s, 0, ECHO_MATCH_SIZE * sizeof(uint32_t));
             p->match_valid = 0;
             p->match_valid_s = 0;
@@ -518,15 +515,13 @@
         uint32_t c1 = p->match_tab[slot];
         uint32_t c2 = p->match_tab2[slot];
         uint32_t c3 = p->match_tab3[slot];
-        uint32_t c4 = p->match_tab4[slot];
-        p->match_tab4[slot] = c3;
         p->match_tab3[slot] = c2;
         p->match_tab2[slot] = c1;
         p->match_tab[slot] = (uint32_t)(p->hist_len + 1);
 
         if (!continued) {
             uint32_t best_pos = 0, best_len = 0;
-            uint32_t cands[4] = { c1, c2, c3, c4 };
+            uint32_t cands[3] = { c1, c2, c3 };
             for (int t = 0; t < ECHO_MATCH_CANDS; t++) {
                 if (cands[t] == 0) continue;
                 uint32_t cand = cands[t] - 1;
```

Reproduce the recommended build with:

```sh
cd variants/v10_h15_3m16
CFLAGS="-DECHO_HIBITS=15 -DECHO_APM1_SHIFT=1" make -s clean
CFLAGS="-DECHO_HIBITS=15 -DECHO_APM1_SHIFT=1" make -s echo_mem memprobe
```

The full build recipe is in `bench.py`; all variant sources are kept in `variants/` and every measurement (including raw memprobe output) is in `measurements.json`.

## Round-trip verification

All 80 encode/decode/compare checks across all variants and the five corpora passed. No variant was accepted with a failed round trip. The recommended variant additionally passed the core test programs rebuilt from its own sources with its compile flags: `codertest` (400,000 cases, 0 failures), `prototest` and `sessiontest` (all cases passed).
