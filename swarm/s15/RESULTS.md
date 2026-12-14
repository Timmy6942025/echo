# Agent 15 — `fastlz.c` `match_len()` optimization

Workspace: `/home/timmy/echo/swarm/s15/` (core files were **not** edited;
baseline copies live in `s15/base/`). Patch: `s15/fastlz_matchlen.patch`.

## What changed

1. **`match_len()` — 128-bit NEON loads + length-class paths.**
   The reference compares 8 bytes at a time with scalar `ld64`/`eor`/`ctz`.
   The optimized version keeps that exact 8-byte first step (so short matches
   are unchanged), then uses `vld1q_u8` / `veorq_u8` to compare 32 bytes per
   iteration for long matches (`vmaxvq_u8` horizontal test, with 16-byte and
   8-byte tails). Every path returns the **exact index of the first differing
   byte**, so the emitted token stream is unchanged.

2. **Exact caller-side early-exit heuristics (`mc_find`, `mc_find_reps`).**
   Before calling `match_len`, a candidate is skipped when it provably cannot
   beat or tie the current best:
   * `lim <= best` → cannot improve (ties are kept only when the preferred
     shorter repeat offset applies, exactly as in the reference);
   * `best >= 8` and the 8-byte probe differs → a match under 8 cannot win.
   No candidate that could change the chosen match is skipped.

3. **Length-class caps.** The 32-byte/16-byte vector paths are selected by the
   remaining length (`max`), i.e. by length class; `max` itself is unchanged,
   so no match is truncated and output size is preserved.

Byte-exactness argument: all fast paths compute the same first-mismatch index
as the reference; the early-exits skip only candidates whose result would be
`< best` (or a non-improving tie). Therefore `FLZ_compress` output is identical.

## Build / measurement method

Compiler: `gcc -O3 -march=native -funroll-loops -std=gnu11` (Cortex-A72,
`asimd`). Toolchains: `bench_pair.c` links the renamed baseline
(`base_*` symbols) and the optimized code into **one binary** and interleaves
their compress runs (alternating order), cancelling drift. Each file is
compressed 25 times; medians and minima are reported. On every repetition the
two compressed streams are compared with `memcmp` and both are decompressed
and compared byte-for-byte to the source.

Note: the host was heavily loaded by other concurrent jobs (load average
8–18 on 4 cores), so absolute MB/s and per-file speedups are noisy. The
median-based paired numbers are the most reliable available; a base-vs-base
control run showed median speedups within ±4%.

## Size + throughput, all ten corpora

`clen` is the compressed size in bytes. It is **identical** for baseline and
optimized in every row (verified by `memcmp`, not just by size).

### Profile `lz` (cli.c LZ profile), final version

| corpus | raw | clen (base = opt) | base MB/s | opt MB/s | speedup (median) |
|---|---:|---:|---:|---:|---:|
| telemetry.txt | 177500 | 32017 | 4.81 | 4.55 | 0.943 |
| tele2.txt | 373835 | 96764 | 16.98 | 14.63 | 0.862 |
| logs.txt | 701136 | 158061 | 16.37 | 16.40 | 1.001 |
| json.txt | 386700 | 64137 | 21.16 | 22.90 | 1.084 |
| csv.txt | 804026 | 323082 | 14.52 | 17.23 | 1.187 |
| text.txt | 400000 | 70719 | 49.48 | 50.60 | 1.023 |
| source.txt | 300000 | 78605 | 33.77 | 36.74 | 1.088 |
| english.txt | 103506 | 78112 | 18.10 | 19.46 | 1.075 |
| binary.bin | 300000 | 165788 | 16.75 | 17.15 | 1.023 |
| random.bin | 200000 | 200582 | 20.50 | 23.19 | 1.132 |

Mean median speedup: **1.042** (+4.2%). Raw data: `out/final/pair2_lz.txt`.

### Profile `lzs` (cli.c LZS profile), final version

| corpus | raw | clen (base = opt) | base MB/s | opt MB/s | speedup (median) |
|---|---:|---:|---:|---:|---:|
| telemetry.txt | 177500 | 35199 | 2.03 | 2.04 | 1.006 |
| tele2.txt | 373835 | 101948 | 1.75 | 1.68 | 0.965 |
| logs.txt | 701136 | 171320 | 1.67 | 1.73 | 1.033 |
| json.txt | 386700 | 70056 | 2.64 | 2.50 | 0.949 |
| csv.txt | 804026 | 337906 | 1.44 | 1.39 | 0.967 |
| text.txt | 400000 | 53160 | 4.28 | 4.81 | 1.122 |
| source.txt | 300000 | 67679 | 1.71 | 1.98 | 1.161 |
| english.txt | 103506 | 70450 | 0.89 | 1.01 | 1.124 |
| binary.bin | 300000 | 146316 | 1.10 | 1.17 | 1.069 |
| random.bin | 200000 | 201075 | 1.17 | 0.97 | 0.827 |

Mean median speedup: **1.022** (+2.2%). Raw data: `out/final/pair2_lzs.txt`.

Combined mean of the two profiles: **≈ +3.2%** encode throughput.

## Verification

* **Byte-exact compressed output**: for both profiles and all ten corpora,
  `memcmp(base_stream, opt_stream)` succeeded on all 25 repetitions
  (`bench_pair.c` reports `OK` only if output, size and both round trips pass).
  Compressed sizes are identical to the baseline on every corpus.
* **Byte-exact round trips**: `FLZ_decompress` of both streams reproduced the
  input exactly on every repetition for every corpus.
* Standalone pair runs with an earlier variant: `out/final/pair_lz.txt`,
  `out/final/pair_lzs.txt`; no-op A/B control: `out/pair_lz_2.txt`,
  `out/pair_lzs_2.txt`.

## Why the +15% target was not reached

An isolated `match_len` microbenchmark (`ml_bench.c`, `out/final/ml_bench.txt`,
`out/final/ml_bench2.txt`, `build/ml_bench3`) on this Cortex-A72 shows that the
reference scalar loop is already very efficient (`ldr x` / `eor` / `rbit` /
`clz`) and is **faster** than 128-bit NEON alternatives here:

| match length | scalar | vmaxvq NEON | NEON lane extract | unrolled scalar |
|---:|---:|---:|---:|---:|
| 8 | 0.0010 s | 0.0023 s | 0.0012 s | 0.0012 s |
| 64 | 0.0027 s | 0.0075 s | 0.0028 s | 0.0053 s |
| 256 | 0.0132 s | 0.0266 s | 0.0268 s | 0.0167 s |
| 1024 | 0.0576 s | 0.0851 s | 0.1001 s | 0.0567 s |
| 2048 | 0.1445 s | 0.1793 s | 0.1998 s | 0.1362 s |

(200 000 calls, minimum of 5 runs.) `UMaxV` has high latency on the A72 and
moving 64-bit lanes between vector and general registers stalls the pipeline,
so the requested 128-bit NEON path is a net wash at the whole-codec level; the
small measured gain comes from the exact early-exits that avoid `match_len`
calls. A scalar-only build (`-U__ARM_NEON`, `out/final/scalar_*.txt`) measured
a similar aggregate (+2.5% lz / +7.9% lzs), confirming that the NEON block is
not the source of the gain and that the remaining bottleneck is outside
`match_len` (hash probing, Huffman table construction and bit packing).

The delivered code keeps the NEON implementation because it was explicitly
requested and it is output-exact, but on this hardware it cannot deliver a
15% whole-encoder speedup without changing the compressed stream. Achieving
that target would require a different algorithm (e.g. changing which
candidates are probed, which necessarily changes output) or optimizing the
Huffman/packing half of `FLZ_compress`.

## Files

* `fastlz.c` — optimized codec
* `base/fastlz.c`, `base/fastlz.h` — pristine baseline
* `fastlz_matchlen.patch` — unified diff (patch to apply to core `fastlz.c`)
* `bench.c`, `bench_pair.c`, `ml_bench.c`, `prof.c` — harnesses
* `run.sh`, `run_all.sh`, `compare_scalar.sh` — drivers
* `out/final/*.txt` — all raw measurements
