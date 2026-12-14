# s01 — `lz` encode throughput optimization

All work is confined to `/home/timmy/echo/swarm/s01/`. The original codec is
preserved in `base/fastlz.c`; the optimized codec is `fastlz.c`, with the exact
patch in `fastlz_s01.patch`. No core files were modified.

## Profile / target

The CLI `lz` profile (`cli.c`) uses:

```
hashBits=11, candidates=4, minMatch=5, lazy=2, reps=8,
insLimit=4, hashBytes=8, ofExact=2
```

`bench.c` calls `FLZ_compress` with exactly those parameters, verifies a byte-exact
`FLZ_decompress` round trip on **every** repeat, and reports both wall time and
process CPU time. Build flags match the core Makefile:
`-O3 -march=native -funroll-loops -flto -std=c11`.

Profiling:

* manual `-DFLZ_STATS` timing: `parse()` is 70–80 % of encode time
  (e.g. telemetry 11–24 ms parse vs 2–6 ms entropy at `-O2`).
* `valgrind --tool=callgrind` on telemetry: 28.61 M instructions total;
  `mc_find()` and its inlined helpers account for ~54 % of all instructions;
  the repeat-offset loop and the 4 hash candidates dominate.

## Measurements

Interleaved A/B runs, **3 repetitions per invocation**, 9 invocations per
file; the value below is the median of the nine 3-repetition medians. Base and
candidate order alternated each session. CPU time is used as the throughput
signal because this 50-agent swarm makes wall-clock time extremely noisy
(the wall medians are also recorded in `measure_v3.txt`).

| corpus | raw bytes | base bytes | opt bytes | size Δ | base CPU ms | opt CPU ms | base MB/s | opt MB/s | speedup |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| telemetry.txt | 177500 | 32017 | 32017 | 0.000 % | 15.20 | 14.29 | 11.67 | 12.42 | 1.064x |
| tele2.txt | 373835 | 96764 | 96764 | 0.000 % | 30.05 | 28.32 | 12.44 | 13.20 | 1.061x |
| text.txt | 400000 | 70719 | 70719 | 0.000 % | 15.79 | 14.54 | 25.33 | 27.52 | 1.086x |
| binary.bin | 300000 | 165788 | 165788 | 0.000 % | 25.48 | 22.71 | 11.77 | 13.21 | 1.122x |

Instruction count (callgrind, telemetry, same build flags):
**28,607,712 → 26,895,680 Ir (−6.0 %)**.

Size constraint: output is **byte-for-byte identical** to baseline on all four
corpora (0 % change, far below the allowed +2 %).

The `-DFLZ_STATS` parse timer remains useful for the relative profile only;
its wall-clock values are distorted by swarm contention, so the reported
throughput numbers use CPU time instead.

## Applied optimizations

1. **Force inlining of the match-finder hot path** — `match_len`, `mc_insert`,
   `mc_find_reps` and `mc_find` are marked `always_inline`. The compiler
   previously emitted an outlined `mc_find.constprop.0` called ~38 k times per
   telemetry file; after the change all match-finding code is inlined into
   `parse()` (callgrind confirms a single `FLZ_compress` region).
2. **Reuse the 8-byte probe** — `mc_find` loads `ld64(s+pos)` once and feeds the
   same value to `hash8()`, instead of re-loading it inside the hash expression.
3. **Tighter loops for the profile's fixed parameters** — unroll the 4-entry
   hash-slot shift when `C == 4`, and the 8-entry repeat-offset shift when
   `reps == 8` (the latter also removes a libc `memmove` call from the hot
   path). Generic loops remain for other parameter combinations.

## Experiments tried and rejected

| variant | idea | result |
|---|---|---|
| v1 / v4 | skip reps/hash candidates whose distance cannot beat the current best | byte-identical, but 7 % slower on telemetry and slower overall (extra branches); rejected |
| v2 | incremental `hash8` via rolling multiply | **incorrect**: `(v>>8)*K != (v*K)>>8`; output changed and compressed size grew up to +224 % (text 70 KB → 229 KB); rejected |
| v5 | `match_len` starting at byte 4 after the verified `ld32` probe | byte-identical, but 28.43 M Ir vs 26.90 M for v3; rejected |
| v6 | shared 8-byte probe inside a `match_fast()` helper for all candidates | byte-identical, but 29.72 M Ir (extra clamp/branch and duplicated tail); rejected |
| v7 | store a 32-bit fingerprint of `ld32(src+pos)` in every hash slot, replacing the candidate reload | byte-identical and correct, but CPU speedup 3–11 %, consistently below v3 on 3 of 4 corpora; rejected |
| — | changing the hash function / candidate count / insertion stride | not applied: any change to match selection changes compressed bytes and risks the +2 % size budget; the constraint is met exactly by preserving behaviour |

## Verification

* Each benchmark invocation decompresses the compressed buffer and compares it
  with the input via `memcmp`; no failures were observed across all runs.
* Final compressed outputs `out/final_*.enc` compare equal (byte for byte) with
  baseline outputs `out/base_*.enc` for all four corpora.
* Build from scratch:

```
cd /home/timmy/echo/swarm/s01
gcc -O3 -march=native -funroll-loops -flto -std=c11 -Wall -Wextra \
    -I. -o bench_final bench.c fastlz.c
./bench_final telemetry.txt 3 out/final_telemetry.txt.enc
# repeat for tele2.txt, text.txt, binary.bin
```

## Artifacts

* `fastlz.c` — optimized codec
* `base/fastlz.c` — pristine baseline copy
* `fastlz_s01.patch` — unified diff (apply with `patch -p0 < fastlz_s01.patch` in a copy of the baseline tree)
* `bench.c`, `measure.py`, `run.sh` — harnesses
* `measure_v3.txt`, `measure_v7.txt`, `measure_v4.txt` — raw interleaved A/B results
* `cg_*.out` — callgrind profiles (base, v3, v4, v5, v6, v7)
