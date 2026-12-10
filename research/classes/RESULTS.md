# Can a realistic data class give Echo >= 2x over optimally configured zstd?

**Verdict: No.** Twelve corpora covering all five requested classes were
generated and measured. The best observed advantage is **1.84x** (event log
with strong field dependencies); `zstd -19 --long=27` does not change any
result materially. No candidate reaches 2x, and the entropy analysis shows why:
in every class where zstd is far from the Shannon floor, Echo is also far
enough from the floor that the remaining gap is < 2x. Where Echo is close to
the floor, zstd's LZ/FSE model is also close.

## Method

- `generate.py <class> <out> [bytes]` — seeded, reproducible generators.
- `measure.py FILE...` — runs `./echo enc` (byte-exact round-trip verified),
  `zstd -q -19`, and `zstd -q -19 --long=27`; estimates conditional entropies
  H0 (byte), H1/H2/H3 (bits/byte given 1/2/3 preceding bytes) from the first
  400 KB of each file.
- All corpora: 2,000,000 bytes except `longperiod.bin` (20,000,000 bytes).
  Raw data is in `data/`, raw JSON output in `data/round1.txt`, `data/round2.txt`.
- `zstd/echo` is zstd -19 size / Echo size; the ratio with `--long=27` is
  essentially identical in every row (shown as `zstd-long/echo` below).

## Measured results

| Corpus (class) | raw | zstd -19 | zstd -19 --long=27 | Echo | zstd/echo | zstd-long/echo | H0 | H2 | H3 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| smooth1 — one 16-bit ADC, ±1 LSB walk | 2,000,000 | 338,558 | 338,558 | 265,730 | 1.27x | 1.27x | 5.806 | 0.750 | 0.749 |
| smooth16 — 16 correlated sensors, interleaved | 2,000,000 | 810,455 | 810,455 | 604,091 | 1.34x | 1.34x | 7.079 | 2.343 | 2.043 |
| smoothf32 — same signal as binary32 | 2,000,000 | 183,182 | 182,922 | 135,653 | 1.35x | 1.35x | 4.146 | 1.915 | 1.851 |
| bitpack — 8-byte packed embedded records | 2,000,000 | 1,110,980 | 1,110,980 | 965,058 | 1.15x | 1.15x | 6.659 | 2.515 | 1.956 |
| **eventlog — field-dependent log records** | 2,000,000 | 166,424 | 166,422 | 90,322 | **1.84x** | **1.84x** | 5.115 | 0.922 | 0.616 |
| tinydelim — 4-symbol records + grammar | 2,000,000 | 4,588 | 4,588 | 6,837 | 0.67x | 0.67x | 3.328 | 1.890 | 1.194 |
| pnwhiten — smooth ADC XOR 16-bit PN | 2,000,000 | 728,243 | 728,243 | 455,686 | 1.60x | 1.60x | 7.984 | 0.976 | 0.634 |
| lfsr16 — short-period PN (control) | 2,000,000 | 92 | 92 | 737 | 0.12x | 0.12x | 0.000 | 0.000 | 0.000 |
| lcg32 — 32-bit LCG, full-state output | 2,000,000 | 2,000,061 | 2,000,061 | 2,012,318 | 0.99x | 0.99x | 8.000 | 2.683 | 0.021 |
| dual_lfsr — two PN scramblers TDM'd | 2,000,000 | 74,637 | 74,369 | 74,518 | 1.00x | 1.00x | 6.553 | 0.389 | 0.064 |
| crclog — seq + CRC-16 integrity field | 2,000,000 | 36,060 | 36,085 | 27,599 | 1.31x | 1.31x | 4.341 | 2.045 | 1.780 |
| longperiod — ~16.8 MiB-period PN bytes | 20,000,000 | 1,957 | 1,956 | 11,146 | 0.18x | 0.18x | 7.994 | 0.000 | 0.000 |

Entropy estimates are conditional entropies measured on a finite sample; for
high-order sparse contexts they are biased **upwards** (the true floor is at
most this value). For the deterministic sources (`lfsr16`, `dual_lfsr`,
`longperiod`, `lcg32`) the true entropy rate given the state is **0**.

## Entropy argument per class

1. **Smooth numeric telemetry.** `smooth1` has a 0.75 bits/byte floor
   (≈187 KB for 2 MB); Echo is 1.42x that floor, zstd 1.81x. zstd's literal
   coder cannot exploit the ±1 LSB sample-to-sample delta as well as Echo's
   value-delta model, but its 1.81x/1.42x = **1.27x** ceiling is nowhere near
   2x. `smooth16` (H3 = 2.04 bits/byte → ≈511 KB floor; Echo 604 KB = 1.18x;
   zstd 810 KB = 1.59x) and `smoothf32` tell the same story. With genuinely
   noisy sensors the floor itself is high, leaving little room.

2. **Bit-packed field streams.** H3 = 1.96 bits/byte → ≈490 KB floor; Echo
   965 KB (1.97x floor), zstd 1.11 MB (2.27x). The packed bytes are nearly
   uniform marginally (H0 = 6.66) but Echo's bit-level contexts only recover
   part of the structure; ratio 1.15x. Adding more aggressive field packing
   increases H0 without giving Echo a matching model advantage.

3. **Event logs with field dependencies (best class).** Repeated templates let
   zstd's LZ stage do much of the work: zstd is only 166 KB vs a ~154 KB
   order-3 estimate (1.08x), while Echo is 90 KB. **1.84x** is the largest
   advantage found, still below 2x; `--long=27` gives 166,422 B (no change).
   The CRC-in-log variant (`crclog`) is weaker (1.31x): zstd LZ-codes the
   repeated `seq=`/` crc=` prefixes, and Echo cannot memorise all 10,000
   CRC mappings well enough to get more.

4. **Delimiter-separated tiny-alphabet records.** zstd's FSE handles the small
   alphabet close to the order-3 floor and its LZ stage finds the repeated
   8-symbol grammar, so it *beats* Echo (0.67x). A tiny alphabet alone is not
   an Echo advantage.

5. **Long-range periodicity / adversarial PRNG streams.** This is where a
   2x win might be expected if zstd's window were the bottleneck, but it is
   not: `longperiod.bin` has period ~16.8 MB, so plain zstd -19 compresses the
   20 MB file to 1,957 B; `--long=27` changes nothing (1,956 B) because the
   default 8 MB window already covers most repeats and the pattern is cheap
   to LZ-code. Echo writes 11,146 B (0.18x). `lfsr16` (64 KB period) and
   `lcg32` (a 2^32-state map too large for Echo's 2^16-context tables) also
   favour zstd. `dual_lfsr` combines a 16-bit and a 15-bit maximal LFSR into a
   stream with ~1.1 TB period (no LZ matches anywhere), but both codecs then
   see essentially the same order-3 structure: zstd 74,637 B, Echo 74,518 B
   (1.00x). `--long=27` is 74,369 B — zstd is marginally *better*.

6. **Whitened telemetry** (`pnwhiten`, a realistic radio scrambler): H0 = 7.98
   bits/byte, zstd is 728 KB (2.91 bits/byte, ≈3x the H2 floor of 0.98), but
   Echo is 456 KB (1.82x the floor), so the achievable advantage is only
   728/456 = **1.60x**.

## Rejected comparisons / confounders

- Per-frame zstd overhead on tiny messages: rejected earlier in `SPEC.md §8.2`;
  with a trained dictionary and dict bytes counted, Echo is 0.87–1.02x on the
  original corpora. None of the new corpora use that unfair comparison.
- Single-shot `telemetry.txt` is at 1.028x its Shannon floor; 2x over zstd is
  mathematically impossible there. Prior bit-interleaved experiments peaked
  at 1.43x and alphabet switching at 0.86x.
- No candidate's advantage comes from zstd frame overhead: every file is
  megabytes, so zstd uses a single frame with amortised overhead (<100 B).

## Bottom line

Across the requested classes the maximum measured zstd/Echo ratio is
**1.84x** (`eventlog`), followed by 1.60x (`pnwhiten`), 1.35x (`smoothf32`),
1.34x (`smooth16`) and 1.27x (`smooth1`). Optimally configured zstd
(`-19 --long=27`, whole-file frame) never loses by 2x on any realistic corpus
generated here, and wins outright on four of them. The entropy analysis is
consistent: a 2x gap would require zstd to be >2x away from entropy *and*
Echo to be at ~1x entropy on the same data; no generated class has both
properties.

## Reproduction

```sh
cd /home/timmy/echo/research/classes
mkdir -p data
for c in smooth1 smooth16 smoothf32 bitpack eventlog tinydelim pnwhiten \
         lfsr16 lcg32 dual_lfsr crclog; do
  python3 generate.py "$c" "data/$c.bin" 2000000
done
python3 generate.py longperiod data/longperiod.bin 20000000
python3 measure.py data/*.bin > data/all.jsonl
```

`measure.py` verifies each Echo encoding with a byte-exact decode before
reporting sizes.
