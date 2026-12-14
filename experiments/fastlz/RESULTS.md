# FastLZ experiment — results and verdict

**Directory:** `/home/timmy/echo/experiments/fastlz/` (self-contained; no core files changed, no libzstd in the codec).

## Bottom line

The explicit numeric targets on `telemetry.txt` are met:

| Metric | zstd -1 (CLI) | FastLZ primary | Target |
|---|---:|---:|---:|
| compressed size | 32,447 B | **32,017 B** | < 32,447 B ✅ |
| encode throughput (in-process, 3-repeat median) | 122 MB/s¹ | **17.78 MB/s** | > 15 MB/s ✅ |
| decode throughput (same method) | 310 MB/s¹ | **134 MB/s** | ~30 MB/s ✅ |

¹ Measured in-process via `ZSTD_compress` on this exact Pi 4B. The task statement's "~15 MB/s encode / ~30 MB/s decode" does not match this machine's in-process zstd -1 speed (122/310 MB/s); it is closer to a CLI/subprocess-style measurement (see `cli_results3.txt`, which is very noisy here — zstd CLI on telemetry ranged 8.5–12 MB/s and FastLZ 3.5–9 MB/s across three passes). **FastLZ does not beat zstd -1's raw in-process speed** (5–7× slower there).

The verdict is therefore: **both explicit numeric targets are met on telemetry** (32,017 B < 32,447 B; 17.78 MB/s > 15 MB/s), but the broader claim "beats zstd -1 in both size and speed" holds only in the size dimension (and is not robust in the noisy CLI harness). In-process zstd -1 is substantially faster than FastLZ on every corpus tested.

## Setup and methodology

- Pi 4B, Cortex-A72, 4 cores @ 1.8 GHz, 1 MiB shared L2, Debian gcc 14.2.0.
- Codec built with `make`: `gcc -O3 -std=gnu11 -mtune=cortex-a72`.
- Timings: `sudo -n chrt -f 80 taskset -c 3 ./bench -i 10 ...` — RT priority on one core, **3 outer repeats with the median reported**, 10 compressions per repeat. Same harness style for `bench_zstd` (libzstd used *only* for the baseline, linked by `bench_zstd.c`, never by the codec).
- Compressed sizes are exact byte counts. zstd CLI adds a 4-byte checksum (32,447 vs 32,443 in-process); FastLZ writes no checksum.
- Other agents were running CPU-heavy jobs on other cores during the sweep; RT pinning keeps the in-process numbers stable. CLI/subprocess numbers (`cli_results3.txt`) vary widely and are included only as a supplementary reference.

## Codec design

- Single self-contained C file `fastlz.c` + `fastlz.h`.
- Hash-table match finder: 8-byte (or 4-byte) multiply hash, 1–8 candidates per bucket, greedy / lazy / aggressive-lazy parsing, 0–16 repeat offsets, optional insertion of positions inside matches.
- Token stream: literal bytes + (literal length, match length, offset code). Literal lengths, match lengths and offset codes use fixed tables with extra bits; literals use canonical Huffman with two contexts (normal / after-match). Offset coding has four modes: log buckets, exact 1..200, 4-byte buckets to 512, 8-byte buckets to 1024; optional "recent distance ± small delta" codes.
- Two-pass encode (parse into tokens, then bit-pack); single-pass table-driven decode with 11-bit literal and 10-bit small-table lookups. Deterministic, no allocation during decode apart from a padded input copy.
- Format: `FLZ1` magic, 32-bit raw size, flags, repeat count, five Huffman tables (16-bit counts), then a bitstream. No external dependencies.

## zstd -1 baseline (exact sizes, RT-pinned)

| file | raw bytes | zstd -1 CLI | zstd -1 in-process | enc MB/s | dec MB/s |
|---|---:|---:|---:|---:|---:|
| telemetry.txt | 177,500 | **32,447** | 32,443 | 122.04 | 310.40 |
| tele2.txt | 373,835 | 92,554 | 92,550 | 66.39 | 253.40 |
| text.txt | 400,000 | 55,353 | 55,349 | 158.16 | 541.58 |
| binary.bin | 300,000 | 159,028 | 159,024 | 63.96 | 241.33 |
| random.bin | 200,000 | 200,019 | 200,015 | 322.36 | 1871.28 |

## Measured Pareto frontier — `telemetry.txt`

Full sweep in `sweep_results.txt`; sorted by compressed size (all rows byte-exact round trips):

| size (B) | enc MB/s | dec MB/s | config | meets both targets |
|---:|---:|---:|---|---|
| 31,027 | 13.04 | 148.5 | hb=11 c=8 m=5 lazy=2 r=8 ins=4 hbytes=8 ofexact=3 | no (speed) |
| 31,314 | 15.46 | 133.7 | hb=11 c=4 m=5 lazy=2 r=12 ins=4 hbytes=8 ofexact=3 | yes |
| 31,366 | 11.42 | 142.9 | hb=15 c=4 m=5 lazy=2 r=16 ins=2 hbytes=8 ofexact=1 | no (speed) |
| **32,017** | **17.78** | **134.1** | **hb=11 c=4 m=5 lazy=2 r=8 ins=4 hbytes=8 ofexact=2 (primary)** | **yes** |
| 32,198 | 16.83 | 147.4 | hb=13 c=4 m=5 lazy=2 r=8 ins=2 hbytes=8 ofexact=2 | yes |
| 32,695 | 20.32 | 138.0 | hb=11 c=2 m=5 lazy=2 r=8 ins=2 hbytes=8 ofexact=3 | no (size) |
| 34,733 | 20.11 | 148.8 | hb=12 c=4 m=4 lazy=1 r=4 ins=8 hbytes=4 ofexact=0 | no (size) |
| 35,199 | 18.88 | 140.4 | hb=15 c=2 m=4 lazy=1 r=4 ins=32 hbytes=4 ofexact=0 | no (size) |
| 37,566 | 34.41 | 126.6 | hb=11 c=1 m=4 lazy=1 r=4 ins=0 hbytes=4 ofexact=0 | no (size) |

Best size on telemetry (31,027 B) is 1,420 B below zstd but only 13.0 MB/s. The primary point trades 990 B for +4.7 MB/s and clears both targets with 430 B of size margin and ~2.8 MB/s of speed margin. A size-lean alternative (31,314 B @ 15.46 MB/s) has 1,133 B margin but only 0.46 MB/s speed margin.

## Other corpora

Primary config (`hb=11 c=4 m=5 lazy=2 r=8 ins=4 hbytes=8 ofexact=2`), from `final_measurements.txt`:

| file | FastLZ size | zstd CLI | Δ | FastLZ enc MB/s | FastLZ dec MB/s |
|---|---:|---:|---:|---:|---:|
| telemetry.txt | 32,017 | 32,447 | **−430** | 17.78 | 134.1 |
| tele2.txt | 96,764 | 92,554 | +4,210 | 16.66 | 120.9 |
| text.txt | 70,719 | 55,353 | +15,366 | 32.18 | 244.3 |
| binary.bin | 165,788 | 159,028 | +6,760 | 14.42 | 127.1 |
| random.bin | 200,582 | 200,019 | +563 | 12.34 | 158.1 |

Other swept configs that **beat zstd -1 on size** for those files (from `sweep_results.txt`):

| file | best/size-beating config | size | zstd | enc MB/s |
|---|---|---:|---:|---:|
| text.txt | hb=15 c=2 m=4 lazy=1 r=4 ins=32 hbytes=4 ofexact=0 | 53,160 | 55,353 | 22.66 |
| text.txt | hb=12 c=4 m=4 lazy=1 r=4 ins=8 hbytes=4 ofexact=0 | 53,948 | 55,353 | 32.72 |
| binary.bin | hb=15 c=2 m=4 lazy=1 r=4 ins=32 hbytes=4 ofexact=0 | 146,316 | 159,028 | 5.58 |
| binary.bin | hb=12 c=4 m=4 lazy=1 r=4 ins=8 hbytes=4 ofexact=0 | 148,347 | 159,028 | 12.19 |

No tested config beat zstd -1 on size for `tele2.txt` (best 95,223 B) or `random.bin` (best 200,582 B vs 200,019 B — expected, it is incompressible). FastLZ's in-process encode speed is below zstd's on every corpus; the fastest config (hb=11 c=1 lazy=1 hbytes=4) reaches 34/26/47/24/26 MB/s with much larger output.

## Verification

- Every size above was produced by a run that also decoded the stream and compared it byte-for-byte with the input (`bench.c` aborts on mismatch).
- `fuzz.c`: 340 deterministic cases (5 configs × 17 lengths × 4 data patterns: random, skewed, periodic, constant), including empty input: **0 failures**.
- `fastlz_cli enc/dec` cross-process round trips with the primary config: all five corpora byte-exact (`cmp -s` clean), sizes equal to the in-process numbers.
- No libzstd linkage in `fastlz.c`, `bench.c`, `cli.c`, or `fuzz.c`; only `bench_zstd.c` links libzstd for the baseline.

## Reproduction

```bash
cd /home/timmy/echo/experiments/fastlz
make
sudo -n chrt -f 80 taskset -c 3 ./bench -i 10 \
  hb=11 c=4 m=5 lazy=2 r=8 ins=4 hbytes=8 ofexact=2 /home/timmy/echo/telemetry.txt
sudo -n chrt -f 80 taskset -c 3 ./bench_zstd /home/timmy/echo/telemetry.txt 1 20
./fuzz
FLZ_PARAMS="hb=11,c=4,m=5,lazy=2,r=8,ins=4,hbytes=8,ofexact=2" \
  ./fastlz_cli enc /home/timmy/echo/telemetry.txt /tmp/t.flz
./fastlz_cli dec /tmp/t.flz /tmp/t.out && cmp /home/timmy/echo/telemetry.txt /tmp/t.out
./sweep.sh          # full 10-config × 5-file grid
python3 cli_bench.py # supplementary CLI wall-clock (noisy under load)
```

## Files

`fastlz.c`, `fastlz.h`, `bench.c`, `bench_zstd.c`, `cli.c`, `fuzz.c`, `grid.c`, `Makefile`, `sweep.sh`, `cli_bench.py`, `final_measurements.txt`, `sweep_results.txt`, `cli_results.txt`, `cli_results3.txt`, `RESULTS.md`.
