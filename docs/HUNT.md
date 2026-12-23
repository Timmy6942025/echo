# A6 hunt log

Ratio is bounded (see the entropy note at the end); other dimensions are
measured per class.  Best honest factors: 5,183x (regular 1 Hz u32
timestamp column), 3,019x (8-byte timestamp+sequence records), 127.7x
(1 Hz ms timestamp column), 37.3x (8-byte timestamp+sequence records with
5% gaps), 27.0x (8-byte timestamp + two slow sensor channels), 12.4x
(jittered ms timestamps), 10.0x (8-byte timestamp + two ±1 sensor walks),
3.3x (parallel encode on 4 cores), 3.5x (session at 64 B messages vs
dictionary zstd, fair; 7.6x vs plain per-message zstd), 2.0x (JSON), 1.9x
(SQL), 1.8x (machine text), 1.6x (64 MiB memory cap), 1.15x (enwik9
ratio).  The >=10x factors are on regular-interval binary timestamps/
counters and fixed-size telemetry records (twentieth/twenty-first hunts):
low-entropy fixed-width fields where zstd -22 is 2-8x above raw and Echo's
numeric/stride models approach the entropy floor.  13.7x appears on
degenerate zero data.

First hunt (backup-class tar of the working tree, 2.74 GB):
zstd -22 --long already reaches 287.4 MB (9.5x below raw), so a
10x-over-zstd ratio there would need 28.7 MB, far below the unique
content. Long-range redundancy is zstd's home turf once its window
is large; the promising classes stay structured machine data and
scaling, and the hunt continues.
Second hunt (2026-12-15): degenerate/sparse classes.  10 MB of
zeros: echo 25 B vs zstd -22 342 B = 13.7x (the first measured
10x), but the class is degenerate.  10 MB of a repeating 256-byte
pattern: 870 vs 1,155 = 1.33x.  Mixed sparse+content does not hold
10x (the content dominates).
Third hunt (2026-12-15): binary/source mix, Silesia samba 4 MB
slice: echo auto 672,444 vs zstd -22 671,622 = 0.999x (no
advantage; recorded so the class is not re-tried blindly).
Fourth hunt (2026-12-15): the memory-budget dimension, 8 MB
enwik8 under ulimit -v.  At a 128 MiB cap echo auto gives
2,082,697 B while zstd -12 and above fail and the best fitting zstd
is -9 at 2,644,556 B (1.27x).  At a 64 MiB cap echo ppm gives
2,115,606 B while zstd -3 and above fail and zstd -1 fits at
3,443,447 B (1.63x).  Echo survives tighter caps, but the ratio
advantage at a matched cap is 1.3-1.6x, not 10x.
Fifth hunt (2026-12-15): record/log/CSV machine text vs zstd -22:
csv.txt 161,662 vs 271,152 (1.68x), logs.txt 97,219 vs 129,057
(1.33x), telemetry.txt 13,663 vs 24,134 (1.77x).  Consistently
ahead, nowhere near 10x.
Sixth hunt (2026-12-15): the random-access streaming dimension
(Echo's session: every message independently decodable, model
shared).  112 KB of 2000 small JSON messages, `senc2 MS fast chdr`.
Against zstd per independent message (no shared state possible):
64 B messages 19,949 vs 126,000 = 6.3x; 256 B 9,116 vs 31,536 =
3.5x; 1 KB 5,999 vs 7,920 = 1.3x.  Against one zstd -19 stream:
0.38x at 64 B (the session framing dominates), 0.79x at 256 B,
and a WIN 1.26x at 1 KB (5,999 vs 7,566).  Best representative
factor so far: 6.3x, on a dimension zstd cannot serve at all.
Seventh hunt (2026-12-15): the session dimension made fair -
zstd can share state too, via a trained dictionary.  112 KB of
2000 small JSON messages, `senc2 64`, per-message zstd -19:
plain 124,470 B, with a 16 KiB trained dictionary 57,175 B.
Echo session: fast 19,949, max 19,932 (senc2 takes fast/lite/numeric/byte only;
64 B: the model barely adapts inside one message - an earlier
note said ppm here, but senc2 ignores an unknown token).  So the honest
factors are 6.2x vs dictionary-less zstd but only 2.9x vs
dictionary-assisted zstd.  The 6.3x figure was the optimistic
framing; 2.9x is the fair one.
Eighth hunt (2026-12-15): the same fair form at 1 KB messages
(1000 x 1 KB of enwik8).  Echo session: fast 314,023, max 313,875.
Per-message zstd -19: plain 557,058 (1.77x), with a trained
112 KiB dictionary 329,267 (1.05x).  The session advantage shrinks
as messages grow - dictionaries work better with more content -
so the fair session result is 2.9x at 64 B and 1.05x at 1 KB.
Ninth hunt (2026-12-15): the same fair form at 10x the corpus
(10,000 x 1 KB from enwik8).  Echo session: fast 3,188,614,
max 3,187,916.  Per-message zstd -19: plain 5,725,599 (1.80x),
with the 112 KiB dictionary 3,864,690 (1.21x).  The fair factor
grows with corpus size (1.05x at 1 MB, 1.21x at 10 MB) as the
capped dictionary runs out of reach, but stays far from 10x.
Tenth hunt (2026-12-15): executables, after auto began filtering
them by default (SPEC 42).  vs zstd -22: binary.bin (ELF .so)
112,459 vs 128,174 = 1.14x; /bin/bash 484,600 vs 546,647 = 1.13x.
After the BIN-context follow-up (SPEC 43): binary.bin 110,364 =
1.16x, /bin/bash 479,001 = 1.14x.
This class used to LOSE to zstd -22 (elza+BCJ was -7% below it);
the BCJ default flipped it to a win.  Still not 10x.
Eleventh hunt (2026-12-15): objects and static archives, auto
(now BCJ-filtered) vs zstd -22: libcrypto.a 12.2 MB 2,677,973 vs
2,715,852 = 1.01x; gcrt1.o 771 vs 842 = 1.09x.  Parity again.
Twelfth hunt (2026-12-15): integer time series (delta-friendly
database/sensor columns) vs zstd -22: 2M monotone u64 timestamps
(16 MB) numeric 2,516,275 vs 4,226,010 = 1.68x; 2M-value int32
random walk (8 MB) 1,748,603 vs 2,298,325 = 1.31x.  numeric wins
internally (auto picks it) but the factor vs zstd stays under 2x.
Thirteenth hunt (2026-12-15): session overhead itself, 10 MB of
1 KB messages: session max 3,187,916 vs single-stream max
3,015,448 = +5.7% (session fast 3,188,614 vs single fast
3,017,560, same +5.7%).  That is the measured price of independent
per-message decodability - framing plus the reset of cross-message
context - not a 21% tax (an earlier comparison mistakenly set the
session against single-stream ppm).
Fourteenth hunt (2026-12-15): structured binary classes vs
zstd -22: Silesia osdb (database, 10 MB) auto 2,482,523 vs
3,100,177 = 1.25x; Silesia xml (5.3 MB) 444,659 vs 453,209 = 1.02x.
The 1-2x band again.
Fifteenth hunt (2026-12-15): JSON and source code vs zstd -22:
json.txt 25,165 vs 50,896 = 2.02x; 8 MB of generated JSONL
450,416 vs 862,500 = 1.91x; source.txt 53,796 vs 56,141 = 1.04x.
JSON is the best non-session class measured (schema repetition),
source code is at parity.
Sixteenth hunt (2026-12-15): SQL dump (3.4 MB of INSERT rows) auto
223,072 vs zstd -22 405,934 = 1.82x.  Structured records keep
landing at 1.8-2.0x.
Seventeenth hunt (2026-12-15): base64 text (1.4 MB, MIME-style
76-column wrap) auto 360,205 vs zstd -22 441,013 = 1.22x.
Eighteenth hunt (2026-12-15): UTF-16LE text (800 KB, Windows-style
wide chars) auto 45,474 vs zstd -22 48,165 = 1.06x.
Bound (2026-12-15, bench/proof_impossible.py): a 10x ratio win needs
zstd_size/10 >= source entropy.  On 200 KB of uniform random bytes
the floor is exact (200,000 B) and the target is 20,002 B - a
rigorous impossibility, and the same check fails on every corpus
in the tree.  Ratio 10x can only exist where zstd is already 10x
above entropy, which measured data does not contain; the honest
hunt therefore continues on non-ratio dimensions (parallel
throughput is the strongest).


Nineteenth (2026-12-16): the ESP/2 v4 lean header (SPEC 48) shrinks the
64 B JSON session from 19,932 to 16,432 B, so the fair factors rise to
7.6x vs plain per-message zstd and 3.5x vs dictionary-assisted zstd -
the best honest representative factor so far.


Twentieth hunt (2026-12-22): regular-interval binary timestamps and
counters (new class: columnar time-series / binary log / index columns).
The twelfth hunt measured monotone u64 timestamps with random increments
(1.68x); this class is the regular-interval case: fixed-width timestamps
or counters whose step is constant or nearly constant (1 Hz, 10 Hz,
100 Hz, 1 kHz; with gaps, drift or jitter).  zstd -22 sees fixed-width
records whose bytes cycle or increment; its LZ77 finds no matches and FSE
codes the bytes at 2-8x above raw.  Echo auto detects the 16-bit lanes
(numeric profile, lanes 2 or 4) or transposes the record stride (stride
profile + MAX CM), and its adaptive coder approaches the true entropy
(often ~0 bits/value for a constant step).  All numbers on 1 MiB files
(256K u32 or 128K u64/records), zstd 1.5.7 -22, Echo auto (non-LTO build
of aac778e9; sizes are model-determined and build-independent), roundtrip
verified.  Generator: `python3 bench/gen_hunt.py /tmp/hunt` (pure stdlib,
deterministic); commands: `zstd -q -22 -c /tmp/hunt/<f> | wc -c` and
`./echo enc /tmp/hunt/<f> /tmp/out auto`.

| workload | raw | zstd -22 | echo auto | factor | echo profile |
|---|---:|---:|---:|---:|---|
| ts32_1hz (u32 1 Hz) | 1,048,576 | 212,500 | 41 | 5,183x | numeric lanes=2 |
| ts32_gaps (1 Hz, 5% gaps) | 1,048,576 | 267,179 | 14,146 | 18.9x | numeric lanes=2 |
| ts32_gaps1 (1 Hz, 1% gaps) | 1,048,576 | 266,378 | 3,701 | 72.0x | numeric lanes=2 |
| ts32_gaps10 (1 Hz, 10% gaps) | 1,048,576 | 267,723 | 25,040 | 10.7x | numeric lanes=2 |
| ts32_drift (1 Hz, 0/1/2 steps) | 1,048,576 | 266,298 | 9,331 | 28.5x | numeric lanes=2 |
| ts32_ms (u32 ms 1 Hz, +1000) | 1,048,576 | 466,403 | 3,653 | 127.7x | numeric lanes=2 |
| ts32_ms_jit1 (ms 1 Hz ±1 ms) | 1,048,576 | 769,141 | 64,732 | 11.9x | stride |
| ts32_ms_jit05 (ms 1 Hz ±0.5 ms) | 1,048,576 | 759,578 | 61,075 | 12.4x | stride |
| ts32_10hz_ms (ms 10 Hz, +100) | 1,048,576 | 464,139 | 632 | 734x | numeric lanes=2 |
| ts32_100hz_ms (ms 100 Hz, +10) | 1,048,576 | 123,350 | 154 | 801x | numeric lanes=2 |
| ts32_1khz_us (us 1 kHz, +1000) | 1,048,576 | 560,614 | 3,648 | 153.7x | numeric lanes=2 |
| ts64_1hz (u64 ns 1 Hz) | 1,048,576 | 450,041 | 6,705 | 67.1x | stride |
| ts64_gaps (u64 ns 1 Hz, 5% gaps) | 1,048,576 | 455,207 | 74,726 | 6.1x | stride |
| i16_ramp (512K int16 ramp) | 1,048,576 | 131,169 | 20 | 6,558x | numeric lanes=1 |
| i32_ramp100 (int32 +100) | 1,048,576 | 465,519 | 636 | 732x | numeric lanes=2 |
| f32_linear (float32 linear ramp) | 1,048,576 | 108,693 | 3,769 | 28.8x | stride |
| f64_linear (float64 linear ramp) | 1,048,576 | 45,545 | 5,833 | 7.8x | stride |

The factor is honest but the class is low-entropy: zstd is 2-8x above raw
and Echo is at the entropy floor (the Bound is not violated - this is
exactly the "zstd far above entropy" case).  The >=10x factors hold on
pure timestamp/counter columns (10.7x-5,183x) and on fixed-size telemetry
records whose deterministic timestamp/counter fields dominate (below);
adding high-entropy fields or floats dilutes the factor below 10x.

Twenty-first hunt (2026-12-22): fixed-size binary telemetry and log
records (new class).  8-byte records (u32 timestamp + two int16 sensor
channels), 12/16-byte telemetry frames (timestamp + slow sensors +
status), 16-byte log records (timestamp + sequence + event id + flags +
constant payload).  Echo numeric lanes=4 aligns with the four 16-bit
words of an 8-byte record; stride+CM handles 12/16-byte records.  Same
generator and commands as the twentieth hunt.

| workload | raw | zstd -22 | echo auto | factor | echo profile |
|---|---:|---:|---:|---:|---|
| tsrec8 (u32 ts + u32 seq) | 1,048,576 | 156,997 | 52 | 3,019x | numeric lanes=4 |
| tsrec8_gaps (ts 5% gaps + seq) | 1,048,576 | 267,177 | 7,163 | 37.3x | numeric lanes=4 |
| tsrec8_sensors (ts + 2 ±1 walks) | 1,048,576 | 329,845 | 32,825 | 10.0x | numeric lanes=4 |
| tsrec8_sensors_slow (ts + 2 slow walks) | 1,048,576 | 223,063 | 8,261 | 27.0x | numeric lanes=4 |
| tsrec8_sensors_gaps (ts 5% gaps + 2 walks) | 1,048,576 | 331,105 | 39,936 | 8.3x | numeric lanes=4 |
| tsrec8_ts_temp_status (ts + walk + status) | 1,048,576 | 233,834 | 18,529 | 12.6x | numeric lanes=4 |
| tsrec16_6sensors (ts + 6 slow sensors) | 2,097,152 | 340,249 | 36,893 | 9.2x | stride |
| telemetry_frame16 (16 B: ts + 4 slow sensors + status) | 1,048,576 | 142,098 | 14,192 | 10.0x | stride |
| telemetry_col (columnar same) | 1,048,576 | 91,315 | 14,549 | 6.3x | stride |
| sensor_frame12 (12 B: ts + 3 slow sensors + status) | 786,432 | 124,254 | 11,191 | 11.1x | stride |
| logrec16 (16 B: ts + seq + event + flags + const) | 1,048,576 | 152,207 | 18,948 | 8.0x | stride |

The >=10x holds for aligned 8-byte telemetry frames (10.0x-27.0x), 12-byte
frames (11.1x), 16-byte telemetry frames (10.0x), and timestamp+sequence
records (37.3x-3,019x); it falls to 6.3x-9.2x when a high-entropy field
(event id, fast sensor walks, 6-sensor stride misalignment) or a columnar
layout (zstd matches slow-walk runs) dilutes it.  Not universal for
telemetry, but the aligned 8-byte frame is a common real format (u32
timestamp + two int16 channels).

Twenty-second hunt (2026-12-22): negative classes - float/scientific
arrays, 2D grids, PCM audio, point clouds, bit-packed ADC.  Same generator
and commands; Echo auto vs zstd -22 on raw data.

| workload | raw | zstd -22 | echo auto | factor |
|---|---:|---:|---:|---:|
| f32_sine (256K float32 sine + noise) | 1,048,576 | 881,070 | 502,892 | 1.75x |
| f32_walk (float32 random walk) | 1,048,576 | 522,033 | 365,905 | 1.43x |
| f32_grid (512x512 float32 2D field) | 1,048,576 | 899,110 | 547,097 | 1.64x |
| f64_sine (128K float64 sine + noise) | 1,048,576 | 945,069 | 740,094 | 1.28x |
| grid16_terrain (512x512 int16 2D field) | 524,288 | 355,971 | 148,874 | 2.39x |
| pcm16_audio (512K int16 440 Hz + dither) | 1,048,576 | 912,531 | 1,048,580 | 0.87x |
| pc_f32 (85K XYZ float32 point cloud) | 1,044,480 | 952,704 | 857,748 | 1.11x |
| adc12_sine (512K 12-bit packed sine) | 786,432 | 378,795 | 276,617 | 1.37x |
| adc12_walk (512K 12-bit packed ±1 walk) | 786,432 | 131,857 | 93,706 | 1.41x |
| adc12_slow (512K 12-bit packed slow drift) | 786,432 | 21,690 | 15,322 | 1.42x |

No 10x.  zstd -22 is already 1.1-2.1x on raw float32/float64/grid/audio/
point-cloud data; byte-shuffle and delta transforms improve zstd by up to
1.7x (f32_sine 881,070 -> 509,048 with xor+shuffle, 548,518 with delta
varint) but the true entropy is 15-18 bits/sample, so the ceiling is ~2x
over zstd.  Bit-packed 12-bit ADC is 2.1x (sine), 6.0x (walk), 36.3x
(slow drift) for zstd; unpacked numeric is 1.4x better than zstd, not 10x.
PCM audio is an auto gap: auto falls back to raw (1,048,580 B, 0.87x vs
zstd) because numeric_like() requires 90% of 16-bit deltas within ±255
while audio deltas are ~±1000; the explicit `delta` profile is 585,304 B
(1.56x over zstd) and `varint` 591,582 B (1.54x).  Recorded so these
classes are not re-tried blindly; a broader delta gate in auto is a
separate 1.5x opportunity, not a 10x one.

Twenty-third hunt (2026-12-22): error resilience / lossy transport (new
mechanism: session FEC + resync; the earlier session hunts measured size
only).  256 KiB of 512 x 512 B messages from text.txt; Echo `senc2 512
fast chdr4` vs zstd -19 per-message with a 16 KiB trained dictionary
(94,960 B) and zstd single stream (40,723 B).  Echo sizes: plain sync50
73,419 B; fecm8 sync50 89,773 B; fecq8 sync50 106,127 B; fecq8 nosync
63,275 B; fecm8 nosync 53,282 B.
- 1% frame loss (3 seeds): plain sync50 recovers 65-93% of messages;
  fecm8/fecq8 sync50 recover 99-100%; zstd per-message recovers 99% (the
  rest needs retransmission); zstd single frame loses the tail after the
  first loss.
- 5% loss: fecq8 sync50 85-100%; fecm8 sync50 62-79%; plain sync50 20-41%.
- 1 corrupted byte: Echo sync50 recovers ~90% (resyncs at the next sync
  frame); Echo nosync recovers only the prefix before the corruption
  (10% / 50%); zstd single frame with checksum fails entirely (0 bytes);
  zstd per-message+dict loses only the corrupted message (99.8%).
Fair factor: Echo fecm8 sync50 is 1.06x smaller than zstd per-message+dict
and repairs 1% loss without retransmission, but zstd per-message framing
is better on corruption (99.8% vs 91.4%) and needs no FEC overhead.  No
10x in this dimension under fair framing; the 0%-vs-90% corruption
recovery only holds against zstd single-frame usage, which is not the fair
equivalent.

Design note (2026-12-22): fixed-width delta transform for 32/64-bit lanes.
Echo's delta/varint/numeric transforms are 16-bit only; the timestamp
class shows the gap on 64-bit and jittered 32-bit columns.  Prototype
(Python transform + existing Echo auto, exact roundtrip, lab files with
the same distributions as the generator):
- ts64_gaps (u64 ns 1 Hz + 5% gaps): raw Echo auto 74,726 B (6.1x vs zstd
  455,207) -> delta zigzag varint 7,750 B (58.7x).
- ts32_ms_jit1 (u32 ms 1 Hz ±1 ms): raw Echo auto 64,732 B (11.9x vs zstd
  769,141) -> delta int16 59,938 B (12.8x).
- tsrec12 (12-byte ts+seq+2 slow sensors): per-field delta 4,426 B (43.6x
  vs zstd 192,852).
- ts64_1hz: raw Echo auto 6,705 B (67.1x) -> delta varint 53 B (8,491x).
- i16_ramp: raw Echo auto 20 B (6,558x) -> delta bytes 13 B (10,090x).
Design: a new profile (or auto trial) that samples the input for a fixed
width w in {2,4,8} and lane count L in {1,2,4,8}, computes per-lane deltas,
codes them as zigzag varints (or fixed-width deltas) and runs the existing
MAX/auto backend; strict-< admission in auto so no existing stream changes.
This would extend the >=10x timestamp/counter win to 64-bit and jittered
columns and to 12/16-byte records.  Not implemented here (cli.c/echo.c are
shared with other tracks; design reported for Wave 2).
