# Echo

[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
[![Language: C11](https://img.shields.io/badge/language-C11-blue.svg)](src)
[![Platforms](https://img.shields.io/badge/platforms-Linux%20%7C%20macOS%20%7C%20ESP32--S3-lightgrey.svg)](esp32)
[![Docs](https://img.shields.io/badge/docs-SPEC.md-informational.svg)](docs/SPEC.md)

Echo is a lossless compressor built around one idea: **both ends run the same
fixed-point predictor, so no model, dictionary or statistics are ever
transmitted - only the residual bits.** One predictor persists across every
message and stream of a session, which suits machine-generated traffic
(logs, telemetry, records, text) and makes streaming cheaper than stateless
formats: there is no model to re-learn or send per frame.

Around the predictor sit a family of codecs plus a session transport layer
(multi-stream framing, reorder buffering, loss repair, digests, SOCKS5 relay).

## At a glance

All numbers measured on a Raspberry Pi 4B (Cortex-A72, 4 cores), single
thread unless noted. Full tables and methodology are in
[docs/PERFORMANCE.md](docs/PERFORMANCE.md); every experiment, integrated or
rejected, is in [docs/SPEC.md](docs/SPEC.md).

- **Size vs zstd 1.5.7:** beats zstd's best point in aggregate on every
  standard corpus - Canterbury 11/11 (-21.6% aggregate), Calgary 18/18
  (-14.3%), Silesia 12/12 (-11.7% aggregate vs zstd --ultra -22; nci
  1,495,517 B = -5.3% via `auto` aurora5), enwik8 100 MB -10.3%, enwik9
  1 GB -12.8% with `ppmv2`.
- **Project scorecard:** 16 wins, 0 losses, 1 tie of 17 dimensions
  (`bench/bench_scorecard.py`).
- **Official B5 budget replay:** 246/294 = 83.7% of speed/ratio budget
  points won on the 42-file portfolio (B=1/2/5/10/50 all 42/42, B=200
  36/42, B=600 0/42; zstd serves 0/42 at B=600), measured on the merged
  LTO binary at c995e63c (SPEC 102).  Echo bytes 50.52/50.52/51.70/52.40/54.54/66.94 MB
  at B=1/2/5/10/50/200 (lzma2 chosen at B=1..50; win count unchanged at
  the 246/294 winnable ceiling).
- **Ratio at usable decode speed:** `elza64` (codec 4) is 2.4-2.8% smaller
  than zstd -19 on the gate files at 30-86 MB/s decode CPU-time (zstd -19:
  37-146 MB/s); `elzai` is zstd -19-class size at 24-26 MB/s single-thread.
- **Fast tier:** `zfast`/`zf4` are 3.2-7.1% smaller than zstd -1 across
  Canterbury+Calgary, Silesia and enwik8.
- **Parallel decode:** 1,005 MB/s on 4 threads (`pturbo`) vs 344 MB/s for
  zstd's single-threaded decoder; Helix v5 ZF4 sub-blocks scale 4.33x on 4
  threads at +0.34% vs `zfast`.
- **Machine data:** 10x-6,558x smaller than zstd -22 on regular-interval
  timestamps, fixed-size telemetry records and ramps (class-specific; 22
  workloads, [docs/HUNT.md](docs/HUNT.md)); the `fwdelta` profile (36) extends
  this to 64-bit/jittered lanes and 12/16-byte records (ts64_gaps 7,983 B =
  57.0x, ts64_1hz 74 B = 6,082x; PCM audio 517,769 B = 1.76x).
- **Structured records:** `prism` (profile 35) is a reversible columnar
  transform for CSV / key=value logs / JSONL coded by the NCI_SG backend:
  tele2 33,718 B vs 48,673 B `auto` (-30.7%) and 2.25x smaller than zstd -19;
  numeric.bin 46,912 B vs 71,738 (-34.6%) and 3.47x smaller than zstd -19;
  json -23.8%, logs -23.1%, csv -8.1%, telemetry -7.9% vs `auto`; decode
  1.8-12.2x faster than the old `auto` decode.

## Quick start

```sh
make                        # builds ./echo (and ./echo_text)
./echo enc file.txt file.echo
./echo dec file.echo file.txt
```

`auto` (the default) runs bounded trials and keeps the smallest profile for
the input; it falls back to raw when nothing beats the input. Explicit
profiles when you know what you want:

```sh
./echo enc in out max          # full 18-input context-mixing model
./echo enc in out ppmv2        # PPM v2: best text ratio, geometry scales with input
./echo enc in out neural       # text CM + nonlinear SSE stage: -3.2-3.5% vs text
./echo enc in out elzai:2048   # LZ+CM: zstd -19-class size, 24-26 MB/s single-thread decode
./echo enc in out elza64:1024  # decode-optimised elza (codec 4): +21-26% decode CPU-time for +7 B
./echo enc in out aurora        # LZ77 + context-modeled static Huffman (codec 5): zstd -19-class size at ~100 MB/s decode
./echo enc in out aurora:fast   # Aurora fast encode: 44.3 s wall median on 8 MB enwik8 at +0.48% size
./echo enc in out aurora3       # Aurora3 (profile 41): zstd -19-class size at >=50 MB/s decode (B=50 27/42 official replay; 31/42 idle-box)
./echo enc in out aurora3f      # Aurora3 fast-decode preset (profile 42): B=200 14/42 official replay (pic/ptt5/trans >=200 MB/s); gate not met
./echo enc in out aurora4       # Aurora4 (profile 45): closes the B=5/10/50 aurora3 ratio gaps on 8 files at >=50 MB/s decode (SPEC 77)
./echo enc in out aurora5       # Aurora5 (profile 47): closes the samba/xml/mozilla B5 ratio gaps (SPEC 82)
./echo enc in out aurora3s      # Aurora3 small-file high-ratio fast-decode preset (profile 44): fits zstd B=200 on all 15 target files; B=200 20/42 official replay (gate >=25/42 not met)
./echo enc in out aurora3s46    # Aurora3 small-file fast-decode preset with 100 B actual-size allowance and new 4-context literal table (profile 46): fits zstd B=200 on all 10 remaining targets; SPEC 85 byte-identical decoder speedups (Ir -3.0 to -6.1%, CLI 5-15% faster); B=200 25/42 on merged master (paper1 200.61 MB/s in an earlier reps-5 run = 26/42; gate >=30/42 not met)
./echo enc in out aurora3s16    # Aurora3 small-file preset forcing config 16 (4 literal contexts, raw_sel 2, 4 tables; profile 44 format): paper1 17,608 B (zstd B=200 17,618) at 196.89 MB/s replay / 207.7 MB/s interleaved min; progc 12,789 B (zstd 12,790) at 182.5 MB/s interleaved min (SPEC 89)
./echo enc in out aurora3s27    # Aurora3 small-file preset with raw_sel 27 learned-cmap literals and fused27 decoder (profile 48): paper2 27,525 B (zstd B=200 27,557) at 209.69 MB/s (300-rep min, load 2.7); progp 10,426 B (zstd 10,448) at 228.61 MB/s (100-rep min, load 2.5); merged-binary official B=200 replay 36/42 (SPEC 90/96)
./echo enc in out aurora6       # Aurora6 (profile 52): small-file LZ77 + static Huffman literals/sequences, DP parse; merged-binary B=200 36/42 official replay (SPEC 88/96; 5 flips: paper1, paper3, paper6, progc, cp.html)
./echo enc in out aurora6x      # Aurora6 extended (profile 53): selectable pair code/bitmap; paper4 5,294 B at 207.59 MB/s, fields.c 2,983 B at 218.63, obj1 9,801 B at 210.82 (interleaved 50-rep min); merged-binary B=200 36/42 official replay (SPEC 91/96)
./echo enc in out aurora6bcj    # Aurora6 + SPARC BCJ filter (filter id 7) on SPARC ELF executables; sum 11,074 B (zstd B=200 11,101) at 231.76 MB/s (50-rep min, load 3.8; SPEC 97: 227.62 at load ~6); merged-binary official B=200 replay 36/42 (SPEC 97/96)
./echo enc in out lzma2        # LZMA-class high-ratio codec (profile 54): LZ77 + DP parse + static rANS/adaptive range coding; enwik8 8 MB 2,274,864 B (-3.84% vs zstd -19), Silesia 49,462,622 B (-5.55% vs zstd --ultra -22) at 58.2 MB/s single-thread decode (SPEC 94)
./echo enc in out lzma2blk:16  # same codec in the v2 block container (default 16 MiB blocks, 2 threads for >=8 MiB blocks)
./echo enc in out elzaib:1024  # elza + executable (BCJ) filter
./echo enc in out zfast        # fast sequence + rANS tier
./echo enc in out zf5          # zstd -1-class LZ77 + static Huffman, >=200 MB/s in-process decode (profile 38)
./echo enc in out zf5:1048576  # same profile/format with a 1 MiB encoder match window (mozilla B=200)
./echo enc in out zf5:65536    # same profile/format with a 64 KiB encoder match window (geo B=200: 68,174 B)
./echo enc in out zf5bcj       # zf5 + VAX BCJ filter on detected executables (obj1: 9,397 B, 183.8 MB/s)
./echo enc in out zf5bcj2      # zf5 + VAX BCJ filter restricted to the a.out text segment (filter id 6; obj1 9,397 B, same stream as zf5bcj; SPEC 89)
./echo enc in out zf6          # ultra-fast LZ77 + token Huffman, 451-487 MB/s in-process decode (profile 39)
./echo enc in out zf7          # ultra-fast LZ77 + token Huffman, 700+ MB/s-class in-process decode (profile 51, SPEC 86)
./echo enc in out cmfast       # fast PPM + streak match/record/BCJ, 1.6-4.4 MB/s decode at zstd -19/-22-class size (profile 40)
./echo enc in out cmfast2      # faster CMFAST variant: 2.3-2.8x fewer decode Ir, 1.2-2.6x faster decode, same zstd-beating ratio (profile 43)
./echo enc in out fppm         # FPPM (profile 49, codec 9): fast PPM / LZ77+matched-literal codec; 5-15% better than zstd -19 on text at 1.4-6.5 MB/s, 12-62 MB/s on binary but +8-31% larger (SPEC 84, gate not met)
./echo enc in out fastrec      # FAST model set + record contexts (profile 55): 64 B streaming -2.4% vs zstd -19 stream; 0.21-0.25 MB/s decode on files (SPEC 92)
./echo enc in out fastrec2     # fastrec + same-key residual transform (profile 56): 64 B streaming -5.3% vs zstd -19 stream, telemetry 3,957 vs 4,223 B (-6.3%); logs/json/text identical to fastrec (SPEC 99)
./echo enc in out prism        # structured records: CSV / key=value log / JSONL transform
./echo enc in out helix:1024   # v5 block container: ZF4 sub-blocks, parallel decode
```

## Results vs zstd 1.5.7

### Size (best point per corpus)

| corpus | Echo | zstd 1.5.7 | result |
|---|---|---|---|
| Canterbury (11 files) | 404,790 B (`auto`) | 516,281 B (best point) | **-21.6%**, wins 11/11 |
| Calgary (18 files) | 789,636 B (`auto`) | best point per file | **-14.3%**, wins 18/18 |
| Silesia (12 files) | 46,243,550 B (`auto`) | 52,369,178 B (--ultra -22) | **-11.7%**, wins 12/12 (nci 1,495,517 B, -5.3% via `auto` aurora5; SPEC 100) |
| enwik8 (100 MB) | 22,670,476 B (`auto`) | 25,272,471 B (-22) | **-10.3%** |
| enwik8 (8 MB) | 2,082,697 B (`auto`) | 2,365,744 B (-22) | **-12.0%** |
| enwik9 (1 GB) | 186,371,543 B (`ppmv2`) | 213,721,214 B (-22) | **-12.8%** (recorded 2026-12-15; not re-run in SPEC 68/75) |
| enwik9 (1 GB) | 202,611,221 B (`long`) | 213,721,214 B (-22) | **-5.2%** (recorded 2026-12-15; not re-run in SPEC 68/75) |
| numeric sensor streams (5 files) | 285,435 B (`auto`) | 588,193 B (-19) | **-51.5%** |
| structured records (`prism`) | 33,718 / 46,912 B (tele2 / numeric.bin) | 75,792 / 162,713 B (-19) | **2.25x / 3.47x** smaller; -30.7% / -34.6% vs `auto` |
| project scorecard | 16 wins, 0 losses, 1 tie | | 17 dimensions |
| official B5 budget replay (42 files x 7 budgets) | 246/294 = 83.7% | | B=1/2/5/10/50 42/42, B=200 36/42, B=600 0/42; echo 50.52/50.52/51.70/52.40/54.54/66.94 MB (lzma2 at B=1..50) |

Calgary's 18/18 wins include obj1 (8,800 vs 9,832 B, -10.5%) via the
a.out VAX BCJ filter and obj2 (66,281 vs 70,217 B, -5.6%) via the bounded
`elzaf` auto trial (SPEC 60). The scorecard tie is determinism (both tools are
deterministic). The numeric row is the five-file scorecard total; the
scorecard was re-run 2026-12-23 ([docs/STATUS.md](docs/STATUS.md)). The
`prism` row is tele2.txt / numeric.bin; on the other four structured corpora
it is json 19,275 vs 25,303 B `auto` (-23.8%, 2.64x vs zstd -19), logs
71,729 vs 93,233 (-23.1%, 1.80x), csv 148,607 vs 161,662 (-8.1%, 1.82x),
telemetry 12,049 vs 13,083 (-7.9%, 2.00x).

Aurora (codec 5, `aurora`) is the fast high-ratio point: 8 MB enwik8
2,368,945 B (+0.13% vs zstd -19 2,365,824 B) at 11.96 Ir/byte, 105.4 MB/s
median CPU decode (range 91.7-108.4) on the shared Pi; text.txt 43,936 B
(-0.5% vs zstd -19 44,173 B) at 228-261 MB/s.  `aurora:fast` is the
encode-speed preset: 8 MB enwik8 2,380,221 B (+0.48% vs `aurora`, +0.61%
vs zstd -19) at 44.3 s wall median (51.1/37.5 s runs, load ~8-10; 33.28 s
CPU median vs 78.28 s for `aurora` on the same box) and 110.97 MB/s median
CPU decode (load ~8; unchanged); text.txt 44,006 B (+0.16%) at 0.916 s
CPU median (2.31x faster, load ~8-10).  Default `aurora` streams are
byte-identical (SPEC 65).

Aurora3 (profile 41, `aurora3`; block codec 8, `aurora3blk[:KB]`) is the
>=50 MB/s ratio point: LZ77 + context-modeled static Huffman literals +
rANS/Huffman command streams, with a compact header, sparse literal header,
two-level literal tables and warm-up streams.  On the SPEC 75 official
B=50 replay (all 42 files, including Silesia aurora3, after the decoder
fix) it wins 27/42 files (64.3%) vs baseline 7/42; Echo 58.30 MB vs zstd
58.34 MB (chosen aurora3:32, aurora:6, zfca:2, zf4:1, turbo:1).  Wins
are 26 aurora3 files (bib, book1, book2, news, obj2, paper1, paper3,
paper5, paper6, pic, progc, progl, trans, alice29.txt, asyoulik.txt,
cp.html, fields.c, kennedy.xls, lcet10.txt, plrabn12.txt, ptt5, sum,
xargs.1, enwik8_8m, osdb, sao) plus x-ray via `aurora`.  Four small
files (geo, paper2, paper4, grammar.lsp) have aurora3 sizes that beat
zstd B=50 but fell below 50 MB/s in the replay under load
(33.49/42.15/47.28/41.34 MB/s); direct idle-box min-of-7 measurements
give 72.93/77.25/84.09/55.54 MB/s, so at idle-box speeds B=50 is 31/42
and the full-portfolio replay would be 190/294 = 64.6% (official replay
186/294 = 63.3%).  Silesia aurora3 is now measured: sao wins, while
dickens, mr, ooffice, reymont and xml lose by size and
mozilla/nci/samba/webster are covered by `aurora` and lose.  SPEC 75
fixed two decoder correctness bugs found by the replay (previous-length
context bucket and 24-bit `src_off` truncation) with byte-identical
encoder output; all five previously failing Silesia files now roundtrip
and new `aurora3 long match` / `aurora3 far backref` tests pass.  Encode
is slower than `aurora:fast` (8 MB enwik8 25.0-27.2 s wall/CPU vs
12.83 s; paper5 0.593 s vs 0.0137 s), so the encode gate is not met; the
encode trade-off is recorded in SPEC 73.  No auto trial; existing codec
5 streams are byte-identical.

Aurora3f (profile 42, `aurora3f`) is the fast-decode preset of Aurora3
for the B=200 small-file target (SPEC 78): Huffman-only command streams
(`ru=0`), 9-bit literals, `raw_sel<=2 && ctx_fixed=1` configs, an 8-pen
token penalty list and 22 `fast_extra` + 19 small-file configs; it
reuses block codec 8's raw block format (no new codec id).  The decoder
optimizations are shared with profile 41 (profile 41 streams
byte-identical: paper1 17,507 B, fields.c 3,000 B, alice29 48,580 B,
trans 16,923 B).  Two decoder bugs found by the replay were fixed
(`cp_row` reset at a 960-token chunk boundary with `rep_flag` set, and
the command bit reader refill threshold 32 -> 40 bits because a
distance code plus extra bits can consume 39 bits; mozilla 51,220,480 B
now roundtrips at 113.3 MB/s CPU).  On the SPEC 78 official B=200
replay it wins 14/42 (baseline 11/42): +pic and ptt5 via `aurora3`
(38,316 B at 272.4/279.7 MB/s) and trans via `aurora3f` (16,961 B at
202.4 MB/s); the ratio gate is met on all 18 target files (aurora3f is
smaller than zstd's B=200 selection on every one) but the >=25/42
speed gate is NOT met: 15 remaining target files need 1.08-2.35x
decode speedups, and even warm in-process only ptt5 (383.5) and trans
(215.9) reach >=200 MB/s (progl 194.6 is just below).  All 42 files roundtrip
with aurora3f (42/42 ok, 47.49-372.71 MB/s CPU decode, median 128.97).
B=50 improves to 31/42 (baseline 27/42); B=1/5/10 are unchanged, and
B=2 is 38/42 vs baseline 41/42 due to cmfast decode-speed noise under
load (unchanged profile; direct re-measurements 2.02/2.29/1.89 MB/s).
No auto trial.

Aurora4 (profile 45, `aurora4`) is variant 1 of Aurora3 (SPEC 77): same
block codec 8 with raw block format version 1 (9-byte header), 64
literal contexts, raw_sel up to 31, nt up to 64, 37 new configs, deeper
bt parse, min-match-3 hash chain, DP literal-run length pricing,
variant distance buckets and a tiny-file fast path.  It closes the
0.5-6.5% aurora3 ratio gaps on 8 of the 11 files losing at B=5/10/50:
obj1 9,785 B (-43 vs zstd 9,828), progp 10,423 (-25), dickens 2,846,984
(-2,957), reymont 1,342,384 (-6,074), mr 3,046,912 (-60,232), ooffice
2,563,948 (-31,055), nci 1,602,822 (-62,162), webster 8,463,222
(-216,137); xml, samba and mozilla remain losses.  On the SPEC 77
official replay (merged master bbe00ad8 + aurora4, 21 profiles incl.
cmfast2, aurora3f and aurora4) it reaches B=5 41/42, B=10 40/42, B=50 38/42 (baseline 33/33/27),
overall 215/294 = 73.1%; all 8 target files decode
>=58.93 MB/s.  Encode is slower than aurora3 (1.5-2.4x on
obj1/progp/dickens/reymont/mr/ooffice, ~12x webster 163 s vs 13 s, ~40x
nci 121 s vs 3 s; absolute 1.7-163 s; tiny files 1.9-3.0 s vs 0.1 s).
Profile 41 streams are byte-identical; no auto trial.

Aurora3s (profile 44, `aurora3s`) is the small-file high-ratio
fast-decode preset of Aurora3 (SPEC 79): same block codec 8 raw block
format, 20 speed-first configs (`a3_small_cfgs`: nctx_log2 4/3/2,
raw_sel 2/1, ntables 16/8/4/2/1, ndctx=1, ctx_fixed=1, shared_bm=1,
lit_bits_sel=0, lenctx=0, runctx=0, fine=0), a 32 B allowance over the
minimum estimated size for files < 64 KiB and 64 + min_est/50 (2%)
above, single candidate with a rank check, reparse rpens {8,16,24}.
Decoder optimizations shared with profiles 41/42/45 (opt20:
`huff_codes_tused`, `fill16`, 4-byte `hbr_refill`, pointer `copy_match`
fast path, `lit_mode` 1/2, `pad_lit`, shared zero table, tick removal,
`a3_cmd_loop_huff_nd1`, warm streams 5/6).  Profile 41/42 streams are
byte-identical; two decoder correctness bugs found by the replay were
fixed (unrolled literal table fill for code lengths 6/7/8 wrote past
the table when size < 512 on lit_bits=11 profile 41 streams; `lit_mode`
1 assumed ctx_fixed=1 and misdecoded profile 41 progl with
raw_sel=2/ctx_fixed=0).  Profile 44 fits zstd's B=200 selection on all
15 target files (fields.c 2,988 vs 3,015; paper4 5,297 vs 5,520; cp.html
7,626 vs 7,713; paper1 17,473 vs 17,618; paper6 12,674 vs 12,728; progc
12,724 vs 12,790; progl 15,117 vs 15,150; paper3 17,158 vs 17,183; bib
30,726 vs 31,924; geo 62,304 vs 68,426; alice29 49,197 vs 49,211;
asyoulik 45,009 vs 45,137; news 123,279 vs 127,737; lcet10 124,232 vs
127,497; kennedy 88,591 vs 106,588).  On the SPEC 79 official B=200
replay it wins 20/42 (baseline 14/42): +6 wins bib, news, progl,
kennedy, lcet10 via `aurora3s` and nci via `aurora4`; the >=25/42 gate
is NOT met: 5 of the 15 target files flip to wins (progl 235.7, kennedy
256.1, lcet10 240.4, news 205.5, bib 201.2 MB/s), the remaining 10 need
1.02-2.00x decode speedups (alice29 1.02x at 195.7, asyoulik 1.13x,
paper1 1.19x, paper3 1.30x, paper6 1.31x, progc 1.32x, cp.html 1.43x,
geo 1.56x, fields.c 1.72x, paper4 2.00x).  All 42 files roundtrip
(42/42 ok, 55.54-524.51 MB/s CPU decode, median 177.11; encode
0.02-15.01 MB/s, median 0.11).  Overall replay 222/294 = 75.5%
(baseline 190/294 = 64.6%; B=50 39/42, B=1/2/5 41/42, B=10 40/42,
B=600 0/42).  No auto trial.

Aurora3s46 (profile 46, `aurora3s46`) is the B=200 small-file
follow-up (SPEC 81): same block codec 8 raw block format, 21 configs =
the 20 profile-44 configs plus a new config 20 with raw_sel=22, a new
4-context literal table `(prev >> 5) & 3` (lit_mode=3), iters=5 for
n <= 1 MB, and actual-size selection with a 100 B allowance over
min_act in speed order `a3_small46_order` (reparse rpens {8,16,24}).
The decoder adds `a3_cmd_loop_huff_nd1_fused3` (256/512-entry super
table, aarch64 `bfi` literal index, COPY16 ldp/stp, 4-literal
EXEC_LITS) and `a3_cmd_loop_huff_nd1_fused2` for the other nd1
streams (15-28% faster than the old nd1 loop on text files in
interleaved A/B).  Profile 44/41/42 encoder output is byte-identical
(all 29 calgary+canterbury profile 44 sizes match the baseline cache,
0 diffs).  Profile 46 fits zstd's B=200 selection on all 10 remaining
target files (paper3 17,173 vs 17,183; paper6 12,704 vs 12,728; progc
12,737 vs 12,790; paper1 17,541 vs 17,618; cp.html 7,621 vs 7,713;
fields.c 2,980 vs 3,015; paper4 5,285 vs 5,520; alice29 49,057 vs
49,211; asyoulik 44,908 vs 45,137; geo 62,304 vs 68,426).  On the
final LTO binary the official B=200 replay is 22/42 wins (baseline
20/42; +2 flips: alice29 49,057 B at 220.10 MB/s via aurora3s46 and
asyoulik 45,009 B at 208.28 MB/s via aurora3s; paper1 17,541 B at
199.85 MB/s is 0.075% below the gate and measured 210.12 MB/s with
the non-LTO binary).  The >=25/42 gate is NOT met: the 8 remaining
target files need 1.00-2.24x decode speedups (paper1 1.00x, progc
1.03x, paper3 1.15x, paper6 1.26x, cp.html 1.35x, geo 1.60x, paper4
2.03x, fields.c 2.24x).  The non-LTO binary (983,604 B) measured
23/42 at B=200; the LTO binary (1,249,820 B, 66,604 B below zstd) is
5-10% slower on small-file decode in interleaved A/B (code
layout/icache).  Decode cost 8.98-14.65 Ir/byte on the 10 targets;
VmHWM decode 2,272-2,528 KiB (zstd -19 decode 2,380-2,424 KiB),
encode 18,536-28,160 KiB.  SPEC 85 adds byte-identical decoder
speedups shared by profiles 41/42/44/45/46/47 (Ir -3.0 to -6.1%, CLI
CPU time 5-15% faster; official B=200 replay 25/42 on merged master
81314fe7, paper1 200.61 MB/s in an earlier reps-5 run = 26/42; gate
>=30/42 not met).  No auto trial.

Aurora3s27 (profile 48, `aurora3s27`) is the B=200 ratio-gap closer
(SPEC 90): same block codec 8 raw block format, raw_sel 27 (learned
cmap over the 256 raw byte values) with 16 or 8 literal tables, ntry =
nvalid, parse iters=5, nice=256, depth=48 for n <= 1 MiB, reparse rpens
{8,16,24}.  The decoder adds `a3_cmd_loop_huff_nd1_fused27` (lit_ptr[256]
pointer table, 512/256-entry super table, 4-literal EXEC_LITS, COPY16
ldp/stp with bounds checks, aarch64 asm fast path), `a3_fill16pat` /
`a3_fill_stride` table-build helpers, and COPY16 bounds checks in
fused/fused2/fused3.  Sizes: paper2 27,525 B (zstd B=200 27,557, -32 B),
progp 10,426 B (zstd 10,448, -22 B), paper1 17,405 B, progc 12,741 B,
paper3 16,977 B, obj2 71,598 B (zstd 70,213, +1,385 B), sum 11,209 B
(zstd 11,101, +108 B).  Decode (CPU 2, LTO; merged-head best-of-runs
under box load 4-9, 50-rep min; quiet-box 7-rep min on the pre-fix
binary in parentheses): paper2 196.18 MB/s (quiet 207.57), progp 212.78
(quiet 243.25), paper1 163.6 (quiet 187.19), progc 155.3 (quiet
167.84), obj2 179.8 (quiet 195.88), sum 136.6 (quiet 152.96).  On the
merged-head LTO binary (origin/master 5ccf2e3f + SPEC 90) the official
B=200 replay is 34/42 wins measured under load (master baseline 33/42
via cache_a6_merged; +progp aurora3s27 10,426 B @212.8 MB/s), with
paper2 aurora3s27 27,525 B @196.2 MB/s under load (quiet-box 207.57;
150-rep min 204.99 under load 9.2) = 35/42 when paper2 clears 200 MB/s
on a quiet box; paper1/progc/paper3/paper6/cp.html win via aurora6
(255-289 MB/s) and fields.c/paper4/obj1 via aurora6x (207-223 MB/s).
The >=29/42 gate is met and 2 of the 4 targets (paper2, progp) flip.
obj2 and sum remain losses (ratio gaps +1,385 B and +108 B).  Existing
profiles/tokens keep byte-identical streams (49 streams = 7 targets x 7
profiles, IDENT_FAIL=0); no auto trial.

ZF5 (profile 38, `zf5`; block codec 6, `zf5blk[:KB]`) is the zstd -1-class
speed point: 42-file portfolio 70,438,495 B aggregate (-10.3% vs zstd -1
78,523,202 B; 39/42 files smaller) at 256.2 MB/s aggregate in-process
decode (shipped decoder, SPEC 69: min of 3 reps per file, pinned core 3,
load 13.06; 30/42 files >=200 MB/s; SPEC 66's 233.9 MB/s was at load ~7
with the pre-SPEC-69 decoder), 30/42 files >=200 MB/s; enwik8 223.7,
x-ray 183.6, sao 188.5, webster 206.4, mozilla 282.0, nci 383.6, samba
331.3, xml 542.2 MB/s; 10.09 Ir/byte decode-only on enwik8 (was 10.39;
old binary 89.84M Ir).  B=200 replay with the in-process speeds: 9/42
wins (book1, book2, plrabn12, enwik8_8m, mr, ooffice, osdb, reymont,
webster), 33/42 served vs zstd 38/42 (96/294 = 32.7% at load ~7; at load
13 the 9 targets are 7/9 >=200 -> 94/294).  Official CLI decode-CPU
replay (SPEC 69): 87/294 (0/42 B=200 wins) -> 92-94/294 (5-7/42 B=200
wins; best 94/294 at load ~10, 92/294 at load 12.4); the >=96/294
official gate was not reached in a single run under shared-box load (the
5 borderline files moved 163-202 MB/s), but the decoder is a verified
strict improvement (Ir -2.9%, official replay +5-7 points, no size
change) and shipped in profile 38 / codec 6 (SPEC 69).

SPEC 83 small-file decode speedups (byte-identical streams; encoder
output cmp-identical to master 21d7f987 on fields.c, grammar.lsp, obj1,
geo, sum for zf5, zf5:1048576, aurora5, aurora3s46): NEON 16-byte
table fills and joint-length zero-skip, unrolled 4-symbol literal
decode, chunked overlapping-match copy, a 3,556-byte embedded warm
stream (raw 16,270, 882 sequences, 1,296 literals), an 8-byte SWAR VAX
BCJ scan (obj1 bcj_decode 52.37 -> 14.3-17.0 us), and CLI decode
warmups (ZF5 cache-touch for inlen <= 262144, bcj_warm before dc0).
Decode-only Ir vs master: geo -14.9%, sum -13.2%, progc -11.1%, paper6
-11.0%, paper3 -9.1%, cp.html -17.0%, obj1 -19.5%, fields.c -24.5%.
Final LTO CLI decode CPU (min of 15, load ~7): geo 209.0 MB/s (zf5),
zf5:65536 207.3, zf5:1048576 206.0; sum 242.0; progc 233.0; paper6
236.7; paper3 227.0; cp.html 229.9; obj1 zf5 195.5, zf5bcj 183.8;
fields.c 171.5.  The brief's claim that zf5 already beats zstd's B=200
size on the 8 small files compared zf5 with zstd -1: zf5 is 0.68-17.3%
larger than zstd's B=200 selection on all 8.  Two zf5-class flips
exist: geo via `zf5:65536` (68,174 B vs zstd -5 68,426 B, 207-212
MB/s; `zf5:1048576` 68,183 B also fits) and obj1 via `zf5bcj` (9,397 B
vs zstd -19 9,829 B, ratio met but 183.8 MB/s < 200 MB/s, not
flipped).  Official B=200 replay (final LTO binary, 27 profiles incl.
zf5:65536/zf5bcj, cache_p83 derived from cache_p82, zf5-family
remeasured across 42 files, geo/obj1 re-measured reps 5 on load
3.5-3.8): 25/42 wins (baseline 24/42; +1 flip calgary/geo, no losses);
the >=30/42 gate is not met because the other 6 targets (sum, progc,
paper6, paper3, cp.html, fields.c) need a zstd -19/-22-class ratio
codec at >=200 MB/s (aurora3s46 is ECHO-39's track).  Final LTO ./echo
1,298,964 B (17,460 B below zstd 1,316,424 B); scorecard 16 wins / 0
losses / 1 tie of 17.

SPEC 85 Aurora3 decoder speedups (byte-identical streams; encoder
output sha256-identical to master 81314fe7 on 40 streams = 8 targets x
aurora3/aurora3f/aurora3s/aurora3s46/aurora4): removed 6 unconditional
memsets in `decompress_block_impl` (sparse-length tables are fully
written; rANS frequency tables only memset when `ru & 1/2/4`), removed
4 dead `dist_de` memsets, repacked `dist_de` to `mask | base<<32 |
eb<<56`, branchless `r3_dec_bin`, new `hbr_get_sym` helper for the
sparse literal-length/table loops, hoisted `SET_TAB_NZ` locals, shared
`a3_build_super_tab`, hoisted LREFILL `lend8`/`lend128` in `a3_lit_run`
and fused/fused3/fused2 (not `a3_exec_chunk`: +1,838 Ir on geo), 6x
literal unroll in `a3_exec_chunk` `EXEC_LOOP_BD`, removed `volatile`
from the aarch64 `bfi` asm in fused3 `LIT_D`, `litbuf` padding 2048 ->
256.  Decode Ir vs master: fields.c -4.2%, paper4 -4.2%, cp.html
-3.2%, progc -3.0%, paper6 -3.1%, paper3 -3.5%, paper1 -3.1%, geo
-6.1%; Bcm -0.1% to -3.7%.  CLI CPU time A/B (final LTO base vs opt9,
interleaved, CPU 1, 10 reps, load ~5-7): min ratios 0.806-0.981,
median ratios 0.868-0.977 (opt9 5-15% faster).  Official B=200 replay
on the merged LTO binary (cache_p85 derived from cache_p83, CPU 2,
reps 5, load ~5-7): 25/42 wins (baseline cache_p83 25/42; no new flips
in this loaded run; an earlier reps-5 run on the old-master binary
under load 2-4 measured paper1 aurora3s46 200.61 MB/s = 17,541 B <
zstd 17,618 B, which would be 26/42 on the new-master cache; the A/B
ratios applied to the quiet-box cache_p83 numbers predict paper1 ~230
and progc ~223 MB/s = 26-27/42).  The >=30/42 gate is NOT met: the
remaining targets need 1.09-2.14x (paper3 1.09x at 183.17 MB/s, paper6
1.34x, cp.html 1.45x, geo 1.67x, fields.c 2.03x, paper4 2.14x); even
warm, fields.c 179.5, paper4 162.6 and geo 131.6 MB/s are below 200.
The existing warm streams execute only nd1/huff paths (zero Ir in
fused/fused2/fused3); a proper fused3 prewarm gave 0-8% on some files
and was not adopted.  Final LTO ./echo 1,294,868 B (21,556 B below
zstd 1,316,424 B; 4,096 B smaller than master 81314fe7's 1,298,964 B);
scorecard 16 wins / 0 losses / 1 tie of 17.

SPEC 88 Aurora6 (profile 52 `aurora6`, block codec 11 `aurora6blk[:KB]`,
separate object `src/aurora6.c`): new opt-in small-file codec at
>=200 MB/s decode and zstd -19-class ratio.  LZ77 + static Huffman
literals (1-2 backward streams, 13 literal context modes) and sequences
(separate LL/ML/OF tables, 2 reps, 4 sequence mappings), optimal DP
parse with fractional prices (6 parse variants, 13 literal modes, 4
sequence mappings; picks the smallest actual encoded size; >128 KiB
fast path, >1 MiB raw fallback), 3 embedded warm streams decoded twice
before the timed decode.  Official B=200 replay on the merged-head LTO
binary: **30/42 wins** (baseline 25/42; 5 flips: paper1 17,555 B at
251.95 MB/s, paper3 17,175 B at 230.33, paper6 12,703 B at 233.77,
progc 12,748 B at 250.70, cp.html 7,672 B at 258.98; zstd B=200 17,618
/ 17,183 / 12,728 / 12,790 / 7,713 B; measured while a sibling LTO
build was active, so conservative; the pre-merge quiet-box run measured
258.06 / 225.85 / 235.22 / 252.30 / 258.98 MB/s).  fields.c 2,992 B at
161.59 MB/s (zstd 3,015 B; 195.61 pre-merge) and paper4 5,298 B at
174.82 MB/s (zstd 5,520 B; 179.54 pre-merge) are below 200 and remain
losses; paper2/progp/obj1/obj2/sum lose on size; samba >1 MiB falls
back to raw.  Decode Ir (cachegrind, excluding a6_init): fields.c
104,389 (was 128,328), paper3 545,477 (was 660,026).  Final LTO ./echo
1,188,380 B (128,044 B below zstd 1,316,424 B; 122,880 B smaller than
master 8923f1f6's 1,311,260 B); aurora6.o is -O2 -fno-unroll-loops
-fno-lto (the LTO link's -O3/unrolling was 10-15% slower on the decode
loops), paid for by compiling the CM predictors with -Os
-fno-unroll-loops (CM streams byte-identical).  Thread safety:
a6_init() acquire/release atomics + constructor, _Thread_local
g_a6_error (parallel blk_worker decode safe); hardening: a6_slow_seq
uint64 litpos+ll check, a6_seq_tab_init rejects base >= 2^23.
Verification: LTO and non-LTO make test RC=0 (891 ok lines, 0
failures); make tear-test 18/18 (2,582 expect); UBSAN clean; valgrind
0 errors; existing profiles byte-identical vs master 8923f1f6 (208
comparisons, 0 diffs) and aurora6 streams byte-identical vs pre-merge
LTO (12 targets); scorecard 16 wins / 0 losses / 1 tie of 17.

SPEC 89 B=200 near-miss flips (opt-in presets/tokens + byte-identical
decoder speedups; existing profiles/tokens byte-identical, 42 streams =
6 targets x 7 profiles IDENT_FAIL=0): `aurora3s16` token (profile 44,
encoder preset only, master binary decodes the streams; forces small
config 16 = 4 literal contexts, raw_sel 2, 4 tables) gives paper1
17,608 B (zstd B=200 17,618, -10 B) at 196.89 MB/s in the official
replay (1.6% short of 200 under load ~9-10; interleaved 15-rep A/B min
256 us = 207.7 MB/s vs aurora3s46 min 274 us = 193.3 MB/s, 6.6% faster
min) and progc 12,789 B (zstd 12,790, -1 B) at 182.5 MB/s interleaved
min (replay 134.73 on a load spike); `zf5bcj2` token + BCJ filter id 6
(VAX a.out filter restricted to the text segment; obj1 9,397 B,
byte-identical to zf5bcj, avoids scanning data/bss for 0xEF); zf5
table build (`zf5_fill_u16` do-while + `zf5_nz16` NEON nonzero mask in
`huff_dec_init_rev`/`huff_dec_init_joint`; obj1 zf5-only cachegrind
548,728 Ir / 7,612 Bcm -> 540,237 Ir / 7,021 Bcm, -1.55% Ir / -7.8%
Bcm); super_tab threshold 16384 -> 4096 (byte-identical; paper1 Bcm
-239, progc -260).  Official B=200 replay on the merged LTO binary:
25/42 (baseline cache_p85 25/42; no new flips in the loaded run;
interleaved min predicts paper1 flips on a quiet box = 26/42) vs
>=30/42 gate NOT met.  Remaining targets: progc needs 1.10x; obj1
1.14x; paper2 needs -152 B and 1.01x; progp needs -48 B; obj2 needs
-2,719 B or 1.83x; sum needs -1,920 B or 1.74x.  Rejected: split and
byte-split literal tables (paper2 1.064x/progp 1.085x slower; +36k Ir
on paper1 cfg16), new small-profile configs 40-49 (paper2 best 27,694
= 137 B over zstd; progp best 10,497 = 49 B over), parse sweeps
(paper2 114 B over, progp 12 B over), -O3 -fno-unroll-loops for
aurora3.c (no speed win, object +38%).  Merged head (branch spec89-b200-near-miss, commit 66e55cb4, merged
origin/master 3341f036 = SPEC 84 fppm + SPEC 87 esp32): final LTO ./echo
1,315,356 B (1,068 B below zstd 1,316,424 B; master 3341f036 1,311,252 B;
code segment ends at 0x13fff8, 8 B below the 0x140000 4 KiB boundary);
scorecard 16 wins / 0 losses / 1 tie of 17; LTO and non-LTO make test
RC=0 (763 ok lines); tear-test 18/18 (2,579 expect); UBSAN clean;
valgrind 0 errors.

SPEC 91 Aurora6 decode speed + ratio (profile 53 `aurora6x`, block
codec 11 reused; byte-identical decoder speedups for profile 52):
extended header (flags bit 7 + litflags byte: bm_mode 0/1/2 = 16-byte
bitmap / 32-byte bitmap / all-256 no bitmap, pair_var 0/1/2 =
profile-52 / obj1-opt / text-opt pair code; bits 4-7 rejected) plus
table-init, 6-stream warmup (`aurora6_warm_bufs`), singleML==0 fix,
64-bit sequence fast path, left-aligned A6BRH header reader,
interleaved 2-stream literal loops (noinline), offset-table -2 fold
and memcpy table fills.  Sizes (CLI): fields.c 2,983 B (p52 2,992),
paper4 5,294 B (5,298), obj1 9,801 B (9,852).  Decode Ir (excluding
a6_init/a6_codes): fields.c 125,205 -> 98,743 (-21.1%), paper4
186,701 -> 153,223 (-17.9%), obj1 302,093 -> 245,874 (-18.6%).
Official B=200 replay on the merged-head LTO binary: **33/42 wins**
(baseline 30/42; 3 flips: paper4 5,294 B at 201.30 MB/s vs zstd 5,520
B at 200.12, fields.c 2,983 B at 232.29 vs 3,015 B at 217.52, obj1
9,801 B at 206.77 vs 9,829 B at 200.28; paper4's margin is thin and
the box was loaded, so even a noise loss leaves 32/42 with fields.c
and obj1 flipped).  Profile 52 encoder byte-identical vs master
22871f7b (26 files x calgary/canterbury/tests/data, 0 diffs); old
aurora6 streams decode unchanged; no auto trial.  Final LTO ./echo
1,200,668 B (115,756 B below zstd 1,316,424 B; +8,192 B vs master
1,192,476 B); scorecard 16 wins / 0 losses / 1 tie of 17; LTO make
test RC=0 (925 ok lines, tests/test.py 2681 cases 0 fails); tear-test
18/18 (2,547 expect); UBSAN clean; valgrind 0 errors.

ZF6 (profile 39, `zf6`; block codec 7, `zf6blk[:KB]`) is the ultra-fast
opt-in point: 42-file portfolio 76,367,733 B aggregate (-2.75% vs zstd -1
78,523,202 B; 16/42 files smaller) at 451.3 MB/s aggregate in-process
decode (shipped decoder, min of 5-7 reps per file, pinned core 2/3,
load 7.8-10.6; four runs 435.3/486.8/399.6/467.3 MB/s, 2-5/42 files
>=600 MB/s, 41/42 >=200), 2.1x zf5 decode; enwik8 3,297,343 B at
452-467 MB/s; 4.61 Ir/byte decode-only on enwik8_8m (3.27 on mozilla).
Same-method zstd -1 on the same box: 257.9-342.4 MB/s (median 271.5;
B5 cache 264.4 MB/s, 0/42 >=600), so ZF6 is 1.27-1.80x zstd -1 decode
at 2.15 MB smaller.  The absolute >=600 MB/s gate is not met under the
shared-box load; ZF6 ships as an explicit profile (no auto trial, auto
outputs unchanged).  B5 replay: official CLI decode-CPU replay with
zf5+zf6 gives 91/294 = 31.0% (B=200 4/42 wins: book1, mr, reymont,
webster; B=600 0/42); in-process replay gives 98/294 = 33.3% (B=200
11/42 wins incl. sao and x-ray; B=600 0/42 wins, Echo serves 4/42 vs
zstd 0/42).

ZF7 (profile 51, `zf7`; block codec 10, `zf7blk[:KB]`) is the ultra-fast
opt-in point: 42-file portfolio 76,367,639 B aggregate (-94 B vs zf6
76,367,733 B; every file 1-4 B smaller) at 710.1 MB/s aggregate
in-process decode at load 3.6 (shipped LTO decoder, min of 5-7 reps per
file, pinned core 0, interleaved A/B vs the zf6 baseline 600.1 MB/s at
the same load: min ratio 0.845, median 0.857 = 14-15.5% faster; earlier
runs at load 5.0-6.2: 665.1-692.7 MB/s), 2.8x zf5 decode; enwik8_8m
3,297,339 B at 662-663 MB/s; 3.38 Ir/byte on enwik8_8m (LTO CLI decode
incl. startup).  ZF7 is an explicit opt-in profile (no auto trial, auto
outputs unchanged, existing profiles/streams byte-identical).

LZMA2 (profile 54, `lzma2`; block codec 12, `lzma2blk[:KB]`) is the
LZMA-class high-ratio opt-in point: LZ77 with a BT4 match finder, 4 rep
distances, a price-metered DP optimal parse, static rANS clustered
literal tables and per-stream-group static rANS or adaptive binary range
coding (LZMA-style 11-bit probabilities) chosen by actual encoded size.
Sizes (CLI, exact roundtrip): enwik8 8 MB 2,274,878 B via `lzma2blk`
(2,274,864 B single-stream) = -3.84% vs zstd -19 2,365,825 B; Silesia
49,462,622 B = -5.55% vs zstd --ultra -22 52,369,178 B (xz -9
48,795,576 B, +1.37%; per file: dickens 2,795,641; mozilla 13,832,007;
mr 2,772,696; nci 1,506,048; ooffice 2,436,067; osdb 2,784,870;
reymont 1,296,643; samba 3,871,197; sao 4,524,183; webster 8,572,950;
x-ray 4,630,949; xml 439,371).  Single-thread decode (in-memory, pinned
core 3, best of 3-5, quiet box load ~1.2-2.2): enwik8_8m 62.2 MB/s
(187.5M Ir = 22.4 Ir/byte), Silesia aggregate 58.2 MB/s (per file
24.1-233.8 MB/s; CLI wall incl. I/O and output prefault 43.0 MB/s on
enwik8_8m, 52.6 MB/s dickens, 92.2 MB/s xml; under load ~6-7: 54.5
MB/s enwik8_8m, 51.8 MB/s Silesia aggregate).  Decoder speedups are
bitstream-identical (specialized decode
loops, unrolled trees, state-transition tables, `optimize("O3")` on
`lzma2_decode` only).  No auto trial; existing profiles byte-identical
(155 comparisons vs master ac8be92d, 0 diffs).  SPEC 94.

CMFAST (profile 40, `cmfast`) is the fast CM/PPM opt-in point: a range
coder with 2-way inline-pair hashed PPM contexts, update exclusion,
dense order-0/1 counts, a streak match model, record/column contexts and
BCJ filtering with a CRC32 payload.  It decodes at 1.22-4.04 MB/s CPU
(median 2.19 on the 20 counted files; CLI decode-CPU method, final LTO
binary, full-run load ~4) and beats zstd's B=1..10 selection on 20/22
baseline losing files by size and 20/22 at >=1 MB/s (all except mozilla
and samba; x-ray 4,117,310 vs 5,129,823 B decodes 1.22 MB/s).  B5
replay with cmfast added: B=1 40/42 wins (baseline 20), B=2 32/42
(baseline 20; 35/42 in a quieter run at load ~1.3), B=5/10 20/42
(cmfast not eligible >=5 MB/s), B=50 7/42, B=200 5/42, B=600 0/42;
overall 124/294 = 42.2% vs baseline 92/294 = 31.3% (+31 points).
cmfast aggregate 57,073,555 B vs zstd B=1 selection 56,694,479 B
(+0.67%; opt-in ratio profile for the losing files, no auto trial,
existing profiles/streams byte-identical).  Silesia zstd --ultra -22
measured on 7 target files: cmfast beats all 7 (dickens -10.56%, mr
-22.96%, nci -0.48%, ooffice -4.88%, reymont -6.17%, webster -3.80%,
xml -3.87%).  VmHWM enwik8_8m 19,784/13,928 KiB enc/dec, nci
102,760/102,744; 654 Ir/byte decode on a 1 MiB enwik8 slice (SPEC 72).

CMFAST2 (profile 43, `cmfast2`) is the faster CMFAST variant: same
LZMA-style range coder and payload layout, but a lighter model (sorted
symbol lists with a 256-bit bitmap header and O(1) popcount rank, 4
inline symbols per 16-byte slot, direct-mapped order-2 table, update
exclusion at every order, fixed-shift escape adaptation, deferred
exclusion accumulators, per-mode decoder loops with compile-time context
lists and a shared order-1/order-0/fallback path, 4-wide NEON scan on
aarch64).  Decode Ir falls 2.27-2.81x (obj1 943 -> 416, progp 720 ->
274, enwik8_1m 663 -> 251, dickens 634 -> 225, ooffice 971 -> 419
Ir/byte) and CLI decode CPU is 1.21-2.61x faster than cmfast on the
eight B=5/B=10 target files (obj1 1.21x, progp 1.88x, dickens 1.56x,
nci 2.61x, ooffice 1.45x, reymont 1.96x, webster 1.75x, xml 2.08x;
interleaved, pinned core 0, load ~7-10).  All eight target files beat
zstd -19/-22 by size (full CLI sizes: obj1 8,544 vs 9,829 B, progp
10,074 vs 10,450, dickens 2,558,689 vs 2,849,941, nci 1,570,287 vs
1,664,984, ooffice 2,385,710 vs 2,595,003, reymont 1,262,291 vs
1,348,458, webster 8,157,151 vs 8,679,359, xml 446,564 vs 452,941).
Official B5 replay on merged master 295d5e7b: 197/294 = 67.0% (was
186/294 = 63.3%); B=5 37/42 (88.1%, was 33/42: cmfast2 flips nci,
reymont, webster, xml and lcet10.txt), B=10 34/42 (81.0%, was 33/42:
nci is a B=10 win via cmfast2 at 10.77 MB/s; reymont 8.32, webster
5.08 and xml 5.70 stay below 10 MB/s).  VmHWM decode: obj1 3.0 vs 1.8 MiB, ooffice 15.2 vs
11.4, webster 52.0 vs 50.8, nci 72.9 vs 100.4 (cmfast2 record mode is
27 MiB leaner).  Existing profiles and streams are byte-identical;
cmfast (profile 40) is unchanged.  Binary size: echo 1,221,148 B vs zstd
1,316,424 B (95,276 B below zstd, 24,560 B below master 295d5e7b's
1,245,708 B; `-Wl,-z,max-page-size=0x1000` plus `-Os` on 13 non-hot
objects, cmfast2 itself stays at -O3; SPEC 76).

### Speed

| dimension | Echo | zstd 1.5.7 |
|---|---|---|
| fast tier size vs zstd -1 | **3.2% smaller** (Canterbury+Calgary, wins 24/29), **4.1%** (Silesia, wins 11/12), **7.1%** (enwik8 96 MB) | - |
| fast encode / decode (`zfast`/`zf4`) | ~350 MB/s / ~230-350 MB/s | ~476 MB/s / ~600 MB/s (-1) |
| CM encode / decode (`auto`/`max`) | 0.1-0.4 MB/s / 0.4-0.9 MB/s (`max` 0.41-0.45 MB/s on enwik8 8 MB, SPEC 98) | 1.3 MB/s / 34-104 MB/s (-19) |
| PPM decode (`ppmv2`) | 1.96 MB/s (8 MB enwik8); 1.19 MB/s (enwik9 1 GB) | 34-104 MB/s (-19) |
| elza decode (`elzai:1024`) | 24.1 MB/s single-thread (8 MB enwik8; shipped binary 25.7 MB/s on 1 MB); 67.7 MB/s on 4 threads | 84.7 MB/s (-19) |
| elza64 decode (codec 4) | 85.6 MB/s text.txt / 29.9 MB/s enwik256k CPU-time; 42,915 / 79,855 B | 146.4 / 36.9 MB/s; 44,173 / 81,805 B (-19) |
| aurora decode (codec 5, 8 MB enwik8) | **105.4 MB/s median CPU (range 91.7-108.4) at 2,368,945 B**; 11.96 Ir/byte; text.txt 43,936 B at 228-261 MB/s; `aurora:fast` 110.97 MB/s median CPU at 2,380,221 B (13.04 Ir/byte) | 84.7 MB/s at 2,365,824 B (-19) |
| aurora encode (codec 5, 8 MB enwik8) | `aurora` 231 s wall (SPEC 61, load 12-14); `aurora:fast` **44.3 s wall median (<=77 s gate), 33.28 s CPU median at 2,380,221 B (+0.48%)** | 1.3 MB/s (zstd -19) |
| aurora3 decode (profile 41, all 42 files, SPEC 75) | **33.49-305.88 MB/s CPU decode (median 89.49; official cache min of 3; 42/42 ok)**; enwik8_8m 2,358,898 B at 88.80 MB/s; text.txt 43,237 B at 218-232 MB/s; 19.66 Ir/byte enwik8_8m; B=50 replay 27/42 wins (baseline 7/42; 31/42 at idle-box speeds for the four noisy small files) | zstd B=50 2,365,434 B on enwik8_8m (aurora3 -0.28%) |
| aurora3 encode (profile 41, 8 MB enwik8) | 25.0-27.2 s wall/CPU at 2,358,898 B; slower than `aurora:fast` (12.83 s, 2,380,221 B) and much slower on small files (paper5 0.593 s vs 0.0137 s); encode gate not met (SPEC 73) | 1.3 MB/s (zstd -19) |
| aurora4 decode (profile 45, 8 target files, SPEC 77) | **58.93-273.74 MB/s CPU decode (official replay, min of 3)**; obj1 9,785 B (-43 vs zstd 9,828), progp 10,423 (-25), dickens 2,846,984 (-2,957), reymont 1,342,384 (-6,074), mr 3,046,912 (-60,232), ooffice 2,563,948 (-31,055), nci 1,602,822 (-62,162), webster 8,463,222 (-216,137); B=50 replay 38/42 (baseline 27/42) | zstd B=50 selection |
| aurora3s decode (profile 44, all 42 files, SPEC 79) | **55.54-524.51 MB/s CPU decode (median 177.11; official replay, min of 3; 42/42 ok)**; size sum 65,208,118 B; fits zstd B=200 on all 15 target files (fields.c 2,988 vs 3,015; paper4 5,297 vs 5,520; cp.html 7,626 vs 7,713; paper1 17,473 vs 17,618; paper6 12,674 vs 12,728; progc 12,724 vs 12,790; progl 15,117 vs 15,150; paper3 17,158 vs 17,183; bib 30,726 vs 31,924; geo 62,304 vs 68,426; alice29 49,197 vs 49,211; asyoulik 45,009 vs 45,137; news 123,279 vs 127,737; lcet10 124,232 vs 127,497; kennedy 88,591 vs 106,588); B=200 replay 20/42 (baseline 14/42; +bib/news/progl/kennedy/lcet10 via aurora3s, +nci via aurora4; gate >=25/42 not met) | zstd B=200 selection 69.33 MB vs echo 67.42 MB |
| aurora4 encode (profile 45, SPEC 101) | enwik8_8m 59.942 -> 26.859 s CPU (2.23x vs master 889c3e30, byte-identical 2,332,961 B); portfolio subset (dickens/mr/osdb/reymont/ptt5) 353.92 -> 160.35 s (2.21x), 0 diffs; 1.40x slower than zstd -19, 1.80x slower than xz -9 on enwik8_8m | zstd -19 19.13 s at 2,365,824 B; xz -9 14.93 s at 2,304,152 B |
| aurora5 decode (profile 47, target files, SPEC 82) | **samba 62.01 MB/s (3,888,948 B, -8,840 vs zstd -19), xml 253.74 MB/s (452,617 B, -324), mozilla 75.66 MB/s (14,761,272 B, -304,488)**; official replay 234/294 = 79.6% (B=1/2/5/10/50 42/42, B=200 24/42); 6.74-27.53 Ir/byte decode | zstd -19 3,897,788 / 452,941 / 15,065,760 B |
| aurora5 encode (profile 47, SPEC 101) | enwik8_8m 138.821 -> 48.272 s CPU (2.88x vs master 889c3e30, byte-identical 2,303,190 B); portfolio subset 450.59 -> 178.12 s (2.53x), 0 diffs; 2.52x slower than zstd -19, 3.23x slower than xz -9 on enwik8_8m | zstd -19 19.13 s at 2,365,824 B; xz -9 14.93 s at 2,304,152 B |
| aurora6 encode (profile 52/53, SPEC 101) | 42-file portfolio 38.42 -> 17.42 s (2.21x), aurora6x 39.14 -> 17.16 s (2.28x), 0 diffs; >1 MiB raw fallback | zstd -19 1.3 MB/s |
| zf5 decode (profile 38, 42-file portfolio) | **256.2 MB/s aggregate in-process (shipped decoder, SPEC 69: min of 3 reps per file, pinned core 3, load 13.06; 30/42 files >=200 MB/s; SPEC 66 233.9 MB/s at load ~7), 30/42 files >=200 MB/s at 70,438,495 B aggregate** (-10.3% vs zstd -1); enwik8 223.7, x-ray 183.6, sao 188.5, webster 206.4, mozilla 282.0, nci 383.6, samba 331.3, xml 542.2 MB/s; 10.09 Ir/byte enwik8; official CLI replay 92-94/294 (5-7/42 B=200 wins, was 87/294 0/42) | zstd -1 78,523,202 B |
| zf6 decode (profile 39, 42-file portfolio) | **451.3 MB/s aggregate in-process (shipped decoder, min of 5-7 reps per file, pinned core 2/3, load 7.8-10.6; four runs 435.3/486.8/399.6/467.3, 2-5/42 files >=600 MB/s, 41/42 >=200), 76,367,733 B aggregate** (-2.75% vs zstd -1); enwik8 3,297,343 B at 452-467 MB/s; 4.61 Ir/byte enwik8_8m | zstd -1 78,523,202 B at 257.9-342.4 MB/s same-method (median 271.5; B5 cache 264.4 MB/s) |
| zf7 decode (profile 51, 42-file portfolio, SPEC 86) | **710.1 MB/s aggregate in-process at load 3.6 (shipped LTO decoder, min of 5-7 reps per file, pinned core 0; interleaved A/B vs zf6 baseline 600.1 MB/s at the same load, min ratio 0.845, median 0.857 = 14-15.5% faster; earlier runs at load 5.0-6.2: 665.1-692.7 vs 568.2-594.2 MB/s), 76,367,639 B aggregate** (-94 B vs zf6); enwik8_8m 3,297,339 B at 662-663 MB/s; 3.38 Ir/byte enwik8_8m (LTO CLI decode incl. startup); LTO ./echo 1,311,260 B (5,164 B below zstd 1,316,424 B) | zstd -1 78,523,202 B |
| cmfast2 decode (profile 43, 8 B=5/B=10 target files) | **1.21-2.61x faster than cmfast (CLI decode CPU, interleaved, pinned core 0, load ~7-10): obj1 2.27, progp 3.98, dickens 2.79, nci 7.47, ooffice 2.19, reymont 5.43, webster 3.71, xml 4.74 MB/s**; 2.27-2.81x fewer decode Ir (225-419 Ir/byte); all 8 beat zstd -19/-22 by size (3.6-13.1%); official B5 replay 197/294 = 67.0% (B=5 37/42, was 33/42; B=10 34/42, was 33/42: nci via cmfast2 at 10.77 MB/s); VmHWM +1.2 MiB on text, -27.4 MiB on nci | zstd -19/-22 sizes 9,829-8,679,359 B |
| cmfast decode (profile 40, 42-file portfolio) | **1.22-4.04 MB/s CPU on the 20 counted losing files (median 2.19; CLI decode-CPU, final LTO, full-run load ~4), 57,073,555 B aggregate** (+0.67% vs zstd B=1 selection 56,694,479 B; beats zstd on 20/22 baseline losing files by size and 20/22 at >=1 MB/s); enwik8_8m 2,303,010 B at 2.30 MB/s; 654 Ir/byte decode on 1 MiB enwik8; B=1 40/42, B=2 32/42 wins (35/42 quiet) | zstd B=1 selection 56,694,479 B (levels 19/22) |
| elza encode | `elzai` 0.037 MB/s (4T, 2 MB blocks); `elzaf` 0.215 MB/s at +1.4% size | 1.3 MB/s (-19) |
| parallel decode (4 threads, `pturbo`) | **1,005 MB/s** | 344 MB/s (single-threaded decoder) |
| parallel CM decode (`blocki`, 4 threads) | 2.21x at +1.2% size | - |
| parallel fast decode (Helix v5 ZF4, 1 MB blocks, 4 threads, 8 MB enwik8) | **4.33x critical-path scaling** (1T CPU 0.0637 s, 4T max thread 0.0147 s; 3,207,629 B = +0.343% vs zfast) | zstd -1: 3,443,447 B (+7.3% vs helix), single-thread decode 0.043-0.080 s CPU |
| incompressible (10 MiB urandom) | 10,485,765 B at ~315 MB/s | 10,486,014 B (-1) |

### Memory (peak RSS, encode)

| input | Echo `auto` | zstd -19 |
|---|---|---|
| 512 B | 2,608 KiB (LTO; PGO 2,292) | 2,500 KiB (fresh; 2,488 recorded) |
| 4 KiB | 2,660 (LTO; PGO 2,276) | 2,632 (fresh; 2,628) |
| 16 KiB | 2,928 (LTO; PGO 2,784) | 2,872 (fresh; 2,884) |
| 64 KiB | 9,364 (LTO; PGO 9,340) | **3,788** (fresh; 3,916) |
| 400 KiB text | **11,484** (fresh scorecard) | 11,968 (fresh scorecard) |
| 1 MiB | 22,340 (recorded) | **21,572** (recorded) |
| enwik8 (100 MB) | **334 MB** (334,296 KiB, LTO 2026-12-23) | 850 MB (zstd -22, recorded 2026-12-15) |

Tiny rows: fresh LTO (non-PGO) build 2026-12-23 vs the shipped PGO build
(SPEC 62, 2026-12-22); the LTO build is slightly above zstd -19 at
512 B-16 KiB, so those wins are PGO-build-specific (SPEC 68).  The 400 KiB
row and the fresh zstd numbers are the 2026-12-23 scorecard run (LTO).

At matched memory budgets on the 42-file standard portfolio echo wins the
size aggregate: 128 MiB cap 55.1 MB vs zstd 59.1 MB (all 42 files); 64 MiB
31.0 vs 64.7 MB (echo serves 40/42); 16 MiB 23.4 vs 76.8 MB (34/42).

### Machine data (A6 hunt)

On 1 MiB workloads generated by `bench/gen_hunt.py` (zstd 1.5.7 -22 vs echo
`auto`, roundtrip verified), 22 workloads measure 10.0x-6,558x smaller:
regular-interval timestamps (ts32_1hz 212,500/41 = 5,183x; ts32_gaps
267,179/14,146 = 18.9x; ts32_gaps1 266,378/3,701 = 72.0x; ts32_ms
466,403/3,653 = 127.7x; ts64_1hz 450,041/6,705 = 67.1x), fixed-size
telemetry records (tsrec8 156,997/52 = 3,019x; tsrec8_gaps 267,177/7,163 =
37.3x; tsrec8_sensors 329,845/32,825 = 10.0x; sensor_frame12
124,254/11,191 = 11.1x; telemetry_frame16 142,098/14,192 = 10.0x) and ramps
(i16_ramp 131,169/20 = 6,558x; f32_linear 108,693/3,769 = 28.8x). The
factor is class-specific: these are low-entropy fixed-width fields where
zstd is 2-8x above raw; high-entropy fields or non-ramp float columns dilute
it below 10x (telemetry_col 6.3x, logrec16 8.0x, f32_sine 1.75x). Full table
and negative classes in [docs/HUNT.md](docs/HUNT.md).

The `fwdelta` profile (36, auto trial) extends this to 64-bit/jittered lanes
and 12/16-byte records (1 MiB, zstd -22, roundtrip verified): ts64_gaps
455,207 -> 7,983 B (57.0x), ts64_1hz 450,041 -> 74 B (6,082x), ts32_ms_jit1
769,141 -> 58,481 B (13.15x), ts32_ms_jit05 759,578 -> 56,217 B (13.51x),
ts32_ms 466,403 -> 114 B (4,091x), ts32_10hz_ms 464,139 -> 114 B (4,071x),
ts32_1khz_us 560,614 -> 112 B (5,006x), ts32_gaps 267,179 -> 13,976 B
(19.12x), ts32_gaps10 267,723 -> 23,072 B (11.60x), sensor_frame12
124,254 -> 6,472 B (19.20x), telemetry_frame16 142,098 -> 8,581 B (16.56x),
telemetry_col 91,315 -> 8,557 B (10.67x), tsrec8_ts_temp_status 233,834 ->
18,443 B (12.68x), f32_linear 108,693 -> 742 B (146.5x), f64_linear 45,545
-> 670 B (68.0x), pcm16_audio 912,531 -> 517,769 B (1.76x). Rows where the
old winner was already better (ts32_1hz 41 B, tsrec8 52 B, etc.) keep their
old encoding under strict-< admission. Details in
[docs/PERFORMANCE.md](docs/PERFORMANCE.md) and SPEC 54.

## Profiles

`auto` is the default and the right choice for most inputs: it runs bounded
trials and admits a candidate only when strictly smaller, so no corpus
regresses. Explicit profiles when you know the data or the trade-off:

| data | goal | profile |
|---|---|---|
| anything, default | smallest | `auto` |
| text, max ratio | smallest | `auto` (PPM v2), `ppmv2`; `long` for very large inputs |
| text, CM with nonlinear SSE | smaller than `text` | `neural` |
| large input, ratio + usable decode | | `elzai:KB` or `elza64:KB` |
| high-ratio, ~100 MB/s decode | | `aurora` (8 MB blocks; `aurora:KB` for smaller blocks); `aurora:fast` for faster encode at +0.48% on 8 MB enwik8; `aurora3` for >=50 MB/s decode at zstd -19-class size (B=50 27/42 official replay; 31/42 idle-box) |
| high-ratio, >=200 MB/s decode (small files) | | `aurora3s27` (profile 48, SPEC 90/96): paper2 27,525 B @209.69 MB/s (300-rep min, load 2.7) and progp 10,426 B @228.61 MB/s (100-rep min, load 2.5); merged-binary official B=200 replay 36/42 (official B5 246/294 = 83.7%); `aurora3s` (profile 44) / `aurora3s46` (profile 46) / `aurora3s16` cover paper1 17,541 B, progc 12,789 B and paper3 17,173 B; `aurora3f` (profile 42) remains the fast-decode preset for larger files |
| high-ratio, >=200 MB/s decode (small files, zstd -19-class) | | `aurora6` (profile 52) / `aurora6x` (profile 53): LZ77 + static Huffman literals/sequences, DP parse; merged-binary B=200 36/42 official replay (SPEC 96; 3 flips: paper4 5,294 B at 207.59 MB/s, fields.c 2,983 B at 218.63, obj1 9,801 B at 210.82; SPEC 88: paper1, paper3, paper6, progc, cp.html); `aurora6bcj` (profile 52 + SPARC BCJ filter 7) flips sum 11,074 B (zstd B=200 11,101) at 227.62 MB/s (SPEC 97); `aurora3s` (profile 44) remains for larger files |
| high-ratio, >=50 MB/s decode, smallest | | `aurora4` (profile 45): closes the B=5/10/50 aurora3 gaps on 8 files (SPEC 77); B=50 38/42 official replay |
| high-ratio, ~50 MB/s decode, smallest | | `lzma2` (profile 54) / `lzma2blk[:KB]` (codec 12): LZMA-class LZ77 + DP parse + static rANS/adaptive range coding; enwik8 8 MB 2,274,878 B (-3.84% vs zstd -19), Silesia 49,462,622 B (-5.55% vs zstd --ultra -22) at 58.2 MB/s single-thread decode (SPEC 94) |
| large input, faster encode | | `elzaf:KB` |
| executables | best ratio | `elzaib:KB` (fast decode) or `bin` (slower CM) |
| fixed-column records | | `nci` / `ncisg` (`auto` trials it on record-like text); >4 MiB MDL/SDF chemical records use `aurora5` in `auto` (nci 1,495,517 B at 245-298 MB/s decode, SPEC 100) |
| CSV / key=value logs / JSONL records | smallest | `auto` (prism trial) or explicit `prism` |
| fixed-width timestamps/counters, 12/16-byte records | smallest | `auto` (bounded `fwdelta` trial) or explicit `fwdelta` |
| smooth 16-bit sensor streams | | `numeric`, `delta`, `varint` |
| speed | | `zfast` / `zf4`; `turbo` + `encpt`/`decpt` parallel |
| parallel fast decode | | `helix:KB` (v5 ZF4 sub-blocks; 4.33x critical-path scaling at +0.34% vs zfast) |
| parallel CM decode | | `blocki:KB` |
| incompressible | | `raw` (`auto` falls back) |

### All profiles

| profile (wire id) | what it is | when to use / verified result |
|---|---|---|
| `max` (0) | full 18-input CM + logistic mixer + 2 APM/SSE stages | binary/fallback; explicit max-ratio CM |
| `fast` (1) | CM with O5-O10 and POS4 dropped (~25% faster) | CM ratio with less CPU |
| `lite` (2) | minimal CM model set | MCU / very slow CPU |
| `numeric` (3) | 16-bit LE delta coder, 1/2/4 lanes | smooth sensor streams: 2.14x-4.60x smaller than zstd -19 at 30-40 MB/s |
| `raw` (4) | store bytes verbatim (compact 1-4 B frame) | incompressible data; `auto` fallback |
| `auto` (5) | bounded portfolio selector: numeric/delta/varint, fwdelta, prism on record-like text, FLZ, PPM v2, text/MAX CM, FAST, small, NCI on record-like text, aurora5 on >4 MiB MDL/SDF chemical records (SPEC 100), text on compressible binaries, stride, local/turbo/aurora on high-entropy, zf5 on fast LZ/raw/block candidates (64 KiB..16 MiB), BCJ on executables; strict-< admission; raw fallback | default for everything |
| `byte` (6) | order-3 adaptive byte-level CDF coder | small/telemetry speed option (~22 MB/s) |
| `lz` (7) | LZ77 + canonical Huffman | fast LZ (12-25 MB/s) |
| `autofast` (8) | speed-priority auto, no predictor | fast general-purpose path |
| `lzs` (9) | LZ77 size-tuned (hash15, 2 candidates, min4, lazy1, 4 reps) | size-tuned LZ |
| `o5` (10) | order-5 byte coder with digit-class context history | telemetry (~15 MB/s) |
| `lzsf` (11) | faster LZ config (hash12, 4 candidates, 8 insertions) | fast LZ |
| `text` (12) | text-tuned CM (512 mixer contexts, margin 3, separate object) | text CM baseline; `neural` is 3.2-3.5% smaller |
| `adlz` (13) | LZ + L1-resident adaptive literal coder | experimental LZ variant |
| `fastx` (14) | LZ tuned h13/c3/min4/greedy/reps4/ins6 | fast LZ variant |
| `inl` (15) | greedy single-hash LZ | fast LZ variant |
| `turbo` (16) | LZ4-style token stream | speed profile; `encpt`/`decpt` parallel container decodes 1,005 MB/s on 4 threads |
| `delta` (17) | 16-bit LE delta transform + MAX CM | broad smooth deltas (noisy sine) |
| `varint` (18) | zigzag delta varints + MAX CM | staircases / held values |
| `local` (19) | 96-byte block order-0 / alphabet-rank coder | near-uniform segmented data: segments.bin 163,602 B (-48.5% vs zstd -19) |
| `small` (20) | small-input tuned predictor | `auto` trial <= 4 KiB |
| `zfast` (21) | ZF1 LZ + rANS/Huffman fast tier | speed: ~350 MB/s encode, ~230-350 MB/s decode; 3.2-7.1% smaller than zstd -1 |
| `block` / `blocki:KB[:G]` (22) | per-block codec switching container / independent CM blocks | parallel CM decode: 2.21x on 4 threads at +1.2% size |
| `helix:KB` (22, v5) | v5 block container: front-loaded manifest, shared dictionary store (raw or ZF4), independently decodable sub-blocks, per-block codec/entropy ids; sub-codecs `zf4`, `elza`, `cm` with optional `DICT_KB` and `z` | parallel fast decode: `helix:1024` 3,207,629 B (+0.343% vs zfast), 4.33x critical-path scaling on 4 threads, -6.85% vs zstd -1 on 8 MB enwik8; elza/CM shared-dict paths miss the <=1% size gate (+4.0% / +5.5%) |
| `zfblk:KB` (23) | block-parallel ZF4 container | parallel fast decode |
| `zf4` (24) | ZF4 shared-bit-container tANS codec | fastest tier (123 MB/s decode on 8 MB enwik8; +17-204 B vs zfast) |
| `bin` (25) | binary-tuned CM (alignment-aware contexts) | executables/binaries: ooffice 2,356,012 B (-9.2% vs zstd -22); `auto` uses it with BCJ on detected ELFs and a.out VAX executables (binary.bin 110,364 B, 1.16x over zstd -22) |
| `stride` (26; internal to `auto`) | stride-transposed MAX predictor | fixed-width records / tile data (`auto` trial; not an explicit CLI token) |
| `bcj` (27) | executable filter wrapper (`maxbcj`, `zfastbcj` force the base) | x86/ARM/ARM-Thumb/ARM64/a.out VAX filters; `auto` applies it to detected executables |
| `zfca` (28) | cache-aware MAXDEC zfast (ca256) | opt-in fast tier variant |
| `zf5` (38) | LZ77 + 4-stream static Huffman, joint (LL,ML) sequence table, 32 KiB match window; separate object (`src/zf5.c`); SPEC 69 decoder overhead reductions (const ztab, Kraft-complete table skip, workspace scratch, split stack frames, no-tree-coalesce-vars, CLI prefault + warmup; no format/encoder change); `zf5:W` widens the encoder match window to W bytes (same profile/format, default byte-identical; SPEC 82) | zstd -1-class speed point: 42-file portfolio 70,438,495 B (-10.3% vs zstd -1) at 256.2 MB/s aggregate in-process decode (SPEC 69, load 13.06; 30/42 files >=200 MB/s); enwik8 2,992,862 B at 223.7 MB/s; 10.09 Ir/byte; official CLI replay 92-94/294 (5-7/42 B=200 wins, was 87/294 0/42); `zf5:1048576` mozilla 17,986,491 B (-240,805 vs zstd -3 18,227,296) at 230.78 MB/s CPU decode (SPEC 82); `auto` runs a bounded strict-< trial only when the current best is a fast LZ/raw/block candidate with enc_len > inlen/4 in [64 KiB, 16 MiB] |
| `zf5bcj2` (38) | zf5 + VAX BCJ filter id 6 restricted to the a.out text segment (magic 0x107/0x108/0x10b, a_text at offset 4, header 1024 for 0x10b else 32); old filter 5 streams unchanged; new filter id 6 needs the new binary | B=200 near-miss opt-in (SPEC 89): obj1 9,397 B, byte-identical to `zf5bcj` (all 737 0xEF operands are in text); avoids scanning data/bss for 0xEF on VAX images with data-section 0xEF bytes; no auto trial |
| `zf6` (39) | LZ77 + 4-stream token Huffman, 64 KiB window, full ntok candidate search {32..2048}, dual-width decoder; separate object (`src/zf6.c`) | ultra-fast opt-in: 42-file portfolio 76,367,733 B (-2.75% vs zstd -1) at 451.3 MB/s aggregate in-process decode (four runs 435.3/486.8/399.6/467.3; 41/42 files >=200 MB/s, 2-5/42 >=600); enwik8 3,297,343 B at 452-467 MB/s; 1.27-1.80x zstd -1 decode on the same box; no auto trial |
| `cmfast` (40) | fast PPM coder: range coder, 2-way inline-pair hashed contexts, update exclusion, dense order-0/1, streak match model, record/column contexts, BCJ filter, CRC32 payload; separate object (`src/cmfast.c`); geometry derived from original length + mode/filter flags | fast CM/PPM opt-in: 1.22-4.04 MB/s CPU decode (median 2.19) on the 20 counted losing files; beats zstd B=1..10 selection on 20/22 baseline losing files by size and 20/22 at >=1 MB/s (all except mozilla/samba); B=1 40/42, B=2 32/42 (35/42 quiet), overall 124/294 = 42.2% vs baseline 92/294; 57,073,555 B aggregate (+0.67% vs zstd B=1); no auto trial |
| `cmfast2` (43) | faster CMFAST variant: sorted bitmap symbol lists with O(1) popcount rank, 4 inline symbols per slot, direct-mapped order-2 table, update exclusion, fixed-shift escape adaptation, deferred exclusion accumulators, per-mode decoder loops with compile-time context lists + shared o1/o0/fallback path, 4-wide NEON scan; separate object (`src/cmfast2.c` + `src/cmfast2_dec.inc`); geometry derived from original length + mode/filter flags | fast CM/PPM opt-in: 2.27-2.81x fewer decode Ir than cmfast (225-419 Ir/byte on dickens/ooffice/enwik8/obj1/progp), 1.21-2.61x faster CLI decode CPU; beats zstd -19/-22 on all 8 B=5/B=10 target files (obj1 -13.1%, progp -3.6%, dickens -10.2%, nci -5.7%, ooffice -8.1%, reymont -6.4%, webster -6.0%, xml -1.4%); official B5 replay 197/294 = 67.0% (B=5 37/42, was 33/42; B=10 34/42, was 33/42: nci via cmfast2 at 10.77 MB/s); no auto trial; binary 1,221,148 B vs zstd 1,316,424 B (win; SPEC 76) |
| `aurora3` (41) | LZ77 + context-modeled static Huffman literals + rANS/Huffman command streams; compact header, sparse literal header, two-level literal tables P=9, warm-up streams; separate object (`src/aurora3.c`); AUR3 container, 8 MB blocks, raw fallback | >=50 MB/s ratio opt-in: SPEC 75 official B=50 replay 27/42 wins (baseline 7/42; Echo 58.30 MB vs zstd 58.34 MB; 26 aurora3 wins + x-ray via aurora; 31/42 at idle-box speeds for four noisy small files); all 42 files measured (42/42 ok, 33.49-305.88 MB/s CPU, median 89.49); enwik8_8m 2,358,898 B (-0.28% vs zstd B=50) at 88.80 MB/s; text.txt 43,237 B at 218-232 MB/s; encode slower than `aurora:fast` (25.0-27.2 s vs 12.83 s enwik8; encode gate not met); no auto trial |
| `aurora3f` (42) | Aurora3 fast-decode preset: Huffman-only command streams (`ru=0`), 9-bit literals, `raw_sel<=2 && ctx_fixed=1` configs, 8-pen list, 22 `fast_extra` + 19 small-file configs; reuses block codec 8's raw block format; separate object (`src/aurora3.c`) | B=200 small-file opt-in: SPEC 78 official replay 14/42 wins (baseline 11/42; +pic/ptt5 via aurora3 38,316 B at 272.4/279.7 MB/s and trans via aurora3f 16,961 B at 202.4 MB/s; gate >=25/42 not met); 42/42 roundtrip, 47.49-372.71 MB/s CPU decode (median 128.97); ratio fits zstd B=200 on all 18 target files; no auto trial |
| `aurora4` (45) | Aurora4: aurora3 variant 1 (64 literal contexts, raw_sel<=31, nt<=64, 37 new configs, deeper bt parse, min-match-3 hash chain, DP literal-run length pricing, variant distance buckets, tiny-file fast path); separate object (`src/aurora3.c`); raw block format ver 1, 8 MB blocks, raw fallback | >=50 MB/s ratio opt-in: SPEC 77 closes the B=5/10/50 gaps on 8 of 11 losing files (obj1, progp, dickens, reymont, mr, ooffice, nci, webster); official replay B=5 41/42, B=10 40/42, B=50 38/42; all 8 target files decode >=58.93 MB/s; encode 1.5-40x aurora3 (absolute 1.7-163 s); no auto trial; SPEC 101: encode 2.23x faster vs master 889c3e30 on enwik8 8 MiB (59.942 -> 26.859 s CPU, byte-identical 2,332,961 B) and 2.21x on the 42-file portfolio subset (353.92 -> 160.35 s, 0 diffs) |
| `aurora5` (47) | Aurora5: aurora3 variant 2 (adaptive matched-literal range coder for raw_sel=33 at 8-32 MB, 128 distance contexts with pdb4, lenctx_mode=5, 24-config list incl. nd=128/len=5; ru=0 static Huffman for n>32 MB); separate object (`src/aurora3.c`); raw block format ver 2 (4 extra header bytes), 8 MB blocks, raw fallback | B5 ratio opt-in: SPEC 82 closes the samba/xml/mozilla gaps (samba 3,888,948 B vs zstd -19 3,897,788 at 62.01 MB/s; xml 452,617 vs 452,941 at 253.74 MB/s; mozilla 14,761,272 vs 15,065,760 at 75.66 MB/s; mozilla B=200 via `zf5:1048576` 17,986,491 vs zstd -3 18,227,296 at 286.71 MB/s); official replay 234/294 = 79.6% (B=1/2/5/10/50 42/42, B=200 24/42); samba B=200 unreachable (negative result); `auto` uses it on >4 MiB MDL/SDF chemical records (nci 1,495,517 B = -5.3% vs zstd --ultra -22 at 245-298 MB/s decode, SPEC 100); SPEC 101: encode 2.88x faster vs master 889c3e30 on enwik8 8 MiB (138.821 -> 48.272 s CPU, byte-identical 2,303,190 B) and 2.53x on the 42-file portfolio subset (450.59 -> 178.12 s, 0 diffs) |
| `fppm` (49) | FPPM: two block modes chosen by the encoder — mode 0 pure PPM (orders 4/2 + o1/o0 fallback, update exclusion, 2-way order-4 hash table 2^14 buckets, direct order-2 table 2^13, 4 inline symbols per 12-byte slot, pool blocks 8/16/32/64 with group sums, adaptive escape table esc_p[4*13] indexed (k, totb), rescale at count 255 or tot 4095); mode 1 LZ77 (hash4 20-bit head, ring prev up to 8 MB, depth 32, nice 64, maxlen 4096, minmatch 4, 4 rep distances, lazy) + LZMA-style matched-literal binary tree coder (8 contexts x 0x300 probs) + adaptive bit-tree command coder; BCJ filter detection, CRC32 payload, flags bits 0-1 mode / bits 3-5 filter; separate object (`src/fppm.c`); block codec 9 (`fppmblk[:KB]`); mode trial: n <= 1 MiB encodes both modes in full, larger files trial both on a 1 MiB middle sample | fast CM/PPM opt-in, gate NOT met (SPEC 84): 42-file aggregate 58,483,420 B vs zstd -19 56,694,745 B (+3.15%; smaller on 24/42 files); decode CPU median 3.91 MB/s, >=20 MB/s on 6/42 (samba 21.88, kennedy 31.77, xml 41.47, ptt5 44.03, pic 44.58, nci 61.98), >=50 MB/s on 1/42; mode 0 text wins 5-15% vs zstd -19 (dickens -6.2%, mr -14.7%, osdb -6.5%, x-ray -6.4%, alice29 -9.6%, book1 -10.8%) at 1.4-6.5 MB/s; mode 1 binary losses (samba +15.4% @21.88, xml +23.1% @41.47, mozilla +9.95% @14.66, nci +31.0% @61.98); official replay 235/294 = 79.9% (unchanged; fppm chosen 0 times, 0 cells flipped); 284.1 Ir/byte alice29 mode 0, 59.5 Ir/byte ptt5 mode 1; no auto trial |
| `aurora3s` (44) | Aurora3 small-file high-ratio fast-decode preset: 20 speed-first configs (`a3_small_cfgs`: nctx_log2 4/3/2, raw_sel 2/1, ntables 16/8/4/2/1, ndctx=1, ctx_fixed=1, shared_bm=1, lit_bits_sel=0, lenctx=0, runctx=0, fine=0), 32 B allowance (<64 KiB) / 64 + min_est/50 (2%), single candidate with rank check, reparse rpens {8,16,24}; reuses block codec 8 raw block format; separate object (`src/aurora3.c`) | B=200 small-file opt-in: SPEC 79 official replay 20/42 wins (baseline 14/42; +bib/news/progl/kennedy/lcet10 via aurora3s, +nci via aurora4; gate >=25/42 not met); 42/42 roundtrip, 55.54-524.51 MB/s CPU decode (median 177.11); ratio fits zstd B=200 on all 15 target files; no auto trial |
| `aurora3s16` (44) | Aurora3 small-file preset token: forces small config 16 (nctx_log2 2 = 4 literal contexts, raw_sel 2, ntables 4, ndctx 1, ctx_fixed 1, lenctx/runctx 0, fine 0); same profile 44 wire format (master binary decodes the streams); new `aurora3_raw_compress_small_cfg` + `g_small_force` | B=200 near-miss opt-in (SPEC 89): paper1 17,608 B (zstd B=200 17,618) at 196.89 MB/s replay / 207.7 MB/s interleaved min; progc 12,789 B (zstd 12,790) at 182.5 MB/s interleaved min; no auto trial |
| `aurora3s27` (48) | Aurora3 small-file preset: raw_sel 27 learned-cmap literals, 2 configs (`a3_small27_cfgs`: config 0 = nctx_log2 4, ntables 16; config 1 = nctx_log2 3, ntables 8; ctx_fixed 0, shared_bm 1, lit_bits_sel 0, lenctx/runctx 0, fine 0, variant 0), ntry = nvalid, parse iters=5, nice=256, depth=48 for n <= 1 MiB, reparse rpens {8,16,24}; same block codec 8 raw block format (raw_sel 27 decoded by the general raw path; old binaries reject profile 48 as unknown); new `a3_cmd_loop_huff_nd1_fused27` decoder (lit_ptr[256] pointer table, 512/256-entry super table, 4-literal EXEC_LITS, COPY16 ldp/stp with bounds checks, aarch64 asm fast path; dispatched when fused27_ok incl. variant != 2); hdec_build size == 512 pattern guard + memcpy a3_fill16pat; COPY16 bounds checks in fused/fused2/fused3; `optimize("Os")` on 15 encoder-only functions (merged-head binary 1,204,772 B, 111,652 B below zstd, 4,096 B below master 5ccf2e3f) | B=200 ratio-gap opt-in (SPEC 90, gate met): merged-binary official B=200 replay 36/42 wins (SPEC 96; paper2 27,525 B (zstd 27,557) @209.69 MB/s (300-rep min, load 2.7), progp 10,426 B (zstd 10,448) @228.61 MB/s (100-rep min, load 2.5); official B5 246/294 = 83.7%); paper1 17,405 B, progc 12,741 B, paper3 16,977 B, obj2 71,598 B (+1,385 B, 186.4 interleaved min), sum 11,209 B (+108 B, 141.6 interleaved min); no auto trial |
| `aurora6` (52) | Aurora6: LZ77 + static Huffman literals (1-2 backward streams, 13 literal context modes) and sequences (separate LL/ML/OF tables, 2 reps, 4 sequence mappings), optimal DP parse with fractional prices (6 parse variants, 13 literal modes, 4 sequence mappings; picks the smallest actual encoded size; >128 KiB fast path, >1 MiB raw fallback), 6 embedded warm streams decoded twice (`aurora6_warm_bufs`), exact scratch size via `aurora6_scratch_need()`; separate object (`src/aurora6.c`); block codec 11 `aurora6blk[:KB]` | B=200 small-file opt-in: SPEC 88 official replay 30/42 wins on merged head (5 flips: paper1 17,555 B at 251.95 MB/s, paper3 17,175 B at 230.33, paper6 12,703 B at 233.77, progc 12,748 B at 250.70, cp.html 7,672 B at 258.98); merged-binary official B=200 replay 36/42 (SPEC 96: paper1 17,555 B @288.92, paper3 17,175 @247.48, paper6 12,703 @266.47, progc 12,748 @262.32, cp.html 7,672 @292.89, interleaved 50-rep min); SPEC 91 decoder speedups (byte-identical streams): decode Ir fields.c 125,205 -> 98,743, paper4 186,701 -> 153,223, obj1 302,093 -> 245,874; no auto trial; SPEC 101: encode 2.21x faster vs master 889c3e30 on the 42-file portfolio (38.42 -> 17.42 s CPU, 0 diffs) |
| `aurora6x` (53) | Aurora6 extended: same format/decoder as profile 52 plus an extended header (flags bit 7 + litflags byte: bm_mode 0/1/2 = 16-byte bitmap / 32-byte bitmap / all-256 no bitmap, pair_var 0/1/2 = profile-52 / obj1-opt / text-opt pair code; bits 4-7 rejected); encoder tries lit_mode 0..12 x pair_var 0..2, picks smallest actual encoded size, ties prefer fewer tokens; reuses block codec 11 | B=200 small-file opt-in (SPEC 91): official replay 33/42 wins on merged head (baseline 30/42; 3 flips: paper4 5,294 B at 201.30 MB/s vs zstd 5,520 B at 200.12, fields.c 2,983 B at 232.29 vs 3,015 B at 217.52, obj1 9,801 B at 206.77 vs 9,829 B at 200.28); merged-binary official B=200 replay 36/42 (SPEC 96: paper4 5,294 B @207.59, fields.c 2,983 B @218.63, obj1 9,801 B @210.82, interleaved 50-rep min); no auto trial; SPEC 101: encode 2.28x faster vs master 889c3e30 on the 42-file portfolio (39.14 -> 17.16 s CPU, 0 diffs) |
| `aurora6bcj` (52 + BCJ 7) | Aurora6 profile 52 wrapped in the existing executable-filter container `[filter id][base profile][payload]` with new SPARC BCJ filter id 7 (CALL disp30 words in ELF executable sections only; xz sparc.c, 0BSD; SWAR skip); `bcj_detect_sparc` is separate from `bcj_detect` so existing profiles and `auto` stay byte-identical; non-SPARC inputs encode identically to `aurora6`; old binaries reject filter id 7 as bad bcj frame | B=200 opt-in (SPEC 97, gate met on sum): canterbury/sum 11,074 B (zstd B=200 11,101, -27 B) at 227.62 MB/s CPU on the official replay (LTO, CPU 2, reps 25, load ~6; 216.05 at load 9.2); obj2 negative (73,222 B vs zstd 70,213); merged-binary official B=200 replay 36/42 (SPEC 96: sum 11,074 B @231.76 MB/s 50-rep min, load 3.8); no auto trial |
| `lzma2` (54) | LZMA-class high-ratio codec: LZ77 with a BT4 match finder (4/3/2-byte hash heads, depth 256, maxlen 273), 4 rep distances, price-metered DP optimal parse (48/24/1/4, 5 iterations >1 MiB; 24/16 and 32/24 <=1 MiB; 8/8 and 12/12 <=64 KiB), static rANS clustered literal tables (plain 2048 + matched 2048 raw contexts, kp/km 48/24), per-stream-group static rANS or adaptive binary range coding (LZMA-style 11-bit probabilities) chosen by actual encoded size; v5 60-byte header; separate object (`src/lzma2.c`); block codec 12 `lzma2blk[:KB]` (v2 container, 16 MiB default blocks, 2 threads for >=8 MiB blocks, raw fallback) | high-ratio opt-in (SPEC 94, gate met): enwik8 8 MB 2,274,878 B (-3.84% vs zstd -19 2,365,825 B; single-stream 2,274,864 B), Silesia 49,462,622 B (-5.55% vs zstd --ultra -22 52,369,178 B; xz -9 48,795,576 B, +1.37%); single-thread decode 62.2 MB/s enwik8_8m, 58.2 MB/s Silesia aggregate (in-memory, quiet box load ~1.2-2.2; per file 24.1-233.8 MB/s; 54.5/51.8 under load ~6-7); 187.5M Ir enwik8_8m (22.4 Ir/byte); no auto trial |
| `ppm` (29) | original PPM (no update exclusion) | compatibility / comparison |
| `long` (30) | long-range CM racing PPM (128 MB history, 2^21 match tables, 128 MiB PPM pool) | very large text / long-range duplicates: enwik9 202,611,221 B (-5.2% vs zstd -22); up to ~220 MB more table memory |
| `nci` (31) | fixed-column record contexts | fixed-width records: Silesia nci 1,614,070 B (-3.1% vs zstd -19 1,664,988 B; +2.2% vs zstd --ultra -22 1,579,587 B); opt-in (enwik8 +12.2%); `auto` now uses aurora5 on >4 MiB MDL/SDF records (nci 1,495,517 B at 245-298 MB/s decode, SPEC 100) |
| `fastrec` (55) | FAST model set + record contexts: NCI column context on M_SPARSE, field-aligned previous-line context on M_IND (fields split on `,` `=` `\n`), column-class mixer/APM contexts, 8,192-entry sparse cap for M_SPARSE/M_IND; compact container / v6 session preamble `0xE7` | small-message streaming and line-oriented records: 64 B x 1000 four-class mean 0.186 vs zstd -19 stream 0.191 (-2.4%; echo-fast v5 0.200), 256 B -14.7%, 1 KiB -18.9%, 64 KiB -21.7%, 1 MiB -21.8%; VmHWM not worse; 0.21-0.25 MB/s decode on files (ineligible at B>=1; SLOW_ECHO in bench_budget.py); no auto trial (SPEC 92) |
| `fastrec2` (56) | fastrec + same-key residual transform: 32-slot cache keyed by FNV-1a over fields 0/1; for fields >= 2 on a key hit, a digit position where the same-key previous line has a digit maps through a length-preserving involution (digit -> residual byte 0x80..0x89, residual-range byte -> digit; bijection on all 256 bytes); residual class (L/T/U/I/ok) drives M_IND/M_SPARSE/M_WORD and the MATCH_A flat table is re-keyed on hit lines; compact container / v6 session preamble `0xE7` | streaming telemetry and repeated-key records: 64 B x 1000 four-class mean 0.1805 vs zstd -19 stream 0.1905 (-5.3%; telemetry 3,957 vs 4,223 B = -6.3%, was +27.4%), 256 B -18.0%, 1 KiB -22.3%, 64 KiB -25.1%, 1 MiB -25.1%; telemetry -26.5% / -37.5% / -40.7% / -41.6% / -41.4% vs fastrec; logs/json/text byte-identical to fastrec; decode Ir +2.95% total (decode_byte +1.95%), wall-clock within noise; VmHWM within +-132 KiB; no auto trial (SPEC 99) |
| `ppmv2` (32) | PPM with update exclusion + second escape APM; geometry scales with input | best text ratio: enwik9 186,371,543 B (-12.8% vs zstd -22), 8 MB enwik8 2,082,697 B; decode 1.96 MB/s (8 MB) / 1.19 MB/s (1 GB) |
| `ncisg` (33) | NCI with size-gated tables | `auto`'s NCI trial on record-like text |
| `neural` (34) | text CM + nonlinear SSE stage (APM2 keyed on partial-byte tree node x previous-byte high nibble, 4096 rows; APM1 blend 2/4) | smallest text CM: -3.49% vs `text` on text.txt, -3.39% on 8 MB enwik8, -3.19% on 1 MB; decode Ir +0.01%; opt-in, compact container only |
| `prism` (35) | reversible columnar transform for CSV / key=value log / JSONL records: parses records into shapes (skeleton + typed columns), emits a PZ2 stream coded by the NCI_SG backend (profile 33); inputs with NUL bytes, < 64 B or > 4 MiB skip the transform (explicit `prism` falls back to NCI_SG for >= 64 B, raw for tiny); `auto` runs a bounded `record_like()`-gated trial with strict-< admission | structured records: tele2 33,718 B vs 48,673 auto (-30.73%) and 2.25x smaller than zstd -19; numeric.bin 46,912 vs 71,738 (-34.61%) and 3.47x; json 19,275 vs 25,303 (-23.82%); logs 71,729 vs 93,233 (-23.06%); csv 148,607 vs 161,662 (-8.08%); telemetry 12,049 vs 13,083 (-7.90%); decode 1.8-12.2x faster than old auto; ~31 MB peak RSS on tele2/numeric/logs/csv, 9.3 MB telemetry; compact header only |
| `fwdelta` (36) | fixed-width lane delta: sample detector finds record stride s in {2..64} and widths w in {2,4,8} dividing s (L=s/w <= 16 lanes); per-lane order-1/2 zigzag-varint deltas, first record raw, optional byte-plane transpose, MAX/text CM backend | 32/64-bit timestamp/counter lanes and 12/16-byte records: ts64_gaps 7,983 B (57.0x vs zstd -22), ts64_1hz 74 B (6,082x), ts32_ms_jit1 58,481 B (13.15x), sensor_frame12 6,472 B (19.20x), telemetry_frame16 8,581 B (16.56x), PCM audio 517,769 B (1.76x); `auto` runs it as a bounded strict-< trial for non-text inputs >= 4 KiB; compact header only |

### Block codecs (profile 22)

| token | codec | what it is | when to use / verified result |
|---|---|---|---|
| `elzai:KB[:N]` | 3 | LZ77 + LZMA-style binary CM + price-metered DP parse; `:N` DP passes 1..16 (default 2), best-of | large inputs: zstd -19-class size at 24-26 MB/s single-thread decode, 67.7 MB/s on 4 threads (1 MB blocks); encode 0.01-0.07 MB/s |
| `elzaf:KB[:N]` | 3 | fast-encode elza (shallower search, 1 pass) | `elzaf:2048` (4 threads): 0.215 MB/s encode at +1.4% size vs `elzai:2048` (2,523,564 vs 2,488,066 B), same stream format; `auto` trials it on medium (128-512 KiB) LZ-friendly binaries (SPEC 60) |
| `elzaib:KB[:N]` | 3 + BCJ | elza + executable filter | executables: /usr/bin/zstd 397,716 B (-7.1% vs elzai), ooffice 2,296,699 B (-11.5% vs zstd -22) at 20.9 MB/s decode |
| `elza64:KB[:N]` | 4 | decode-optimised elza: 64-bit range coder + 2-bit speculative trees/literals | large inputs, fastest elza decode: +7 B (+0.016%/+0.009%) vs codec 3, -15.5% Ir, -65% mispredicts, +25.7%/+21.1% CPU-time vs pre-rewrite; 42,915 / 79,855 B vs zstd -19 44,173 / 81,805 B (-2.8% / -2.4%) |
| `aurora[:KB]` | 5 | LZ77 bt4 + forward DP optimal parse (3 iters, 4 rep offsets, maxlen 4096) + context-modeled static Huffman (16 literal contexts, 4 length/distance contexts, flat tables maxlen 11/9); AUR2 container, 8 MB blocks, raw fallback | fast high-ratio: 8 MB enwik8 2,368,945 B (+0.13% vs zstd -19) at 105.4 MB/s median CPU decode (range 91.7-108.4), 11.96 Ir/byte; text.txt 43,936 B (-0.5% vs zstd -19) at 228-261 MB/s; `auto` runs a bounded strict-< trial in the high-entropy path only |
| `aurora:fast[:KB]` | 5 | encode-speed Aurora preset: greedy depth 8/nice 32/hashbits 18, DP depth 48/nice 128/hashbits 18, 29-entry length candidates, tail 1, 1 DP pass on text-like blocks (>=90% printable ASCII/whitespace) and 2 DP passes on binary blocks; same AUR2 format/decoder | 8 MB enwik8 2,380,221 B (+0.48% vs `aurora`, +0.61% vs zstd -19) at 44.3 s wall median (<=77 s gate) / 33.28 s CPU median, decode 110.97 MB/s median CPU (13.04 Ir/byte); text.txt 44,006 B (+0.16%) at 0.916 s CPU median; 29-file Canterbury+Calgary spot check all within +1.21% (kennedy -2.87%); explicit opt-in, default `aurora` byte-identical |
| `aurora3[:KB]` | 41 | Aurora3: LZ77 + context-modeled static Huffman literals + rANS/Huffman command streams; compact header, sparse literal header, two-level literal tables P=9, warm-up streams; AUR3 container, 8 MB blocks, raw fallback | >=50 MB/s ratio opt-in: SPEC 75 official B=50 replay 27/42 wins (baseline 7/42; 31/42 at idle-box speeds); all 42 files measured (42/42 ok, 33.49-305.88 MB/s CPU, median 89.49); enwik8_8m 2,358,898 B at 88.80 MB/s; text.txt 43,237 B at 218-232 MB/s; encode slower than `aurora:fast` (SPEC 73/75) |
| `zf5blk[:KB]` | 6 | ZF5 (profile 38 stream) per block, 8 MB default blocks, raw fallback | zstd -1-class ratio at >=200 MB/s in-process decode; 8 MB enwik8 3,012,650 B at 1024 KB blocks (2,992,862 B standalone); independent blocks |
| `zf6blk[:KB]` | 7 | ZF6 (profile 39 stream) per block, 8 MB default blocks, raw fallback | ultra-fast ratio at 451 MB/s in-process decode; 8 MB enwik8 3,330,499 B at 1024 KB blocks (3,297,343 B standalone); independent blocks |
| `zf7blk[:KB]` | 10 | ZF7 (profile 51 stream) per block, 8 MB default blocks, raw fallback | ultra-fast ratio at 700+ MB/s-class in-process decode; independent blocks |
| `aurora3blk[:KB]` | 8 | Aurora3 (profile 41 stream) per block, 8 MB default blocks, raw fallback; decoder also accepts aurora3f/aurora3s (profiles 42/44) and aurora4 raw block format ver 1 (profile 45) | >=50 MB/s ratio at independent blocks; tests cover 4 KB blocks and multi-block roundtrip |
| `lzma2blk[:KB]` | 12 | LZMA2 (profile 54 stream) per block, 16 MiB default blocks, raw fallback; 2 encode threads for >=8 MiB blocks | high-ratio at independent blocks: enwik8 8 MB 2,274,878 B, Silesia 49,462,622 B (SPEC 94) |

`auto` applies the matching BCJ filter on detected PE/ELF and a.out VAX
executables, and trials `elzaf` on medium (128-512 KiB) LZ-friendly binaries.
The SPARC BCJ filter (id 7) is opt-in only (`aurora6bcj`); `auto` and the
existing profiles do not use it.

## Sessions

The session layer is where the "predictor persists" design pays off. ESP/2
frames carry a global sequence number, stream id, profile, lengths, optional
CRC32C and a 64-bit rolling transcript digest; the receiver buffers a 64-slot
reorder window, releases frames in sender order, and recovers from loss with
explicit SYNC frames and optional XOR/GF(256) FEC.

```sh
./echo senc2 512 fast streams 4 digest 20 < IN > S
./echo senc2 512 fast chdr4 < IN > S             # lean v4 header, -1..-2 B/message
./echo sdec2 < S > OUT
./echo senc2 512 fast sync 50 fecq 8 < IN > S   # repair 2 losses per group
./echo senc2 512 smart < IN > S                 # per-message codec choice
./echo senc3 512 fast < IN > S                  # v5 session header, 1 B/msg at 64 B
./echo senc3 64 fastrec < IN > S                 # fastrec profile 55 + v6 full-profile preamble
./echo senc2 512 fast chdr5 < IN > S             # same, opt-in flag
./echo sdec3 < S > OUT                           # sdec2 auto-detects v5/v6
```

On the 112 KB, 2000-message JSON session corpus (64 B messages):
`senc2 64 fast chdr4` produces 16,432 B vs plain per-message zstd -19
124,470 B (7.6x smaller) and dictionary-assisted zstd -19 57,175 B (3.5x
smaller). At 1 KB messages the fair factor is 1.05x at 1 MB and 1.21x at
10 MB against dictionary-assisted zstd -19 (1.77x-1.80x against plain
per-message zstd). The v4 lean header (`chdr4`) cuts header bytes per message
from 8.75 to 6.75 at 64 B and 9.97 to 7.97 at 1 KB; 4 MiB of 64 B messages
shrinks from 1,335,255 B (v2) to 1,122,135 B (v3) to 991,063 B (v4).
The opt-in v5 session header (`senc3`, or `chdr5`/`v5` on `senc2`;
`sdec2`/`sdec3` auto-detect it) adds a small preamble and 1-byte short
frames for fixed-size messages (`clen` <= 127), with extended frames and
varints above that: header bytes fall to 1.005 B/msg at 64 B (from 6.87),
1.01 B/msg at 256 B (from 7.87) and 2.01 B/msg at 1 KiB (from 8.37;
3.35 B/msg at 64 KiB, 7.5 at 1 MiB). On the `bench_stream` four-class mean
at 1000 messages,
echo-fast is 0.200 vs zstd -19 continuous stream 0.191 (+4.8%, was +52%)
at 64 B, 0.157 vs 0.173 (-9.0%, was +6%) at 256 B, and 0.143 vs 0.167
(-14.2%) at 1 KiB; 64 KiB and 1 MiB do not regress. Old v2/v3/v4 streams
are byte-identical and keep decoding; old decoders reject v5 with
`ECHO_ERR_MAGIC` (SPEC 74). The opt-in `fastrec` profile (55, compact
container / v6 full-profile preamble `0xE7`, `senc3 64 fastrec`) adds
record contexts to the FAST model set (NCI column context on M_SPARSE,
field-aligned previous-line context on M_IND, column-class mixer/APM
contexts, 8,192-entry sparse cap) and closes the 64 B gap: four-class
mean 0.186 vs zstd -19 stream 0.191 (-2.4%) at 64 B, 0.1477 vs 0.1731
(-14.7%) at 256 B, 0.1353 vs 0.1669 (-18.9%) at 1 KiB, -21.7% at
64 KiB and -21.8% at 1 MiB; VmHWM not worse, exact roundtrip, old
v2/v3/v4/v5 streams byte-identical (SPEC 92). The opt-in `fastrec2`
profile (56, `senc3 64 fastrec2`) adds a same-key residual transform on
top of fastrec (32-slot cache keyed by fields 0/1; digits in fields >= 2
map to residual bytes 0x80..0x89 and back through a length-preserving
involution when the same-key previous line has a digit at that position)
and closes the telemetry gap: 64 B x 1000 telemetry 3,957 vs zstd -19
stream 4,223 B (-6.3%, was +27.4%), four-class mean 0.1805 vs 0.1905
(-5.3%, was -2.4%); 256 B -18.0%, 1 KiB -22.3%, 64 KiB -25.1%, 1 MiB
-25.1%; logs/json/text byte-identical to fastrec at every size; decode
Ir +2.95% total (decode_byte +1.95%), wall-clock within noise; VmHWM
within +-132 KiB; exact roundtrip, old streams byte-identical (SPEC 99).
Periodic SYNC costs ratio: 512-byte frames with interval 50 produced 0.216
vs 0.159 with a single continuous model. Full details in
[docs/SPEC.md](docs/SPEC.md) sections 5-6 and 48.

`senc2`/`sdec2` stream: each message is encoded and its frame flushed as soon
as it arrives, and `sdec2` decodes and writes each complete frame as it
arrives (no whole-stream buffering). On 1000-message streams the time to the
first output byte drops from the full-stream time to one message: JSON 64 B
fast 507/417 ms -> 15/10 ms (encode/decode), JSON 1 KiB fast 6.4/8.6 s ->
23/15 ms, text 1 KiB smart 15.8/7.0 s -> 16/14 ms, with byte-identical
streams. Session predictor setup is lazy: the predictor is initialised on
the first message with its size hint, directly in sparse mode for messages
up to 32 KiB, so session init drops from 1-53 ms to 0.1-0.5 ms, first-byte
latency on 64 B x 100 streams from 30-137 ms to 2-13 ms, and peak VmHWM from
9.6-11.2 MB to 2.3-5.2 MB (byte-identical streams). `python3
bench/bench_stream.py` (`make stream-bench`) compares the session layer
against zstd streaming (flush per message and continuous, levels 1-19) on
logs, telemetry, JSON and text across 64 B-16 KiB messages and 1-1000
message counts; full results are in [docs/SPEC.md](docs/SPEC.md) item 67.

The SOCKS5 relay (`make socks-test`, 20/20 end-to-end cases) runs one
persistent encoder/decoder per direction; the local relay control channel is
unauthenticated, so it is a local demo only.

## How it works

- **Predictor** (`src/echo.c`): a fixed-point context-mixing model with 18
  model inputs (13 byte-context models including the zero-run model, 5
  per-bit models including two match models), a logistic mixer and two
  APM/SSE stages. Encoder and decoder run the exact same integer arithmetic,
  so the decoder never needs the model. Compiled several times with
  different `-D` flags and rename headers into `max`, `text`, `small`,
  `fast`, `lite`, `long`, `bin`, `nci`, `neural`.
- **PPM-lite** (`src/ppm_lite.c`): byte-level PPM with escape coding,
  exclusion, an APM on the escape decision, a hash context table and a
  pooled symbol store. Update exclusion (profile 32 `ppmv2`) keeps only
  contexts at or above the coding order learning the byte. Geometry scales
  with the declared input size: order 6 / 2^20 pairs / 8 MB pool below
  16 MiB; order 8 / 2^21 / 32 MB at 16 MiB and above; order 10 / 2^22 /
  128 MB above 128 MiB.
- **elza** (`src/elza.c`, `src/elza64.c`): LZ77 with an LZMA-style binary
  arithmetic coder (literals, lengths, distances, four repeat offsets, a
  12-state machine) and a price-metered shortest-path DP parse. Two-stage
  parse: a greedy pass meters real prices, then the DP parses the block; the
  encoder keeps the smallest exact parse over `:N` passes. Codec 3
  (`elzai`/`elzaf`/`elzaib`); codec 4 (`elza64`) uses a 64-bit range coder
  and 2-bit speculative tree/literal decode. `auto` trials `elzaf` on medium
  (128-512 KiB) LZ-friendly binaries (SPEC 60).
- **Aurora** (`src/aurora2.c`): LZ77 with a bt4 match finder and forward DP
  optimal parse (3 iterations, 4 repeat offsets, maxlen 4096) and
  context-modeled static Huffman tables (16 literal contexts, 4 length and
  distance contexts, flat tables maxlen 11/9); two-phase chunked decoder
  (1024 tokens, 3-token match prefetch). Codec 5 (`aurora[:KB]`): 8 MB
  enwik8 2,368,945 B at 11.96 Ir/byte, 105.4 MB/s median CPU decode (range
  91.7-108.4); text.txt 43,936 B at 228-261 MB/s. `aurora:fast` is the
  encode-speed preset (shallower finder, 29-entry length candidates, tail 1,
  1 DP pass on text-like blocks and 2 on binary blocks; same format and
  decoder): 8 MB enwik8 2,380,221 B (+0.48%) at 44.3 s wall median / 33.28 s
  CPU median, decode 110.97 MB/s median CPU; default `aurora` streams are
  byte-identical (SPEC 65).
- **Aurora3** (`src/aurora3.c`): LZ77 + context-modeled static Huffman
  literals + rANS/Huffman command streams (AUR3 container, 8 MB blocks,
  compact header, sparse literal header, two-level literal tables P=9,
  warm-up streams). Codec 8 (`aurora3[:KB]`): SPEC 75 official B=50
  replay 27/42 wins (baseline 7/42; Echo 58.30 MB vs zstd 58.34 MB; 26
  aurora3 wins + x-ray via aurora; 31/42 at idle-box speeds for four
  noisy small files); all 42 files measured (42/42 ok, 33.49-305.88 MB/s
  CPU, median 89.49); enwik8_8m 2,358,898 B (-0.28% vs zstd B=50) at
  88.80 MB/s; text.txt 43,237 B at 218-232 MB/s. Encode is slower than
  `aurora:fast` (25.0-27.2 s vs 12.83 s on 8 MB enwik8; small files much
  slower), so the encode gate is not met; existing codec 5 streams are
  byte-identical (SPEC 73/75).  Profile 44 (`aurora3s`, SPEC 79) is the
  small-file high-ratio fast-decode preset (20 speed-first configs,
  `a3_small_cfgs`, 32 B / 2% allowance, single candidate with rank
  check); it fits zstd B=200 on all 15 target files and wins 20/42 at
  B=200 (gate >=25/42 not met); profile 41/42 streams byte-identical.
- **Aurora4** (`src/aurora3.c`, variant 1): same block codec 8 with raw
  block format version 1 (9-byte header), 64 literal contexts, raw_sel
  up to 31, nt up to 64, 37 new configs, deeper bt parse, min-match-3
  hash chain, DP literal-run length pricing, variant distance buckets
  and a tiny-file fast path; decoder precomputes lit_info_b[256] and
  accepts both raw block versions. Codec 8 (`aurora4`, profile 45):
  SPEC 77 closes the B=5/10/50 ratio gaps on 8 of the 11 losing files
  (obj1, progp, dickens, reymont, mr, ooffice, nci, webster); official
  replay B=5 41/42, B=10 40/42, B=50 38/42; all 8 target files
  decode >=58.93 MB/s; encode 1.5-40x aurora3 (absolute 1.7-163 s); profile 41 streams
  byte-identical; `aurora3.o` built with `-O2 -fno-unroll-loops`
  (smaller, faster decode, final merged LTO binary 1,212,956 B).
- **zfast** (`src/zfast.c`): LZ + canonical Huffman / rANS / tANS fast tier;
  `zf4` shared-bit-container tANS; `zfca` cache-aware MAXDEC.
- **Helix v5** (`src/cli.c`, profile 22 version 5): opt-in
  `helix:KB[:zf4|elza|cm[:DICT_KB[:z]]]` block container with a 20-byte
  header, front-loaded manifest, shared dictionary store (raw or ZF4),
  independently decodable sub-blocks and per-block codec/entropy ids; v1/v2
  block containers and `zfblk` v1 are untouched.
- **Transforms** (`src/numeric.c`, `src/prism.c`, `src/bcj.c`, `src/cli.c`):
  16-bit delta/varint/numeric, prism columnar transform, fixed-width lane
  delta (`fwdelta`), stride transpose, local block coder, executable BCJ
  filters (x86, ARM, ARM-Thumb, ARM64, a.out VAX; `auto` applies them on
  detected executables).
- **Session** (`src/session.c`, `src/proto.c`): ESP/2 framing, sequence
  numbers, 64-slot reorder window, CRC32C + periodic 64-bit transcript
  digests, explicit resync, XOR/GF(256) FEC, lean v4 header.
- **Format stability**: old streams keep decoding; new profiles/codecs are
  added without changing existing ones; non-model optimisations produce
  byte-identical streams. See [docs/SPEC.md](docs/SPEC.md) for the format and
  the full experiment ledger.

## Build and test

```sh
make                 # builds ./echo and ./echo_text (LTO link takes ~4 min on the Pi 4B)
make test            # C tests (coder, proto, session, bcj, ppm) + Python suites
make stress          # CLI property tests + framed-stream fuzz
make socks-test      # SOCKS5 end-to-end cases
make tear-test       # Tear property tests (needs bun; tests/tear/README.md)
make pgo             # profile-guided build (the shipped binary)
```

For fast iteration use a non-LTO build:
`make CFLAGS="-O2 -mcpu=native -std=c11 -Isrc"`.

`make test` runs `codertest` (400,000 random bit sequences), `prototest`,
`sessiontest`, `bcjtest`, `ppmtest`, `prismtest`, `tests/test.py`,
`tests/prism_test.py`, `tests/hdr_fuzz.py` (1,498 cases),
`tests/numeric_test.py` (7/7) and `tests/pturbo_test.py`.
`make tear-test` runs the Tear property suites (18 tests, ~58-78 s under load;
see [tests/tear/README.md](tests/tear/README.md)), including PTB1 block
independence, structured ESP/2 corruption, a stateful session model and
roundtrip + corruption coverage for every shipped codec. `./echo_text` is
the same CLI built with the text-tuned predictor object; `esp32/` has the
ESP32-S3 port and measured MCU profiles.

Benchmark scripts:

| script | what it measures |
|---|---|
| `python3 bench/bench_scorecard.py` | 17-dimension Echo vs zstd scorecard (16 wins / 0 losses / 1 tie) |
| `python3 bench/bench_matrix.py` | core-pinned, thermally logged matrix: exact sizes, wall medians, true VmHWM (`bench/bench_hwm.c` LD_PRELOAD), CSV/JSON, contention reporting |
| `python3 bench/bench_pareto.py` | standard-corpus Pareto (size, encode, decode, RSS vs zstd levels); corpora in `corpora/` (not bundled) |
| `python3 bench/bench_budget.py` | budget-selector replay: Echo vs zstd at matched speed budgets on the 42-file portfolio (Canterbury+Calgary+Silesia+8 MiB enwik8); exact sizes, in-process speeds, JSON cache, pinned to one CPU by default |
| `python3 bench/gen_hunt.py [outdir]` | deterministic A6 hunt workloads (timestamps, telemetry records, ramps, negative classes); default `/tmp/hunt` |
| `python3 bench/bench_monitor.py <cmd>` | SoC temperature, frequency and throttle logging around a command |
| `python3 bench/bench_messages.py` (`make messages`), `bench/bench_numeric.py` (`make numeric`) | session-message and numeric-profile benchmarks |
| `python3 bench/bench_stream.py` (`make stream-bench`) | streaming latency/throughput: Echo session layer (senc2/sdec2, fast/smart, chdr4 or `--chdr 3` v5/`senc3`) vs zstd streaming (flush/stream, levels 1-19) on logs/telemetry/JSON/text, 64 B-16 KiB x 1-1000 messages; per-message and first-byte latency, throughput, overhead, VmHWM. Default matrix is modest (4 classes, 64 B/1 KiB x 1/100 messages, zstd -1/-19, harness + CLI); widen with `--sizes`, `--counts`, `--zstd-levels all`, `--no-cli`/`--no-harness` (full runs in SPEC 67; v5/SPEC 74 used 64 B-1 MiB with `--chdr 3`) |

`bench/bench_matrix.py` defaults are modest (tests/data text/json/telemetry/
binary, `zfast`+`auto`, zstd -1/-19, 3 reps, 16 MB cap) so it can run
alongside other work; widen with `--files`, `--corpora`, `--profiles`,
`--zstd-levels`, `--reps`.

## Documentation

| file | contents |
|---|---|
| [AGENTS.md](AGENTS.md) | build/test commands, source map and contribution invariants |
| [docs/ALGORITHMS.md](docs/ALGORITHMS.md) | how each codec works and why |
| [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) | architecture audit, measured reference envelope, candidate designs and research gates |
| [docs/OBJECTIVE.md](docs/OBJECTIVE.md) | the envelope goal and the rules for what counts as progress |
| [docs/GOALS.md](docs/GOALS.md) | goal ledger (achieved: B1 Aurora, B2 Prism, B4 Helix, B6 neural; B5 re-run with Aurora/ZF5/ZF6, closed with evidence; B0 support active) |
| [docs/SPEC.md](docs/SPEC.md) | format design + every experiment, integrated or rejected, with numbers |
| [docs/PERFORMANCE.md](docs/PERFORMANCE.md) | measured vs zstd tables, ratio/speed surface, peak RSS |
| [docs/STATUS.md](docs/STATUS.md) | current verified state and open items |
| [docs/HUNT.md](docs/HUNT.md) | A6 hunt log: 10x-6,558x on timestamps/telemetry/ramps, negative classes, entropy bound |
| [docs/EXPERIMENTS.md](docs/EXPERIMENTS.md) | measurement protocol and running experiment log |
| [docs/RESEARCH.md](docs/RESEARCH.md) | open research directions, closed directions, literature |
| [docs/ROADMAP.md](docs/ROADMAP.md) | priorities and current bottlenecks |
| [docs/STRESS_RESULTS.md](docs/STRESS_RESULTS.md) | stress, fuzz and robustness results |
| [docs/README.md](docs/README.md) | documentation index |
| [corpora/README.md](corpora/README.md) | standard external corpora (not bundled) |
| [tests/tear/README.md](tests/tear/README.md) | Tear property tests |
| [esp32/README.md](esp32/README.md) | ESP32-S3 porting guide, measured MCU profiles and ESP-IDF firmware |
| [esp32/idf/README.md](esp32/idf/README.md) | ESP-IDF v5.3 firmware: build, flags, PSRAM wrapper, on-device benchmark |

## Compatibility

- The container header is versioned; decoders reject unknown versions,
  unknown codecs and unknown BCJ filter ids cleanly instead of misdecoding
  (e.g. old decoders reject
  profile 34/35 with "unknown profile N", codec 4 and Helix v5 with "block
  decode failed").
- Adding a profile or block codec never changes the bytes of an existing
  one; non-model optimisations produce byte-identical streams (verified
  against the old binary and the golden sizes).
- The 5-bit 8-byte header covers profiles 0-31; profiles 32+ use the compact
  container with a full-byte profile field.
- Corrupt input is handled by explicit checks (digests, bounds checks) and
  fuzz-tested; `make test` includes the corruption suites and Tear includes
  mutated-stream/session no-crash and structured corruption properties.
- x86-64 functional validation: the tree cross-builds with
  `gcc-x86-64-linux-gnu` and the full suite passes under `qemu-x86_64`; CLI
  stream sizes are byte-identical to ARM (correctness only, not speed;
  SPEC 41).
- ESP/2 v4 lean header (`chdr4`) and v5 session header (`senc3`/`chdr5`)
  are opt-in; v2/v3/v4 parsing and outputs are untouched. Old decoders
  reject v4/v5 with `ECHO_ERR_MAGIC` while still decoding v2/v3/v4
  byte-exactly. v5 short frames carry implicit seq/stream/plain_len for
  reliable in-order transports; CRC, SYNC, digest and FEC frames carry
  explicit seq (v5 CRC mode carries it on every frame). The v6
  full-profile preamble (`0xE7 | profile(8) | flags(8)`) carries profile
  ids > 31 (fastrec 55); old decoders reject 0xE7/0xE8 with
  `ECHO_ERR_MAGIC`. At 64 B telemetry the fastrec CM payload alone (0.070)
  still trails zstd -19 stream (0.066) - a model payload gap, not header
  overhead; the four-class mean now beats zstd (-2.4%).

## Limitations, plainly

- **Decode speed of CM/PPM.** The predictor profiles decode 0.4-0.9 MB/s
  (CM; `max` 0.41-0.45 MB/s on enwik8 8 MB after SPEC 98) and 1.19-1.96 MB/s (PPM) vs zstd -19's 34-104 MB/s - roughly 100x
  slower. `cmfast` (profile 40, SPEC 72) is the fast CM/PPM opt-in point:
  1.22-4.04 MB/s CPU decode (median 2.19) at zstd -19/-22-class size on
  20 of the 22 baseline losing files (all except mozilla/samba; x-ray
  1.22 MB/s), lifting B=1 replay to 40/42 and B=2 to 32/42 (35/42 in a
  quieter run); it is not eligible at B=5/10 (needs >=5 MB/s), where the
  tier stays 20/42. The fast tier is the zstd-class speed point (~230-350 MB/s
  decode vs zstd -1 ~600 MB/s; encode ~350 vs ~476 MB/s). `elza`/`elza64`
  close the ratio-optimal gap to 3.5x: zstd -19-class size at 24-26 MB/s
  single-thread (`elzai`) or 30-86 MB/s CPU-time (`elza64`) vs zstd -19's
  37-146 MB/s; `elza` encode is slow (0.01-0.07 MB/s; `elzaf` 0.215 MB/s
  at +1.4% size). CM decode 10 MB/s at zstd -22-class size is proven
  unreachable (structural per-byte cost); 3x CM decode at <=1% size loss
  is a boundary result (2.55x at +0.57%).
- **Fast CM/PPM at >=20-50 MB/s (`fppm`, profile 49, SPEC 84).**
  The new codec 9 / profile 49 `fppm` does not meet its gate: the
  42-file aggregate is 58,483,420 B vs zstd -19 56,694,745 B (+3.15%,
  smaller on 24/42 files), and only 6/42 files decode at >=20 MB/s
  (1/42 at >=50 MB/s).  Mode 0 (pure PPM) beats zstd -19 by 5-15% on
  text (dickens -6.2%, mr -14.7%, osdb -6.5%, x-ray -6.4%, alice29
  -9.6%, book1 -10.8%) but decodes at 1.4-6.5 MB/s (284.1 Ir/byte on
  alice29); mode 1 (LZ77 + matched-literal) decodes at 12-62 MB/s but
  loses 8-31% on the binary targets (samba +15.4% @21.88, xml +23.1%
  @41.47, mozilla +9.95% @14.66, nci +31.0% @61.98, kennedy +8.2%,
  ptt5 +12.2%).  Official replay 235/294 = 79.9% (unchanged from
  master 81314fe7; fppm chosen 0 times at every budget, 0 cells
  flipped).  Shipped opt-in as a measured negative result and a base
  for future work.
- **Streaming telemetry (`fastrec2`, profile 56, SPEC 99).** The
  same-key residual transform only helps repeated-key line-oriented
  records (telemetry): logs, json and text are byte-identical to
  `fastrec` (no gain, no loss), and the 32-slot cache adds ~22 KB of
  heap.  Decode is ~3% more instructions overall (decode_byte +1.95%,
  encode_byte +2.47%) and wall-clock decode is within noise; the
  transform is a bijection on all 256 bytes, so arbitrary input still
  roundtrips exactly.  Opt-in only (no auto trial).
- **B=200 small-file decode speed.** `aurora3f` (profile 42, SPEC 78)
  meets the ratio gate on all 18 target files (smaller than zstd's
  B=200 selection) but not the speed gate: official B=200 replay 14/42
  wins (baseline 11/42; +pic/ptt5 via aurora3 38,316 B at 272.4/279.7
  MB/s and trans via aurora3f 16,961 B at 202.4 MB/s), far short of
  >=25/42.  `aurora3s` (profile 44, SPEC 79) and `aurora3s46`
  (profile 46, SPEC 81) fit zstd's B=200 selection on all 15 / 10
  remaining target files, and the new nd1 decoder loops (`fused2` /
  `fused3`) plus the 4-context literal table lift the final-LTO
  official B=200 replay to 22/42 wins (baseline 20/42; +2 flips:
  alice29 49,057 B at 220.10 MB/s via aurora3s46 and asyoulik 45,009 B
  at 208.28 MB/s via aurora3s), still short of >=25/42.  The 8
  remaining target files need 1.00-2.24x decode speedups (paper1
  1.00x at 199.85 MB/s, progc 1.03x, paper3 1.15x, paper6 1.26x,
  cp.html 1.35x, geo 1.60x, paper4 2.03x, fields.c 2.24x).  The
  non-LTO binary (983,604 B) measured 23/42 at B=200 (paper1 210.12
  MB/s); the LTO binary (1,249,820 B) is 5-10% slower on small-file
  decode in interleaved A/B (code layout/icache).  The small-file cost
  is dominated by table build and cold-cache/process overhead (decode
  8.98-14.65 Ir/byte on the 10 targets; VmHWM decode 2,272-2,528 KiB
  vs zstd -19 decode 2,380-2,424 KiB).  With `aurora5` (profile 47,
  SPEC 82) the official replay is 234/294 = 79.6%: B=1/2/5/10/50 are
  all 42/42 (samba and xml flip via aurora5, mozilla B=50 via
  aurora5), B=200 is 24/42 (mozilla flips via `zf5:1048576`
  17,986,491 B at 286.71 MB/s; xml flips via aurora5 452,617 B at
  253.74 MB/s; alice29/asyoulik via aurora3s46/aurora3s), B=600 0/42.
  samba B=200 is unreachable: at >=200 MB/s zstd -19 (3,897,788 B,
  218.0 MB/s) is eligible and Echo's fastest >=200 MB/s profile on
  samba is aurora3f at 4,830,376 B (252.7 MB/s), 24% larger; aurora5
  decodes samba at 62-65 MB/s and `zf5:1048576` is 4,894,484 B.  With
  `zf5:65536` (SPEC 83) geo flips (68,174 B vs zstd 68,426 B), so the
  merged-master official B=200 replay is 25/42 (235/294 = 79.9%).
  SPEC 85 adds byte-identical aurora3 decoder speedups (Ir -3.0 to
  -6.1%, CLI CPU time 5-15% faster) but the official B=200 replay on
  the merged LTO binary is still 25/42 under load ~5-7 (paper1
  200.61 MB/s in an earlier reps-5 run = 26/42 on the new-master cache;
  A/B ratios applied to the quiet-box cache_p83 numbers predict paper1
  ~230 and progc ~223 MB/s = 26-27/42), far short of >=30/42.  The
  remaining targets need 1.09-2.14x (paper3 1.09x at 183.17 MB/s,
  paper6 1.34x, cp.html 1.45x, geo 1.67x, fields.c 2.03x, paper4
  2.14x); even warm, fields.c 179.5, paper4 162.6 and geo 131.6 MB/s
  are below 200.  The literal loop (geo 11.25 Ir/literal, 8-cycle
  serial chain) and the fused3 data-dependent branches (fields.c:
  se!=0 261, run&1 247, run&2 187, asm slow 164 mispredicts) dominate;
  the existing warm streams execute only nd1/huff paths, so fused3 is
  cold on the first decode.  SPEC 88 adds `aurora6` (profile 52), a new
  opt-in small-file codec at >=200 MB/s decode and zstd -19-class ratio:
  the official B=200 replay on the merged-head LTO binary is **30/42
  wins** (baseline 25/42; 5 flips: paper1 17,555 B at 251.95 MB/s,
  paper3 17,175 B at 230.33, paper6 12,703 B at 233.77, progc 12,748 B
  at 250.70, cp.html 7,672 B at 258.98; measured while a sibling LTO
  build was active, so conservative), meeting the >=30/42 gate;
  fields.c (2,992 B at 161.59 MB/s; 195.61 pre-merge) and paper4
  (5,298 B at 174.82 MB/s; 179.54 pre-merge) are below 200 MB/s and
  remain losses, and paper2/progp/obj1/obj2/sum lose on size.  SPEC 91
  adds profile 53 `aurora6x` (selectable pair code/bitmap) and
  byte-identical decoder speedups: the official B=200 replay on the
  merged-head LTO binary is **33/42 wins** (baseline 30/42; 3 flips:
  paper4 5,294 B at 201.30 MB/s vs zstd 5,520 B at 200.12, fields.c
  2,983 B at 232.29 vs 3,015 B at 217.52, obj1 9,801 B at 206.77 vs
  9,829 B at 200.28; paper4's margin is thin and the box was loaded, so
  even a noise loss leaves 32/42 with fields.c and obj1 flipped).
  SPEC 89
  adds the opt-in `aurora3s16` and
  `zf5bcj2` tokens and byte-identical zf5 table-build / super_tab
  speedups: paper1 `aurora3s16` 17,608 B at 196.89 MB/s in the official
  replay (1.6% short of 200 under load ~9-10; interleaved min 207.7
  MB/s predicts a flip on a quiet box = 26/42), progc 12,789 B at 182.5
  MB/s interleaved min; SPEC 89's own official B=200 replay was 25/42
  (no new flips in the loaded run), below its >=30/42 gate.  The other
  near-miss targets need 1.10-1.83x or 12-2,719 B (paper2 -152 B,
  progp -48 B, obj2 -2,719 B or 1.83x, sum -1,920 B or 1.74x, obj1
  1.14x).  SPEC 90 adds the opt-in `aurora3s27` profile (raw_sel 27
  learned-cmap literals, fused27 decoder) and closes the B=200 ratio
  gaps on paper2 (27,525 B vs zstd 27,557, @196.2 MB/s under load /
  207.6 quiet) and progp (10,426 B vs 10,448, @212.8 under load / 243.3
  quiet); the merged-head official B=200 replay is 34/42 wins measured
  under load (master baseline 33/42; +progp; paper2 196.2 under load /
  207.6 quiet = 35/42 quiet-box), meeting the >=29/42 gate and flipping
  2 of the 4 targets.  obj2 (aurora3s27 71,598 B, +1,385 B, 195.9 MB/s
  quiet) and sum (aurora3s27 11,209 B, +108 B, 153.0 MB/s quiet) remain
  losses; paper5, grammar.lsp, xargs.1, dickens and samba remain
  losses; paper1/progc/paper3/paper6/cp.html win via aurora6 and
  fields.c/paper4/obj1 via aurora6x (SPEC 88/91).  SPEC 96 verifies the
  merged master 889c3e30 end-to-end on a fresh LTO build (./echo
  1,204,772 B, 111,652 B below zstd; make test, Tear 18/18, scorecard
  16/0/1, corpora identical to SPEC 75) and records the official B5
  replay on the merged binary: **246/294 = 83.7%** (B=1/2/5/10/50 all
  42/42, B=200 36/42, B=600 0/42; previous official 243/294 = 82.7%).
  The B=200 wins include paper2 (aurora3s27 27,525 B @209.69 MB/s,
  300-rep min at load 2.69), progp (aurora3s27 10,426 B @228.61,
  100-rep min at load 2.53) and sum (aurora6bcj 11,074 B @231.76 MB/s,
  50-rep min at load 3.8; SPEC 97); paper1 flips to aurora3s46 17,541 B
  @215.23, and the other borderline cells hold with interleaved 50-rep
  min decode CPU (paper3 17,175 @247.48, paper4 5,294 @207.59, fields.c
  2,983 @218.63, obj1 9,801 @210.82, lcet10 121,004 @254.02, asyoulik
  44,908 @225.14, bib 30,436 @217.73, news 120,529 @204.51, book2
  174,392 @226.41, plrabn12 168,158 @215.41, geo 68,174 @218.80).  The 6
  remaining B=200 losses are obj2 (aurora3s 72,932 vs zstd 70,213),
  paper5/grammar.lsp/xargs.1/dickens (zstd does not serve B=200) and
  samba (unreachable per SPEC 82); winnable ceiling 246/294 = 83.7%,
  reached.
  SPEC 97 adds the opt-in `aurora6bcj` token (aurora6 profile 52 +
  SPARC BCJ filter id 7 in the existing BCJ wrapper container) and
  flips canterbury/sum: 11,074 B (zstd B=200 11,101, -27 B) at 227.62
  MB/s CPU on the official B=200 replay (LTO binary, CPU 2, reps 25,
  load ~6; 216.05 MB/s at load 9.2).  The filter converts SPARC CALL
  disp30 words in ELF executable sections only (SWAR skip; 11.8 us /
  3,252 MB/s on sum); `bcj_detect_sparc` is separate from `bcj_detect`
  so existing profiles and `auto` stay byte-identical (244 comparisons:
  sum/obj2 full x 26 profiles + 6 tests/data 16 KiB slices x 32
  profiles, 0 diffs).  obj2 remains a recorded
  negative result: aurora6bcj 73,222 B (+3,009 B vs zstd 70,213) at
  312-328 MB/s; best fast profile aurora3s27 71,598 B (+1,385 B) at
  179.8-195.9 MB/s; full aurora3 70,171 B at ~113 MB/s; aurora4 69,033
  B at ~100 MB/s; 68k BCJ prototype, byte-plane split, CODE/rest and
  CODE0/CODE1-14 splits, raw_sel config sweep (best 70,171-70,738 B at
  ~100-113 MB/s) and parse sweeps all fail the >=200 MB/s + <=70,213 B
  gate; xz -9e reference 61,464 B (best lc=1,lp=1,pb=1 61,148 B) shows
  the gap is the entropy coder.  SPEC 102 verifies the merged master
  c995e63c (PR #51 SPEC 95 encode speed + #50 SPEC 94 lzma2) end-to-end
  on a fresh LTO build: ./echo 1,307,172 B (9,252 B below zstd
  1,316,424 B), make test RC=0 (954 ok lines, tests/test.py 2681 cases
  0 fails), Tear 18/18, scorecard 16 wins / 0 losses / 1 tie, corpora
  identical to SPEC 75/96 (Canterbury 404,790, Calgary 789,636, enwik8
  8 MB 2,082,697; Silesia/enwik8 100 MB unchanged since auto is
  untouched).  Official B5 replay on the merged LTO binary with the full DEFAULT_ECHO
  portfolio (now incl. lzma2/lzma2blk): **246/294 = 83.7%** (B=1/2/5/10/50
  all 42/42, B=200 36/42, B=600 0/42); lzma2 is chosen at B=1/2 on 5
  files, B=5 on 8, B=10 on 17 and B=50 on 8, lowering echo bytes at
  B=1/2/5/10/50/200 to 50.52/50.52/51.70/52.40/54.54/66.94 MB (was
  51.87/51.88/53.33/54.44/55.09/66.99 MB), with no B=200 change (lzma2
  cannot serve B=200: nci 1,435,061 @163.44, obj2 67,036 @32.44, samba
  @72.25).
- **Memory on small inputs.** Peak RSS is below zstd at 512 B-16 KiB
  with the shipped PGO build (2,292/2,276/2,784 KiB vs 2,488/2,628/2,884 KiB
  at zstd -19; encode+decode max, best of 3, SPEC 62); the fresh LTO
  (non-PGO) build measures 2,608/2,660/2,928 KiB vs zstd -19 2,500/2,632/2,872
  KiB, slightly above zstd at those sizes (SPEC 68).  Higher at 64 KiB
  (9,340 PGO / 9,364 LTO vs 3,916/3,788 KiB), roughly matched at
  400 KiB (11,484 vs 11,968 KiB in the latest scorecard; 11,572 vs 12,036
  in SPEC 49) and lower on large ones (enwik8: 334 MB vs 850 MB at zstd -22).
  The fast profiles use ~1.9 MB at 16/64 KiB, below zstd. At matched memory
  budgets on the 42-file portfolio echo wins the size aggregate (128 MiB cap
  55.1 vs 59.1 MB; 64 MiB 31.0 vs 64.7 MB, 40/42 served; 16 MiB 23.4 vs
  76.8 MB, 34/42 served).
- **What is out of reach.** Universal 3x is impossible
  (`bench/proof_impossible.py`: random.bin 200,000 B, entropy 7.999 bits/B;
  zstd -19 200,019 B; 3x would need 66,673 B, below entropy). 10x ratio only
  exists where zstd is already 10x above entropy; the 10x-6,558x factors are
  class-specific (regular-interval timestamps/counters, fixed-size telemetry
  records and ramps; high-entropy fields or non-ramp float columns dilute
  below 10x). B3 Crystal's semi-static/two-pass gate is not met (adaptive
  PPM meets size but decodes 1.1-1.4 MB/s; every semi-static model source
  tested fails the size gate; SPEC 56). The general-purpose level ladder is
  still a gap: Echo is a family of named profiles plus `auto`, not a
  zstd-style -1..-22 ladder ([docs/OBJECTIVE.md](docs/OBJECTIVE.md),
  [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)). The B5 envelope-selector
  gate (>=90% of speed/ratio budget points won on the 42-file portfolio) is
  not met: 76/294 = 25.9% of CPU decode budget points (B=1..10 18/42 each,
  B=50 4/42, B=200 0/42, B=600 0/42); re-run with Aurora (SPEC 63) gives
  87/294 = 29.6% (B=1..10 20/42 each, B=50 7/42, B=200 0/42, B=600 0/42;
  Aurora aggregate 58,619,050 B vs zstd -19 56,694,745 B, +3.4%, decode
  median 62 MB/s). At B=50 zstd -19 is 56.69 MB vs Echo 61.08 MB (+4.7%),
  at B=200 zstd serves 38/42 (69.34 MB) vs Echo 17/42 (18.76 MB, 0 wins),
  at B=600 neither tool serves any cell; selector tokens are lab-only,
  `bench/bench_budget.py` is landed (SPEC 55, SPEC 63). With ZF5 in the
  official replay (SPEC 66) B=50 Echo is 60.42 MB (zf5 chosen on 4 files,
  wins still 7/42), B=200 is still 0/42 (CLI decode 22.3-283.1 MB/s,
  median 118.0, >=200 on 2/42) and the total is 87/294 = 29.6%; with the
  in-process zf5 speeds B=200 is 9/42 wins and 33/42 served (96/294 =
  32.7%). The SPEC 69 ZF5 decoder overhead reductions shipped in profile
  38 / codec 6: official replay 87/294 (0/42 B=200 wins) -> 92-94/294
  (5-7/42 B=200 wins; best 94/294 at load ~10, 92/294 at load 12.4),
  in-process 256.2 MB/s aggregate / 10.09 Ir/byte on enwik8 (was 10.39);
  the >=96/294 official gate was not reached in a single run under
  shared-box load (the 5 borderline files moved 163-202 MB/s). ZF6
  (SPEC 70) ships as an opt-in profile 39 (`zf6`) / block codec 7
  (`zf6blk[:KB]`): 76,367,733 B (-2.75% vs zstd -1) at 451.3 MB/s
  aggregate in-process decode (four runs 435.3/486.8/399.6/467.3; 41/42
  >=200, 2-5/42 >=600) vs same-method zstd -1 257.9-342.4 MB/s (median
  271.5; B5 cache 264.4 MB/s, 0/42 >=600); the absolute >=600 MB/s gate
  is not met under the shared-box load, so ZF6 is opt-in (no auto trial).
  B5 replay with zf5+zf6 (measured on the pre-SPEC-69 tree, zf5 at SPEC
  66 speeds): official CLI decode-CPU 91/294 = 31.0% (B=200 4/42 wins:
  book1, mr, reymont, webster; B=600 0/42, both tools serve 0),
  in-process 98/294 = 33.3% (B=200 11/42 wins incl. sao and x-ray; B=600
  0/42 wins, Echo serves 4/42 vs zstd 0/42); with SPEC 69's faster zf5
  the merged replay is at least SPEC 69's 92-94/294 official / 96/294
  in-process plus the ZF6-only wins.  With cmfast (SPEC 72) the official
  CLI decode-CPU replay is 124/294 = 42.2% (B=1 40/42, B=2 32/42, B=5/10
  20/42, B=50 7/42, B=200 5/42, B=600 0/42; baseline 92/294 = 31.3%;
  a quieter run gave B=2 35/42 and 126/294 = 42.9%); the 90% B5 gate is
  still not met.  With aurora3 (SPEC 73) the B=50 tier was 30/42 wins
  (baseline 7/42; Echo 60,354,503 B vs zstd 58,336,774 B; 28/30 measured
  files won by aurora3 at >=53.95 MB/s decode; Silesia aurora3 not
  measured).  The SPEC 75 official replay with the full DEFAULT_ECHO
  portfolio (all 42 files, including Silesia aurora3, after the aurora3
  decoder fix) is 186/294 = 63.3% (B=1 41/42, B=2 41/42, B=5/10 33/42,
  B=50 27/42, B=200 11/42, B=600 0/42; Echo serves 39/42 at B=200 and
  18/42 at B=600, zstd 38/42 and 0/42).  B=50 is 27/42 vs SPEC 73's
  30/42: Silesia aurora3 is now measured (sao becomes a win; dickens,
  mr, ooffice, reymont, xml lose by size; mozilla/nci/samba/webster are
  covered by aurora and lose), and four small files (geo, paper2,
  paper4, grammar.lsp) fell below 50 MB/s in the replay under load
  (33.49/42.15/47.28/41.34) while direct idle-box min-of-7 measurements
  give 72.93/77.25/84.09/55.54 MB/s; their aurora3 sizes beat zstd B=50,
  so at >=50 MB/s B=50 would be 31/42 and overall 190/294 = 64.6%.
  B=600 ceiling: raw in-process memcpy on Silesia is 2,127-2,790 MB/s
  min (2,011-2,751 median; enwik8_8m 2,454/2,326), so the hardware
  memcpy ceiling is 2.0-2.8 GB/s, not 600 MB/s; CLI raw decode is
  675-721 MB/s on large Silesia files, the fastest compressed profiles
  are below 600 MB/s (zf6 451 MB/s in-process), and zstd serves 0/42 at
  B=600, so no B=600 cell can be won under the both-serve-and-smaller
  rule.  With aurora3f (SPEC 78) the official replay is 190/294 = 64.6%
  (B=50 31/42; B=200 14/42).  With aurora4 (SPEC 77) the official replay
  (merged master bbe00ad8 + aurora4, 21 profiles incl. cmfast2, aurora3f
  and aurora4) is 215/294 = 73.1%
  (B=1 41/42, B=2 41/42, B=5 41/42, B=10 40/42, B=50 38/42,
  B=200 14/42, B=600 0/42); the 90% B5 gate is still not met.
- **Known losses and costs.** Calgary is 18/18 vs zstd's best point:
  obj1 8,800 vs 9,832 B via the a.out VAX BCJ filter and obj2 66,281 vs
  70,217 B via the bounded `elzaf` auto trial, which costs +44% encode CPU
  and +344 KiB VmHWM on obj2 (SPEC 60). Silesia nci is a loss vs
  zstd --ultra -22: auto 1,614,070 B vs 1,579,587 B (+2.2%); the earlier
  "-3.1% vs zstd -22" claim compared against zstd -19 (1,664,988 B)
  (SPEC 68).
  `elza`'s block independence costs size at 100 MB+ (+11.3% vs zstd on
  enwik8). `long` costs up to ~220 MB more table memory than `ppmv2` at
  large inputs and decodes slower on 1 GB (1,139 vs 840 s). `nci` is opt-in
  because enwik8 is +12.2%. Helix v5's shared-dictionary paths for elza and
  CM miss the <=1% size gate (+4.0% elza 2 MB blocks with a 64 KB ZF4
  dictionary; +5.5% CM 2 MB blocks); the ZF4 fast tier is what meets the
  gate. `fwdelta` targets fixed-width binary columns and is not a general
  text codec; on hunt rows where the old winner was already better
  (ts32_1hz 41 B, tsrec8 52 B, etc.) strict-< keeps the old encoding.
  `prism` skips inputs > 4 MiB or with NUL bytes; the 5x-vs-zstd-19
  alternative is out of reach because zstd -19 is already 1.8-3.5x above the
  per-column entropy floor; peak RSS is ~31 MB on tele2/numeric/logs/csv
  (9.3 MB telemetry).
- **Aurora3 trade-off.** `aurora3` (profile 41, SPEC 73/75) is explicit
  opt-in (not in `auto`): on the SPEC 75 official B=50 replay it wins
  27/42 files (baseline 7/42; 26 aurora3 wins + x-ray via aurora; Echo
  58.30 MB vs zstd 58.34 MB), with 32 files choosing aurora3; four small
  files (geo, paper2, paper4, grammar.lsp) are size wins but fell below
  50 MB/s under replay load (idle-box 72.93/77.25/84.09/55.54 MB/s), so
  at idle-box speeds B=50 is 31/42.  Silesia aurora3 is now measured:
  sao wins, while dickens, mr, ooffice, reymont and xml lose by size
  and mozilla/nci/samba/webster are covered by aurora and lose.  Encode
  is slower than `aurora:fast` (8 MB enwik8 25.0-27.2 s wall/CPU vs
  12.83 s; paper5 0.593 s vs 0.0137 s; grammar 0.90 s vs 0.0105 s;
  book1 7.2 s vs 0.862 s; kennedy 11.94 s vs 1.596 s), so the encode
  gate is not met.  SPEC 75 fixed two decoder correctness bugs (the
  previous-length context bucket and 24-bit src_off truncation) with
  byte-identical encoder output; all five previously failing Silesia
  files now roundtrip.  Existing codec 5 streams are byte-identical.
- **Aurora4/5/6 encode speed (SPEC 101).** Encoder-only, byte-identical
  speedups (no format, decoder or profile geometry change; every
  existing profile produces the same bytes as master 889c3e30) reach
  >= 2x encode CPU-time vs master 889c3e30 on every target: enwik8
  8 MiB aurora4 59.942 -> 26.859 s (2.23x), aurora5 138.821 -> 48.272 s
  (2.88x); 42-file portfolio subset (dickens/mr/osdb/reymont/ptt5)
  aurora4 353.92 -> 160.35 s (2.21x), aurora5 450.59 -> 178.12 s
  (2.53x); 42-file portfolio aurora6 38.42 -> 17.42 s (2.21x),
  aurora6x 39.14 -> 17.16 s (2.28x); 0 diffs.  Encode is still slower
  than zstd/xz at equivalent ratio on enwik8 8 MiB: new aurora4
  26.859 s vs zstd -19 19.13 s (1.40x), zstd --ultra -22 19.25 s
  (1.39x), xz -9 14.93 s (1.80x); new aurora5 48.272 s vs zstd -19
  2.52x, zstd -22 2.51x, xz -9 3.23x.  aurora6/aurora6x still fall
  back to raw above 1 MiB (A6_DP_MAX).  The aurora3.c changes also
  fixed two latent valgrind-found bugs (nz_off compaction, st->nz
  init); the aurora6.c ll range fill is clamped to 65536 entries
  (valgrind-found overflow).
- **Aurora4 trade-off.** `aurora4` (profile 45, SPEC 77) is explicit
  opt-in (not in `auto`): it wins 8 of the 11 aurora3 B=5/10/50 losses
  (obj1, progp, dickens, reymont, mr, ooffice, nci, webster) and lifts
  the official replay to B=5 41/42, B=10 40/42 and B=50 38/42
  (from 33/42 and 27/42 in SPEC 75; 31/42 at B=50 with aurora3f);
  xml, samba and mozilla remain losses (best aurora4 465,287 /
  4,073,014 / 15,371,398 B vs zstd 452,941 / 3,897,788 / 15,065,760 B).
  Encode is slower than aurora3 (SPEC 77: 1.5-2.4x on
  obj1/progp/dickens/reymont/mr/ooffice, ~12x webster 163 s vs 13 s,
  ~40x nci 121 s vs 3 s; absolute 1.7-163 s; tiny files 1.9-3.0 s vs
  0.1 s); SPEC 101 cut aurora4 encode CPU 2.23x vs master 889c3e30 on
  enwik8 8 MiB (59.942 -> 26.859 s) and 2.21x on the 42-file portfolio
  subset at byte-identical output.  Profile 41 streams are
  byte-identical; the decoder accepts both raw block versions; merged
  LTO binary 1,212,956 B (103,468 B below zstd 1,316,424 B).
- **Aurora fast trade-off.** `aurora:fast` is explicit opt-in (not in
  `auto`): 8 MB enwik8 +0.48% size at 44.3 s wall median (33.28 s CPU) vs
  `aurora`'s 231 s wall (SPEC 61, load 12-14), decode CPU-time unchanged
  (110.97 MB/s median, load ~8) but the fast stream's decode Ir is 13.04 vs
  11.96 Ir/byte (+9.0%) because the 1-DP parse emits more tokens/literals.
  Text-like blocks (>=90% printable ASCII/whitespace) use 1 DP pass; binary
  blocks use 2 DP passes to avoid large regressions (1 DP pass was +34.0% on
  kennedy.xls, +5.6% on ptt5/pic, +4.0% on geo, +2.08% on osdb, +1.04% on
  sao). On binary files the speedup is smaller (~1.3x CPU on kennedy) and
  sizes are close to or better than `aurora` (kennedy -2.87%); the 29-file
  Canterbury+Calgary spot check is within +1.21% (worst canterbury/sum),
  Silesia nci +1.11%, xml +0.27%, osdb +0.42%, sao +0.36%, ooffice
  +0.17%, reymont +0.93%, x-ray +0.04%, mr +0.17%, dickens +0.54%,
  samba +0.40%, webster +0.55%, mozilla +0.90%; all 42 portfolio files are
  within +1.21% (worst canterbury/sum).
- **Security.** No encryption or authentication; run under TLS/QUIC. The
  compact profile has no integrity field and assumes reliable transport; use
  robust/ESP/2 on untrusted links. CRC is verified after the decoder has
  consumed the frame into its model, so a corrupt frame forces resync (no
  rollback). The SOCKS5 relay control channel is unauthenticated (local demo
  only).
- **ESP32-S3.** A real ESP-IDF v5.3 firmware project lives in `esp32/idf/`
  (SPEC 87, 2026-12-24): it compiles the unmodified predictor sources three
  times (`tiny`/`balanced`/`max`), embeds the three `tests/data/` corpora,
  allocates predictor tables in PSRAM and runs Echo + zstd 1.5.7 (levels
  1/3/19) on the chip; the image builds to 1,548,816 B. On-device numbers
  are **not yet measured**: the attached ESP32-S3's flash stopped responding
  before the image could be written (flash ID 0x1f/0xffff, status 0x1f1f,
  erase hangs) and the board then disconnected from USB; the XIAO never
  enumerated. Host-measured MCU profiles (SPEC 71, 2026-12-23): `balanced`
  keeps 93.5-98.4% of full compression at 1.68 MiB per predictor
  (1.42-1.51x faster than full on the Pi 4B); `tiny` is 0.78 MiB at
  +11.7-32.0% size; `max` is 3.20 MiB at +0.0-2.1%; `full` (22.83 MiB)
  does not fit 8 MB PSRAM.  The new codecs
  (prism/fwdelta/zf5/zf6/aurora/elza64/neural) are reachable in the host MCU
  build but not MCU-tuned; `auto` picks them, so the MCU benchmark uses
  the explicit `max` profile.

## Layout

| path | purpose |
|---|---|
| `src/` | codec sources: predictor, codecs, session layer, CLI |
| `tests/` | C test programs, Python suites, Tear property tests |
| `tests/data/` | test and benchmark corpora used by the suites and bench scripts |
| `bench/` | benchmark, corpus-generation and monitoring scripts |
| `tools/` | table generator and debug programs |
| `docs/` | objective, spec, performance, status, hunt, architecture, algorithms, experiments, research, roadmap |
| `corpora/` | standard benchmark corpora (not bundled; see `corpora/README.md`) |
| `esp32/` | ESP32-S3 porting guide, measured MCU profiles and ESP-IDF firmware (`esp32/idf/`) |

See [AGENTS.md](AGENTS.md) for the build/test commands, source map and
contribution invariants. Current focus is the B5 envelope selector
(re-run with Aurora, ZF5 and ZF6, closed with evidence) and the B0 support
infrastructure in [docs/GOALS.md](docs/GOALS.md).

## Contributing

Bug reports and pull requests are welcome. Run `make test` (and
`make tear-test` if bun is available) before sending a change, and include
the measurement that shows the effect - Echo accepts changes on data, not on
intuition. Every claim needs exact sizes on more than one corpus, CPU
arbitrated by Ir, memory by VmHWM, correctness, a zstd comparison at an
equivalent setting, and the command that produced the number; rejections are
recorded with numbers in [docs/SPEC.md](docs/SPEC.md). Format invariants:
new profiles/codecs never change the bytes of an existing one; old streams
keep decoding; non-model optimisations produce byte-identical streams;
strict-< admission in `auto`. Update `docs/SPEC.md` (next item number),
`docs/STATUS.md` and `docs/PERFORMANCE.md` when numbers move, and keep this
README's profile list and results table current when a PR adds a profile or
changes a headline number.

## License

MIT - see [LICENSE](LICENSE).
