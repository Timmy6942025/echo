# Status (2026-12-27)

Latest (2026-12-27, Encode speed round 2: aurora4/aurora5/aurora6/aurora6x
>= 2x vs master 889c3e30 at byte-identical output, SPEC 101, gate met):
encoder-only, byte-identical speedups in `src/aurora3.c` (CsrFinder
cursor cache, MatchStore direct pointers, prev3 precompute, parse_dp
np==1 specialization + suffix-min distance cost tables + variant-1
precomputed tables + lmax_q skip, build_cmap_cluster transposed
tab[s][c] + logtab precompute, CmapCacheEnt extended, A3LitNz sparse
literal histogram cache for variant 2 with the nz_off compaction and
st->nz init fixes) and `src/aurora6.c` (a6_lcands file scope +
a6_lcand_ci lookup, a6_build_prices range fills with the ll fill
clamped to 65536 entries, a6_parse_dp caller buffers + SoA dpcost +
split lcands loop, a6_parse_variant caller buffers, need_m3 = nvar > 4,
a6_lit_plan split + a6_lit_hdr_bits, 3 pair vars per mode without
rescan).  Every existing profile (aurora3/3f/3s/3s46/3s27/aurora4/
aurora5/aurora6/aurora6x) produces the same bytes as master 889c3e30;
no format, decoder or profile geometry changed, no size loss.  Gate
MET on every target (interleaved A/B vs echo_base master 889c3e30,
non-LTO -O2 CLI, ECHO_CPU_TIME=1, taskset -c 2, load ~1.0-2.4):
enwik8 8 MiB aurora4 59.942 -> 26.859 s CPU = 2.23x (2,332,961 B both,
cmp identical); aurora5 138.821 -> 48.272 s = 2.88x (2,303,190 B both);
42-file portfolio subset (dickens/mr/osdb/reymont/ptt5) aurora4
353.92 -> 160.35 s = 2.21x, aurora5 450.59 -> 178.12 s = 2.53x, 0
diffs; 42-file portfolio aurora6 38.42 -> 17.42 s = 2.21x, aurora6x
39.14 -> 17.16 s = 2.28x, 0 diffs.  vs zstd/xz at equivalent ratio on
enwik8 8 MiB: new aurora4 26.859 s vs zstd -19 19.13 s (1.40x), zstd
--ultra -22 19.25 s (1.39x), xz -9 14.93 s (1.80x); new aurora5
48.272 s vs zstd -19 2.52x, zstd -22 2.51x, xz -9 3.23x.  LTO build
(merged tree = master 451fc65c3 (SPEC 100 + 99 + 102 + 98 + 95 + 94)
+ this change): ./echo 1,303,076 B (sha256 c950226e...; 13,348 B below
zstd 1,316,424 B; +8,192 B vs master 451fc65c3 1,294,884 B), echo_text
1,319,460 B; make test RC=0 (961 ok lines, 0 failures; coder
400,000/0; ppm 0 failures; tests/test.py 2681 cases 0 fails; hdr_fuzz
7 passed; aurora6test ok); make tear-test 18 pass / 0 fail / 2,544
expect() calls; scorecard 16 wins / 0 losses / 1 tie (binary size
1,303,076 vs 1,316,424 B; size all corpora 756,926 vs 1,045,843 B;
target 285,378 vs 551,031; numeric 285,435 vs 588,193; tiny messages
254 vs 337 B; tiny latency 10,677 vs 15,060 ms; peak RSS speed 2,320
vs 3,532 KiB, size 11,620 vs 12,216 KiB; deps 4 vs 7; determinism
tie; incompressible 200,004 vs 200,019 B; segmented 163,476 vs
317,720 B; bulk enc/dec 5/5; model bytes win; feature surface win;
parallel 4T enc 259/91, dec 649/174 MB/s; load ~12-14);
verify_ident55.py 9 profiles x 5 inputs vs master 889c3e30 45/45
identical; UBSAN 9 profiles x 5 inputs enc+dec roundtrip +
byte-identity vs LTO binary 45/45 ok, 0 errors/0 diffs; valgrind 0
errors/0 leaks on alice29 aurora5 enc+dec (roundtrip exact) and
aurora6test (2,765 allocs/frees).  Docs: SPEC 101, STATUS.md,
PERFORMANCE.md, README.md.
Latest (2026-12-26, Silesia nci: auto MDL/SDF fast path via aurora5,
SPEC 100, gate met): Silesia is now 12/12 vs zstd --ultra -22.  `auto`
on nci (33,553,445 B MDL/SDF chemical records) now encodes with
`aurora5` (profile 47, existing wire format; old binaries decode it)
instead of the NCI_SG column-model CM: **1,495,517 B = -84,070 B
(-5.32%) vs zstd --ultra -22** (1,579,587 B) and -118,553 B (-7.34%)
vs the old auto (1,614,070 B), at **245-298 MB/s decode CPU** (merged
LTO min of 5: 298.10 MB/s at load ~1.2-1.6; earlier LTO tree without
#51/#52 min of 5: 259.16 MB/s at load ~3.8; non-LTO 194-213 MB/s at
load ~5.5; old auto/nci_sg 0.29-0.30 MB/s).  Silesia aggregate 46,243,550 vs 52,369,178 B = -11.70% (was
-11.47%, 11/12); other 11 files unchanged.  Change is src/cli.c only:
a content-gated `mdl_like()` detector (8 sampled 2048 B windows with
>= 2 V2000 counts lines, >= 2 "$$$$" separators, >= 2 "M  END" lines,
>= 16 69-byte atom lines and >= 16 21-byte bond lines; only nci
matches among all standard corpora + tests/data) and an auto fast path
for inputs > 4 MiB that calls aurora5 bounded by inlen (falls through
to the normal auto path on failure; the stride trial is skipped on
this path).  Inputs <= 4 MiB keep the normal path (prism beats aurora5
on the 4 MiB nci slice: 190,054 vs 229,233 B; auto on the slice is
byte-identical to master).  No new profile/codec/format; existing
profiles and streams byte-identical; auto output byte-identical on 48
Canterbury/Calgary/tests-data files (0 diffs).  Trade-offs: encode CPU
216.6 s LTO on the merged tree (with #51's encoder speedups; 287.9 s
on the tree without #51) / 270.1 s non-LTO vs 200.4 s old auto LTO
(+8% with #51, +44% without #51); encode VmHWM 1,330,580 KiB on the
merged tree (with #51's MatchStore cache; 671,888 KiB without #51) vs
200,688 KiB old auto; decode VmHWM 38,620-38,684 KiB vs 190,416 KiB
old auto.  LTO ./echo 1,294,884 B (sha256 8d7e0651...; 21,540 B below
zstd 1,316,424 B; +4,096 B vs master 212cc3e94 1,290,788 B), echo_text
1,311,268 B; LTO make test RC=0 (961 ok lines, 2681 cases 0 fails, new `mdl small auto` test + fastrec2 tests); non-LTO make test RC=0;
Tear 18/18 (2,577 expect); scorecard 16 wins / 0 losses / 1 tie of 17
(binary size 1,294,884 vs 1,316,424 B; load ~1.2-1.6); UBSAN clean on the
merged tree (64 KiB MDL, 4 MiB nci slice, 4 MiB+1 synthetic MDL
aurora5 path);
valgrind 0 errors/no leaks (64 KiB MDL unmodified + lab gate-lowered
aurora5 path); old master binary decodes the new auto output on nci;
Silesia auto on the final LTO binary
(all 12 files, roundtrip OK): nci 1,495,517 B; the other 11 match
SPEC 96 exactly (xml 444,659; ooffice 2,356,012; reymont 1,151,141;
sao 4,723,377; x-ray 3,684,408; mr 2,190,263; dickens 2,365,327;
osdb 2,482,523; samba 3,720,755; webster 6,938,834; mozilla 14,690,734);
aggregate 46,243,550 B = -11.70%, 12/12.  Docs: SPEC 100, STATUS.md,
PERFORMANCE.md, README.md.
Latest (2026-12-26, Integration verification at merged master c995e63c,
SPEC 102, gate met): verified merged master c995e63c (PR #51 SPEC 95
encode speed + #50 SPEC 94 lzma2) end-to-end on the Pi 4B.  Fresh LTO
`make clean && make -j2` RC=0 (344.3 s, load 1.49 start / 3.1 end):
./echo 1,307,172 B (sha256
5ad3d204ee6d7671eb39abb142d51f71c9cbb9f2b236381ee72a3f0f54148d3f),
9,252 B below zstd 1,316,424 B (same size and sha256 as SPEC 95's LTO
build); ./echo_text 1,356,324 B (sha256
2783c07f66e1d4104f94748adcce5b3d92f7c2517335a21c293ad29b8c98dbee).
LTO `make test` RC=0 (676 s; 954 ok lines, 0 failures; coder
400,000/0; tests/test.py 2681 cases 0 fails; hdr_fuzz 7 passed; all C
tests passed incl. lzma2test); `make tear-test` 18 pass / 0 fail
(2,568 expect() calls, 18.47 s); scorecard 16 wins / 0 losses / 1 tie
of 17 (binary size 1,307,172 vs 1,316,424 B; size all 756,926 vs
1,045,843 B; target 285,378 vs 551,031; numeric 285,435 vs 588,193;
tiny size 254 vs 337 B; tiny latency 4,002 vs 7,409 ms; speed RSS
2,212 vs 3,444 KiB; size RSS 11,768 vs 12,108 KiB; parallel 4T enc
434/196, dec 1,111/378 MB/s; load 2.5-2.9).  Standard corpora (all
roundtrip OK): Canterbury 404,790 vs 516,281 B (-21.60%, 11/11);
Calgary 789,636 vs 920,934 B (-14.26%, 18/18); Silesia 46,362,103 vs
52,369,178 B (-11.47%, 11/12; nci +2.18%); enwik8 8 MB 2,082,697 vs
2,365,744 B (-11.96%); enwik8 100 MB auto 22,670,476 vs 25,272,471 B
(-10.30%) - Canterbury/Calgary/enwik8 8 MB re-run on c995e63c,
Silesia/enwik8 100 MB unchanged (auto untouched).  Official B5 replay
on the merged LTO binary (full DEFAULT_ECHO portfolio incl. lzma2 and
lzma2blk; zstd 1.5.7 baseline from the official cache; lzma2/lzma2blk
measured on all 42 files with ab_min.py 5-rep min decode CPU; 19-file
B=200 tier + 8 extra thin-margin cells re-measured on the merged
binary with interleaved 50-rep min decode CPU, CPU 2, load noted):
**246/294 = 83.7%** (B=1/2/5/10/50 all 42/42, B=200 36/42, B=600
0/42; same win count as the 889c3e30 official replay; echo bytes lower
at B=1/2/5/10/50 and B=200: 50.52/50.52/51.70/52.40/54.54/66.94 MB vs
51.87/51.88/53.33/54.44/55.09/66.99 MB).  lzma2 is chosen at B=1/2 on 5
files, B=5 on 8, B=10 on 17 and B=50 on 8 (kennedy.xls, enwik8_8m, mr,
nci, reymont, samba, webster, xml); lzma2blk is never chosen (dominated
by lzma2 single-stream: 14 B smaller on single-block files, up to
345 KB smaller on multi-block files, faster decode); lzma2 cannot flip
any B=200 cell (nci 1,435,061 @163.44 < 200, obj2 67,036 @32.44 < 200,
samba 3,801,621 @72.25 < 200).  B=200 losses (6): obj2, paper5,
grammar.lsp, xargs.1, dickens, samba; winnable ceiling 246/294 = 83.7%
reached.  Replay JSON
/home/timmy/tmpbuild/echo56/replay/replay_official_c995.json.

Latest (2026-12-26, CM/PPM decode speed, SPEC 98, gate NOT met; CM max
decode 1.25-1.33x shipped): the 2x decode gate is not reached.  Shipped
a measured CM `max` decode win at byte-identical output: LTO ./echo
1,274,404 B (42,020 B below zstd 1,316,424 B; 20,480 B smaller than
master 9bb87d5a's 1,294,884 B); max decode enwik8 8 MB 26.66-27.14 s ->
21.29-21.30 s CPU (1.25x), 1 MB 3.18-3.78 s -> 2.39-2.76 s (1.33x
best), 256 KB 0.749-0.961 s -> 0.617-0.713 s (1.21-1.35x), pinned core
2, load 2.4-4.0; callgrind max decode 5,931 -> 3,930 Ir/B.  Changes:
Makefile echo.o -Os -fno-unroll-loops -> -O2 -funroll-loops with the
decode_byte 8-bit loop pragma unroll 8 -> 4 (object text 31,172 ->
47,780 B; unroll 8 is ~3% faster but +20,952 B and pushes the merged
binary over zstd); src/echo.c match_maps_densify guard (was called
every byte after hist_len >= 65535), combined echo_flat_lut[n] for
ftable_update_ptr, and early order-8 match-slot prefetch of the four
match-table lines before the context hashing/entry prefetch loop.
Verification: max/ppmv2/auto encoder output byte-identical to the LTO
master on e256k; e256k/e1m/e8.max decode exact; non-LTO make test RC=0
(coder 400,000 cases 0 failures, tests/test.py 2681 cases 0 fails, all
C tests passed); valgrind 0 errors / no leaks; UBSAN clean; VmHWM
unchanged (10,272 vs 10,368 KiB e256k.max; 12,128 vs 12,096 KiB
e1m.max).  ppmv2 decode negative: LTO master e1m.ppmv2 0.572-0.576 s
CPU (1.74 MB/s), e8.ppmv2 4.22-4.46 s (1.90 MB/s); specialized dense
profile-32 decoder 794.9 Ir/B (-22%) but 0.578-0.591 s (memory-latency
bound: cachegrind DLmr 3.01/B, tab lookup 2.34/B, 5.63 lookups/B);
pre-pass (0.583-0.607 s), prediction-based next-byte prefetch (60.7%
accuracy; 0.68-0.74 s), branchless variants (0.601-0.635 s) all equal
or slower; compact path 1,276 Ir/B, dense table 1.82x faster on 256 KB
but ~16 MB RSS would lose the scorecard RSS point on text.txt.  Docs:
docs/SPEC.md item 98, docs/STATUS.md, docs/PERFORMANCE.md, README.md.

Latest (2026-12-26, Streaming fastrec2: profile 56 same-key residual
transform, SPEC 99, gate met): opt-in profile 56 `fastrec2` (compact
container / v6 full-profile preamble `0xE7`, `senc3 64 fastrec2`) adds
a same-key residual transform to the fastrec model set (32-slot cache
keyed by FNV-1a over fields 0/1; for fields >= 2 on a key hit, a digit
position where the same-key previous line has a digit maps through a
length-preserving involution: digit -> residual byte 0x80..0x89,
residual-range byte -> digit; bijection on all 256 bytes; residual class
L/T/U/I/ok drives M_IND/M_SPARSE/M_WORD and the MATCH_A flat table is
re-keyed on hit lines).  Gate MET: telemetry 64 B x 1000 wire 5,382 ->
3,957 B (-26.5%), now 6.3% below zstd -19 stream 4,223 B (was +27.4%
above); four-class mean 0.1805 vs zstd 0.1905 (-5.3%, was -2.4%);
256 B 0.1419 vs 0.1731 (-18.0%), 1 KiB 0.1297 vs 0.1669 (-22.3%),
64 KiB 652,771 vs 871,129 B (-25.1%), 1 MiB 1,034,974 vs 1,382,628 B
(-25.1%); telemetry -37.5% / -40.7% / -41.6% / -41.4% vs fastrec at
256 B / 1 KiB / 64 KiB / 1 MiB; logs/json/text byte-identical to
fastrec at every size (11,350 / 5,770 / 25,123 B at 64 B; 38,352 /
16,215 / 80,872 B at 256 B; 145,157 / 57,020 / 295,503 B at 1 KiB;
170,598 / 70,513 / 370,841 B at 64 KiB; 271,718 / 111,610 / 586,402 B
at 1 MiB).  Decode speed does not regress (telemetry 64 B dec median
0.154 vs 0.148 ms, 1 MiB 2,053 vs 2,097 ms; cachegrind Ir +2.95% total,
decode_byte +1.95%); VmHWM within +-132 KiB; exact roundtrip; old
v2/v3/v4/v5/v6 streams byte-identical (180 comparisons vs master
9bb87d5a, 0 diffs); old decoders reject profile 56 cleanly (sdec3/sdec2
1 bad frame -> 0 bytes; dec "unknown profile 56").  LTO `make -j4`
(merged head = master 83a9a0b6e (SPEC 102) + fastrec2) RC=0: ./echo
1,298,980 B (sha256 8af77f7c...; 17,444 B below zstd 1,316,424 B;
+24,576 B vs master 212cc3e94 1,274,404 B; the profile-56 code is
compiled only into the main predictor object, not the text/small/neural
variants), echo_text 1,311,268 B (sha256 c3749354...); LTO `make test`
RC=0 (960 ok lines, 0 failures; coder 400,000/0; sessiontest 20 tests;
tests/test.py 2681 cases 0 fails; hdr_fuzz 7 passed; numeric 0
failures; prism passed); LTO CLI fastrec2 roundtrips exact (senc3 64
fastrec2 3,957 B, block 2,359 B); UBSAN sessiontest 20 tests pass;
valgrind memcheck 0 errors on senc3 64 fastrec2, sdec3, enc/dec
fastrec2; scorecard 16 wins / 0 losses / 1 tie (binary size WIN
1,298,980 vs 1,316,424 B; size all 756,926 vs 1,045,843 B; target
285,378 vs 551,031; numeric 285,435 vs 588,193; tiny size 254 vs 337 B;
tiny latency 5,574 vs 9,362 ms; speed RSS 2,268 vs 3,532 KiB; size RSS
11,616 vs 12,236 KiB; parallel 4T enc 417/153, dec 1102/363 MB/s).
Docs: docs/SPEC.md item 99, docs/STATUS.md, docs/PERFORMANCE.md,
README.md.

Latest (2026-12-25, Encode speed of aurora4/aurora5/aurora6:
byte-identical DP and match-finder speedups, SPEC 95, gate met on
enwik8 8 MiB for aurora5 only): encoder-only, byte-identical speedups
in `src/aurora3.c` (CsrFinder CSR hash-chain finder in parse_greedy;
MatchStore SoA built once by the BT finder for n <= 64 MiB and reused
across parse_dp calls; dp_set2 scalar reps; variant-1 precomputed
cand_dc1/cand_rc1/cand_drow1 tables in the mc and head3 candidate
loops; short/long DP ring split A3_SRING=512 L1 / A3_LRING=4096 L2;
branchless 32-entry rep-length cache; convergence detection; lit_ctx_at
fast path hoisted; pdb_of precomputed per candidate; optimize("Os")
removed from parse_greedy/parse_dp) and `src/aurora6.c` (nmax-bounded
descending candidate sweep with precomputed costs; branchless 32-entry
rep-length cache; f3 32-bit masked compare; convergence detection).
Enwik8 8 MiB (interleaved A/B vs master 889c3e30, non-LTO -O2 CLI,
pinned core 2, quiet box 1.8 GHz, load 1.5-2.5): aurora4 58.56 ->
32.3 s CPU (1.81x), aurora5 139.24 -> 64.45 s CPU (2.16x), both
byte-identical (2,332,961 / 2,303,190 B); aurora6/aurora6x raw
fallback unchanged.  42-file portfolio: aurora4 subset (dickens, mr,
osdb, reymont, ptt5) 375.75 -> 223.36 s (1.68x), aurora5 subset
523.29 -> 309.77 s (1.69x) vs ac8be92d, 0 diffs; aurora6 46.50 ->
38.62 s (1.20x), aurora6x 47.04 -> 39.70 s (1.18x), 0 diffs.  vs
zstd/xz at equivalent ratio on enwik8 8 MiB: new aurora4 32.3 s vs
zstd -19 19.13 s (1.69x slower), zstd --ultra -22 19.25 s (1.68x),
xz -9 14.93 s (2.16x); new aurora5 64.45 s vs zstd -19 3.37x, zstd
--ultra -22 3.35x, xz -9 4.32x slower.  Portfolio zstd -19 56,698,648 B
470.04 s CPU, zstd --ultra -22 56,172,137 B 553.56 s, xz -9 52,477,952 B
370.29 s; echo aurora4 55,846,387 B.  Gate: met on enwik8 8 MiB for
aurora5 (2.16x), not met for aurora4 (1.81x) or the portfolio
(1.68x/1.69x subset, 1.20x/1.18x aurora6/6x); no size loss.  Earlier
runs under sibling memory contention showed 2.1-2.3x on enwik8 8 MiB
(baseline 79.18 s vs 37.59 s); the quiet-box re-check gives the honest
1.8x.  Verification: verify_ident 8 profiles x 5 inputs 40/40
identical; UBSAN 40/40 clean; LTO ./echo 1,307,172 B (zstd 1,316,424 B,
+12,288 B vs master 1,294,884 B); make test RC=0 (954 ok lines; coder 400,000 cases 0 failures; ppm 0 failures; cases=2681 fails=0); tear-test 18 pass / 0 fail (2,595 expect calls);
scorecard 16 wins / 0 losses / 1 tie (binary size WIN 1,307,172 vs 1,316,424 B; size all corpora 756,926 vs 1,045,843 B; target domain 285,378 vs 551,031 B; numeric 285,435 vs 588,193 B; tiny messages 254 vs 337 B; tiny latency 4,166 vs 7,163 ms; peak RSS speed 2,212 vs 3,404 KiB, size 11,768 vs 12,236 KiB; bulk enc/dec 5/5; parallel 451/197 enc, 1,116/377 dec MB/s).

Latest (2026-12-25, Integration verification at merged master 889c3e30,
SPEC 96, gate met): verified merged master 889c3e30 (PR #48 SPEC 97
aurora6bcj + #46 SPEC 90 aurora3s27 + #47 SPEC 93 resilience fuzz + #45
SPEC 91 aurora6x + #44 SPEC 92 fastrec + #43 SPEC 88 aurora6 + #41
SPEC 86 zf7) end-to-end on the Pi 4B.  Fresh LTO `make -j2` RC=0 (325 s,
load 11.0 start / 1.1 end): ./echo 1,204,772 B (sha256
ead0e75c3055f682619e111a81cca44e3a94ef12ce13d78b12f17cd5fc01b7ac),
111,652 B below zstd 1,316,424 B (same size as the 8518e7a5 merged
binary d90ad4c9; the new sha is SPEC 97's opt-in aurora6bcj token,
existing profiles byte-identical); ./echo_text 1,253,924 B (sha256
95a7bab0910645fd07218adf6c7d54d95b4d4605c04eb55ece36bf332ef6f21e).
LTO `make test` RC=0 (654.1 s; 954 ok lines, 0 failures; coder
400,000/0; tests/test.py 2681 cases 0 fails; all C tests passed);
`make tear-test` 18 pass / 0 fail (2,557 expect() calls, 19.96 s);
scorecard 16 wins / 0 losses / 1 tie of 17 (binary size 1,204,772 vs
1,316,424 B; size all 756,926 vs 1,045,843 B; target 285,378 vs
551,031; numeric 285,435 vs 588,193; tiny size 254 vs 337 B; tiny
latency 5,913 vs 16,944 ms; speed RSS 2,288 vs 3,464 KiB; size RSS
11,660 vs 12,104 KiB; parallel 4T enc 421/155, dec 1087/362 MB/s; load
1.7-4.2).  Standard corpora (all roundtrip OK): Canterbury 404,790 vs
516,281 B (-21.60%, 11/11); Calgary 789,636 vs 920,934 B (-14.26%,
18/18); Silesia 46,362,103 vs 52,369,178 B (-11.47%, 11/12; nci
+2.18%); enwik8 8 MB 2,082,697 vs 2,365,744 B (-11.96%); enwik8 100 MB
auto 22,670,476 vs 25,272,471 B (-10.30%) - all match SPEC 75 exactly
(Canterbury/Calgary/enwik8 8 MB re-run on 889c3e30; Silesia and enwik8
100 MB on 8518e7a5, same auto path).  Official B5 replay on the merged
LTO binary (all budgets 1/2/5/10/50/200/600, full DEFAULT_ECHO portfolio
incl. aurora3s27, aurora6, aurora6x, aurora6bcj, zf7, fppm, fastrec; zstd
1.5.7 baseline and Echo baseline from the official cache; 19-file B=200
tier re-measured with interleaved 50-rep min decode CPU, CPU 2, load
1.9-10.4; paper2 aurora3s27 27,525 B @209.69 MB/s 300-rep min at load
2.69; progp aurora3s27 10,426 B @228.61 100-rep min at load 2.53; sum
aurora6bcj 11,074 B @231.76 MB/s 50-rep min at load 3.8): **246/294 =
83.7%** (B=1/2/5/10/50 all 42/42, B=200 36/42, B=600 0/42; previous
official 243/294 = 82.7% with B=200 33/42; 8518e7a5 verification
245/294 = 83.3% with B=200 35/42).  B=200 losses (6): obj2, paper5,
grammar.lsp, xargs.1, dickens, samba; winnable ceiling 246/294 = 83.7%
reached.  `bench/bench_budget.py` DEFAULT_ECHO adds `fastrec` (profile
55, in SLOW_ECHO).  Docs: docs/SPEC.md item 96, docs/STATUS.md,
docs/PERFORMANCE.md, README.md.

Latest (2026-12-25, LZMA-class high-ratio codec: profile 54 `lzma2` /
block codec 12 `lzma2blk`, SPEC 94, gate met): new opt-in LZMA-family
codec in a separate object (`src/lzma2.c`, `src/lzma2.h`): LZ77 with a
BT4 match finder (4/3/2-byte hash heads, depth 256, maxlen 273), 4 rep
distances, price-metered DP optimal parse (48/24/1/4, 5 iterations for
>1 MiB; 24/16 and 32/24 for <=1 MiB; 8/8 and 12/12 for <=64 KiB),
static rANS clustered literal tables (plain 2048 + matched 2048 raw
contexts, kp/km 48/24) and per-stream-group static rANS or adaptive
binary range coding (LZMA-style 11-bit probabilities) chosen by actual
encoded size (flags 0..3 static distance streams, flags|28 all-adaptive
distance streams); v5 60-byte header; `lzma2blk[:KB]` v2 block container
(default 16 MiB blocks, 2 threads for >=8 MiB blocks, raw fallback per
block), `lzma2` single-stream profile; no auto trial; existing profiles
byte-identical (155 comparisons vs master ac8be92d, 0 diffs).  Gate
met: enwik8_8m 2,274,878 B via `lzma2blk` (2,274,864 B single-stream)
vs gate 2,294,850 B (zstd -19 2,365,825 B, -3.84%, 19,972 B margin);
Silesia CLI `lzma2blk` 49,462,622 B vs gate 49,750,720 B (zstd --ultra
-22 52,369,178 B, -5.55%, 288,098 B margin; xz -9 48,795,576 B, +1.37%;
per file: dickens 2,795,641; mozilla 13,832,007; mr 2,772,696; nci
1,506,048; ooffice 2,436,067; osdb 2,784,870; reymont 1,296,643; samba
3,871,197; sao 4,524,183; webster 8,572,950; x-ray 4,630,949; xml
439,371); single-thread decode (in-memory, pinned core 3, best of
3-5, quiet box load ~1.2-2.2): enwik8_8m 62.2 MB/s (0.1349 s; 187.5M
Ir = 22.4 Ir/byte), Silesia aggregate 58.2 MB/s (3.644 s for
211,938,580 B; per file: dickens 48.0, mozilla 45.8, mr 59.4, nci
233.8, ooffice 31.7, osdb 58.7, reymont 80.1, samba 83.1, sao 32.2,
webster 61.6, x-ray 24.1, xml 120.2 MB/s); CLI wall incl. I/O and
output prefault: enwik8_8m 43.0 MB/s (0.195 s), dickens 52.6 MB/s, xml
92.2 MB/s.  Under load ~6-7 the same measurements give 54.5 MB/s
enwik8_8m and 51.8 MB/s Silesia aggregate.  Decoder speedups are bitstream-identical
(always-inline helpers, unrolled 3/4/6/8-bit trees, specialized decode
loops for flag sets 0/1/2/29/31 + generic, precomputed segment
boundaries, state-transition lookup tables, 4-byte range-coder refill
fast path, `optimize("O3")` on `lzma2_decode` only; encoder stays
`-O2 -fno-unroll-loops -fno-lto`): enwik8_8m decode Ir 226.0M -> 187.5M
(-17.0%), x-ray 596.1M -> 517.2M, sao 507.1M -> 458.5M, dickens 240.1M
-> 236.2M.  LTO ./echo 1,294,884 B (sha256 28ed4af5908a06d683ebba1c417d8a0d59c5daef4ce467a1763146fcef1f5dbc;
21,540 B below zstd 1,316,424 B; +90,112 B vs master 889c3e30
1,204,772 B); scorecard 16 wins / 0 losses / 1 tie (binary size
1,294,884 vs 1,316,424 B; size all corpora 756,926 vs 1,045,843 B;
target domain 285,378 vs 551,031 B; numeric 285,435 vs 588,193 B; tiny
messages 254 vs 337 B; tiny latency 6,017 vs 9,668 ms; peak RSS speed
2,304 vs 3,576 KiB, size 11,616 vs 12,096 KiB; bulk enc/dec 5/5;
parallel 417/148 enc, 1,050/368 dec MB/s).  Verification: make test
RC=0 (coder 400,000 cases 0 failures, session/protocol/ppm/prism/zf5/
aurora6/lzma2/cmfast/cmfast2/fppm tests pass, tests/test.py 2681 cases
0 fails, hdr_fuzz 7 passed, numeric 0 failures, prism tests passed);
Tear 18 pass / 0 fail (2,584 expect); UBSAN lzma2test clean; valgrind
0 errors / no leaks on encode+decode+300 mutations; CLI fuzz 600
mutated/truncated lzma2 and lzma2blk streams 0 crashes; crafted
dist-wrap stream (slot 63, all-ones extra bits -> dd = 0xFFFFFFFF,
dist = dd + 1 = 0) rejected by the dist == 0 guard in both the match
and rep paths (hangs without it; regression test in tests/lzma2test.c);
42-file portfolio roundtrip (canterbury 11 + calgary 18 with both
`lzma2` and `lzma2blk`, Silesia 12 + enwik8_8m with `lzma2blk`) all
exact.
Rejected/negative: bucket-table adaptive contexts (v7: -41.7 KB on the
mozilla 8 MiB slice but decode 45 MB/s from cache misses); adaptive
LZMA literal coder (worse than the clustered static literal tables on
mozilla and enwik8); finer literal raw contexts (4096 plain: clustering
loss exceeded the entropy gain); shortrep DP price cap (mozilla slice
1,772,635 vs 1,766,312 B); config 32/16 (worse than 48/24 on both text
and binary); second config trial dropped from the CLI default
(identical size, half the encode time).

Latest (2026-12-25, obj2/sum final B=200 push: aurora6bcj SPARC BCJ
filter, SPEC 97, gate met on sum; obj2 negative): new opt-in token
`aurora6bcj` (aurora6 profile 52 + SPARC BCJ filter id 7 in the
existing BCJ wrapper container) flips canterbury/sum: 11,074 B (zstd
B=200 11,101, -27 B) at 227.62 MB/s CPU on the official B=200 replay
(LTO binary, CPU 2, reps 25, load ~6; 216.05 MB/s at load 9.2).  The
SPARC filter (xz sparc.c, 0BSD) converts CALL disp30 words in ELF
executable sections only (SWAR skip, 11.8 us / 3,252 MB/s on sum);
bcj_detect_sparc is separate from bcj_detect so existing profiles and
auto stay byte-identical (244 comparisons: sum/obj2 full x 26 profiles
+ 6 tests/data 16 KiB slices x 32 profiles, 0 diffs).  obj2 is a recorded negative result: aurora6bcj 73,222 B
(+3,009 B vs zstd 70,213) at 312-328 MB/s; best fast profile
aurora3s27 71,598 B (+1,385 B) at 179.8-195.9 MB/s; full aurora3
70,171 B at ~113 MB/s; aurora4 69,033 B at ~100 MB/s; 68k BCJ
prototype, byte-plane split, CODE/rest and CODE0/CODE1-14 splits,
raw_sel config sweep (best 70,171-70,738 B at ~100-113 MB/s) and
parse sweeps all fail the >=200 MB/s + <=70,213 B gate; xz -9e
reference 61,464 B (best lc=1,lp=1,pb=1 61,148 B) shows the gap is the
entropy coder.  LTO ./echo 1,204,772 B (111,652 B below zstd
1,316,424 B); make test RC=0 (954 ok lines, 0 failures); Tear 18/18
(2,586 expect); UBSAN clean; valgrind clean on success paths (corrupt
frames: no invalid accesses; pre-existing CLI error-exit leaks);
scorecard 16/0/1.  SPEC 97 sits
after SPEC 96 (in flight).

Latest (2026-12-25, B=200 ratio gaps closed: aurora3s27, SPEC 90, gate
met): new opt-in profile 48 `aurora3s27` (raw_sel 27 learned-cmap
literals, 16/8 tables, fused27 decoder) closes the B=200 ratio gaps on
paper2 (27,525 B vs zstd 27,557, -32 B) and progp (10,426 B vs 10,448,
-22 B).  Merged origin/master ac8be92d (SPEC 88/91/92) and 5ccf2e3f
(SPEC 93); SPEC 90 sits between SPEC 89 and SPEC 91.  On the
merged-head LTO binary (7c912c3a) the official B=200 replay is 34/42
wins measured under box load 4-9 (master baseline 33/42 via
cache_a6_merged; +progp aurora3s27 10,426 B @212.8 MB/s), with paper2
aurora3s27 27,525 B @196.2 MB/s under load (quiet-box 207.57 MB/s on
the pre-fix binary; 150-rep min 204.99 under load 9.2), i.e. 35/42 when
paper2 clears 200 MB/s on a quiet box; the integration verification
thread re-runs the official replay on the final merged binary.  The
>= 29/42 gate is met and 2 of the 4 targets flip (paper2, progp).  obj2
and sum remain losses (obj2 aurora3s27 71,598 B = +1,385 B @179.8-195.9;
sum aurora3s27 11,209 B = +108 B @136.6-153.0; aurora6 11,162 @226.3
vs zstd 11,101).  Existing profiles/tokens keep byte-identical streams
(49 streams = 7 targets x 7 profiles: aurora3s, aurora3s46, aurora3,
aurora4, zf5, zf5bcj, zf5:65536; IDENT_FAIL=0); the new profile is
opt-in (no auto trial).  Changes: `aurora3s27` token (profile 48,
src/numeric.h, src/cli.c, `aurora3_raw_compress_small27` in
src/aurora3.c/h; configs a3_small27_cfgs: config 0 = nctx_log2 4,
raw_sel 27, ctx_fixed 0, shared_bm 1, lit_bits_sel 0, lenctx/runctx 0,
ntables 16, fine 0, variant 0; config 1 = nctx_log2 3, ntables 8;
g_small27 forces ntry = nvalid, parse iters=5, nice=256, depth=48 for
n <= 1 MiB, reparse rpens {8,16,24}; same block codec 8 raw block
format, raw_sel 27 decoded by the general raw path; old binaries reject
profile 48 as unknown); new `a3_cmd_loop_huff_nd1_fused27` decoder
(lit_ptr[256] pointer table, 512/256-entry super table, 4-literal
EXEC_LITS, COPY16 ldp/stp with bounds checks, aarch64 asm fast path;
dispatched when fused27_ok: raw_sel 27, lit_bits_sel 0, pad_lit,
bit_len >= 512, ru == 0, ndctx 1, fine 0, runctx/lenctx 0, variant != 2);
new a3_fill16pat/a3_fill_stride helpers and hdec_build/literal table
fill speedups (byte-identical output; the 2-bit pattern fill places
entries by reversed code c, not symbol order; l1n == 2 / l2n == 4
pattern fills require size == 512 so 128-entry tables use
a3_fill_stride; a3_fill16pat uses memcpy for alignment safety); COPY16
bounds checks in fused/fused2/fused3 (asm fast path now requires
op < lim16 and dst < s in addition to d >= 16, len < 17, run < 16; slow
path checks s >= dst; correctness fix, no stream change);
optimize("Os") on 15 encoder-only functions (huff_lengths, find_best,
bt_find_insert, rans_norm, count_tokens, build_cmap, build_tables,
make_prices, parse_greedy, parse_dp, hdr_len_hist_cmd, header_size,
encode_block, estimate_block_size, compress_block) to fit the LTO
binary under zstd: merged-head ./echo 1,204,772 B (sha256
d90ad4c9facdefb3d0bef1923639964ae82e845dae0c7a6c52333247690f9a24),
111,652 B below zstd 1,316,424 B (4,096 B below master 5ccf2e3f
1,208,868 B); ./echo_text 1,253,924 B (sha256
e1dc5ad68210bed26ac4c4e082000f2b555bb3d67fc9a0f552ffe6d76c9c77bc);
decode functions untouched; bench/bench_budget.py DEFAULT_ECHO adds
aurora3s27 (after aurora3s46, before aurora3s16); review fixes
(04c0a3e0): hdec_build maxlen-7 pattern overflow fix (size == 512
guard; a3_fill16pat via memcpy), fused27 dispatch `else if (fused27_ok)`
including cfg.variant != 2, small-file regression tests in
tests/test.py (paper2 prefixes 32/100/150/300 and sum 200/300 x
aurora3s/aurora3s46/aurora3s27), reverted the historical ZF5 29/42 line
in docs/SPEC.md.  Sizes: paper2 27,525 B (16-table header 459 B: cmap
128 rANS, bm 17, tabcode 41, litlen 266 sparse; cmd ~20,653 B, litbuf
~6,408 B), progp 10,426 B, paper1 17,405 B (aurora3s 17,473, aurora6
17,555), progc 12,741 B (aurora3s16 12,789, aurora6 12,748), paper3
16,977 B (aurora3s46 17,173, aurora6 17,175), obj2 71,598 B, sum
11,209 B.  Decode (CPU 2, LTO, merged-head best-of-runs under load 4-9,
50-rep min): paper2 aurora3s27 196.18 MB/s (quiet 207.57), progp
aurora3s27 212.78 (quiet 243.25), paper1 aurora6 274.0 / aurora3s46
202.1 / aurora3s16 209.3 / aurora3s27 163.6, progc aurora6 269.5 /
aurora3s16 190.4 / aurora3s27 155.3, paper3 aurora6 261.4 / aurora3s16
205.0 / aurora3s27 166.2, obj2 aurora3s 224.2 / aurora3s27 179.8 (quiet
195.88), sum aurora6 226.3 / aurora3s27 136.6 (quiet 152.96), fields.c
aurora6x 223.0, paper4 aurora6x 207.6, obj1 aurora6x 206.8, paper6
aurora6 255.7, cp.html aurora6 289.4.  Thin-margin baseline wins
re-verified: asyoulik aurora3s 221.2, plrabn12 aurora3s 222.1, bib
aurora3s 226.1, news aurora3s 255.0, lcet10 aurora3f 202.5, book2
aurora3s 290.8 MB/s.  Rejected: 4-table raw_sel 24 stream 27,560 B with
rpens 1..28 (3 B over zstd 27,557; ~8% faster decode but 3 B over;
header 234 B = cmap 64 raw, bm 17, tabcode 41, litlen 105 plain; parse
sweeps all bottom out at 27,560; other raw_sel 3/13/15/19/20/23/25/26/
27/28/29/30/31/4/5/6/7/21/22 all worse); capping lit_maxlen to 8
(paper2 27,525 -> 27,619 B, +94 B, over zstd); cmap-byte-table fused27
variant (409 us vs 408 us baseline, no gain); 8-table stream 27,630 B
(73 B over); 4-table raw_sel 27 stream 27,619 B (62 B over); 4-table
cmap entropy 1.97 bits/entry (rANS cannot beat 64 B raw), litlen
entropy 2.16 bits/value (plain 105 B best vs rans 118 / delta 151 /
sparse 117).  Verification: LTO `make -j4` RC=0 on 7c912c3a; ./echo
1,204,772 B (sha256 d90ad4c9...), 111,652 B below zstd 1,316,424 B
(4,096 B below master 5ccf2e3f 1,208,868 B); ./echo_text 1,253,924 B;
on 380991c4: LTO `make test` RC=0 (943 ok lines, 0 failures; includes
the new small-file regression cases; tests/test.py all passed; coder
400,000/0; protocol/session/bcj/ppm/prism/zf5/aurora6/cmfast/cmfast2/
fppm passed; hdr_fuzz 0 failures; numeric 7 passed/0 failed; pturbo 0
failures; prism all passed); non-LTO `make test` RC=0 (943 ok lines, 0
failures); `make tear-test` RC=0 (18 pass / 0 fail / 2,559 expect() calls,
38.7 s); UBSAN clean (64 checks, fail=0); valgrind memcheck 0 errors (49
runs: 7 targets x aurora3s27 decode leak-check=full; 18 small-input
roundtrips leak-check=full; 24 mutated streams leak-check=no, 13
rejected cleanly, 11 decoded without errors); scorecard 16 wins / 0
losses / 1 tie of 17 (binary size 1,196,572 vs 1,316,424 B; tiny
latency 6,733 vs 17,818 ms; speed RSS 2,232 vs 3,456 KiB; size RSS
11,400 vs 12,168 KiB; parallel 4T enc 177/66, dec 545/118 MB/s);
encoder output byte-identical between base LTO (1,311,260 B) and
380991c4 for 49 streams (7 targets x 7 profiles; IDENT_FAIL=0); old
master binary rejects profile 48 as unknown; all 7 targets roundtrip.

Latest (2026-12-25, Resilience fuzz: corrupt/truncated/random inputs
across every codec and session format, SPEC 93, gate met): fuzzed all
59 CLI profile tokens (5 seeds each, inner payloads extracted from
block/v5 containers), the block containers (block/zfblk/v5), full CLI
frames through `echo dec`, and 23 senc/senc2/senc3 session variants
with UBSAN and valgrind memcheck.  Six decode-only fixes (encoder output
byte-identical): ppm_lite.c fallback divide-by-zero when a malformed
stream excludes all 256 symbols; zf5.c shift-by-64 on empty literal/
sequence streams; zf6.c/zf7.c token-Huffman table OOB write on
over-subscribed code lengths (Kraft check); cli.c NULL fwrite on empty
sdec output; cli.c memory guard for corrupt huge-orig frames
(mem_available_bytes, reject orig > avail/2 when > 64 MiB, gate
prefault at 64 MiB); elza.c range-coder refill OOB read past the input
end (dec_byte end pointer).  Regression tests: tests/ppmtest.c
(malformed truncated payload) and tests/test.py (zf5 empty streams,
zf6/zf7 oversubscribed Huffman, 1 TiB-orig frame rejected, sdec
empty/garbage).  Fuzz results on the fixed binary: API 234 jobs /
39,000 iters 0 crashes/UB (15 slow-but-finite timeouts rerun rc=0);
block 94 jobs / 11,280 iters 0 bad; CLI 18,723 jobs 0 crashes/UB/silent
(1 slow-but-finite timeout rerun rc=0); session 2,163 jobs 0 bad /
0 silent (3 slow-but-finite reruns rc=0); valgrind 234 jobs / 2,028
iters 0 errors.  Encoder byte-identical vs master ac8be92d: 342
profile x input comparisons + 17 session variants, 0 diffs; elza
decode speed within +-3% noise.  LTO build: ./echo 1,208,868 B (zstd
1,316,424 B, 107,556 B below; +8,200 B vs master 1,200,668 B); LTO
make test RC=0 (933 ok lines, 0 failures; tests/test.py all passed);
make tear-test 18 pass / 0 fail (2,556 expect); scorecard 16 wins /
0 losses / 1 tie of 17 (binary size 1,208,868 vs 1,316,424 B; log
/home/timmy/tmpbuild/echo47/scorecard.log).  Docs: docs/SPEC.md item 93,
docs/STATUS.md.

Latest (2026-12-25, Aurora6 decode speed + ratio: paper4/fields.c/obj1
B=200 flips, SPEC 91, gate met): new opt-in profile 53 `aurora6x`
(reuses block codec 11; extended header flags bit 7 + litflags byte:
bm_mode 0/1/2 = 16-byte bitmap / 32-byte bitmap / all-256 no bitmap,
pair_var 0/1/2 = profile-52 / obj1-opt / text-opt pair code; bits 4-7
rejected) plus byte-identical decoder speedups for profile 52 (table
init, 6 embedded warm streams with aurora6_warm_bufs, singleML==0 fix,
64-bit sequence fast path, left-aligned A6BRH header reader,
interleaved 2-stream literal loops noinline, offset-table -2 fold,
memcpy table fills).  Sizes (CLI): fields.c 2,983 B (p52 2,992),
paper4 5,294 B (5,298), obj1 9,801 B (9,852).  Decode Ir (excluding
a6_init/a6_codes): fields.c 125,205 -> 98,743 (-21.1%), paper4
186,701 -> 153,223 (-17.9%), obj1 302,093 -> 245,874 (-18.6%).
Official B=200 replay on the merged-head LTO binary: **33/42 wins**
(baseline 30/42; 3 flips: paper4 5,294 B at 201.30 MB/s vs zstd 5,520
B at 200.12, fields.c 2,983 B at 232.29 vs 3,015 B at 217.52, obj1
9,801 B at 206.77 vs 9,829 B at 200.28; chosen: aurora6:7, aurora3s:6,
zf5:65536:4, aurora6x:3, aurora3f:3, aurora3:2, zf5:1048576:2,
aurora5:2, aurora3s46:1, zf5:1, zfca:1, zf6:1; losses: grammar.lsp,
sum, xargs.1, obj2, paper2, paper5, progp, dickens, samba).  LTO
build: ./echo 1,200,668 B (zstd 1,316,424 B, 115,756 B below; +8,192 B
vs master 1,192,476 B), echo_text 1,253,916 B.  Profile 52 encoder
byte-identical vs master 22871f7b (26 files x calgary/canterbury/
tests/data, 0 diffs); old aurora6 streams decode unchanged.  Tests:
tests/aurora6test.c profile 53 roundtrips + corrupt litflags/bm_mode/
pair_var rejection + scratch_need/totlit + mutation fuzz; tests/test.py
aurora6x roundtrips (1-24 B loop + text/repetitive/random-ish/
multi-block); bench_budget.py DEFAULT_ECHO adds aurora6x.  Verification:
LTO make test RC=0 (925 ok lines, 0 failures; tests/test.py 2681 cases
0 fails; aurora6test ok); make tear-test 18 pass / 0 fail (2,547
expect); UBSAN clean on aurora6test; valgrind 0 errors / no leaks on
the reduced aurora6 driver; scorecard 16 wins / 0 losses / 1 tie of 17
(binary size 1,200,668 vs 1,316,424 B; log /tmp/scorecard45.log).
Docs: docs/SPEC.md item 91, docs/STATUS.md, docs/PERFORMANCE.md,
README.md.

Latest (2026-12-25, Streaming fastrec profile, SPEC 92, gate met): new
opt-in profile 55 `fastrec` (compact container / v6 full-profile session
preamble `0xE7`, `senc3 64 fastrec`, `bench_stream.py --echo-codecs
echo-fastrec`): FAST model set with the NCI column context on M_SPARSE,
a field-aligned previous-line context on M_IND, column-class mixer/APM
contexts, and an 8,192-entry sparse-map cap for M_SPARSE/M_IND (shared
overflow entry) so text-like data does not grow VmHWM.  v6 preamble
`0xE7 | profile(8) | flags(8)` (bit0 fixed, bit1 streams, bit2 CRC,
bits3-4 lanes-1) + varints carries profile ids > 31; data frames use the
v5 short/extended format unchanged; full-profile override `0xE8 |
profile(8) | (lanes-1)(8)`.  Old decoders reject 0xE7/0xE8 with
ECHO_ERR_MAGIC; existing profiles/streams byte-identical (128 harness
comparisons: 4 classes x 64/256 B x fast/max/smart/fast-smart x chdr
0/1/2/3, 0 diffs).  Gate MET on the four-class mean (harness, non-LTO
-O3 -mcpu=native, load 1.5-3.7, sizes exact): 64 B x 1000 echo-fastrec
0.186 (11,350 / 5,382 / 5,770 / 25,123 B) vs zstd -19 stream 0.191
(12,343 / 4,223 / 7,407 / 24,801 B) = -2.4% (echo-fast v5 0.200 =
+4.8%); 256 B 0.1477 vs 0.1731 = -14.7% (echo-fast 0.1575, -6.2%);
1 KiB 0.1353 vs 0.1669 = -18.9% (echo-fast 0.1432, -5.6%); 64 KiB x 20
681,852 vs 871,129 B = -21.7% (echo-fast 732,639, -6.9%); 1 MiB x 2
1,081,130 vs 1,382,628 B = -21.8% (echo-fast 1,159,790, -6.8%).
Per-class 64 B vs zstd: logs -8.0%, telemetry +27.4% (was +42.2%),
json -22.1%, text +1.3%.  VmHWM not worse (64 B 4,352 / 2,628 / 3,348 /
5,368 KiB vs fast 4,824 / 2,792 / 3,640 / 6,200; 256 B and 1 KiB all
lower; 64 KiB/1 MiB within +-124 KiB); init 0.003-0.052 ms; 64 B
first-byte 0.71-1.08 ms vs fast 0.67-1.33 ms; per-message medians within
noise.  Rejected: full NCI profile in session (48,201 B = -1.2% but
VmHWM text 9,604 KiB, +3.6 MB), NCI+FAST mask uncapped (48,441 B,
VmHWM text 9,344 KiB), NCI subsets (0x22 48,255 B -1.1%, 0x32 47,876 B
-1.8% VmHWM text 8,508 KiB, 0x62 47,559 B -2.5% VmHWM text 7,140 KiB;
shipped 0x62+cap 47,625 B -2.4% VmHWM not worse), prism on 64 KB
telemetry (4,050 B but whole-stream only), bit-packed v6 frames
(per-message coder termination measured 0.55-0.58 B/msg = ~2,200 B over
4,000 messages; a bit-packed format could recover ~1,250-1,750 B but
needs a new streaming decode API; follow-up).  Verification: sessiontest
19 tests pass (new 16-19: v6 preamble compact/robust, variable lengths +
smart + sync/digest, 0xE8 override + CRC corruption, fastrec sparse cap
roundtrip); tests/test.py fastrec session/block roundtrips + 40 mutated
v6 streams x 5 option sets.  LTO build: ./echo 1,192,476 B (zstd
1,316,424 B, 123,948 B below; +4,096 B vs master 1,188,380 B),
echo_text 1,241,628 B; make test on the LTO build passes (codertest
400,000 cases 0 failures, prototest, sessiontest 19 tests, bcjtest,
ppmtest 0 failures, prismtest, zf5test, aurora6test, cmfasttest,
cmfast2test, fppmtest, tests/test.py all tests passed 2681 cases 0
fails, hdr_fuzz 7 passed, numeric 7 passed, pturbo, prism); make
tear-test 18 pass / 0 fail (2,575 expect calls); UBSAN (-O1 -g
-fsanitize=undefined -fno-sanitize-recover=all) sessiontest 19 tests
pass, CLI roundtrips senc3 64/256 fastrec, senc2 chdr5 fastrec and block
enc/dec fastrec exact, 120 mutated v6 streams no crash/UB; valgrind
memcheck 0 errors / no leaks on senc3, sdec3, enc and dec fastrec (64 KB
telemetry, exact roundtrip); scorecard 16 wins / 0 losses / 1 tie
(binary size WIN 1,192,476 vs 1,316,424 B; size all corpora 756,926 vs
1,045,843 B; target domain 285,378 vs 551,031 B; numeric 285,435 vs
588,193 B; tiny messages 254 vs 337 B; tiny latency 7,971 vs 15,644 ms;
peak RSS speed 2,224 vs 3,572 KiB, size 11,648 vs 12,088 KiB; bulk
enc/dec 5/5; parallel 449/196, 1106/381 MB/s).  Byte-identity with the
final LTO binary vs master non-LTO echo (22871f7b): 108 session
comparisons (6 inputs x 18 option sets: senc3 fast/max/smart/fast-smart/
lite/nci/bin/numeric/byte/lz/zfast, senc2 chdr 0/3/4/5, chdr5
sync/digest, robust) + 84 block comparisons (6 inputs x 14 profiles) =
192 comparisons, 0 diffs; master sdec3 rejects v6 streams (0 frames ok,
1 bad, 0 bytes) and 0xE8 frames (1 bad, 0 bytes).  Docs: docs/SPEC.md
item 92 (after 91), docs/STATUS.md, docs/PERFORMANCE.md, README.md;
docs/GOALS.md streaming item updated.

Latest (2026-12-25, Aurora6 small-file codec at >=200 MB/s decode,
SPEC 88, gate met): new opt-in profile 52 `aurora6` / block codec 11
`aurora6blk[:KB]` (separate object src/aurora6.c/h): LZ77 + static
Huffman literals (1-2 backward streams, 13 literal context modes) and
sequences (separate LL/ML/OF tables, 2 reps, 4 sequence mappings),
optimal DP parse with fractional prices (6 variants, 13 literal modes,
4 sequence mappings, picks the smallest actual encoded size; >128 KiB
fast path, >1 MiB raw fallback), 3 embedded warm streams decoded twice
before the timed decode, exact scratch size via aurora6_scratch_need().
Merged head = master 8923f1f6 (zf7/fppm/esp32/SPEC 89) + SPEC 88 +
thread-safety/hardening fixes (commit df7892c1).  Official B=200 replay
on the merged-head LTO binary: **30/42 wins** (baseline 25/42; 5 flips:
paper1 17,555 B at 251.95 MB/s, paper3 17,175 B at 230.33, paper6
12,703 B at 233.77, progc 12,748 B at 250.70, cp.html 7,672 B at
258.98; zstd B=200 17,618 / 17,183 / 12,728 / 12,790 / 7,713 B;
measured while a sibling LTO build was active, so conservative; the
pre-merge quiet-box run measured 258.06 / 225.85 / 235.22 / 252.30 /
258.98 MB/s).  fields.c 2,992 B at 161.59 MB/s (zstd 3,015 B; 195.61
pre-merge) and paper4 5,298 B at 174.82 MB/s (zstd 5,520 B; 179.54
pre-merge) are below 200 and remain losses; paper2/progp/obj1/obj2/sum
lose on size; samba >1 MiB falls back to raw.  Decode Ir (cachegrind,
excluding a6_init): fields.c 104,389 (was 128,328), paper3 545,477 (was
660,026).  Binary: ./echo 1,188,380 B (sha256
8bad2db1bb3f1146ba49f5a43b17a4cfd0dbc2e856dfc601e0f2a1c440298252),
128,044 B below zstd 1,316,424 B (122,880 B smaller than master
8923f1f6's 1,311,260 B); aurora6.o is -O2 -fno-unroll-loops -fno-lto
(the LTO link's -O3/unrolling was 10-15% slower on the decode loops),
paid for by compiling the CM predictors (echo.o/echotxt.o/echonn.o/
echosmall.o) with -Os -fno-unroll-loops (CM streams byte-identical).
Thread safety: a6_init() acquire/release atomics + constructor,
_Thread_local g_a6_error (parallel blk_worker decode safe); hardening:
a6_slow_seq uint64 litpos+ll check, a6_seq_tab_init rejects base >=
2^23.  Verification: LTO make -j2 RC=0; non-LTO make test RC=0 (891 ok
lines, 0 failures); LTO make test RC=0 (891 ok lines, 0 failures); make
tear-test RC=0 (18 pass / 0 fail / 2,582 expect() calls); UBSAN clean
on 7 target roundtrips + edge cases + aurora6blk + parallel decode +
aurora6test (fixed two UBSAN issues: a3 offset base init shift >= 32
and n=0 shift by 64); valgrind memcheck 0 errors on 7 target decodes
(leak-check=full) and 24 mutated streams; existing profiles
byte-identical vs master 8923f1f6 (208 comparisons, 0 diffs: 12 targets
x aurora3/aurora3f/aurora3s/aurora3s46/aurora4/aurora3s16/zf5bcj2/zf7
+ 10 scorecard files x zf5/zf5:1048576/zf5:65536/zf5bcj/zf5bcj2/zf6/
zfca/turbo/auto/zf7) and aurora6 streams byte-identical vs pre-merge
LTO (12 targets, 0 diffs); scorecard 16 wins / 0 losses / 1 tie of 17
(binary size 1,188,380 vs 1,316,424 B; log /tmp/scorecard_merged.log).
Docs: docs/SPEC.md item 88 (after 85, between 87 and 89),
docs/STATUS.md, docs/PERFORMANCE.md, README.md; docs/GOALS.md not
ticked (B5 overall remains open; the B=200 tier gate is met).

Latest (2026-12-25, B=200 near-miss flips: aurora3s16, zf5bcj2, zf5 table
build, SPEC 89): opt-in presets/tokens + byte-identical decoder speedups
for the 7 B=200 near-miss targets (obj1, sum, paper1, progc, obj2,
paper2, progp); existing profiles/tokens keep byte-identical streams
(42 streams = 6 targets x 7 profiles: aurora3s, aurora3s46, aurora3,
aurora4, zf5, zf5bcj, zf5:65536; IDENT_FAIL=0).  Changes: `aurora3s16`
token (profile 44, encoder preset only, master binary decodes the
streams; forces small config 16 = 4 literal contexts, raw_sel 2, 4
tables; new `aurora3_raw_compress_small_cfg` + `g_small_force` in
src/aurora3.c, token in src/cli.c); `zf5bcj2` token + BCJ filter id 6
(`BCJ_FILTER_VAX2`, src/bcj.c/bcj.h/cli.c: VAX a.out filter restricted
to the text segment, magic 0x107/0x108/0x10b, a_text at offset 4, header
1024 for 0x10b else 32; obj1 9,397 B byte-identical to zf5bcj, all 737
0xEF operands in text; old filter 5 streams unchanged; new filter id 6
needs the new binary; tests/cmfasttest.c, tests/cmfast2test.c and
tests/fppmtest.c bad-filter id updated 6 -> 7); zf5 table build (src/zf5.c:
`zf5_fill_u16` do-while, all call sites start = c*n with n a power of 2;
new `zf5_nz16` NEON nonzero mask helper in `huff_dec_init_rev`/
`huff_dec_init_joint`; byte-identical; cachegrind obj1 zf5-only decode
548,728 Ir / 7,612 Bcm -> 540,237 Ir / 7,021 Bcm, -8,491 Ir (-1.55%) /
-591 Bcm (-7.8%)); super_tab threshold 16384 -> 4096 in the four nd1
loops (byte-identical; cachegrind CLI decode paper1 Bcm 18,992 vs
19,231, progc 18,387 vs 18,647); bench/bench_budget.py DEFAULT_ECHO
adds aurora3s16 and zf5bcj2 (zf5bcj2 before zf5bcj).  Gate NOT met:
official B=200 replay on the merged LTO binary 25/42 (baseline cache_p85
25/42; no new flips in the loaded run; paper1 aurora3s16 17,608 B at
196.89 MB/s = 1.6% short of 200; interleaved 15-rep A/B min 256 us =
207.7 MB/s vs aurora3s46 min 274 us = 193.3 MB/s, 6.6% faster min,
predicts a flip on a quiet box = 26/42; progc aurora3s16 12,789 B at
134.73 MB/s on a load spike, interleaved min 182.5 MB/s vs s46 174.5
MB/s; a second replay run under load 6 measured paper1 aurora3s16
163.57 MB/s on a load spike).  Remaining targets: progc needs 1.10x;
obj1 1.14x (zf5bcj 9,397 B @174.83); paper2 needs -152 B and 1.01x
(aurora3s 27,709 @198.07 vs zstd 27,557); progp needs -48 B (aurora3s46
10,496 @209.23 vs zstd 10,448); obj2 needs -2,719 B or 1.83x (aurora3
70,171 @109.26 ratio met); sum needs -1,920 B or 1.74x (aurora3 11,015
@~115 ratio met).  Rejected: split literal tables (paper2 1.064x, progp
1.085x slower); byte-split literal tables (cachegrind paper1 cfg16 total
697,608 Ir / 9,669 Bcm vs pre-split 661,649 / 9,860; fused 458,170 /
4,970 vs 442,455 / 5,176 -> +36k Ir, -191 Bcm, net loss); new
small-profile configs 40-49 (paper2 best 27,694 = 137 B over zstd
@179.6 MB/s; progp best 10,497 = 49 B over @212.8/196.7 MB/s); parse
sweeps (paper2 cfg1 best 27,671 = 114 B over; progp cfg1 best 10,460 =
12 B over); -O3 -fno-unroll-loops for aurora3.c (paper1 cfg16 657,974
Ir / 9,736 Bcm vs -O2 662,368 / 9,687, speed 252.9 vs 256.9 us, object
327,384 vs 236,784 B).  Merged head: branch spec89-b200-near-miss, commit 66e55cb4 (merged
origin/master 3341f036 = SPEC 84 fppm + SPEC 87 esp32; conflicts resolved
in docs/SPEC.md, docs/PERFORMANCE.md, bench/bench_budget.py).
Merged-tree verification: LTO make -j4 RC=0; ./echo 1,315,356 B (sha256
9d00380e143f27e1cd0a3cc2e2c8d0a5d468c9109d3ddeaee8338d0dbc0d046e),
1,068 B below zstd 1,316,424 B (master 3341f036 1,311,252 B; code segment
ends at 0x13fff8, 8 B below the 0x140000 4 KiB boundary); ./echo_text
1,307,164 B; LTO make test RC=0 (763 ok lines; C tests coder 400,000/0,
protocol/session/bcj/ppm/prism/zf5/cmfast/cmfast2/fppm passed;
tests/test.py all passed; hdr_fuzz 0 failures; numeric; pturbo; prism all
passed); non-LTO make test RC=0 (763 ok lines); make tear-test RC=0 (18
pass / 0 fail / 2,579 expect() calls, 21.1 s); scorecard 16 wins / 0
losses / 1 tie of 17 (binary size 1,315,356 vs 1,316,424 B; tiny latency
4,701 vs 8,748 ms; speed RSS 2,188 vs 3,588 KiB; size RSS 11,724 vs
12,104 KiB; parallel 4T enc 252/77, dec 572/154 MB/s).  Pre-merge tree
(base 95e11ef9): UBSAN clean (8 targets x aurora3/aurora3f/aurora3s/
aurora3s46/aurora3s16 roundtrips + obj1 zf5bcj2/zf5bcj + alice29 x 4
profiles, fail=0); valgrind memcheck 0 errors (8 targets x
aurora3s46/aurora3s16 + obj1 zf5bcj2 leak-check=full, 24 mutated streams
leak-check=no); aurora3s16 streams decode with the master binary;
zf5bcj2 obj1 stream byte-identical to zf5bcj; valgrind re-run on the
merged LTO binary 0 errors (VG_DONE fail=0).  Docs: docs/SPEC.md item
89 (after 85), docs/STATUS.md, docs/PERFORMANCE.md, README.md;
docs/GOALS.md not ticked (gate not met).

Latest (2026-12-24, ESP32-S3 real hardware, SPEC 87): shipped a real
ESP-IDF v5.3 firmware project under `esp32/idf/` for the attached
ESP32-S3 (240 MHz, 8 MB octal PSRAM, 16 MB flash, USB-Serial/JTAG):
`set(COMPONENTS main)`, `-Os`, `--wrap=malloc/calloc/realloc/free`
(>=4096 B to PSRAM), `rderr/esp-idf-zstd` 1.5.7, and the unmodified
`src/echo.c`/`proto.c`/`session.c`/`numeric.c` compiled three times with
the `tiny`/`balanced`/`max` flags (`-DECHO_PREFIX` + `rename.h`);
`src/fb.c` once with `-DRECIP=0`.  `src/echo.h` now guards `ECHO_HIST_MAX`
with `#ifndef`; host LTO `./echo` byte-identical to master 6b175c1f
(1,311,252 B, sha256 867a0c93...) and `make test` RC=0 on the merged head.
Firmware image `build/echo_esp32s3.bin` 1,548,816 B (63% free in the 4 MB
factory partition).  Host reference payload sizes (same flags): tiny
16,172 / 69,203 / 40,353, balanced 14,705 / 54,676 / 32,577, max 14,475 /
53,467 / 31,227 (telemetry/tele2/json); host zstd 1.5.7 -1 32,447 /
92,554 / 63,192, -3 32,818 / 94,756 / 64,384, -19 24,134 / 75,792 /
50,896.  On-device run BLOCKED: the ESP32-S3 flash read 0x85/0x2018 at
22:42 UTC, then from the first flash attempt (23:25 UTC) read 0x1f/0xffff
(status 0x1f1f, SFDP FF), stub failed, `--no-stub` erase/read hung; the
Pi logged undervoltage (throttled=0x50000); a root-hub port power cycle
and RAM ROM-command probes did not recover it; the board disconnected
from USB at 23:53:02 UTC and did not re-enumerate; the XIAO never
enumerated.  No on-device timing/size claimed.  Docs: `docs/SPEC.md`
item 87, `docs/STATUS.md`, `esp32/RESULTS.md`, `esp32/README.md`,
`esp32/idf/README.md`, `README.md`.

Latest (2026-12-24, ZF7 ultra-fast codec, profile 51 / block codec 10,
SPEC 86): shipped opt-in profile 51 (`zf7`, block codec 10
`zf7blk[:KB]`) as a separate object `src/zf7.c` under the ZF7_*
namespace, compiled `-O2 -fno-unroll-loops`.  New stream format
("ZF7\0" magic): 3 hlen varints (hlen[3] derived), mode byte bit 7 =
rk3 fast-loop hint, direct offset encoding (off, not off-1), 4-stream
interleaved 11-bit Huffman table with shift-8 entries `(tv << 8) | len`
(one ALU op/token saved; `b <<= (e & 63)` keeps the C well-defined and
compiles to the same `lsl` on AArch64), chunked token buffer (2048
groups = 32 KiB) balancing L1/L2, header-selected rk3-only vs general
fast loop, `size_t` fast-loop vars.  42-file portfolio 76,367,639 B
(-94 B vs zf6 76,367,733 B; every file 1-4 B smaller).  In-process
decode (shipped LTO decoder, min of 5-7 reps, pinned core 0, interleaved
A/B vs zf6 baseline): 710.1 MB/s at load 3.6 vs baseline 600.1 MB/s at
the same load (min ratio 0.845, median 0.857; 14-15.5% faster); earlier
runs at load 5.0-6.2: 665.1-692.7 MB/s vs baseline 568.2-594.2 MB/s
(min ratio 0.852-0.860, median 0.853-0.870).  Gate >=700 MB/s at <= zf6
size met: 710.1 MB/s at load 3.6, 76,367,639 B <= 76,367,733 B.  Decode
Ir/Bcm (lab -O2, decode-only): enwik8_8m 30,898,400 / 132,434 (zf6
41,397,327 / 139,603, -25.4% / -5.1%); mozilla 146,935,110 / 1,989,946
(zf6 183,884,047 / 1,985,044, -20.1% / +0.2%); webster 127,028,443 /
946,196 (zf6 165,922,324 / 950,806, -23.4% / -0.5%); dickens 41,239,979
/ 47,374 (zf6 54,042,148 / 50,913, -23.7% / -7.0%).  VmHWM decode
enwik8_8m 13,084 KiB, webster 54,848, mozilla 71,324; encode enwik8_8m
68,084, mozilla 210,672.  Hardening (review fix): tokMode=1 Huffman
stream readers bounded by lim[k] = ss[k] + hlen[k] + 8; upfront
hlen[k] >= ceil(rem_k*minLen/8) check; fast chunk loop only with
headroom (need = (m/4)*6 + 16); checked 4-stream tail decoder fails
cleanly ("bad huffman stream"); post-decode bit position <= 8*hlen[k].
Fast path unchanged: portfolio A/B 752.6 vs 639.4 MB/s at load 1.2
(min ratio 0.8497, median 0.8474).  Verification (merged master
46d35d1a: SPEC 84 fppm, SPEC 85 aurora3 speedups, SPEC 87 ESP32-S3,
SPEC 89 near-miss flips; SPEC items 84/85/86/87/89 in numeric order):
LTO make -j2 RC=0; LTO ./echo 1,311,260 B (sha256 6135a913..., 5,164 B
below zstd 1,316,424 B; cmfast.o -Os offsets zf7.o's +20 KB;
./echo_text 1,307,164 B); make
test (C tests + Python suites incl. zf7 roundtrips 1..24 B, zf7blk,
truncated, 11 crafted malformed streams, 4 crafted Huffman bounds
streams, Huffman token mode seq1/seq5, hdr_fuzz zf7) RC=0; make
tear-test RC=0; UBSAN clean on 5 target stream decodes + 5
encode/decode roundtrips; valgrind memcheck 0 errors on 5 stream
decodes + 1 encode and on the 4 crafted Huffman bounds streams;
scorecard 16 wins / 0 losses / 1 tie of 17 (binary size 1,311,252 vs
1,316,424 B; size all 756,926 vs 1,045,843 B; target 285,378 vs
551,031; numeric 285,435 vs 588,193; tiny size 254 vs 337 B; tiny
latency 6,677 vs 11,749 ms; speed RSS 2,180 vs 3,464 KiB; size RSS
11,632 vs 12,108 KiB; deps 4 vs 7; determinism tie; incompressible
200,004 vs 200,019 B; segmented 163,476 vs 317,720 B; bulk enc/dec 5/5;
model bytes win; feature surface win; parallel 4T enc 340/110, dec
834/338 MB/s; log /home/timmy/tmpbuild/echo40/scorecard_zf7_final.log);
existing profiles/streams byte-identical (no edits to zf5.c/zf6.c;
aurora3.c changes come from master SPEC 85; zf6/zf5/aurora5 roundtrips
pass); cmfast.o compiled -Os (codegen only, streams unchanged).  Docs:
docs/SPEC.md item 86 (after 83), docs/STATUS.md, docs/PERFORMANCE.md,
README.md, docs/GOALS.md; bench_budget.py DEFAULT_ECHO adds zf7.

Latest (2026-12-24, Aurora3 decoder speedups for B=200 small files, SPEC
85): byte-identical decoder-only optimizations in src/aurora3.c shared
by profiles 41/42/44/45/46/47 (no format/encoder/profile change;
encoder output byte-identical for 40 streams = 8 targets x
aurora3/aurora3f/aurora3s/aurora3s46/aurora4; all existing streams
decode identically): removed 6 unconditional memsets in
decompress_block_impl (litrun_len/len_len/dist_len are fully written;
run_freq/len_freq/dist_freq only memset when ru&1/2/4), removed 4 dead
dist_de memsets, repacked dist_de to mask|base<<32|eb<<56, branchless
r3_dec_bin, new hbr_get_sym helper for the sparse literal-length/table
loops, hoisted SET_TAB_NZ locals, shared a3_build_super_tab, hoisted
LREFILL lend8/lend128 in a3_lit_run and fused/fused3/fused2 (not
a3_exec_chunk: +1,838 Ir on geo), 6x literal unroll in a3_exec_chunk
EXEC_LOOP_BD, removed volatile from the aarch64 bfi asm in fused3
LIT_D, litbuf padding 2048->256.  Decode Ir vs master 81314fe7:
fields.c -4.2%, paper4 -4.2%, cp.html -3.2%, progc -3.0%, paper6
-3.1%, paper3 -3.5%, paper1 -3.1%, geo -6.1%; Bcm -0.1% to -3.7%.
CLI CPU time A/B (final LTO base vs opt9, interleaved, CPU 1, 10 reps,
load ~5-7): min ratios 0.806-0.981, median ratios 0.868-0.977 (opt9
5-15% faster).  Gate NOT met: official B=200 replay on the merged LTO
binary (cache_p85 derived from cache_p83, CPU 2, reps 5, load ~5-7)
25/42 wins (baseline cache_p83 25/42; no new flips in this loaded run;
an earlier reps-5 run on the old-master binary under load 2-4 measured
paper1 aurora3s46 200.61 MB/s = 17,541 B < zstd 17,618 B, which would
be 26/42 on the new-master cache; A/B ratios applied to quiet-box
cache_p83 predict paper1 ~230 and progc ~223 MB/s = 26-27/42).  The
remaining targets need 1.09-2.14x (paper3 1.09x at 183.17 MB/s, paper6
1.34x, cp.html 1.45x, geo 1.67x, fields.c 2.03x, paper4 2.14x); even
warm, fields.c 179.5, paper4 162.6 and geo 131.6 MB/s are below 200.
Negative result recorded in docs/SPEC.md item 85 (after 83).
Verification (merged LTO binary = master 81314fe7 + this change): LTO
make -j2 RC=0 (547.2 s): ./echo 1,294,868 B (sha256
5b975b3efa35a5cae4e56ef6503609411b85104afe97f84b82ec403a1863aa01),
./echo_text 1,298,964 B (sha256
d6b0773a46c18ecc3226272e793b58724befb5e9b3a6d213c1127922a637aa5d),
21,556 B below zstd 1,316,424 B (4,096 B smaller than master
81314fe7's 1,298,964 B); non-LTO make test RC=0 (734 ok lines, 0
failures); LTO make test RC=0 (11m8.6 s; 734 ok lines, 0 failures; C tests coder 400,000/0, protocol/session/bcj/ppm/prism/zf5/cmfast/cmfast2 passed; tests/test.py all passed; hdr_fuzz 0 failures; numeric; pturbo; prism all passed); make tear-test RC=0 (18
pass / 0 fail / 2,578 expect() calls); UBSAN clean on 32 profile
decodes + 8 aurora3s46 roundtrips + alice29 4 profiles; valgrind
memcheck 0 errors on 8 target decodes and 0 memory errors on 24
mutated streams (CLI leaks out/scratch on the error-exit path,
pre-existing); scorecard 16 wins / 0 losses / 1 tie of 17 (binary size
1,294,868 vs 1,316,424 B; log /tmp/scorecard_p85.log).  Docs:
docs/SPEC.md item 85 (after 83), docs/STATUS.md, docs/PERFORMANCE.md,
README.md; docs/GOALS.md not ticked (gate not met).
Latest (2026-12-24, FPPM: fast PPM / LZ77+matched-literal codec,
profile 49 `fppm`, codec 9, SPEC 84, gate NOT met — negative result):
shipped opt-in profile 49 (`fppm`, `src/numeric.h`), separate object
`src/fppm.c` / `src/fppm.h`, block codec 9 (`fppmblk[:KB]`), no auto
trial; existing profiles and streams untouched.  Two block modes chosen
by the encoder: mode 0 pure PPM (orders 4/2 + o1/o0 fallback, update
exclusion, 2-way order-4 hash table 2^14 buckets, direct order-2 table
2^13, 4 inline symbols per 12-byte slot, pool blocks 8/16/32/64 with
group sums, adaptive escape table esc_p[4*13] indexed (k, totb),
rescale at count 255 or tot 4095); mode 1 LZ77 (hash4 20-bit head, ring
prev up to 8 MB, depth 32, nice 64, maxlen 4096, minmatch 4, 4 rep
distances, lazy) + LZMA-style matched-literal binary tree coder (8
contexts x 0x300 probs) + adaptive bit-tree command coder; BCJ filter
detection; CRC32 payload; flags bits 0-1 mode, bits 3-5 filter.  Mode
trial: n <= 1 MiB encodes both modes in full and keeps the smaller;
n > 1 MiB trials both modes on a 1 MiB middle sample.  Gate NOT met:
42-file aggregate 58,483,420 B vs zstd -19 56,694,745 B = +1,788,675 B
(+3.15%; smaller on 24/42 files, larger on 18/42); decode CPU median
3.91 MB/s, min 1.40 (grammar.lsp), max 61.98 (nci); >=20 MB/s on 6/42
(samba 21.88, kennedy 31.77, xml 41.47, ptt5 44.03, pic 44.58, nci
61.98), >=50 MB/s on 1/42 (nci); mode 0 files (33/42) 1.40-6.50 MB/s,
mode 1 files (9/42) 12.14-61.98 MB/s; encode CPU 0.22-3.46 MB/s median
1.15.  Text wins (mode 0): dickens 2,672,230 vs 2,849,941 (-6.2%),
mr 2,649,849 vs 3,107,144 (-14.7%), osdb 2,899,770 vs 3,100,173
(-6.5%), x-ray 4,799,753 vs 5,129,823 (-6.4%), webster 8,619,831 vs
8,679,359 (-0.7%), reymont 1,295,169 vs 1,348,458 (-4.0%), alice29
44,477 vs 49,211 (-9.6%), asyoulik 40,982 vs 45,137 (-9.2%), lcet10
111,744 vs 121,336 (-7.9%), plrabn12 147,256 vs 167,438 (-12.1%),
book1 236,167 vs 264,765 (-10.8%), book2 165,158 vs 173,849 (-5.0%).
Binary losses (mode 1): samba 4,497,634 vs 3,897,788 (+15.4%) @21.88,
xml 557,705 vs 452,941 (+23.1%) @41.47, mozilla 16,564,611 vs
15,065,760 (+9.95%) @14.66, nci 2,180,884 vs 1,664,984 (+31.0%)
@61.98, kennedy.xls 70,160 vs 64,825 (+8.2%) @31.77, ptt5 48,959 vs
43,640 (+12.2%) @44.03, ooffice 2,764,600 vs 2,595,003 (+6.5%) @2.59,
sao 5,159,844 vs 5,000,572 (+3.2%) @1.82, enwik8_8m 2,439,457 vs
2,365,441 (+3.1%) @4.17, obj2 80,682 vs 70,224 (+14.9%) @13.84, pic
48,959 vs 43,640 (+12.2%) @44.58.  Official replay (cache_p84 =
ECHO-37's cache_p83 + fresh fppm measurements, pinned CPU 1, load
8-11): 235/294 = 79.9% (unchanged from master 81314fe7; B=1/2/5/10/50
42/42, B=200 25/42, B=600 0/42); fppm chosen 0 times at every budget,
0 cells flipped vs master or vs pre-aurora5 baseline e0206897.
Merged with master 95e11ef9 (SPEC 85 aurora3 decoder speedups).
Verification (merged LTO binary = master 95e11ef9 + fppm, after the
review fixes: RC inlim/err bounds on truncated streams, thread-safe
table init via constructor + atomic guard, CRC table in init_tables,
truncated-stream and parallel fppmblk regression tests): LTO
`make -j2` RC=0 (7m58s under load 7-11); ./echo 1,311,252 B (sha256
867a0c93...), ./echo_text 1,307,156 B (sha256 83c72966...), 5,172 B
below zstd 1,316,424 B (master 95e11ef9 1,294,868 B + fppm 16,384 B of
pages); scorecard 16 wins / 0 losses / 1 tie of 17 (binary size
1,311,252 vs 1,316,424 B; size all 756,926 vs 1,045,843 B; log
/tmp/scorecard_p84c.log); cachegrind decode Ir/byte alice29 mode 0 284.1 Ir/byte
(283.0 excl. startup), ptt5 mode 1 59.5 Ir/byte (59.2 excl. startup);
VmHWM decode alice29 7,900 KiB, ptt5 7,912 KiB (CLI baseline 7,888
KiB), encode alice29 7,912 KiB, ptt5 8,324 KiB; UBSAN clean on
fppmtest; valgrind memcheck 0 errors / 0 leaks on alice29 and ptt5
decode; LTO `make test` RC=0 (17m10s under concurrent load; 763 ok
lines, 0 fail; fppmtest passed; hdr_fuzz 2,512/0); `make tear-test`
RC=0 (18 pass / 0 fail / 2,553 expect() calls, 99.99 s); non-LTO
`make test` RC=0 (16m59s; 763 ok lines, 0 fail; fppmtest passed;
hdr_fuzz 2,512/0); valgrind memcheck 0 errors / 0 leaks on fppmtest
(incl. truncated mode-1 1 MiB random stream 5..40 bytes with 1 MiB cap
and 200 KB mode-0 stream) and the standalone repro; parallel fppmblk
decode test (mode-0 blocks, threads 4) passes.  Docs:
docs/SPEC.md item 84 (after 83), docs/STATUS.md, docs/PERFORMANCE.md,
README.md; bench_budget.py DEFAULT_ECHO adds fppm; docs/GOALS.md not
ticked (gate not met).

Latest (2026-12-24, ZF5 small-file decode speed + geo/obj1 B=200, SPEC
83): premise correction: the brief's claim that zf5 already beats
zstd's B=200 size on geo/sum/progc/paper6/paper3/cp.html/obj1/fields.c
compared zf5 with zstd -1, not zstd's B=200 selection; zf5 is 0.68-17.3%
larger on all 8.  Shipped zf5 decode optimizations (byte-identical
streams; encoder output cmp-identical to master 21d7f987 on 5 files for
zf5, zf5:1048576, aurora5, aurora3s46), the `zf5bcj` token (VAX BCJ +
zf5), the VAX BCJ 8-byte SWAR scan (obj1 bcj_decode 52.37 -> 14.3-17.0
us), the larger embedded ZF5 warm stream (3,556 B, raw 16,270, 882
seq/1,296 lit), and CLI decode warmups (ZF5 cache-touch for inlen <=
262144, bcj_warm before dc0).  Decode-only Ir vs master: geo -14.9%,
sum -13.2%, progc -11.1%, paper6 -11.0%, paper3 -9.1%, cp.html -17.0%,
obj1 -19.5%, fields.c -24.5%.  Final LTO CLI decode CPU (min of 15,
load ~7): geo 209.0 MB/s (zf5), zf5:65536 207.3, zf5:1048576 206.0;
sum 242.0; progc 233.0; paper6 236.7; paper3 227.0; cp.html 229.9;
obj1 zf5 195.5, zf5bcj 183.8; fields.c 171.5.  6/8 targets >=200 MB/s
with zf5.  Official B=200 replay (final LTO binary, 27 profiles incl.
zf5:65536/zf5bcj, cache_p83 derived from cache_p82, zf5-family
remeasured across 42 files, geo/obj1 re-measured reps 5 on load 3.5-3.8):
25/42 wins (baseline 24/42; +1 flip calgary/geo zf6 83,413 ->
zf5:65536 68,174 < zstd 68,426; no losses).  Gate >=30/42 NOT met:
the remaining 5 wins need the 6 ratio-gap targets (sum/progc/paper6/
paper3/cp.html/fields.c) served by a zstd -19/-22-class ratio codec at
>=200 MB/s (aurora3s46 is ECHO-39's track).  obj1 negative result:
zf5bcj 9,397 B < 9,829 B (ratio met) but 183.8 MB/s < 200 MB/s (warm
zf5 decode 86.5 us + BCJ 14.3 us, cold penalties ~10.5 + ~6 us).
Verification: LTO make -j2 RC=0; non-LTO make test RC=0; LTO make test
C tests passed and the Python suite passed on rerun (the first run hit
a transient OOM kill of a sibling python3 under load 12.25; echo enc
aurora3 6B reproduced OK directly); make tear-test RC=0 (18 pass / 0
fail / 2,591 expect() calls);
UBSAN clean on 11 target stream decodes + 5 encode/decode roundtrips;
valgrind memcheck 0 errors on 5 streams; scorecard 16 wins / 0 losses /
1 tie of 17; final LTO ./echo 1,298,964 B (sha256 dc9dcab...), 17,460 B
below zstd 1,316,424 B; ./echo_text 1,303,060 B.  Docs: docs/SPEC.md
item 83 (after 82), docs/STATUS.md, docs/PERFORMANCE.md, README.md;
bench_budget.py DEFAULT_ECHO adds zf5:65536, zf5bcj; docs/GOALS.md not
ticked (gate not met).

Latest (2026-12-24, Aurora5: samba/xml/mozilla B5 ratio gaps, profile 47
`aurora5`, SPEC 82): shipped opt-in profile 47 (`aurora5`, reusing
block codec 8's raw block format version 2: 4 extra header bytes for
ndctx/lenctx/runctx modes; no new codec id, no auto trial) as variant 2
of `src/aurora3.c`, plus the `zf5:W` window token (same profile 38,
same wire format, default `zf5` byte-identical).  Merged with master
e0206897 (aurora3s46 profile 46 + fused nd1 decoder loops, SPEC 81);
both profiles coexist.  Variant 2: adaptive matched-literal range
coder (LZMA-style binary range coder, 11-bit probabilities, shift 5,
64 clusters x 768 probs, uniform init 1024) for raw_sel=33 at
8 MB < n <= 32 MB; 128 distance contexts with pdb4 and lenctx_mode=5
(64 len contexts); config lists 4/18/24 entries (n<=1 MB / 1-8 MB and
>32 MB / 8-32 MB, the last adding nd=128/len=5); rANS disabled (ru=0,
static Huffman) for n > 32 MB.  Decoder fast paths: a3_dbase_tab[32]
lookup, prev_pdb skipped when ndctx<=64, ndctx==64/32 branches.
Gate MET on all 10 reachable cells: samba B=1/2/5/10/50 (3,888,948 B
vs zstd -19 3,897,788 B, -8,840 B; decode 62.01 MB/s replay,
63.7-64.9 MB/s quiet-box direct), xml B=10/50/200 (452,617 B vs
452,941 B, -324 B; decode 253.74 MB/s re-measured min of 5 on an idle
box; the replay's single reps-large=1 measurement hit sibling load:
144.02 MB/s), mozilla B=50 (14,761,272 B vs 15,065,760 B, -304,488 B;
decode 75.66 MB/s replay, 76.5-78.0 MB/s quiet-box direct) and
mozilla B=200 via `zf5:1048576` (17,986,491 B vs zstd -3 18,227,296 B,
-240,805 B; decode 286.71 MB/s).  Negative result: samba B=200 is
unreachable (zstd -19 3,897,788 B at 218.0 MB/s is eligible; Echo's
fastest >=200 MB/s profile on samba is aurora3f 4,830,376 B at
252.7 MB/s, 24% larger; aurora5 is 62-65 MB/s, zf5:1048576 is
4,894,484 B).  Official B5 replay (merged LTO binary = master e0206897
+ aurora5 + zf5:1048576, 25 profiles incl. aurora3s46, pinned CPU 0,
reps 3 / reps-large 1, cache /home/timmy/tmpbuild/echo36/replay/cache_p82.json
derived from ECHO-35's cache_p46_final.json, --offline, new profiles
measured fresh; xml|aurora5 re-measured with --only silesia/xml
--remeasure --reps-large 5 on an idle box, report regenerated from the
cache): 234/294 = 79.6% (baseline cache_p44c replay 222/294 = 75.5%;
ECHO-35 merged replay 224/294 = 76.2%).  Per budget: B=1 42/42
(51.87 vs 56.69 MB), B=2 42/42 (51.88 vs 56.69), B=5 42/42 (53.33 vs
56.69), B=10 42/42 (54.44 vs 56.69), B=50 42/42 (55.09 vs 58.34 MB),
B=200 24/42 (66.57 vs 69.33 MB; Echo serves 39/42, zstd 38/42), B=600
0/42 (115.08 vs 0.00 MB; Echo serves 25/42, zstd 0/42).  Flips vs
baseline: samba B=1/2/5/10/50, xml B=10/50/200, mozilla B=50/200 (10
cells from aurora5/zf5:1048576) plus alice29/asyoulik B=200 (from
merged master's aurora3s46/aurora3s); no losses.  B=50 chosen:
aurora4:16, aurora3:10, aurora5:10, aurora3s46:3, aurora3f:2,
aurora:1.  B=200 chosen: aurora3s:9, turbo:9, zf5:8, aurora3f:4,
zf5:1048576:2, aurora3:2, aurora3s46:1, zf6:1, aurora5:1, zfca:1,
aurora4:1.  aurora5 42/42 ok.  Verification (merged LTO binary): LTO
`make -j2` RC=0 (258.7 s): ./echo 1,290,772 B (sha256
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
(alice29 49,057 B); cachegrind decode Ir/byte (LTO binary, decode call
incl. process startup): xml 36,034,108 Ir = 6.74 Ir/byte, samba
594,747,534 Ir = 27.53 Ir/byte, mozilla 828,287,434 Ir = 16.17
Ir/byte; VmHWM decode (maxrss) xml 8,976 KiB, samba 30,996 KiB,
mozilla 81,664 KiB; VmHWM encode xml 184,460 KiB, samba 499,020 KiB, mozilla 1,142,404 KiB.  Rejected
with numbers: split high-adaptive/low-static literal coding (samba
literal stream 1,626,902 vs 1,606,379 B full adaptive); 8-bit
probabilities (1,633,936 B and slower 0.278 vs 0.204 s for 1.85M
literals); branchless rANS renorm (mozilla 1.20-1.59 vs 1.10-1.38 s
under the same load); ndctx<=32 for n>32 MB (mozilla 14,680,231 B at
0.888-1.234 s, no speed win); rANS for mozilla (14,669,963 B at
0.933-0.976 s = 52.5-54.9 MB/s, borderline B=50 vs Huffman 14,761,272
B at 0.678-0.711 s = 72.0-75.5 MB/s); block splitting, hash-chain + BT
combined finder, cmap_cond rejected earlier in the lab.  Restored the
functional A3_* env hooks dropped by the variant-2 rewrite (the
aurora3 chunk-boundary test needs A3_CFGONLY/A3_TOKENPEN).  Docs:
docs/SPEC.md item 82 (after 81), docs/STATUS.md, docs/PERFORMANCE.md,
README.md; bench_budget.py DEFAULT_ECHO adds aurora3s46, aurora5,
zf5:1048576; docs/GOALS.md not ticked (gate met on 10/11 cells, samba
B=200 recorded as unreachable).

Latest (2026-12-24, B=200 small-file decode speed follow-up, profile 46
`aurora3s46`, SPEC 81): shipped opt-in profile 46 (`aurora3s46`,
reusing block codec 8's raw block format; no new codec id, no auto
trial) and the new nd1 decoder loops (`a3_cmd_loop_huff_nd1_fused`,
`_fused2`, `_fused3`) shared with profiles 41/42/44/45/46.  Profile 46
encoder: `g_fast=1` + `g_small=1` + `g_small46=1`, 21 configs = the 20
profile-44 configs plus new config 20 {nctx_log2=2, ndctx=1,
raw_sel=22, ctx_fixed=1, shared_bm=1, lit_bits_sel=0, lenctx=0,
runctx=0, ntables=4, fine=0, variant=0}; raw_sel=22 (unused by
existing profiles) is a new literal context `(prev >> 5) & 3`
(a3_raw_bits(22)=2, a3_raw_size(22)=4, lit_mode=3); iters=5 for n <=
1 MB; actual-size selection with a 100 B allowance over min_act in
speed order `a3_small46_order` {20,16,10,0,17,11,1,18,19,12,13,2,3,4,5,14,15,6,7,8,9}
(reparse rpens {8,16,24} for n <= 1 MB).  Profile 44 encoder/config
list/selection unchanged: all 29 calgary+canterbury files profile 44
sizes match the baseline cache exactly (0 diffs); profile 41/42
output unchanged.  Decoder: `a3_cmd_loop_huff_nd1_fused3` for
ndctx=1/runctx=0/lenctx=0/fine=0/raw_sel=22/lit_mode=3 streams
(256/512-entry super table, 4-context 512-entry literal tables indexed
by `(prev >> 5) & 3`, aarch64 `bfi` literal index with pointer-offset
fallback, COPY16 ldp/stp, 4-literal unrolled EXEC_LITS);
`a3_cmd_loop_huff_nd1_fused2` for the other nd1 streams (15-28% faster
than the old nd1 loop on text files in interleaved A/B: paper1
367->297 us, alice29 813->654, asyoulik 742->578, paper3 320->269,
paper6 285->244, progc 266->228, cp.html 172->150, paper4 127->108;
fields.c 94->97, geo 855->841).  Profile 46 fits zstd's B=200
selection on all 10 target files (paper3 17,173 vs 17,183; paper6
12,704 vs 12,728; progc 12,737 vs 12,790; paper1 17,541 vs 17,618;
cp.html 7,621 vs 7,713; fields.c 2,980 vs 3,015; paper4 5,285 vs
5,520; alice29 49,057 vs 49,211; asyoulik 44,908 vs 45,137; geo
62,304 vs 68,426).  Final LTO binary: ./echo 1,249,820 B (sha256
c10120df86d49787a6ff9233b35065c5e355c2fb39839bf3467d44fb87d61793),
./echo_text 1,245,724 B, 66,604 B below zstd 1,316,424 B.  Official
B=200 replay with the final LTO binary (10 targets re-measured with
bench_budget.py --remeasure, CPU 2, reps 3, load 1.1-1.5, 271.9 s; 32
non-target files reused from cache_p44c.json; cache
/home/timmy/tmpbuild/echo33/cache_p46_final.json, log
/home/timmy/tmpbuild/echo33/replay_p46f.log): 22/42 wins (baseline
20/42; +2 flips: alice29 49,057 B at 220.10 MB/s via aurora3s46 and
asyoulik 45,009 B at 208.28 MB/s via aurora3s; paper1 17,541 B at
199.85 MB/s is 0.075% below the gate and measured 210.12 MB/s with
the non-LTO binary).  Gate >=25/42 NOT MET; the 8 remaining target
files need 1.00-2.24x decode speedups (paper1 1.00x, progc 1.03x,
paper3 1.15x, paper6 1.26x, cp.html 1.35x, geo 1.60x, paper4 2.03x,
fields.c 2.24x).  Non-LTO binary (983,604 B) measured 23/42 at B=200
(paper1 210.12, alice29 247.70, asyoulik 230.11 flips); interleaved
A/B shows the LTO binary 5-10% slower on small-file decode than the
non-LTO binary (likely code layout/icache).  Per-budget replay
(cache_p46_final.json): B=1 41/42, B=2 41/42, B=5 41/42, B=10 40/42,
B=50 39/42, B=200 22/42, B=600 0/42; overall 224/294 = 76.2% (SPEC 79
222/294 = 75.5%).  Decode cost (cachegrind, a3reps_opt46/opt48,
NOWARM=1, reps=2 minus reps=1, CPU 2): paper3 500,749 Ir / 5,119 Bcm
(10.76 Ir/byte), paper6 402,996 / 5,121 (10.58), progc 412,041 / 5,207
(10.40), paper1 525,711 / 6,109 (9.89), cp.html 261,000 / 4,443
(10.61), fields.c 142,741 / 2,080 (12.80), paper4 192,967 / 2,437
(14.52), alice29 1,366,135 / 12,399 (8.98), asyoulik 1,253,850 /
11,952 (10.02), geo 1,500,473 / 2,986 (14.65); bfi saves 1,674-6,994
Ir on the fused3 files and is neutral on fused2 files.  VmHWM (KiB):
encode 18,536-28,160, decode 2,272-2,528 (profile 44 decode
2,260-2,532; zstd -19 decode 2,380-2,424).  Verification: LTO make -j2
RC=0 (259.4 s); LTO make test RC=0 (C tests coder 400,000/0,
protocol/session/ppm/prism/zf5/cmfast/cmfast2 passed; tests/test.py
all passed; hdr_fuzz, numeric, pturbo, prism passed); make tear-test
RC=0 (18 pass / 0 fail / 2,577 expect() calls, 19.00 s); UBSAN clean
on 10 targets + 100 mutated/truncated streams (31 ok, 69 clean reject,
0 bad); valgrind 0 errors / no definite leaks on 10 targets enc+dec;
roundtrip 29 calgary+canterbury files for profiles 46 and 44 OK;
scorecard 16 wins / 0 losses / 1 tie of 17 (binary size 1,249,820 vs
1,316,424 B; size all 756,926 vs 1,045,843 B; target 285,378 vs
551,031; numeric 285,435 vs 588,193; tiny size 254 vs 337 B; tiny
latency 5,297 vs 9,283 ms; speed RSS 2,156 vs 3,572 KiB; size RSS
11,608 vs 12,100 KiB; deps 4 vs 7; determinism tie; incompressible
200,004 vs 200,019 B; segmented 163,476 vs 317,720 B; bulk enc/dec
5/5; model bytes win; feature surface win; parallel 4T enc 383/136,
dec 924/345 MB/s; log /home/timmy/tmpbuild/echo35/scorecard_p46.log).
Rejected with numbers in SPEC 81 (forced sparse header, opt50, opt52,
opt51, warm7/warm8, c1 config).

Latest (2026-12-24, B=200 small-file decode speed follow-up, profile 44
`aurora3s`, SPEC 79): shipped opt-in profile 44 (`aurora3s`, reusing
block codec 8's raw block format; no new codec id, no auto trial) and
non-model decoder optimizations shared with profiles 41/42/45 (opt20:
`huff_codes_tused`, `fill16`, 4-byte `hbr_refill`, pointer `copy_match`
fast path, `lit_mode` 1/2, `pad_lit`, shared zero table, tick removal,
`a3_cmd_loop_huff_nd1`, warm streams 5/6).  Profile 44 encoder preset:
`g_fast=1` + `g_small=1`, 20 configs `a3_small_cfgs` (nctx_log2 4/3/2,
raw_sel 2/1, ntables 16/8/4/2/1, ndctx=1, ctx_fixed=1, shared_bm=1,
lit_bits_sel=0, lenctx=0, runctx=0, fine=0), speed-first order
`a3_small_order`, allowance 32 B over the minimum estimated size for
min_est < 65,536 and 64 + min_est/50 (2%) above, single candidate with
a rank check, reparse rpens {8,16,24}.  Profile 41/42 encoder output is
byte-identical (paper1 17,507/17,473 B, fields.c 3,000/2,983 B, alice29
48,580/49,082 B, trans 16,923/16,961 B, ptt5 38,316/42,002 B, progc
12,749/12,746 B, kennedy 59,528/89,418 B).  Two decoder correctness
bugs found by the replay and fixed: (a) the unrolled literal table fill
for code lengths 6/7/8 wrote past the table when size < 512 (lit_bits=11
profile 41 streams with mx<9: alice29 48,580 B and cp.html 7,612 B
RT_FAIL, kennedy 59,528 B failed); the fast fill is now gated on
size == 512; (b) `lit_mode` 1 assumed ctx_fixed=1 (context = prev >>
lit_sh), but profile 41 progl (15,031 B, raw_sel=2, ctx_fixed=0,
ntables=nctx) uses cmap[prev]; lit_mode 1 now requires cfg.ctx_fixed,
else lit_mode 2.  After the fixes all 42 files roundtrip for profiles
41/42/44/45 and the golden profile 41/42 streams decode correctly.
Profile 44 fits zstd's B=200 selection on all 15 target files (fields.c
2,988 vs 3,015; paper4 5,297 vs 5,520; cp.html 7,626 vs 7,713; paper1
17,473 vs 17,618; paper6 12,674 vs 12,728; progc 12,724 vs 12,790;
progl 15,117 vs 15,150; paper3 17,158 vs 17,183; bib 30,726 vs 31,924;
geo 62,304 vs 68,426; alice29 49,197 vs 49,211; asyoulik 45,009 vs
45,137; news 123,279 vs 127,737; lcet10 124,232 vs 127,497; kennedy
88,591 vs 106,588).  Official B5 replay (merged LTO binary = master
347ca7b1 + profile 44, 22 profiles incl. aurora4, pinned CPU 2, reps 3
/ reps-large 1, load 0.2-1.7, 5,735.8 s; echo fresh for all 22 profiles,
zstd 1.5.7 baseline reused from cache_p42.json with `--no-zstd`; cache
/home/timmy/tmpbuild/echo33/cache_p44c.json, JSON
/home/timmy/tmpbuild/echo33/replay_p44c.json, log
/home/timmy/tmpbuild/echo33/replay_p44c.log): 222/294 = 75.5% (SPEC 78
baseline 190/294 = 64.6%; SPEC 77 master 215/294 = 73.1%).  Per budget:
B=1 41/42 (52.53 vs 56.69 MB), B=2 41/42 (52.53 vs 56.69), B=5 41/42
(54.29 vs 56.69), B=10 40/42 (55.59 vs 56.69), B=50 39/42 (56.32 vs
58.34 MB; SPEC 77 38/42, +xargs.1 speed noise), B=200 20/42 (67.42 vs
69.33 MB; baseline 14/42; +6 wins: bib, news, progl, kennedy, lcet10
via aurora3s and nci via aurora4; Echo serves 40/42, zstd 38/42), B=600
0/42 (115.08 vs 0.00 MB; Echo serves 25/42, zstd 0/42).  B=200 chosen:
zf5:11, turbo:9, aurora3s:8, aurora3f:4, zfca:3, aurora3:2, aurora4:2,
zf6:1.  aurora3s 42/42 ok, size sum 65,208,118 B, decode 55.54-524.51
MB/s CPU (median 177.11), encode 0.02-15.01 MB/s (median 0.11).  Gate
>=25/42 NOT MET (20/42): 5 of the 15 target files flip to wins (progl
235.7, kennedy 256.1, lcet10 240.4, news 205.5, bib 201.2 MB/s); the
remaining 10 need 1.02-2.00x decode speedups (alice29 1.02x at 195.7,
asyoulik 1.13x, paper1 1.19x, paper3 1.30x, paper6 1.31x, progc 1.32x,
cp.html 1.43x, geo 1.56x, fields.c 1.72x, paper4 2.00x).  Ratio gate
met on all 15 target files.  Decode cost (cachegrind, a3reps_opt20,
reps=2 minus reps=1, CPU 3): fields.c 13.57 Ir/byte, paper4 17.15,
cp.html 12.00, paper1 12.19, paper6 13.22, progc 12.87, progl 8.29,
paper3 13.40, bib 9.60, geo 14.90, alice29 10.59, asyoulik 11.96, news
9.57, lcet10 8.66, kennedy 11.56.  Verification: non-LTO make test RC=0
(392.5 s; C tests + tests/test.py all passed incl. new aurora3s tests +
hdr_fuzz 2005/0 + numeric 7/0 + pturbo 0 failures + prism all passed);
LTO make -j2 RC=0 (242.2 s): ./echo 1,225,244 B (sha256
ba59f922a54a3138d444ea3929e6417e284f50af26a1b0a88d3ff04cc218c0dc),
./echo_text 1,221,148 B (sha256
2455cfef7e6531d68d3cc6d26af099e2df306a114df73b08e23aad7b934f5596),
91,180 B below zstd 1,316,424 B; LTO make test RC=0 (397.5 s; 730 ok,
0 fail); Tear 18 pass / 0 fail (2,553 expect calls, 16.57 s); UBSAN
clean on aurora3s encode+decode of 12 files, aurora3 alice29/cp.html/
progl, aurora3f fields.c, aurora4 paper1/fields.c and 60 mutated/
truncated profile 44 streams (22 ok / 38 clean reject / 0 bad);
valgrind 0 errors / no leaks on aurora3s fields.c/paper1 enc+dec,
aurora3 alice29/progl dec and aurora3f alice29 dec; scorecard 16 wins /
0 losses / 1 tie of 17 (binary size 1,225,244 vs 1,316,424 B; size all
756,926 vs 1,045,843 B; target 285,378 vs 551,031; numeric 285,435 vs
588,193; tiny size 254 vs 337 B; tiny latency 3,692 vs 6,980 ms; speed
RSS 2,184 vs 3,580 KiB; size RSS 11,460 vs 12,096 KiB; deps 4 vs 7;
determinism tie; incompressible 200,004 vs 200,019 B; segmented 163,476
vs 317,720 B; bulk enc/dec 5/5; model bytes win; feature surface win;
parallel 4T enc 740/224, dec 1282/370 MB/s; log
/home/timmy/tmpbuild/echo33/scorecard_p44.log).

Latest (2026-12-24, Aurora4 profile 45, SPEC 77): shipped opt-in profile
45 (`aurora4`, variant 1 of `src/aurora3.c`; profile 42 is `aurora3f`
from SPEC 78, profile 43 is cmfast2 from SPEC 76, profile 44 is aurora3s
from SPEC 79) closing the 0.5-6.5% aurora3 ratio gaps on 8 of the 11
files losing at B=5/10/50 (obj1, progp, dickens, reymont, mr, ooffice,
nci, webster); xml, samba and mozilla remain losses.  Same block codec
8, raw block format version 1 (9-byte header; decoder accepts ver 3 and
ver 1); 64 literal contexts, raw_sel<=31, nt<=64, 37 new configs,
deeper bt parse, min-match-3 hash chain, DP literal-run length pricing,
variant distance buckets, tiny-file fast path; decoder precomputes
lit_info_b[256] and uses variant distance buckets in the command
loops/super_tab.  Merged with master bbe00ad8 (cmfast2, SPEC 76) and
f34d3655 (elza decoder speedups, SPEC 80; codec 3, byte-identical, not
used by aurora4); profile id renumbered 44 -> 45 after ECHO-33 claimed
44.  Profile 41 streams byte-identical (paper1 17,507 B, fields.c 3,000
B, alice29 48,580 B, trans 16,923 B), aurora3f matches SPEC 78 (17,473
/ 2,983 / 49,082 / 16,961 B), aurora4 sizes match the pre-merge binary
(obj1 9,785, progp 10,423, paper1 17,495, fields.c 3,011, alice29
48,666, trans 16,813 B).  Final LTO `make -j2` RC=0 on merged master
f34d3655: ./echo and ./echo_text 1,212,956 B each (103,468 B below zstd
1,316,424 B; echo sha256
3e6a877fdd26782a3b1c1cd70a137f0751feac4450fe21909e3aad7a6fa196ef,
echo_text sha256
871daccd4989c8635905adf0b3111b65e1ff1987c3a3224fb823a333f0943115);
LTO `make test` RC=0 (7m18s, 726 ok lines incl. cmfasttest/cmfast2test,
tests/test.py with new aurora4 regressions and SPEC 78's aurora3f tests,
hdr_fuzz 2,512/0, numeric, pturbo, prism).  Official B5 replay (merged
LTO binary = master bbe00ad8 + aurora4 as profile 44, 21 profiles incl.
cmfast2, aurora3f and aurora4, pinned CPU 0, reps 3 / reps-large 1,
cache cache_official_final2.json, log replay_official_final2.log):
215/294 = 73.1% (baseline 186/294 = 63.3%; SPEC 78 replay 190/294 =
64.6%; SPEC 76 replay 197/294 = 67.0%).  Per budget: B=1 41/42, B=2
41/42, B=5 41/42, B=10 40/42, B=50 38/42, B=200 14/42, B=600 0/42.
Target files (aurora4 CLI B vs zstd B=50, decode MB/s CPU): obj1 9,785
vs 9,828 (-43) 69.14; progp 10,423 vs 10,448 (-25) 158.77; dickens
2,846,984 vs 2,849,941 (-2,957) 83.88; reymont 1,342,384 vs 1,348,458
(-6,074) 120.84; mr 3,046,912 vs 3,107,144 (-60,232) 63.14; ooffice
2,563,948 vs 2,595,003 (-31,055) 58.93; nci 1,602,822 vs 1,664,984
(-62,162) 273.74; webster 8,463,222 vs 8,679,359 (-216,137) 110.80.
Encode is slower than aurora3 (1.46x obj1, 1.56x progp, 2.29x dickens,
2.33x reymont, 2.43x mr, 1.89x ooffice, ~12x webster 163 s vs 13 s, ~40x
nci 121 s vs 3 s; tiny files 1.9-3.0 s vs 0.1 s).  `make tear-test`:
RC=0 (18 pass / 0 fail / 2,588 expect() calls, 17.37 s).  Scorecard
(final LTO build): 16 wins / 0 losses / 1 tie of 17 (binary size
1,212,956 vs 1,316,424 B win; tiny latency 3,921 vs 7,187 ms; speed RSS
2,160 vs 3,456 KiB; size RSS 11,448 vs 12,084 KiB; parallel 4T enc
464/178, dec 1,048/369 MB/s).  Cachegrind decode aurora3.c Ir/byte:
obj1 24.90, progp 11.87, ooffice 29.98, dickens 16.91 (totals incl.
harness 32.23/15.10/30.05/16.94).  VmHWM encode/decode KiB: obj1
22,996/11,520, progp 24,796/11,392, ooffice 158,992/13,196, nci
592,656/38,132, webster 776,680/59,136.

Latest (2026-12-24, elza fast decode, SPEC 80): shipped byte-identical
decoder optimizations in src/elza.c (codec 3, encoder untouched:
literal contexts first with 2 KiB stride, g_nxt[4096] table, padded
input copy, speculative pair-load tree/literal decoders, matched-
literal speculative tree).  Gate NOT MET: official bench_budget.py
decode CPU (LTO build, pinned CPU 0, reps 3 / reps-large 1, load ~3)
elzaf:2048 mozilla 35.57 MB/s (dec 1.4400 s, 14,985,297 B; baseline
32.14 MB/s) and mr 33.80 MB/s (dec 0.2950 s, 2,993,866 B; baseline
32.98 MB/s) — 1.11x / 1.02x vs the cached baseline, 1.10x on both in
interleaved CLI A/B (non-LTO -O3, core 2, load ~4.5: mr 0.297-0.305 ->
0.270-0.272 s, mozilla 1.567-1.639 -> 1.448-1.455 s); in-process
decode-only A/B 1.08-1.15x (mr 31.0-32.4 -> 35.2-36.0 MB/s, mozilla
30.7-31.9 -> 34.3-34.5 MB/s; earlier lower-load run mr 32.8-34.9 ->
38.9-39.3, mozilla 33.2 -> 37.2).  Both B=50 replay cells stay lost
(mozilla, mr; B=50 remains 31/42); 50 MB/s is ~1.4-1.5x above the
measured numbers.  Cachegrind decode: mr 684,757,557 -> 678,338,495 Ir
(-0.9%), 6,104,374 -> 5,758,004 mispredicts (-5.7%); mozilla
3,533,213,631 -> 3,472,901,253 Ir (-1.7%), 29,572,784 -> 28,847,327
mispredicts (-2.5%).  UBSAN caught an out-of-bounds pair load at the
second-to-last tree level (guard i+1<bits -> i+2<bits; align is the
last ElzModel field); UBSAN and valgrind clean after the fix.  LTO
`make -j2` RC=0: ./echo 1,208,860 B (sha256 27c418db...), ./echo_text
1,196,572 B (sha256 e716bcbf...), 107,564 B below zstd 1,316,424 B;
LTO `make test` RC=0 (297.9 s, test.py 520 ok, hdr_fuzz 2174/0); scorecard 16 wins / 0 losses / 1 tie (binary size
1,208,860 vs 1,316,424 B; size all 756,926 vs 1,045,843 B; target
285,378 vs 551,031; numeric 285,435 vs 588,193; tiny size 254 vs
337 B; tiny latency 5,050 vs 8,532 ms; speed RSS 2,164 vs 3,576 KiB;
size RSS 11,472 vs 12,100 KiB; deps 4 vs 7; determinism tie;
incompressible 200,004 vs 200,019 B; segmented 163,476 vs 317,720 B;
bulk enc/dec 5/5; model bytes win; feature surface win; parallel 4T
enc 476/174, dec 1042/376 MB/s; log
/home/timmy/tmpbuild/echo34/scorecard_opt6fix.log);
existing streams byte-identical (alice29.txt 49,169 B, fields.c 3,057 B,
xml 482,829 B vs master; lab also book1, obj1, geo, mr, ooffice, ptt5).
Why the gate is out of reach for codec 3: the 32-bit range coder's
serial bit chain (~6.8 cycles/bit floor) and renorm mispredicts (57% of
mispredicts on mozilla) dominate; 64-bit coder, branchless renorm,
2-bit deferred-renorm trees (invalid for codec 3), dec_direct chunking
and pointer/alignment tweaks all measured no win (numbers in SPEC 80).
A new codec 9 with byte-level tANS/rANS literals + len/dist symbols
could plausibly reach 50+ MB/s and flip B=50, but is a new-codec
project not started here (profile 44+ may be claimed by ECHO-31).

Latest (2026-12-24, faster CM profile 43 `cmfast2`, SPEC 76): shipped
opt-in profile 43 (`cmfast2`), a faster variant of cmfast (profile 40)
with the same range coder and payload layout but a lighter model
(sorted bitmap symbol lists with O(1) popcount rank, 4 inline symbols
per 16-byte slot, direct-mapped order-2 table, update exclusion,
fixed-shift escape adaptation, deferred exclusion accumulators,
per-mode decoder loops with compile-time context lists and a shared
o1/o0/fallback path, 4-wide NEON scan).  Decode Ir falls 2.27-2.81x
(obj1 943 -> 416, progp 720 -> 274, enwik8_1m 663 -> 251, dickens 634
-> 225, ooffice 971 -> 419 Ir/byte) and CLI decode CPU is 1.21-2.61x
faster than cmfast on the eight B=5/B=10 target files (obj1 1.21x,
progp 1.88x, dickens 1.56x, nci 2.61x, ooffice 1.45x, reymont 1.96x,
webster 1.75x, xml 2.08x; interleaved, pinned core 0, load ~7-10).
All eight target files beat zstd -19/-22 by size (full CLI sizes: obj1
8,544 vs 9,829 B, progp 10,074 vs 10,450, dickens 2,558,689 vs
2,849,941, nci 1,570,287 vs 1,664,984, ooffice 2,385,710 vs 2,595,003,
reymont 1,262,291 vs 1,348,458, webster 8,157,151 vs 8,679,359, xml
446,564 vs 452,941); samba remains a loss (5,341,661 vs 3,897,788).  VmHWM decode: obj1 3.0 vs 1.8 MiB,
ooffice 15.2 vs 11.4, webster 52.0 vs 50.8, nci 72.9 vs 100.4
(cmfast2 record mode is 27 MiB leaner).  Existing profiles and streams
are byte-identical (cmfast, auto, max, text verified against the
master binary; old cmfast streams decode with the new binary); profile
40 is unchanged.  Merged master 295d5e7b (aurora3f profile 42, SPEC 78; aurora3.o now
-O2 -fno-unroll-loops); cmfast2 is profile 43.  LTO `make -j2` RC=0:
echo 1,221,148 B (sha256 20a28212...), echo_text 1,208,860 B (sha256
036294a9...), 95,276 B below zstd 1,316,424 B and 24,560 B below master
295d5e7b's 1,245,708 B (the first build was 1,376,780 B because the
linker's default 64 KiB max-page-size rounded the file up to the next
64 KiB boundary; fixed with `-Wl,-z,max-page-size=0x1000` in LDFLAGS
plus `-Os` on 13 non-hot objects (cli.o, session.o, proto.o, numeric.o,
fb.o, fb5.o, fblocal.o, adlit.o, ranku.o, pecho.o, plz.o, pturbo.o,
bcj.o), saving ~69.6 KB; cmfast2.o stays at -O3, 50,546 B text vs
cmfast.o 47,787 B, so decode speed is unchanged: interleaved new vs old
binary on the 8 target files 0.99-1.04x).  Scorecard on the final LTO
build: 16 wins / 0 losses / 1 tie (binary size 1,221,148 vs 1,316,424 B
win; tiny latency 4,826 vs 8,849 ms win; all size dimensions
byte-identical).  LTO `make test` RC=0 (all C tests incl.
cmfasttest and new cmfast2test + tests/test.py 691 ok + hdr_fuzz
2174/0 + numeric + pturbo + prism); valgrind --leak-check=full clean
(0 errors, 0 leaks) on cmfast2 CLI encode/decode of obj1.  Official B5 replay on the merged binary
(decode CPU, 20 profiles incl. cmfast2 and aurora3f, 42 files, pinned
CPU 3 because CPU 0 was occupied by another thread's replay, reps 3 /
reps-large 1, cache
/home/timmy/tmpbuild/echo30/cache_cmfast2_merged.json, json
/home/timmy/tmpbuild/echo30/replay_cmfast2_merged.json, 4,330 s, load
~3-5; zstd 1.5.7 entries reused from the SPEC 75 cache): overall
197/294 = 67.0% (pre-merge replay 195/294 = 66.3%; before cmfast2
186/294 = 63.3%).  Per budget: B=1 41/42 (97.6%, Echo 52.68 MB vs zstd
56.69 MB; cmfast2 chosen 25, cmfast 7), B=2 41/42 (97.6%, 52.69 vs
56.69 MB; cmfast2 24, cmfast 9), B=5 37/42 (88.1%, 55.57 vs 56.69 MB;
cmfast2 5, aurora3 19, aurora3f 6, elzaf 6, elzai 5, aurora 1) vs
33/42 (56.84 MB) before: cmfast2 flips nci (1,570,287 vs zstd
1,664,984), reymont (1,262,291 vs 1,348,458), webster (8,157,151 vs
8,679,359), xml (446,564 vs 452,941) and lcet10.txt (104,564 vs
121,336) from losses to wins; the remaining B=5 losses are obj1,
progp, dickens, ooffice, samba, B=10 34/42 (81.0%, 56.66 vs 56.69 MB)
vs 33/42 before: nci is a B=10 win via cmfast2 (10.77 MB/s), reymont
(8.32), webster (5.08) and xml (5.70) stay below 10 MB/s, B=50 31/42
(73.8%, 58.28 vs 58.34 MB) and B=200 13/42 (31.0%, 69.13 vs 69.33 MB,
Echo serves 39/42, zstd 38/42) vs 27/42 and 11/42 before, B=600 0/42
(Echo serves 21/42, zstd 0/42).  cmfast2 is chosen on 25/24/5/1/0/0/0
files at B=1/2/5/10/50/200/600.  Replay decode CPU on the eight target
files: obj1 2.91, progp 4.94, dickens 4.92, nci 10.77, ooffice 2.85,
reymont 8.32, webster 5.08, xml 5.70 MB/s (cmfast in the same run
2.20/2.62/2.70/4.27/1.89/3.71/2.48/2.64; 1.32-2.52x); webster measured
4.69 MB/s in the full replay under load ~3-5 and was re-measured at
load 2.82 (5.08 MB/s, 3 reps, CPU 3).
Latest (2026-12-24, B=200 small-file decode speed, profile 42 `aurora3f`,
SPEC 78): shipped opt-in profile 42 (`aurora3f`, reusing block codec 8's
raw block format; no new codec id) and non-model decoder optimizations
shared with profile 41 (pointer `copy_match`, specialized literal/match
loops, super-table command loop, fast command loop, `rbit`+`tused`
Huffman build, 16 KB cmdbuf padding, unrolled literal loop).  Profile 42
encoder preset: Huffman-only command streams (`ru=0`), 9-bit literals,
`raw_sel<=2 && ctx_fixed=1` configs, 8-pen list, 22 `fast_extra` + 19
small-file configs.  Profile 41 streams are byte-identical (paper1
17,507 B md5 60a91dcc..., fields.c 3,000 B md5 a093d621..., alice29
48,580 B, trans 16,923 B).  Two decoder correctness bugs fixed: `cp_row`
reset at a 960-token chunk boundary with `rep_flag` set, and the command
bit reader refill threshold 32 -> 40 bits (distance code + extra bits
can consume 39 bits; mozilla 51,220,480 B underflowed at cnbits=32).
Mozilla now roundtrips (113.3 MB/s CPU decode); all 42 files roundtrip
with aurora3f (42/42 ok).  New tests/test.py regression `aurora3
chunk-boundary` passes.  Official B5 replay (pinned CPU 2, reps 3 /
reps-large 1, load 4.2-5.0, ~5,110 s; echo fresh for all 19 profiles,
zstd 1.5.7 baseline reused from cache_official.json with `--no-zstd`;
cache /home/timmy/tmpbuild/echo32/cache_p42.json, JSON
/home/timmy/tmpbuild/echo32/replay_p42_fix.json, log
/home/timmy/tmpbuild/echo32/logs/replay_p42_fix.log): 190/294 = 64.6%
(baseline 186/294 = 63.3%).  Per budget: B=1 41/42 (53.05 vs 56.69 MB),
B=2 38/42 (55.03 vs 56.69 MB; baseline 41/42; 3 cmfast decode-speed
noise losses obj1/dickens/ooffice, unchanged profile, direct
re-measurements 2.02/2.29/1.89 MB/s vs baseline 2.15/2.93/2.22), B=5
33/42 (56.84 vs 56.69 MB), B=10 33/42, B=50 31/42 (58.30 vs 58.34 MB;
baseline 27/42; +4 wins geo/paper2/paper4/grammar.lsp; echo bytes
+1,875 B from aurora3 speed noise on alice29/ooffice), B=200 14/42
(69.77 vs 69.33 MB; baseline 11/42; +3 wins pic/ptt5 via aurora3
38,316 B at 272.4/279.7 MB/s and trans via aurora3f 16,961 B at 202.4
MB/s; Echo serves 40/42, zstd 38/42), B=600 0/42 (Echo serves 24/42,
zstd 0/42).  Gate >=25/42 at B=200 NOT MET: 15 remaining target files
need 1.08-2.35x decode speedups; even warm in-process only ptt5
(383.5) and trans (215.9) reach >=200 MB/s (progl 194.6 is just below).  Ratio gate
met on all 18 target files (aurora3f smaller than zstd B=200 on every
one).  Verification: non-LTO make test RC=0 (431.1 s; C tests +
tests/test.py all passed incl. aurora3 chunk-boundary + hdr_fuzz
2005/0 + numeric 7/0 + pturbo 0 failures + prism all passed); Tear 18
pass / 0 fail (2,573 expect calls, 20.85 s); UBSAN clean on 12
aurora3f encode+decode files, mozilla/enwik8_8m decode, chunk-boundary
input and 120 mutated/truncated frames (40 ok / 80 reject / 0 bad);
valgrind 0 errors / no leaks on paper5/fields.c enc+dec, enwik8_8m and
mozilla dec.  Final LTO build: `make -j2` RC=0 (359.1 s): ./echo and ./echo_text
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

Latest (2026-12-23, integration verification at merged master 1f0d0ad2,
SPEC 75): verified the merged tree end-to-end on the Pi 4B and fixed a
binary-size regression plus two aurora3 decoder correctness bugs found
by the official replay.  Final LTO `make -j2` RC=0 (272.8 s): ./echo and
./echo_text 1,311,244 B each (echo sha256
cd4e57382c0cdce9fdad8220217090632140a70224e872348ee44387e3ff58a3;
echo_text sha256
cbade00284a6b8cb98ee0aabd64d1d066f3b18cdc54fd2d634f0d6dc9d59c686),
5,180 B below /usr/bin/zstd 1,316,424 B.  LTO `make test` RC=0 (298.1 s:
all C tests + tests/test.py 664 ok incl. new aurora3 regressions +
hdr_fuzz 2005/0 + numeric 7/0 + pturbo 0 failures + prism all passed);
`make tear-test` RC=0 (18 pass / 0 fail / 2,555 expect() calls, 18.63 s).
Scorecard (quiet box load ~1.0): 16 wins / 0 losses / 1 tie of 17 (size
all 756,926 vs 1,045,843 B; target 285,378 vs 551,031; numeric 285,435
vs 588,193; tiny size 254 vs 337 B; tiny latency 5,286 vs 9,142 ms;
speed RSS 2,212 vs 3,328 KiB; size RSS 11,684 vs 12,092 KiB; binary
1,311,244 vs 1,316,424 B; deps 4 vs 7; determinism tie; incompressible
200,004 vs 200,019 B; segmented 163,476 vs 317,720 B; bulk enc/dec 5/5;
model bytes win; feature surface win; parallel 4T enc 745/226 MB/s, dec
1,291/366 MB/s).  Binary-size fix (build flags only, no stream change):
-fno-asynchronous-unwind-tables -fno-unwind-tables, -ffunction-sections
-fdata-sections + -Wl,--gc-sections, and prism.o -Os (1,442,320 ->
1,376,784 -> 1,376,780 -> 1,311,244 B); prism -Os trade-off measured
(encode +6-22%, decode +0-7%, sizes unchanged); saved-binary A/B shows
aurora3 decode speed unchanged across flag variants (alice29 97.7-99.5,
obj2 98.5-100.9, paper3 89.8-99.6, grammar 66.5-77.5 MB/s).  Aurora3
decoder fix (encoder output byte-identical): (a) len_bucket was computed
from the length code with an out-of-bounds lc_bucket[32] read and did
not match the encoder's prev_ctx length thresholds (4/8/16); (b) the
decoder packed src_off into 24 bits of a uint64_t token, truncating
match source offsets >=16 MiB.  Both fixed (len_bucket from decoded
len; A3Tok struct {run,len,src_off}); all five previously failing
Silesia files now roundtrip (mozilla, nci, samba, webster, xml) and new
tests/test.py regressions `aurora3 long match` (2,567 -> 312 B) and
`aurora3 far backref` (17,829,888 -> 1,073,538 B) pass.  Standard
corpora (fresh, final LTO binary, all roundtrip OK): Canterbury 404,790
vs 516,281 B (-21.60%, 11/11); Calgary 789,636 vs 920,934 B (-14.26%,
18/18); Silesia 46,362,103 vs 52,369,178 B (-11.47%, 11/12; nci
1,614,070 vs 1,579,587 B, +2.18%); enwik8 8 MB 2,082,697 vs 2,365,744 B
(-11.96%); enwik8 100 MB 22,670,476 vs 25,272,471 B (-10.30%).  Official B5 replay (full
DEFAULT_ECHO portfolio, pinned CPU 0, reps 3 / reps-large 1, load
1.5-3.3, 3,056.8 s): 186/294 = 63.3% (previous pre-fix replay 185/294 =
62.9% with five Silesia aurora3 entries missing).  Per budget: B=1
41/42 (97.6%, 53.05 vs 56.69 MB), B=2 41/42 (97.6%, 53.94 vs 56.69 MB),
B=5 33/42 (78.6%, 56.84 vs 56.69 MB), B=10 33/42, B=50 27/42 (64.3%,
58.30 vs 58.34 MB), B=200 11/42 (26.2%, 70.13 vs 69.33 MB; Echo serves
39/42, zstd 38/42), B=600 0/42 (Echo serves 18/42, zstd 0/42).  B=50
is 27/42 vs SPEC 73's 30/42: Silesia aurora3 is now measured (sao
becomes a win; dickens, mr, ooffice, reymont, xml lose by size;
mozilla/nci/samba/webster are covered by aurora and lose), and four
small files (geo, paper2, paper4, grammar.lsp) fell below 50 MB/s in
the replay under load (33.49/42.15/47.28/41.34) while direct idle-box
min-of-7 measurements give 72.93/77.25/84.09/55.54 MB/s; their aurora3
sizes beat zstd B=50, so at >=50 MB/s B=50 would be 31/42 and overall
190/294 = 64.6%.  B=600 ceiling: raw in-process memcpy on Silesia is
2,127-2,790 MB/s min (2,011-2,751 median; enwik8_8m 2,454/2,326), so
the hardware memcpy ceiling is 2.0-2.8 GB/s, not 600 MB/s; CLI raw
decode is 675-721 MB/s on large Silesia files, the fastest compressed
profiles are below 600 MB/s (zf6 451 MB/s in-process), and zstd serves
0/42 at B=600, so no B=600 cell can be won under the both-serve-and-
smaller rule.  B5 overall remains NOT MET (gate >=90%).

Latest (2026-12-23, Aurora3 profile 41 / block codec 8, SPEC 73): shipped
opt-in profile 41 (`aurora3`) and block codec 8 (`aurora3blk[:KB]`), a
>=50 MB/s ratio coder (LZ77 + context-modeled static Huffman literals +
rANS/Huffman command streams; compact header, sparse literal header,
two-level literal tables P=9, warm-up streams; separate object
src/aurora3.c; no auto trial, existing codec 5 streams byte-identical).
Official B=50 replay with the merged cache: 30/42 wins (71.4%) vs
baseline 7/42; Echo 60,354,503 B vs zstd 58,336,774 B; chosen aurora3:28,
aurora:9, zf5:3, elzai:2048:1, zfca:1.  aurora3 was measured on 30 files
(Canterbury 11 + Calgary 18 + enwik8_8m) and wins 28/30 by size at >=50
MB/s decode (all 28 wins >=53.95 MB/s CPU decode, range 53.95-184.54;
enwik8_8m 2,358,898 B vs zstd B=50 2,365,434 B, -0.28%, at 111.95 MB/s;
text.txt 43,237 B at 218-232 MB/s CLI decode); the remaining B=50 wins
come from existing profiles (news/osdb via aurora, kennedy via
elzai:2048, x-ray via zf5); 12 losses (obj1, progp, dickens, mozilla,
mr, nci, ooffice, reymont, samba, sao, webster, xml); Silesia aurora3
not measured.  Encode gate NOT met vs `aurora:fast`: enwik8 25.0-27.2 s
wall/CPU (final merged 27.2 s) vs 12.83 s (2,358,898 vs 2,380,221 B), small files much slower
(paper5 0.593 s vs 0.0137 s; grammar 0.90 s vs 0.0105 s; book1 7.2 s vs
0.862 s; kennedy 11.94 s vs 1.596 s); enwik8 encode 25.0-27.2 s is still
under SPEC 65's 77 s wall gate.  Verification: merged master 23d311b2
non-LTO build + `make test` RC=0 (all C tests incl. cmfasttest +
tests/test.py incl. aurora3 tests + hdr_fuzz 2005/0 + numeric/pturbo/
prism); Tear 18 pass / 0 fail (2,570 expect calls); UBSAN CLI clean on
grammar/paper5/geo/book1/obj2 encode+decode, enwik8 decode, 120
mutated/truncated paper5 frames (ASAN unavailable on this Pi:
AddressSanitizer CHECK failed kSpaceBeg at startup); valgrind 0 errors /
0 leaks on aurora3 enc/dec paper5, dec enwik8, aurora3blk:4 enc/dec
paper5; golden aurora text.txt 43,936 B / aurora:fast 44,006 B
byte-identical; enwik8 stream byte-identical before/after the UBSAN
fix (lit_bits_sel=3 configs removed, lit_maxlen capped 11); VmHWM
enwik8_8m 186,664/14,824 KiB enc/dec, paper5 18,664/11,264 KiB;
cachegrind decode Ir enwik8_8m 164,956,212 (19.66 Ir/byte), book1
19,724,068 (25.66), paper5 306,534 (25.65), grammar 83,901 (22.55).

Latest (2026-12-23, streaming v5 session header, SPEC 74): the session
layer gains an opt-in v5 header (`senc3`/`sdec3`, `senc2 ... chdr5`/`v5`,
`echo_session_enc_set_v5`, bench `--chdr 3`): a 0xE5 session preamble
(profile/lanes, fixed-size flag + length, round-robin stream count, CRC
flag) followed by 1-byte short frames for fixed-size messages with
clen <= 127 (implicit seq/stream/plain_len) and extended 0x80..0xBF
frames with flags/explicit fields otherwise; 0xE6 overrides profile/lanes
per frame.  Old senc2/sdec2 streams are byte-identical (72 harness
comparisons: 4 classes x 64/256/1024 B x fast/smart x chdr 0/1/2, count
20) and v2/v3/v4 still decode; old sdec2 rejects v5 with ECHO_ERR_MAGIC.
Header overhead drops from 6.87 to 1.005 B/msg at 64 B, 7.87 to 1.01 at
256 B, 8.37 to 2.01 at 1 KiB (9.0 to 3.35 at 64 KiB, 10.0 to 7.5 at
1 MiB).  Harness, mean over the 4 classes, 1000 messages, non-LTO
-O3 -mcpu=native build, load 7.5-10.5: 64 B echo-fast 0.200 vs zstd -19
stream 0.191 (+4.8%, was +52%) and zstd -19 flush 0.434 (-54%); 256 B
0.157 vs 0.173 (-9.0%, was +6%) and 0.273 (-42%); 1 KiB 0.143 vs 0.167
(-14.2%, was -11%) and 0.198 (-28%); 64 KiB x 20 logs/json 0.149/0.068
vs chdr4 0.149/0.068 (saves 113 B) and zstd -19 stream 0.186/0.112;
1 MiB x 2 logs/json 0.148/0.067 vs chdr4 0.148/0.067 (saves 5 B) and
zstd -19 stream 0.184/0.111 - no regression.  First-byte latency
4.7-14.4 ms at 64 B x 1000; dedicated rep-3 A/B at 64/256 B x 100:
init 0.027-0.079 ms (same range as chdr4), first byte 1.67-7.98 ms
(chdr4 2.90-8.33), VmHWM 2,276-4,352 KiB (chdr4 2,276-4,332); per-message
medians within noise.  Per-class telemetry still loses to zstd -19 stream
(0.094 vs 0.066 at 64 B, 0.068 vs 0.064 at 256 B) because the CM payload
alone is larger (0.078 vs 0.066 at 64 B; 0.0645 vs 0.0636 + 1 B/msg
header at 256 B) - a model gap, not header.  Tests: sessiontest 12-15
(v5 compact/robust, variable lengths, explicit stream, smart override,
sync/digest, FEC repair, CRC corruption), tests/test.py 3f (120 mutated
v5 streams no crash/hang), make test (rc 0), UBSAN sessiontest clean,
valgrind clean on senc3/sdec3 compact/robust/FEC streams, make tear-test
18 pass / 0 fail.

Latest (2026-12-23, fast CM profile 40 `cmfast`, SPEC 72): shipped
opt-in profile 40 (`cmfast`), a fast PPM coder (2-way inline-pair
contexts, update exclusion, dense order-0/1, streak match model,
record/column contexts, BCJ filter, CRC32 payload) decoding at
1.22-4.04 MB/s CPU on the 20 counted files (median 2.19; CLI decode-CPU
method, final LTO binary, full-run load ~4; 42/42 roundtrip).  Gate
MET: beats zstd's B=1..10 selection on 20/22 baseline losing files by
size and 20/22 at >=1 MB/s (all except mozilla and samba; x-ray
4,117,310 vs 5,129,823 B decodes 1.22 MB/s and is counted); B=1 replay
40/42 wins (baseline 20), B=2 32/42 (baseline 20; 35/42 in a quieter
run at load ~1.3), B=5/10 20/42 (cmfast not eligible >=5 MB/s), B=50
7/42, B=200 5/42, B=600 0/42; overall 124/294 = 42.2% vs baseline
92/294 = 31.3% (+31 points).  cmfast aggregate 57,073,555 B vs zstd
B=1 selection 56,694,479 B (+0.67%; opt-in ratio profile for the
losing files, no auto trial, existing profiles/streams
byte-identical).  Silesia zstd --ultra -22 measured on 7 target files:
cmfast beats all 7 (dickens -10.56%, mr -22.96%, nci -0.48%, ooffice
-4.88%, reymont -6.17%, webster -3.80%, xml -3.87%).  Verification:
final LTO make test RC=0 (cmfasttest + test.py 605 ok lines + hdr_fuzz
1836/0 + numeric 7/0 + pturbo + prism); Tear 18 pass / 0 fail (2,557
expect calls, 22.60 s); UBSAN cmfasttest clean (fixed corrupt-stream
decoder OOB in order-1/order-0 symbol search); valgrind 0 errors / 0
leaks on quick harness (text/random/record/BCJ/mutations) and
match-mode 1 MiB decode; 122/122 byte-identical pairs vs base binary (8
files x 15 existing profiles); VmHWM enwik8_8m 19,784/13,928 KiB
enc/dec, nci 102,760/102,744, ooffice 23,788/11,624, plrabn12
3,432/3,428; cachegrind 1 MiB enwik8 decode 685.7M Ir (654 Ir/B),
encode 1,595.0M Ir (1521 Ir/B).

Latest (2026-12-23, ZF6 ultra-fast tier, SPEC 70): ZF6 shipped as
opt-in profile 39 (`zf6`) / block codec 7 (`zf6blk[:KB]`).  LZ77 + 4-stream
token Huffman (64 KiB window, full ntok candidate search {32..2048},
dual-width decoder, separate object src/zf6.c under ZF6_*).  42-file
portfolio aggregate 76,367,733 B raw streams (CLI 76,367,951 B) vs
zstd -1 78,523,202 B (-2.75%; 16/42 files smaller); in-process decode
435.3/486.8/399.6/467.3 MB/s aggregate (median 451.3; shipped decoder,
min of 5-7 reps per file, pinned core 2/3, load 7.8-10.6; 2-5/42 files
>=600 MB/s, 41/42 >=200) vs same-method zstd -1 257.9-342.4 MB/s
(median 271.5; B5 cache 264.4 MB/s, 0/42 >=600) = 1.27-1.80x zstd -1
decode at 2.15 MB smaller and 2.1x zf5 decode.  The absolute >=600 MB/s
gate is not met under the shared-box load (pre-hardening runs
424.1/474.9/497.3 MB/s at load 11.2-14.6), and the B=600 replay gate is
unreachable (bench_budget.py counts a win only when both sides serve
the cell; zstd -1 serves 0/42 at B=600), so ZF6 is opt-in: no auto
trial, existing profiles/streams byte-identical.  B5 replay with zf5+zf6
(measured before SPEC 69's zf5 decoder reductions; merged replay is at
least SPEC 69's 92-94/294 official / 96/294 in-process plus the
ZF6-only wins): official CLI decode-CPU 91/294 = 31.0% (B=200 4/42
wins: book1, mr, reymont, webster; B=600 0/42; was 87/294), in-process
98/294 = 33.3% (B=200 11/42 wins incl. sao and x-ray; B=600 0/42 wins,
Echo serves 4/42 vs zstd 0/42; was 96/294).  enwik8_8m cachegrind decode-only
38.64M Ir (4.61 Ir/byte), mozilla 167.51M (3.27 Ir/byte); peak RSS
harness enwik8_8m 21,704 KiB, mozilla 127,740 KiB; enwik8 3,297,343 B
at 452-467 MB/s in-process.  Verification: non-LTO and LTO `make test`
RC=0 (tests/test.py all passed, 576 ok lines incl. zf6 1..24 B, zf6blk,
multi-block, truncated and 10 crafted-stream rejections + 2 valid
tokMode=1 streams; hdr_fuzz 1667/0; C tests + numeric 7/0 + pturbo +
prism); Tear 18 pass / 0 fail
(2,590 expect calls, 124.48 s, LTO); UBSAN test.py all passed (405 ok,
no runtime errors); valgrind 0 errors on zf6/zf6blk encode+decode and
crafted streams; 240/240 byte-identical pairs vs pristine master
(16 files x 15 existing profiles); 42/42 CLI roundtrip (76,367,951 B);
LTO VmHWM enwik8_8m 68,440/13,672 KiB, mozilla 210,664/77,924 KiB.
One bug fixed during verification: encoder token-stream split OOB read
and decoder n3 underflow for ns/seqCount in {1,2,5} (tokMode 1), with
tokmode1 seq1/seq5 regression tests; encoder output unchanged.

Latest (2026-12-23, ZF5 decoder overhead reductions, SPEC 69): shipped
in profile 38 / block codec 6 (no new ids, no wire-format or encoder
change; existing zf5/zf5blk streams decode byte-identically, encoder
output byte-identical on book1/plrabn12/fields.c).  The decoder cuts
per-call overhead and sequence-loop Ir: const ztab in .rodata + skip
zf_init_tables in seqMode 1; Kraft-complete table fill skip; workspace
scratch API (ZF5_decompress_scratch/ZF5_totlit/ZF5_warm,
ZF5_SCRATCH_TABLES 20480) for litbuf+tables; split seqMode 0/rANS stack
frames 35,312 -> 3,536 B; no-tree-coalesce-vars + size_t ll/ml/off in
the joint loop; CLI prefault (MADV_POPULATE_WRITE) + ZF5_warm before the
timed region.  Ir: enwik8_8m 84.62M = 10.09 Ir/byte (SPEC 66 87.12M /
10.39, -2.9%; old binary 89.84M, -5.8%); book1 9.42M (old -O2 10.30M,
-8.6%); enwik8 branches 7,864,110, mispredicts 95,778.  In-process
42-file portfolio 256.2 MB/s aggregate (pinned CPU 3, load 13.06, 3 reps
min; 30/42 >=200 MB/s; 9 targets book1 189.4, book2 233.0, plrabn12
192.2, enwik8 223.7, mr 248.2, ooffice 229.5, osdb 258.1, reymont 214.1,
webster 206.4).  Official CLI decode-CPU replay: 87/294 (0/42 B=200
wins) -> best 94/294 = 32.0% with 7/42 B=200 wins (echo_lto_new at load
~10: book1 201.3, book2 226.2, enwik8 203.1, mr 218.2, ooffice 219.2,
osdb 238.1, webster 234.8; plrabn12 197.3, reymont 184.2); final binary
at load 12.4: 92/294 = 31.3% (5/42 B=200 wins: book2 224.4, enwik8
208.2, mr 233.7, ooffice 202.4, osdb 206.4; book1 179.2, plrabn12 182.2,
reymont 163.2, webster 181.3).  The >=96/294 official gate was not
reached in a single run under load 7.5-12.4 (the 5 borderline files
moved 163-202 MB/s; at load ~7 in SPEC 66 the slower decoder measured
211-226 MB/s on them); in-process replay remains 96/294 (9/42 B=200 wins
at load ~7; 7/42 at load 13).  VmHWM decode enwik8_8m 13,672 KiB (was
13,416), webster 56,424 KiB (was 55,908).  42/42 CLI roundtrip, encoder
byte-identical, auto sizes unchanged on 5 B5 cache files, 300 mutations
132/168/0/0, make test non-LTO + LTO (incl. new tests/zf5test.c) + Tear
18/18 (2,570 expect calls) + UBSAN + valgrind clean.  Rejected: in-place tail literals (+9%
enwik8 Ir), conditional reload (-0.45% book1 Ir), 32-bit jtab (-2.2% Ir
but +34% D1 misses / +105% LLd misses).  Shipped per Captain decision as
a verified strict improvement; B5 overall remains NOT MET.

Latest (2026-12-23, integration verification, SPEC 68): merged master
83a5856a (PR #22 ESP32 refresh on top of 8414672c PR #21 streaming) was
verified end-to-end on the Pi 4B.  Default `make` (LTO, no PGO) builds
./echo and ./echo_text (1,114,608 B each); `make test` passes (all C
tests + tests/test.py + hdr_fuzz 1,498 cases + numeric 7/7 + pturbo +
prism_test); `make tear-test` passes 18/18 (2,570 expect calls, 70.9 s)
with the LTO binary; scorecard 16 wins / 0 losses / 1 tie (fresh LTO
numbers: size total 756,926 vs 1,045,843 B; target domain 285,378 vs
551,031; numeric 285,435 vs 588,193; size-profile RSS 11,484 vs 11,968
KiB; speed-profile RSS 2,152 vs 3,404 KiB; bulk encode/decode 5/5;
parallel 4-thread 244/80 MB/s encode, 520/223 MB/s decode).  One
corrupt-input crash fixed: a session frame with profile byte 5
(ECHO_PROFILE_AUTO) reached decode_one() with an uninitialised CM
predictor and SIGSEGV'd in echo_predictor_begin_byte;
session_profile_valid() now rejects AUTO (regression test sessiontest
6f2; no valid-stream change).  Fresh corpora: Canterbury 404,790 B
(11/11), Calgary 789,636 B (18/18), enwik8 100 MB 22,670,476 B vs zstd
--ultra -22 25,272,471 B (-10.3%), Silesia 46,362,103 B vs zstd --ultra
-22 52,369,178 B (-11.5%, 11/12; nci is +2.2% vs zstd -22).  Correction:
the recorded Silesia zstd -22 baseline 52,895,350 B is not zstd --ultra
-22 (`zstd -22` without `--ultra` clamps to -19); the true zstd --ultra
-22 baseline is 526,172 B smaller, and the earlier "nci -3.1% vs zstd
-22" claim was against zstd -19.  Docs refreshed (README/PERFORMANCE/STATUS/
GOALS/EXPERIMENTS): ZF5 233.9 MB/s shipped-decoder decode (9/42 wins,
33/42 served, 96/294 = 32.7% B=200 in-process replay), encode 77.67 s
CPU sequential, aurora:fast +0.48%, auto adds the zf5 trial, hdr_fuzz
1,498, Tear 18 tests, B0 ticked; enwik8 100 MB VmHWM 334 MB (was 388);
tiny RSS wins are PGO-build-specific (LTO 2,608/2,660/2,928 vs zstd -19
2,500/2,632/2,872 KiB).

Latest (2026-12-23, ESP32/embedded refresh, SPEC 71): the esp32/ porting
guide is rebuilt and re-measured on master 8414672c (host Pi 4B, no ESP32
hardware).  Build fix: esp32/build.sh now compiles and links the full CLI
codec portfolio (numeric/fb/fastlz/turbo/zfast/zfca/zf5/bcj/ppm_lite/elza/
elza_fast/elza64/prism/aurora2/echotxt/echonn/echosmall) with the Makefile
per-object flags; echo.c/cli.c stay per-profile.  Two runtime bugs fixed:
(1) ECHO_APM1_SHIFT with default ECHO_APM1_CTX=2 overflowed the APM1 table
(tiny/balanced/max now pass -DECHO_APM1_CTX=0; full keeps layout 2);
(2) src/echo.c match candidate loop read cands[3] with ECHO_MATCH_CANDS=4
(max/full now CANDS=3; loop capped at 3; default build byte-identical on
5 corpora).  Fresh medians of 2 runs (12/12 roundtrip PASS): tiny 16,177 /
69,208 / 40,358 B at 0.44-0.50 MB/s; balanced 14,710 / 54,681 / 32,582 B
at 0.31-0.36 MB/s; max 14,480 / 53,472 / 31,232 B at 0.28-0.33 MB/s; full
14,477 / 52,605 / 30,582 B at 0.21-0.26 MB/s (telemetry/tele2/json).
Per-predictor memory: tiny 0.78 MiB, balanced 1.68 MiB, max 3.20 MiB, full
22.83 MiB (mixer 19,456 B, sizeof(EchoPredictor) 22,528 B).  balanced keeps
93.5-98.4% of full ratio at 1/13.6 memory and 1.42-1.51x CPU speed.
New codecs/profiles are reachable in the MCU build but not MCU-tuned; auto
now picks prism/fwdelta/zf5 (telemetry 12,051 B balanced), so bench.sh
passes the explicit max runtime profile.  No ESP32 timing is claimed;
scaling arithmetic only (balanced ~50-58 KB/s clock-only, 8-10 KB/s severe).

Latest (2026-12-23, streaming latency, SPEC 67): the session layer now
streams and starts lazily.  `senc2`/`sdec2` emit and decode each frame as
it arrives instead of buffering the whole stream: time to first output
byte on 1000-message streams drops from 0.27-15.8 s to 3.8-35 ms (JSON
64 B fast 507/417 ms -> 15/10 ms encode/decode, JSON 1 KiB fast 6.4/8.6 s
-> 23/15 ms, text 1 KiB smart 15.8/7.0 s -> 16/14 ms), with byte-identical
streams.  Session predictor setup is deferred to the first message with
its size hint and initialises directly in sparse mode for messages <=
32 KiB (echo_predictor_init_hint; the perframe trial predictor is
deferred the same way): session init 1-53 ms -> 0.1-0.5 ms, first-byte
latency on 64 B x 100 streams 30-137 ms -> 2-13 ms, peak VmHWM
9.6-11.2 MB -> 2.3-5.2 MB, per-message CPU unchanged.  make test, Tear
(18 pass, 0 fail, 2,580 expect calls), socks-test (20/20), UBSAN
sessiontest and valgrind clean.  New bench bench/bench_stream.py
(`make stream-bench`) compares the session layer against zstd streaming
(flush per message and continuous, levels 1-19) on logs/telemetry/JSON/
text across 64 B-16 KiB messages and 1-1000 message counts (harness,
mean over the 4 classes, loadavg 5-11): at 64 B x 1000 echo-fast is
0.291 vs zstd -19 flush 0.434 (-33%) and zstd -19 stream 0.191 (+52%;
the 6.87 B/msg chdr4 header is 10.7% of raw, payload-only 0.184 vs
0.191); at 256 B x 1000 echo-fast is 0.184 vs zstd -19 flush 0.273
(-33%) and zstd -19 stream 0.173 (+6%; payload-only 0.154); at 1 KiB x
1000 echo-fast is 0.149 vs zstd -19 flush 0.198 (-25%) and zstd -19
stream 0.167 (-11%), first-byte 20.6 ms vs 753 ms (stream) / 86.8 ms
(flush), VmHWM 10.7 MB vs 21.1 MB; at 4 KiB/16 KiB x 1000 JSON fast is
0.070 vs zstd -19 0.113/0.110 (-38%/-37%), first-byte 132/298 ms vs
1,023/1,051 ms (stream).  Rejected: chdr5 header packing, smart
double-CM avoidance, zfast trial workspace reuse.

Latest (2026-12-23, ZF5 v2, SPEC 66): B=200 tier codec gate MET.
New profile 38 (`zf5`) and block codec 6 (`zf5blk[:KB]`): ZF5 with a
32 KiB match window, joint (LL,ML) sequence table, noinline 4-stream
literal decode and a packed base+bits sequence loop.  42-file
portfolio aggregate 70,438,495 B CLI (70,438,277 B raw streams) vs
zstd -1 78,523,202 B (-10.3%; 39/42 files smaller); in-process decode
233.9 MB/s aggregate (shipped decoder, min of 3-5 reps per file, pinned
core 1, load ~7; three runs 217.2/246.1/233.9 MB/s, 24/32/30 files
>=200 MB/s), 30/42 files >=200 MB/s; B=200 replay 9/42 wins (book1,
book2, plrabn12, enwik8_8m, mr, ooffice, osdb, reymont, webster), 33/42
served vs zstd 38/42 (96/294 = 32.7%; range 7-9/42 wins, 94-96/294).
enwik8_8m cachegrind Ir 87.12M decode-only (10.39 Ir/byte; fresh CLI
total 91.29M = 10.88 Ir/byte incl. startup/I/O) vs 89.74M baseline,
hardware IPC 1.28 vs ~0.87; VmHWM decode enwik8 13,416 KiB, mozilla
80,360 KiB; encode 77.67 s CPU for 42 files sequential (2.92 MB/s
aggregate, fresh non-LTO master; the lab's 153.07 s was inflated by
concurrent RUSAGE_CHILDREN accounting).  CLI decode CPU is I/O+startup bound on this box
(73.9 MB/s aggregate, 0/42 >=200; echo raw dec enwik8 61 ms CPU vs zf5
88-97 ms, zstd -1 CLI dec 109-121 ms under the same load).  Existing
profiles/streams untouched; auto's new ZF5 trial is strict-< and gated
(auto sizes unchanged on the B5 cache files).  make test, UBSAN,
valgrind, 300 mutations and 42/42 CLI roundtrip pass.

Latest (2026-12-23, Aurora encode speed, SPEC 65): `aurora:fast` ships as
an explicit encode-speed preset on codec 5 (same AUR2 format and decoder;
default `aurora` streams are byte-identical).  Gate: >=3x faster encode
(<=77 s on 8 MB enwik8) at <=2% size loss vs 2,368,945 B, decode
>=100 MB/s unchanged, exact roundtrip.  Result: 8 MB enwik8 2,380,221 B
(+0.48% vs `aurora`, +0.61% vs zstd -19 2,365,824 B) at 44.3 s wall
median (51.1/37.5 s runs, load ~8-10; <=77 s gate) / 33.28 s CPU median
(2.35x vs `aurora` 78.28 s CPU on the same box; 5.2x vs SPEC 61's 231 s
wall under load 12-14); decode 110.97 MB/s median CPU (load ~8;
unchanged; final fast stream 13.04 Ir/byte vs 11.96).  text.txt 44,006 B
(+0.16%) at 0.916 s CPU median (2.31x, load ~8-10); 1 MB enwik8 299,172 B
(+0.15%) at 2.411 s CPU median (2.26x, load ~8-10).  Fast preset:
greedy depth 8/nice 32/hashbits 18, DP depth 48/nice 128/hashbits 18,
29-entry length candidates, tail 1,
1 DP pass on text-like blocks (>=90% printable ASCII/whitespace) and
2 DP passes on binary blocks (fixes the 1-DP regressions: kennedy.xls
+34.0% -> -2.87%, ptt5/pic +5.62% -> +0.53%, geo +3.96% -> -0.02%,
osdb +2.08% -> +0.48%, sao +1.04% -> +0.36%).  29 Canterbury+Calgary
files all within +1.21% (worst canterbury/sum); Silesia nci +1.11%,
xml +0.27%, osdb +0.42%, sao +0.36%, ooffice +0.17%, reymont +0.93%,
x-ray +0.04%, mr +0.17%, dickens +0.54%, samba +0.40%, webster +0.55%,
mozilla +0.90%; all 42 portfolio files within +1.21% (worst
canterbury/sum).
Pure optimizations shared with default: 8-byte bt4 match extension and
path-free DP backtracking (removes the 32 MB path array).  CLI VmHWM
(LTO `./echo`): 8 MB encode 170,580 KiB / decode 14,368 KiB; text.txt
11,204 / 10,960 KiB; 1 MB 23,156 / 10,944 KiB.  Tests:
tests/test.py adds aurora:fast tiny/profile/multi-chunk/block-token
roundtrips; `make test` passes; Tear 18/18 passes (2,567 expect() calls)
with the LTO binary; UBSAN and valgrind clean; default `aurora`
byte-identical on tests/data + text.txt + 1 MB + 8 MB enwik8.  Full
rejections and commands in SPEC 65.

Latest (2026-12-23): tiny-input RSS closed (SPEC 62).  Lazy APM rows,
compact sparse entry/match maps, the sparse indirect table and the
decode allocator pin bring text.txt auto peak VmHWM (encode+decode max,
best of 3) to 2,292 KiB at 512 B, 2,276 KiB at 4 KiB and 2,784 KiB at
16 KiB, below zstd -19 (2,488/2,628/2,884 KiB measured with the same
harness in the final run; earlier 2,496/2,508/2,952 KiB; the brief's
targets were 2,488/2,564/2,944).  Streams are byte-identical to a clean
5e8215ca build (476 tiny-prefix comparisons across 14 profiles plus all
19 full-file auto streams); golden sizes are exact (text.txt 41,978,
telemetry 12,049, tele2 33,718, logs 71,729, json 19,275, csv 148,607,
numeric 46,912, source 53,796, english 65,406, binary 110,364, random
200,004).  make test and Tear pass (18 pass, 0 fail, 2,579 expect
calls).  64 KiB auto is 9,340 KiB (still above zstd; not gated).

Latest (2026-12-23, B5 re-run with Aurora): the 42-file budget replay
was re-run after Aurora merged (SPEC 63).  All 452 non-Aurora Echo
entries were re-measured with the new binary (sizes byte-identical to
SPEC 55; replay without aurora reproduces 76/294 exactly) plus aurora
on all 42 files; the libzstd 1.5.7 baseline was reused.  CPU-time
decode budget points won: 87/294 = 29.6% (baseline 76/294 = 25.9%;
up 11 points): B=1..10 20/42 each (silesia/osdb and silesia/sao new),
B=50 7/42 (calgary/bib, calgary/news, silesia/osdb new), B=200 0/42,
B=600 0/42.  Wall decode 89/294 = 30.3% (baseline control 77/294 =
26.2% on the full-coverage cache).  Aurora aggregate 58,619,050 B vs
zstd -19 56,694,745 B (+3.4%), beats zstd -19 on 7/42 files; decode
CPU 7.7-201.3 MB/s (median 62.0; >=200 on 1/42), encode CPU
0.029-0.38 MB/s.  Upper bound granting all 168 low-budget cells:
168 + 7 + 0 + 0 = 175/294 = 59.5% < 90%; gate not met, no clear path
from Aurora alone (B=200/600 still need a zstd -1-class codec at
>=200 MB/s decode and a >=600 MB/s compressed tier).  Selector tokens
remain lab-only/uncommitted; `bench/bench_budget.py` now includes
`aurora` in its default profile list.

Latest (2026-12-23, Calgary obj1/obj2, SPEC 60): both remaining
Calgary losses are closed; Calgary is 18/18 vs zstd --ultra -22
(789,636 vs 920,934 B, -14.3%; old auto 796,389 B = -13.5%, 16/18).
obj1 (21,504 B a.out VAX executable) drops 10,097 -> 8,800 B (-10.5%
vs zstd 9,832) via a new VAX PC-relative BCJ filter (filter id 5) with
the existing BIN base profile; old decoders reject the new stream
cleanly.  obj2 (246,814 B Mac resource fork / 68k code) drops
71,737 -> 66,281 B (-5.6% vs zstd 70,217) via a new bounded auto trial
of elzaf on medium (128-512 KiB) non-text, non-numeric binaries whose
zfast length is within 25% of the current best; the stream is the
existing profile 22 block codec 3, so old decoders read it.  The other
16 Calgary files are byte-identical; Canterbury (404,790 B) and
tests/data (1,515,525 B) are byte-identical.  obj1 encode Ir -38.8%
(auto skips the trial cascade on detected executables), decode Ir
+0.4%; obj2 decode CPU 1.38 -> 0.021 s (65x) and VmHWM 10,088 -> 2,060
KiB, encode CPU 1.85 -> 2.67 s (+44%) and VmHWM 10,876 -> 11,220 KiB
(+344 KiB).  make test passes; no new profile id was needed.

Latest (2026-12-23): Aurora ships as codec id 5 (`aurora[:KB]`, SPEC 61)
- a Brotli-class LZ77 + context-modeled static Huffman codec for the fast
high-ratio point.  8 MB enwik8 2,368,945 B (gate <= 2,400,000 by 31,055
B; zstd -19 2,365,824, +0.13%) at 11.96 Ir/byte (100.3M Ir/decode,
down from 12.46 after moving the literal/copy phase into a noinline
chunk executor, a repeat-offset ring and a 3-token match prefetch);
in-process CPU decode 105.4 MB/s median (range 91.7-108.4, 6 interleaved
runs) on the shared Pi under load ~15, where the zf4 CLI decode baseline
on the same box measures 70.8 MB/s CPU; wall 0.113-0.126 s including
startup and I/O;
encode 231 s, VmHWM 188,364 KiB encode / 14,176 KiB decode.  text.txt
43,936 B (gate <= zstd -19 44,173 by 237 B) at 228-261 MB/s decode,
VmHWM 25,176 / 11,156 KiB.  Exact roundtrip; `make test` and Tear pass;
UBSAN and valgrind clean; 600 corruption mutations with 0 crashes or
hangs.  `auto` runs a bounded strict-< Aurora trial only in the
high-entropy path (H > 31539, 64 KiB..8 MiB, best > inlen/4): it wins
on long-period data (1,048,576 -> 527,273 B, profile 22) and leaves
compressible files byte-identical (CM/PPM win there).  Existing codecs
and profiles are untouched.

Latest (2026-12-22, later): Prism structured-data transform integrated as
profile 35 (`prism`, SPEC 53): CSV / key=value log / JSONL records are
parsed into a reversible columnar PZ2 stream (skeleton + typed columns)
and coded by the NCI_SG backend; auto runs a bounded record_like()-gated
trial with strict-< admission.  Measured vs old auto (non-LTO, core 2
pinned, loadavg 12-27): tele2 48,673 -> 33,718 B (-30.73%), numeric.bin
71,738 -> 46,912 (-34.61%) - the >=30% gate is met on two structured
files - json 25,303 -> 19,275 (-23.82%), logs 93,233 -> 71,729
(-23.06%), csv 161,662 -> 148,607 (-8.08%), telemetry 13,083 -> 12,049
(-7.90%).  Prism decode is faster than the old auto decode on all six
(tele2 0.87 vs 7.57 s, numeric 3.56 vs 12.60, json 0.68 vs 8.28, logs
3.22 vs 14.52, csv 4.98 vs 8.81, telemetry 0.75 vs 3.83) because the
backend decodes a smaller transformed payload; the inverse transform
adds 7-103 ms.  Prose and other non-record files keep their exact bytes
(text.txt auto 41,978 B profile 12); inputs > 4 MiB or with NUL bytes
skip the transform.  make test and Tear pass.


Latest (2026-12-22, B4 Helix): the v5 block container ships as opt-in
`helix:KB[:zf4|elza|cm[:DICT_KB[:z]]]` (profile 22, version 5; v1/v2
block and zfblk v1 streams untouched and byte-identical on old profiles).
The ZF4 fast tier meets the B4 gate on 8 MB enwik8: `helix:1024`
3,207,629 B = +0.343% vs single-stream zfast (3,196,672 B), 4T
critical-path decode scaling 4.33x (1T CPU 0.0637 s, 4T max thread
0.0147 s; 5.26x vs single-stream zfast CPU), header+manifest 84 B with
the first sub-block independently decodable.  The shared-dictionary
paths for elza and CM are implemented and measured but miss the <=1%
size gate (+4.0% elza 2 MB blocks with a 64 KB ZF4 dictionary; +5.5%
CM 2 MB blocks); full numbers in SPEC 52.  make test and Tear pass.

Latest (2026-12-22): new profile 36 (`fwdelta`, SPEC 54) - fixed-width
lane delta for 32/64-bit timestamp/counter lanes and 12/16-byte records,
wired into auto as a bounded strict-< trial.  On the A6 hunt workloads
(1 MiB, zstd -22, roundtrip verified): ts64_gaps 74,726 -> 7,983 B
(57.0x vs zstd), ts64_1hz 6,705 -> 74 B (6,082x), ts32_ms_jit1 64,732 ->
58,481 B (13.15x), ts32_ms_jit05 61,075 -> 56,217 B (13.51x), ts32_ms
3,653 -> 114 B (4,091x), ts32_10hz_ms 632 -> 114 B (4,071x),
ts32_1khz_us 3,648 -> 112 B (5,006x), ts32_gaps 14,146 -> 13,976 B
(19.12x), ts32_gaps10 25,040 -> 23,072 B (11.60x), sensor_frame12
11,191 -> 6,472 B (19.20x), telemetry_frame16 14,192 -> 8,581 B
(16.56x), telemetry_col ~14,494 -> 8,557 B (10.67x),
tsrec8_ts_temp_status 18,529 -> 18,443 B (12.68x), f32_linear 3,769 ->
742 B (146.5x), f64_linear 5,833 -> 670 B (68.0x), and PCM audio
1,048,580 (raw) -> 517,769 B (1.76x vs zstd; explicit delta 585,304).
Unchanged rows (strict-< keeps the old winner): ts32_1hz 41, ts32_gaps1
3,701, ts32_drift 9,331, ts32_100hz_ms 154, i16_ramp 20, i32_ramp100
636, tsrec8 52, tsrec8_gaps 7,163, tsrec8_sensors 32,825,
tsrec8_sensors_slow 8,261, tsrec8_sensors_gaps 39,936, tsrec16_6sensors
36,893, logrec16 18,948.  tests/data auto golden sizes are byte-exact
(telemetry 13,083, tele2 48,673, logs 93,233, json 25,303, csv 161,662,
numeric 71,738, text 41,978, source 53,796, english 65,406, binary
110,364, random 200,004); Canterbury 11-file aggregate unchanged at
404,790 B; Calgary 16/18 wins, 796,389 vs zstd -19 921,073 B (-13.5%).
VmHWM fwdelta encode 6,384-7,524 KiB / decode 4,968-5,224 KiB; text.txt
auto 11,272 KiB encode / 9,944 KiB decode (<= zstd -19 12,036 KiB).
make test passes (0 failures, including new fwdelta roundtrip + 80-frame
mutation fuzz); Tear 9/10 pass with the session predictor-reset property
hitting its 30 s exploration budget under load (no correctness failure).
Scorecard re-run: 16 wins / 0 losses / 1 tie of 17; size all corpora
813,502 vs zstd -19 1,045,843 B, target domain 341,954 vs 551,031,
numeric 285,435 vs 588,193; peak RSS size profile 11,068 vs 11,968 KiB;
bulk encode/decode 5/5 corpora; parallel 4-thread 80/30 MB/s encode,
247/54 MB/s decode (shared Pi load ~12).

Latest (2026-12-22, A1/A2 decode reopen, SPEC 57): the elza decoder is
rewritten byte-identically (src/elza.c: branchless dec_direct, unrolled
trees/literals, flat g_nxt, mask-form range update, state tables) -
-10% Ir, -50% mispredicts, +18-26% decode CPU-time on the gate files,
streams byte-identical - and a new decode-optimised variant ships as
block codec 4 (`elza64[:KB[:N]]`): 64-bit range coder + 2-bit
speculative tree/literal decode, text.txt 42,896 vs 42,889 (+7 B,
+0.016%), enwik256k 79,836 vs 79,829 (+7 B, +0.009%), -15.5% Ir, -65%
mispredicts, interleaved CPU-time +25.7% enwik256k and +21.1% text.txt
(min +26.3% / +22.1%) vs baseline - the A1 >= 20% decode gate at <= 1%
size loss, shipped.  Existing codec 3 streams are untouched; old
decoders reject codec 4 cleanly.  A2 (zfast decode) closed negative:
16-bit rANS, 2-literal loop, branchless bit readers and a 4-literal
zstd-style reader all failed the +15% gate at equal size (SPEC 57).
make test and Tear pass.
Latest (2026-12-22, later): opt-in profile 34 `neural` (SPEC 51) adds a
nonlinear SSE stage to the text CM: APM2 keyed on the partial-byte tree
node x previous-byte high nibble (4096 rows, rate 10, blend 2/4) and
APM1 blend 2/4.  text.txt 40,511 B vs 41,978 `text` (-3.49%), enwik8
8 MB 2,301,467 payload vs 2,382,213 (-3.39%; CLI 2,301,473, roundtrip
exact), enwik8 1 MB 293,813 vs 303,501 (-3.19%); decode Ir +0.01%
(2,208,533,065 vs 2,208,304,679); Canterbury
11/11 smaller (-2.50% aggregate), Calgary 18/18 (-2.77%), tests/data
13-file aggregate -1.50% (logs -4.97%, source -3.60%; only
bitstream.bin +0.42%).  Existing profiles byte-identical; make test and
Tear pass.  MLP/feature expansion rejected with numbers (SPEC 51).

Latest (2026-12-22): the record_like() gate is tightened from 12.5% to
34% column agreement (SPEC 49), so wrapped prose skips the NCI trial.
text.txt auto moves 41,931 -> 41,978 B (+47 B, profile 12 TEXT) while
peak RSS drops 34,752 -> 11,572 KiB encode and 30,748 -> 9,992 KiB
decode; the scorecard's size-profile RSS dimension flips from loss to
win (11,572 vs zstd -19 12,036 KiB) and the full scorecard is now
16 wins / 0 losses / 1 tie of 17.  64 KiB text.txt auto drops
30,116 -> 9,512 KiB.  Record corpora are byte-identical (telemetry
13,083, tele2 48,673, logs 93,233, json 25,303, csv 161,662, numeric
71,738; all still profile 33 where they won) and source.txt auto is
unchanged at 53,796 (PPMV2).  make test passes.

Latest wins (2026-12-15): `auto` now filters executables by default
(SPEC 42) - 5-10% smaller on every ELF measured (binary.bin -8.0%,
/usr/bin/zstd -7.0%, /bin/bash -5.1%) - and uses the binary-tuned BIN
context set on them (SPEC 43: another 1.2-1.9%, 13/13 ELFs, binary.bin
110,364 = -9.7% total, 1.16x over zstd -22).  auto also gained two
content-gated trials: NCI on record-like text (SPEC 44: Silesia nci
-14.2%, samba -4.5%, numeric.bin -28.6%, json -10%) and a bounded text
trial on compressible binaries (SPEC 45: kennedy.xls -8.6%).  The full
scorecard on that build was 15 wins / 1 loss / 1 tie of 17 - the loss
was peak RSS at the size profile (34.7 MB vs zstd's 12.2 MB; the NCI
trial's size-gated geometry cut it from 102 MB, and the 2026-12-22 gate
change above fixed the rest).  The PPM top-tier geometry is confirmed optimal: a 256 MB pool
gives 186,366,199 B on enwik9 vs 186,371,536 at 128 MB (-0.003%), so
the shipped 128 MB stands; order is already at the model's max (10).
Parallel decode stalls at 1.5x on 4 threads while encode reaches 3.3x -
the strongest remaining 10x lead (zstd's decoder is single-threaded) -
also in flight.

x86-64 functional validation (2026-12-15): the tree cross-builds with
gcc-x86-64-linux-gnu and the whole suite passes under qemu-x86_64
(codertest 400,000 cases, prototest, bcjtest, ppmtest, sessiontest,
tests/test.py), with the CLI producing byte-identical stream sizes to
ARM.  Correctness only - speed under emulation is meaningless.  SPEC 41.

Latest (2026-12-15): PPM v2 INTEGRATED as profile 32 (`ppmv2`) and as
auto's PPM candidate: update exclusion (only contexts at or above the
coding order learn the byte) plus a 4096 rescale threshold.  It is
both smaller and faster: 8 MB enwik8 2,086,454 B (was 2,115,606,
-1.38%) at 1.96 MB/s decode (was 1.2-1.4); 100 MB enwik8 auto
22,670,476 B = -10.3% vs zstd -22 (was -3.9%, roundtrip exact);
Canterbury -0.84%, Calgary -0.66% aggregate with per-file losses
recorded; Silesia old-vs-new auto -449,302 B (-0.94%, 4 wins and 8
unchanged, every output verified).  Order and geometry scale with the input (order 8 / 2^21 / 32 MB pool
from 16 MiB up, order 10 / 2^22 / 128 MB above 128 MiB).  Profile 29
streams are byte-identical (verified by payload hashes); old decoders
reject profile 32 cleanly.  At 1 GB: enwik9 186,371,543 B, exact
roundtrip, -12.8% vs zstd -22 and -7.9% vs `long`, at slightly lower
peak memory and a faster decode (SPEC 39).  SPEC 37.

Latest (2026-12-14, later): elza literal DP prices are split by
matched-literal state (parse-only, -0.07..-0.13% size; the same split
for length prices measured worse and is rejected; SPEC 36).  elza
decode is now branchless in the range
coder step (cmov arithmetic instead of the data-dependent branch):
+20% decode wall on 1 MB enwik8, +47% on mozilla, +10-19% elsewhere,
at +0.04% Ir and identical streams (SPEC 35, INTEGRATED).  Also the
elza DP pass count is a runtime knob
(`elzai:KB:N` / `elzaf:KB:N`, 1..16) and the encoder keeps the best
parse over all passes (best-of, exact size from the dry encode, so it
never regresses).  Measured: 1 MB enwik8 306,817 B at 2 passes ->
305,596 at 8 (-0.40%), text.txt 42,928 -> 42,797 (-0.31%), book1
264,840 -> 263,877 (-0.36%), dickens 512 KB 163,528 -> 162,726
(-0.49%); encode time scales with the pass count, so defaults are
unchanged.  Also measured and rejected: short rep (mixed, net worse),
full frontier length sampling (lossless pruning, no gain), maxp 16
(negligible), literal position contexts lp (worse everywhere).  SPEC
items 30-34.

Also integrated (2026-12-15): elza+BCJ, `elzaib:KB` - the executable
filter was previously limited to the CM family and zfast.  -7.1% on
/usr/bin/zstd and -12.9% on ooffice over plain elza, both below zstd
-22 at 20 MB/s decode (SPEC 40).

Envelope program (2026-12-14): `docs/OBJECTIVE.md` now holds the standing
goal - beat zstd across the whole envelope, not one benchmark - the
improvement contract (exact sizes, Ir, VmHWM, correctness, explicit
trade-offs, zstd comparisons, recorded rejections) and the experimental
branch policy (git `master` = verified state, `experiment` branch for
ambitious changes; labs in `/home/timmy/tmpbuild/`).  First architectural
probe: rank-coded elza distances measured (80% of matches at hash-chain
rank <=4, 91% <=16, distance price split 30.5% slot / 3.3% special /
42.1% direct / 24.0% align) and REJECTED as undecodable - the chain bucket
at a match is a function of the distance being coded, so the decoder
cannot know it first.  See SPEC item 21 and
`/home/timmy/tmpbuild/rank/DESIGN.md`.  Open: ROLZ/LZP (backward-context
indexing) is the decodable relative and needs its own parse.

Latest work (2026-12-14): ROLZ/LZP greedy coverage measured (54.1% vs 93.3%
forward on 256 KB enwik8; SPEC 22) and parked.  elza match-copy
vectorization INTEGRATED: +5.0% decode wall, -4.6% Ir, plus pattern-doubled
overlap copies (-0.6% Ir); byte-exact output, stream size unchanged (SPEC
23); PGO rebuilt, goldens exact, make test 0 failures.  4-thread elza
decode re-measured at 67.7 MB/s (3.16x scaling) on 8 MB enwik8.
Then elza's DP was ring-buffered (SPEC 24): encoder peak heap 44.67 ->
20.69 MB (-53.7%), streams byte-identical, encode speed unchanged, shipped
VmHWM 20,368 KiB at 1 MB; PGO rebuilt, goldens exact, make test green.
Then word-at-a-time match extension (SPEC 25): encode +13% on 256 KB
enwik8 / +25% on text.txt, streams byte-identical; depth and NICE sweeps
saturated.  PGO rebuilt, goldens exact, make test green.
Then the DP backpointer record was split to 6 B/position (SPEC 26): peak
heap 20.69 -> 18.69 MB (-58.2% cumulative from 44.67), stream identical,
shipped VmHWM 18,324 KiB at 1 MB.  PGO rebuilt, goldens exact, make test
green.
Then a table-driven probability update (SPEC 29): decode Ir -5.6%, encode
-6.2%, output byte-exact; the threads x block cap raise was measured at
only +2.5% and rejected (SPEC 28).  PGO rebuilt, goldens exact, make test
green.

Shipped binary verified: golden streams match the ledger (text auto 41,978 B;
enwik8 8 MB auto 2,115,606 B), `make test` 0 failures (220 checks, coder
tests 400,000 cases) on the current PGO build. Earlier on 2026-12-13:
Tear 10/10,
SOCKS5 20/20, session fuzz 45/45, header fuzz 1333 cases / 0 crashes,
valgrind clean on the header path. Tear re-run 2026-12-14: 9/10 +
1 FlakyFailure (seed 2728704584501899245, verdict says it does not
reproduce on replay).

enwik9 (1 GB) roundtrip on the shipped binary: PASS - e9.enc decodes to
exactly enwik9 (1,000,000,000 B; 840.4 s, 1.19 MB/s after the PPM decode
round-2 patch; 937.8 s before it) after the PPM stale-context-chain fix.
The desync at byte 437,389,461 was a real decoder bug, root-caused and
fixed (details in SPEC.md).  Size: with `long` (128 MiB pool, h22)
enwik9 is 202,611,221 B = -5.2% vs zstd -22 (213,721,214) and -8.3% vs
the shipped PPM (221,026,428) - the first enwik9 win.

Integrated 2026-12-12 08:50 (PGO rebuild): the two memory patches,
auto encode-time pruning (4 KiB encode Ir -34%) and CM decode speed
(decode Ir -9.17%).  Small-input VmHWM is now 3.7 / 4.2 / 5.0 / 9.6 MB
at 512 B / 4 KiB / 16 KiB / 64 KiB (was 20.0 / 20.1 / 20.5 / 20.5).
Also integrated: the PPM decoder stale-chain fix (correctness; full
1 GB roundtrip byte-exact, goldens unchanged, 412/412 identity
samples, decode Ir -0.08%), and a CM decode Ir patch (widened stretch
CLUT + 8x unrolled bit loop: decode Ir -4.75% on text auto, -5.0% on
enwik max, output byte-identical).
New explicit profile: `bin` (id 25) for executables - ooffice
2,356,012 B, below zstd -22; auto never selects it.  A second one:
`long` (id 30, opt-in long-range CM racing PPM) - samba 3,815,774 B
(-2.0% vs zstd -22), nci -1.46%, never worse than auto by
construction; table memory at large inputs (see PERFORMANCE).  And `nci` (id 31, fixed-column
record contexts) - nci 1,614,070 B (-3.1% vs zstd -22), the first
nci win; opt-in (enwik8 +12.2%).

Current verified results vs zstd 1.5.7 (best point per corpus, fresh
2026-12-23, SPEC 75):
Canterbury 11/11 wins, -21.60% (404,790 vs 516,281 B); Calgary 18/18,
-14.26% (789,636 vs 920,934 B); Silesia 11/12, -11.47% (46,362,103 vs
52,369,178 B; nci 1,614,070 vs 1,579,587 B, +2.18%); enwik8 8 MB
2,082,697 vs 2,365,744 B (-11.96%); enwik8 100 MB 22,670,476 vs
25,272,471 B (-10.30%).
Scorecard: 16 wins / 0 losses / 1 tie of 17 (fresh LTO run 2026-12-23,
SPEC 75: size total 756,926 vs 1,045,843 B; target domain 285,378 vs
551,031; numeric 285,435 vs 588,193; tiny size 254 vs 337 B; tiny
latency 5,286 vs 9,142 ms; size-profile RSS 11,684 vs 12,092 KiB;
speed-profile RSS 2,212 vs 3,328 KiB; bulk encode/decode 5/5; parallel
4-thread 745/226 MB/s encode, 1,291/366 MB/s decode; binary 1,311,244
vs 1,316,424 B; dependencies 4 vs 7; determinism tie).

Open items being worked:
- Structural decode innovation push COMPLETE (2026-12-13): PPM decode
  -14.8% Ir (PGO; -9.25% source, output byte-identical) INTEGRATED, and
  a new coder `elza` (LZ77 + LZMA-style binary CM) ships as blocki
  codec 3 (`elzai:KB`, no id or header change): enwik8 8 MB 2,363,346 B
  at 24.1 MB/s single-thread (zstd -19: 2,365,824 at 84.7; the shipped
  binary now measures 25.7 MB/s at 1 MB blocks after the branchless
  step), 67.7 MB/s
  at 1 MB blocks / 4 threads.  This meets the >=10 MB/s at <= zstd -22
  size target that the CM/PPM frontier could not.  Encode is slow
  (0.01-0.07 MB/s, DP parse) - documented.  Full numbers in SPEC.md;
  lab artifacts in /home/timmy/tmpbuild/innov/.
- CM decode speed frontier push COMPLETE (2026-12-13): 10 MB/s at
  zstd -22-class size is proven unreachable (structural per-byte cost);
  3x CM decode at <= 1% size loss is a boundary result (2.55x at
  +0.57%); blocki is at the host's parallel capacity.  A real pruned
  12-model predictor (-11.5% decode Ir) was measured and REJECTED for
  integration (binary +8.1%, text dominated by PPM).  Full numbers in
  SPEC.md; lab artifacts in /home/timmy/tmpbuild/frontier/.  No id
  policy change made (header-extension proposal documented).
- esp32 port: host build fixed and re-measured on master 8414672c (SPEC 71);
  real ESP-IDF v5.3 firmware built under esp32/idf/ (SPEC 87, 1,548,816 B);
  on-device run blocked by unresponsive ESP32-S3 flash + board disconnect,
  hardware re-validation still needed

Closed since the last update (verdicts in SPEC.md):
- APM unaligned NEON store (pre-existing UB, found by UBSAN fuzz):
  FIXED - defined store now, CM stream byte-identical, Ir-neutral,
  identity 200/200, Tear 10/10, make test green
- elza hardening: 2000 UBSAN mutations 3 findings (fixed), valgrind 150
  mutations 0, crafted container metadata all rejected cleanly
- elza characterization: large-input coder (loses to auto on text < 1 MB),
  fast option on Silesia (2.02 MB nci at ~50 MB/s vs the 1.61 MB nci
  profile at 0.2), 100 MB enwik8 29.98 MB at 55.4 MB/s 4T (+11.3% vs zstd)
- PPM decode speed round 4: CLOSED - line-level profile at the floor
  (hash chain is serial 64-bit FNV, not vectorizable on A72)
- PPM decode speed round 3: INTEGRATED - Ir -14.8% with PGO (-9.25%
  source alone, independently re-measured), output byte-identical,
  wall 1.22 -> 1.42 MB/s; PGO training now includes PPM
- elza (LZ+CM fast-decoder): INTEGRATED as blocki codec 3 (`elzai:KB`) -
  2,363,346 B at 24.1 MB/s on 8 MB enwik8 (zstd -19 is 2,365,824 at
  84.7; the ratio end is now 3.5x from zstd's speed, not 100x),
  59.5 MB/s at 4 threads; no id or header change; old decoders reject
  codec 3 cleanly; 300 corrupt containers 0 crashes
- elzai encode: block-parallel (8 MB in 225.8 s, 3.2x sequential,
  stream-identical) + `elzaf:KB` fast-encode variant (same stream,
  0.215 MB/s = 18x the original, +1.4% size); CLI timings now report
  wall time instead of CPU time
- elza PGO training: INTEGRATED - the profile was trained without elza,
  so its hot code compiled as cold (PGO binary ran 52% more Ir than a
  plain -O3 build).  With elza in the training set: decode Ir 103.9M ->
  80.9M (-22%), wall 0.069 -> 0.0605 s (-12%), now level with the best
  plain build.
- PPM 3-4x decode: REJECTED - structural; the PPM-6 model itself is the
  cost (no hotspot above 53%)
- CM decode Ir patch: INTEGRATED - decode Ir -4.75% (text auto) /
  -5.0% (enwik max), output byte-identical, Tear 10/10
- long-range fifth match table: REJECTED - -0.29% enwik8 max at best
  for +16 MiB RSS; the separately integrated `long` profile (2^21
  tables, 128 MB history) is what delivers samba -2.1%
- large-input RSS: INTEGRATED - size-profile VmHWM 21,064 -> 10,412 KiB
  (-50.6%, below zstd), identity 437/437, Ir -0.01% at the gate sample
- PPM decode speed round 2: INTEGRATED - Ir -9.09%, user CPU -5.0%,
  wall -4.5%, identity 286/286 streams + 286/286 outputs, valgrind clean
- CM decode speed round 2: INTEGRATED - Ir -4.38% (text auto), -5.0%
  cross-check (enwik max), output byte-identical
- nci profile (id 31): INTEGRATED opt-in - nci 1,614,070 B (-3.1% vs
  zstd -22), the first nci win; enwik8 +12.2% so opt-in only
- state-symmetry audit: 7 findings FIXED (reset fresh-init contract,
  dirty predictor reuse after an aborted bounded encode, session BIN
  wiring, pecho LUT race, pecho profile truncation, match-grow guard);
  3 documented as latent or wire-compatibility breaking
- enwik9 roundtrip desync: FIXED - the PPM decoder pre-resolved its
  context chain with stale cached pointers; the shipped binary now
  roundtrips the full 1 GB stream
- enwik9 size vs zstd: first closed at +3.4% (221,026,428 vs 213,721,214 B -
  the long-range duplication limit), then flipped to a WIN with `long`'s
  128 MiB/h22 PPM candidate: 202,611,221 B = -5.2%, roundtrip exact
- small-input peak memory: integrated (RSS 20.0 -> 3.7 MB at 512 B)
- CM decode speed: integrated (decode Ir -9.17%, encode -5.8%)
- small-input RSS round 2: integrated (16 KiB 5.3 MB, 64 KiB 9.9 MB)
- semi-static CM with shipped tables for large files: rejected
- ZF6 round 1: rejected on the size gate (23 MB/s decode)
- block routing on mixed data: rejected (CM wins 46/50 blocks)
- byte-level mixed model: held (match model helps text, regresses others)
- nightly Tear triage: 7 FlakyFailures under load; all saved
  counterexample tokens replay clean (1 pass / 0 fail each) - no bug
- budget-selector replay: FAIL at every speed budget (fast tier loses
  to zstd at matched speed); memory-budget replay is a win at 128 MiB
- budget-selector replay with Aurora (SPEC 63): 87/294 = 29.6% CPU
  decode budget points won (baseline 76/294 = 25.9%; +11: B=1..10
  20/42 each, B=50 7/42, B=200 0/42, B=600 0/42); gate not met (needs
  265/294); upper bound 175/294 = 59.5%
- binary/ooffice CM (`bin` profile): INTEGRATED opt-in only - explicit
  `bin`: ooffice 2,356,012 B (below zstd -22), roundtrip exact,
  VmHWM 54,732 KiB <= baseline; the auto trial stays rejected on the
  time gate (+69.6% Ir is a second full CM encode)
- PPM-lite v2: size win reproduced (-2.10% enwik8) but REJECTED as-is:
  silent wire break on profile 29 (no version marker) and 24 -> 48 MB
  PPM trial memory
- DNA-specialized model for nci: REJECTED - nci is not DNA; size gate
  passes (1,557,430 B) but decode 0.202 MB/s misses the 0.3 gate
- parallel auto trials: REJECTED - identity 219/219 and RSS under cap,
  but wall speedup 1.40x misses the 1.7x gate (+5-9% CPU)
- ZF6 round 2: REJECTED - decode 21.6 MB/s passes, size beats zstd -19
  on 14/20 files (gate 15); aggregate +1.46% and decode far slower
- match-table sweep: REJECTED - more capacity does help samba (flips it
  at 19 bits) but misses the 170 KB gate, costs +5-31 MiB RSS and is a
  wire break (no header field for the table size)

Known open items:
- Silesia nci: auto 1,614,070 B is +2.2% vs zstd --ultra -22
  (1,579,587 B); the earlier "-3.1% vs zstd -22" claim compared against
  zstd -19 (1,664,988 B).  The other 11 Silesia files win vs zstd -22
  (aggregate -11.5%, SPEC 68).
- B5 envelope selector gate (>=90% of 294 budget points): 92-94/294 =
  31.3-32.0% official CPU decode replay (SPEC 69 ZF5 decoder overhead
  reductions shipped in profile 38 / codec 6: 5-7/42 B=200 wins, was
  87/294 with 0/42; in-process 96/294 = 32.7% with 9/42 B=200 wins);
  with cmfast (SPEC 72) 124/294 = 42.2% (B=1 40/42, B=2 32/42, B=5/10
  20/42, B=50 7/42, B=200 5/42, B=600 0/42); with aurora3 (SPEC 73) the
  B=50 tier was 30/42 wins (baseline 7/42; Echo 60,354,503 B vs zstd
  58,336,774 B; Silesia aurora3 not measured; B=1..10/200/600 not
  replayed with aurora3).  The SPEC 75 official replay with the full
  DEFAULT_ECHO portfolio (all 42 files, including Silesia aurora3, after
  the aurora3 decoder fix) is 186/294 = 63.3% (B=1 41/42, B=2 41/42,
  B=5/10 33/42, B=50 27/42, B=200 11/42, B=600 0/42; Echo serves 39/42
  at B=200 and 18/42 at B=600, zstd 38/42 and 0/42).  B=50 is 27/42 vs
  SPEC 73's 30/42: Silesia aurora3 is now measured (sao becomes a win;
  dickens, mr, ooffice, reymont, xml lose by size;
  mozilla/nci/samba/webster are covered by aurora and lose), and four
  small files (geo, paper2, paper4, grammar.lsp) fell below 50 MB/s in
  the replay under load (33.49/42.15/47.28/41.34) while direct idle-box
  min-of-7 measurements give 72.93/77.25/84.09/55.54 MB/s; their aurora3
  sizes beat zstd B=50, so at >=50 MB/s B=50 would be 31/42 and overall
  190/294 = 64.6%.  B=600 ceiling: raw in-process memcpy on Silesia is
  2,127-2,790 MB/s min (2,011-2,751 median; enwik8_8m 2,454/2,326), so
  the hardware memcpy ceiling is 2.0-2.8 GB/s, not 600 MB/s; CLI raw
  decode is 675-721 MB/s on large Silesia files, the fastest compressed
  profiles are below 600 MB/s (zf6 451 MB/s in-process), and zstd serves
  0/42 at B=600, so no B=600 cell can be won under the
  both-serve-and-smaller rule.  Selector tokens remain lab-only; the
  >=96/294 official gate was not reached in a single run under
  shared-box load (the 5 borderline files moved 163-202 MB/s).
- Streaming header overhead: fixed by the opt-in v5 header (SPEC 74):
  at 64 B x 1000 echo-fast is +4.8% vs zstd -19 continuous stream
  (0.200 vs 0.191, was +52%) and -9.0% at 256 B (0.157 vs 0.173, was
  +6%), with header bytes 1.005/1.01 B/msg.  Remaining: per-class
  telemetry payload alone is 0.078 vs zstd -19 stream 0.066 at 64 B
  (a CM model gap, not header); 256 B payload 0.0645 vs 0.0636.
- CM decode speed gap vs zstd is architectural (~100x for the CM/PPM
  predictors); the fast tier is the zstd-class point, and the new
  `elza` coder closes the ratio-optimal gap to 3.5x (24-60 MB/s at
  zstd -19-class size).

Recent fixes: PPM decoder stale context chain (enwik9 desync); session
reset-desync (regression test in sessiontest 6k); decoder
8-byte header acceptance for profiles 22-31; bench_scorecard relative-path
bug; bench_pareto --resume coercion; stale-PGO Makefile tolerance;
1-byte block-profile container collision (last block re-coded with
zfast, covered by tests/test.py); aurora3 decoder previous-length
context bucket (out-of-bounds lc_bucket read for lc>=32 and mismatch
with the encoder's 4/8/16 thresholds) and 24-bit src_off truncation
(offsets >=16 MiB; now a 3x uint32 A3Tok struct), encoder output
byte-identical, regression tests in tests/test.py; binary-size
regression (prism.o -Os, section GC/unwind flags, 1,311,244 B vs
1,316,424 B zstd). Full history in [SPEC.md](SPEC.md).
