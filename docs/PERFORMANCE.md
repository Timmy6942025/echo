# Measured performance vs zstd 1.5.7

All numbers measured on a Raspberry Pi 4B (Cortex-A72, 4 cores), single
thread unless stated.  Reproduce with `bench_pareto.py` (standard corpora,
see `corpora/README.md`) and `bench_scorecard.py` (project dimensions).

## Size, best point per file vs zstd's best level (1..22)

| corpus | echo wins | aggregate vs zstd best point |
|---|---|---|
| Canterbury (11 files) | 11/11 | **-21.6%** (404,790 vs 516,281 B at zstd best point; re-measured 2026-12-15) |
| Calgary (18 files) | 18/18 | **-14.3%** (789,636 vs 920,934 B at zstd --ultra -22; obj1 8,800 vs 9,832, obj2 66,281 vs 70,217; old auto 796,389 B = -13.5%, 16/18; SPEC 60) |
| Silesia (12 files) | 12/12 | **-11.7%** aggregate (46,243,550 vs 52,369,178 B at zstd --ultra -22; nci 1,495,517 B = -5.3% via `auto` aurora5, SPEC 100; other 11 files unchanged from the 2026-12-23 re-measure: dickens 1.20x, mozilla 1.02x, mr 1.42x, ooffice 1.10x, osdb 1.25x, reymont 1.17x, samba 1.04x, sao 1.06x, webster 1.22x, xml 1.02x, x-ray 1.39x; mr 2,190,263 B via fwdelta profile 36; the 2026-12-15 baseline 52,895,350 B is not zstd --ultra -22: `zstd -22` without `--ultra` clamps to -19; SPEC 68) |
| enwik8 (100 MB) | 1/1 | **-10.3% smaller** than zstd -22 (22,670,476 vs 25,272,471 B; PPM-v2 auto) |
| enwik9 (1 GB), `long` | 1/1 | **-5.2% vs zstd -22** (202,611,221 vs 213,721,214 B; auto re-measured 2026-12-15: 186,371,543 = ppmv2, not the stale 221,026,428; not re-run in SPEC 68/75; zstd baseline verified as genuine -22 via the 128 MiB frame window) |
| enwik9 (1 GB), `ppmv2` | 1/1 | **-12.8% vs zstd -22** (186,371,543 vs 213,721,214 B; -7.9% vs `long`, exact roundtrip, 1.19 MB/s decode; recorded 2026-12-15, not re-run in SPEC 68/75) |

`bin` profile (opt-in, id 25) on ooffice: 2,356,012 B = **-9.2% vs zstd -22**
(2,595,256 B).  Auto now reaches the same size on ooffice (2,356,012,
measured 2026-12-15), and auto also uses the BIN context set on detected
executables (SPEC 42-43), so the Silesia row above already reflects it.

`long` profile (opt-in, id 30) on samba: 3,815,774 B = **-1.3% vs zstd --ultra -22**
(3,866,386 B); nci 1,854,790 B (-1.46% vs the old auto 1,882,203 B);
enwik8 100 MB 23,218,632 B = **-8.1% vs zstd -22**.  It races PPM against a
long-range CM and keeps the smaller
payload, but auto's improved trials now beat it on the files above
(auto: samba 3,720,755; nci 1,495,517 via aurora5, SPEC 100; enwik8
22,670,476).  Costs at
large inputs: up to ~220 MB more table memory than the shipped PPM
(128 MiB pool + 64 MB contexts + 32 MiB match tables, demand-paged -
2.9 MB peak at 512 B), a slower encode, and a slower 1 GB decode
(1,139 vs 840 s).

`nci` profile (opt-in, id 31) on nci: 1,614,070 B = **-3.1% vs zstd -19**
(1,664,988 B) but **+2.2% vs zstd --ultra -22** (1,579,587 B); the
earlier "-3.1% vs zstd -22" claim compared against zstd -19 (SPEC 68
correction).  Fixed-column record contexts for MDL/SDF data; also samba
-4.5%, but enwik8 +12.2%, so it stays opt-in.  Since SPEC 44 auto runs a
bounded NCI trial on record-like text and reaches the same size on nci
(1,614,070) - until SPEC 100: auto now takes the MDL/SDF fast path
below on inputs > 4 MiB.

`auto` MDL/SDF fast path (SPEC 100): inputs > 4 MiB that match
`mdl_like()` (8 sampled 2048 B windows with >= 2 "V2000" counts lines,
>= 2 "$$$$" separators, >= 2 "M  END" lines, >= 16 69-byte atom lines
and >= 16 21-byte bond lines; only Silesia nci matches among the
standard corpora and tests/data) are encoded with `aurora5` (profile
47, existing wire format, old binaries decode it) instead of the
NCI_SG column-model CM.  nci (33,553,445 B): **1,495,517 B = -84,070 B
(-5.32%) vs zstd --ultra -22** (1,579,587 B) and -118,553 B (-7.34%)
vs the old auto (1,614,070 B), at **245-298 MB/s decode CPU** (merged
LTO min of 5: 298.10 MB/s at load ~1.2-1.6; earlier LTO tree without
#51/#52 min of 5: 259.16 MB/s at load ~3.8; non-LTO 194-213 MB/s at
load ~5.5; official cache 295.2 MB/s; old auto/nci_sg decoded at
0.31 MB/s).  Encode CPU 216.6 s LTO on the merged tree (with PR #51's
encoder speedups; 287.9 s without #51) / 270.1 s non-LTO vs 200.4 s
old auto LTO (+8% with #51, +44% without #51, for -7.3% size and
~1000x decode speed).  Inputs <= 4 MiB keep the normal path (prism's
columnar transform beats aurora5 on the 4 MiB nci slice: 190,054 vs
229,233 B; auto on the slice is byte-identical to master).  Silesia
becomes 12/12, 46,243,550 B (-11.70% vs zstd --ultra -22).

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
| CM decode (auto/max) | 0.4-0.9 MB/s (max 0.41-0.45 MB/s on enwik8 8 MB after SPEC 98, 1.25-1.33x vs master) | 34-104 MB/s |
| parallel decode (4 threads, pturbo) | **1,005 MB/s** | 344 MB/s (single-threaded decoder) |
| parallel CM decode (blocki, 4 threads) | 2.21x at +1.2% size | - |
| parallel fast decode (Helix v5 ZF4, 1 MB blocks, 4 threads, 8 MB enwik8) | **4.33x critical-path scaling** (1T CPU 0.0637 s, 4T max thread 0.0147 s; 3,207,629 B = +0.343% vs zfast) | zstd -1: 3,443,447 B (+7.3% vs helix), single-thread decode 0.043-0.080 s CPU |
| elza decode (single stream, enwik8 8 MB) | **24.1 MB/s at 2,363,346 B** [1] | 84.7 MB/s at 2,365,824 B (zstd -19) |
| elza decode (gate files, CPU-time, SPEC 57) | **byte-identical rewrite: +25.6% enwik256k / +17.8% text.txt vs pre-rewrite elza** (median; min +20.8% / +19.2%); `elza64` codec 4: +25.7% / +21.1% vs pre-rewrite (min +26.3% / +22.1%) at +7 B (+0.016% / +0.009%) | - |
| elza decode (`elzaf:2048`, Silesia mozilla/mr, SPEC 80) | **mozilla 35.57 MB/s CPU (dec 1.4400 s, 14,985,297 B), mr 33.80 MB/s (dec 0.2950 s, 2,993,866 B)** official bench_budget CPU 0, reps 3, load ~3 (baseline 32.14 / 32.98); interleaved CLI A/B 1.10x on both (non-LTO -O3, core 2, load ~4.5); in-process 1.08-1.15x; byte-identical decoder rewrite (SPEC 80); 50 MB/s B=50 gate NOT met | zstd -19 15,065,760 B @149.68 / 3,107,144 B @61.94 |
| aurora decode (single stream, enwik8 8 MB) | **105.4 MB/s median CPU (range 91.7-108.4) at 2,368,945 B**; 11.96 Ir/byte, 0.113-0.126 s wall incl. I/O under load ~15 (zf4 CLI baseline 70.8 MB/s CPU on the same box) | 84.7 MB/s at 2,365,824 B (zstd -19) |
| aurora decode (text.txt 400 KB) | **228-261 MB/s in-process, 150-199 MB/s CLI wall at 43,936 B** | 44,173 B (zstd -19) |
| zf5 decode (profile 38, 42-file portfolio) | **256.2 MB/s aggregate in-process (shipped decoder, SPEC 69: min of 3 reps per file, pinned core 3, load 13.06; 30/42 files >=200 MB/s; SPEC 66 233.9 MB/s at load ~7), 30/42 files >=200 MB/s at 70,438,495 B aggregate** (zstd -1 78,523,202 B, -10.3%); enwik8 223.7, x-ray 183.6, sao 188.5, webster 206.4, mozilla 282.0, nci 383.6, samba 331.3, xml 542.2 MB/s; 10.09 Ir/byte enwik8; official CLI replay 92-94/294 (5-7/42 B=200 wins, was 87/294 0/42). SPEC 83 small-file decode speedups (byte-identical streams): decode-only Ir vs master geo -14.9%, sum -13.2%, progc -11.1%, paper6 -11.0%, paper3 -9.1%, cp.html -17.0%, obj1 -19.5%, fields.c -24.5%; final LTO CLI decode CPU (min of 15, load ~7) geo 209.0 MB/s (zf5), zf5:65536 207.3, zf5:1048576 206.0, sum 242.0, progc 233.0, paper6 236.7, paper3 227.0, cp.html 229.9, obj1 zf5 195.5 / zf5bcj 183.8, fields.c 171.5; B=200 replay 25/42 (baseline 24/42; geo flip zf5:65536 68,174 vs zstd 68,426; gate >=30/42 not met) | zstd -1 78,523,202 B; zstd B=200 geo 68,426 B |
| aurora encode (8 MB enwik8, SPEC 65) | `aurora` 231 s wall (SPEC 61, load 12-14); `aurora:fast` **44.3 s wall median (51.1/37.5 s runs, load ~8-10; <=77 s gate), 33.28 s CPU median (2.35x vs `aurora` 78.28 s CPU on the same box) at 2,380,221 B (+0.48%)** | 1.3 MB/s (zstd -19) |
| aurora3 decode (profile 41, all 42 files, SPEC 75) | **33.49-305.88 MB/s CPU decode (median 89.49; official cache min of 3; 42/42 ok)**; enwik8_8m 2,358,898 B at 88.80 MB/s; text.txt 43,237 B at 218-232 MB/s; 19.66 Ir/byte enwik8_8m; B=50 replay 27/42 wins (baseline 7/42; 31/42 at idle-box speeds for the four noisy small files) | zstd B=50 2,365,434 B on enwik8_8m (aurora3 -0.28%) |
| aurora3s46 decode (profile 46, B=200 targets, SPEC 81) | **10.76 Ir/byte paper3, 9.89 paper1, 8.98 alice29 (cachegrind decode-only, final bfi decoder); LTO CLI decode 220.10 alice29, 199.85 paper1, 194.17 progc, 174.25 paper3, 158.11 paper6, 148.21 cp.html, 124.73 geo, 98.41 paper4, 89.20 fields.c MB/s; 22/42 B=200 wins (baseline 20/42; gate >=25/42 NOT met)**; ratio gate met on all 10 targets (paper3 17,173 vs 17,183; alice29 49,057 vs 49,211; geo 62,304 vs 68,426) | zstd B=200 17,183 paper3 / 49,211 alice29 / 68,426 geo |
| aurora3 encode (profile 41, 8 MB enwik8, SPEC 73) | 25.0-27.2 s wall/CPU (final merged 27.2 s) at 2,358,898 B; slower than `aurora:fast` (12.83 s, 2,380,221 B) and much slower on small files (paper5 0.593 s vs 0.0137 s); encode gate not met | 1.3 MB/s (zstd -19) |
| aurora6 decode (profile 52, B=200 targets, SPEC 88) | **251.95 paper1, 230.33 paper3, 174.82 paper4, 233.77 paper6, 250.70 progc, 258.98 cp.html, 161.59 fields.c MB/s CPU decode (merged-head LTO binary, CPU 0, 1.8 GHz, best of 5, measured under sibling LTO build load ~3.5; pre-merge quiet-box 258.06/225.85/179.54/235.22/252.30/258.98/195.61); 30/42 B=200 wins (baseline 25/42; 5 flips: paper1 17,555 B, paper3 17,175 B, paper6 12,703 B, progc 12,748 B, cp.html 7,672 B; fields.c 2,992 B at 161.59 MB/s and paper4 5,298 B at 174.82 MB/s just below 200); decode Ir fields.c 104,389, paper3 545,477 (excluding a6_init)** | zstd B=200 17,618 paper1 / 17,183 paper3 / 12,728 paper6 / 12,790 progc / 7,713 cp.html / 3,015 fields.c / 5,520 paper4 B |
| aurora6x decode (profile 53, B=200 targets, SPEC 91) | **201.30 paper4, 232.29 fields.c, 206.77 obj1 MB/s CPU decode (merged-head LTO binary, CPU 0, 1.8 GHz, best of 5, load ~2-3); 33/42 B=200 wins (baseline 30/42; 3 flips: paper4 5,294 B, fields.c 2,983 B, obj1 9,801 B); decode Ir fields.c 98,743, paper4 153,223, obj1 245,874 (excluding a6_init/a6_codes; -21.1%/-17.9%/-18.6%)** | zstd B=200 5,520 paper4 @ 200.12 / 3,015 fields.c @ 217.52 / 9,829 obj1 @ 200.28 B |
| aurora6bcj decode (profile 52 + SPARC BCJ filter 7, sum, SPEC 97) | **227.62 MB/s CPU decode on the official B=200 replay (LTO binary, CPU 2, reps 25, load ~6; 216.05 at load 9.2), 11,074 B (zstd B=200 11,101, -27 B)**; non-LTO min 233.17 MB/s at load 4.18 (aurora6 246.71); filter pass 11.8 us (3,252 MB/s); obj2 73,222 B @312-328 MB/s (loss, zstd 70,213) | zstd B=200 sum 11,101 B @210.2 MB/s; obj2 70,213 B @214.37 MB/s |
| elza decode (`elzai:1024`, 4 threads, 8 MB) | **67.7 MB/s at 2,566,125 B** (3.16x scaling; re-measured 2026-12-14 after copy vectorization, was 59.5) | - |
| elza encode (`elzai`, 4 threads, 2 MB blocks, 8 MB) | 0.037 MB/s | 1.3 MB/s (zstd -19) |
| elza encode (`elzaf`, fast variant) | **0.215 MB/s at +1.4% size** | 1.3 MB/s (zstd -19) |

The ratio/speed surface on enwik8 8 MB (one file, all measured):

| mode | size | encode | decode |
|---|---|---|---|
| auto (PPM v2) | 2,082,697 B | 0.28 MB/s | 1.96 MB/s |
| max (CM) | 2,428,477 B | 0.2-0.4 MB/s | 0.41-0.45 MB/s (SPEC 98; was 0.31-0.35) |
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
| 512 B | 2,608 KiB (LTO; PGO 2,292) | 2,500 KiB (fresh; 2,488 recorded) |
| 4 KiB | 2,660 (LTO; PGO 2,276) | 2,632 (fresh; 2,628) |
| 16 KiB | 2,928 (LTO; PGO 2,784) | 2,872 (fresh; 2,884) |
| 64 KiB | 9,364 (LTO; PGO 9,340) | **3,788** (fresh; 3,916) |
| 400 KiB text (scorecard) | **11,684** (SPEC 75 fresh LTO) | 12,092 (SPEC 75 fresh LTO) |
| 1 MiB | 22,340 (recorded) | **21,572** (recorded) |
| enwik8 (100 MB) | **334 MB** (334,296 KiB, LTO 2026-12-23) | 850 MB (zstd -22, recorded 2026-12-15) |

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
streams.  64 KiB is 9,340 KiB (still above zstd; not gated).  Fresh
2026-12-23 verification (SPEC 68): the LTO (non-PGO) build measures
2,608/2,660/2,928/9,364 KiB vs zstd -19 2,500/2,632/2,872/3,788 KiB, so
the 512 B-16 KiB wins are PGO-build-specific; the fresh LTO scorecard
measures the 400 KiB row at 11,484 vs 11,968 KiB (still a win) and the
speed-profile row at 2,152 vs 3,404 KiB.  The final SPEC 75 scorecard
(merged master 1f0d0ad2 + aurora3 decoder fix, quiet box load ~1.0)
measures the 400 KiB row at 11,684 vs 12,092 KiB, speed-profile RSS
2,212 vs 3,328 KiB, tiny latency 5,286 vs 9,142 ms, and parallel
4-thread throughput 745/226 MB/s encode, 1,291/366 MB/s decode (16
wins / 0 losses / 1 tie; binary 1,311,244 vs 1,316,424 B).

At matched memory budgets on the 42-file standard portfolio echo wins the
size aggregate: with a 128 MiB cap (all 42 files served) 55.1 MB vs zstd's
59.1 MB; at 64 MiB 31.0 MB vs 64.7 MB (echo serves 40/42 - it buffers whole
inputs); at 16 MiB 23.4 MB vs 76.8 MB (34/42). Memory is the one budget where
the ratio-optimal CM profiles survive (zstd -22 peaks at 708 MiB on mozilla).

## SPEC 75 integration verification and official B5 replay (2026-12-23)

Final LTO build at merged master 1f0d0ad2 + the aurora3 decoder fix:
./echo and ./echo_text 1,311,244 B each (5,180 B below /usr/bin/zstd
1,316,424 B; echo sha256
cd4e57382c0cdce9fdad8220217090632140a70224e872348ee44387e3ff58a3).
`make test` RC=0 (298.1 s), `make tear-test` RC=0 (18 pass / 0 fail /
2,555 expect() calls, 18.63 s), scorecard 16 wins / 0 losses / 1 tie
of 17 (quiet box load ~1.0; size all 756,926 vs 1,045,843 B; target
285,378 vs 551,031; numeric 285,435 vs 588,193; tiny size 254 vs 337 B;
tiny latency 5,286 vs 9,142 ms; speed RSS 2,212 vs 3,328 KiB; size RSS
11,684 vs 12,092 KiB; binary 1,311,244 vs 1,316,424 B; deps 4 vs 7;
determinism tie; incompressible 200,004 vs 200,019 B; segmented 163,476
vs 317,720 B; bulk enc/dec 5/5; model bytes win; feature surface win;
parallel 4T enc 745/226 MB/s, dec 1,291/366 MB/s).

Standard corpora (fresh, final LTO binary, all roundtrip OK): Canterbury
404,790 vs 516,281 B (-21.60%, 11/11); Calgary 789,636 vs 920,934 B
(-14.26%, 18/18); Silesia 46,362,103 vs 52,369,178 B (-11.47%, 11/12;
nci 1,614,070 vs 1,579,587 B, +2.18%); enwik8 8 MB 2,082,697 vs
2,365,744 B (-11.96%); enwik8 100 MB 22,670,476 vs 25,272,471 B
(-10.30%).

Official B5 budget replay (bench/bench_budget.py --mode decode --speed
cpu, pinned CPU 0, reps 3 / reps-large 1, timeout 600 s, full
DEFAULT_ECHO portfolio: raw turbo lz lzsf lzs zfast zf4 zfca elzaf:2048
elzai:2048 elzai:1048576 auto ppmv2 aurora zf5 zf6 cmfast aurora3;
zstd 1.5.7 baseline reused with --no-zstd; load 1.5-3.3, 3,056.8 s;
log /home/timmy/tmpbuild/echo29/logs/replay_official_a3fix.log):
186/294 = 63.3% (previous pre-fix replay 185/294 = 62.9% with five
Silesia aurora3 entries missing).

| B (MB/s) | echo MB | zstd MB | wins | echo served | zstd served | chosen (top) |
|---:|---:|---:|---:|---:|---:|---|
| 1 | 53.05 | 56.69 | 41/42 (97.6%) | 42/42 | 42/42 | cmfast:30, elzaf:2048:3, aurora3:3, auto:3, elzai:2048:2, aurora:1 |
| 2 | 53.94 | 56.69 | 41/42 (97.6%) | 42/42 | 42/42 | cmfast:28, aurora3:7, elzaf:2048:4, elzai:2048:2, aurora:1 |
| 5 | 56.84 | 56.69 | 33/42 (78.6%) | 42/42 | 42/42 | aurora3:27, elzaf:2048:6, elzai:2048:6, aurora:3 |
| 10 | 56.84 | 56.69 | 33/42 (78.6%) | 42/42 | 42/42 | aurora3:27, elzaf:2048:6, elzai:2048:6, aurora:3 |
| 50 | 58.30 | 58.34 | 27/42 (64.3%) | 42/42 | 42/42 | aurora3:32, aurora:6, zfca:2, zf4:1, turbo:1 |
| 200 | 70.13 | 69.33 | 11/42 (26.2%) | 39/42 | 38/42 | turbo:12, zf6:11, zf5:10, zfca:3, lz:2, aurora:1 |
| 600 | 109.42 | 0.00 | 0/42 (0.0%) | 18/42 | 0/42 | turbo:12, raw:4, zf6:2 |

B=50 is 27/42 vs SPEC 73's 30/42 (see the Aurora3 section for the
Silesia and small-file noise analysis; at idle-box speeds the four
borderline small files would make it 31/42 and overall 190/294 = 64.6%).
B=600 ceiling: raw in-process memcpy on Silesia is 2,127-2,790 MB/s min
(2,011-2,751 median; enwik8_8m 2,454/2,326; log
/home/timmy/tmpbuild/echo29/logs/memcpy_bench.log), so the hardware
memcpy ceiling is 2.0-2.8 GB/s, not 600 MB/s; CLI raw decode is 675-721
MB/s on large Silesia files, the fastest compressed profiles are below
600 MB/s (zf6 451 MB/s in-process), and zstd serves 0/42 at B=600, so
no B=600 cell can be won under the both-serve-and-smaller rule.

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
233.9 MB/s aggregate (shipped decoder, three runs 217.2/246.1/233.9,
24/32/30 files >=200 MB/s; fresh re-check on merged master under load
~9-10: 204.6-213.9 MB/s, 24-26/42 >=200).  B=200 replay with the
in-process speeds: 9/42 wins (book1, book2, plrabn12, enwik8_8m, mr,
ooffice, osdb, reymont, webster), 33/42 served vs zstd 38/42 (96/294 =
32.7%; range 7-9/42 wins, 94-96/294 depending on near-200 files;
baseline SPEC 64: 1/42 wins).  In the official `bench_budget.py` replay
(CLI decode-CPU method, `zf5` in DEFAULT_ECHO) B=50 Echo is 60.42 MB
(zf5 chosen on 4 files, wins still 7/42), B=200 is still 0/42 (CLI
decode 22.3-283.1 MB/s, median 118.0, >=200 on 2/42) and the total is
87/294 = 29.6% unchanged.  CLI decode CPU is I/O+startup bound on this
box (73.9 MB/s aggregate, 0/42 >=200; echo raw dec enwik8 61 ms CPU vs
zf5 88-97 ms, zstd -1 CLI dec 109-121 ms under the same load), so the
B=200 tier still needs a CLI/I/O path that keeps >=200 MB/s end to end.

ZF5 decoder overhead reductions (SPEC 69, lab /home/timmy/tmpbuild/echo23,
shipped in profile 38 / block codec 6): the decoder removes the per-call
overhead (const ztab in .rodata, Kraft-complete table fill skip, workspace
scratch for litbuf+tables, split seqMode 0/rANS stack frames 35,312 ->
3,536 B, no-tree-coalesce-vars + size_t ll/ml/off in the joint loop, CLI
prefault + ZF5_warm) with no wire-format or encoder change.  Cachegrind
enwik8_8m 84.62M Ir = 10.09 Ir/byte (SPEC 66 87.12M / 10.39, -2.9%; old
binary 89.84M, -5.8%); book1 9.42M Ir (old -O2 10.30M, -8.6%); enwik8
branches 7,864,110, mispredicts 95,778.  In-process 42-file portfolio
256.2 MB/s aggregate (pinned CPU 3, load 13.06, 3 reps min; 30/42 >=200
MB/s; 9 targets book1 189.4, book2 233.0, plrabn12 192.2, enwik8 223.7,
mr 248.2, ooffice 229.5, osdb 258.1, reymont 214.1, webster 206.4).
Official CLI decode-CPU replay: 87/294 (0/42 B=200 wins) -> best 94/294 =
32.0% with 7/42 B=200 wins (echo_lto_new at load ~10: book1 201.3, book2
226.2, enwik8 203.1, mr 218.2, ooffice 219.2, osdb 238.1, webster 234.8;
plrabn12 197.3, reymont 184.2); final binary at load 12.4: 92/294 =
31.3% (5/42 B=200 wins: book2 224.4, enwik8 208.2, mr 233.7, ooffice
202.4, osdb 206.4; book1 179.2, plrabn12 182.2, reymont 163.2, webster
181.3).  The >=96/294 official gate was not reached in a single run
under load 7.5-12.4 (the 5 borderline files moved 163-202 MB/s; at load
~7 in SPEC 66 the slower decoder measured 211-226 MB/s on them);
in-process replay remains 96/294 (9/42 B=200 wins at load ~7; 7/42 at
load 13).  VmHWM decode enwik8_8m 13,672 KiB (was 13,416), webster
56,424 KiB (was 55,908).  42/42 CLI roundtrip, encoder byte-identical,
auto sizes unchanged on 5 B5 cache files, 300 mutations 132/168/0/0,
make test non-LTO + LTO (incl. new tests/zf5test.c) + Tear 18/18 (2,570
expect calls) + UBSAN + valgrind clean.  Rejected: in-place tail literals (+9%
enwik8 Ir), conditional reload (-0.45% book1 Ir), 32-bit jtab (-2.2% Ir
but +34% D1 misses / +105% LLd misses).  Shipped per Captain decision as
a verified strict improvement; B5 overall remains NOT MET.

B=600 tier: ZF6 shipped opt-in (SPEC 70, lab /home/timmy/tmpbuild/echo24).
ZF6 (profile 39 `zf6` / block codec 7 `zf6blk[:KB]`; LZ77 + 4-stream
token Huffman, 64 KiB window, dual-width decoder) reaches 76,367,733 B
aggregate on the 42-file portfolio (-2.75% vs zstd -1 78,523,202 B;
16/42 files smaller) and decodes in-process at 435.3 / 486.8 / 399.6 /
467.3 MB/s aggregate (median 451.3; 2-5/42 files >=600 MB/s, 41/42
>=200; shipped decoder, min of 5-7 reps per file, pinned core 2/3,
load 7.8-10.6).  Same-method zstd -1 on the same box: 342.4 / 270.8 /
272.1 / 257.9 MB/s (median 271.5), 0/42 >=600; B5 cache zstd -1
aggregate 264.4 MB/s (max 546.0 MB/s), 0/42 >=600.  ZF6 is 1.27-1.80x
zstd -1 decode at 2.15 MB smaller and 2.1x zf5 decode.  The absolute
>=600 MB/s gate is not met under the shared-box load (pre-hardening
runs 424.1/474.9/497.3 MB/s at load 11.2-14.6), and the B=600 replay
gate is unreachable because bench_budget.py counts a win only when
both sides serve the cell and zstd -1 serves 0/42 at B=600; ZF6 ships
as an explicit opt-in profile (no auto trial, auto outputs unchanged).
Ir/byte 4.61 (enwik8_8m) / 3.27 (mozilla); peak RSS harness 21,704 /
127,740 KiB.  B5 replay (measured before SPEC 69's zf5 decoder
reductions; merged replay at least SPEC 69's 92-94/294 official /
96/294 in-process plus the ZF6-only wins): official CLI decode-CPU
replay with zf5+zf6 91/294 = 31.0% (B=200 4/42 wins: book1, mr,
reymont, webster; B=600 0/42); in-process replay 98/294 = 33.3% (B=200
11/42 wins incl. sao and x-ray; B=600 0/42 wins, Echo serves 4/42 vs
zstd 0/42).

ZF7 ultra-fast tier (profile 51 `zf7` / block codec 10 `zf7blk[:KB]`,
SPEC 86, lab /home/timmy/tmpbuild/echo40).  ZF7 is the zf6 match finder
with a new stream format (direct offsets, 3 hlen varints, mode byte bit
7 rk3 fast-loop hint) and a faster decoder: 4-stream interleaved 11-bit
Huffman table with shift-8 entries `(tv << 8) | len` (one ALU op/token
saved), chunked token buffer (2048 groups = 32 KiB), header-selected
rk3-only vs general fast loop, `size_t` fast-loop vars.  42-file
portfolio 76,367,639 B (-94 B vs zf6 76,367,733 B; every file 1-4 B
smaller).  In-process decode (shipped LTO decoder, min of 5-7 reps per
file, pinned core 0, interleaved A/B vs zf6 baseline): 710.1 MB/s at
load 3.6 vs baseline 600.1 MB/s at the same load (min ratio 0.845,
median 0.857; 14-15.5% faster); earlier runs at load 5.0-6.2:
665.1-692.7 MB/s vs baseline 568.2-594.2 MB/s (min ratio 0.852-0.860,
median 0.853-0.870).  Gate >=700 MB/s at <= zf6 size met (710.1 MB/s,
76,367,639 B).  Per-file best speeds at load ~6:
enwik8_8m 662-663 MB/s, webster 723-735, mozilla 742, nci 965-975,
samba 887-896, dickens 604, x-ray 587-589, sao 652-655, ooffice
578-583, osdb 714-758, reymont 732-736, mr 627-635, xml 969-1009,
kennedy 823-868, ptt5 1243-1252, book1 518-528, book2 594, pic
1261-1286 MB/s.  Decode-only Ir/Bcm (lab -O2, same code): enwik8_8m
30,898,400 / 132,434 (zf6 41,397,327 / 139,603, -25.4% / -5.1%);
mozilla 146,935,110 / 1,989,946 (zf6 183,884,047 / 1,985,044, -20.1% /
+0.2%); webster 127,028,443 / 946,196 (zf6 165,922,324 / 950,806,
-23.4% / -0.5%); dickens 41,239,979 / 47,374 (zf6 54,042,148 / 50,913,
-23.7% / -7.0%).  Cache simulation (D1=32K,2,64; LL=1M,16,64)
enwik8_8m: zf7 D1 900,969 (zf6 782,768), LLd 446,912 (zf6 476,434).
VmHWM decode enwik8_8m 13,084 KiB, webster 54,848, mozilla 71,324;
encode enwik8_8m 68,084, mozilla 210,672.  ZF7 is opt-in (no auto
trial, existing profiles/streams byte-identical); cmfast.o is compiled
-Os (codegen only, streams unchanged) to keep the LTO binary at
1,311,260 B (5,164 B below zstd 1,316,424 B after merging master
46d35d1a: SPEC 84 fppm, 85 aurora3 speedups, 87 ESP32-S3, 89 near-miss
flips).  Hardening: tokMode=1 Huffman stream readers are bounded per
stream (lim[k] = ss[k] + hlen[k] + 8, upfront hlen[k] >=
ceil(rem_k*minLen/8), checked tail decoder, post-decode bit position <=
8*hlen[k]); the fast path is unchanged (portfolio A/B 752.6 vs 639.4
MB/s at load 1.2, min ratio 0.8497, median 0.8474).

## Fast CM at >=1 MB/s decode (profile 40 `cmfast`, SPEC 72)

`cmfast` is an opt-in fast PPM coder (profile 40, separate object
`src/cmfast.c`; no auto trial, existing profiles/streams byte-identical).
It combines a range coder, 2-way inline-pair hashed PPM contexts with
update exclusion, dense order-0/1 counts, a streak match model, record/
column contexts and BCJ filtering with a CRC32 payload.  On the 42-file
portfolio (226,389,465 B raw) it beats zstd's B=1..10 selection on 20/22
baseline losing files by size and 20/22 at >=1 MB/s decode CPU (all
except mozilla and samba; x-ray 4,117,310 vs 5,129,823 B decodes 1.22
MB/s).  The 20 counted files decode at 1.22-4.04 MB/s CPU (median 2.19;
CLI decode-CPU method, final LTO binary, full-run load ~4; 42/42
roundtrip).

| file (22 baseline losses) | cmfast B | zstd B (level) | delta | dec CPU MB/s | counted |
|---|---:|---:|---:|---:|---|
| calgary/obj1 | 8,758 | 9,828 (22) | -10.89% | 2.18 | yes |
| calgary/paper3 | 15,421 | 17,183 (19) | -10.25% | 1.97 | yes |
| calgary/paper4 | 4,905 | 5,369 (22) | -8.64% | 1.92 | yes |
| calgary/paper5 | 4,557 | 4,865 (19) | -6.33% | 1.85 | yes |
| calgary/progl | 14,635 | 15,150 (22) | -3.40% | 2.55 | yes |
| calgary/progp | 10,313 | 10,448 (22) | -1.29% | 2.65 | yes |
| canterbury/cp.html | 7,329 | 7,713 (19) | -4.98% | 2.06 | yes |
| canterbury/fields.c | 2,818 | 3,015 (19) | -6.53% | 2.20 | yes |
| canterbury/grammar.lsp | 1,143 | 1,211 (22) | -5.62% | 1.64 | yes |
| canterbury/plrabn12.txt | 138,046 | 167,438 (19) | -17.55% | 1.98 | yes |
| canterbury/xargs.1 | 1,592 | 1,724 (22) | -7.66% | 1.76 | yes |
| enwik8/enwik8_8m | 2,303,010 | 2,365,434 (22) | -2.64% | 2.30 | yes |
| silesia/dickens | 2,548,228 | 2,849,941 (19) | -10.59% | 2.75 | yes |
| silesia/mozilla | 17,918,412 | 15,065,760 (19) | +18.93% | 0.92 | no |
| silesia/mr | 2,390,037 | 3,107,144 (19) | -23.08% | 2.38 | yes |
| silesia/nci | 1,572,049 | 1,664,984 (19) | -5.58% | 4.04 | yes |
| silesia/ooffice | 2,468,696 | 2,595,003 (19) | -4.87% | 1.95 | yes |
| silesia/reymont | 1,265,296 | 1,348,458 (19) | -6.17% | 3.45 | yes |
| silesia/samba | 5,031,626 | 3,897,788 (19) | +29.09% | 3.15 | no |
| silesia/webster | 8,110,921 | 8,679,359 (19) | -6.55% | 2.62 | yes |
| silesia/x-ray | 4,117,310 | 5,129,823 (19) | -19.74% | 1.22 | yes |
| silesia/xml | 434,176 | 452,941 (19) | -4.14% | 2.86 | yes |

zstd --ultra -22 (1.5.7, -T1) measured on the 7 Silesia target files:
cmfast beats all 7: dickens 2,548,228 vs 2,849,068 (-10.56%), mr
2,390,037 vs 3,102,402 (-22.96%), nci 1,572,049 vs 1,579,587 (-0.48%,
7,538 B), ooffice 2,468,696 vs 2,595,256 (-4.88%), reymont 1,265,296
vs 1,348,522 (-6.17%), webster 8,110,921 vs 8,431,645 (-3.80%), xml
434,176 vs 451,664 (-3.87%).  Corpus aggregates (cmfast vs zstd B=1
selection): Canterbury 584,840 vs 516,237 (+13.29%, 8/11 wins; pic/ptt5
66,370 vs 43,537, sum 12,864 vs 11,101 and kennedy 169,171 vs 64,814
lose, existing auto/elza still win them), Calgary 855,345 vs 920,862
(-7.11%, 16/18), Silesia 53,330,360
vs 52,891,946 (+0.83%, 10/12), enwik8_8m 2,303,010 vs 2,365,434
(-2.64%, 1/1); total 57,073,555 vs 56,694,479 (+0.67%; opt-in ratio
profile for the losing files, not an aggregate replacement).

B5 replay (bench/bench_budget.py --offline --no-echo --no-zstd
--speed cpu, cache copy of cache_zf5_official_f2.json with cmfast
entries added; explicit profile list matching SPEC 70 plus cmfast):

| B (MB/s) | echo MB | zstd MB | wins | chosen (top) |
|---:|---:|---:|---:|---|
| 1 | 54.09 | 56.69 | 40/42 | cmfast:34, aurora:4, elza:3 |
| 2 | 55.96 | 56.69 | 32/42 | cmfast:18, elza:14, aurora:8 |
| 5 | 58.55 | 56.69 | 20/42 | elza:25, aurora:15, elzaf:2048:2 |
| 10 | 58.55 | 56.69 | 20/42 | elza:25, aurora:15, elzaf:2048:2 |
| 50 | 60.42 | 58.34 | 7/42 | aurora:25, zfca:8, zf5:5 |
| 200 | 42.19 | 69.33 | 5/42 | zf5:17, raw:5, turbo:1 |
| 600 | 0.00 | 0.00 | 0/42 | - |

Overall 124/294 = 42.2% vs baseline 92/294 = 31.3% (+31 points: +20 at
B=1, +12 at B=2, unchanged B=5..600).  In a quieter run (load ~1.3)
the same tree gave B=1 39/42, B=2 35/42, overall 126/294 = 42.9%;
B=2 eligibility is sensitive to shared-box memory contention.  B=5/10
remain 20/42 because cmfast decodes 1.22-4.04 MB/s (<5); reaching those
tiers needs a different codec.  Ir (1 MiB enwik8 slice, O3 non-LTO
harness, cache-sim=no, branch-sim=yes): decode 685,691,217 Ir (654
Ir/byte; 85.37M branches, 9.08M mispredicts), encode 1,594,981,556 Ir
(1521 Ir/byte; 158.20M branches, 14.43M mispredicts).  VmHWM
(LD_PRELOAD bench/bench_hwm.c, final LTO binary): enwik8_8m
19,784/13,928 KiB enc/dec, nci 102,760/102,744, ooffice 23,788/11,624,
plrabn12 3,432/3,428.  Rejected with numbers in SPEC 72: PPM-only loses
xml/samba/nci/mozilla/ooffice; match split hurts short matches; cli
record_like false positives; hb16/pool8 enwik8 2,281,742 B at 1.05
MB/s too tight; hb14/pool8 2,343,056 B leaves only 22 KB vs zstd;
order4 on <256 KiB hurts progl/progp; order5 margins 206/84 B;
mozilla/samba size losses.

## Aurora3 ratio at >=50 MB/s decode (profile 41 `aurora3`, SPEC 73/75)

`aurora3` is an opt-in >=50 MB/s ratio coder (profile 41, block codec 8
`aurora3blk[:KB]`, separate object `src/aurora3.c`; no auto trial,
existing codec 5 streams byte-identical).  It combines LZ77 with
context-modeled static Huffman literals and rANS/Huffman command streams
in an AUR3 container (8 MB blocks, compact header, sparse literal header,
two-level literal tables P=9, warm-up streams).

SPEC 75 fixed two decoder correctness bugs found by the official replay
(encoder output byte-identical): the previous-length context bucket was
computed from the length code with an out-of-bounds `lc_bucket[32]` read
and did not match the encoder's `prev_ctx` length thresholds (4/8/16),
and the decoder packed `src_off` into 24 bits of a uint64_t token,
truncating match source offsets >=16 MiB.  All five previously failing
Silesia files (mozilla, nci, samba, webster, xml) now roundtrip; new
tests/test.py regressions `aurora3 long match` (2,567 -> 312 B) and
`aurora3 far backref` (17,829,888 -> 1,073,538 B) pass.

Official B=50 replay (SPEC 75, full DEFAULT_ECHO portfolio, pinned CPU 0,
reps 3 / reps-large 1, load 1.5-3.3; cache
/home/timmy/tmpbuild/echo29/cache_official.json; all 42 files measured,
including Silesia aurora3):

| B (MB/s) | echo MB | zstd MB | wins | chosen (top) |
|---:|---:|---:|---:|---|
| 50 (baseline, no aurora3) | 58.63 | 58.34 | 7/42 | aurora:30, zfca:7, turbo:2, zf4:1, zfast:1, zf5:1 |
| 50 (+ aurora3, SPEC 75) | 58.30 | 58.34 | **27/42 (64.3%)** | aurora3:32, aurora:6, zfca:2, zf4:1, turbo:1 |

The SPEC 73 replay reported 30/42 with aurora3 measured on 30 files
(Canterbury 11 + Calgary 18 + enwik8_8m; Silesia aurora3 not measured).
The SPEC 75 replay measures all 42 files and gets 27/42: (a) Silesia
aurora3 now measured: sao becomes a win (aurora3 4,875,996 vs zstd B=50
5,000,572 B), while dickens (2,865,733 vs 2,849,941), mr (3,124,184 vs
3,107,144), ooffice (2,639,546 vs 2,595,003), reymont (1,359,737 vs
1,348,458) and xml (470,655 vs 452,941) are losses where aurora3 is
chosen but larger than zstd; mozilla, nci, samba and webster are covered
by aurora and lose.  (b) Small-file decode-speed noise under load: geo
(33.49 vs 53.95 in SPEC 73), paper2 (42.15 vs 76.46), paper4 (47.28 vs
81.51) and grammar.lsp (41.34 vs 59.06) fell below the 50 MB/s floor in
the replay; their aurora3 sizes (54,664 / 27,552 / 5,288 / 1,209 B) beat
zstd B=50 (63,051 / 27,557 / 5,369 / 1,211 B), so at >=50 MB/s they
would win.  Direct idle-box min-of-7 measurements with the final binary
(pinned core 0, load 0.71) give geo 72.93, paper2 77.25, paper4 84.09,
grammar.lsp 55.54 MB/s (obj1 42.41 MB/s, a size loss anyway); if those
four were >=50 MB/s, B=50 would be 31/42 and overall 190/294 = 64.6%.
The official replay numbers are reported as measured; the discrepancy is
measurement noise, not a code regression (saved-binary A/B shows the
same decode speeds across flag variants).

Wins 27: 26 aurora3 (bib, book1, book2, news, obj2, paper1, paper3,
paper5, paper6, pic, progc, progl, trans, alice29.txt, asyoulik.txt,
cp.html, fields.c, kennedy.xls, lcet10.txt, plrabn12.txt, ptt5, sum,
xargs.1, enwik8_8m, osdb, sao) + x-ray via aurora.  Losses 15: geo,
obj1, paper2, paper4, progp, grammar.lsp, dickens, mozilla, mr, nci,
ooffice, reymont, samba, webster, xml.

| file (all 42) | aurora3 B | zstd B=50 (level) | delta | dec CPU MB/s | result |
|---|---:|---:|---:|---:|---|
| calgary/bib | 30,483 | 31,924 (22) | -4.51% | 98.64 | win |
| calgary/book1 | 263,093 | 264,765 (19) | -0.63% | 55.40 | win |
| calgary/book2 | 172,767 | 173,849 (22) | -0.62% | 72.84 | win |
| calgary/geo | 54,664 | 63,051 (19) | -13.30% | 33.49 | size win, <50 MB/s |
| calgary/news | 119,659 | 122,693 (22) | -2.47% | 50.43 | win |
| calgary/obj1 | 9,878 | 9,828 (22) | +0.51% | 41.92 | loss |
| calgary/obj2 | 70,171 | 70,213 (22) | -0.06% | 60.88 | win |
| calgary/paper1 | 17,507 | 17,618 (22) | -0.63% | 91.82 | win |
| calgary/paper2 | 27,552 | 27,557 (19) | -0.02% | 42.15 | size win, <50 MB/s |
| calgary/paper3 | 17,053 | 17,183 (19) | -0.76% | 90.17 | win |
| calgary/paper4 | 5,288 | 5,369 (22) | -1.51% | 47.28 | size win, <50 MB/s |
| calgary/paper5 | 4,863 | 4,865 (19) | -0.04% | 51.09 | win |
| calgary/paper6 | 12,685 | 12,728 (19) | -0.34% | 77.14 | win |
| calgary/pic | 38,316 | 43,537 (22) | -11.99% | 131.49 | win |
| calgary/progc | 12,749 | 12,790 (19) | -0.32% | 79.38 | win |
| calgary/progl | 15,031 | 15,150 (22) | -0.79% | 130.03 | win |
| calgary/progp | 10,501 | 10,448 (22) | +0.51% | 141.89 | loss |
| calgary/trans | 16,923 | 17,294 (22) | -2.15% | 93.41 | win |
| canterbury/alice29.txt | 48,580 | 49,211 (22) | -1.28% | 91.79 | win |
| canterbury/asyoulik.txt | 44,618 | 45,137 (22) | -1.15% | 54.00 | win |
| canterbury/cp.html | 7,612 | 7,713 (19) | -1.31% | 92.15 | win |
| canterbury/fields.c | 3,000 | 3,015 (19) | -0.50% | 55.47 | win |
| canterbury/grammar.lsp | 1,209 | 1,211 (22) | -0.17% | 41.34 | size win, <50 MB/s |
| canterbury/kennedy.xls | 59,528 | 64,814 (22) | -8.16% | 108.10 | win |
| canterbury/lcet10.txt | 120,150 | 121,336 (19) | -0.98% | 110.79 | win |
| canterbury/plrabn12.txt | 166,665 | 167,438 (19) | -0.46% | 67.36 | win |
| canterbury/ptt5 | 38,316 | 43,537 (22) | -11.99% | 130.79 | win |
| canterbury/sum | 11,015 | 11,101 (22) | -0.77% | 66.97 | win |
| canterbury/xargs.1 | 1,723 | 1,724 (22) | -0.06% | 55.62 | win |
| enwik8/enwik8_8m | 2,358,898 | 2,365,434 (22) | -0.28% | 88.80 | win |
| silesia/dickens | 2,865,733 | 2,849,941 (19) | +0.55% | 113.13 | loss |
| silesia/mozilla | 17,514,545 | 15,065,760 (19) | +16.25% | 102.72 | loss |
| silesia/mr | 3,124,184 | 3,107,144 (19) | +0.55% | 98.30 | loss |
| silesia/nci | 2,576,018 | 1,664,984 (19) | +54.72% | 305.88 | loss |
| silesia/ooffice | 2,639,546 | 2,595,003 (19) | +1.72% | 60.21 | loss |
| silesia/osdb | 2,938,057 | 3,100,173 (19) | -5.23% | 109.91 | win |
| silesia/reymont | 1,359,737 | 1,348,458 (19) | +0.84% | 109.41 | loss |
| silesia/samba | 4,764,021 | 3,897,788 (19) | +22.22% | 161.93 | loss |
| silesia/sao | 4,875,996 | 5,000,572 (19) | -2.49% | 59.04 | win |
| silesia/webster | 11,153,497 | 8,679,359 (19) | +28.51% | 120.92 | loss |
| silesia/x-ray | 5,273,448 | 6,772,118 (1) | -22.13% | 55.49 | win |
| silesia/xml | 470,655 | 452,941 (19) | +3.91% | 198.80 | loss |

Encode trade-off (same idle box, taskset -c 3): `aurora:fast` enwik8
12.83 s wall/CPU at 2,380,221 B; `aurora3` enwik8 25.0-27.2 s wall/CPU (final merged
27.2 s) at 2,358,898 B.  Small files: `aurora:fast` paper5 0.0137 s / grammar
0.0105 s / book1 0.862 s / kennedy 1.596 s vs `aurora3` 0.593 s / 0.90 s
/ 7.2 s / 11.94 s.  So encode is ~2x slower than `aurora:fast` on
enwik8 and much slower on small files; the brief's "encode not worse
than aurora:fast" gate is NOT met, although enwik8 encode 25.0-27.2 s is well
under SPEC 65's 77 s wall gate.  Faster settings measured and rejected
for ratio: cfgmax=4/8 20.56 s 2,363,393 B; cfgmax=16 20.92 s 2,358,958
B; cfgmax=32 21.62 s 2,358,898 B; cfgmax=64 22.91 s 2,358,898 B;
iters1 13.24 s 2,678,573 B (loses zstd); maxlen256 24.19 s 2,358,726 B;
depth16/nice32 18.94 s 2,391,197 B (loses); depth8/nice32 15.39 s
2,497,633 B (loses); depth24/nice64 20.89 s 2,363,800 B (wins by 1,634
B but still slower than aurora:fast).

VmHWM (Python RUSAGE_CHILDREN per process): enwik8_8m encode 186,664
KiB (~182.3 MiB), decode 14,824 KiB (~14.5 MiB); paper5 encode 18,664
KiB, decode 11,264 KiB.  Cachegrind decode Ir (cold harness, total
includes loader/harness; aurora3.c function total): paper5 306,534
(25.65 Ir/byte), grammar 83,901 (22.55), book1 19,724,068 (25.66),
enwik8_8m 164,956,212 (19.66).  Function breakdowns: paper5 cmd_fast
109,660 + exec 99,264 + decompress 82,826 + hdec 11,960; grammar cmd
27,368 + exec 25,913 + decompress 20,315 + hdec 10,227; book1
decompress 13,936,535 + exec 3,988,101 + lit_run 1,731,574; enwik8
decompress 119,028,973 + exec 33,343,309 + lit_run 12,509,968.
Verification: merged master 1f0d0ad2 final LTO `make test` RC=0 (298.1
s: all C tests incl. cmfasttest + tests/test.py 664 ok incl. the new
aurora3 regressions + hdr_fuzz 2005/0 + numeric/pturbo/prism); Tear 18
pass / 0 fail (2,555 expect calls, 18.63 s); non-LTO tests/test.py
post-fix RC=0 (121.0 s, 493 ok); UBSAN CLI clean on
grammar/paper5/geo/book1/obj2 encode+decode, enwik8 decode, 120
mutated/truncated paper5 frames (ASAN unavailable on this Pi:
AddressSanitizer CHECK failed kSpaceBeg at startup); valgrind 0 errors /
0 leaks on aurora3 enc/dec paper5, dec enwik8, aurora3blk:4 enc/dec
paper5; golden aurora text.txt 43,936 B / aurora:fast 44,006 B
byte-identical; enwik8 stream byte-identical before/after the UBSAN fix
(lit_bits_sel=3 configs removed, lit_maxlen capped 11).

## Faster CM at >=5 MB/s decode (profile 43 `cmfast2`, SPEC 76)

`cmfast2` is an opt-in faster variant of `cmfast` (profile 40, separate
object `src/cmfast2.c` + `src/cmfast2_dec.inc`; no auto trial; existing
profiles and streams byte-identical, cmfast unchanged).  Same LZMA-style
range coder and payload layout ([flags][crc32][range-coded stream]) with
a lighter model: sorted symbol lists with a 256-bit bitmap header and
O(1) popcount rank, 4 inline symbols per 16-byte context slot,
direct-mapped order-2 table (65536 slots), update exclusion at every
order, fixed-shift escape adaptation, deferred exclusion accumulators,
per-mode decoder loops with compile-time context lists (base4 {4,2},
base6 {6,3,2}, match6 {6,4,3,2}, record4 {4,2}), a shared noinline
order-1/order-0/fallback path, and a 4-wide NEON symbol scan on aarch64
with a scalar fallback.

### Sizes on the eight B=5/B=10 target files (full CLI file sizes, as measured by bench_budget; cmfast2 payload is 5-6 B smaller)

| file | raw | cmfast (40) | cmfast2 (43) | zstd -19/-22 | cmfast2 vs zstd |
|---|---|---|---|---|---|
| obj1 | 21,504 | 8,758 | 8,544 | 9,829 (z22) | -13.1% |
| progp | 49,379 | 10,313 | 10,074 | 10,450 (z22) | -3.6% |
| dickens | 10,192,446 | 2,548,228 | 2,558,689 | 2,849,941 (z19) | -10.2% |
| nci | 33,553,445 | 1,572,049 | 1,570,287 | 1,664,984 (z19) | -5.7% |
| ooffice | 6,152,192 | 2,468,696 | 2,385,710 | 2,595,003 (z19) | -8.1% |
| reymont | 6,627,202 | 1,265,296 | 1,262,291 | 1,348,458 (z19) | -6.4% |
| webster | 41,458,703 | 8,110,921 | 8,157,151 | 8,679,359 (z19) | -6.0% |
| xml | 5,345,280 | 434,176 | 446,564 | 452,941 (z19) | -1.4% |

cmfast2 vs cmfast: obj1 -2.4%, progp -2.3%, dickens +0.4%, nci -0.1%,
ooffice -3.4%, reymont -0.2%, webster +0.6%, xml +2.9%.  All eight beat
zstd; samba remains a loss (cmfast2 5,341,661 vs zstd 3,897,788 B, see
the replay below).

### Decode Ir (cachegrind, decode call only, lab harness)

| file | cmfast Ir | cmfast2 Ir | ratio | cmfast2 Ir/byte | mispredicts cmfast -> cmfast2 |
|---|---|---|---|---|---|
| obj1 (21,504 B) | 20.27M | 8.94M | 2.27x | 416 | 209.8K -> 104.9K |
| progp (49,379 B) | 35.57M | 13.51M | 2.63x | 274 | 460.7K -> 196.4K |
| enwik8_1m | 695.53M | 263.08M | 2.64x | 251 | 7.47M -> 4.01M |
| dickens.1m | 664.44M | 236.43M | 2.81x | 225 | 6.26M -> 3.47M |
| ooffice.1m | 1017.87M | 439.41M | 2.32x | 419 | 10.79M -> 5.77M |

### CLI decode CPU (pinned core 0, interleaved with cmfast, load ~7-10)

| file | cmfast2 MB/s | cmfast MB/s | ratio |
|---|---|---|---|
| obj1 | 2.27 | 1.87 | 1.21x |
| progp | 3.98 | 2.11 | 1.88x |
| dickens | 2.79 | 1.79 | 1.56x |
| nci | 7.47 | 2.86 | 2.61x |
| ooffice | 2.19 | 1.51 | 1.45x |
| reymont | 5.43 | 2.76 | 1.96x |
| webster | 3.71 | 2.12 | 1.75x |
| xml | 4.74 | 2.29 | 2.08x |

The wall/CPU gain is smaller than the Ir gain because the model is now
memory-latency and branch-mispredict bound: on ooffice.1m cmfast2 has
1.82M LLd misses vs cmfast 2.44M and 5.77M mispredicts vs 10.79M, but
its IPC is ~0.66 vs cmfast ~1.0 (477M Ir in 403 ms vs 1018M Ir in
558 ms under load).  The 1 MiB slice Ir is measured with the lab harness
(`cg2v27`); the CLI numbers are `ECHO_CPU_TIME=1` decode-call CPU.

### Memory (decode VmHWM, CLI, includes output buffer)

| file | cmfast2 MiB | cmfast MiB | delta |
|---|---|---|---|
| obj1 | 3.0 | 1.8 | +1.2 |
| ooffice | 15.2 | 11.4 | +3.9 |
| webster | 52.0 | 50.8 | +1.2 |
| nci | 72.9 | 100.4 | -27.4 |

The +1.2 MiB on text is the direct-mapped order-2 table (1 MiB);
ooffice also moves from hb14/pool1M to hb15/pool2M (-1.8% size); nci's
record mode is 27 MiB leaner (hb17/pool2M vs cmfast's hb20/pool8M).

### Binary size

`cmfast2.o` is 50,546 B of text (cmfast.o 47,787 B).  The first build
was 1,376,780 B (+65,536 B vs master 1,311,244 B, +60,356 B over zstd
1,316,424 B) because the linker's default 64 KiB max-page-size rounded
the file up to the next 64 KiB boundary (code segment 0x14ac48, RW
segment at 0x14fd60).  Fixed in the Makefile without touching
cmfast2.o's -O3 code: `-Wl,-z,max-page-size=0x1000` in LDFLAGS removes
the 64 KiB staircase (1,376,780 -> 1,356,300 B), and `-Os` on 13
non-hot objects (cli.o, session.o, proto.o, numeric.o, fb.o, fb5.o,
fblocal.o, adlit.o, ranku.o, pecho.o, plz.o, pturbo.o, bcj.o) saves a
further ~69.6 KB.  After merging master 295d5e7b (aurora3f profile 42,
SPEC 78; aurora3.o now -O2 -fno-unroll-loops) the final LTO build is
echo 1,221,148 B (sha256 20a28212...) and echo_text 1,208,860 B (sha256
036294a9...), 95,276 B below zstd 1,316,424 B and 24,560 B below master
295d5e7b's 1,245,708 B; scorecard 16 wins / 0 losses / 1 tie (binary
size 1,221,148 vs 1,316,424 B win; tiny latency 4,826 vs 8,849 ms win;
all size dimensions byte-identical).  cmfast2.o stays at -O3 with
`-fno-lto -fno-unroll-loops` (the per-mode loops use `#pragma GCC
unroll 8` on the context lists) so decode speed is unchanged
(interleaved new vs old binary on the 8 target files: 0.99-1.04x);
`-Os` on cmfast2.o (18,656 B) costs ~20% decode speed and would drop
webster below 5 MB/s; `-O2` (34,058 B) costs +5.8% Ir on ooffice and
+10.7% on dickens.

### Official B5 replay (SPEC 76)

Merged master 295d5e7b.  Decode CPU MB/s, full DEFAULT_ECHO portfolio +
cmfast2 = 20 profiles incl. aurora3f, 42 files, pinned CPU 3 (CPU 0 was
occupied by another thread's replay), reps 3 / reps-large 1; cache
`/home/timmy/tmpbuild/echo30/cache_cmfast2_merged.json`, json
`/home/timmy/tmpbuild/echo30/replay_cmfast2_merged.json`, log
`replay_cmfast2_merged.log`; zstd 1.5.7 entries reused from the SPEC 75
cache measured on CPU 0; 4,330 s, load ~3-5.

| budget | wins | Echo MB | zstd MB | chosen (top) | previous replay |
|---|---|---|---|---|---|
| B=1 | 41/42 (97.6%) | 52.68 | 56.69 | cmfast2 25, cmfast 7, aurora3 3, auto 2, elzai 2, elzaf 2, aurora 1 | 41/42, 53.05 MB |
| B=2 | 41/42 (97.6%) | 52.69 | 56.69 | cmfast2 24, cmfast 9, aurora3 3, elzai 2, elzaf 2, aurora3f 1, aurora 1 | 41/42, 53.94 MB |
| B=5 | 37/42 (88.1%) | 55.57 | 56.69 | aurora3 19, aurora3f 6, elzaf 6, cmfast2 5, elzai 5, aurora 1 | 33/42, 56.84 MB |
| B=10 | 34/42 (81.0%) | 56.66 | 56.69 | aurora3 22, aurora3f 6, elzaf 6, elzai 5, cmfast2 1, aurora 2 | 33/42, 56.84 MB |
| B=50 | 31/42 (73.8%) | 58.28 | 58.34 | aurora3 29, aurora3f 7, aurora 5, elzaf 1 | 27/42, 58.30 MB |
| B=200 | 13/42 (31.0%) | 69.13 | 69.33 | zf5 20, turbo 10, zf6 3, aurora 3, aurora3 1, zfca 1, aurora3f 1 | 11/42, 70.13 MB |
| B=600 | 0/42 (0.0%) | 107.29 | 0.00 | turbo 13, zf6 5, zf5 1, raw 2 (Echo serves 21/42, zstd 0/42) | 0/42, 109.42 MB |
| overall | 197/294 (67.0%) | | | | 186/294 (63.3%) |

B=5 gains +4 wins vs the pre-cmfast2 replay: cmfast2 flips nci
(1,570,287 vs zstd 1,664,984), reymont (1,262,291 vs 1,348,458),
webster (8,157,151 vs 8,679,359), xml (446,564 vs 452,941) and
lcet10.txt (104,564 vs 121,336) from losses to wins; the remaining B=5
losses are obj1 (aurora3 9,878 vs z22 9,828), progp (aurora3 10,501 vs
z22 10,448), dickens (aurora3 2,865,733 vs z19 2,849,941), ooffice
(elzaf:2048 2,617,298 vs z19 2,595,003) and samba (aurora 4,152,892 vs
z19 3,897,788; cmfast2 5,341,661).  B=10 improves to 34/42 (81.0%):
nci is a B=10 win via cmfast2 (1,570,287 at 10.77 MB/s vs zstd
1,664,984); reymont (8.32), webster (5.08) and xml (5.70) stay below
10 MB/s, so the brief's B=10 goal is met only on nci.  B=50 and B=200
gains (27 -> 31, 11 -> 13) include load-related aurora3/aurora3f/zf5
speed changes and the new aurora3f profile; cmfast2 is not chosen at
B=50/200.  cmfast2 is chosen on 25/24/5/1/0/0/0 files at
B=1/2/5/10/50/200/600.  webster measured 4.69 MB/s in the full replay
under load ~3-5 and was re-measured at load 2.82 (5.08 MB/s, 3 reps,
CPU 3); it is the tightest B=5 flip (5.08 vs 5.0).

Replay decode CPU on the eight target files (MB/s):

| file | cmfast2 | cmfast | ratio |
|---|---|---|---|
| obj1 | 2.91 | 2.20 | 1.32x |
| progp | 4.94 | 2.62 | 1.88x |
| dickens | 4.92 | 2.70 | 1.83x |
| nci | 10.77 | 4.27 | 2.52x |
| ooffice | 2.85 | 1.89 | 1.51x |
| reymont | 8.32 | 3.71 | 2.24x |
| webster | 5.08 | 2.48 | 2.05x |
| xml | 5.70 | 2.64 | 2.16x |

### Rejected experiments (numbers)

- 1-way hash table: ratio +7.1% ooffice, +4.4% dickens, +3.7% webster,
  progp 10,286 B (too close to zstd 10,450 B).
- Match mode for all large files: slower (dickens 2.1 vs 3.6 MB/s,
  ooffice 1.6 vs 2.3 MB/s) despite better ratio on some files.
- 8-wide NEON scan: more Ir and mispredicts than 4-wide; reverted.
- Chunked generation reset: loop spill overhead made it slower;
  restored the `if (!g)` wrap check.
- Cap context n at 32: ooffice +1.8% ratio, saves ~4% scan cost; not
  adopted.
- Disable order-0 exclusion: obj1 +2.0%, progp +1.2%, ooffice +0.76%,
  dickens +0.07% ratio; not adopted.
- Disable order-1 exclusion: obj1 +2.9%, progp +3.0%, ooffice +2.1%,
  dickens +0.5% ratio; not adopted.
- Order-4 base for small non-BCJ files (progp): 10,490 B vs 10,069 B
  (+4.2%), too close to zstd 10,450 B; kept order 6 for small non-BCJ
  and order 4 for small BCJ (obj1 8,539 vs 8,455 B, +1.0%, 20% faster).
- Padded input buffer without the `rc_in` bounds check: corrupt-stream
  mutation test segfaulted (a corrupted range coder can consume input
  past the end); restored the bounds check.
- `-Os` / `-O2` on cmfast2.o: see binary size above.
## B=200 small-file decode speed (profile 42 `aurora3f`, SPEC 78)

`aurora3f` is an opt-in fast-decode preset of Aurora3 (profile 42,
reusing block codec 8's raw block format; no new codec id, no auto
trial).  It uses Huffman-only command streams (`ru=0`), 9-bit literals,
`raw_sel<=2 && ctx_fixed=1` configs, an 8-pen token penalty list and 22
`fast_extra` + 19 small-file configs (n<=32 KB).  The decoder
optimizations are shared with profile 41 (pointer `copy_match` with
safe16/safe8, specialized `EXEC_LOOP_B`/`EXEC_LOOP_R`, super-table
command loop, fast command loop, `rbit`+`tused` Huffman build, 16 KB
cmdbuf padding, unrolled literal loop); profile 41 streams are
byte-identical (paper1 17,507 B md5 60a91dcc..., fields.c 3,000 B md5
a093d621..., alice29 48,580 B, trans 16,923 B).

Two decoder correctness bugs were found by the replay and fixed:
`cp_row` was not reset at a 960-token chunk boundary when `rep_flag`
was set, and the command bit reader refilled only when `cnbits < 32`
while a distance code (up to 9 bits) plus distance extra bits (up to
30) can consume 39 bits (mozilla 51,220,480 B, fine=2, eb=24,
underflowed at cnbits=32); the threshold is now 40 bits in all three
command loops.  Mozilla now roundtrips (17,659,735 B stream, 113.3 MB/s
CPU decode); all 42 files roundtrip with aurora3f.

Official B5 replay (SPEC 78, pinned CPU 2, reps 3 / reps-large 1, load
4.2-5.0, ~5,110 s; echo fresh for all 19 profiles, zstd 1.5.7 baseline
reused from cache_official.json with `--no-zstd`; cache
/home/timmy/tmpbuild/echo32/cache_p42.json, JSON
/home/timmy/tmpbuild/echo32/replay_p42_fix.json):

| B (MB/s) | echo MB | zstd MB | wins | chosen (top) |
|---:|---:|---:|---:|---|
| 1 | 53.05 | 56.69 | 41/42 (97.6%) | cmfast:31, elzaf:2048:3, aurora3:3, elzai:2048:2, auto:2, aurora:1 |
| 2 | 55.03 | 56.69 | 38/42 (90.5%) | cmfast:18, aurora3:10, aurora3f:4, elzaf:2048:6, elzai:2048:3, aurora:1 |
| 5 | 56.84 | 56.69 | 33/42 (78.6%) | aurora3:22, aurora3f:6, elzaf:2048:6, elzai:2048:5, aurora:3 |
| 10 | 56.84 | 56.69 | 33/42 (78.6%) | aurora3:22, aurora3f:6, elzaf:2048:6, elzai:2048:5, aurora:3 |
| 50 | 58.30 | 58.34 | 31/42 (73.8%) | aurora3:28, aurora3f:7, aurora:6, elzaf:2048:1 |
| 200 | 69.77 | 69.33 | 14/42 (33.3%) | zf5:20, turbo:8, zf6:4, aurora3:3, aurora3f:1, aurora:1, zfca:3 |
| 600 | 136.98 | 0.00 | 0/42 (0.0%) | turbo:18, zf6:3, raw:2, zf5:1 |

Overall 190/294 = 64.6% (baseline 186/294 = 63.3%).  B=200 wins 14/42
(baseline 11/42): +3 wins pic (aurora3 38,316 B at 272.4 MB/s), ptt5
(aurora3 38,316 B at 279.7 MB/s) and trans (aurora3f 16,961 B at 202.4
MB/s).  Gate >=25/42 NOT MET: 15 remaining target files need 1.08-2.35x
decode speedups (progl 1.08x, kennedy 1.08x, lcet10 1.15x, alice29
1.23x, news 1.26x, bib 1.32x, asyoulik 1.35x, paper3 1.54x, paper1
1.55x, paper6 1.62x, cp.html 1.66x, geo 1.83x, fields.c 2.01x, progc
2.02x, paper4 2.35x); warm in-process (`a3bench_fix_g`, min of 20, core
2, load ~4.7) only ptt5 (383.5) and trans (215.9) reach >=200 MB/s
(progl 194.6 is just below).  B=2 is 38/42 vs baseline 41/42: the 3 extra losses (obj1,
dickens, ooffice) are cmfast decode-speed noise under load (cmfast
unchanged, sizes identical; replay 1.91/1.85/1.66 MB/s vs baseline
2.15/2.93/2.22; direct re-measurements 2.02/2.29/1.89 MB/s).  B=50 is
31/42 vs baseline 27/42 (+4 wins geo, paper2, paper4, grammar.lsp);
echo bytes 58,303,143 vs 58,301,268 (+1,875 B) from aurora3 speed noise
on alice29/ooffice.  B=1/5/10 unchanged.

| file | aurora3f B | zstd B=200 (level) | delta | CLI dec MB/s | warm MB/s | result |
|---|---:|---:|---:|---:|---:|---|
| calgary/bib | 30,739 | 31,924 (22) | -3.71% | 151.8 | 151.5 | size win, <200 MB/s |
| calgary/geo | 62,304 | 68,426 (5) | -8.95% | 109.2 | 109.8 | size win, <200 MB/s |
| calgary/news | 121,083 | 127,737 (15) | -5.21% | 158.2 | 157.5 | size win, <200 MB/s |
| calgary/paper1 | 17,473 | 17,618 (19) | -0.82% | 129.3 | 156.6 | size win, <200 MB/s |
| calgary/paper3 | 17,162 | 17,183 (19) | -0.12% | 130.0 | 146.8 | size win, <200 MB/s |
| calgary/paper4 | 5,288 | 5,520 (5) | -4.20% | 85.2 | 112.0 | size win, <200 MB/s |
| calgary/paper6 | 12,680 | 12,728 (19) | -0.38% | 123.3 | 146.4 | size win, <200 MB/s |
| calgary/pic | 42,002 | 43,537 (22) | -3.53% | 372.7 | - | win (aurora3 38,316 B at 272.4) |
| calgary/progc | 12,746 | 12,790 (19) | -0.34% | 98.8 | 131.2 | size win, <200 MB/s |
| calgary/progl | 15,110 | 15,150 (22) | -0.26% | 185.6 | 194.6 | size win, <200 MB/s |
| calgary/trans | 16,961 | 17,294 (22) | -1.93% | 202.4 | 215.9 | win (aurora3f) |
| canterbury/alice29.txt | 49,082 | 49,211 (20) | -0.26% | 162.5 | 162.4 | size win, <200 MB/s |
| canterbury/asyoulik.txt | 45,071 | 45,137 (22) | -0.15% | 147.8 | 151.9 | size win, <200 MB/s |
| canterbury/cp.html | 7,621 | 7,713 (19) | -1.19% | 120.6 | 142.9 | size win, <200 MB/s |
| canterbury/fields.c | 2,983 | 3,015 (19) | -1.06% | 99.6 | 147.6 | size win, <200 MB/s |
| canterbury/kennedy.xls | 89,418 | 106,588 (7) | -16.11% | 184.4 | 187.9 | size win, <200 MB/s |
| canterbury/lcet10.txt | 122,177 | 127,497 (15) | -4.17% | 173.2 | 185.5 | size win, <200 MB/s |
| canterbury/ptt5 | 42,002 | 43,537 (22) | -3.53% | 354.9 | 383.5 | win (aurora3 38,316 B at 279.7) |

Decode cost (cachegrind, `a3bench_fix_g`, 1 rep, cold harness):
fields.c 347,540 Ir (31.2 Ir/byte), paper4 448,301 (33.7), paper1
947,621 (17.8), trans 1,045,486 (11.2), kennedy 17,212,405 (16.7);
branch mispredicts 6,765 / 7,681 / 12,966 / 17,831 / 53,962.  VmHWM
(CLI decode, Python RUSAGE_CHILDREN ru_maxrss): fields.c 11,392 KiB,
paper1 11,264 KiB, kennedy 11,536 KiB, enwik8_8m 14,952 KiB.
Verification: non-LTO `make test` RC=0 (431.1 s; C tests + tests/test.py
all passed incl. the new `aurora3 chunk-boundary` test + hdr_fuzz
2005/0 + numeric 7/0 + pturbo 0 failures + prism all passed); Tear 18
pass / 0 fail (2,573 expect calls, 20.85 s); UBSAN clean on 12 aurora3f
encode+decode files, mozilla/enwik8_8m decode, chunk-boundary input and
120 mutated/truncated frames (40 ok / 80 reject / 0 bad); valgrind 0
errors / no leaks on paper5/fields.c enc+dec, enwik8_8m and mozilla
dec.  Final LTO build: `make -j2` RC=0 (359.1 s): ./echo and ./echo_text
1,245,708 B each (echo sha256
22eb2a5b17633ae28fc0b859f897bbe5be1c10ba294030d39b5957077d37da1c;
echo_text sha256
fd66b887b8dcf3a812cf0f5fea963172dc96453c8260692874fb5fb527c104a7),
70,716 B below /usr/bin/zstd 1,316,424 B (the aurora3.o -O2
-fno-unroll-loops rule keeps the binary below zstd; -O3
-funroll-loops was 1,376,780 B); LTO `make test` RC=0 (383.9 s: C
tests coder 400,000/0, protocol/session/ppm/prism/zf5/cmfast passed;
tests/test.py all passed incl. aurora3 chunk-boundary; hdr_fuzz
2005/0; numeric 7/0; pturbo 0 failures; prism all passed); scorecard
16 wins / 0 losses / 1 tie of 17 (binary size
1,245,708 vs 1,316,424 B; size all 756,926 vs 1,045,843 B; target
285,378 vs 551,031; numeric 285,435 vs 588,193; tiny size 254 vs
337 B; tiny latency 5,712 vs 11,199 ms; speed RSS 2,188 vs 3,452
KiB; size RSS 11,588 vs 12,100 KiB; deps 4 vs 7; determinism tie;
incompressible 200,004 vs 200,019 B; segmented 163,476 vs 317,720
B; bulk enc/dec 5/5; model bytes win; feature surface win;
parallel 4T enc 397/128, dec 959/335 MB/s; log
/home/timmy/tmpbuild/echo32/logs/scorecard_p42.log).

## Aurora4: closing the B=5/10/50 aurora3 ratio gaps (SPEC 77)

`aurora4` (profile 45) is variant 1 of `src/aurora3.c`: same block codec
8, raw block format version 1 (9-byte header), opt-in (no auto trial).
Variant 0 is profile 41 and stays byte-identical; profile 42 is
`aurora3f` (SPEC 78), profile 43 is `cmfast2` (SPEC 76) and profile 44
is reserved for ECHO-33; both aurora3 presets coexist in the merged
tree.  It
closes the 0.5-6.5% aurora3 ratio gaps on 8 of the 11 files losing at
B=5/10/50 (obj1, progp, dickens, reymont, mr, ooffice, nci, webster);
xml, samba and mozilla remain losses (see SPEC 77 for the rejected
experiments).

Per-file result on the 8 target files (final LTO CLI sizes; zstd B=50 =
zstd -19/-22 selection from the official cache; decode MB/s and encode
CPU are the official replay figures):

| file | aurora4 B | zstd B=50 B | delta B | aurora3 B | decode MB/s | encode CPU s |
|---|---:|---:|---:|---:|---:|---:|
| obj1 | 9,785 | 9,828 | -43 | 9,878 | 69.14 | 1.9 s |
| progp | 10,423 | 10,448 | -25 | 10,501 | 158.77 | 2.2 s |
| dickens | 2,846,984 | 2,849,941 | -2,957 | 2,865,733 | 83.88 | 86.1 s |
| reymont | 1,342,384 | 1,348,458 | -6,074 | 1,359,737 | 120.84 | 50.5 s |
| mr | 3,046,912 | 3,107,144 | -60,232 | 3,124,184 | 63.14 | 73.4 s |
| ooffice | 2,563,948 | 2,595,003 | -31,055 | 2,639,546 | 58.93 | 29.3 s |
| nci | 1,602,822 | 1,664,984 | -62,162 | 1,748,792 | 273.74 | 112.7 s |
| webster | 8,463,222 | 8,679,359 | -216,137 | 9,110,557 | 110.80 | 162.3 s |

Encode trade-off: aurora4 is 1.46x aurora3 encode CPU on obj1, 1.56x
progp, 2.29x dickens, 2.33x reymont, 2.43x mr, 1.89x ooffice, ~12x
webster (163 s vs 13 s) and ~40x nci (121 s vs 3 s; aurora3's parse is
very fast on long matches); absolute encode times 1.7-163 s, tiny files
1.9-3.0 s vs 0.1 s.  The defaults were chosen for ratio: iters=2 loses
reymont (1,350,205 B raw vs zstd 1,348,458) and shrinks dickens's
margin to 761 B; cfgmax=37 on mr is 3.4 KB smaller but ~90 s vs 70 s
CPU; nci iters=3 is 1,575,400 B at ~238 s CPU vs 1,602,816 B at 128 s
CPU.

Codec changes (variant 1 only): 64 literal contexts (nctx_log2 up to
6), raw_sel up to 31, nt up to 64, 37 new configs before the old list
(cfgmax 12 for n>1 MB); deeper parse defaults (depth 128/nice 256 for
n<=1 MB, depth 64/nice 128 for larger, iters 3 up to 12 MB, iters 2
above); min-match-3 hash chain in greedy and DP; DP literal-run length
state with per-run-context run_price; variant 1 distance buckets
(len<=3 -> 0, else 1+(len-4)>>3); tiny-file fast path preferring a
raw_sel<=2 config within 32 B of the best.  Decoder: lit_info_b[256]
precomputed for all raw_sel (removes the ctx_map + lit_info_ctx double
lookup in a3_lit_run), 64-context arrays, variant distance buckets in
the command loops and super_tab.  Build: aurora3.o is compiled with
`-O2 -fno-unroll-loops` (hot loops are hand-unrolled; this shrank
aurora3.o 226,877 -> 164,957 B non-LTO, sped up decode (obj1 57 -> 61
MB/s, progp 128 -> 151, ooffice 54.8 -> 57.0 in-process; streams
byte-identical); with it the final merged LTO binary (master f34d3655)
is 1,212,956 B, 103,468 B below zstd 1,316,424 B, while without it the
earlier 295d5e7b-merged build was 1,376,780 B, over zstd).

Official B5 replay (merged LTO binary = master bbe00ad8 + aurora4 as
profile 44, 21 profiles incl. cmfast2, aurora3f and aurora4, pinned
CPU 0, reps 3 / reps-large 1, cache cache_official_final2.json, log
replay_official_final2.log; the final PR binary adds master f34d3655
elza decode speedups (codec 3, byte-identical) and renumbers aurora4
44 -> 45, target sizes re-verified unchanged):
215/294 = 73.1% (baseline 186/294 = 63.3%; SPEC 78 190/294 =
64.6%; SPEC 76 197/294 = 67.0%).  Per budget: B=1 41/42, B=2 41/42,
B=5 41/42, B=10 40/42, B=50 38/42, B=200 14/42, B=600 0/42.
B=50 losses: xargs.1[turbo:2845 vs z19:1724], mozilla[aurora4:15371398 vs z19:15065760], samba[aurora4:4073014 vs z19:3897788], xml[aurora4:465287 vs z19:452941].
B=5 losses: samba[aurora4:4073014 vs z19:3897788].
B=10 losses: samba[aurora4:4073014 vs z19:3897788], xml[aurora4:465287 vs z19:452941].
Target files decode 58.93-273.74 MB/s CPU (min ooffice); encode 1.9-162.3 s.


Verification (final merged LTO binary on master f34d3655, ./echo and
./echo_text 1,212,956 B, 103,468 B below zstd 1,316,424 B): `make test`
RC=0 (7m18s, 726 ok lines incl. cmfasttest/cmfast2test, tests/test.py
with new aurora4 regressions and SPEC 78's aurora3f tests, hdr_fuzz
2,512/0, numeric, pturbo, prism); non-LTO tests/test.py 528 ok; UBSAN
clean on 11 inputs x aurora4/aurora3; valgrind 0 errors / 0 leaks on
aurora4 enc/dec obj1; profile 41 output byte-identical to the
pre-change binary on obj1, xml.2m, dickens.2m, alice29.txt; merged
aurora3/aurora3f sizes match SPEC 78 and aurora4 (profile 45) sizes
match the pre-merge binary on the final binary (8 target files + 12
small-file cross-checks, all roundtrip); Tear 18 pass / 0 fail / 2,588
expect() calls (17.37 s); scorecard 16 wins / 0 losses / 1 tie of 17
(binary size 1,212,956 vs 1,316,424 B win; tiny latency 3,921 vs 7,187
ms; speed RSS 2,160 vs 3,456 KiB; size RSS 11,448 vs 12,084 KiB;
parallel 4T enc 464/178, dec 1,048/369 MB/s); cachegrind decode
aurora3.c Ir/byte obj1 24.90, progp 11.87, ooffice 29.98, dickens 16.91
(totals incl. harness 32.23 / 15.10 / 30.05 / 16.94); VmHWM encode /
decode KiB obj1 22,996 / 11,520, progp 24,796 / 11,392, ooffice
158,992 / 13,196, nci 592,656 / 38,132, webster 776,680 / 59,136.

## B=200 small-file decode speed follow-up (profile 46 `aurora3s46`, SPEC 81)

`aurora3s46` is an opt-in small-file fast-decode preset of Aurora3
(profile 46, reusing block codec 8's raw block format; no new codec id,
no auto trial).  Encoder preset (`aurora3_raw_compress_small46`):
`g_fast=1` + `g_small=1` + `g_small46=1`, 21 configs = the 20
profile-44 configs plus new config 20 {nctx_log2=2, ndctx=1,
raw_sel=22, ctx_fixed=1, shared_bm=1, lit_bits_sel=0, lenctx_mode=0,
runctx_mode=0, ntables=4, fine=0, variant=0}; raw_sel=22 (unused by
existing profiles) is a new literal context `(prev >> 5) & 3`
(a3_raw_bits(22)=2, a3_raw_size(22)=4, lit_mode=3); iters=5 for n <=
1 MB; actual-size selection: candidates within min_est + 100 + 64 +
(n >> 12) are actually encoded (with reparse rpens {8,16,24} for n <=
1 MB and iters > 1), then the first config in speed order
`a3_small46_order[21]` {20,16,10,0,17,11,1,18,19,12,13,2,3,4,5,14,15,6,7,8,9}
whose actual size <= min_act + 100 is picked (single candidate, rank
check `a3_small46_rank`).  Profile 44 encoder/config list/selection is
unchanged: all 29 calgary+canterbury files profile 44 sizes match the
baseline cache exactly (0 diffs); profile 41/42 output is unchanged.

Decoder: new `a3_cmd_loop_huff_nd1_fused3` for ndctx=1, runctx=0,
lenctx=0, fine=0, raw_sel=22, lit_mode=3 streams (profile 46 config
20): 256/512-entry super table (command symbol + length symbol),
inlined literal decode with 4-context 512-entry literal tables indexed
by `(prev >> 5) & 3`, aarch64 `bfi` literal index (`idx = lbuf & 511;
bfi idx, prev >> 5, #9, #2`) with pointer-offset fallback, COPY16
ldp/stp for short matches, 4-literal unrolled EXEC_LITS.
`a3_cmd_loop_huff_nd1_fused2` handles the other ndctx=1 streams
(profiles 41/42/44/45/46 configs with raw_sel<=2 etc.) and is 15-28%
faster than the old nd1 loop on text files in interleaved A/B (min of
15, CPU 2, ECHO_CPU_TIME=1; master non-LTO echo_base vs new non-LTO
echo_opt46_final): paper1 367->297 us, alice29 813->654, asyoulik
742->578, paper3 320->269, paper6 285->244, progc 266->228, cp.html
172->150, paper4 127->108; fields.c 94->97, geo 855->841.
`a3_cmd_loop_huff_nd1_fused` handles the remaining nd1 cases.

Final LTO binary (`make -j2`, 259.4 s): ./echo 1,249,820 B (sha256
c10120df86d49787a6ff9233b35065c5e355c2fb39839bf3467d44fb87d61793),
./echo_text 1,245,724 B (sha256
48f00a82c30a6a5657eec691666d52d3474ec662004417c4c0bfdabab149eb13),
66,604 B below /usr/bin/zstd 1,316,424 B.  Official B=200 replay with
the final LTO binary (10 target files re-measured with
bench_budget.py --remeasure, CPU 2, reps 3 / reps-large 1, load
1.1-1.5, 271.9 s; 32 non-target files reused from cache_p44c.json;
cache /home/timmy/tmpbuild/echo33/cache_p46_final.json, log
/home/timmy/tmpbuild/echo33/replay_p46f.log): 22/42 wins (baseline
20/42; +2 flips: alice29 49,057 B at 220.10 MB/s via aurora3s46 and
asyoulik 45,009 B at 208.28 MB/s via aurora3s; paper1 17,541 B at
199.85 MB/s is 0.075% below the 200 MB/s gate and measured 210.12
MB/s with the non-LTO binary).  Gate >=25/42 NOT MET.  Profile 46
ratio gate met on all 10 target files:

| file | aurora3s46 B | zstd B=200 (level) | delta | LTO dec MB/s | result |
|---|---:|---:|---:|---:|---|
| calgary/paper3 | 17,173 | 17,183 (19) | -0.06% | 174.25 | size win, <200 |
| calgary/paper6 | 12,704 | 12,728 (19) | -0.19% | 158.11 | size win, <200 |
| calgary/progc | 12,737 | 12,790 (19) | -0.41% | 194.17 | size win, <200 |
| calgary/paper1 | 17,541 | 17,618 (19) | -0.44% | 199.85 | size win, <200 |
| canterbury/cp.html | 7,621 | 7,713 (19) | -1.19% | 148.21 | size win, <200 |
| canterbury/fields.c | 2,980 | 3,015 (17) | -1.16% | 89.20 | size win, <200 |
| calgary/paper4 | 5,285 | 5,520 (5) | -4.26% | 98.41 | size win, <200 |
| canterbury/alice29.txt | 49,057 | 49,211 (20) | -0.31% | 220.10 | win |
| canterbury/asyoulik.txt | 44,908 | 45,137 (19) | -0.51% | 167.80 | win via aurora3s 45,009 @ 208.28 |
| calgary/geo | 62,304 | 68,426 (5) | -8.95% | 124.73 | size win, <200 |

The 8 remaining target files need 1.00-2.24x decode speedups (paper1
1.00x, progc 1.03x, paper3 1.15x, paper6 1.26x, cp.html 1.35x, geo
1.60x, paper4 2.03x, fields.c 2.24x).  Non-LTO binary (983,604 B,
echo_opt46_final) measured 23/42 at B=200 (paper1 210.12, alice29
247.70, asyoulik 230.11 flips; paper3 176.23, progc 182.54, paper6
184.08, cp.html 151.87, fields.c 139.38, paper4 119.69, geo 130.28
MB/s); interleaved A/B (min of 15, CPU 2) shows the LTO binary 5-10%
slower on small-file decode than the non-LTO binary (paper3 293 vs
269 us, paper6 259 vs 244, cp.html 162 vs 150, fields.c 104 vs 97,
paper4 120 vs 108, alice29 666 vs 654, asyoulik 584 vs 578), likely
code layout/icache (LTO 1,249,820 B vs 983,604 B).  Both are below the
>=25/42 gate.  Other small B=200 losses with profile 46 do not beat
zstd: obj1 10,104 vs 9,829; obj2 72,149 vs 70,213; paper2 27,781 vs
27,557; progp 10,496 vs 10,448; sum 11,330 vs 11,101.  Per-budget
replay (cache_p46_final.json, 32 non-target files from
cache_p44c.json):

| B (MB/s) | echo MB | zstd MB | wins | chosen (top) |
|---:|---:|---:|---:|---|
| 1 | 52.53 | 56.69 | 41/42 (97.6%) | cmfast2:24, cmfast:7, aurora3:3, aurora4:3 |
| 2 | 52.53 | 56.69 | 41/42 (97.6%) | cmfast2:24, cmfast:9, aurora3:3, aurora4:3 |
| 5 | 54.29 | 56.69 | 41/42 (97.6%) | cmfast2:16, aurora4:9, aurora3:7, elzai:2048:3 |
| 10 | 55.59 | 56.69 | 40/42 (95.2%) | aurora4:19, aurora3:10, elzai:2048:4, aurora3f:3 |
| 50 | 56.32 | 58.34 | 39/42 (92.9%) | aurora4:26, aurora3:10, aurora3f:3, aurora3s46:2 |
| 200 | 67.42 | 69.33 | 22/42 (52.4%) | aurora3s:9, turbo:9, zf5:8, aurora3f:4 |
| 600 | 115.08 | 0.00 | 0/42 (0.0%) | turbo:16, zf6:5, zf5:2, raw:2 |

Overall 224/294 = 76.2% (SPEC 79 222/294 = 75.5%; B=200 echo served
39/42, zstd 38/42).

Decode cost (cachegrind, `a3reps_opt46`/`a3reps_opt48`, NOWARM=1,
reps=2 minus reps=1, CPU 2, s46n/*.a3 streams; opt46 = pre-bfi, opt48
= final bfi decoder): paper3 500,749 Ir / 5,119 Bcm (opt46 507,001 /
5,136; 10.76 Ir/byte), paper6 402,996 / 5,121 (408,087 / 5,104;
10.58), progc 412,041 / 5,207 (417,607 / 5,235; 10.40), paper1
525,711 / 6,109 (531,595 / 6,095; 9.89), cp.html 261,000 / 4,443
(267,994 / 4,450; 10.61), fields.c 142,741 / 2,080 (144,415 / 2,081;
12.80), paper4 192,967 / 2,437 (196,368 / 2,447; 14.52), alice29
1,366,135 / 12,399 (1,366,223 / 12,342; 8.98), asyoulik 1,253,850 /
11,952 (1,253,707 / 11,934; 10.02), geo 1,500,473 / 2,986 (1,500,492
/ 2,952; 14.65).  The bfi literal index saves 1,674-6,994 Ir (-1.2%
to -2.6%) on the fused3 files and is neutral on the fused2 files
(alice29 -88, asyoulik +143, geo -19 Ir); Bcm within +-57.  VmHWM
(KiB, /tmp/rss wrapper): encode profile 46 18,536-28,160 (profile 44
18,536-28,172); decode profile 46 2,272-2,528 (profile 44 2,260-2,532;
zstd -19 decode 2,380-2,424).  Encode CPU 0.650-2.259 s (0.014-0.088
MB/s) on the 10 targets (opt-in small-file profile; encode is slow).

Rejected with numbers: forced sparse literal-length header for the new
context (decompress_block +2,371 Ir paper3, +2,723 paper6, +933 progc,
+2,591 paper1, +175 fields.c, +927 paper4; Bcm +107..+129); opt50
specialized EXEC_LITS run=0/1/2/3 (Ir -4,919..-8,499 on
paper3/paper6/progc/paper1 but Bcm +707..+1,298 and warm timing 4-6%
slower: paper3 197.3 vs 208.4, paper6 164.3 vs 172.4, progc 170.9 vs
175.3, paper1 213.2 vs 221.3); opt52 guarded top-of-loop command
refill `if (cnbits < 40) CREFILL_FAST();` in fused3 (Ir -6,891..-8,697
but Bcm +1,799..+2,667 and warm timing slower: paper3 195.6 vs 200.0,
paper6 162.5 vs 163.5, progc 165.2 vs 168.2, paper1 209.6 vs 212.5);
opt51 safe16/safe8 moved to slow paths (Ir paper3 -1,473, paper6 -654,
paper1 -1,138, progc -112, cp.html +1,334, fields.c +97, paper4 +3;
timing mixed: paper3 196.4 vs 197.3, paper6 160.6 vs 162.0, progc
170.3 vs 167.2, paper1 211.3 vs 211.9 — not applied); warm-up streams
warm7/warm8 for fused3 (clitest min-of-5 first decode: paper3 235.8 vs
232.7, paper6 198.9 vs 205.4, progc 221.2 vs 203.2, paper1 249.8 vs
247.6 — inconsistent, reverted); c1 config (smaller streams: progc
12,684 vs 12,732, paper6 12,633 vs 12,699, paper3 17,106 vs 17,168,
paper1 17,436 vs 17,536, but decode Ir 10-14% worse: progc +53,620,
paper6 +51,634, paper3 +49,167, paper1 +53,671); earlier lab variants
(opt3-opt36) rejected on Ir/Bcm/timing during exploration.  Cold-start
penalty (clitest first decode vs hot third decode): paper3 256.1 vs
215.4 us, paper6 195.9 vs 172.3, progc 211.9 vs 181.5, paper1 266.5
vs 222.0; CLI min-of-15 decode CPU: paper3 241 us (193.1 MB/s),
paper6 207 us (184.1), progc 214 us (185.1), paper1 273 us (194.7).

Verification: LTO `make -j2` RC=0 (259.4 s): ./echo 1,249,820 B
(sha256 c10120df86d49787a6ff9233b35065c5e355c2fb39839bf3467d44fb87d61793),
./echo_text 1,245,724 B (sha256
48f00a82c30a6a5657eec691666d52d3474ec662004417c4c0bfdabab149eb13),
66,604 B below zstd 1,316,424 B; LTO `make test` RC=0 (C tests coder
400,000/0, protocol/session/ppm/prism/zf5/cmfast/cmfast2 passed;
tests/test.py all passed; hdr_fuzz, numeric, pturbo, prism passed;
log /home/timmy/tmpbuild/echo35/maketest_lto_p46.log); `make tear-test`
RC=0 (18 pass / 0 fail / 2,577 expect() calls, 19.00 s); UBSAN (lab
build echo_ubsan46, -O1 -g -fsanitize=undefined
-fno-sanitize-recover=all) clean on profile 46 encode+decode of the 10
targets and 100 mutated/truncated streams (31 ok, 69 clean reject, 0
bad); valgrind memcheck 0 errors / no definite leaks on profile 46
encode+decode of the 10 targets; roundtrip 29 calgary+canterbury files
for profiles 46 and 44 OK; profile 44 sizes match the baseline cache
exactly (0 diffs); scorecard 16 wins / 0 losses / 1 tie of 17 (binary
size 1,249,820 vs 1,316,424 B; size all 756,926 vs 1,045,843 B;
target 285,378 vs 551,031; numeric 285,435 vs 588,193; tiny size 254
vs 337 B; tiny latency 5,297 vs 9,283 ms; speed RSS 2,156 vs 3,572
KiB; size RSS 11,608 vs 12,100 KiB; deps 4 vs 7; determinism tie;
incompressible 200,004 vs 200,019 B; segmented 163,476 vs 317,720 B;
bulk enc/dec 5/5; model bytes win; feature surface win; parallel 4T
enc 383/136, dec 924/345 MB/s; log
/home/timmy/tmpbuild/echo35/scorecard_p46.log).

## Aurora5: closing the samba/xml/mozilla B5 ratio gaps (SPEC 82)

`aurora5` (profile 47) is variant 2 of `src/aurora3.c`: same block codec
8, raw block format version 2 (4 extra header bytes for ndctx/lenctx/
runctx modes; the decoder accepts versions 0/1/2), opt-in (no auto
trial).  Variant 0 is profile 41 and stays byte-identical; profiles
42/44/45/46 coexist (merged master e0206897).  It closes the samba,
xml and mozilla ratio gaps: 10 of 11 B5 cells flip (samba
B=1/2/5/10/50, xml B=10/50/200, mozilla B=50/200); samba B=200 is
unreachable (negative result in SPEC 82).

Per-file result on the three target files (final LTO CLI sizes; zstd
B=50 = zstd -19/-22 selection from the official cache; decode MB/s and
encode CPU are the official replay figures unless noted):

| file | aurora5 B | zstd B=50 B | delta B | aurora4 B | decode MB/s | encode CPU s |
|---|---:|---:|---:|---:|---:|---:|
| samba | 3,888,948 | 3,897,788 | -8,840 | 4,073,014 | 62.01 | 148.38 |
| xml | 452,617 | 452,941 | -324 | 465,287 | 253.74* | 75.48 |
| mozilla | 14,761,272 | 15,065,760 | -304,488 | 15,371,398 | 75.66 | 389.68 |

* xml|aurora5 was re-measured with `--only silesia/xml --remeasure
--reps-large 5` on an idle box (load 0.4-0.8): 0.0211 s CPU =
253.74 MB/s; the replay's single reps-large=1 measurement hit sibling
load (0.0371 s = 144.02 MB/s).  Quiet-box direct runs: xml
0.0201-0.0281 s, samba 0.333-0.339 s (63.7-64.9 MB/s), mozilla
0.657-0.669 s (76.5-78.0 MB/s).

mozilla B=200: `zf5:1048576` 17,986,491 B vs zstd -3 18,227,296 B
(-240,805 B) at 286.71 MB/s CPU decode (0.1787 s; encode 28.95 s CPU).

Codec changes (variant 2 only): adaptive matched-literal range coder
(LZMA-style binary range coder, 11-bit probabilities, shift 5, 64
clusters x 768 probs, uniform init 1024) for raw_sel=33 at 8 MB < n <=
32 MB; 128 distance contexts with pdb4 and lenctx_mode=5 (64 len
contexts); config lists 4/18/24 entries (n<=1 MB / 1-8 MB and >32 MB /
8-32 MB, the last adding nd=128/len=5); rANS disabled (ru=0, static
Huffman) for n > 32 MB.  Decoder fast paths: a3_dbase_tab[32] lookup,
prev_pdb skipped when ndctx<=64, ndctx==64/32 branches.  zf5:W widens
the ZF5 encoder match window (same profile 38, same wire format,
default `zf5` byte-identical).  Restored the functional A3_* env hooks
dropped by the variant-2 rewrite.

Decode cost (cachegrind, decode call incl. process startup, LTO
binary): xml 36,034,108 Ir = 6.74 Ir/byte; samba 594,747,534 Ir =
27.53 Ir/byte; mozilla 828,287,434 Ir = 16.17 Ir/byte.  VmHWM decode
(maxrss): xml 8,976 KiB, samba 30,996 KiB, mozilla 81,664 KiB; VmHWM
encode xml 184,460 KiB, samba 499,020 KiB, mozilla 1,142,404 KiB.

Official B5 replay (merged LTO binary = master e0206897 + aurora5 +
zf5:1048576, 25 profiles incl. aurora3s46, pinned CPU 0, reps 3 /
reps-large 1, cache cache_p82.json derived from ECHO-35's
cache_p46_final.json, --offline, new profiles measured fresh; xml
re-measured as above, report regenerated from the cache):
234/294 = 79.6% (baseline cache_p44c replay 222/294 = 75.5%; ECHO-35
merged replay 224/294 = 76.2%).  Per budget: B=1 42/42 (51.87 vs
56.69 MB), B=2 42/42 (51.88 vs 56.69), B=5 42/42 (53.33 vs 56.69),
B=10 42/42 (54.44 vs 56.69), B=50 42/42 (55.09 vs 58.34 MB), B=200
24/42 (66.57 vs 69.33 MB; Echo serves 39/42, zstd 38/42), B=600 0/42
(115.08 vs 0.00 MB; Echo serves 25/42, zstd 0/42).  Flips vs baseline:
samba B=1/2/5/10/50, xml B=10/50/200, mozilla B=50/200 (10 cells from
aurora5/zf5:1048576) plus alice29/asyoulik B=200 (from merged
master's aurora3s46/aurora3s); no losses.  B=50 chosen: aurora4:16,
aurora3:10, aurora5:10, aurora3s46:3, aurora3f:2, aurora:1.  B=200
chosen: aurora3s:9, turbo:9, zf5:8, aurora3f:4, zf5:1048576:2,
aurora3:2, aurora3s46:1, zf6:1, aurora5:1, zfca:1, aurora4:1.

Verification (merged LTO binary): LTO `make -j2` RC=0 (258.7 s):
./echo 1,290,772 B (sha256
35202876f3f5467a058f37a0d6de939f3c883c0bc3bd7854ae05b26a4cf06e70),
./echo_text 1,286,676 B (sha256
e7d669c837ed5a8deb1113c7cae3461a8a0e4142392eb1a52028f7e4f6b15b00),
25,652 B below zstd 1,316,424 B; LTO `make test` RC=0
(RC=0 (322.8 s; 730 ok lines, 0 fail; hdr_fuzz 0 failures; prism all passed)); non-LTO `make test` RC=0 (407.5 s, 0
failures); `make tear-test` RC=0 (18 pass / 0 fail / 2,572 expect()
calls, 18.97 s); UBSAN clean on xml/samba/mozilla decode and
aurora3s46 alice29 encode+decode (RT_OK; fixed a misaligned uint16_t
store in the adaptive decoder's aprob init); valgrind memcheck 0
errors on xml/samba/mozilla decode (RT_OK); scorecard 16 wins / 0
losses / 1 tie of 17 (binary size 1,290,772 vs 1,316,424 B; size all
756,926 vs 1,045,843 B; target 285,378 vs 551,031; numeric 285,435 vs
588,193; tiny size 254 vs 337 B; tiny latency 5,192 vs 9,221 ms;
speed RSS 2,160 vs 3,464 KiB; size RSS 11,592 vs 12,088 KiB; deps 4
vs 7; determinism tie; incompressible 200,004 vs 200,019 B; segmented
163,476 vs 317,720 B; bulk enc/dec 5/5; model bytes win; feature
surface win; parallel 4T enc 744/220, dec 1280/370 MB/s); roundtrip
xml/samba/mozilla OK; byte-identical encode vs master 95aaa57b on
english.txt, fields.c, grammar.lsp, bin100k for aurora3, aurora3f,
aurora3s, aurora4, zf5 (ok=1); aurora3s46 sizes match ECHO-35's cache
(alice29 49,057 B).

Rejected experiments (numbers in SPEC 82): split high-adaptive /
low-static literal coding (samba literal stream 1,626,902 B vs
1,606,379 B full adaptive); 8-bit probabilities (1,633,936 B and
slower 0.278 s vs 0.204 s for 1.85M literals); branchless rANS renorm
(mozilla 1.20-1.59 s vs 1.10-1.38 s under the same load); ndctx<=32
for n>32 MB (mozilla 14,680,231 B at 0.888-1.234 s, no speed win);
rANS for mozilla (14,669,963 B at 0.933-0.976 s = 52.5-54.9 MB/s,
borderline B=50 vs Huffman 14,761,272 B at 0.678-0.711 s = 72.0-75.5
MB/s); block splitting, hash-chain + BT combined finder, cmap_cond
(single global delta distribution) rejected earlier in the lab.

## FPPM: fast PPM / LZ77+matched-literal codec (profile 49 `fppm`, codec 9, SPEC 84)

`fppm` is an opt-in codec (profile 49, block codec 9 `fppmblk[:KB]`,
separate object `src/fppm.c` / `src/fppm.h`, no auto trial).  It has two
block modes chosen by the encoder: mode 0 is a pure order-4/2 PPM with
order-1/0 fallback, update exclusion, 2-way order-4 hash table (2^14
buckets), direct order-2 table (2^13), 4 inline symbols per 12-byte
slot, pool blocks 8/16/32/64 with group sums, adaptive escape table
esc_p[4*13] indexed (k, totb), rescale at count 255 or tot 4095; mode 1
is LZ77 (hash4 20-bit head, ring prev up to 8 MB, depth 32, nice 64,
maxlen 4096, minmatch 4, 4 rep distances, lazy) with an LZMA-style
matched-literal binary tree coder (8 contexts x 0x300 probs) and an
adaptive bit-tree command coder.  BCJ filter detection, CRC32 payload,
payload [flags][crc32 LE][range stream], flags bits 0-1 mode, bits 3-5
filter.  Mode trial: n <= 1 MiB encodes both modes in full and keeps the
smaller; n > 1 MiB trials both modes on a 1 MiB middle sample.

Gate NOT met (negative result in SPEC 84).  42-file portfolio (official
replay cache, pinned CPU 1, load 8-11): aggregate 58,483,420 B vs
zstd -19 56,694,745 B = +1,788,675 B (+3.15%); smaller than zstd -19 on
24/42 files, larger on 18/42.  Decode CPU median 3.91 MB/s, min 1.40
(grammar.lsp), max 61.98 (nci); >=20 MB/s on 6/42 (samba 21.88, kennedy
31.77, xml 41.47, ptt5 44.03, pic 44.58, nci 61.98); >=50 MB/s on 1/42
(nci).  Mode 0 files (33/42) decode at 1.40-6.50 MB/s; mode 1 files
(9/42: sum, obj2, mozilla, samba, kennedy, xml, ptt5, pic, nci) at
12.14-61.98 MB/s.  Encode CPU 0.22-3.46 MB/s, median 1.15.  Official
replay 235/294 = 79.9% (unchanged from master 81314fe7; B=1/2/5/10/50
42/42, B=200 25/42, B=600 0/42); fppm chosen 0 times at every budget,
0 cells flipped vs master or vs the pre-aurora5 baseline e0206897.

| file | fppm B | zstd -19 B | delta B | decode MB/s | mode |
|---|---:|---:|---:|---:|---|
| samba | 4,497,634 | 3,897,788 | +599,846 (+15.4%) | 21.88 | 1 |
| xml | 557,705 | 452,941 | +104,764 (+23.1%) | 41.47 | 1 |
| mozilla | 16,564,611 | 15,065,760 | +1,498,851 (+9.95%) | 14.66 | 1 |
| nci | 2,180,884 | 1,664,984 | +515,900 (+31.0%) | 61.98 | 1 |
| kennedy.xls | 70,160 | 64,825 | +5,335 (+8.2%) | 31.77 | 1 |
| ptt5 | 48,959 | 43,640 | +5,319 (+12.2%) | 44.03 | 1 |
| ooffice | 2,764,600 | 2,595,003 | +169,597 (+6.5%) | 2.59 | 0 |
| sao | 5,159,844 | 5,000,572 | +159,272 (+3.2%) | 1.82 | 0 |
| enwik8_8m | 2,439,457 | 2,365,441 | +74,016 (+3.1%) | 4.17 | 0 |
| obj2 | 80,682 | 70,224 | +10,458 (+14.9%) | 13.84 | 1 |
| pic | 48,959 | 43,640 | +5,319 (+12.2%) | 44.58 | 1 |
| dickens | 2,672,230 | 2,849,941 | -177,711 (-6.2%) | 2.81 | 0 |
| mr | 2,649,849 | 3,107,144 | -457,295 (-14.7%) | 3.90 | 0 |
| osdb | 2,899,770 | 3,100,173 | -200,403 (-6.5%) | 2.63 | 0 |
| x-ray | 4,799,753 | 5,129,823 | -330,070 (-6.4%) | 2.39 | 0 |
| webster | 8,619,831 | 8,679,359 | -59,528 (-0.7%) | 3.98 | 0 |
| reymont | 1,295,169 | 1,348,458 | -53,289 (-4.0%) | 6.50 | 0 |
| alice29 | 44,477 | 49,211 | -4,734 (-9.6%) | 4.22 | 0 |
| asyoulik | 40,982 | 45,137 | -4,155 (-9.2%) | 3.50 | 0 |
| lcet10 | 111,744 | 121,336 | -9,592 (-7.9%) | 3.60 | 0 |
| plrabn12 | 147,256 | 167,438 | -20,182 (-12.1%) | 3.08 | 0 |
| book1 | 236,167 | 264,765 | -28,598 (-10.8%) | 3.09 | 0 |
| book2 | 165,158 | 173,849 | -8,691 (-5.0%) | 3.83 | 0 |

Decode Ir/byte (cachegrind, LTO binary, incl. 161,510 Ir startup):
alice29 mode 0 43,209,811 Ir = 284.1 Ir/byte (283.0 excl. startup);
ptt5 mode 1 30,528,837 Ir = 59.5 Ir/byte (59.2 excl. startup).
VmHWM decode alice29 7,900 KiB, ptt5 7,912 KiB (CLI baseline 7,888
KiB); encode alice29 7,912 KiB, ptt5 8,324 KiB.

Rejected experiments (numbers in SPEC 84): full exclusion (-2.9% ratio,
~+50 Ir/byte); match model; MTF and count-bubble list ordering; group
sums on d128k (22.32M vs 22.10M Ir); saturated counts (286,332 B on d1m
vs 282,664 B with rescale at 255/tot 4095); LZP order-4/6 + order-2 PPM
(d1m ~434 KB vs 282 KB); static hashed order-2 class entropy K=4096
(2.746 bpc on d1m); escape model variants on d1m: (k,nsb,totb) 279,637,
(k,totb) 282,064, fixed table 289,781, formula nsym/(tot+nsym) 285,054;
32 MB window on samba only 0.3% better than 8 MB; deeper parse only 0.5%
better on s1m; 64/256-context literal trees (s1m 315,552/311,939 vs
316,999); heavy PPM-literal mode 1 (samba 4,108,750, xml 488,452, nci
2,097,394, kennedy 100,524, ptt5 46,029 — still loses to zstd -19 on
every binary target); 256 KiB mode-trial sample (picked mode 0 on
samba/mozilla and lost 6-23%).
## B=200 ratio gaps closed: aurora3s27 (raw_sel 27 learned-cmap literals + fused27 decoder) (SPEC 90, gate met)

New opt-in profile 48 `aurora3s27` plus a fused decoder for its streams
closes the B=200 ratio gaps on paper2 and progp.  On the merged-head LTO
binary (origin/master 5ccf2e3f + this branch) the official B=200 replay
is 34/42 wins measured under box load 4-9 (master baseline 33/42 via
cache_a6_merged; +progp aurora3s27 10,426 B @212.8 MB/s), with paper2
aurora3s27 27,525 B (zstd 27,557) at 196.2 MB/s under load (quiet-box
207.57 MB/s on the pre-fix binary; 150-rep min 204.99 under load 9.2),
i.e. 35/42 when paper2 clears 200 MB/s on a quiet box; the integration
verification thread re-runs the official replay on the final merged
binary.  The >= 29/42 gate is met and 2 of the 4 targets flip (paper2,
progp).  obj2 and sum remain losses (ratio gaps +1,385 B and +108 B).
Existing profiles and tokens keep byte-identical streams (49 streams =
7 targets x 7 profiles: aurora3s, aurora3s46, aurora3, aurora4, zf5,
zf5bcj, zf5:65536; IDENT_FAIL=0); the new profile is opt-in (no auto
trial).

Changes:
- `aurora3s27` token (profile 48, `ECHO_PROFILE_AURORA3_SMALL27` in
  src/numeric.h, token in src/cli.c, `aurora3_raw_compress_small27` in
  src/aurora3.c/h): two configs `a3_small27_cfgs`: config 0 = nctx_log2 4
  (16 literal contexts), raw_sel 27 (learned cmap over the 256 raw byte
  values), ctx_fixed 0, shared_bm 1, lit_bits_sel 0, lenctx 0, runctx 0,
  ntables 16, fine 0, variant 0; config 1 = nctx_log2 3 (8 contexts),
  ntables 8.  Encoder: g_small27 forces ntry = nvalid (both configs),
  parse iters=5, nice=256, depth=48 for n <= 1 MiB, reparse rpens
  {8,16,24}; same block codec 8 raw block format (raw_sel 27 is decoded
  by the general raw path; old binaries reject profile 48 as unknown,
  like other new profiles).
- Decoder: new `a3_cmd_loop_huff_nd1_fused27` (src/aurora3.c):
  `lit_ptr[256]` pointer table (raw byte -> 512-entry literal table),
  512/256-entry super table for (litrun,len), 4-literal EXEC_LITS,
  COPY16 ldp/stp with bounds checks, aarch64 asm fast path; dispatched
  when `fused27_ok` (raw_sel 27, lit_bits_sel 0, pad_lit, bit_len >= 512,
  ru == 0, ndctx 1, fine 0, runctx/lenctx 0, variant != 2).  New
  `a3_fill16pat` / `a3_fill_stride` helpers and hdec_build/literal table
  fill speedups (byte-identical output; the 2-bit pattern fill places
  entries by reversed code c, not symbol order; the l1n == 2 / l2n == 4
  pattern fills require size == 512 so 128-entry tables use
  a3_fill_stride; a3_fill16pat uses memcpy for alignment safety).
- COPY16 bounds checks in fused/fused2/fused3: the asm fast path now
  requires op < lim16 and dst < s in addition to d >= 16, len < 17,
  run < 16; the slow path checks s >= dst.  Correctness fix, no stream
  change.
- `optimize("Os")` on 15 encoder-only functions (huff_lengths,
  find_best, bt_find_insert, rans_norm, count_tokens, build_cmap,
  build_tables, make_prices, parse_greedy, parse_dp, hdr_len_hist_cmd,
  header_size, encode_block, estimate_block_size, compress_block) to fit
  the LTO binary under zstd: merged-head ./echo 1,204,772 B (sha256
  d90ad4c9facdefb3d0bef1923639964ae82e845dae0c7a6c52333247690f9a24),
  111,652 B below zstd 1,316,424 B (4,096 B below master 5ccf2e3f
  1,208,868 B); ./echo_text 1,253,924 B (sha256
  e1dc5ad68210bed26ac4c4e082000f2b555bb3d67fc9a0f552ffe6d76c9c77bc).
  Decode functions untouched.
- `bench/bench_budget.py`: DEFAULT_ECHO adds `aurora3s27` (after
  aurora3s46, before aurora3s16).
- Review fixes (04c0a3e0): hdec_build maxlen-7 pattern overflow fix
  (size == 512 guard; a3_fill16pat via memcpy), fused27 dispatch
  `else if (fused27_ok)` including cfg.variant != 2, small-file
  regression tests in tests/test.py (paper2 prefixes 32/100/150/300 and
  sum 200/300 x aurora3s/aurora3s46/aurora3s27), reverted the historical
  ZF5 29/42 line in docs/SPEC.md.
- Merged origin/master ac8be92d (SPEC 88/91/92: aurora6/aurora6x,
  fastrec) and 5ccf2e3f (SPEC 93 resilience fuzz); SPEC 90 sits between
  SPEC 89 and SPEC 91.

Sizes (LTO binary, 7 targets; zstd B=200 pick from cache_p85/cache_a6_merged):
- paper2: aurora3s27 27,525 B (zstd 27,557, -32 B); 16-table stream
  header 459 B (cmap 128 rANS, bm 17, tabcode 41, litlen 266 sparse),
  cmd ~20,653 B, litbuf ~6,408 B.
- progp: aurora3s27 10,426 B (zstd 10,448, -22 B).
- paper1: aurora3s27 17,405 B (zstd 17,618); aurora3s 17,473;
  aurora3s46 17,541; aurora6 17,555.
- progc: aurora3s27 12,741 B (zstd 12,790); aurora3s16 12,789;
  aurora3s46 12,737; aurora6 12,748.
- paper3: aurora3s27 16,977 B; aurora3s46 17,173; aurora6 17,175.
- obj2: aurora3s27 71,598 B (zstd 70,213, +1,385 B); aurora3s 72,932.
- sum: aurora3s27 11,209 B (zstd 11,101, +108 B); aurora6 11,162;
  aurora3s 11,283.

Decode speed (CPU 2, LTO binary; merged-head best-of-runs under box
load 4-9, 50-rep min for the 19 remeasured files; quiet-box 7-rep min
on the pre-fix binary in parentheses):
- paper2 aurora3s27: 196.18 MB/s (419 us; quiet 207.57 / 396 us;
  150-rep min 204.99 under load 9.2; replay 203.46 quiet).
- progp aurora3s27: 212.78 MB/s (232 us; quiet 243.25 / 203 us;
  replay 228.61 quiet).
- paper1: aurora6 274.0, aurora3s46 202.1, aurora3s16 209.3,
  aurora3s 186.5, aurora3s27 163.6 MB/s.
- progc: aurora6 269.5, aurora3s16 190.4, aurora3s46 184.2,
  aurora3s27 155.3 MB/s.
- paper3: aurora6 261.4, aurora3s16 205.0, aurora3s46 195.5,
  aurora3s27 166.2 MB/s.
- obj2: aurora3s 224.2, aurora3s27 179.8 MB/s (quiet 195.88).
- sum: aurora6 226.3, aurora3s27 136.6 MB/s (quiet 152.96).
- fields.c: aurora6x 223.0 MB/s (quiet 232.29); paper4 aurora6x 207.6
  (quiet 201.30); obj1 aurora6x 206.8 (quiet 206.77); paper6 aurora6
  255.7; cp.html aurora6 289.4.

Official B=200 replay (merged-head LTO binary 380991c4 = ac8be92d +
SPEC 90; cache = master's cache_a6_merged 33/42 baseline + remeasure of
the 6 targets, 7 near-miss files and 6 thin-margin baseline wins on the
merged binary; CPU 2, reps 5, best-of-runs under box load 4-9): 34/42
wins measured, 35/42 when paper2 clears 200 MB/s on a quiet box.
- +progp: aurora3s27 10,426 B @212.8 MB/s (zstd 10,448).
- paper2: aurora3s27 27,525 B @196.2 MB/s measured under load (zstd
  27,557; quiet-box 207.57 on the pre-fix binary; 150-rep min 204.99
  under load 9.2) - the 35th win on a quiet box.
- paper1/progc/paper3/paper6/cp.html: aurora6 (17,555 @274.0, 12,748
  @269.5, 17,175 @261.4, 12,703 @255.7, 7,672 @289.4) - master's SPEC 88
  wins hold.
- fields.c/paper4/obj1: aurora6x (2,983 @223.0, 5,294 @207.6, 9,801
  @206.8) - master's SPEC 91 wins hold.
- Thin-margin baseline wins re-verified: asyoulik aurora3s 221.2,
  plrabn12 aurora3s 222.1, bib aurora3s 226.1, news aurora3s 255.0,
  lcet10 aurora3f 202.5, book2 aurora3s 290.8 MB/s.
- Remaining losses (8 measured): obj2, sum, paper5, grammar.lsp,
  xargs.1, dickens, samba (7) + paper2 under load.  obj2 aurora3s27
  71,598 B (+1,385 B) @179.8-195.9; sum aurora3s27 11,209 B (+108 B)
  @136.6-153.0 (aurora6 11,162 @226.3 vs zstd 11,101).

Rejected experiments (numbers):
- 4-table raw_sel 24 stream: 27,560 B with rpens 1..28 (3 B over zstd
  27,557); ~8% faster decode (min 396 us vs 429 us on a loaded box) but
  3 B over.  Header 234 B (cmap 64 raw, bm 17, tabcode 41, litlen 105
  plain), cmd 20,653 B, litbuf 6,668 B.  Parse sweeps (token_pen, iters,
  depth, nice, maxlen, hashbits, finder, rpens, cmap iters) all bottom
  out at 27,560; other raw_sel 3/13/15/19/20/23/25/26/27/28/29/30/31/4/
  5/6/7/21/22 all worse.
- Capping lit_maxlen to 8 (to allow 256-entry literal tables): paper2
  16-table 27,525 -> 27,619 B (+94 B, over zstd); rejected.
- cmap-byte-table fused27 variant (lit_tab[(cmap[raw]<<9)|(lbuf&511)]
  instead of lit_ptr): 409 us vs 408 us baseline, no gain; not kept.
- 16-table header breakdown: cmap 128 B rANS, litlen 266 B sparse;
  4-table cmap 64 B raw (entropy 1.97 bits/entry, rANS cannot beat raw),
  litlen 105 B plain (entropy 2.16 bits/value; rans 118, delta 151,
  sparse 117); 8-table stream 27,630 B (73 B over zstd); 4-table
  raw_sel 27 stream 27,619 B (62 B over).
- obj2/sum: not flipped; obj2 aurora3s27 71,598 B (+1,385 B) @195.88
  quiet / 190.00 replay; sum aurora3s27 11,209 B (+108 B) @152.96 quiet
  / 145.40 replay; zf5 13,021 B @233.2; aurora3 11,015 B @~115.

Verification (merged head 7c912c3a = 5ccf2e3f + SPEC 90; 380991c4 =
ac8be92d + SPEC 90 for the tests/UBSAN/valgrind/scorecard/identity
runs): LTO `make -j4` RC=0; ./echo 1,204,772 B (sha256
d90ad4c9facdefb3d0bef1923639964ae82e845dae0c7a6c52333247690f9a24),
111,652 B below zstd 1,316,424 B (4,096 B below master 5ccf2e3f
1,208,868 B); ./echo_text 1,253,924 B (sha256
e1dc5ad68210bed26ac4c4e082000f2b555bb3d67fc9a0f552ffe6d76c9c77bc);
on 380991c4: LTO `make test` RC=0 (943 ok lines, 0 failures; includes
the new small-file regression cases: paper2 prefixes 32/100/150/300 and
sum 200/300 x aurora3s/aurora3s46/aurora3s27; coder 400,000/0,
protocol/session/bcj/ppm/prism/zf5/aurora6/cmfast/cmfast2/fppm passed;
tests/test.py all passed; hdr_fuzz 0 failures; numeric 7 passed/0
failed; pturbo 0 failures; prism all passed); non-LTO `make test` RC=0
(943 ok lines, 0 failures); `make tear-test` RC=0 (18 pass / 0 fail /
2,559 expect() calls, 38.7 s); UBSAN clean (64 checks: 7 targets x
aurora3s27 roundtrip + 7 targets x aurora3s/aurora3s46/aurora3s16/
aurora3/aurora4 decode + 18 small-input prefix roundtrips (paper2
32/100/150/300, sum 200/300 x 3 profiles) + alice29 x 4 profiles
roundtrip, fail=0); valgrind memcheck 0 errors (49 runs: 7 targets x
aurora3s27 decode leak-check=full; 18 small-input roundtrips
leak-check=full; 24 mutated streams leak-check=no, 13 rejected cleanly
with exit 1, 11 decoded without errors); scorecard 16 wins / 0 losses /
1 tie of 17 (binary size 1,196,572 vs 1,316,424 B on 380991c4; tiny
latency 6,733 vs 17,818 ms; speed RSS 2,232 vs 3,456 KiB; size RSS
11,400 vs 12,168 KiB; parallel 4T enc 177/66, dec 545/118 MB/s);
encoder output byte-identical between base LTO (1,311,260 B) and
380991c4 for 49 streams (7 targets x 7 profiles: aurora3s, aurora3s46,
aurora3, aurora4, zf5, zf5bcj, zf5:65536; IDENT_FAIL=0); old master
binary rejects profile 48 as unknown (new profile id; raw block format
unchanged); all 7 targets roundtrip (replay ok).

Commands:
  make -j4
  make test
  make tear-test
  python3 bench/bench_scorecard.py
  python3 bench/bench_budget.py --echo ./echo \
    --corpora-root /home/timmy/echo/corpora \
    --cache /home/timmy/tmpbuild/echo44/replay/cache_merged.json \
    --workdir /home/timmy/tmpbuild/echo44/replay/work \
    --mode decode --speed cpu --budgets 200 --no-zstd \
    --reps 5 --reps-large 1 --cpu 2 --timeout 600 --offline --remeasure \
    --only <file>
## B=200 near-miss flips: aurora3s16, zf5bcj2, zf5 table build (SPEC 89, gate not met)

Opt-in presets/tokens and byte-identical decoder speedups for the 7 B=200
near-miss targets (obj1, sum, paper1, progc, obj2, paper2, progp).
Existing profiles and tokens keep byte-identical streams (42 streams =
6 targets x 7 profiles: aurora3s, aurora3s46, aurora3, aurora4, zf5,
zf5bcj, zf5:65536; IDENT_FAIL=0); the new tokens are opt-in (no auto
trial).

Changes:
- `aurora3s16` token (profile 44, encoder preset only; same wire format,
  the master binary decodes the streams): forces small config 16
  (nctx_log2 2 = 4 literal contexts, raw_sel 2, ntables 4, ndctx 1,
  ctx_fixed 1, lenctx/runctx 0, fine 0).  New
  `aurora3_raw_compress_small_cfg` + `g_small_force` in `src/aurora3.c`,
  token in `src/cli.c`.
- `zf5bcj2` token + `BCJ_FILTER_VAX2` (id 6) in `src/bcj.c`/`src/bcj.h`/
  `src/cli.c`: VAX a.out filter restricted to the text segment (magic
  0x107/0x108/0x10b, a_text at offset 4, header 1024 for 0x10b else 32).
  obj1 stream 9,397 B, byte-identical to `zf5bcj` (all 737 0xEF operands
  are in text); avoids scanning data/bss for 0xEF on VAX images with
  data-section 0xEF bytes.  Old filter 5 streams unchanged; new filter id
  6 needs the new binary.  `tests/cmfasttest.c`, `tests/cmfast2test.c`
  and `tests/fppmtest.c` bad-filter id updated 6 -> 7 (6 is now a valid
  filter).
- `src/zf5.c`: `zf5_fill_u16` simplified to do-while (all call sites have
  start = c*n with n a power of 2, so start is aligned to n; no alignment
  loops) and new `zf5_nz16` NEON mask helper (vceqzq_u8 + multiply
  0x0102040810204080) used in `huff_dec_init_rev` and
  `huff_dec_init_joint` to iterate only nonzero code lengths.
  Byte-identical streams.  Cachegrind obj1 zf5-only decode: base non-LTO
  548,728 Ir / 7,612 Bcm -> worktree 540,237 Ir / 7,021 Bcm (-8,491 Ir,
  -1.55%; -591 Bcm, -7.8%).
- `src/aurora3.c`: super_tab threshold 16384 -> 4096 in the four nd1
  loops (512-entry super table for bit_len in [4096, 16384)).
  Byte-identical; cachegrind CLI decode (includes startup) paper1 Bcm
  18,992 vs 19,231 (-239), progc 18,387 vs 18,647 (-260).
- `bench/bench_budget.py`: DEFAULT_ECHO adds `aurora3s16` and `zf5bcj2`
  (`zf5bcj2` before `zf5bcj`).

B=200 near-miss targets (official replay, LTO binary, CPU 2, reps 5,
load ~9-10; zstd picks from cache_p85):

| file | best echo <= zstd B=200 size | size | zstd B=200 | delta | dec MB/s | result |
|---|---|---:|---:|---:|---:|---|
| paper1 | aurora3s16 | 17,608 | 17,618 | -10 | 196.89 | 1.6% short of 200 (interleaved min 207.7 MB/s) |
| progc | aurora3s16 | 12,789 | 12,790 | -1 | 134.73 | load spike; interleaved min 182.5 MB/s |
| obj1 | zf5bcj / zf5bcj2 | 9,397 | 9,829 | -432 | 174.83 | needs 1.14x |
| paper2 | aurora3s | 27,709 | 27,557 | +152 | 198.07 | needs -152 B and 1.01x |
| progp | aurora3s46 | 10,496 | 10,448 | +48 | 209.23 | needs -48 B |
| obj2 | aurora3s | 72,932 | 70,213 | +2,719 | 216.69 | aurora3 70,171 @109.26 (ratio met, 1.83x short) |
| sum | zf5 | 13,021 | 11,101 | +1,920 | 243.57 | aurora3 11,015 @~115 (ratio met, 1.74x short) |

Interleaved A/B (15 reps, CPU 3, LTO binary): paper1 aurora3s16 min 256
us (207.7 MB/s) vs aurora3s46 min 274 us (193.3 MB/s), 6.6% faster min;
progc aurora3s16 min 217 us (182.5 MB/s) vs s46 min 227 us (174.5
MB/s), 4.4% faster min; obj1 zf5bcj2 118 us vs zf5bcj 119 us (non-LTO,
same stream).  A second replay run under load 6 measured paper1
aurora3s16 163.57 MB/s on a load spike (s46 189.86), showing the
small-file replay noise.

Rejected experiments: split literal tables (lit_len_s + 32-bit lit_sn:
paper2 1.064x, progp 1.085x slower); byte-split literal tables
(lit_len_s + lit_sym_s: cachegrind paper1 cfg16 total 697,608 Ir / 9,669
Bcm vs pre-split 661,649 / 9,860, fused 458,170 / 4,970 vs 442,455 /
5,176 -> +36k Ir, -191 Bcm, net loss); new small-profile configs 40-49
(paper2 best 27,694 = 137 B over zstd @179.6 MB/s; progp best 10,497 =
49 B over @212.8/196.7 MB/s); parse sweeps (paper2 cfg1 best 27,671 =
114 B over; progp cfg1 best 10,460 = 12 B over); `-O3 -fno-unroll-loops`
for aurora3.c (paper1 cfg16 657,974 Ir / 9,736 Bcm vs -O2 662,368 /
9,687, speed 252.9 vs 256.9 us, object 327,384 vs 236,784 B).

Gate: official B=200 replay on the merged LTO binary 25/42 (baseline
cache_p85 25/42; no new flips in the loaded run; interleaved min predicts
paper1 flips on a quiet box = 26/42) vs >= 30/42.  NOT met.

Merged head: branch `spec89-b200-near-miss`, commit 66e55cb4 (merged
origin/master 3341f036 = SPEC 84 fppm + SPEC 87 esp32; conflicts resolved
in docs/SPEC.md, docs/PERFORMANCE.md, bench/bench_budget.py).  Merged-tree
verification: LTO `make -j4` RC=0; ./echo 1,315,356 B (sha256
9d00380e143f27e1cd0a3cc2e2c8d0a5d468c9109d3ddeaee8338d0dbc0d046e),
1,068 B below zstd 1,316,424 B (master 3341f036 1,311,252 B; the code
segment ends at 0x13fff8, 8 B below the 0x140000 4 KiB boundary, so the
new code crossed one 4 KiB page); ./echo_text 1,307,164 B; LTO `make
test` RC=0 (763 ok lines; C tests coder 400,000/0, protocol/session/bcj/
ppm/prism/zf5/cmfast/cmfast2/fppm passed; tests/test.py all passed;
hdr_fuzz 0 failures; numeric; pturbo; prism all passed); non-LTO `make
test` RC=0 (763 ok lines); `make tear-test` RC=0 (18 pass / 0 fail /
2,579 expect() calls, 21.1 s); scorecard 16 wins / 0 losses / 1 tie of
17 (binary size 1,315,356 vs 1,316,424 B; size all 756,926 vs 1,045,843
B; target 285,378 vs 551,031; numeric 285,435 vs 588,193; tiny size 254
vs 337 B; tiny latency 4,701 vs 8,748 ms; speed RSS 2,188 vs 3,588 KiB;
size RSS 11,724 vs 12,104 KiB; deps 4 vs 7; determinism tie;
incompressible 200,004 vs 200,019 B; segmented 163,476 vs 317,720 B;
bulk enc/dec 5/5; model bytes win; feature surface win; parallel 4T enc
252/77, dec 572/154 MB/s).  Pre-merge tree (base 95e11ef9): UBSAN clean
(8 targets x aurora3/aurora3f/aurora3s/aurora3s46/aurora3s16 roundtrips
+ obj1 zf5bcj2/zf5bcj + alice29 x 4 profiles, fail=0); valgrind memcheck
0 errors (8 targets x aurora3s46/aurora3s16 + obj1 zf5bcj2
leak-check=full, 24 mutated streams leak-check=no); encoder output
byte-identical between base and worktree for 42 streams (6 targets x 7
profiles: aurora3s, aurora3s46, aurora3, aurora4, zf5, zf5bcj,
zf5:65536; IDENT_FAIL=0); aurora3s16 streams decode with the master
binary; zf5bcj2 obj1 stream byte-identical to zf5bcj.  Valgrind re-run on
the merged LTO binary: 0 errors (VG_DONE fail=0).

## Aurora3 decoder speedups for B=200 small files (SPEC 85, gate not met)

Byte-identical decoder-only optimizations in `src/aurora3.c`, shared by
profiles 41/42/44/45/46/47 (no format, encoder or profile change; 40
encoder streams = 8 targets x aurora3/aurora3f/aurora3s/aurora3s46/
aurora4 are sha256-identical between base and opt9).  Changes: removed
6 unconditional memsets in `decompress_block_impl` (`litrun_len`,
`len_len`, `dist_len` are fully written by the sparse-length loops;
`run_freq`/`len_freq`/`dist_freq` only memset when `ru & 1/2/4`),
removed 4 dead `dist_de` memsets, repacked `dist_de` to
`mask | base<<32 | eb<<56`, branchless `r3_dec_bin`, new `hbr_get_sym`
helper for the sparse literal-length/table loops, hoisted `SET_TAB_NZ`
locals, shared `a3_build_super_tab`, hoisted LREFILL `lend8`/`lend128`
in `a3_lit_run` and fused/fused3/fused2 (not `a3_exec_chunk`: +1,838
Ir on geo), 6x literal unroll in `a3_exec_chunk` `EXEC_LOOP_BD`,
removed `volatile` from the aarch64 `bfi` asm in fused3 `LIT_D`,
`litbuf` padding 2048 -> 256.

Decode cost (cachegrind, NOWARM=1, reps 2 minus reps 1, CPU 1; base =
merged master 81314fe7, opt9 = this change):

| file | base Ir | opt9 Ir | delta | base Bcm | opt9 Bcm | delta |
|---|---:|---:|---:|---:|---:|---:|
| fields.c | 148,957 | 142,689 | -4.2% | 2,109 | 2,032 | -3.7% |
| paper4 | 199,443 | 191,032 | -4.2% | 2,471 | 2,438 | -1.3% |
| cp.html | 270,439 | 261,795 | -3.2% | 4,441 | 4,378 | -1.4% |
| progc | 418,091 | 405,686 | -3.0% | 5,249 | 5,171 | -1.5% |
| paper6 | 409,237 | 396,627 | -3.1% | 5,133 | 5,074 | -1.1% |
| paper3 | 507,680 | 490,008 | -3.5% | 5,144 | 5,119 | -0.5% |
| paper1 | 532,183 | 515,843 | -3.1% | 6,118 | 6,109 | -0.1% |
| geo | 1,552,905 | 1,458,284 | -6.1% | 2,800 | 2,754 | -1.6% |

CLI CPU time A/B (final LTO binary base vs opt9, interleaved, CPU 1,
10 reps, load ~5-7; min and median ratios; opt9 MB/s = min):

| file | base min us | opt9 min us | ratio min | ratio med | opt9 MB/s |
|---|---:|---:|---:|---:|---:|
| fields.c | 103 | 101 | 0.981 | 0.891 | 110.4 |
| paper4 | 160 | 129 | 0.806 | 0.883 | 103.0 |
| cp.html | 181 | 164 | 0.906 | 0.923 | 150.0 |
| progc | 235 | 224 | 0.953 | 0.869 | 176.8 |
| paper6 | 247 | 229 | 0.927 | 0.977 | 166.4 |
| paper3 | 303 | 282 | 0.931 | 0.921 | 165.0 |
| paper1 | 287 | 268 | 0.934 | 0.868 | 198.4 |
| geo | 850 | 816 | 0.960 | 0.935 | 125.5 |

Official B=200 replay (merged LTO binary = master 81314fe7 + this
change, 1,294,868 B; cache_p85 derived from cache_p83, 27 profiles,
pinned CPU 2, reps 5, --offline --remeasure, load ~5-7; the shared box
was busy with sibling benchmarks, so these numbers are 5-15% below the
quiet-box cache_p83 figures for the same profiles):

| file | aurora3s46 MB/s | cache_p83 master MB/s | aurora3s MB/s | aurora3f MB/s | aurora3 MB/s |
|---|---:|---:|---:|---:|---:|
| fields.c | 98.67 | 89.20 | 104.21 | 80.22 | 67.17 |
| paper4 | 93.56 | 98.41 | 91.63 | 106.29 | 76.36 |
| cp.html | 138.22 | 148.21 | 130.17 | 106.97 | 94.26 |
| progc | 177.63 | 194.17 | 155.34 | 92.12 | 107.64 |
| paper6 | 148.85 | 158.11 | 140.61 | 128.30 | 104.97 |
| paper3 | 183.17 | 174.25 | 176.23 | 129.24 | 99.84 |
| paper1 | 187.19 | 199.85 | 180.21 | 134.58 | 115.82 |
| geo | 119.63 | 124.73 | 115.58 | 119.07 | 91.76 |

B=200 wins: 25/42 (cache_p83 baseline 25/42; no new flips in this
loaded run).  An earlier reps-5 run on the old-master binary under load
2-4 measured paper1 aurora3s46 200.61 MB/s (17,541 B < zstd 17,618 B),
which would be 26/42 on the new-master cache; the A/B ratios applied to
the quiet-box cache_p83 numbers predict paper1 ~230 MB/s and progc
~223 MB/s (26-27/42).  The >=30/42 gate is NOT met either way.

Negative result: the remaining targets need 1.09-2.14x more decode
speed (paper3 1.09x at 183.17 MB/s, paper6 1.34x, cp.html 1.45x, geo
1.67x, fields.c 2.03x, paper4 2.14x; paper1/progc are borderline under
load).  Even warm (rep 9 of 10 in-process) the decoder is below 200
MB/s on fields.c (179.5), paper4 (162.6) and geo (131.6), so those
three cannot reach 200 MB/s with this decoder even with zero cold-start
penalty.  The dominant costs are the literal loop (geo: 1,101,403 Ir
for 97,879 literals = 11.25 Ir/literal with an 8-cycle serial chain:
table load -> top-2-bit context -> next table load) and the fused3
main-loop data-dependent branches (fields.c: se!=0 261 mispredicts,
run&1 247, run&2 187, asm slow 164, lc<16 80, dsym>=7 60).  The
existing warm streams (6 blocks) execute only nd1/huff paths (callgrind
on `aurora3_raw_warm`: decompress_block_impl 420k Ir, a3_exec_chunk
192k, hdec_build 109k, a3_cmd_loop_huff_nd1 69k, r3_tab_build 34k,
hbr_get_sym 27k; zero Ir in fused/fused2/fused3), so the fused3 code
and branch history are cold on the first decode; a proper fused3
prewarm gave only 0-8% on some files and was not adopted.

Rejected experiments (numbers in SPEC 85): opt6 EXEC_LITS `if (r_)`
guard (fields.c 141,707/2,123; cp.html 261,016/4,554; paper1
509,317/6,917; geo 1,457,903/2,717; Ir down, Bcm up badly); opt8
conditional LREFILL (fields.c 141,751/2,259; cp.html 258,623/5,028;
paper1 513,213/7,591; paper4 189,992/3,015); -O3 -fno-unroll-loops
(fields.c 142,194/2,134, geo 1,431,758/2,687, timing same, binary
337 KB vs 271 KB); always_inline hbr_get_sym (neutral 6,607 vs 6,591);
warm fused3 stream (w1.a3 actually decoded via nd1 because bit_len <
512; proper prewarm s46n/fields.c.a3 2,976 B gave fields.c 83.8->77.4
us min, paper6 203.5->200.2, paper3 249.4->243.4, progc 204.7->205.5,
cp.html 147.7->147.6, paper4 105.9->107.3, paper1 250.7->253.7, geo
802.5->804.4; larger prewarm streams worse; not adopted); pair-table
literal decoding for geo; branchless rANS renorm (SPEC 82); super_tab
512 threshold 8000; branchless super_tab+dist 9-bit window; 32-bit
literal table with precomputed next context; 10-bit branchless
super_tab.

Verification (merged LTO binary = master 81314fe7 + this change): LTO
`make -j2` RC=0 (547.2 s): ./echo 1,294,868 B (sha256
5b975b3efa35a5cae4e56ef6503609411b85104afe97f84b82ec403a1863aa01),
./echo_text 1,298,964 B (sha256
d6b0773a46c18ecc3226272e793b58724befb5e9b3a6d213c1127922a637aa5d),
21,556 B below zstd 1,316,424 B (4,096 B smaller than master
81314fe7's 1,298,964 B); non-LTO `make test` RC=0 (734 ok lines, 0
failures); LTO `make test` RC=0 (11m8.6 s; 734 ok lines, 0 failures; C tests coder 400,000/0, protocol/session/bcj/ppm/prism/zf5/cmfast/cmfast2 passed; tests/test.py all passed; hdr_fuzz 0 failures; numeric; pturbo; prism all passed); `make tear-test` RC=0
(18 pass / 0 fail / 2,578 expect() calls, 48.78 s); UBSAN clean on 32
profile decodes + 8 aurora3s46 roundtrips + alice29 4 profiles;
valgrind memcheck 0 errors on 8 target decodes and 0 memory errors on
24 mutated streams (CLI leaks out/scratch on the error-exit path,
pre-existing); scorecard 16 wins / 0 losses / 1 tie of 17 (binary size
1,294,868 vs 1,316,424 B; log /tmp/scorecard_p85.log).

## Aurora6: small-file codec at >=200 MB/s decode (SPEC 88, gate met)

`aurora6` (profile 52 / block codec 11 `aurora6blk[:KB]`, separate
object `src/aurora6.c` / `src/aurora6.h`) is a new opt-in small-file
codec: LZ77 + static Huffman literals (1-2 backward streams, 13 literal
context modes) and sequences (separate LL/ML/OF tables, 2 reps, 4
sequence mappings), optimal DP parse with fractional prices (6 parse
variants, 13 literal modes, 4 sequence mappings; picks the smallest
actual encoded size; >128 KiB fast path, >1 MiB raw fallback), 3
embedded warm streams decoded twice before the timed decode, exact
scratch size via `aurora6_scratch_need()`.  No auto trial; existing
profiles byte-identical (208 comparisons vs master 8923f1f6 + 12
aurora6 streams vs the pre-merge LTO binary, 0 diffs).

Sizes (CLI total, aurora6 profile; zstd B=200 = smallest zstd level with
dec_cpu_mbs >= 200; negative = Echo smaller):

| file | aurora6 B | zstd B=200 B | delta | B=200 |
|---|---:|---:|---:|---|
| calgary/paper1 | 17,555 | 17,618 | -63 | win |
| calgary/paper2 | 27,807 | 27,557 | +250 | loss |
| calgary/paper3 | 17,175 | 17,183 | -8 | win |
| calgary/paper4 | 5,298 | 5,520 | -222 | loss (speed) |
| calgary/paper6 | 12,703 | 12,728 | -25 | win |
| calgary/progc | 12,748 | 12,790 | -42 | win |
| calgary/progp | 10,520 | 10,448 | +72 | loss |
| calgary/obj1 | 9,852 | 9,829 | +23 | loss |
| calgary/obj2 | 73,222 | 70,213 | +3,009 | loss |
| canterbury/cp.html | 7,672 | 7,713 | -41 | win |
| canterbury/fields.c | 2,992 | 3,015 | -23 | loss (speed) |
| canterbury/sum | 11,162 | 11,101 | +61 | loss |
| silesia/samba | 21,606,405 (raw) | 3,897,788 | +17,708,617 | loss |

Decode speed (merged-head LTO binary, CPU 0, 1.8 GHz, `bench_budget.py`
`--mode decode --speed cpu --reps 5`, best of 5; the cluster partner
CPU 1 was kept busy with a register-only loop so the schedutil governor
held the cluster at 1.8 GHz — without it the short decode bursts run at
1.1-1.3 GHz and the same binary measures 25-30% lower; the merged-head
run ran while a sibling LTO build was active on the box (load ~3.5),
so these are conservative; the pre-merge quiet-box run measured paper1
258.06, paper3 225.85, paper4 179.54, paper6 235.22, progc 252.30,
cp.html 258.98, fields.c 195.61 MB/s, and the aurora6 decode hot loop is
unchanged by the merge/fixes):

| file | aurora6 MB/s | zstd B=200 MB/s | B=200 |
|---|---:|---:|---|
| calgary/paper1 | 251.95 | 200+ | win |
| calgary/paper3 | 230.33 | 200+ | win |
| calgary/paper4 | 174.82 | 200.12 | loss |
| calgary/paper6 | 233.77 | 200+ | win |
| calgary/progc | 250.70 | 200+ | win |
| canterbury/cp.html | 258.98 | 200+ | win |
| canterbury/fields.c | 161.59 | 200+ | loss |

Official B=200 replay (merged-head LTO binary, cache
/tmp/cache_a6_merged.json derived from cache_p85.json + aurora6
remeasure, `--offline --remeasure`, CPU 0, reps 5, reps-large 1):
**30/42 wins** (baseline 25/42; 5 flips: paper1 17,555 B at 251.95
MB/s, paper3 17,175 B at 230.33, paper6 12,703 B at 233.77, progc
12,748 B at 250.70, cp.html 7,672 B at 258.98; zstd B=200 17,618 /
17,183 / 12,728 / 12,790 / 7,713 B; aurora6 chosen on 7 cells = the 5
flips + paper2/sum losses on size; chosen: aurora3s:9, aurora6:7,
zf5:65536:5, aurora3f:4, turbo:3, zf5:2, aurora3:2, zf5:1048576:2,
aurora5:2, aurora3s46:1, zfca:1, zf6:1).  Losses: obj1, obj2, paper2,
paper4, paper5 (zstd none), progp, fields.c, grammar.lsp (zstd none),
sum, xargs.1 (zstd none), dickens (zstd none), samba.

Decode Ir (cachegrind, `--cache-sim=no --branch-sim=no`, REPS=1, no
warmup, excluding `a6_init` 25,888 Ir): fields.c 104,389 Ir (was
128,328 at the 3-rep baseline), paper3 545,477 Ir (was 660,026).

Rejected experiments (numbers): rANS/tANS sequences (2x slower decode);
delta/xor literal transforms, 4 reps, learned literal clustering,
top-K literal prediction, adaptive arithmetic literals, sequence
context modeling, joint LL/ML table, 8-ctx literal modes; 3-stream
parallel sequence lookups (register pressure/spills); 1-stream and
2-literal-per-stream literal decode; mask-table `a6_mask[ofb]`
(increased Ir); `__builtin_expect(ofbase < 2, 0)` (no effect);
conditional reload (worse Ir than unconditional); 4-ctx warm stream
(no clear gain); warmup-before-prefault reorder + smaller warm scratch
(no gain); 20x warmup (no gain); A6RAMP busy loop and A6TWICE second
decode (diagnostic only); `-Os` on the whole aurora6.c (decoder too
slow: paper1 225 -> 181, paper3 214 -> 186 MB/s); branchless rep update
(fields.c Ir 314,538 -> 314,945, paper3 758,349 -> 762,946); 3-rep
variant (paper3 -1 B but paper1 +4, progp +9, obj1 +2, sum +9; 2-rep
adopted for lower decode Ir, paper3 -4.7%); LTO link of aurora6.o at
-O2 (10-15% slower decode than the compile-time -O2 object; `-fno-lto`
on aurora6.o restores the non-LTO speed at +4 B binary size).

Verification (merged-head LTO binary = master 8923f1f6 + SPEC 88 +
thread-safety/hardening fixes, commit df7892c1): LTO `make -j2` RC=0:
./echo 1,188,380 B (sha256
8bad2db1bb3f1146ba49f5a43b17a4cfd0dbc2e856dfc601e0f2a1c440298252),
128,044 B below zstd 1,316,424 B (122,880 B smaller than master
8923f1f6's 1,311,260 B); non-LTO `make test` RC=0 (891 ok lines, 0
failures); LTO `make test` RC=0 (891 ok lines, 0 failures; C tests
coder 400,000/0, protocol/session/bcj/ppm/prism/zf5/aurora6/cmfast/
cmfast2/fppm passed; tests/test.py all passed; hdr_fuzz 0 failures;
numeric; pturbo; prism all passed); `make tear-test` RC=0 (18 pass / 0
fail / 2,582 expect() calls); UBSAN (-O1 -g -fsanitize=undefined
-fno-sanitize-recover=all) clean on 7 target encode+decode roundtrips,
edge cases (empty/1B/5B/50KB rep), aurora6blk:4 on text.txt, parallel
decode threads 4, and tests/aurora6test.c (fail=0); valgrind memcheck 0
errors on 7 target decodes (leak-check=full, roundtrip OK) and 24
mutated/corrupt streams (leak-check=no); existing profiles
byte-identical vs master 8923f1f6 (208 comparisons, 0 diffs: 12
targets x aurora3/aurora3f/aurora3s/aurora3s46/aurora4/aurora3s16/
zf5bcj2/zf7 + 10 scorecard files x zf5/zf5:1048576/zf5:65536/zf5bcj/
zf5bcj2/zf6/zfca/turbo/auto/zf7) and aurora6 streams byte-identical vs
the pre-merge LTO binary (12 targets, 0 diffs), cross-decode both ways
OK; scorecard 16 wins / 0 losses / 1 tie of 17 (binary size 1,188,380
vs 1,316,424 B; size all 756,926 vs 1,045,843 B; target 285,378 vs
551,031; numeric 285,435 vs 588,193; tiny size 254 vs 337 B; tiny
latency 5,034 vs 8,482 ms; speed RSS 2,224 vs 3,576 KiB; size RSS
11,772 vs 12,108 KiB; deps 4 vs 7; determinism tie; incompressible
200,004 vs 200,019 B; segmented 163,476 vs 317,720 B; bulk enc/dec 5/5;
model bytes win; feature surface win; parallel 4T enc 745/219, dec
1,290/380 MB/s; log /tmp/scorecard_merged.log).

## Aurora6 decode speed + ratio: paper4/fields.c/obj1 B=200 flips (SPEC 91, gate met)

Follow-up to SPEC 88 on the three remaining aurora6-addressable B=200
cells.  New opt-in profile 53 `aurora6x` (reuses block codec 11;
extended header: flags bit 7 + litflags byte with bm_mode 0/1/2 =
16-byte bitmap / 32-byte bitmap / all-256 no bitmap and pair_var 0/1/2
= profile-52 / obj1-opt / text-opt pair code; bits 4-7 rejected) plus
byte-identical decoder speedups for profile 52 (table init, 6 embedded
warm streams with `aurora6_warm_bufs`, singleML==0 fix, 64-bit sequence
fast path, left-aligned A6BRH header reader, interleaved 2-stream
literal loops noinline, offset-table -2 fold, memcpy table fills).
Profile 52 encoder byte-identical vs master 22871f7b (26 files x
calgary/canterbury/tests/data, 0 diffs); old aurora6 streams decode
unchanged; no auto trial.

Sizes (CLI total; zstd B=200 = smallest zstd level with dec_cpu_mbs >=
200; negative = Echo smaller):

| file | aurora6 B | aurora6x B | zstd B=200 B | delta (a6x) | B=200 |
|---|---:|---:|---:|---:|---|
| calgary/paper4 | 5,298 | 5,294 | 5,520 | -226 | win |
| canterbury/fields.c | 2,992 | 2,983 | 3,015 | -32 | win |
| calgary/obj1 | 9,852 | 9,801 | 9,829 | -28 | win |

Decode speed (merged-head LTO binary, CPU 0, 1.8 GHz, `bench_budget.py`
`--mode decode --speed cpu --reps 5`, best of 5, cluster partner CPU 1
kept busy with a register-only loop, load ~2-3):

| file | aurora6x MB/s | zstd B=200 MB/s | B=200 |
|---|---:|---:|---|
| calgary/paper4 | 201.30 | 200.12 | win (thin, 0.6%) |
| canterbury/fields.c | 232.29 | 217.52 | win |
| calgary/obj1 | 206.77 | 200.28 | win |

Official B=200 replay (merged-head LTO binary, cache
/tmp/cache_a6_merged.json, `--offline --remeasure`, CPU 0, reps 5,
reps-large 1): **33/42 wins** (baseline 30/42; 3 flips: paper4 5,294 B
at 201.30 MB/s, fields.c 2,983 B at 232.29, obj1 9,801 B at 206.77;
zstd B=200 5,520 / 3,015 / 9,829 B at 200.12 / 217.52 / 200.28;
chosen: aurora6:7, aurora3s:6, zf5:65536:4, aurora6x:3, aurora3f:3,
aurora3:2, zf5:1048576:2, aurora5:2, aurora3s46:1, zf5:1, zfca:1,
zf6:1; losses: grammar.lsp, sum, xargs.1, obj2, paper2, paper5, progp,
dickens, samba).  paper4's margin is thin (201.30 vs 200.12, 0.6%) and
the box was loaded (load ~2-3); even if paper4 were lost to noise the
gate holds at 32/42 with fields.c and obj1 flipped.

Decode Ir (cachegrind, `--cache-sim=no --branch-sim=no`, REPS=1, no
warmup, sum of aurora6 functions excluding `a6_init` and `a6_codes`):
fields.c 125,205 -> 98,743 (-21.1%), paper4 186,701 -> 153,223
(-17.9%), obj1 302,093 -> 245,874 (-18.6%).  Per-function (profile 53
streams): fields.c a6_decode_seq 66,423, a6_lit_decode_ctx 14,956,
a6_lit_tabs_init 7,163, a6_seq_tab_init 4,241,
aurora6_decompress_scratch 3,075, a6_get_lens 2,573; paper4 105,057 /
32,218 / 6,562 / 4,119 / 2,780 / 2,487; obj1 143,889 / 65,752 /
17,043 / 4,633 / 7,872 / 2,835.

Rejected experiments (numbers): 3-stream literal format (litflags bit
4; interleaved 3-stream loop 63,071 Ir vs 52,857 for 2-stream on
paper4, non-interleaved only -0.9% Ir); conditional reload in the
sequence loop (Ir -0.1% but slower: fields 0.946x, paper4 0.986x, obj1
0.978x); `optimize("unroll-loops")` on a6_decode_seq (more Ir: fields
310,489 vs 303,442, paper4 372,236 vs 359,040, obj1 478,916 vs
453,324); uint32_t llbase/mlbase/ofbase in the sequence loop (no net
instruction change); early reload er2 (0.2-0.7% noise-level);
parse-variant speed-aware selection for paper4 (vi=3 5,297 B only 0.5
us faster than vi=2 5,290 B); ll == 0 branch to skip the literal copy
(~50/50 unpredictable on paper4); 4-stream literal format v2 (sizes
fields 2,993 +5, paper4 5,300 +6, obj1 9,852 +5; fresh 0.924x / 0.949x
/ 0.987x); 3-stream clamp v3c (Ir 29,841 vs 33,404 -10% literal, fresh
0.931x / 0.998x / 0.982x); clamp-based literal readers + noinline (Ir
-6%, in-process 1.001x / 0.985x / 0.990x, CLI 1.000x / 0.986x /
1.000x).

Verification (merged-head LTO binary = origin/master ed0132d6 (SPEC 92 fastrec) + SPEC 91):
LTO `make -j2` RC=0: ./echo 1,200,668 B (115,756 B below zstd 1,316,424 B;
+8,192 B vs master 1,192,476 B), echo_text 1,253,916 B; LTO `make test`
RC=0 (925 ok lines, 0 failures; coder 400,000/0, protocol/session/bcj/ppm/
prism/zf5/aurora6/cmfast/cmfast2/fppm passed; tests/test.py 2681 cases 0
fails; hdr_fuzz 7 passed; numeric 0 failures; pturbo; prism); `make
tear-test` RC=0 (18 pass / 0 fail / 2,547 expect() calls); UBSAN (-O1 -g
-fsanitize=undefined -fno-sanitize-recover=all) clean on
tests/aurora6test.c (profile 52 + 53 roundtrips, corrupt litflags/bm_mode/
pair_var rejection, mutation fuzz); valgrind memcheck 0 errors / no leaks
on the reduced aurora6 driver (profile 52 + 53 roundtrips on 10 inputs,
24-byte flips + truncations, warm); profile 52 encoder byte-identical vs
master 22871f7b (26 files x calgary/canterbury/tests/data, 0 diffs);
scorecard 16 wins / 0 losses / 1 tie of 17 (binary size 1,200,668 vs
1,316,424 B; size all 756,926 vs 1,045,843 B; target 285,378 vs 551,031;
numeric 285,435 vs 588,193; tiny size 254 vs 337 B; tiny latency 4,819 vs
7,459 ms; speed RSS 2,236 vs 3,588 KiB; size RSS 11,668 vs 12,108 KiB;
deps 4 vs 7; determinism tie; incompressible 200,004 vs 200,019 B;
segmented 163,476 vs 317,720 B; bulk enc/dec 5/5; model bytes win;
feature surface win; parallel 4T enc 297/111, dec 806/346 MB/s; log
/tmp/scorecard45.log).

## B=200 small-file decode speed follow-up (profile 44 `aurora3s`, SPEC 79)

`aurora3s` is an opt-in small-file high-ratio fast-decode preset of
Aurora3 (profile 44, reusing block codec 8's raw block format; no new
codec id, no auto trial).  Encoder preset (`aurora3_raw_compress_small`):
`g_fast=1` + `g_small=1`, 20 configs `a3_small_cfgs` (nctx_log2 4/3/2,
raw_sel 2/1, ntables 16/8/4/2/1, ndctx=1, ctx_fixed=1, shared_bm=1,
lit_bits_sel=0, lenctx=0, runctx=0, fine=0, variant=0), speed-first
order `a3_small_order` {16,10,0,17,11,1,18,19,12,13,2,3,4,5,14,15,6,7,8,9},
allowance 32 B over the minimum estimated size for min_est < 65,536 and
64 + min_est/50 (2%) above, single candidate (second toksAlt candidate
skipped for g_small) with a candidate rank check (`a3_small_rank`),
reparse rpens {8,16,24}.  Decoder optimizations (opt20, shared with
profiles 41/42/45): `huff_codes_tused`, `fill16` table fill, 4-byte
`hbr_refill`, pointer `copy_match` with a d>=8 && len<=16 fast path,
`lit_mode` 1 (raw_sel=2, ntables=nctx, ctx_fixed=1: `prev >> lit_sh`
direct table index) and 2 (raw_sel=1 or ntables<nctx or ctx_fixed=0:
`lit_base_b[prev]` base), `pad_lit` (512-entry literal tables when
lit_bits==9 && csize>cmd_size), shared zero table, tick removal in the
command loops, new `a3_cmd_loop_huff_nd1` (ndctx=1, runctx=0, lenctx=0,
fine=0, raw_sel<=2; 256/512-entry super table, dist_de, reps, bounds
checks), warm streams 5/6 (2 KB c16/c1 samples from paper1).  Profile
41/42 encoder output is byte-identical (paper1 17,507 B md5
60a91dcc08efe4d78eee49d6cd58ec73, fields.c 3,000 B md5
a093d621a645505a51d4da59db3c2c1c, alice29 48,580 B md5
a8082988cff5144913d4ee80d48deb32, trans 16,923 B md5
d5da719f5f643e07493f54a1cc767fb1, ptt5 38,316 B md5
b5138b37b220dc353e93c55754266aba, progc 12,749 B md5
7e66f75b33b02fd43c5b4399615e3273, kennedy 59,528 B md5
a4a3dffcc75ad20fa9d6ff0ed854ca12; profile 42 paper1 17,473 B md5
0e813203c15423c8d801941df87a7abd, fields.c 2,983 B md5
606c8ff531185e14eed1210b107d63e3, alice29 49,082 B md5
84c33c1d4276b4b5f473301b727f8657, trans 16,961 B md5
4695731025adcfd9a20d54b7924abe08, ptt5 42,002 B md5
88b2e4dab6de370ca49357b9fbfcbcd7, progc 12,746 B md5
0e72981750a55faf4598d55e1aa436ee, kennedy 89,418 B md5
5183875e3927b4dfe496cc81d2781230).

Two decoder correctness bugs were found by the replay and fixed:
(a) the unrolled literal table fill for code lengths 6/7/8 wrote past
the table when size < 512 (lit_bits=11 profile 41 streams with mx<9:
alice29 48,580 B and cp.html 7,612 B RT_FAIL, kennedy 59,528 B
failed); the fast fill is now gated on size == 512;
(b) `lit_mode` 1 assumed ctx_fixed=1 (context = prev >> lit_sh), but
profile 41 progl (15,031 B, raw_sel=2, ctx_fixed=0, ntables=nctx) uses
cmap[prev]; lit_mode 1 now requires cfg.ctx_fixed, else lit_mode 2.
After the fixes all 42 files roundtrip for profiles 41/42/44/45 and the
golden profile 41/42 streams decode correctly.

Official B5 replay (merged LTO binary = master 347ca7b1 + profile 44,
22 profiles incl. aurora4, pinned CPU 2, reps 3 / reps-large 1, load
0.2-1.7, 5,735.8 s; echo fresh for all 22 profiles, zstd 1.5.7 baseline
reused from cache_p42.json with `--no-zstd`; cache
/home/timmy/tmpbuild/echo33/cache_p44c.json, JSON
/home/timmy/tmpbuild/echo33/replay_p44c.json, log
/home/timmy/tmpbuild/echo33/replay_p44c.log):

| B (MB/s) | echo MB | zstd MB | wins | chosen (top) |
|---:|---:|---:|---:|---|
| 1 | 52.53 | 56.69 | 41/42 (97.6%) | cmfast2:24, cmfast:7, aurora4:3, aurora3:3, elzai:2048:2, auto:2, elzaf:2048:1 |
| 2 | 52.53 | 56.69 | 41/42 (97.6%) | cmfast2:24, cmfast:9, aurora4:3, aurora3:3, elzai:2048:2, elzaf:2048:1 |
| 5 | 54.29 | 56.69 | 41/42 (97.6%) | cmfast2:16, aurora4:9, aurora3:8, aurora3f:4, elzai:2048:3, elzaf:2048:2 |
| 10 | 55.59 | 56.69 | 40/42 (95.2%) | aurora4:19, aurora3:11, aurora3f:4, elzai:2048:4, elzaf:2048:3, cmfast2:1 |
| 50 | 56.32 | 58.34 | 39/42 (92.9%) | aurora4:26, aurora3:11, aurora3f:4, aurora:1 |
| 200 | 67.42 | 69.33 | 20/42 (47.6%) | zf5:11, turbo:9, aurora3s:8, aurora3f:4, zfca:3, aurora3:2, aurora4:2, zf6:1 |
| 600 | 115.08 | 0.00 | 0/42 (0.0%) | turbo:16, zf6:5, zf5:2, raw:2 |

Overall 222/294 = 75.5% (SPEC 78 baseline 190/294 = 64.6%; SPEC 77
master 215/294 = 73.1%).  B=200 wins 20/42 (baseline 14/42): +6 wins
bib, news, progl, kennedy, lcet10 via aurora3s and nci via aurora4
(trans stays a win).  Gate >=25/42 NOT MET: 5 of the 15 target files
flip to wins (progl 235.7, kennedy 256.1, lcet10 240.4, news 205.5,
bib 201.2 MB/s); the remaining 10 need 1.02-2.00x decode speedups
(alice29 1.02x at 195.7, asyoulik 1.13x, paper1 1.19x, paper3 1.30x,
paper6 1.31x, progc 1.32x, cp.html 1.43x, geo 1.56x, fields.c 1.72x,
paper4 2.00x).  Ratio gate met on all 15 target files (aurora3s is
smaller than zstd's B=200 selection on every one).  aurora3s 42/42 ok,
size sum 65,208,118 B, decode 55.54-524.51 MB/s CPU (median 177.11),
encode 0.02-15.01 MB/s (median 0.11).  B=50 is 39/42 vs SPEC 77 38/42
(+xargs.1 speed noise); B=1/2/5/10 unchanged.

| file | aurora3s B | zstd B=200 (level) | delta | CLI dec MB/s | result |
|---|---:|---:|---:|---:|---|
| calgary/bib | 30,726 | 31,924 (22) | -3.75% | 201.2 | win |
| calgary/geo | 62,304 | 68,426 (5) | -8.95% | 127.8 | size win, <200 MB/s |
| calgary/news | 123,279 | 127,737 (15) | -3.49% | 205.5 | win |
| calgary/paper1 | 17,473 | 17,618 (19) | -0.82% | 168.2 | size win, <200 MB/s |
| calgary/paper3 | 17,158 | 17,183 (19) | -0.15% | 153.6 | size win, <200 MB/s |
| calgary/paper4 | 5,297 | 5,520 (5) | -4.04% | 99.9 | size win, <200 MB/s |
| calgary/paper6 | 12,674 | 12,728 (19) | -0.42% | 152.4 | size win, <200 MB/s |
| calgary/progc | 12,724 | 12,790 (19) | -0.52% | 151.8 | size win, <200 MB/s |
| calgary/progl | 15,117 | 15,150 (22) | -0.22% | 235.7 | win |
| canterbury/alice29.txt | 49,197 | 49,211 (20) | -0.03% | 195.7 | size win, <200 MB/s |
| canterbury/asyoulik.txt | 45,009 | 45,137 (19) | -0.28% | 176.8 | size win, <200 MB/s |
| canterbury/cp.html | 7,626 | 7,713 (19) | -1.13% | 139.8 | size win, <200 MB/s |
| canterbury/fields.c | 2,988 | 3,015 (17) | -0.90% | 116.1 | size win, <200 MB/s |
| canterbury/kennedy.xls | 88,591 | 106,588 (7) | -16.88% | 256.1 | win |
| canterbury/lcet10.txt | 124,232 | 127,497 (15) | -2.56% | 240.4 | win |

Decode cost (cachegrind, `a3reps_opt20`, reps=2 minus reps=1, CPU 3):
fields.c 151,269 Ir (13.57 Ir/byte), paper4 227,869 (17.15), cp.html
295,324 (12.00), paper1 648,027 (12.19), paper6 503,877 (13.22), progc
509,990 (12.87), progl 593,639 (8.29), paper3 623,318 (13.40), bib
1,067,621 (9.60), geo 1,525,301 (14.90), alice29 1,609,958 (10.59),
asyoulik 1,496,954 (11.96), news 3,608,384 (9.57), lcet10 3,695,254
(8.66), kennedy 11,901,816 (11.56).  Warm in-process decode
(`a3reps_opt20`, min of 9, CPU 2): fields.c 170.0, paper4 144.6, cp.html
185.4, paper1 199.8, paper6 177.6, progc 189.0, progl 252.8, paper3
164.8, bib 227.9, geo 132.4, alice29 199.4, asyoulik 179.2, news 196.1,
lcet10 232.9, kennedy 252.5 MB/s.  Cold CLI decode (ECHO_CPU_TIME=1,
taskset -c 2, min of 3, merged non-LTO binary, idle load ~1.0): fields.c
142.3, paper4 125.9, cp.html 160.7, paper1 171.5, paper6 158.7, progc
161.8, progl 241.9, paper3 158.6, bib 195.3, geo 131.4, alice29 200.0,
asyoulik 181.5, news 206.4, lcet10 233.0, kennedy 258.5 MB/s (baseline
profile 42 cold CLI, cache_p42.json: fields.c 99.6, paper4 85.2, cp.html
120.6, paper1 129.3, paper6 123.3, progc 98.8, progl 185.6, paper3
130.0, bib 151.8, geo 109.2, alice29 162.5, asyoulik 147.8, news 158.2,
lcet10 173.2, kennedy 184.4 MB/s; profile 44 is 1.07-1.48x faster).

Rejected with numbers: speed-first 0.5% allowance (64 + min_est/200)
fails the ratio gate on paper6 (c16 12,747 vs 12,728), paper3 (c16
17,250 vs 17,183), alice29 (c0 49,499 vs 49,211) and asyoulik (c10
45,198 vs 45,137); extended reparse rpens {8..128} (paper1 17,575 vs
17,603 but decode 146.1 vs 193.2 MB/s warm due to more tokens); packed
next-context literal table opt21 (Ir neutral, +1.2% asyoulik/+1.3%
alice29, -1.5% to -2% on progc/cp.html/fields.c/paper6); larger super
table opt17a (+6.5k Ir progc, +6.6k fields.c, +4.7k cp.html, +14.1k
asyoulik); 16 KB warm streams (no gain, +8 KB binary); 8 warm-up
iterations (no gain); token penalty sweep on progp c1 (best 10,459 vs
zstd 10,448, 11 B short; deeper parse best 10,459); c1 on paper2 27,709
vs 27,557, obj1 10,271 vs 9,829, sum 11,289 vs 11,101, progp 10,478 vs
10,448; prev_lit context (ratio loss); lit_bits=8 (fails tight files);
BNC next-ctx-in-entry opt19 (worse Ir); fused 64-bit super table opt14;
fast exec functions opt12/12a/12b; simple literal loop opt13; 2-symbol
literal pair table (low coverage 28-40% on cp.html/progc/paper6);
ntables=1/nt=2 configs (fail tight files); extended lenctx/runctx
configs (no speed win); the gate itself 20/42 vs >=25/42.

Verification: non-LTO `make CFLAGS="-O2 -mcpu=native -std=c11 -Isrc"
-j2 test` RC=0 (392.5 s: C tests coder 400,000 cases/0 failures,
protocol/session/ppm/prism/zf5/cmfast passed; tests/test.py all passed
incl. new `aurora3s text`/`repetitive`/`random-ish`/`configs 0-19`
tests; hdr_fuzz 2005/0; numeric 7/0; pturbo 0 failures; prism all
passed); LTO `make -j2` RC=0 (242.2 s): ./echo 1,225,244 B (sha256
ba59f922a54a3138d444ea3929e6417e284f50af26a1b0a88d3ff04cc218c0dc),
./echo_text 1,221,148 B (sha256
2455cfef7e6531d68d3cc6d26af099e2df306a114df73b08e23aad7b934f5596),
91,180 B below /usr/bin/zstd 1,316,424 B; LTO `make test` RC=0 (397.5
s: C tests coder 400,000/0, protocol/session/ppm/prism/zf5/cmfast
passed; tests/test.py all passed incl. aurora3s tests; hdr_fuzz 2005/0;
numeric 7/0; pturbo 0 failures; prism all passed); `make tear-test`
RC=0 (18 pass / 0 fail / 2,553 expect() calls, 16.57 s); UBSAN (lab
build, -O1 -g -fsanitize=undefined -fno-sanitize-recover=all) clean on
aurora3s encode+decode of 12 files (fields.c, paper4, cp.html, paper1,
paper6, progc, progl, paper3, bib, geo, alice29, kennedy), aurora3
alice29/cp.html/progl, aurora3f fields.c, aurora4 paper1/fields.c, and
60 mutated/truncated profile 44 streams (22 ok, 38 clean reject, 0
bad); valgrind 0 errors / no leaks on aurora3s fields.c/paper1 enc+dec,
aurora3 alice29/progl dec and aurora3f alice29 dec; scorecard 16 wins /
0 losses / 1 tie of 17 (binary size 1,225,244 vs 1,316,424 B; size all
756,926 vs 1,045,843 B; target 285,378 vs 551,031; numeric 285,435 vs
588,193; tiny size 254 vs 337 B; tiny latency 3,692 vs 6,980 ms; speed
RSS 2,184 vs 3,580 KiB; size RSS 11,460 vs 12,096 KiB; deps 4 vs 7;
determinism tie; incompressible 200,004 vs 200,019 B; segmented 163,476
vs 317,720 B; bulk enc/dec 5/5; model bytes win; feature surface win;
parallel 4T enc 740/224, dec 1282/370 MB/s; log
/home/timmy/tmpbuild/echo33/scorecard_p44.log).

## Streaming latency: session layer vs zstd streaming (SPEC 67)

`bench/bench_stream.py` (`make stream-bench`) compares the ESP/2 session
layer (`senc2`/`sdec2`, `fast`/`smart`, `chdr4`) against zstd streaming
on deterministic logs/telemetry/JSON/text message streams (64 B-16 KiB
messages, 1/10/100/1000 messages).  Two layers: an in-process harness
(`bench/bench_stream.c`, linked against the repo's session/echo sources
and libzstd.so.1) and the real CLI (`./echo senc2/sdec2` vs the zstd
CLI).  zstd "flush" calls `ZSTD_e_flush` after every message (low
latency); zstd "stream" uses `ZSTD_e_continue` (continuous, output only
at block/end boundaries).  Every Echo result is verified by byte-exact
round-trip; sizes are exact; wall times are medians on the shared Pi
under load average 5-11 (load-depressed; re-check on an idle box).
Full per-cell data and commands: SPEC 67.

### Lazy session predictor init (SPEC 67)

The session predictor is now initialised on the first message with its
size hint, directly in sparse mode for messages <= 32 KiB, instead of at
session init.  Base vs new harness, 64 B-16 KiB x 100 messages:

| class | size | codec | init ms (base -> new) | first byte ms (base -> new) | VmHWM KiB (base -> new) |
|---|---|---|---|---|---|
| logs | 64 | fast | 19.16 -> 4.98 | 136.68 -> 12.76 | 9,640 -> 2,456 |
| logs | 64 | smart | 10.71 -> 5.63 | 75.11 -> 32.20 | 10,752 -> 3,820 |
| telemetry | 64 | fast | 1.13 -> 0.13 | 30.39 -> 2.23 | 9,672 -> 2,324 |
| telemetry | 64 | smart | 3.23 -> 0.17 | 54.98 -> 14.02 | 10,896 -> 3,192 |
| json | 64 | fast | 1.11 -> 0.12 | 44.09 -> 11.48 | 9,676 -> 2,404 |
| json | 64 | smart | 2.60 -> 0.14 | 85.91 -> 4.73 | 10,900 -> 3,448 |
| text | 64 | fast | 1.70 -> 5.28 | 76.12 -> 6.89 | 9,668 -> 3,020 |
| text | 64 | smart | 4.50 -> 3.65 | 45.03 -> 6.85 | 11,204 -> 5,240 |
| json | 1024 | fast | 1.93 -> 0.24 | 40.22 -> 10.03 | 9,792 -> 4,760 |
| json | 1024 | smart | 8.68 -> 4.76 | 93.89 -> 36.05 | 10,876 -> 7,556 |
| text | 1024 | fast | 2.13 -> 0.16 | 52.10 -> 20.23 | 9,820 -> 7,760 |
| text | 1024 | smart | 4.70 -> 0.13 | 85.68 -> 40.45 | 13,044 -> 10,696 |

Across all 40 base/new harness comparisons (4 classes x 5 sizes x
fast/smart): session init 1-53 ms -> 0.1-0.5 ms, first-byte latency
30-137 ms -> 2-13 ms on 64 B x 100 streams, VmHWM 9.6-11.2 MB ->
2.3-5.2 MB; streams byte-identical.  Per-message CPU medians are
unchanged within noise (json 64x1000 fast 0.233-0.239 -> 0.236-0.253 ms
enc, 0.240-0.235 -> 0.233-0.261 ms dec; logs 1024x1000 fast 4.36-5.47 ->
4.95-5.73 ms enc).

### Streaming senc2/sdec2 (SPEC 67)

`senc2` writes and flushes each frame as soon as it is produced;
`sdec2` decodes and writes each complete frame as it arrives.  Time to
first output byte on 1000-message streams, old buffered -> new streaming
(CLI, encode/decode):

| stream | old enc/dec ms | new enc/dec ms |
|---|---|---|
| json 64 B x 1000 fast | 506.94 / 416.65 | 15.34 / 10.28 |
| json 64 B x 1000 smart | 1,367.77 / 363.36 | 8.52 / 6.65 |
| json 1 KiB x 1000 fast | 6,436.56 / 8,588.15 | 22.80 / 14.88 |
| json 1 KiB x 1000 smart | 14,782.39 / 6,791.44 | 35.25 / 12.42 |
| logs 64 B x 1000 fast | 267.84 / 255.36 | 3.83 / 5.98 |
| logs 64 B x 1000 smart | 1,249.88 / 326.96 | 5.16 / 6.28 |
| text 1 KiB x 1000 fast | 7,839.40 / 8,398.19 | 16.70 / 14.83 |
| text 1 KiB x 1000 smart | 15,818.29 / 7,046.62 | 16.19 / 13.88 |

Total wall time is unchanged within noise (interleaved A/B: json 64 B x
1000 fast 505.8 vs 511.5 ms, smart 1,844.7 vs 1,877.2 ms).  Streams are
byte-identical (69 CLI option/input combinations, 40 harness
comparisons, 120 mutated/truncated/concatenated/drop fuzz cases).

### Session layer vs zstd streaming (harness, mean over the 4 classes)

| msgsize x count | codec | ratio | enc med ms | enc p95 ms | dec med ms | dec p95 ms | full enc ms | full dec ms | first byte ms | VmHWM KiB |
|---|---|---|---|---|---|---|---|---|---|---|
| 64 x 100 | echo-fast frames | 0.349 | 0.28 | 0.55 | 0.30 | 0.58 | 45.1 | 36.4 | 2.82 | 3013 |
|  | echo-smart frames | 0.334 | 1.32 | 5.79 | 0.35 | 2.05 | 213 | 53.6 | 8.30 | 4228 |
|  | zstd-1 flush | 0.577 | 0.01 | 0.02 | 0.00 | 0.00 | 2.88 | 0.68 | 1.43 | 2914 |
|  | zstd-19 flush | 0.511 | 0.04 | 0.08 | 0.00 | 0.00 | 9.27 | 0.43 | 1.27 | 2917 |
|  | zstd-19 stream | 0.245 | 0.00 | 0.00 | 0.00 | 0.00 | 9.23 | 0.20 | 9.43 | 2920 |
| 256 x 100 | echo-fast frames | 0.229 | 1.29 | 5.16 | 1.25 | 4.67 | 184 | 174 | 5.74 | 3533 |
|  | echo-smart frames | 0.225 | 4.03 | 10.9 | 1.51 | 6.30 | 515 | 221 | 13.7 | 5467 |
|  | zstd-1 flush | 0.390 | 0.01 | 0.03 | 0.00 | 0.01 | 2.82 | 1.13 | 0.50 | 2915 |
|  | zstd-19 flush | 0.316 | 0.21 | 3.84 | 0.01 | 0.01 | 68.8 | 1.80 | 6.20 | 2916 |
|  | zstd-19 stream | 0.208 | 0.00 | 0.00 | 0.00 | 0.00 | 55.6 | 0.29 | 55.9 | 2936 |
| 1024 x 100 | echo-fast frames | 0.173 | 5.06 | 12.3 | 5.69 | 11.0 | 612 | 633 | 15.0 | 5744 |
|  | echo-smart frames | 0.172 | 12.1 | 24.7 | 5.45 | 11.3 | 1356 | 640 | 20.1 | 9530 |
|  | zstd-1 flush | 0.284 | 0.02 | 0.04 | 0.01 | 0.02 | 2.89 | 1.70 | 0.54 | 3048 |
|  | zstd-19 flush | 0.215 | 1.17 | 6.88 | 0.01 | 0.02 | 209 | 1.30 | 11.2 | 4497 |
|  | zstd-19 stream | 0.182 | 0.00 | 0.01 | 0.00 | 0.00 | 313 | 0.75 | 313 | 4700 |
| 4096 x 100 | echo-fast frames | 0.149 | 23.5 | 46.5 | 23.6 | 44.2 | 2633 | 2625 | 48.4 | 8078 |
|  | echo-smart frames | 0.148 | 49.2 | 90.2 | 22.2 | 44.2 | 5367 | 2494 | 103 | 13246 |
|  | zstd-1 flush | 0.236 | 0.07 | 0.13 | 0.03 | 0.05 | 9.08 | 3.97 | 0.94 | 3626 |
|  | zstd-19 flush | 0.181 | 8.97 | 25.5 | 0.03 | 0.06 | 1088 | 3.42 | 30.7 | 12206 |
|  | zstd-19 stream | 0.171 | 0.01 | 0.05 | 1.07 | 1.90 | 1307 | 3.57 | 496 | 12361 |
| 16384 x 100 | echo-fast frames | 0.139 | 107 | 184 | 103 | 191 | 11317 | 11244 | 214 | 14702 |
|  | echo-smart frames | 0.139 | 232 | 402 | 115 | 220 | 24753 | 12686 | 471 | 20009 |
|  | zstd-1 flush | 0.224 | 0.38 | 3.04 | 0.13 | 0.40 | 74.4 | 28.0 | 2.63 | 6480 |
|  | zstd-19 flush | 0.168 | 86.5 | 163 | 0.19 | 0.40 | 9288 | 30.0 | 210 | 40422 |
|  | zstd-19 stream | 0.166 | 0.05 | 608 | 1.76 | 5.86 | 7927 | 32.9 | 770 | 40696 |
| msgsize x count | codec | ratio | enc med ms | enc p95 ms | dec med ms | dec p95 ms | full enc ms | full dec ms | first byte ms | VmHWM KiB |
|---|---|---|---|---|---|---|---|---|---|---|
| 64 x 1000 | echo-fast frames | 0.291 | 0.31 | 1.34 | 0.32 | 1.43 | 538 | 537 | 7.51 | 4179 |
|  | echo-smart frames | 0.276 | 1.30 | 7.57 | 0.34 | 1.74 | 2325 | 581 | 11.9 | 6763 |
|  | zstd-1 flush | 0.536 | 0.01 | 0.01 | 0.00 | 0.01 | 18.7 | 7.83 | 0.46 | 2499 |
|  | zstd-19 flush | 0.434 | 0.06 | 0.32 | 0.00 | 0.01 | 155 | 8.99 | 9.50 | 3403 |
|  | zstd-19 stream | 0.191 | 0.00 | 0.00 | 0.00 | 0.00 | 267 | 0.72 | 268 | 3529 |
| 256 x 1000 | echo-fast frames | 0.184 | 1.47 | 7.22 | 1.35 | 6.10 | 2398 | 2100 | 8.12 | 6912 |
|  | echo-smart frames | 0.180 | 3.35 | 8.45 | 1.41 | 6.37 | 4142 | 2283 | 8.88 | 11503 |
|  | zstd-1 flush | 0.372 | 0.01 | 0.02 | 0.00 | 0.01 | 29.0 | 12.0 | 4.17 | 3044 |
|  | zstd-19 flush | 0.273 | 0.55 | 3.91 | 0.00 | 0.01 | 1033 | 17.2 | 23.2 | 7181 |
|  | zstd-19 stream | 0.173 | 0.00 | 0.01 | 1.40 | 1.40 | 1059 | 3.06 | 587 | 7406 |
| 1024 x 1000 | echo-fast frames | 0.149 | 6.02 | 14.3 | 5.39 | 14.9 | 7236 | 6755 | 20.6 | 10731 |
|  | echo-smart frames | 0.148 | 13.1 | 29.5 | 7.29 | 19.7 | 15307 | 9033 | 30.1 | 15550 |
|  | zstd-1 flush | 0.283 | 0.03 | 0.09 | 0.01 | 0.04 | 113 | 34.7 | 0.72 | 5129 |
|  | zstd-19 flush | 0.198 | 3.09 | 11.4 | 0.01 | 0.05 | 4421 | 35.3 | 86.8 | 21135 |
|  | zstd-19 stream | 0.167 | 0.00 | 0.02 | 2.69 | 6.47 | 4121 | 28.6 | 753 | 21279 |
| 4096 x 1000 | echo-fast frames | 0.070 | 26.1 | 61.7 | 46.4 | 84.1 | 30067 | 46941 | 132 | 23620 |
|  | zstd-1 flush | 0.177 | 0.09 | 0.68 | 0.04 | 0.10 | 390 | 121 | 6.18 | 21352 |
|  | zstd-19 flush | 0.122 | 38.9 | 98.0 | 0.04 | 0.07 | 46005 | 50.9 | 194 | 60324 |
|  | zstd-19 stream | 0.111 | 0.01 | 0.05 | 1.11 | 3.10 | 46649 | 41.5 | 1023 | 60348 |
| 16384 x 1000 | echo-fast frames | 0.070 | 212 | 378 | 189 | 373 | 219633 | 199027 | 298 | 85156 |
|  | zstd-1 flush | 0.167 | 0.24 | 0.87 | 0.13 | 0.26 | 424 | 277 | 0.69 | 37652 |
|  | zstd-19 flush | 0.113 | 145 | 245 | 0.15 | 2.24 | 145182 | 373 | 407 | 110620 |
|  | zstd-19 stream | 0.110 | 0.04 | 1626 | 1.35 | 9.12 | 196341 | 310 | 1051 | 110728 |

### CLI layer (./echo senc2/sdec2 vs zstd CLI)

64 B x 1000:

| class | codec | mode | wire B | ratio | enc total ms | dec total ms | enc first byte ms | dec first byte ms | enc VmHWM KiB | dec VmHWM KiB |
|---|---|---|---|---|---|---|---|---|---|---|
| logs | echo-fast | frames | 18693 | 0.292 | 822 | 653 | 11.6 | 12.9 | 3680 | 3688 |
|  | echo-smart | frames | 17721 | 0.277 | 1872 | 605 | 13.5 | 8.14 | 6416 | 4072 |
|  | zstd-1 | streamsize | 14922 | 0.233 | 70.8 | 48.2 | 30.1 | 12.7 | 2764 | 2368 |
|  | zstd-19 | streamsize | 12347 | 0.193 | 179 | 29.8 | 166 | 8.90 | 4040 | 2380 |
|  | zstd-19 | stdin | 12346 | 0.193 | 437 | 16.9 | 486 | 13.1 | 85324 | 2508 |
| telemetry | echo-fast | frames | 11871 | 0.185 | 991 | 612 | 32.5 | 26.9 | 2400 | 2408 |
|  | echo-smart | frames | 10863 | 0.170 | 1656 | 884 | 9.34 | 8.42 | 3856 | 2780 |
|  | zstd-1 | streamsize | 5483 | 0.086 | 21.8 | 30.8 | 32.7 | 41.0 | 2764 | 2380 |
|  | zstd-19 | streamsize | 4227 | 0.066 | 230 | 48.4 | 220 | 22.8 | 4044 | 2360 |
|  | zstd-19 | stdin | 4226 | 0.066 | 482 | 45.3 | 482 | 30.1 | 85452 | 2508 |
| json | echo-fast | frames | 12938 | 0.202 | 967 | 787 | 8.36 | 18.9 | 3048 | 3176 |
|  | echo-smart | frames | 11946 | 0.187 | 1786 | 872 | 29.6 | 17.8 | 5272 | 3560 |
|  | zstd-1 | streamsize | 9578 | 0.150 | 25.8 | 39.5 | 24.8 | 14.1 | 2764 | 2380 |
|  | zstd-19 | streamsize | 7411 | 0.116 | 252 | 18.1 | 235 | 15.1 | 4040 | 2380 |
|  | zstd-19 | stdin | 7410 | 0.116 | 613 | 31.0 | 553 | 32.1 | 85436 | 2508 |
| text | echo-fast | frames | 31059 | 0.485 | 1375 | 2019 | 25.6 | 65.3 | 4692 | 4840 |
|  | echo-smart | frames | 30102 | 0.470 | 5035 | 1719 | 33.4 | 24.7 | 8600 | 5096 |
|  | zstd-1 | streamsize | 28620 | 0.447 | 149 | 48.5 | 75.6 | 42.8 | 2892 | 2504 |
|  | zstd-19 | streamsize | 24805 | 0.388 | 528 | 40.0 | 682 | 56.9 | 4044 | 2508 |
|  | zstd-19 | stdin | 24587 | 0.384 | 1288 | 60.6 | 832 | 35.8 | 85452 | 2508 |

1 KiB x 1000:

| class | codec | mode | wire B | ratio | enc total ms | dec total ms | enc first byte ms | dec first byte ms | enc VmHWM KiB | dec VmHWM KiB |
|---|---|---|---|---|---|---|---|---|---|---|
| logs | echo-fast | frames | 162786 | 0.159 | 5596 | 5706 | 30.6 | 17.2 | 8480 | 8596 |
|  | echo-smart | frames | 161780 | 0.158 | 12278 | 6427 | 28.8 | 35.7 | 15428 | 8824 |
|  | zstd-1 | streamsize | 237592 | 0.232 | 156 | 42.0 | 116 | 42.1 | 5304 | 3516 |
|  | zstd-19 | streamsize | 190597 | 0.186 | 8331 | 88.1 | 8772 | 43.4 | 22092 | 4044 |
|  | zstd-19 | stdin | 190594 | 0.186 | 8187 | 67.2 | 8500 | 18.7 | 87616 | 3916 |
| telemetry | echo-fast | frames | 68941 | 0.067 | 4900 | 4618 | 18.2 | 25.8 | 4456 | 4584 |
|  | echo-smart | frames | 67606 | 0.066 | 11811 | 6211 | 53.3 | 20.2 | 8216 | 5096 |
|  | zstd-1 | streamsize | 91620 | 0.089 | 65.7 | 76.3 | 89.4 | 53.0 | 4940 | 3660 |
|  | zstd-19 | streamsize | 64702 | 0.063 | 5373 | 47.6 | 4128 | 24.1 | 21820 | 4044 |
|  | zstd-19 | stdin | 64699 | 0.063 | 4180 | 48.2 | 4785 | 19.0 | 87372 | 3660 |
| json | echo-fast | frames | 78910 | 0.077 | 6355 | 6844 | 21.9 | 24.3 | 6476 | 6508 |
|  | echo-smart | frames | 77948 | 0.076 | 13795 | 5361 | 30.4 | 17.7 | 11924 | 6888 |
|  | zstd-1 | streamsize | 167493 | 0.164 | 71.0 | 77.8 | 66.2 | 20.4 | 5196 | 3660 |
|  | zstd-19 | streamsize | 114507 | 0.112 | 5599 | 39.7 | 4713 | 20.1 | 21964 | 3912 |
|  | zstd-19 | stdin | 114504 | 0.112 | 4651 | 33.7 | 4751 | 17.3 | 87500 | 3648 |
| text | echo-fast | frames | 301473 | 0.294 | 20371 | 14377 | 46.4 | 85.6 | 7476 | 7664 |
|  | echo-smart | frames | 300031 | 0.293 | 29261 | 8125 | 67.0 | 19.8 | 14004 | 7884 |
|  | zstd-1 | streamsize | 407673 | 0.398 | 62.4 | 36.6 | 55.5 | 23.5 | 5564 | 4300 |
|  | zstd-19 | streamsize | 313783 | 0.306 | 3768 | 83.1 | 2211 | 17.5 | 22468 | 3916 |
|  | zstd-19 | stdin | 313780 | 0.306 | 5234 | 61.2 | 2501 | 13.9 | 88012 | 3916 |

### Resync cost

Periodic SYNC frames (sync interval 10/50) cost ratio; wire bytes on
the harness:

| stream | sync 0 | sync 10 | sync 50 |
|---|---|---|---|
| json 64 B x 1000 | 12,938 (0.202) | 28,156 (0.440) | 18,217 (0.285) |
| json 1 KiB x 100 | 9,040 | 13,052 | 9,699 |
| logs 64 B x 1000 | 18,693 | 36,221 | 25,014 |
| logs 1 KiB x 100 | 18,172 | 23,178 | 19,210 |

## Streaming v5 session header (SPEC 74)

Opt-in `senc3`/`sdec3` (or `senc2 ... chdr5`/`v5`; `echo_session_enc_set_v5`,
`bench_stream.py --chdr 3`) replaces the chdr4 per-message header with a
session preamble plus 1-byte short frames for fixed-size messages
(`clen` <= 127) and extended frames for flags/explicit fields.  Old
v2/v3/v4 parsing and output are untouched (72 harness comparisons
byte-identical); old decoders reject v5 with `ECHO_ERR_MAGIC`.

Header bytes per message (harness):

| msgsize | chdr4 | v5 |
|---|---|---|
| 64 B (x1000) | 6.872 | 1.005 |
| 256 B (x1000) | 7.874 | 1.010 |
| 1 KiB (x1000) | 8.37 | 2.008 |
| 64 KiB (x20, logs/json) | 9.0 | 3.35 |
| 1 MiB (x2, logs/json) | 10.0 | 7.5 |

Ratio, mean over logs/telemetry/json/text for 64 B-1 KiB and logs/json
for 64 KiB/1 MiB (harness, non-LTO -O3 -mcpu=native, load 7.5-10.5):

| msgsize x count | echo-fast chdr4 | echo-fast v5 | zstd -19 stream | zstd -19 flush | v5 vs stream |
|---|---|---|---|---|---|
| 64 B x 1000 | 0.291 | 0.200 | 0.191 | 0.434 | +4.8% |
| 256 B x 1000 | 0.184 | 0.157 | 0.173 | 0.273 | -9.0% |
| 1 KiB x 1000 | 0.149 | 0.143 | 0.167 | 0.198 | -14.2% |
| 64 KiB x 20 (logs) | 0.1490 | 0.1489 | 0.1858 | 0.1859 | -19.9% |
| 64 KiB x 20 (json) | 0.0684 | 0.0683 | 0.1116 | 0.1120 | -38.8% |
| 1 MiB x 2 (logs) | 0.1477 | 0.1477 | 0.1843 | 0.1843 | -19.9% |
| 1 MiB x 2 (json) | 0.0674 | 0.0674 | 0.1113 | 0.1113 | -39.4% |

Per-class, 64 B x 1000 and 256 B x 1000 (wire bytes / ratio):

| class | 64 B chdr4 | 64 B v5 | 64 B zstd-19 stream | 256 B chdr4 | 256 B v5 | 256 B zstd-19 stream |
|---|---|---|---|---|---|---|
| logs | 18,693 / 0.292 | 12,826 / 0.200 | 12,343 / 0.193 | 49,052 / 0.192 | 42,187 / 0.165 | 48,080 / 0.188 |
| telemetry | 11,871 / 0.185 | 6,004 / 0.094 | 4,223 / 0.066 | 24,380 / 0.095 | 17,514 / 0.068 | 16,269 / 0.064 |
| json | 12,938 / 0.202 | 7,071 / 0.110 | 7,407 / 0.116 | 27,422 / 0.107 | 20,556 / 0.080 | 28,910 / 0.113 |
| text | 31,059 / 0.485 | 25,192 / 0.394 | 24,801 / 0.388 | 87,856 / 0.343 | 80,998 / 0.316 | 83,968 / 0.328 |

Per-class, 1 KiB x 1000:

| class | chdr4 | v5 | zstd-19 stream |
|---|---|---|---|
| logs | 162,786 / 0.159 | 156,920 / 0.153 | 190,593 / 0.186 |
| telemetry | 68,941 / 0.067 | 62,076 / 0.061 | 64,698 / 0.063 |
| json | 78,910 / 0.077 | 72,046 / 0.070 | 114,503 / 0.112 |
| text | 301,473 / 0.294 | 295,607 / 0.289 | 313,779 / 0.306 |

Latency/init/VmHWM (harness, fast, 100 messages, reps 3, core 3;
chdr4 -> v5): init 0.027-0.079 ms (same; schedule outliers at 3.9/5.6 ms),
first-byte 2.90-8.33 -> 1.67-7.98 ms, per-message enc/dec medians within
noise (64 B 0.202-0.352/0.196-0.371 -> 0.197-0.318/0.202-0.353 ms),
VmHWM 2,276-4,332 -> 2,276-4,352 KiB (+20 KiB allocator rounding at
256 B; text 64 B lower by 212 KiB).  64 B x 1000 first-byte 4.7-14.4 ms;
VmHWM 2,616-5,956 KiB (chdr4 2,612-5,976).

CLI (logs/json, 64/1024 B x 100, 2 reps, core 3): wire v5 1,668 / 1,037 /
17,678 / 8,448 B vs chdr4 2,163 / 1,532 / 18,172 / 9,040 B; VmHWM
2,280-5,224 KiB vs 2,280-5,220 KiB.

Per-class telemetry: the CM payload alone is 0.078 vs zstd -19 stream
0.066 at 64 B (5.0 vs 4.2 B/msg); at 256 B payload 0.0645 vs 0.0636
(+1.4%) and the 1 B/msg header takes total to +7.6%.  Header is no
longer the cause; closing it needs a model/profile change.

Commands:
  python3 bench/bench_stream.py --no-cli --classes logs telemetry json \
    text --sizes 64 256 --counts 1000 --echo-codecs echo-fast \
    --zstd-levels 19 --zstd-modes flush stream --chdr 3
  python3 bench/bench_stream.py --no-cli --classes logs telemetry json \
    text --sizes 1024 --counts 1000 --echo-codecs echo-fast \
    --zstd-levels 19 --zstd-modes flush stream --chdr 3
  python3 bench/bench_stream.py --no-cli --classes logs json \
    --sizes 65536 --counts 20 --reps 1 --echo-codecs echo-fast \
    --zstd-levels 19 --zstd-modes flush stream --chdr 3
  python3 bench/bench_stream.py --no-cli --classes logs json \
    --sizes 1048576 --counts 2 --reps 1 --echo-codecs echo-fast \
    --zstd-levels 19 --zstd-modes flush stream --chdr 3

## Streaming fastrec profile (SPEC 92)

Opt-in profile 55 `fastrec` (compact container / v6 full-profile session
preamble `0xE7`, `senc3 64 fastrec`, `bench_stream.py --echo-codecs
echo-fastrec`) adds record contexts to the FAST model set: NCI column
context on M_SPARSE, field-aligned previous-line context on M_IND,
column-class mixer/APM contexts, and an 8,192-entry sparse-map cap for
M_SPARSE/M_IND.  Existing profiles/streams are byte-identical (128
harness comparisons + 192 direct byte comparisons of the final LTO
binary vs master non-LTO echo, 0 diffs); old decoders reject 0xE7/0xE8
with `ECHO_ERR_MAGIC`.

Ratio, mean over logs/telemetry/json/text (harness, non-LTO -O3
-mcpu=native, load 1.5-3.7, sizes exact):

| msgsize x count | echo-fast v5 | echo-fastrec v6 | zstd -19 stream | fastrec vs stream |
|---|---|---|---|---|
| 64 B x 1000 | 0.200 | 0.186 | 0.191 | -2.4% |
| 256 B x 1000 | 0.1575 | 0.1477 | 0.1731 | -14.7% |
| 1 KiB x 1000 | 0.1432 | 0.1353 | 0.1669 | -18.9% |
| 64 KiB x 20 | 0.1398 | 0.1301 | 0.1662 | -21.7% |
| 1 MiB x 2 | 0.1383 | 0.1289 | 0.1648 | -21.8% |

Per-class, 64 B x 1000 (wire bytes / ratio):

| class | echo-fast v5 | echo-fastrec v6 | zstd -19 stream | fastrec vs stream |
|---|---|---|---|---|
| logs | 12,826 / 0.200 | 11,350 / 0.177 | 12,343 / 0.193 | -8.0% |
| telemetry | 6,004 / 0.094 | 5,382 / 0.084 | 4,223 / 0.066 | +27.4% |
| json | 7,071 / 0.110 | 5,770 / 0.090 | 7,407 / 0.116 | -22.1% |
| text | 25,192 / 0.394 | 25,123 / 0.393 | 24,801 / 0.388 | +1.3% |

Per-class, 256 B x 1000 and 1 KiB x 1000 (wire bytes):

| class | 256 B fast | 256 B fastrec | 256 B zstd | 1 KiB fast | 1 KiB fastrec | 1 KiB zstd |
|---|---|---|---|---|---|---|
| logs | 42,187 | 38,352 | 48,080 | 156,920 | 145,157 | 190,593 |
| telemetry | 17,514 | 15,780 | 16,269 | 62,076 | 56,387 | 64,698 |
| json | 20,556 | 16,215 | 28,910 | 72,046 | 57,020 | 114,503 |
| text | 80,998 | 80,872 | 83,968 | 295,607 | 295,503 | 313,779 |

Per-class, 64 KiB x 20 and 1 MiB x 2 (wire bytes):

| class | 64 KiB fast | 64 KiB fastrec | 64 KiB zstd | 1 MiB fast | 1 MiB fastrec | 1 MiB zstd |
|---|---|---|---|---|---|---|
| logs | 195,138 | 170,598 | 243,468 | 309,804 | 271,718 | 386,587 |
| telemetry | 77,211 | 69,900 | 82,752 | 122,714 | 111,400 | 132,278 |
| json | 89,506 | 70,513 | 146,242 | 141,422 | 111,610 | 233,335 |
| text | 370,784 | 370,841 | 398,667 | 585,850 | 586,402 | 630,428 |

VmHWM (KiB, logs/telemetry/json/text): 64 B x 1000 fastrec 4,352 /
2,628 / 3,348 / 5,368 vs fast 4,824 / 2,792 / 3,640 / 6,200; 256 B x
1000 6,912 / 4,472 / 5,988 / 7,072 vs 7,688 / 4,588 / 6,000 / 8,892;
1 KiB x 1000 12,548 / 7,384 / 9,812 / 11,340 vs 13,640 / 7,920 /
10,732 / 11,684; 64 KiB x 20 15,232 / 15,084 / 15,112 / 15,488 vs
15,232 / 15,096 / 15,168 / 15,472; 1 MiB x 2 19,184 / 18,952 / 19,072
/ 19,508 vs 19,196 / 19,076 / 18,952 / 19,504.

First-byte latency (ms, reps 3 at 64 B, reps 2 at 1 KiB): 64 B x 1000
fastrec 0.89 / 0.71 / 0.89 / 1.08 vs fast 1.33 / 0.67 / 0.83 / 0.97;
256 B x 1000 2.71 / 2.23 / 2.21 / 2.07 vs 5.85 / 2.50 / 2.71 / 2.17;
1 KiB x 1000 6.68 / 5.70 / 6.84 / 9.67 vs 6.82 / 7.07 / 5.88 / 7.28
(mixed under load); init 0.003-0.052 ms (fast 0.003-1.044 ms).
Per-message medians within noise: 64 B enc/dec 0.149-0.231 /
0.145-0.231 ms vs fast 0.148-0.239 / 0.141-0.235; 1 KiB 2.53-3.56 /
2.27-3.34 vs 2.59-3.26 / 2.48-3.44.

Telemetry remains the per-class gap (+27.4% at 64 B, improved from
+42.2%): the CM payload alone is 0.070 vs zstd -19 stream 0.066 at 64 B
(4.5 vs 4.2 B/msg); the synthetic telemetry random-walk digits still
cost ~2x their numeric entropy.  Header is 1.005 B/msg at 64 B (v6
preamble 5 B + 1 B/frame, same as v5).

Commands:
  python3 bench/bench_stream.py --no-cli --classes logs telemetry json \
    text --sizes 64 256 1024 --counts 1000 --echo-codecs echo-fastrec \
    --zstd-levels 19 --zstd-modes stream --chdr 3
  python3 bench/bench_stream.py --no-cli --classes logs telemetry json \
    text --sizes 65536 --counts 20 --reps 1 --echo-codecs echo-fastrec \
    --zstd-levels 19 --zstd-modes stream --chdr 3
  python3 bench/bench_stream.py --no-cli --classes logs telemetry json \
    text --sizes 1048576 --counts 2 --reps 1 --echo-codecs echo-fastrec \
    --zstd-levels 19 --zstd-modes stream --chdr 3

## Resilience fuzz (SPEC 93)

Decode-only robustness fixes (ppm_lite fallback divide-by-zero, zf5
empty-stream shift-by-64, zf6/zf7 over-subscribed Huffman table OOB,
cli sdec NULL fwrite, cli huge-orig memory guard, elza range-coder
refill OOB read); no encoder or format change, so no size or speed
numbers moved.  Encoder output byte-identical vs master ac8be92d: 342
profile x input comparisons + 17 session variants, 0 diffs.  Elza
decode speed on a 4 MB enwik8 slice (non-LTO -O2, median of 3, pinned
core 2): elzaf:4 472.1 -> 474.9 ms (+0.6%), elzai:4 469.4 -> 468.0 ms
(-0.3%), elza64:4 509.0 -> 497.3 ms (-2.3%), elzaib:4 480.5 -> 495.5 ms
(+3.1%), within noise.  LTO build ./echo 1,208,868 B (107,556 B below
zstd 1,316,424 B; +8,200 B vs master 1,200,668 B); scorecard 16 wins /
0 losses / 1 tie of 17.  Details and fuzz counts: docs/SPEC.md item 93.

## SPEC 96 integration verification and official B5 replay (2026-12-25)

Merged master 889c3e30 (PR #48 SPEC 97 aurora6bcj + #46 SPEC 90
aurora3s27 + #47 SPEC 93 resilience fuzz + #45 SPEC 91 aurora6x + #44
SPEC 92 fastrec + #43 SPEC 88 aurora6 + #41 SPEC 86 zf7), fresh LTO
build on the Pi 4B: ./echo 1,204,772 B (sha256
ead0e75c3055f682619e111a81cca44e3a94ef12ce13d78b12f17cd5fc01b7ac),
111,652 B below /usr/bin/zstd 1,316,424 B; ./echo_text 1,253,924 B
(sha256 95a7bab0910645fd07218adf6c7d54d95b4d4605c04eb55ece36bf332ef6f21e).
`make test` RC=0 (654.1 s, 954 ok lines, 0 failures; tests/test.py 2681
cases 0 fails), `make tear-test` RC=0 (18 pass / 0 fail / 2,557
expect() calls, 19.96 s), scorecard 16 wins / 0 losses / 1 tie of 17
(binary size 1,204,772 vs 1,316,424 B; size all corpora 756,926 vs
1,045,843 B; target domain 285,378 vs 551,031 B; numeric 285,435 vs
588,193 B; tiny messages 254 vs 337 B; tiny latency 5,913 vs 16,944
ms; peak RSS speed 2,288 vs 3,464 KiB, size 11,660 vs 12,104 KiB;
deps 4 vs 7; determinism tie; incompressible 200,004 vs 200,019 B;
segmented 163,476 vs 317,720 B; bulk enc/dec 5/5; model bytes win;
feature surface win; parallel 4T enc 421/155, dec 1087/362 MB/s; load
1.7-4.2).

Standard corpora (merged LTO binary, all roundtrip OK; same commands as
SPEC 75/91): Canterbury 404,790 vs 516,281 B (-21.60%, 11/11); Calgary
789,636 vs 920,934 B (-14.26%, 18/18); Silesia 46,362,103 vs 52,369,178
B (-11.47%, 11/12; nci +2.18%); enwik8 8 MB 2,082,697 vs 2,365,744 B
(-11.96%); enwik8 100 MB auto 22,670,476 vs 25,272,471 B (-10.30%).
All five match the recorded SPEC 75 numbers exactly (sizes are
deterministic; SPEC 97 verified the auto path byte-identical on 244
profile/input comparisons, 0 diffs).  Canterbury, Calgary and enwik8
8 MB were re-run on the 889c3e30 binary; Silesia and enwik8 100 MB
were measured on the 8518e7a5 binary (same auto path).

Official B5 budget replay (bench/bench_budget.py --mode decode --speed
cpu --budgets 1 2 5 10 50 200 600, full DEFAULT_ECHO portfolio incl.
aurora3s27, aurora6, aurora6x, aurora6bcj, zf7, fppm, fastrec; zstd
1.5.7 baseline and Echo baseline reused from the official cache
(cache_official.json zstd = cache_merged.json zstd, 366 entries); the
19-file B=200 tier (6 targets + 7 near-miss + 6 thin-margin baseline
wins) re-measured on the merged binary with interleaved 50-rep min
decode CPU (ab_min.py, CPU 2), plus fppm/fastrec measured on all 42
files; aurora6bcj measured on the 19-file B=200 tier on the 889c3e30
binary (sum 11,074 B @231.76 MB/s, 50-rep min, load 3.8; non-SPARC
files byte-identical to aurora6, cache entries copied from aurora6);
cache /home/timmy/tmpbuild/echo50/replay/cache_official_889.json, log
/home/timmy/tmpbuild/echo50/replay/ab19_bcj.log, JSON
/home/timmy/tmpbuild/echo50/replay/replay_official_889.json):
**246/294 = 83.7%** (B=1/2/5/10/50 all 42/42, B=200 36/42, B=600 0/42;
previous official 243/294 = 82.7% with B=200 33/42; 8518e7a5
verification 245/294 = 83.3% with B=200 35/42).

| B (MB/s) | echo MB | zstd MB | wins | echo served | zstd served | chosen (top) |
|---:|---:|---:|---:|---:|---:|---|
| 1 | 51.87 | 56.69 | 42/42 (100.0%) | 42/42 | 42/42 | cmfast2:23, cmfast:7, aurora5:5 |
| 2 | 51.88 | 56.69 | 42/42 (100.0%) | 42/42 | 42/42 | cmfast2:23, cmfast:9, aurora5:5 |
| 5 | 53.33 | 56.69 | 42/42 (100.0%) | 42/42 | 42/42 | cmfast2:14, aurora5:9, aurora3:5 |
| 10 | 54.44 | 56.69 | 42/42 (100.0%) | 42/42 | 42/42 | aurora5:16, aurora4:8, aurora3:6 |
| 50 | 55.09 | 58.34 | 42/42 (100.0%) | 42/42 | 42/42 | aurora4:13, aurora5:11, aurora3:7 |
| 200 | 66.99 | 69.33 | 36/42 (85.7%) | 40/42 | 38/42 | aurora3s27:7, aurora6:5, zf5:65536:5 |
| 600 | 115.04 | 0.00 | 0/42 (0.0%) | 25/42 | 0/42 | turbo:16, zf6:3, aurora6:2 |

B=200 tier (36 wins; interleaved 50-rep min decode CPU on the merged
LTO binary, CPU 2, box load 1.9-10.4 noted per cell; zstd B=200 pick
from the official cache):
- sum flips via aurora6bcj 11,074 B @231.76 MB/s (50-rep min, load 3.8;
  SPEC 97: 227.62 at load ~6, 216.05 at load 9.2) vs zstd 11,101 B
  @210.20.
- paper2 flips via aurora3s27 27,525 B @209.69 MB/s (300-rep min, load
  2.69; 200.98 at load 6.62; 199.51 at 100 reps load 6.38; 191.16 at 50
  reps load 10.24; quiet-box 207.57 on the pre-fix binary) vs zstd
  27,557 B @211.59.
- progp flips via aurora3s27 10,426 B @228.61 (100-rep min, load 2.53;
  208.35 at load 9.42; quiet 243.25 on the pre-fix binary) vs zstd
  10,448 B @315.44.
- paper1: aurora3s46 17,541 B @215.23 (load 4.46-5.15) vs zstd 17,618
  @228.38; aurora6 17,555 @288.92; aurora3s16 17,608 @223.37.
- progc: aurora6 12,748 B @262.32 (load 5.30) vs zstd 12,790 @222.74.
- paper3: aurora6 17,175 B @247.48 (load 10.40) vs zstd 17,183 @218.95.
- paper4: aurora6x 5,294 B @207.59 (load 5.28) vs zstd 5,520 @200.12.
- fields.c: aurora6x 2,983 B @218.63 (load 5.56) vs zstd 3,015 @217.52.
- obj1: aurora6x 9,801 B @210.82 (load 5.00) vs zstd 9,829 @200.28.
- lcet10: aurora3s27 121,004 B @254.02 (load 8.27) vs zstd 127,497
  @239.99.
- asyoulik: aurora3s46 44,908 B @225.14 (load 5.84) vs zstd 45,137
  @208.25.
- bib: aurora3s27 30,436 B @217.73 (load 8.27) vs zstd 31,924 @268.85.
- news: aurora3s27 120,529 B @204.51 (load 5.62) vs zstd 127,737
  @221.97.
- book2: aurora3s27 174,392 B @226.41 (load 7.47) vs zstd 228,144
  @269.72.
- plrabn12: aurora3s27 168,158 B @215.41 (load 7.78) vs zstd 217,841
  @312.05.
- geo: zf5:65536 68,174 B @218.80 (load 4.47) vs zstd 68,426 @210.62.
- paper6: aurora6 12,703 B @266.47 (load 6.55) vs zstd 12,728 @204.03.
- cp.html: aurora6 7,672 B @292.89 (load 6.04) vs zstd 7,713 @269.05.
- Remaining 6 losses: obj2 (best eligible aurora3s 72,932 B @225.61 vs
  zstd 70,213 @214.37; aurora3s27 71,598 B @186.42 ineligible;
  aurora6bcj 73,222 B @315.62 negative per SPEC 97), paper5 (zstd
  None), grammar.lsp (both None), xargs.1 (both None), dickens (zstd
  None), samba (aurora3f 4,830,376 B @252.65 vs zstd 3,897,788
  @218.01).  Winnable ceiling 246/294 = 83.7% (B=600 42 cells
  unwinnable; B=200 paper5/grammar.lsp/xargs.1/dickens NOSERVE; obj2 and
  samba unreachable per SPEC 82/97); the merged head reaches the ceiling.

## obj2/sum final B=200 push: aurora6bcj SPARC BCJ filter (SPEC 97)

New opt-in token `aurora6bcj` (aurora6 profile 52 + SPARC BCJ filter id
7 in the existing BCJ wrapper container) flips canterbury/sum:
11,074 B (zstd B=200 11,101, -27 B) at 227.62 MB/s CPU decode on the
official B=200 replay (LTO binary, CPU 2, reps 25, load ~6; 216.05
MB/s at load 9.2).  The filter converts SPARC CALL disp30 words in ELF
executable sections only (SWAR skip; 11.8 us / 3,252 MB/s on sum).
obj2 is a recorded negative result (aurora6bcj 73,222 B @312-328 MB/s;
best fast profile aurora3s27 71,598 B @179.8-195.9 MB/s; full aurora3
70,171 B @~113 MB/s; xz -9e reference 61,464 B).  Existing profiles
byte-identical (244 comparisons, 0 diffs).  LTO ./echo 1,204,772 B
(111,652 B below zstd 1,316,424 B); scorecard 16/0/1.  Details:
docs/SPEC.md item 97.

## LZMA-class high-ratio codec: profile 54 `lzma2` / codec 12 `lzma2blk` (SPEC 94)

New opt-in LZMA-family codec (`src/lzma2.c`): LZ77 with a BT4 match
finder, 4 rep distances, price-metered DP optimal parse, static rANS
clustered literal tables and per-stream-group static rANS or adaptive
binary range coding (LZMA-style 11-bit probabilities) chosen by actual
encoded size.  `lzma2blk[:KB]` is the v2 block container (default 16 MiB
blocks, 2 threads for >=8 MiB blocks, raw fallback per block); `lzma2`
is the single-stream profile.  No auto trial.

Size (CLI, exact roundtrip verified):

| corpus | Echo `lzma2blk` | zstd 1.5.7 | result |
|---|---|---|---|
| enwik8 8 MB | 2,274,878 B (`lzma2` single-stream 2,274,864 B) | 2,365,825 B (-19) | **-3.84%** (gate <= 2,294,850 B, 19,972 B margin) |
| Silesia (12 files) | 49,462,622 B | 52,369,178 B (--ultra -22) | **-5.55%** (gate <= 49,750,720 B, 288,098 B margin; xz -9 48,795,576 B, +1.37%) |

Silesia per file (`lzma2blk`): dickens 2,795,641; mozilla 13,832,007;
mr 2,772,696; nci 1,506,048; ooffice 2,436,067; osdb 2,784,870;
reymont 1,296,643; samba 3,871,197; sao 4,524,183; webster 8,572,950;
x-ray 4,630,949; xml 439,371 B.

Decode speed (in-memory single-thread, pinned core 3, best of 3-5,
quiet box load ~1.2-2.2; CLI wall including file I/O and output
prefault: enwik8_8m 43.0 MB/s (0.195 s), dickens 52.6 MB/s, xml 92.2
MB/s; under box load ~6-7 the same measurements give 54.5 MB/s
enwik8_8m and 51.8 MB/s Silesia aggregate):

| stream | MB/s | Ir/byte (callgrind) |
|---|---:|---:|
| enwik8 8 MB | 62.2 | 22.4 (187.5M Ir) |
| Silesia aggregate | 58.2 | |
| dickens | 48.0 | |
| mozilla | 45.8 | |
| mr | 59.4 | |
| nci | 233.8 | |
| ooffice | 31.7 | |
| osdb | 58.7 | |
| reymont | 80.1 | |
| samba | 83.1 | |
| sao | 32.2 | |
| webster | 61.6 | |
| x-ray | 24.1 | |
| xml | 120.2 | |

Decoder speedups are bitstream-identical (always-inline helpers, unrolled
3/4/6/8-bit trees, specialized decode loops for flag sets 0/1/2/29/31 +
generic, precomputed segment boundaries, state-transition lookup tables,
4-byte range-coder refill fast path, `optimize("O3")` on `lzma2_decode`
only; encoder stays `-O2 -fno-unroll-loops -fno-lto`): enwik8_8m decode
Ir 226.0M -> 187.5M (-17.0%), x-ray 596.1M -> 517.2M, sao 507.1M ->
458.5M, dickens 240.1M -> 236.2M.  LTO ./echo 1,294,884 B (sha256
28ed4af5908a06d683ebba1c417d8a0d59c5daef4ce467a1763146fcef1f5dbc;
21,540 B below zstd 1,316,424 B; +90,112 B vs master 889c3e30
1,204,772 B); scorecard 16 wins / 0 losses / 1 tie of 17.  Details and
rejected experiments: docs/SPEC.md item 94.

## Encode speed of aurora4/aurora5/aurora6: byte-identical DP and match-finder speedups (SPEC 95, gate not met on a quiet box)

Encoder-only, byte-identical speedups in `src/aurora3.c` (CsrFinder CSR
hash-chain finder in parse_greedy; MatchStore SoA built once by the BT
finder for n <= 64 MiB and reused across parse_dp calls; dp_set2 scalar
reps; variant-1 precomputed cand_dc1/cand_rc1/cand_drow1 tables in the
mc and head3 candidate loops; short/long DP ring split A3_SRING=512 L1
/ A3_LRING=4096 L2; branchless 32-entry rep-length cache; convergence
detection; lit_ctx_at fast path hoisted; pdb_of precomputed per
candidate; optimize("Os") removed from parse_greedy/parse_dp) and
`src/aurora6.c` (nmax-bounded descending candidate sweep with
precomputed costs; branchless 32-entry rep-length cache; f3 32-bit
masked compare; convergence detection).  Every existing profile
(aurora3, aurora3f, aurora3s, aurora3s46, aurora3s27, aurora4,
aurora5, aurora6, aurora6x) produces the same bytes as master 889c3e30;
no format, decoder or profile geometry changed.

Enwik8 8 MiB, interleaved A/B vs master 889c3e30 (non-LTO -O2 CLI,
ECHO_CPU_TIME=1, taskset -c 2, quiet box 1.8 GHz, load 1.5-2.5):

| profile | master CPU s | new CPU s | speedup | size (B) |
|---|---|---|---|---|
| aurora4 | 58.56 | 32.2-32.6 | 1.81x | 2,332,961 |
| aurora5 | 139.24 | 64.45 | 2.16x | 2,303,190 |
| aurora6 | 0.07 (raw fallback) | 0.07 | 1.00x | 8,388,613 |
| aurora6x | 0.07 (raw fallback) | 0.07 | 1.00x | 8,388,613 |

Comparison at equivalent ratio, enwik8 8 MiB (CPU s, CLI frames, pinned
core 2, load 1.5-2.5; zstd/xz single runs):

| codec | size (B) | CPU s | vs new aurora4 | vs new aurora5 |
|---|---|---|---|---|
| zstd -19 | 2,365,824 | 19.13 | 1.69x faster | 3.37x faster |
| zstd --ultra -22 | 2,365,744 | 19.25 | 1.68x faster | 3.35x faster |
| xz -9 | 2,304,152 | 14.93 | 2.16x faster | 4.32x faster |
| echo aurora4 (master) | 2,332,961 | 58.56 | 1.81x slower | - |
| echo aurora4 (new) | 2,332,961 | 32.3 | 1.00x | - |
| echo aurora5 (master) | 2,303,190 | 139.24 | - | 2.16x slower |
| echo aurora5 (new) | 2,303,190 | 64.45 | - | 1.00x |

42-file portfolio (226,389,465 B raw; zstd/xz single run pinned core 3,
load 1.5-2.5; echo A/B interleaved echo_base ac8be92d vs new echo,
load 8-15 for the 42-file aurora6/6x runs and 5-9 for the subset):

| codec | size (B) | CPU s |
|---|---|---|
| zstd -19 | 56,698,648 | 470.04 |
| zstd --ultra -22 | 56,172,137 | 553.56 |
| xz -9 | 52,477,952 | 370.29 |
| echo aurora4 | 55,846,387 | subset 375.75 -> 223.36 (1.68x) |
| echo aurora5 | 30/42 files 4,228,869 | subset 523.29 -> 309.77 (1.69x) |
| echo aurora6 | 221,847,055 | 46.50 -> 38.62 (1.20x) |
| echo aurora6x | 221,846,920 | 47.04 -> 39.70 (1.18x) |

aurora4 subset (dickens, mr, osdb, reymont, ptt5): dickens 2.16x, mr
1.63x, osdb 1.54x, reymont 1.66x, ptt5 1.11x.  aurora5 subset: dickens
1.94x, mr 1.46x, osdb 1.22x, reymont 2.34x, ptt5 1.03x.  aurora6
portfolio: ptt5 5.47 -> 3.41 s (1.61x), pic 5.39 -> 3.41 s (1.58x),
trans 1.77 -> 1.20 s (1.48x), progl 1.21 -> 0.91 s (1.33x), progp 1.05
-> 0.81 s (1.29x), sum 0.77 -> 0.62 s (1.23x), bib 1.60 -> 1.31 s
(1.22x), alice29 0.63 -> 0.59 s (1.06x), kennedy.xls 3.95 -> 3.68 s
(1.07x), book1 4.52 -> 4.26 s (1.06x), xargs.1 0.281 -> 0.283 s
(0.99x).  mozilla 16 MiB slice aurora4 (drv, load 1.3-2.4): drv_base
79.333 s vs drv_sl4 64.117 s (1.24x) vs drv_sl5 50.435 s (1.57x);
6,478,897 B, hash 90c21ba5d0fb756a both; maxrss 359,812 -> 368,652 KiB
(+8.8 MiB).

Gate: met on enwik8 8 MiB for aurora5 (2.16x), not met for aurora4
(1.81x) or the 42-file portfolio (subset 1.68x/1.69x, aurora6 1.20x,
aurora6x 1.18x); no size loss anywhere.  Earlier runs under sibling
memory contention showed 2.1-2.3x on enwik8 8 MiB (baseline 79.18 s vs
37.59 s; drv 79.04 vs 34.42 s); the quiet-box re-check gives the honest
1.8x.

Verification: verify_ident.py 8 profiles x 5 inputs (alice29, trans,
ptt5, source.txt, enwik8_2m) 40/40 identical; aurora4 enwik8_8m,
moz_16m, samba 0 diffs; aurora4/aurora5 subset 0 diffs; aurora6/6x
42-file portfolio 0 diffs; UBSAN (-O1 -g -fsanitize=undefined
-fno-sanitize-recover=all) 8 profiles x 5 inputs enc+dec roundtrip +
byte-identity vs LTO binary, 0 errors; LTO ./echo 1,307,172 B (zstd
1,316,424 B, 9,252 B below; master 9bb87d5a 1,294,884 B, +12,288 B),
echo_text 1,356,324 B; make test RC=0 (954 ok lines; coder 400,000 cases 0 failures; ppm 0 failures; cases=2681 fails=0); make tear-test 18 pass / 0 fail (2,595 expect calls);
scorecard 16 wins / 0 losses / 1 tie (binary size WIN 1,307,172 vs 1,316,424 B; size all corpora 756,926 vs 1,045,843 B; target domain 285,378 vs 551,031 B; numeric 285,435 vs 588,193 B; tiny messages 254 vs 337 B; tiny latency 4,166 vs 7,163 ms; peak RSS speed 2,212 vs 3,404 KiB, size 11,768 vs 12,236 KiB; bulk enc/dec 5/5; parallel 451/197 enc, 1,116/377 dec MB/s).

## Encode speed round 2: aurora4/aurora5/aurora6/aurora6x >= 2x vs master 889c3e30 (SPEC 101, gate met)

Encoder-only, byte-identical speedups in `src/aurora3.c` (CsrFinder
cursor cache; MatchStore direct pointers; prev3 precompute; parse_dp
np==1 specialization, suffix-min distance cost tables, variant-1
precomputed tables, lmax_q skip, always_inline helpers;
build_cmap_cluster transposed tab[s][c] + logtab precompute; extended
CmapCacheEnt; A3LitNz sparse literal histogram cache for variant 2
with the nz_off compaction and st->nz init fixes) and `src/aurora6.c`
(a6_lcands file scope + a6_lcand_ci lookup; a6_build_prices range
fills with the ll fill clamped to 65536 entries; a6_parse_dp caller
buffers + SoA dpcost + split lcands loop; a6_parse_variant caller
buffers; need_m3 = nvar > 4; a6_lit_plan split + a6_lit_hdr_bits; 3
pair vars per mode without rescan).  Every existing profile
(aurora3, aurora3f, aurora3s, aurora3s46, aurora3s27, aurora4,
aurora5, aurora6, aurora6x) produces the same bytes as master 889c3e30;
no format, decoder or profile geometry changed.

Enwik8 8 MiB, interleaved A/B vs master 889c3e30 (non-LTO -O2 CLI,
ECHO_CPU_TIME=1, taskset -c 2, load ~1.0-2.4):

| profile | master CPU s | new CPU s | speedup | size (B) |
|---|---|---|---|---|
| aurora4 | 59.942 | 26.859 | 2.23x | 2,332,961 |
| aurora5 | 138.821 | 48.272 | 2.88x | 2,303,190 |
| aurora6 | 0.07 (raw fallback) | 0.07 | 1.00x | 8,388,613 |
| aurora6x | 0.07 (raw fallback) | 0.07 | 1.00x | 8,388,613 |

Comparison at equivalent ratio, enwik8 8 MiB (CPU s, CLI frames, pinned
core 2; zstd/xz single runs from SPEC 95):

| codec | size (B) | CPU s | vs new aurora4 | vs new aurora5 |
|---|---|---|---|---|
| zstd -19 | 2,365,824 | 19.13 | 1.40x faster | 2.52x faster |
| zstd --ultra -22 | 2,365,744 | 19.25 | 1.39x faster | 2.51x faster |
| xz -9 | 2,304,152 | 14.93 | 1.80x faster | 3.23x faster |
| echo aurora4 (master 889c3e30) | 2,332,961 | 59.942 | 2.23x slower | - |
| echo aurora4 (new) | 2,332,961 | 26.859 | 1.00x | - |
| echo aurora5 (master 889c3e30) | 2,303,190 | 138.821 | - | 2.88x slower |
| echo aurora5 (new) | 2,303,190 | 48.272 | - | 1.00x |

42-file portfolio subset (dickens, mr, osdb, reymont, ptt5),
interleaved A/B echo_base master 889c3e30 vs new, non-LTO -O2 CLI,
taskset -c 2, load ~1.0-2.4:
- aurora4: 353.92 -> 160.35 s CPU = 2.21x, 0 diffs (dickens 84.467 ->
  36.174 = 2.34x, mr 101.679 -> 47.998 = 2.12x, osdb 84.638 -> 34.992 =
  2.42x, reymont 55.767 -> 24.020 = 2.32x, ptt5 27.372 -> 17.168 =
  1.59x).
- aurora5: 450.59 -> 178.12 s CPU = 2.53x, 0 diffs (dickens 91.970 ->
  40.186 = 2.29x, mr 102.730 -> 49.320 = 2.08x, osdb 120.874 -> 39.085
  = 3.09x, reymont 125.809 -> 42.846 = 2.94x, ptt5 9.204 -> 6.688 =
  1.38x).

42-file portfolio (226,389,465 B raw), interleaved A/B echo_base master
889c3e30 vs new, non-LTO -O2 CLI, taskset -c 2, load ~1.0-2.4:
- aurora6: 38.42 -> 17.42 s CPU = 2.21x, 0 diffs.
- aurora6x: 39.14 -> 17.16 s CPU = 2.28x, 0 diffs.

Verification: verify_ident55.py (echo_base master 889c3e30 vs new LTO
echo, 9 profiles x 5 inputs: alice29, trans, ptt5, source.txt,
enwik8_2m) 45/45 identical; aurora4/aurora5 enwik8 8 MiB and subset 0
diffs; aurora6/aurora6x 42-file portfolio 0 diffs; UBSAN (-O1 -g
-fsanitize=undefined -fno-sanitize-recover=all) 9 profiles x 5 inputs
enc+dec roundtrip + byte-identity vs LTO binary, 0 errors, 0 diffs;
valgrind 0 errors/0 leaks on alice29 aurora5 enc+dec and aurora6test
(2,765 allocs/frees); LTO ./echo 1,303,076 B (sha256 c950226e...;
13,348 B below zstd 1,316,424 B; +8,192 B vs master 451fc65c3
1,294,884 B), echo_text 1,319,460 B; make test RC=0 (961 ok lines, 0
failures; coder 400,000/0; ppm 0 failures; tests/test.py 2681 cases 0
fails; hdr_fuzz 7 passed; aurora6test ok); make tear-test 18 pass / 0
fail / 2,544 expect() calls; scorecard 16 wins / 0 losses / 1 tie
(binary size 1,303,076 vs 1,316,424 B; size all corpora 756,926 vs
1,045,843 B; target 285,378 vs 551,031; numeric 285,435 vs 588,193;
tiny messages 254 vs 337 B; tiny latency 10,677 vs 15,060 ms; peak
RSS speed 2,320 vs 3,532 KiB, size 11,620 vs 12,216 KiB; deps 4 vs 7;
determinism tie; incompressible 200,004 vs 200,019 B; segmented
163,476 vs 317,720 B; bulk enc/dec 5/5; model bytes win; feature
surface win; parallel 4T enc 259/91, dec 649/174 MB/s; load ~12-14).

## SPEC 102 integration verification and official B5 replay (2026-12-26)

Merged master c995e63c (PR #51 SPEC 95 encode speed + #50 SPEC 94
lzma2), fresh LTO build on the Pi 4B: ./echo 1,307,172 B (sha256
5ad3d204ee6d7671eb39abb142d51f71c9cbb9f2b236381ee72a3f0f54148d3f),
9,252 B below /usr/bin/zstd 1,316,424 B; ./echo_text 1,356,324 B
(sha256 2783c07f66e1d4104f94748adcce5b3d92f7c2517335a21c293ad29b8c98dbee).
`make test` RC=0 (676 s, 954 ok lines, 0 failures; tests/test.py 2681
cases 0 fails), `make tear-test` RC=0 (18 pass / 0 fail / 2,568
expect() calls, 18.47 s), scorecard 16 wins / 0 losses / 1 tie of 17
(binary size 1,307,172 vs 1,316,424 B; size all corpora 756,926 vs
1,045,843 B; target domain 285,378 vs 551,031 B; numeric 285,435 vs
588,193 B; tiny messages 254 vs 337 B; tiny latency 4,002 vs 7,409
ms; peak RSS speed 2,212 vs 3,444 KiB, size 11,768 vs 12,108 KiB;
deps 4 vs 7; determinism tie; incompressible 200,004 vs 200,019 B;
segmented 163,476 vs 317,720 B; bulk enc/dec 5/5; model bytes win;
feature surface win; parallel 4T enc 434/196, dec 1,111/378 MB/s; load
2.5-2.9).

Standard corpora (merged LTO binary, all roundtrip OK; same commands as
SPEC 75/96): Canterbury 404,790 vs 516,281 B (-21.60%, 11/11); Calgary
789,636 vs 920,934 B (-14.26%, 18/18); Silesia 46,362,103 vs 52,369,178
B (-11.47%, 11/12; nci +2.18%); enwik8 8 MB 2,082,697 vs 2,365,744 B
(-11.96%); enwik8 100 MB auto 22,670,476 vs 25,272,471 B (-10.30%).
Canterbury, Calgary and enwik8 8 MB were re-run on the c995e63c binary
and match SPEC 75/96 exactly; Silesia and enwik8 100 MB are unchanged
because `auto` is untouched (SPEC 94 added the opt-in
`lzma2`/`lzma2blk` with no auto trial; SPEC 95 is encoder-only and
byte-identical; SPEC 97 verified the auto path byte-identical on 244
profile/input comparisons, 0 diffs).

Official B5 budget replay (bench/bench_budget.py --mode decode --speed
cpu --budgets 1 2 5 10 50 200 600, full DEFAULT_ECHO portfolio incl.
lzma2 and lzma2blk; zstd 1.5.7 baseline and existing-profile Echo
baseline reused from the official cache; lzma2/lzma2blk measured on all
42 files with ab_min.py 5-rep min decode CPU, CPU 3/0, load 1.7-11.3;
the 19-file B=200 tier plus 8 extra thin-margin cells re-measured on
the merged binary with interleaved 50-rep min decode CPU, CPU 2, load
2.5-4.6, borderline cells 300-rep min at load 2.8-3.4; cache
/home/timmy/tmpbuild/echo56/replay/cache_official_c995.json, JSON
/home/timmy/tmpbuild/echo56/replay/replay_official_c995.json):
**246/294 = 83.7%** (B=1/2/5/10/50 all 42/42, B=200 36/42, B=600 0/42;
same win count as the 889c3e30 official replay; echo bytes lower at
B=1/2/5/10/50 and B=200: 50.52/50.52/51.70/52.40/54.54/66.94 MB vs
51.87/51.88/53.33/54.44/55.09/66.99 MB).

| B (MB/s) | echo MB | zstd MB | wins | echo served | zstd served | chosen (top) |
|---:|---:|---:|---:|---:|---:|---|
| 1 | 50.52 | 56.69 | 42/42 (100.0%) | 42/42 | 42/42 | cmfast2:23, cmfast:6, lzma2:5 |
| 2 | 50.52 | 56.69 | 42/42 (100.0%) | 42/42 | 42/42 | cmfast2:23, cmfast:8, lzma2:5 |
| 5 | 51.70 | 56.69 | 42/42 (100.0%) | 42/42 | 42/42 | cmfast2:13, lzma2:8, aurora3:5 |
| 10 | 52.40 | 56.69 | 42/42 (100.0%) | 42/42 | 42/42 | lzma2:17, aurora4:6, aurora3:5 |
| 50 | 54.54 | 58.34 | 42/42 (100.0%) | 42/42 | 42/42 | aurora4:12, lzma2:8, aurora3:7 |
| 200 | 66.94 | 69.33 | 36/42 (85.7%) | 40/42 | 38/42 | aurora3s27:8, zf5:65536:6, aurora6:5 |
| 600 | 115.04 | 0.00 | 0/42 (0.0%) | 25/42 | 0/42 | turbo:16, zf6:3, aurora6:2 |

lzma2 is chosen at B=1/2 on 5 files (enwik8_8m, mozilla, nci, samba,
sao), B=5 on 8 (+ooffice, x-ray, xml), B=10 on 17 (+book1, book2, news,
lcet10, plrabn12, dickens, mr, reymont, webster), B=50 on 8
(kennedy.xls, enwik8_8m, mr, nci, reymont, samba, webster, xml).
lzma2blk is never chosen (lzma2 single-stream is 14 B smaller on
single-block files and up to 345 KB smaller on multi-block files, and
decodes faster).  lzma2 cannot flip any B=200 cell: nci 1,435,061
@163.44 < 200 (aurora5 1,495,517 @295.25 chosen), obj2 67,036 @32.44 <
200, samba 3,801,621 @72.25 < 200.  B=200 wins include paper2
aurora3s27 27,525 B @204.99 (300-rep min, load 2.79), obj1 aurora6x
9,801 B @210.82, progp aurora3s27 10,426 B @240.87, sum aurora6bcj
11,074 B @234.60, paper4 aurora6x 5,294 B @214.29, geo zf5:65536
68,174 B @217.87, paper1 aurora3s46 17,541 B @226.22, fields.c
aurora6x 2,983 B @242.39, asyoulik aurora3s27 44,759 B @205.89,
webster zfca 10,973,769 B @227.47 (100-rep min, load 2.98), ooffice
zf5:65536 3,080,031 B @248.24, sao zf5:65536 5,297,936 B @230.24,
mozilla zf5:1048576 17,986,491 B @284.92.  Remaining 6 losses: obj2
(best eligible aurora3s 72,932 @225.61 vs zstd 70,213 @214.37), paper5,
grammar.lsp, xargs.1, dickens (zstd None), samba (aurora3f 4,830,376
@252.65 vs zstd 3,897,788 @218.01); winnable ceiling 246/294 = 83.7%
reached.

## Embedded / ESP32-S3 profiles (host-measured, SPEC 71)

`esp32/` builds the MCU profiles tiny/balanced/max/full from the same
sources and measures them on the Pi 4B (no ESP32 hardware; no ESP32 timing
claimed).  Refreshed 2026-12-23 on master 8414672c, explicit `max` runtime
profile, CPU time = CLOCK_PROCESS_CPUTIME_ID (`ECHO_CPU_TIME=1`), median of
two runs under load ~12; 12/12 roundtrip PASS:

| profile | tables/predictor | telemetry / tele2 / json (B) | encode CPU MB/s | vs full size |
|---|---:|---|---:|---|
| tiny | 0.78 MiB | 16,177 / 69,208 / 40,358 | 0.44–0.50 | +11.7 / +31.6 / +32.0 % |
| balanced | 1.68 MiB | 14,710 / 54,681 / 32,582 | 0.31–0.36 | +1.6 / +3.9 / +6.5 % |
| max | 3.20 MiB | 14,480 / 53,472 / 31,232 | 0.28–0.33 | +0.0 / +1.6 / +2.1 % |
| full | 22.83 MiB | 14,477 / 52,605 / 30,582 | 0.21–0.26 | baseline |

`balanced` keeps 93.5–98.4 % of full compression at 1/13.6 of the memory
and 1.42–1.51× the CPU speed; `full` does not fit 8 MiB PSRAM.  The new
codecs/profiles (neural/prism/fwdelta/zf5/elza64/aurora/Helix/BCJ) are
linked and reachable in the host MCU build but are not governed by the MCU
table macros; `auto` now picks them (telemetry 12,051 B on balanced), so
the MCU benchmark uses the explicit `max` profile.  Scaling arithmetic only:
balanced ~50–58 KB/s clock-only, 25–29 KB/s at 2× PSRAM/soft-mul penalty,
8–10 KB/s at 6×.  Details and commands: `esp32/RESULTS.md`, SPEC 71.

## Streaming fastrec2: profile 56 same-key residual transform (SPEC 99)

Opt-in profile 56 `fastrec2` adds a same-key residual transform to the
fastrec model set (32-slot cache keyed by fields 0/1; fields >= 2 map
digits to residual bytes 0x80..0x89 and back through a length-preserving
involution when the same-key previous line has a digit at that position).
Logs, json and text are byte-identical to profile 55; telemetry improves
at every size.  Harness (`bench/bench_stream.py --no-cli --harness
/home/timmy/tmpbuild/echo53/build2/bench_stream --classes logs telemetry
json text --sizes ... --counts ... --echo-codecs echo-fastrec
echo-fastrec2 --zstd-levels 19 --zstd-modes stream --chdr 3 --core 2`,
non-LTO -O3 -mcpu=native, load 1.6-5.0; wire bytes):

| size x count | echo-fastrec2 (logs / telemetry / json / text) | echo-fastrec | zstd -19 stream | fastrec2 vs zstd |
|---|---|---|---|---|
| 64 B x 1000 | 11,350 / 3,957 / 5,770 / 25,123 (0.1805) | 11,350 / 5,382 / 5,770 / 25,123 (0.1860) | 12,343 / 4,223 / 7,407 / 24,801 (0.1905) | **-5.3%** (telemetry -6.3%, was +27.4%) |
| 256 B x 1000 | 38,352 / 9,859 / 16,215 / 80,872 (0.1419) | 38,352 / 15,780 / 16,215 / 80,872 (0.1477) | 48,080 / 16,269 / 28,910 / 83,968 (0.1731) | **-18.0%** (telemetry -39.4%) |
| 1 KiB x 1000 | 145,157 / 33,412 / 57,020 / 295,503 (0.1297) | 145,157 / 56,387 / 57,020 / 295,503 (0.1353) | 190,593 / 64,698 / 114,503 / 313,779 (0.1669) | **-22.3%** (telemetry -48.4%) |
| 64 KiB x 20 | 170,598 / 40,819 / 70,513 / 370,841 (652,771) | 170,598 / 69,900 / 70,513 / 370,841 (681,852) | 243,468 / 82,752 / 146,242 / 398,667 (871,129) | **-25.1%** (telemetry -50.7%) |
| 1 MiB x 2 | 271,718 / 65,244 / 111,610 / 586,402 (1,034,974) | 271,718 / 111,400 / 111,610 / 586,402 (1,081,130) | 386,587 / 132,278 / 233,335 / 630,428 (1,382,628) | **-25.1%** (telemetry -50.7%) |

Telemetry vs fastrec: 64 B -26.5%, 256 B -37.5%, 1 KiB -40.7%, 64 KiB
-41.6%, 1 MiB -41.4%.  VmHWM within +-132 KiB of fastrec at every size
(64 B 4,220 / 2,612 / 3,320 / 5,332 KiB vs 4,208 / 2,620 / 3,292 /
5,296; 1 MiB 19,224 / 19,032 / 19,140 / 19,544 vs 19,244 / 19,144 /
19,140 / 19,544).  Decode per-message median (ms, fastrec2 vs fastrec):
64 B 0.176 / 0.154 / 0.160 / 0.193 vs 0.172 / 0.148 / 0.161 / 0.188;
256 B 0.686 / 0.608 / 0.636 / 0.745 vs 0.666 / 0.574 / 0.644 / 0.742;
1 KiB 6.635 / 6.360 / 6.510 / 7.480 vs 6.635 / 6.264 / 6.481 / 7.141;
1 MiB 2,345.6 / 2,053.1 / 2,190.2 / 2,642.3 vs 2,332.6 / 2,097.2 /
2,132.7 / 2,566.2 (load 3.1-5.0).  Cachegrind Ir on telemetry 64 B x
100: 74,093,610 vs 71,968,130 (+2.95% total; decode_byte +1.95%;
encode_byte +2.47%; push_byte +5.2%; new rec_slot_store 106,200).
Block container: `enc tele64k.bin out fastrec2` 2,359 B; random 100 KB
falls back to raw 100,004 B.  LTO ./echo 1,298,980 B on the merged head
(master 83a9a0b6e (SPEC 102) + fastrec2; 17,444 B below zstd 1,316,424 B;
+24,576 B vs master 212cc3e94 1,274,404 B).  Details: docs/SPEC.md item
99.

## Incompressible data (10 MiB urandom)

echo falls back to raw: 10,485,765 B at ~315 MB/s (zstd -1: 10,486,014 B).

## Honest summary

echo wins decisively on small/classic corpora, incompressible overhead,
memory at large inputs, and multithreaded throughput; it now beats
zstd --ultra -22 on 11 of 12 Silesia files (-11.5% aggregate; nci loses
+2.2%), every Calgary file (18/18, -14.3%) and on large text (enwik8
-10.3%, enwik9 ppmv2 -12.8%).  Peak RSS at the 400 KiB size profile is
now a win (11,484 vs 11,968 KiB in the latest scorecard; 11,572 vs 12,036 in
SPEC 49), and 512 B-16 KiB auto peak RSS is below zstd -19 with the
shipped PGO build (SPEC 62); the fresh LTO build is slightly above zstd
-19 at 512 B-16 KiB (SPEC 68), and the remaining measured RSS loss is
64 KiB (9,340 PGO / 9,364 LTO vs 3,916/3,788 KiB).

The predictor profiles decode 100x+ slower than zstd - the fast tier
(zfast/ZF4) is the zstd-class speed point, and the parallel containers
multiply it.  The `elza` coder (`elzai:KB`) is the high-ratio speed
point: zstd -19-class size at 24 MB/s single-thread (59 MB/s with 1 MB
blocks on 4 threads) - the ratio-optimal end that the CM/PPM profiles
could not reach.
