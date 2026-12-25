# Goals

A goal counts as COMPLETED only when it is ACHIEVED - measured, and
shipped if it is a code win. "Investigated with evidence" is NOT
completion; those stay unchecked and the evidence goes in the notes.
The heartbeat automation ("Echo goals until done") reads this file,
works the first unchecked achievable goal, and deletes itself only when
nothing achievable is left.

## Current mission: architectural reinvention (2026-12-16)

The A1-A6 programme below is historical.  The current mission is to build
the best practical general-purpose compressor, replacing any part of the
architecture that limits it.  `docs/ARCHITECTURE.md` holds the audit, the
measured reference envelope, the candidate designs and the 90-day roadmap.
A goal is ACHIEVED only when a shipped, regression-free change meets the
stated gate; a lab prototype is evidence, not completion.

Focus (2026-12-25): **Streaming 64 B gap** closed by opt-in profile 55
`fastrec` + v6 full-profile session preamble (SPEC 92): 64 B x 1000
four-class mean 0.186 vs zstd -19 stream 0.191 (-2.4%; echo-fast v5
0.200 = +4.8%), 256 B -14.7%, 1 KiB -18.9%, 64 KiB -21.7%, 1 MiB -21.8%,
VmHWM not worse, old streams byte-identical.  Earlier focus (2026-12-24):
**ZF7** shipped as opt-in profile 51 `zf7` / block
codec 10 `zf7blk[:KB]` (SPEC 86: 42-file portfolio 76,367,639 B, -94 B
vs zf6; in-process decode 710.1 MB/s at load 3.6 vs zf6
baseline 600.1 MB/s = 15.5% faster (earlier runs at load 5.0-6.2:
665.1-692.7 vs 568.2-594.2 MB/s); gate >=700 MB/s at <= zf6 size met;
scorecard 16/0/1, binary 1,311,260 B, 5,164 B below zstd).  Earlier focus (2026-12-23): **B1 Aurora** shipped
as codec 5 (SPEC 61) with the `aurora:fast` encode preset (SPEC 65);
**B5 Envelope selector** was re-run with Aurora (SPEC 63) and with ZF5
v2 (SPEC 66: profile 38 `zf5` / block codec 6 `zf5blk` clears the B=200
tier codec gate in-process) and ZF6 (SPEC 70: profile 39 `zf6` / block
codec 7 `zf6blk` shipped opt-in, 1.27-1.80x zstd -1 decode at -2.75%
size) and remains closed with evidence (overall gate not met, see
below).  Integration
verification at merged master 1f0d0ad2 (SPEC 75) fixed the binary-size
regression (1,311,244 B, below zstd 1,316,424 B) and two aurora3
decoder bugs, and recorded the official full-portfolio B5 replay:
186/294 = 63.3% (B=1/2 41/42, B=5/10 33/42, B=50 27/42, B=200 11/42,
B=600 0/42; B=50 is 31/42 at idle-box speeds for four noisy small
files).
Streaming latency (SPEC 67) shipped `senc2`/`sdec2` streaming and lazy
session predictor init; the opt-in v5 session header (SPEC 74, `senc3`/
`chdr5`) cut per-message header overhead from 6.87 to 1.005 B/msg at
64 B (64 B x 1000 four-class mean 0.200 vs zstd -19 stream 0.191,
+4.8% was +52%; 256 B 0.157 vs 0.173, -9.0%; 1 KiB -14.2%; old streams
byte-identical).  Aurora3 (SPEC 73/75, opt-in profile 41 `aurora3` /
block codec 8 `aurora3blk`) closes the B=50 ratio gap: SPEC 75 official
replay 27/42 wins (baseline 7/42; Echo 58.30 MB vs zstd 58.34 MB; all
42 files measured, 42/42 ok, 33.49-305.88 MB/s CPU decode, median
89.49; enwik8_8m 2,358,898 B at 88.80 MB/s; 31/42 at idle-box speeds
for four noisy small files), but encode is slower than `aurora:fast`
(25.0-27.2 s vs 12.83 s on 8 MB enwik8; small files much slower), so the
encode gate is not met and B5 overall remains not met.  B0 is the
supporting infrastructure (gate met, see below).  B2 Prism is achieved (SPEC 53); B3 Crystal remains parked
and closed negative (SPEC 56/59).  B4 Helix was attacked in Wave 1 under
the owner's all-areas directive and is achieved (SPEC 52); B6 was closed
2026-12-22 by a nonlinear SSE stage (profile 34 `neural`, SPEC 51).

### Active

- [ ] B5. Envelope selector: an `auto`/level interface that beats zstd at
      every speed/ratio budget point on the standard corpora, including
      small inputs and streaming.  Gate: >= 90% of budget points won on
      the 42-file portfolio, no correctness regressions.
      Measured 2026-12-22 (lab /home/timmy/tmpbuild/b5, SPEC 55):
      NOT MET.  42-file portfolio (Canterbury 11 + Calgary 18 + Silesia
      12 + enwik8 8 MiB slice, 226,389,465 B), libzstd 1.5.7 levels
      1..22, budgets 1/2/5/10/50/200/600 MB/s.  CPU-time decode (primary;
      reproduces baseline pattern): B=1..10 18/42 each, B=50 4/42,
      B=200 0/42, B=600 0/42; overall 76/294 = 25.9% vs the 90% gate.
      Wall decode 55/294 = 18.7% (partial Echo wall coverage on Silesia);
      CPU encode 47/294 = 16.0%; wall encode 25/294 = 8.5% (measured
      unpinned; elzaf/elzai encode can use up to 4 workers; the tool now
      pins to one CPU).  Even
      granting all 168 low-budget cells, measured B=50/200/600 wins
      (4+0+0) cap the total at 172/294 = 58.5% < 90%.  Gap: B=50 zstd
      -19 56.69 MB vs zfca 67.74 MB (+19.5%); elza/elzaf:2048 ~6% behind
      zstd -19 on xml/enwik8 at 20-60 MB/s CPU / 6-27 MB/s wall; B=200
      zstd -1 serves 38/42 (69.34 MB) vs Echo 30/42 (118.86 MB) with
      turbo/raw/zfca/lz (zfast 4.1% smaller in aggregate but decodes
      56-181 MB/s CPU < 200); B=600 neither tool serves any cell.
      Selector tokens (level=1..10, budget=DEC/ENC:B, elza) are
      lab-only/uncommitted in the B5 worktree; bench/bench_budget.py is
      landed.  Closed with evidence; do not re-run without a codec
      change (Aurora/Crystal or the decode-speed reopen).
      Re-run 2026-12-23 with Aurora (lab /home/timmy/tmpbuild/b5_aurora,
      SPEC 63): NOT MET.  All 452 non-Aurora Echo entries re-measured
      with the new binary (sizes byte-identical to SPEC 55; replay
      without aurora reproduces 76/294) plus aurora on all 42 files;
      zstd 1.5.7 baseline reused.  CPU-time decode: B=1..10 20/42 each
      (osdb, sao new), B=50 7/42 (bib, news, osdb new), B=200 0/42,
      B=600 0/42; overall 87/294 = 29.6% (+11 points vs 76/294).
      Wall decode 89/294 = 30.3% (baseline control 77/294 = 26.2% on
      the full-coverage cache).  Aurora aggregate 58,619,050 B vs zstd
      -19 56,694,745 B (+3.4%), beats zstd -19 on 7/42 files; decode
      CPU 7.7-201.3 MB/s (median 62.0; >=200 on 1/42), encode CPU
      0.029-0.38 MB/s.  Upper bound granting all 168 low-budget cells:
      168 + 7 + 0 + 0 = 175/294 = 59.5% < 90%.  No clear path from
      Aurora alone (cannot serve B=200/600); closing B5 still needs a
      zstd -1-class codec at >=200 MB/s decode and a >=600 MB/s
      compressed tier, or a decode-speed reopen.  Selector tokens
      remain lab-only/uncommitted; bench/bench_budget.py now includes
      aurora in its default profile list.
      B=200 tier attempt 2026-12-23 (lab /home/timmy/tmpbuild/echo18,
      SPEC 64): NOT MET.  Lab LZ77 + static-Huffman codec ZF5 (zfca
      match finder, 4-stream literal Huffman, per-file separate vs
      joint (LL,ML) sequence tables) reaches 67,586,928 B aggregate
      on the 42 files (vs zstd -1 78,523,202 B, -13.9%; 39/42 files
      smaller; smaller than the zstd B=200 selection on 12/42 files
      by size).  Decode CPU (min of 3-5 reps, pinned, load 8.4-9.9):
      23-24/42 files >=200 MB/s, but the large files are 78-178 MB/s
      (webster 176/155, x-ray 78/84, sao 127/104, enwik8 147/155,
      ooffice 144/101, reymont 165/103, mr 178/149, osdb 213/121,
      dickens 106/86, mozilla 225/196); aggregate throughput
      189.7/159.2 MB/s.  B=200 replay with ZF5 added: Echo serves
      29/42 (32.43 MB) or 28/42 (10.75 MB) vs zstd 38/42 (69.34 MB),
      1/42 wins (osdb in run 1, book2 in run 2).  Ir on enwik8_8m
      89.74M (codec 86.97M) vs zstd -1 89.97M; IPC ~0.87 vs ~1.34,
      the serial 91-instruction/seq sequence loop is the gap.  ILP2
      (1.5x slower), split symbol/extras streams (10-15% slower),
      tANS sequence coding (1.5-8% slower) and the triple table
      (larger on enwik8/ooffice/dickens/x-ray) were rejected with
      numbers.  Reopen with a higher-IPC sequence loop, on-the-fly/
      chunked literal decoding, or a different entropy layout.
      B=200 tier reopen 2026-12-23 (lab /home/timmy/tmpbuild/echo20,
      SPEC 66): gate MET for the B=200 tier codec.  ZF5 v2 (profile 38
      `zf5` / block codec 6 `zf5blk`, 32 KiB match window, joint (LL,ML)
      sequence table, noinline 4-stream literal decode, packed base+bits
      table) reaches 70,438,495 B aggregate on the 42 files (raw streams
      70,438,277 B) vs zstd -1 78,523,202 B (-10.3%; 39/42 files
      smaller) and decodes in-process at 233.9 MB/s aggregate (shipped
      decoder, min of 3-5 reps per file, pinned core 1, load ~7; three
      runs 217.2/246.1/233.9 MB/s, 24/32/30 files >=200 MB/s).  B=200
      replay with the in-process speeds (SPEC 63 cache
      cache_aurora.json): Echo serves 33/42 (55.06 MB) vs zstd 38/42
      (69.33 MB) and wins 9/42 (book1, book2, plrabn12, enwik8_8m, mr,
      ooffice, osdb, reymont, webster) vs 1/42 for the SPEC 64
      baseline; total 96/294 = 32.7% (+9 points vs 87/294; the earlier
      post-fix run with 24/42 >=200 gave 7/42 wins and 94/294 = 32.0%;
      8/42 with the cache_combined.json zstd numbers).  Official B5
      replay with zf5
      measured by the same CLI decode-CPU method as the cache
      (bench/bench_budget.py DEFAULT_ECHO now includes zf5;
      ECHO_CPU_TIME decode operation, load ~8-9): dec_cpu_mbs 22.3-283.1
      (median 118.0, >=200 on 2/42), B=200 wins 0/42, total 87/294
      (unchanged; zf5 chosen on 4 files at B=50, echo aggregate 61.08 ->
      60.42 MB).  Review fixes (Captain review 07:12): joint-lens
      mode-2 cnt bounds check (stack overflow) and fast-path ll > litrem
      check (literal OOB read), both with crafted-stream regression
      tests; UBSAN clean, valgrind 0 errors, 300 mutations 0 crash/0
      hang, 42/42 CLI roundtrip, make test all passed; the litrem check
      costs nothing (enwik8 min 0.038348 s vs 0.038351 s pre-fix lab
      decoder).  enwik8_8m cachegrind Ir 87.12M (10.39 Ir/byte) vs
      89.74M baseline; hardware IPC 1.28 vs ~0.87.  CLI decode CPU is
      I/O+startup bound on this box (73.9 MB/s aggregate, 0/42 >=200;
      echo raw dec enwik8 61 ms CPU vs zf5 88-97 ms, zstd -1 CLI dec
      109-121 ms under the same load), so the B=200 tier still needs a
      CLI/I/O path that keeps >=200 MB/s end to end; the codec itself
      now clears the gate.  Streaming (SPEC 67): senc2/sdec2 streaming +
      lazy predictor init cut first-byte latency 30-100x and VmHWM 4-5x;
      echo-fast beats zstd -19 flush at every size but loses to zstd -19
      continuous stream at 64 B (+52%) and 256 B (+6%), wins at 1 KiB+
      (-11% to -37%).  ZF5 decoder overhead reductions 2026-12-23 (lab
      /home/timmy/tmpbuild/echo23, SPEC 69): SHIPPED in profile 38 /
      block codec 6 (no new ids, no wire-format or encoder change;
      existing streams decode byte-identically, encoder output
      byte-identical).  Decoder: const ztab in .rodata + skip
      zf_init_tables in seqMode 1; Kraft-complete table fill skip;
      workspace scratch API (ZF5_decompress_scratch/ZF5_totlit/ZF5_warm,
      ZF5_SCRATCH_TABLES 20480) for litbuf+tables; split seqMode 0/rANS
      stack frames 35,312 -> 3,536 B; no-tree-coalesce-vars + size_t
      ll/ml/off in the joint loop; CLI prefault + ZF5_warm before the
      timed region; new tests/zf5test.c.  Ir: enwik8_8m 84.62M = 10.09
      Ir/byte (SPEC 66 87.12M / 10.39, -2.9%; old binary 89.84M, -5.8%);
      book1 9.42M (old -O2 10.30M, -8.6%); enwik8 branches 7,864,110,
      mispredicts 95,778.  In-process 42-file portfolio 256.2 MB/s
      aggregate (pinned CPU 3, load 13.06, 3 reps min; 30/42 >=200 MB/s;
      9 targets book1 189.4, book2 233.0, plrabn12 192.2, enwik8 223.7,
      mr 248.2, ooffice 229.5, osdb 258.1, reymont 214.1, webster 206.4).
      Official CLI decode-CPU replay: 87/294 (0/42 B=200 wins) -> best
      94/294 = 32.0% with 7/42 B=200 wins (echo_lto_new at load ~10:
      book1 201.3, book2 226.2, enwik8 203.1, mr 218.2, ooffice 219.2,
      osdb 238.1, webster 234.8; plrabn12 197.3, reymont 184.2); final
      binary at load 12.4: 92/294 = 31.3% (5/42 B=200 wins: book2 224.4,
      enwik8 208.2, mr 233.7, ooffice 202.4, osdb 206.4; book1 179.2,
      plrabn12 182.2, reymont 163.2, webster 181.3).  The >=96/294
      official gate was not reached in a single run under load 7.5-12.4
      (the 5 borderline files moved 163-202 MB/s; at load ~7 in SPEC 66
      the slower decoder measured 211-226 MB/s on them); in-process
      replay remains 96/294 (9/42 B=200 wins at load ~7; 7/42 at load
      13).  VmHWM decode enwik8_8m 13,672 KiB (was 13,416), webster
      56,424 KiB (was 55,908).  42/42 CLI roundtrip, encoder byte-identical,
      auto sizes unchanged on 5 B5 cache files, 300 mutations
      132/168/0/0, make test non-LTO + LTO (incl. zf5test) + Tear 18/18
      (2,570 expect calls) + UBSAN + valgrind clean.  Rejected: in-place tail literals (+9% enwik8 Ir),
      conditional reload (-0.45% book1 Ir), 32-bit jtab (-2.2% Ir but
      +34% D1 misses / +105% LLd misses).  Shipped per Captain decision
      as a verified strict improvement;
      (-11% to -37%).  B=600 tier 2026-12-23 (lab
      /home/timmy/tmpbuild/echo24, SPEC 70): ZF6 shipped as opt-in
      profile 39 `zf6` / block codec 7 `zf6blk[:KB]` (LZ77 + 4-stream
      token Huffman, 64 KiB window, dual-width decoder).  42-file
      portfolio 76,367,733 B raw streams vs zstd -1 78,523,202 B
      (-2.75%; 16/42 files smaller); in-process decode
      435.3/486.8/399.6/467.3 MB/s aggregate (median 451.3; shipped
      decoder, min of 5-7 reps per file, pinned core 2/3, load
      7.8-10.6; 2-5/42 files >=600 MB/s, 41/42 >=200) vs same-method
      zstd -1 257.9-342.4 MB/s (median 271.5; B5 cache 264.4 MB/s,
      0/42 >=600) = 1.27-1.80x zstd -1 decode at 2.15 MB smaller and
      2.1x zf5 decode.  The absolute >=600 MB/s gate is not met under
      the shared-box load (pre-hardening runs 424.1/474.9/497.3 MB/s
      at load 11.2-14.6); the B=600 replay gate is unreachable because
      bench_budget.py counts a win only when both sides serve the cell
      and zstd -1 serves 0/42 at B=600 (max 546.0 MB/s; the 69.34 MB
      figure is zstd's B=200 selection).  ZF6 is opt-in (no auto trial,
      existing profiles/streams byte-identical).  B5 replay with
      zf5+zf6 (measured before SPEC 69's zf5 decoder reductions; merged
      replay at least SPEC 69's 92-94/294 official / 96/294 in-process
      plus the ZF6-only wins): official CLI decode-CPU replay 91/294 =
      31.0% (B=200 4/42 wins: book1, mr, reymont, webster; B=600 0/42;
      was 87/294), in-process replay 98/294 = 33.3% (B=200 11/42 wins
      incl. sao and x-ray; B=600 0/42 wins, Echo serves 4/42 vs zstd
      0/42; was 96/294).
      Fast CM 2026-12-23 (lab /home/timmy/tmpbuild/echo26, SPEC 72):
      SHIPPED opt-in profile 40 (`cmfast`), 1.22-4.04 MB/s CPU decode
      (median 2.19) on the 20 counted losing files; beats zstd B=1..10
      selection on 20/22 baseline losing files by size and 20/22 at
      >=1 MB/s (all except mozilla/samba; x-ray 1.22 MB/s); official
      CLI decode-CPU replay 124/294 = 42.2% (B=1 40/42, B=2 32/42,
      B=5/10 20/42, B=50 7/42, B=200 5/42, B=600 0/42; baseline
      92/294 = 31.3%; quieter run B=2 35/42, 126/294 = 42.9%).
      B=5/10 still need >=5 MB/s; no auto trial.
      Aurora3 2026-12-23 (lab /home/timmy/tmpbuild/echo27, SPEC 73):
      SHIPPED opt-in profile 41 (`aurora3`) / block codec 8
      (`aurora3blk[:KB]`); official B=50 replay 30/42 wins (71.4%) vs
      baseline 7/42; Echo 60,354,503 B vs zstd 58,336,774 B; chosen
      aurora3:28, aurora:9, zf5:3, elzai:2048:1, zfca:1; 28/30 measured
      files won by aurora3 at 53.95-184.54 MB/s CPU decode (enwik8_8m
      2,358,898 B vs zstd B=50 2,365,434 B, -0.28%, at 111.95 MB/s;
      text.txt 43,237 B at 218-232 MB/s); Silesia aurora3 not measured;
      12 losses (obj1, progp, dickens, mozilla, mr, nci, ooffice,
      reymont, samba, sao, webster, xml).  Encode gate NOT met vs
      `aurora:fast` (enwik8 25.0-27.2 s vs 12.83 s; paper5 0.593 s vs
      0.0137 s; grammar 0.90 s vs 0.0105 s; book1 7.2 s vs 0.862 s;
      kennedy 11.94 s vs 1.596 s), though enwik8 encode 25.0-27.2 s is under
      SPEC 65's 77 s wall gate; no auto trial, existing codec 5 streams
      byte-identical.  B=1..10/200/600 not replayed with aurora3.
      Integration verification 2026-12-23 (merged master 1f0d0ad2,
      SPEC 75): fixed two aurora3 decoder bugs (previous-length context
      bucket; 24-bit src_off truncation) with byte-identical encoder
      output; all 42 files now decode (mozilla, nci, samba, webster, xml
      previously failed).  Official B5 replay with the full DEFAULT_ECHO
      portfolio (all 42 files, pinned CPU 0, reps 3 / reps-large 1, load
      1.5-3.3, 3,056.8 s): 186/294 = 63.3% (pre-fix 185/294 = 62.9% with
      five Silesia aurora3 entries missing).  Per budget: B=1 41/42
      (97.6%, 53.05 vs 56.69 MB), B=2 41/42 (97.6%, 53.94 vs 56.69 MB),
      B=5 33/42 (78.6%, 56.84 vs 56.69 MB), B=10 33/42, B=50 27/42
      (64.3%, 58.30 vs 58.34 MB), B=200 11/42 (26.2%, 70.13 vs 69.33 MB;
      Echo serves 39/42, zstd 38/42), B=600 0/42 (Echo serves 18/42,
      zstd 0/42).  B=50 is 27/42 vs SPEC 73's 30/42: Silesia aurora3 is
      now measured (sao becomes a win; dickens, mr, ooffice, reymont,
      xml lose by size; mozilla/nci/samba/webster are covered by aurora
      and lose), and four small files (geo, paper2, paper4, grammar.lsp)
      fell below 50 MB/s in the replay under load
      (33.49/42.15/47.28/41.34) while direct idle-box min-of-7
      measurements give 72.93/77.25/84.09/55.54 MB/s; their aurora3
      sizes beat zstd B=50, so at >=50 MB/s B=50 would be 31/42 and
      overall 190/294 = 64.6%.  B=600 ceiling: raw in-process memcpy on
      Silesia is 2,127-2,790 MB/s min (2,011-2,751 median; enwik8_8m
      2,454/2,326), so the hardware memcpy ceiling is 2.0-2.8 GB/s, not
      600 MB/s; CLI raw decode is 675-721 MB/s on large Silesia files,
      the fastest compressed profiles are below 600 MB/s (zf6 451 MB/s
      in-process), and zstd serves 0/42 at B=600, so no B=600 cell can
      be won under the both-serve-and-smaller rule.  The earlier
      raw-decode 353-472 MB/s figure was measured under load 4.6; the
      fresh idle-box memcpy numbers supersede the memory-bandwidth
      explanation.
      Replay 2026-12-24 with faster CM profile 43 `cmfast2` (SPEC 76,
      merged master 295d5e7b, lab /home/timmy/tmpbuild/echo30, cache
      cache_cmfast2_merged.json, 20 profiles incl. aurora3f, 42 files,
      pinned CPU 3, reps 3 / reps-large 1, 4,330 s, load ~3-5): 197/294
      = 67.0% (pre-merge replay 195/294 = 66.3%; was 186/294 = 63.3%).
      B=1 41/42 (97.6%, 52.68 vs 56.69 MB; cmfast2 25, cmfast 7), B=2
      41/42 (97.6%, 52.69 vs 56.69 MB; cmfast2 24, cmfast 9), B=5 37/42
      (88.1%, 55.57 vs 56.69 MB; aurora3 19, aurora3f 6, elzaf 6,
      cmfast2 5, elzai 5, aurora 1) vs 33/42 (56.84 MB) before: cmfast2
      flips nci (1,570,287 vs zstd 1,664,984), reymont (1,262,291 vs
      1,348,458), webster (8,157,151 vs 8,679,359), xml (446,564 vs
      452,941) and lcet10.txt (104,564 vs 121,336) from losses to wins;
      remaining B=5 losses: obj1, progp, dickens, ooffice, samba.  B=10
      34/42 (81.0%, 56.66 vs 56.69 MB) vs 33/42 before: nci is a B=10
      win via cmfast2 (10.77 MB/s); reymont (8.32), webster (5.08) and
      xml (5.70) stay below 10 MB/s, so the brief's B=10 goal is met
      only on nci.  B=50 31/42 (73.8%, 58.28 vs 58.34 MB) and B=200
      13/42 (31.0%, 69.13 vs 69.33 MB) vs 27/42 and 11/42 before;
      B=600 0/42 (Echo serves 21/42, zstd 0/42).  B5 overall remains NOT MET (197/294 = 67.0% vs the
      90% gate; needs the selector tokens landed and a >=600 MB/s tier).
      Aurora4 2026-12-24 (lab /home/timmy/tmpbuild/echo31, SPEC 77):
      SHIPPED opt-in profile 45 (`aurora4`, variant 1 of aurora3.c;
      profile 42 is aurora3f from SPEC 78, profile 43 is cmfast2 from
      SPEC 76, profile 44 reserved for ECHO-33).  Closes the B=5/10/50 aurora3 ratio gaps on 8 of the 11
      losing files (obj1, progp, dickens, reymont, mr, ooffice, nci,
      webster); xml, samba and mozilla remain losses.  Official replay
      (merged LTO binary = master bbe00ad8 + aurora4 as profile 44, 21
      profiles incl. cmfast2, aurora3f and aurora4; final PR binary adds
      master f34d3655 elza decode speedups and renumbers aurora4 44 ->
      45, target sizes re-verified unchanged): 215/294 = 73.1% (B=1 41/42, B=2 41/42,
      B=5 41/42, B=10 40/42, B=50 38/42, B=200 14/42, B=600
      0/42); gate met (B=5 >=40/42, B=10 >=40/42, B=50 >=35/42),
      all 8 target files decode >=58.93 MB/s; encode 1.5-2.4x
      aurora3 on most files, ~12x webster and ~40x nci (absolute 163 s
      and 121 s); profile 41 streams byte-identical; final merged LTO
      binary 1,212,956 B (103,468 B below zstd).  B5 overall remains NOT MET (needs the selector
      tokens landed and a >=600 MB/s tier).
- [x] B0. Research infrastructure: core-pinned reproducible benchmark
      matrix, thermal logging, Tear PTB1 block-independence and structured
      corruption properties, and an experiment ledger entry for every
      prototype.  Gate: `make tear-test` extended without exceeding its
      normal timeout, and every new codec has an automated roundtrip and
      corruption case.  ACHIEVED (SPEC 50; re-verified 2026-12-23, SPEC
      68/75): `bench/bench_matrix.py` + `bench/bench_monitor.py` landed;
      Tear extended to 18 tests (18 pass, 0 fail, 2,555 expect calls,
      18.63 s in the SPEC 75 final LTO run; 70.90 s LTO / 58.48 s
      non-LTO in SPEC 50; PTB1 block independence, structured ESP/2
      corruption, stateful session model, every-codec roundtrip/corruption);
      new codecs/profiles have automated roundtrip + corruption cases
      (neural, prism, fwdelta, elza64, aurora/aurora:fast, zf5/zf5blk in
      tests/test.py, tests/prism_test.py and Tear).

### Parked (B2 achieved; B3 closed negative)

- [x] B2. Prism: reversible structured-data transforms (JSON/JSONL, CSV,
      SQL, logs, telemetry).  Gate: >= 30% smaller than Echo `auto` on at
      least two structured files, or >= 5x smaller than zstd -19 on one,
      with exact roundtrip and a decode cost no worse than the backend.
      ACHIEVED 2026-12-22 (SPEC 53, profile 35 `prism`): tele2 48,673 ->
      33,718 B (-30.73%) and numeric.bin 71,738 -> 46,912 B (-34.61%)
      vs old auto (gate met on two files); json -23.82%, logs -23.06%,
      csv -8.08%, telemetry -7.90%; exact roundtrip; prism decode is
      1.8-12.2x faster than old auto decode and the inverse transform
      adds 7-103 ms over the NCI_SG backend.  The 5x-vs-zstd-19
      alternative is out of reach (zstd -19 is 1.8-3.5x above the
      per-column entropy floor).  Auto runs a bounded record_like()-gated
      trial with strict-< admission; old streams unchanged.
- [ ] B3. Crystal: semi-static / two-pass CM or PPM + rANS.  Gate:
      <= 2,150,000 B on 8 MB enwik8 (within 3% of PPM) at >= 5 MB/s
      single-thread decode, exact roundtrip.
      Measured 2026-12-22 (lab /home/timmy/tmpbuild/crystal, SPEC 56):
      NOT MET.  Adaptive PPM meets size (crystal4 8 MB 2,111,284 B,
      exact roundtrip) but decodes at 1.42 MB/s CPU (1216 cycles/byte,
      575 inst/byte, 7.3 branch mispredicts/byte, 10.2 L2 refills/byte;
      shipped ppmv2 0.93 MB/s CPU and 7z PPMd order 6 1.37 MB/s on the
      same box).  Every semi-static model source fails size: transmitted
      pruned model T>=16 residual 1,962,372 B + ~790 KB symbol sets;
      prefix P=1M total 2,588,669 B; cumulative prevblock 64K blocks
      2,298,294 B.  Static rANS with a free oracle model decodes at
      2.82 MB/s under load (~45 Ir/byte, est. 7.5-10 MB/s idle) but has
      no model source within the size budget.  Reopen only with a
      <50 KB model seed or a ~350 cycles/byte adaptive decoder.
      Reopen measured 2026-12-23 (lab /home/timmy/tmpbuild/crystal/
      bwtlab, SPEC 59): NOT MET.  Word replacing transform (WRT v3
      casefold, 16,384-word dictionary) + xz -9e lc=4,pb=0 = 2,186,916 B
      (36,916 B over); sorting the dictionary lexicographically +
      front-coding saves 26 KB on the dictionary but costs 6.8 KB on
      the stream (2,175,908 B with an empty seed).  A general-English
      word seed built from /usr/share/doc + /usr/share/man (391,757
      words, not enwik8; 20K words = 40,236 B elza-compressed, <50 KB)
      covers 4,836/16,384 dictionary entries (72.9% of occurrences) and
      brings the best payload to 2,167,208 B (17,208 B over; dict elza
      33,212 B + stream xz 2,132,240 B = 2,165,452 B).  Brotli q11
      lgwin=24 2,180,876 B; xz lc/pb sweep lc=4,pb=0 best; length-first
      codes 2,168,252 B; WRT v4 split case 2,192,816-2,211,632 B; v5
      bigrams 2,237,876 B.  xz decode meets speed (0.40 s CPU on the
      5.30 MB payload = 21 MB/s original, exact roundtrip) but Echo has
      no xz/LZMA decoder; elza on the WRT payload is 2,290,307 B
      (elzaf:8192, N=4096 payload) and ~100+ KB behind xz.  Word-level
      adaptive model entropy estimate ~2.1-2.2 MB (borderline, not
      implemented).  Reopen only with an LZMA-class decoder in Echo, a
      <50 KB seed covering ~10K+ dictionary entries (e.g., affix model),
      or a word-level adaptive coder proven under 2.15 MB at >= 5 MB/s.
## Achieved

- [x] Streaming header overhead: opt-in v5 session header (`senc3`/`sdec3`,
  `senc2 ... chdr5`/`v5`, `echo_session_enc_set_v5`, bench `--chdr 3`,
  SPEC 74).  Gate: 64 B stream within +10% of zstd -19 stream (or
  smaller), 256 B <= zstd -19 stream, no regression at 1 KiB-1 MiB,
  first-byte/init/VmHWM not worse than SPEC 67, exact roundtrip, old
  streams byte-identical.  ACHIEVED 2026-12-23 (harness, four-class mean,
  1000 messages, non-LTO build, load 7.5-10.5): 64 B x 1000 0.200 vs
  zstd -19 stream 0.191 (+4.8%, was +52%), 256 B x 1000 0.157 vs 0.173
  (-9.0%, was +6%), 1 KiB x 1000 0.143 vs 0.167 (-14.2%, was -11%);
  64 KiB x 20 and 1 MiB x 2 (logs/json) save 113 B / 5 B vs chdr4
  (no regression).  Header 1.005/1.010/2.008 B/msg at 64 B/256 B/1 KiB
  (was 6.872/7.874/8.37); first-byte 4.7-14.4 ms (64 B x 1000),
  1.67-7.98 ms at 64/256 B x 100, init 0.027-0.079 ms, VmHWM
  2,276-4,352 KiB (not worse).  Old v2/v3/v4 streams byte-identical
  (72 comparisons) and decode; old sdec2 rejects v5 with ECHO_ERR_MAGIC.
  Remaining per-class gap: telemetry payload alone is 0.078 vs zstd -19
  stream 0.066 at 64 B (model gap, not header).
- [x] Streaming 64 B gap: opt-in profile 55 `fastrec` (FAST model set +
  record contexts: NCI column context on M_SPARSE, field-aligned
  previous-line context on M_IND, column-class mixer/APM contexts,
  8,192-entry sparse cap) and v6 full-profile session preamble
  (`0xE7 | profile(8) | flags(8)`, override `0xE8`; `senc3 64 fastrec`,
  SPEC 92).  Gate: 64 B x 1000 four-class mean <= zstd -19 stream (or
  within noise), 256 B-1 MiB not regressed, first-byte/init/VmHWM not
  worse, exact roundtrip, old v2/v3/v4 streams byte-identical.
  ACHIEVED 2026-12-25 (harness, four-class mean, 1000 messages, non-LTO
  build, load 1.5-3.7): 64 B x 1000 0.186 vs zstd -19 stream 0.191
  (-2.4%; echo-fast v5 0.200 = +4.8%), 256 B 0.1477 vs 0.1731 (-14.7%),
  1 KiB 0.1353 vs 0.1669 (-18.9%), 64 KiB x 20 681,852 vs 871,129 B
  (-21.7%), 1 MiB x 2 1,081,130 vs 1,382,628 B (-21.8%).  Per-class 64 B
  vs zstd: logs -8.0%, telemetry +27.4% (was +42.2%), json -22.1%,
  text +1.3%.  VmHWM not worse (64 B 4,352/2,628/3,348/5,368 KiB vs
  fast 4,824/2,792/3,640/6,200), init 0.003-0.052 ms, 64 B first-byte
  0.89/0.71/0.89/1.08 ms vs fast 1.33/0.67/0.83/0.97 ms.  Old
  v2/v3/v4/v5 streams byte-identical (128 harness comparisons); old
  decoders reject 0xE7/0xE8 with ECHO_ERR_MAGIC.
- [x] B1. Aurora: a Brotli-class LZ77 + context-modeled static
      Huffman/rANS codec.  Gate: <= 2,400,000 B on the 8 MB enwik8 slice at
      >= 100 MB/s single-thread decode, and <= zstd -19 on `text.txt` at
      >= 150 MB/s, exact roundtrip.  Reference: Brotli q11 2,288,519 B at
      81 MB/s; zstd -19 2,365,824 B at ~94 MB/s; Echo elza 2,363,346 B at
      23.5 MB/s.  SHIPPED 2026-12-23 (SPEC 61, codec id 5 `aurora[:KB]`):
      8 MB enwik8 2,368,945 B (<= 2,400,000 by 31,055 B, +0.13% vs zstd
      -19) at 11.96 Ir/byte (100.3M Ir/decode), 105.4 MB/s median in-process
      CPU decode (range 91.7-108.4) on the shared Pi under load ~15; text.txt
      43,936 B (<= 44,173 by 237 B) at 228-261 MB/s decode; exact roundtrip,
      make test and Tear pass.  auto runs a bounded strict-< trial in the
      high-entropy path only (wins on long-period data, loses to CM/PPM on
      compressible files).  Encode-speed follow-up (SPEC 65): `aurora:fast`
      8 MB enwik8 2,380,221 B (+0.48%) at 44.3 s wall median (<=77 s gate)
      / 33.28 s CPU median (2.35x vs default 78.28 s CPU on the same box),
      decode 110.97 MB/s median CPU unchanged; default `aurora` byte-identical.
      Follow-up Aurora3 (SPEC 73/75, opt-in profile 41 `aurora3` / codec 8
      `aurora3blk`): SPEC 75 official B=50 replay 27/42 wins (baseline
      7/42; 31/42 at idle-box speeds for four noisy small files), all 42
      files measured (42/42 ok, 33.49-305.88 MB/s CPU decode, median
      89.49), enwik8_8m 2,358,898 B (-0.28% vs zstd B=50) at 88.80 MB/s;
      encode slower than `aurora:fast` (25.0-27.2 s vs 12.83 s enwik8;
      small files much slower), so the encode gate is not met; existing
      codec 5 streams byte-identical.
- [x] B4. Helix: v5 block container with independently decodable sub-blocks
      and a shared dictionary/model seed (SPEC 52, 2026-12-22).  Shipped as
      opt-in `helix:KB[:zf4|elza|cm[:DICT_KB[:z]]]` (profile 22, container
      version 5; v1/v2 and zfblk v1 untouched).  Gate met by the ZF4 fast
      tier: 8 MB enwik8 `helix:1024` 3,207,629 B = +0.343% vs single-stream
      zfast (3,196,672 B), 4T critical-path decode scaling 4.33x (1T CPU
      0.0637 s, 4T max thread 0.0147 s; 5.26x vs single-stream zfast CPU),
      old streams decode, streaming header+manifest 84 B with the first
      sub-block independently decodable.  elza and CM shared-dictionary
      paths are implemented and measured but miss the <=1% size gate
      (+4.0% elza 2 MB blocks with 64 KB ZF4 dict; +5.5% CM 2 MB blocks);
      evidence in SPEC 52.
- [x] B6. Neural mixer: a tiny quantized MLP or nonlinear SSE stage.
      Gate: >= 3% ratio at <= 10% decode cost on text + enwik8; otherwise
      record the negative result and close the direction.  ACHIEVED
      (2026-12-22) by a nonlinear SSE stage, not an MLP: opt-in profile
      34 `neural` (SPEC 51) re-keys APM2 to partial-byte tree node x
      previous-byte high nibble (4096 rows, rate 10, blend 2/4) and
      rebalances APM1 to 2/4.  text.txt 40,511 B vs 41,978 (-3.49%),
      enwik8 8 MB 2,301,467 vs 2,382,213 (-3.39%), enwik8 1 MB -3.19%;
      decode Ir +0.01% (2,208,533,065 vs 2,208,304,679).  MLP/feature
      expansion rejected with numbers in SPEC 51.
- [x] A5. Thermal/frequency/throttle monitoring around benchmarks:
      `bench/bench_monitor.py` shipped and verified on the Pi 4B
      (32.6 C, 1800 MHz, no throttle flags).

## Not achieved yet (achievable, keep going)

- [x] A1. WALL (2026-12-22, ACHIEVED, SPEC 57).  Decode-speed reopen:
      the elza decoder is rewritten byte-identically (src/elza.c) and a
      new 64-bit range-coder / 2-bit speculative-tree variant ships as
      block codec 4 (`elza64`).  Byte-identical rewrite: -10% Ir, -50%
      mispredicts, +18-26% CPU-time on the gate files, streams
      byte-identical.  `elza64`: text.txt 42,896 vs 42,889 (+7 B,
      +0.016%), enwik256k 79,836 vs 79,829 (+7 B, +0.009%); -15.5% Ir,
      -65% mispredicts; interleaved CPU-time +25.7% enwik256k and
      +21.1% text.txt (min +26.3% / +22.1%) vs baseline - the >= 20%
      decode gate at <= 1% size loss, shipped.  (Wall was measured
      under load 12-38; CPU-time is the arbiter, SPEC 57.)  The 2026-12-15
      sectioned rANS prototype remains rejected at +7.1% size.
- [ ] A2. WALL (2026-12-15, measured, independent subagent lab
      /home/timmy/tmpbuild/zf3; 2026-12-22 reopen closed negative,
      SPEC 57).  Fast-tier decode, ACHIEVED only if a zfast decode
      speedup of >= 10% wall at equal size ships.  Baseline (best of 20,
      median of 5): text 314.8 MB/s at 51,347 B, csv 99.7 at 332,119,
      binary 119.1 at 147,849.  Profile: zfast decode is 6.6 (text) /
      28.0 (csv) / 16.9 (binary) Ir/byte, spread over symbols 40-55%,
      literals 16-45%, copy 13-28%; renorm is rare.  New ideas tried
      2026-12-22, all rejected: 16-bit rANS renorm (sizes equal, Ir
      +2-4%, mispredicts -5-8%); 2-literal loop unroll (Ir neutral/+1%,
      mispredicts -3-5%); branchless zstd-style bit readers (mispredicts
      -41..-53% but Ir +30-40%, CPU-time -4..-16%); 4-literal
      zstd-style literal reader (CPU-time -4.4% text, -7.5% csv, +9.7%
      binary).  Earlier: paired Huffman literal table (text -5.0%, csv
      -8.7%, binary -12.6%, slower), rejected.  Twelve restructurings
      are already in the ledger.  The only faster decoder in the tree is
      ZF4, which changes the format and grows size (17-204 B); it
      already ships as the opt-in zf4 profile.
- [ ] A3. WALL (2026-12-15, measured).  CM decode speed, ACHIEVED only
      if a CM decode speedup of >= 10% at <= 1% size ships.  The
      branchless range step gave ~1% (reverted).  Fresh profile: 3.25B Ir
      for text encode+decode, decode_byte 32.1%, push_byte 8.7%, no line
      above ~7% of the run.  The boundary result stands at 2.55x at
      +0.57% with 16 MB blocks and 4 threads.

## Not achievable in this environment (do not retry without new means)

- [x] A4. x86-64 validation. ACHIEVED 2026-12-15 (functional): the host
      has qemu-x86_64 (binfmt enabled), the x86-64 cross libc, and
      gcc-x86-64-linux-gnu installed.  Cross-built in a worktree
      (/home/timmy/tmpbuild/echo_x86, `make CC=x86_64-linux-gnu-gcc
      CFLAGS="-O2 -std=c11 -Isrc"`) and run under
      `qemu-x86_64 -L /usr/x86_64-linux-gnu`: codertest 400,000 cases 0
      failures, prototest, bcjtest, ppmtest 0 failures, sessiontest
      passed, tests/test.py all passed.  The CLI roundtrip on text.txt
      is exactly the ARM size (41,978 B), so the stream is
      architecture-independent.  Speed cannot be validated under
      emulation - correctness only.
- [x] A6. A 10x advantage over zstd in at least one dimension on a
      representative workload. ACHIEVED 2026-12-22 (measured, shipped
      code; no codec change needed). Achieved only when a >= 10x factor
      is measured on a workload that is not contrived. The claim is
      scoped to the class: regular-interval binary timestamps/counters
      (columnar time-series, binary log/index columns) and fixed-size
      binary telemetry records, including the jittered/gapped and
      sensor-bearing variants (10.0x-37.3x; the 1%-gap pure timestamp
      column ts32_gaps1 is 72.0x), with the pure-ramp rows noted as the
      upper bound (i16_ramp 6,558x, ts32_1hz 5,183x). Echo auto's
      numeric lane detection (lanes=2/4) and stride transpose + MAX CM
      reach the entropy floor on fixed-width low-entropy fields while
      zstd 1.5.7 -22 stays 2-8x above raw. 22 workloads measured at
      10.0x-6,558x, roundtrip verified (1 MiB files, zstd -22 vs echo
      auto; full table in docs/HUNT.md twentieth/twenty-first hunts).
      Timestamps/counters: ts32_1hz 212,500/41 = 5,183x; ts32_gaps
      267,179/14,146 = 18.9x; ts32_gaps1 266,378/3,701 = 72.0x;
      ts32_gaps10 267,723/25,040 = 10.7x; ts32_drift 266,298/9,331 =
      28.5x; ts32_ms 466,403/3,653 = 127.7x; ts32_ms_jit1
      769,141/64,732 = 11.9x; ts32_ms_jit05 759,578/61,075 = 12.4x;
      ts32_10hz_ms 464,139/632 = 734x; ts32_100hz_ms 123,350/154 =
      801x; ts32_1khz_us 560,614/3,648 = 153.7x; ts64_1hz 450,041/6,705
      = 67.1x; i16_ramp 131,169/20 = 6,558x; i32_ramp100 465,519/636 =
      732x; f32_linear 108,693/3,769 = 28.8x. Fixed-size telemetry
      records: tsrec8 156,997/52 = 3,019x; tsrec8_gaps 267,177/7,163 =
      37.3x; tsrec8_sensors 329,845/32,825 = 10.0x;
      tsrec8_sensors_slow 223,063/8,261 = 27.0x; tsrec8_ts_temp_status
      233,834/18,529 = 12.6x; telemetry_frame16 142,098/14,192 = 10.0x;
      sensor_frame12 124,254/11,191 = 11.1x. Generator:
      bench/gen_hunt.py; commands in docs/HUNT.md. Caveat: class-
      specific - these are low-entropy fixed-width fields where zstd is
      far above entropy (the Bound is not violated); high-entropy
      fields or non-ramp float columns dilute the factor below 10x
      (telemetry_col 6.3x, logrec16 8.0x, tsrec16_6sensors 9.2x,
      tsrec8_sensors_gaps 8.3x, ts64_gaps 6.1x; f32_sine 1.75x,
      f32_walk 1.43x, f32_grid 1.64x, f64_sine 1.28x; f32_linear 28.8x
      and f64_linear 7.8x are linear ramps). Negative classes
      (float32/float64 arrays, 2D grids, PCM audio, point clouds,
      bit-packed ADC) and error resilience (session FEC/resync) are
      recorded with numbers in docs/HUNT.md (twenty-second/twenty-third
      hunts): no 10x there. Design note for a fixed-width 32/64-bit
      delta profile (extends the win to 64-bit/jittered columns) is in
      docs/HUNT.md.

## Measured, not adopted (recorded, not completion)

- PPM rescale threshold 1024: -0.04..-0.06%, speed neutral.
- PPM order 9 at the 16-128 MiB tier: -0.23% at 100 MB, -12% decode.
- SSE stage on the PPM symbol decision: not applicable (multi-symbol
  interval; the escape APM is the binary stage).
- PPM escape-APM blend (100 MB enwik8): 4 (shipped) 22,670,476;
  3 = 22,650,769 (-0.087%); 2 = 22,703,741 (+0.147%).  Blend 3 is the
  optimum but a 0.087% win does not justify a new profile id (it would
  change profile 32's streams).
- Third APM stage in the text CM keyed on order-2 bytes (lab
  sub_txtsse): text.txt 41,716 (-0.62%), json -1.08%, logs -0.99%,
  enwik8 12 MiB slice -1.41% (aggregate -1.37%) but decode +15% on
  text.txt (+9.8% on the slice) - over the 10% speed gate, and every
  cheaper variant drops below 0.5% gain.  Not adopted as-is.
