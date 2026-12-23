# Measured performance vs zstd 1.5.7

All numbers measured on a Raspberry Pi 4B (Cortex-A72, 4 cores), single
thread unless stated.  Reproduce with `bench_pareto.py` (standard corpora,
see `corpora/README.md`) and `bench_scorecard.py` (project dimensions).

## Size, best point per file vs zstd's best level (1..22)

| corpus | echo wins | aggregate vs zstd best point |
|---|---|---|
| Canterbury (11 files) | 11/11 | **-21.6%** (404,790 vs 516,281 B at zstd best point; re-measured 2026-12-15) |
| Calgary (18 files) | 18/18 | **-14.3%** (789,636 vs 920,934 B at zstd --ultra -22; obj1 8,800 vs 9,832, obj2 66,281 vs 70,217; old auto 796,389 B = -13.5%, 16/18; SPEC 60) |
| Silesia (12 files) | 12/12 | **-12.0%** aggregate (46,557,913 vs 52,895,350 B at zstd -22, full re-measure 2026-12-15; each file: dickens 1.20x, mozilla 1.03x, mr 1.30x, nci 1.03x, ooffice 1.10x, osdb 1.25x, reymont 1.17x, samba 1.05x, sao 1.06x, webster 1.25x, xml 1.02x, x-ray 1.39x) |
| enwik8 (100 MB) | 1/1 | **-10.3% smaller** than zstd -22 (22,670,476 vs 25,272,471 B; PPM-v2 auto) |
| enwik9 (1 GB), `long` | 1/1 | **-5.2% vs zstd -22** (202,611,221 vs 213,721,214 B; auto re-measured 2026-12-15: 186,371,543 = ppmv2, not the stale 221,026,428) |
| enwik9 (1 GB), `ppmv2` | 1/1 | **-12.8% vs zstd -22** (186,371,543 vs 213,721,214 B; -7.9% vs `long`, exact roundtrip, 1.19 MB/s decode) |

`bin` profile (opt-in, id 25) on ooffice: 2,356,012 B = **-9.2% vs zstd -22**
(2,595,256 B).  Auto now reaches the same size on ooffice (2,356,012,
measured 2026-12-15), and auto also uses the BIN context set on detected
executables (SPEC 42-43), so the Silesia row above already reflects it.

`long` profile (opt-in, id 30) on samba: 3,815,774 B = **-2.0% vs zstd -22**
(3,894,675 B); nci -1.46%; enwik8 100 MB 23,218,632 B = **-8.1% vs
zstd -22**.  It races PPM against a long-range CM and keeps the smaller
payload, but auto's improved trials now beat it on the files above
(auto: samba 3,720,755; nci 1,614,070; enwik8 22,670,476).  Costs at
large inputs: up to ~220 MB more table memory than the shipped PPM
(128 MiB pool + 64 MB contexts + 32 MiB match tables, demand-paged -
2.9 MB peak at 512 B), a slower encode, and a slower 1 GB decode
(1,139 vs 840 s).

`nci` profile (opt-in, id 31) on nci: 1,614,070 B = **-3.1% vs zstd -22**
(1,664,988 B) - the first nci win. Fixed-column record contexts for
MDL/SDF data; also samba -4.5%, but enwik8 +12.2%, so it stays opt-in.
Since SPEC 44 auto runs a bounded NCI trial on record-like text and
reaches the same size on nci (1,614,070).

`auto` now closes both Calgary losses (SPEC 60): obj1 (a.out VAX
executable) uses the new VAX BCJ filter (filter id 5) with the BIN base
profile, 8,800 B vs zstd --ultra -22 9,832 B (-10.5%); obj2 (Mac
resource fork / 68k code) uses the new medium-binary elzaf auto trial,
66,281 B vs 70,217 B (-5.6%).  Calgary is 18/18, 789,636 B vs
920,934 B (-14.3%); the other 16 files are byte-identical.

`neural` profile (opt-in, id 34) on text.txt: 40,511 B = **-3.49% vs
`text`** (41,978 B) and **-8.3% vs zstd -19** (44,173 B); enwik8 8 MB
2,301,467 B payload (CLI 2,301,473 B, roundtrip exact) = -3.39% vs
`text` (2,382,213 B); enwik8 1 MB 293,813 B = -3.19% vs `text` and
-6.0% vs zstd -19 (312,705 B).  Decode Ir +0.01%
vs `text` (2,208,533,065 vs 2,208,304,679 on text.txt), peak RSS within
+-0.3 MB (VmHWM 10,200 vs 10,020 KiB decode on text.txt; 11,868 vs
11,536 KiB on enwik8 1 MB; the 4096-row APM2 table is +198 KiB).
Canterbury 11/11 smaller (-2.50% aggregate), Calgary 18/18 (-2.77%),
tests/data 13-file aggregate -1.50% (logs -4.97%, source -3.60%; only
bitstream.bin +0.42%).  MLP/feature expansion rejected with numbers
(SPEC 51).

## Fixed-width lane delta (profile 36, `fwdelta`, SPEC 54)

Auto's new bounded trial targets fixed-width binary columns (timestamps,
counters, telemetry records) where the 16-bit-only delta/varint/numeric
transforms left 64-bit and jittered lanes at 6-12x vs zstd -22.  On the
A6 hunt workloads (1 MiB, `bench/gen_hunt.py`, zstd 1.5.7 -22, roundtrip
verified):

| workload | zstd -22 | old auto | new auto | factor |
|---|---:|---:|---:|---:|
| ts64_gaps (u64 ns 1 Hz, 5% gaps) | 455,207 | 74,726 | **7,983** | **57.0x** |
| ts64_1hz (u64 ns 1 Hz) | 450,041 | 6,705 | **74** | **6,082x** |
| ts32_ms_jit1 (ms 1 Hz +/-1 ms) | 769,141 | 64,732 | **58,481** | **13.15x** |
| ts32_ms_jit05 (ms 1 Hz +/-0.5 ms) | 759,578 | 61,075 | **56,217** | **13.51x** |
| ts32_ms (ms 1 Hz, +1000) | 466,403 | 3,653 | **114** | **4,091x** |
| ts32_10hz_ms (ms 10 Hz, +100) | 464,139 | 632 | **114** | **4,071x** |
| ts32_1khz_us (us 1 kHz, +1000) | 560,614 | 3,648 | **112** | **5,006x** |
| ts32_gaps (1 Hz, 5% gaps) | 267,179 | 14,146 | **13,976** | **19.12x** |
| ts32_gaps10 (1 Hz, 10% gaps) | 267,723 | 25,040 | **23,072** | **11.60x** |
| sensor_frame12 (12 B ts+3 sensors+status) | 124,254 | 11,191 | **6,472** | **19.20x** |
| telemetry_frame16 (16 B ts+4 sensors+status) | 142,098 | 14,192 | **8,581** | **16.56x** |
| telemetry_col (columnar telemetry) | 91,315 | ~14,494 | **8,557** | **10.67x** |
| tsrec8_ts_temp_status (8 B ts+temp+status) | 233,834 | 18,529 | **18,443** | **12.68x** |
| f32_linear (float32 linear ramp) | 108,693 | 3,769 | **742** | **146.5x** |
| f64_linear (float64 linear ramp) | 45,545 | 5,833 | **670** | **68.0x** |
| pcm16_audio (512K int16 440 Hz + dither) | 912,531 | 1,048,580 | **517,769** | **1.76x** |

PCM audio was the auto gap noted in the hunt: auto previously fell back
to raw (0.87x vs zstd); the new trial is reached from the high-entropy
branch and picks order-2 w=2 L=1, giving 1.76x vs zstd (explicit `delta`
is 585,304 B = 1.56x), so no numeric_like broadening was needed.  The
unchanged rows (strict-< keeps the old winner) and the rejected variants
(fixed-width delta bytes, unconditional transpose, order-2 on
timestamps/records) are recorded in SPEC 54.  VmHWM on the hunt files:
encode 6,384-7,524 KiB, decode 4,968-5,224 KiB; text.txt auto 11,272 KiB
encode / 9,944 KiB decode (<= zstd -19 12,036 KiB).  tests/data golden
sizes are byte-exact and Canterbury's 11-file aggregate is unchanged at
404,790 B; Calgary is 16/18 wins, 796,389 vs zstd -19 921,073 B (-13.5%).

`prism` profile (opt-in, id 35) on structured records: a reversible
columnar transform (CSV / key=value log / JSONL) coded by the NCI_SG
backend.  vs Echo auto: tele2 33,718 vs 48,673 B (-30.7%), numeric.bin
46,912 vs 71,738 (-34.6%), json 19,275 vs 25,303 (-23.8%), logs 71,729
vs 93,233 (-23.1%), csv 148,607 vs 161,662 (-8.1%), telemetry 12,049 vs
13,083 (-7.9%); vs zstd -19: 2.25x (tele2), 3.47x (numeric), 2.64x
(json), 1.80x (logs), 1.82x (csv), 2.00x (telemetry).  Auto selects it
on record-like files via a bounded trial.  Decode is faster than the old
auto decode on all six (tele2 0.87 vs 7.57 s, json 0.68 vs 8.28 s, csv
4.98 vs 8.81 s under loadavg 12-27) because the backend decodes the
smaller transformed stream; the inverse transform adds 7-103 ms.  Peak
RSS is ~31 MB on tele2/numeric/logs/csv (vs old auto 31.6/58.7/32.6/
27.3 MB) and 9.3 MB on telemetry (size-gated NCI_SG tables).

## Speed (64 KiB text / 400 KB text, medians)

| | echo | zstd |
|---|---|---|
| fast tier size vs zstd -1 (Canterbury+Calgary) | **3.2% smaller aggregate, wins 24/29 files** (zfast 1,791,673 vs 1,851,025 B) | - |
| fast tier size vs zstd -1 (Silesia) | **4.1% smaller aggregate, wins 11/12 files** (zfast 70,300,382 vs 73,276,937 B; only nci loses, +4.3%) | - |
| fast tier size vs zstd -1 (enwik8, 96 MB) | **7.1% smaller** (zfast 37,774,158 vs 40,675,947 B) | - |
| fast encode (zfast/ZF4) | ~350 MB/s | ~476 MB/s (zstd -1) |
| fast decode (zfast/ZF4) | ~230-350 MB/s | ~600 MB/s (zstd -1); echo wins on telemetry |
| CM encode (auto/max) | 0.1-0.4 MB/s | 1.3 MB/s (zstd -19) |
| CM decode (auto/max) | 0.3-0.9 MB/s | 34-104 MB/s |
| parallel decode (4 threads, pturbo) | **1,005 MB/s** | 344 MB/s (single-threaded decoder) |
| parallel CM decode (blocki, 4 threads) | 2.21x at +1.2% size | - |
| parallel fast decode (Helix v5 ZF4, 1 MB blocks, 4 threads, 8 MB enwik8) | **4.33x critical-path scaling** (1T CPU 0.0637 s, 4T max thread 0.0147 s; 3,207,629 B = +0.343% vs zfast) | zstd -1: 3,443,447 B (+7.3% vs helix), single-thread decode 0.043-0.080 s CPU |
| elza decode (single stream, enwik8 8 MB) | **24.1 MB/s at 2,363,346 B** [1] | 84.7 MB/s at 2,365,824 B (zstd -19) |
| elza decode (gate files, CPU-time, SPEC 57) | **byte-identical rewrite: +25.6% enwik256k / +17.8% text.txt vs pre-rewrite elza** (median; min +20.8% / +19.2%); `elza64` codec 4: +25.7% / +21.1% vs pre-rewrite (min +26.3% / +22.1%) at +7 B (+0.016% / +0.009%) | - |
| aurora decode (single stream, enwik8 8 MB) | **105.4 MB/s median CPU (range 91.7-108.4) at 2,368,945 B**; 11.96 Ir/byte, 0.113-0.126 s wall incl. I/O under load ~15 (zf4 CLI baseline 70.8 MB/s CPU on the same box) | 84.7 MB/s at 2,365,824 B (zstd -19) |
| aurora decode (text.txt 400 KB) | **228-261 MB/s in-process, 150-199 MB/s CLI wall at 43,936 B** | 44,173 B (zstd -19) |
| zf5 decode (profile 38, 42-file portfolio) | **227.2 MB/s aggregate in-process (min of 3 reps, pinned core 1, load 7.2; second run 225.4), 30/42 files >=200 MB/s at 70,438,495 B aggregate** (zstd -1 78,523,202 B, -10.3%); enwik8 169.6, x-ray 150.9, sao 161.7, webster 183.7, mozilla 246.5, nci 295.4, samba 305.2, xml 437.2 MB/s; 10.39 Ir/byte enwik8 | zstd -1 78,523,202 B |
| aurora encode (8 MB enwik8, SPEC 65) | `aurora` 231 s wall (SPEC 61, load 12-14); `aurora:fast` **44.3 s wall median (51.1/37.5 s runs, load ~8-10; <=77 s gate), 33.28 s CPU median (2.35x vs `aurora` 78.28 s CPU on the same box) at 2,380,221 B (+0.48%)** | 1.3 MB/s (zstd -19) |
| elza decode (`elzai:1024`, 4 threads, 8 MB) | **67.7 MB/s at 2,566,125 B** (3.16x scaling; re-measured 2026-12-14 after copy vectorization, was 59.5) | - |
| elza encode (`elzai`, 4 threads, 2 MB blocks, 8 MB) | 0.037 MB/s | 1.3 MB/s (zstd -19) |
| elza encode (`elzaf`, fast variant) | **0.215 MB/s at +1.4% size** | 1.3 MB/s (zstd -19) |

The ratio/speed surface on enwik8 8 MB (one file, all measured):

| mode | size | encode | decode |
|---|---|---|---|
| auto (PPM v2) | 2,086,454 B | 0.28 MB/s | 1.96 MB/s |
| max (CM) | 2,428,477 B | 0.2-0.4 MB/s | 0.4 MB/s |
| elza, single stream | **2,363,346 B** | 0.01 MB/s | 24.1 MB/s [1] |
| `elzai:2048`, 4 threads | 2,488,066 B | 0.037 MB/s | **54.6 MB/s** |
| `elza64` vs rewritten `elzai` (gate files, CPU-time, SPEC 57) | +7 B (+0.016% text.txt, +0.009% enwik256k) | ~same (+-3%) | +0.0% enwik256k / +2.8% text.txt (median; vs pre-rewrite elza: +25.7% / +21.1%) |
| `elzaf:2048`, 4 threads | 2,523,564 B | 0.215 MB/s | 51.2 MB/s |
| zstd -19 | 2,365,824 B | 1.3 MB/s | 84.7 MB/s |

[1] This row predates the 2026-12-14 branchless range step.  In the
shipped LTO+PGO binary `elzai:1024` decoding 1 MB enwik8 measures 25.7
MB/s (21.0 before the change, +22%); the 8 MB single-stream rows have
not been re-measured.

elza is a large-input coder: on text below ~1 MB PPM (`auto`) is both
smaller and faster to encode, so `auto` stays the small-file path and
`elzai`/`elzaf` are for large inputs.

The DP pass count is a runtime knob (`elzai:KB:N`, `elzaf:KB:N`, 1..16;
default 2 / 1).  The encoder keeps the best parse over all passes, so
more passes never lose: 1 MB enwik8 306,817 B at 2 -> 305,596 at 8
(-0.40%), text.txt 42,928 -> 42,797, book1 264,840 -> 263,877, dickens
512 KB 163,528 -> 162,726.  Encode time scales with N (a ratio/encode
trade, why the default is unchanged).

## Aurora encode speed (codec 5, `aurora:fast`, SPEC 65)

`aurora:fast` is an explicit encode-speed preset on the same AUR2 format
and decoder; default `aurora` streams are byte-identical.  It uses a
shallower greedy finder (depth 8, nice 32, hashbits 18), DP depth 48 /
nice 128 / hashbits 18, a 29-entry length candidate list, tail 1, and an
adaptive DP pass count: 1 pass for text-like blocks (>=90% printable
ASCII/whitespace), 2 passes for binary blocks (where the greedy price
model is a poor fit).  Pure optimizations shared with the default preset:
8-byte match extension in the bt4 insert and path-free DP backtracking
(no 32 MB path array; tokens reversed in place).

8 MB enwik8 (8,388,608 B, worktree `-O3 -mcpu=native` harness, `taskset
-c 0`, interleaved runs, load ~8-10):

| mode | raw AUR2 | CLI container | encode CPU | encode wall | decode CPU median |
|---|---:|---:|---:|---:|---:|
| `aurora` | 2,368,925 B | 2,368,945 B | 78.28 s median (81.728/74.836) | 116.6/94.1 s | 111.00 MB/s (load ~8; 112.93/111.00/97.37) |
| `aurora:fast` | 2,380,201 B | 2,380,221 B | 33.28 s median (37.044/29.517) | 51.1/37.5 s (median 44.3) | 110.97 MB/s (load ~8; 114.34/110.97/90.23) |

Size: +11,276 B (+0.48%) vs `aurora` (gate <=2% = 2,416,324 B; met by
36,103 B), +0.61% vs zstd -19 2,365,824 B.  Encode: 2.35x CPU vs
`aurora` on the same box; wall median 44.3 s meets the <=77 s gate (5.2x
vs SPEC 61's 231 s wall under load 12-14; 6.9x if comparing to 231 s as
CPU).  The earlier dp32/64 fast preset measured 27.00 s CPU / 44.9 s wall
median under load ~8.5 (2.46x CPU); dp48/128 trades ~6 s CPU for the nci
fix.  Decode: CPU-time median 110.97 MB/s (load ~8; unchanged; gate
>=100 MB/s); final fast stream cachegrind is 109,399,037 Ir/decode =
13.04 Ir/byte vs 11.96 for `aurora` (+9.0%, more tokens/literals from
the 1-DP parse).  Under the heavier load ~8-10 of the final timing
window, dbench CPU medians were 82.84 (default) vs 76.77 (fast) MB/s
(load-depressed; Ir is unchanged).  VmHWM (harness maxrss): 8 MB `aurora` 183,836 KiB -> fast 170,484 KiB;
text.txt 25,404 -> 10,036 KiB; 1 MB 38,188 -> 23,056 KiB.  CLI VmHWM
(LTO `./echo`): 8 MB encode 170,580 KiB / decode 14,368 KiB; text.txt
encode 11,204 / decode 10,960 KiB; 1 MB encode 23,156 / decode 10,944
KiB (default SPEC 61: 8 MB encode 188,364 / decode 14,176; text.txt
encode 25,176 / decode 11,156).  LTO CLI encode wall under load ~9:
8 MB 45.81 s, text.txt 1.38 s, 1 MB 3.42 s.

text.txt (400,000 B): fast raw 43,987 B / CLI 44,006 B = +70 B (+0.16%)
vs `aurora` 43,936 B; 167 B smaller than zstd -19 44,173 B (-0.38%).
Encode CPU median 2.114 -> 0.916 s (2.31x, interleaved under load ~8-10;
earlier lower-load default 1.883 s, dp32/64 fast 0.765 s).  1 MB enwik8
slice (1,000,000 B): fast raw 299,153 B / CLI 299,172 B = +450 B
(+0.15%) vs `aurora` raw 298,722 B; encode CPU median 5.440 -> 2.411 s
(2.26x, interleaved under load ~8-10; earlier lower-load default 4.060 s,
dp32/64 fast 1.775 s).

Portfolio (CLI `aurora:fast` vs cached default `aurora` sizes from SPEC
63's `cache_aurora.json`, all roundtrip OK): 29 Canterbury+Calgary files
all within +1.21% (worst canterbury/sum +1.21%, ptt5/pic +0.53%,
calgary/trans +0.46%, obj2 +0.42%, fields.c +0.42%, cp.html +0.37%;
kennedy.xls -2.87%, alice29 -0.03%, geo -0.02%, lcet10 0.00%).  Silesia:
nci +1.11% (1,768,117 vs 1,748,792), xml +0.27% (474,462 vs 473,170),
osdb +0.42% (3,050,823 vs 3,037,978), sao +0.36% (4,900,792 vs
4,882,972), ooffice +0.17% (2,663,553 vs 2,658,915), reymont +0.93%
(1,382,272 vs 1,369,592), x-ray +0.04% (5,252,783 vs 5,250,827), mr
+0.17% (3,153,712 vs 3,148,328), dickens +0.54% (2,971,151 vs
2,955,332), samba +0.40% (4,169,570 vs 4,152,892), webster +0.55%
(9,160,566 vs 9,110,557), mozilla +0.90% (16,132,222 vs 15,987,619).
All 42 portfolio files are within +1.21% (worst canterbury/sum); no file
exceeds the 2% gate.  The adaptive 2-DP rule for binary
blocks fixes the 1-DP regressions: with 1 DP pass kennedy.xls was
124,570 B (+34.0%), ptt5/pic +5.62%, geo +3.96%, osdb +2.08%, sao
+1.04%.  The DP depth 48 / nice 128 (vs 32 / 64) fixes nci: full nci
moved from +4.79% (dp32/64) to +1.11% (dp48/128).  Rejected variants and
diagnostics are in SPEC 65.

PPM-lite decode improved 2026-12-12 (round-2 hot-path rewrite): -9.09% Ir,
-5.0% user CPU, -4.5% wall on 1 MB enwik8 (cachegrind arbiter); the full 1 GB
enwik9 decode went from 937.8 s to 840.4 s.  Round 3 (2026-12-13):
-14.8% further Ir with PGO (-9.25% source alone), output byte-identical,
+15% wall verified on the shipped binary.

## Peak RSS (encode, true VmHWM)

| input | echo auto | zstd -19 |
|---|---|---|
| 512 B | **2,292 KiB** | 2,488 KiB |
| 4 KiB | **2,276** | 2,628 |
| 16 KiB | **2,784** | 2,884 |
| 64 KiB | 9,340 | **3,916** |
| 400 KiB text (scorecard) | **11,236** | 12,216 |
| 1 MiB | 22,340 | **21,572** |
| enwik8 (100 MB) | **388 MB** | 850 MB (zstd -22) |

The 2026-12-12 integration brought the small-input rows down 2-5.5x
(sparse on-demand tables, compact PPM bucket map, allocator tuning;
streams byte-identical). The 2026-12-15 auto trials then raised the
small-input peak again: the NCI trial at full geometry cost ~90 MB on a
400 KB file, and the size-gated profile 33 (SPEC 47) cut it to 34.7 MB.
The 2026-12-22 record-gate change (SPEC 49) stops prose from entering
the NCI trial: the 400 KiB scorecard row is now 11,572 KiB (encode
11,540 / decode 9,992) against zstd -19's 12,036 KiB, so the
size-profile RSS dimension is a win (16 wins / 0 losses / 1 tie), and
64 KiB text.txt auto drops from 30,116 to 9,512 KiB.  The final SPEC 62
scorecard run measured 11,236 vs 12,216 KiB (16 wins / 0 losses / 1 tie;
size total 756,926 vs 1,045,843 B).  The 2026-12-22
tiny-input RSS work (SPEC 62) adds lazy APM rows, compact sparse
entry/match maps, the sparse indirect table and the decode allocator
pin: 512 B/4 KiB/16 KiB auto are now 2,292/2,276/2,784 KiB (encode+decode
max, best of 3), below zstd -19 at every gated size, with byte-identical
streams.  64 KiB is 9,340 KiB (still above zstd; not gated).

At matched memory budgets on the 42-file standard portfolio echo wins the
size aggregate: with a 128 MiB cap (all 42 files served) 55.1 MB vs zstd's
59.1 MB; at 64 MiB 31.0 MB vs 64.7 MB (echo serves 40/42 - it buffers whole
inputs); at 16 MiB 23.4 MB vs 76.8 MB (34/42). Memory is the one budget where
the ratio-optimal CM profiles survive (zstd -22 peaks at 708 MiB on mozilla).

## Speed/ratio budget replay with Aurora (42-file portfolio, 2026-12-23)

`bench/bench_budget.py` replays the 42-file standard portfolio
(Canterbury 11 + Calgary 18 + Silesia 12 + enwik8 8 MiB slice,
226,389,465 B) at decode budgets 1, 2, 5, 10, 50, 200, 600 MB/s against
libzstd 1.5.7 levels 1..22.  Exact sizes are deterministic; speeds are
in-process CPU time from the non-LTO `-O2 -mcpu=native` build on the
shared Pi under load average ~10-17, so absolute speeds are
load-depressed.  All 452 non-Aurora Echo entries were re-measured with
the new binary (sizes byte-identical to SPEC 55; the replay without
`aurora` reproduces 76/294 exactly) plus `aurora` on all 42 files; the
zstd baseline was reused.  Full details and commands: SPEC 63.

| decode budget (CPU time) | Echo MB | zstd MB | wins | echo chosen (top) |
|---|---|---|---|---|
| B=1, 2, 5, 10 | 58.55 | 56.69 | 20/42 each | elza:25, aurora:15, elzaf:2048:2 |
| B=50 | 61.08 | 58.34 | 7/42 | aurora:25, zfca:8, turbo:4, raw:2 |
| B=200 | 18.76 (17/42) | 69.34 (38/42) | 0/42 | turbo:7, raw:7, zfca:1, lz:1 |
| B=600 | 0.00 | 0.00 | 0/42 | - |

Overall CPU decode: 87/294 = 29.6% (baseline 76/294 = 25.9%; +11
points).  New wins: B=1..10 silesia/osdb (Aurora 3,037,978 vs zstd -19
3,100,173, dec 60.9 MB/s) and silesia/sao (4,882,972 vs 5,000,572, dec
38.2) - 8 points; B=50 calgary/bib (31,263 vs zstd -22 31,924, dec
76.7), calgary/news (121,303 vs 122,693, dec 80.7), silesia/osdb
(3,037,978 vs 3,100,173, dec 60.9) - 3 points.  B=50 wins total 7:
bib, news, pic, kennedy, ptt5, osdb, x-ray.  Wall-time decode
(secondary, full coverage): 89/294 = 30.3% (baseline control 77/294 =
26.2%; B=1..10 20/42 each, B=50 9/42, B=200/600 0/42).  Aurora
aggregate 58,619,050 B vs zstd -19 56,694,745 B (+3.4%) and zstd -1
78,523,202 B (-25.3%); beats zstd -19 on 7/42 files (bib, geo, news,
pic, ptt5, osdb, sao) and zstd -22 on 5/30 files.  Aurora decode CPU
7.7-201.3 MB/s (median 62.0; >=50 on 26/42, >=100 on 7/42, >=200 on
1/42); encode CPU 0.029-0.38 MB/s (median 0.173; 1,616.5 s total for
one pass over 42 files).  The gate (>=90% = 265 wins) is not met: even
granting all 168 low-budget cells, the measured B=50/200/600 wins
(7+0+0) cap the total at 175/294 = 59.5%.  No clear path from Aurora
alone: it cannot serve B=200 (needs zstd -1-class ratio at >=200 MB/s
decode) or B=600 (needs >=600 MB/s decode at compressed size).

B=200 tier reopen (SPEC 66, lab /home/timmy/tmpbuild/echo20): ZF5 v2
(profile 38 `zf5` / block codec 6 `zf5blk`) reaches 70,438,495 B
aggregate (-10.3% vs zstd -1 78,523,202 B) and decodes in-process at
227.2 MB/s aggregate (30/42 files >=200 MB/s).  B=200 replay with the
in-process speeds: 8/42 wins (book1, book2, plrabn12, dickens, mr,
ooffice, osdb, reymont), 30/42 served vs zstd 38/42 (baseline SPEC 64:
1/42 wins).  CLI decode CPU is I/O+startup bound on this box (73.9 MB/s
aggregate, 0/42 >=200; echo raw dec enwik8 61 ms CPU vs zf5 88-97 ms,
zstd -1 CLI dec 109-121 ms under the same load), so the B=200 tier
still needs a CLI/I/O path that keeps >=200 MB/s end to end.

## Incompressible data (10 MiB urandom)

echo falls back to raw: 10,485,765 B at ~315 MB/s (zstd -1: 10,486,014 B).

## Honest summary

echo wins decisively on small/classic corpora, incompressible overhead,
memory at large inputs, and multithreaded throughput; it now beats
zstd -22 on every Silesia file (-12.0% aggregate), every Calgary file
(18/18, -14.3%) and on large text (enwik8 -10.3%, enwik9 ppmv2 -12.8%).
Peak RSS at the 400 KiB size profile is now a win (11,236 vs 12,216 KiB
in the latest scorecard; 11,572 vs 12,036 in SPEC 49), and 512 B-16 KiB
auto peak RSS is below zstd -19 (SPEC 62); the remaining measured RSS
loss is 64 KiB (9,340 vs 3,916 KiB).

The predictor profiles decode 100x+ slower than zstd - the fast tier
(zfast/ZF4) is the zstd-class speed point, and the parallel containers
multiply it.  The `elza` coder (`elzai:KB`) is the high-ratio speed
point: zstd -19-class size at 24 MB/s single-thread (59 MB/s with 1 MB
blocks on 4 threads) - the ratio-optimal end that the CM/PPM profiles
could not reach.
