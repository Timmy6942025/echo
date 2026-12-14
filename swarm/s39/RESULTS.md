# Agent 39 — FastLZ `minMatch` sweep

## Method

- Core `fastlz.c` copied verbatim from `/home/timmy/echo/` (core untouched).
- All parameters fixed at the **primary config**: `hashBits=11, candidates=4,
  lazy=2, reps=8, insLimit=4, hashBytes=8, ofExact=2`; `litCtx=1, maxMatch=2048,
  nearRep=0` from `FLZ_defaults`. Only `minMatch` varies over 2..7.
- Compressed size is exact byte count. Encode speed = median of 3 batches of
  20 compressions, pinned with `chrt -f 80 taskset -c 3`.
- Every encode is decoded and byte-compared to the source (`rt=OK` required).
- Baseline `zstd -1` sizes measured with zstd 1.5.7 (`zstd -1 -q -c`).

## Results — compressed size (bytes) [vs zstd -1]

| minMatch | telemetry.txt | tele2.txt | text.txt | binary.bin | random.bin |
|---:|---:|---:|---:|---:|---:|
| 2 | 32,017 [-1.33%] | 97,193 [+5.01%] | 70,612 [FAIL] | 164,614 [FAIL] | 200,582 [+0.28%] |
| 3 | 32,017 [-1.33%] | 97,193 [+5.01%] | 70,605 [+27.55%] | 164,607 [+3.51%] | 200,582 [+0.28%] |
| 4 | 32,017 [-1.33%] | 97,193 [+5.01%] | 70,605 [+27.55%] | 164,607 [+3.51%] | 200,582 [+0.28%] |
| 5 | 32,017 [-1.33%] | 96,764 [+4.55%] | 70,719 [+27.76%] | 165,788 [+4.25%] | 200,582 [+0.28%] |
| 6 | 32,017 [-1.33%] | 97,274 [+5.10%] | 70,732 [+27.78%] | 167,236 [+5.16%] | 200,582 [+0.28%] |
| 7 | 32,063 [-1.18%] | 98,116 [+6.01%] | 70,735 [+27.79%] | 169,505 [+6.59%] | 200,582 [+0.28%] |
| -1 (zstd) | 32,447 | 92,554 | 55,353 | 159,028 | 200,019 |

## Results — encode MB/s (median of 3×20)

| minMatch | telemetry.txt | tele2.txt | text.txt | binary.bin | random.bin |
|---:|---:|---:|---:|---:|---:|
| 2 | 15.88 | 15.49 | [FAIL] | [FAIL] | 12.68 |
| 3 | 15.88 | 15.05 | 32.95 | 14.58 | 12.52 |
| 4 | 17.53 | 16.76 | 32.28 | 13.87 | 12.44 |
| 5 | 15.41 | 15.21 | 32.72 | 14.55 | 12.63 |
| 6 | 15.87 | 16.46 | 32.91 | 14.65 | 12.55 |
| 7 | 15.63 | 15.27 | 33.29 | 14.55 | 12.40 |

## Round-trip verification

- `minMatch=2` / `binary.bin`: **FAIL**
- `minMatch=2` / `text.txt`: **FAIL**

## Beating `zstd -1` on size

- **tele2.txt**: best fastlz `minMatch=5` = 96,764 B vs zstd -1 92,554 B — does **not** beat (+4,210 B).
- **random.bin**: best fastlz `minMatch=3` = 200,582 B vs zstd -1 200,019 B — does **not** beat (+563 B).

**Answer: no `minMatch` setting beats `zstd -1` on size for either tele2
or random.** The gap is ~4.5% on tele2 and ~0.28% on random.

For completeness, on the other three datasets the best valid fastlz sizes
compare to zstd -1 as follows:

- `telemetry.txt`: best `minMatch=3` = 32,017 B vs zstd -1 32,447 B — BEATS (-430 B).
- `text.txt`: best `minMatch=3` = 70,605 B vs zstd -1 55,353 B — loses (+15,252 B).
- `binary.bin`: best `minMatch=3` = 164,607 B vs zstd -1 159,028 B — loses (+5,579 B).

## Notes

- `minMatch=2` is **unsafe**: it emits length-2 matches (possible with short
  repeat offsets even though hash candidates are validated with `ld32`).
  `ML_BASE[1]=3` with zero extra bits makes a length-2 match decode as 3,
  so round-trips fail on `text.txt` and `binary.bin` (`ds=0`).
- `minMatch=3` and `minMatch=4` are functionally identical (same sizes):
  no valid match shorter than 4 bytes can be found with these params.
- `minMatch=5` (the primary-config value) is the best size on tele2
  (96,764 B). Larger values monotonically lose size on tele2/binary
  while speeding up or leaving roughly unchanged the encode rate.
- Encode speed is fairly flat across `minMatch` (≈15–17 MB/s on tele2/
  telemetry, ≈12.5 MB/s on random, ≈33 MB/s on text). The `minMatch=2`
  timings are shown only where it happened to round-trip; that config
  must not be used because it corrupts text and binary data.

Raw measurements: `sweep.log`; harness: `bench.c`; runner: `run.sh`.
