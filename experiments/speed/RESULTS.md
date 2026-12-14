# Echo GENERAL predictor — speed experiment

**Verdict: the size goal was met, the speed goal was not.** The optimised
`echo_fast` GENERAL profile is **1.98× faster** (0.29 MB/s vs 0.15 MB/s on the
five-corpus total) with **+0.81 % total size** (every file within +2 %), but the
required ≥1 MB/s was not reached on Raspberry Pi 4B. Details, measurements and
the rejected approaches are below.

## Build

All work is confined to `experiments/speed/`. The pristine core snapshot is in
`base/`; `echo_base` is built from it with the unmodified core flags. The
optimised binary is built with:

```
-Ofast -march=native -std=c11 -flto -funroll-loops -fno-plt
-DECHO_NO_APM2 -DECHO_WCLAMP=65536
-DECHO_HIBITS=14 -DECHO_HIBITS_HI=10 -DECHO_MATCH_BITS=15
```

`-Ofast` is deterministic here (the encode path contains no floating point).
`make` in this directory rebuilds `echo_fast`; `python3 bench.py ./echo_fast 3 max`
reproduces the table.

## Before / after (measured on Pi 4B, `max` = GENERAL profile)

Times are the minimum of three in-process `clock()` measurements of `enc`
reported by the CLI. Sizes include the 8-byte Echo header.

| File | Before bytes | After bytes | Δsize | Before s | After s | Before MB/s | After MB/s | Speedup | enc→dec→cmp |
|---|---:|---:|---:|---:|---:|---:|---:|---:|:---:|
| telemetry.txt | 14,247 | 14,494 | +1.73 % | 1.114 | 0.533 | 0.16 | 0.33 | 2.09× | OK |
| tele2.txt | 50,555 | 51,541 | +1.95 % | 2.730 | 1.274 | 0.14 | 0.29 | 2.14× | OK |
| text.txt | 42,638 | 42,761 | +0.29 % | 2.631 | 1.315 | 0.15 | 0.30 | 2.00× | OK |
| source.txt | 54,904 | 55,077 | +0.31 % | 1.937 | 1.012 | 0.15 | 0.30 | 1.91× | OK |
| binary.bin | 133,527 | 134,409 | +0.66 % | 2.227 | 1.228 | 0.13 | 0.24 | 1.81× | OK |
| **Total** | **295,871** | **298,282** | **+0.81 %** | **10.639** | **5.362** | **0.15** | **0.29** | **1.98×** | **5/5 OK** |

`telemetry.txt` is 14,494 B versus the 14,247 B baseline and the ±2 %
requirement (≤14,532 B). All five files round-trip byte-for-byte through
`echo_fast dec`, verified by `bench.py` for every row.

The compressed stream is **not** bitstream-compatible with the unmodified core
decoder: the model set and APM chain changed. `echo_fast` decodes its own
output; the 8-byte header layout is unchanged.

## What changed (precise diff)

`fast_vs_core.patch` is the exact concatenated `diff -u` of:

* `base/echo.c` → `echo.c`
* `base/echo.h` → `echo.h`
* `base/Makefile` → `Makefile`

Summary of the source changes:

1. **`echo.h`: `ECHO_DROP` = `0x9f8`** for the general profile. Drops O5, O6,
   O7, O8, O10, POS4, WORD and SPARSE. These nine byte-context models cost nine
   independent random cache-line touches per coded byte; on the five corpora
   their combined contribution is ≤+1.95 % size.
2. **`echo.h`: new `EchoMatchEntry`** packing the four 8-byte-hash candidates
   and the 4-byte-hash candidate into one 32-byte line. Replaces five
   `uint32_t[1<<19]` arrays (10 MB) with one `EchoMatchEntry[1<<19]` array
   (16 MB but only **one** random line access instead of five). The shift
   order of the four candidates is preserved exactly, so this change alone is
   bitstream-identical.
3. **`echo.c`: compile-time model mask in the hot loops**
   (`const uint32_t dm = ECHO_DROP`). Previously each `predict`/`update` call
   tested 17 mask bits with 17 branches; the profile-0 path now has none.
   `echo_predictor_set_profile()` maps every predictor profile to the same
   model set so encoder and decoder always agree.
4. **`echo.c`: `ECHO_NO_APM2`** removes the second APM stage and its update.
   On telemetry/tele2 removing APM1 instead costs +7–9 % size, and removing
   both costs +7–9 %, so only APM2 is dropped.
5. **`echo.c`: `ECHO_WCLAMP=65536`** lowers the mixer weight clamp from 2²⁰ to
   2¹⁶. Size change is +2 B on telemetry; larger products stay inside 32 bits.
6. **`echo.h`: smaller tables** (`ECHO_HIBITS` 16→14, `ECHO_HIBITS_HI` 11→10,
   `ECHO_MATCH_BITS` 19→15) and `-flto -funroll-loops -Ofast`.
7. **`echo.c`: encoder-side `prefetch_ahead()`** issues `prfm` for the six
   computable next-byte context lines and the next match line, 4 bytes ahead.
   The decoder cannot do this; it is a small (~3 %) encoder-only gain.

## Measured effect of each idea (telemetry.txt unless noted)

| Variant | Size (payload B) | Time (s) | MB/s | Kept? |
|---|---:|---:|---:|:---:|
| Baseline | 14,239 | 1.24 | 0.14 | — |
| Drop O5/O6/O7/O8/O10 (`f8`) | 14,244 | 0.97 | 0.18 | yes |
| Pack 5 match tables → 1 line | 14,239 | 1.02 | 0.17 | yes |
| Constant model mask in hot loops | 14,333 | 0.64 | 0.28 | yes |
| Smaller tables (`h14`, `m15`) | 14,342 | 0.62 | 0.29 | yes |
| Remove APM2 | 14,469 | 0.58 | 0.31 | yes |
| `ECHO_WCLAMP=65536` | 14,471 | 0.56 | 0.32 | yes |
| Encoder prefetch, distance 4 | 14,342 | 0.60 | 0.30 | yes |
| Drop WORD/SPARSE/POS4 too (`9f8`) | 14,486 | 0.54 | 0.33 | yes (final) |
| Remove APM1 as well | 14,644 | 0.57 | 0.31 | no (+7 % on tele2) |
| Remove both APM stages | 15,271 | 0.53 | 0.34 | no (+7–9 %) |
| Drop 11 of 12 byte models (`bfb`) | 14,524 | 0.64 | 0.28 | no (+7 % on tele2) |
| Fused per-byte predictor (`variants/v1_echo.c`) | 14,239 | 1.27 | 0.14 | no (slower) |
| Split into 4 independently coded blocks | 15,883 | — | — | no (+10.7 % telemetry, +51.5 % text) |
| Byte-level count-mixture prototype (`proto_estimator.c`) | ~34,951 | — | — | no (2.5× larger) |
| PGO (`-fprofile-generate/use`) | 14,342 | 0.60 | 0.30 | no (no gain) |

## Why the ≥1 MB/s target was not reached

Two hard ceilings were measured on this machine:

* The range coder alone, coding eight constant-probability bits per byte with
  no predictor at all (`microbench.c`), runs at **2.12 MB/s**. A byte-level
  replacement would be needed to exceed that.
* With all models disabled and only the mixer bias plus APM1 remaining, the
  same coder runs at **0.78 MB/s**. Restoring the four-model general predictor
  brings it to 0.33 MB/s. A synthetic loop doing 12 random cache-line loads
  from 512 KB tables (`loadbench.c`) achieves only **1.41 MB/s**, confirming
  the workload is dominated by random memory latency, not arithmetic.

The remaining costs are irreducible without changing the coding model:
7 independent random entry-table lines per byte, one match line, five small
flat-table lookups per bit, the per-bit range coder, and the mixer/APM chain.
A NEON-vectorised or byte-symbol coder would be required for another 3×, and
both change the probability arithmetic enough to put the 2 % size bound at
risk. None of the tried variants (including PGO, fused per-byte prediction,
prefetching, table shrinking and model pruning) closed the gap.

## Files in this directory

* `echo.c`, `echo.h`, `Makefile` — optimised sources and build (produce `echo_fast`).
* `base/` — untouched core snapshot and `echo_base` reference binary.
* `fast_vs_core.patch` — exact diff from core.
* `bench.py` — size/time/round-trip harness used for the table above.
* `maskbench.c`, `microbench.c`, `loadbench.c`, `chunkbench.c`,
  `proto_estimator.c` — measurement prototypes for the rejected ideas.
* `variants/v1_echo.c`, `v2_echo.c`, `v3_echo.c` — snapshots of rejected
  fused / mask-specialisation experiments.
* `telemetry.txt`, `tele2.txt`, `text.txt`, `source.txt`, `binary.bin` —
  copies of the five corpora so all measurements are self-contained.
