# Experiments

The protocol, then the running log. The authoritative ledger for every
integrated or rejected idea is [SPEC.md](SPEC.md); this file records the
working method and the experiments that are not yet (or never will be)
SPEC items.

## Protocol

Every claim must survive:

1. exact compressed size on more than one corpus, never one file;
2. CPU arbitrated by Ir (cachegrind) and wall time on the shipped
   binary; memory by VmHWM, not estimates;
3. a zstd comparison at an equivalent setting;
4. correctness: roundtrip, `make test`, and valgrind/UBSAN for new
   parsing or decoding code (ASAN does not run on this host);
5. the command that produced the number;
6. losses stated, not hidden in an aggregate.

Hardware: Raspberry Pi 4B (Cortex-A72, 4 cores, 8 GB), Linux aarch64,
gcc with `-O3 -mcpu=native`.  Wrap long runs in
`bench/bench_monitor.py` so throttling, frequency capping or
under-voltage cannot silently distort a number. Elza micro-experiments run in
`/home/timmy/tmpbuild/elza2` with a single-threaded harness (`elzabench`)
that prints exact encoded size, encode time and decode time.

## 2026-12-14: elza parse experiments

Baseline: 2 DP passes, lc=5, pb=1, depth 512, nice 273.

| experiment | enwik 256 KB | enwik 1 MB | text 400 KB | book1 | verdict |
|---|---|---|---|---|---|
| baseline (2 passes) | 79,887 | 306,817 | 42,928 | 264,840 | - |
| short rep (len-1 rep0) | 79,899 | 306,797 | 42,995 | 264,772 | rejected, net worse |
| full length sampling | 79,887 | 306,815 | 42,924 | 264,838 | rejected, no gain |
| frontier width 16 | 79,888 | 306,792 | 42,922 | 264,841 | rejected, noise |
| lp=1, lc=5 | 80,358 | - | 43,390 | - | rejected, worse |
| lp=1, lc=4 | 80,179 | - | 43,154 | 265,224 | rejected, worse |
| 4 passes | 79,737 | 305,789 | 42,859 | 264,227 | kept as a knob |
| 6 passes | 79,714 | 305,632 | 42,827 | 264,029 | kept as a knob |
| 8 passes, best-of | 79,685 | 305,596 | 42,797 | 263,877 | integrated |
| 4 passes, damped prices | 79,820 | - | 42,880 | - | rejected, slower convergence |

Best-of retention is integrated (the dry encode each pass gives the
exact final size, so the smallest parse is kept). The pass count is a
runtime knob, `elzai:KB:N` / `elzaf:KB:N`; the defaults stay 2/1
because encode time scales with N.

## 2026-12-14: elza decode, branchless range step

dec_bit branched on `code < bound`. Replacing it with cmov arithmetic
keeps the stream identical and moves wall time a lot: 1 MB enwik8
26.1 -> 31.4 MB/s (+20%), text.txt 69.7 -> 76.7, mozilla 256 KB
18.2 -> 26.9 (+47%), book1 23.3 -> 27.5, dickens 512 KB 25.7 -> 30.2,
alice29 24.9 -> 29.7 (best of 20 decodes each). Ir for one
encode+decode: 5,930.9M -> 5,933.1M (+0.04%), so the win is branch
mispredicts, not fewer instructions. The same change in the encoder
measured no change, so the encoder keeps its branch. Integrated
(SPEC 35).

A peeled `if` renormalisation instead of the `while` loop measured
another ~4% with the old branchy step. It relies on the probability
range staying within bounds where one shift always suffices; the code
does not enforce that invariant, so a provably equivalent peeled form
(if, then while) was measured instead: within noise on the branchless
build (1 MB enwik8 29.0 vs 28.9 MB/s, mozilla 24.7 vs 25.5). The
`while` stays.

The same branchless change in `ppm_dec_bit_f` (ppm_lite) was slower
(1.12 -> 1.09 MB/s on 8 MB enwik8), so PPM keeps its branch. Rejected.

## 2026-12-14: token penalty in the elza DP, inconclusive

Adding a constant penalty (1/16 bit units) to every match/rep DP edge,
to see whether the parse trades ratio for fewer tokens (faster decode):
at penalty 32, 1 MB enwik8 306,817 -> 306,556 (-0.09%) and text.txt
42,928 -> 42,853, but at 48 book1 264,840 -> 265,018 (+0.07%) and the
decode speed did not move beyond noise. The penalty sometimes makes the
file *smaller*, which says the static price model is biased (it
underprices matches), not that the penalty is a good knob. Not
integrated; a better price model is the real fix.

Reproduce:

```sh
cd /home/timmy/tmpbuild/elza2
gcc -O3 -mcpu=native -funroll-loops -std=c11 -DELZA_DP_ITERS=8 \
    -I/home/timmy/echo/src -o elzabench elzabench.c /home/timmy/echo/src/elza.c -lm
./elzabench enwik1m
```

## 2026-12-14: literature survey

A survey of LZ+CM improvements (LZMA variants, Brotli, zstd, LZHAM,
LZFSE, BWT/CM family, preprocessing, neural coders) found no cheap model
win. The LZMA model has barely changed since 2001; the documented gains
since then are match finders, encoder speed, decoder implementation
(+20-60% on ARM64 in 7-Zip's own history) and filters. That shapes the
roadmap: decode-side engineering and parse quality, not a new model.

## 2026-12-14: arithmetic probability update, rejected

Replacing the `g_nxt` lookup with the exact arithmetic form of the same
update (no load, a select, a shift and an add) measured slower on the
branchless decoder: 1 MB enwik8 28.7 -> 24.2 MB/s, mozilla 26.0 ->
16.3, text 77.4 -> 63.9. The table load is cheaper than the dependent
ALU chain on this core. Rejected.

All decode-lab numbers come from A/B builds in /home/timmy/tmpbuild/elza2
(`decbench.c`/`elzabench.c`, best of 20 decodes); the stream size is
printed by the same harness and is identical between A/B variants.

## 2026-12-14: multi-state (K-best) elza DP, not integrated

Implemented in the lab (`tmpbuild/elza2/elza_k.c`): each position keeps the
K cheapest distinct (rep[4], state) entries instead of one, with slot
records for backtracking.  K=1 reproduces the shipped stream exactly on
all test files, so the refactor is behaviour-preserving.

| config | 256 KB enwik8 | 1 MB enwik8 | text 400 KB | book1 | mozilla 256 KB |
|---|---|---|---|---|---|
| K=1, 2 passes (shipped) | 79,829 | 306,479 | 42,889 | 264,684 | 113,742 |
| K=2, 2 passes | 79,744 | 306,137 | 42,829 | 264,637 | 113,608 |
| K=4, 2 passes | 79,719 | 305,970 | 42,797 | 264,598 | 113,497 |
| K=1, 4 passes | 79,659 | 305,398 | 42,810 | 264,241 | - |
| K=2, 4 passes | 79,586 | - | 42,740 | 264,210 | - |

K gives a real but small gain (0.1-0.2% at 2 passes) and composes with
passes, but it loses to one extra pass at equal encode time on most
files and it costs K x the backpointer records (K=2: +6 MiB per 1 MB
block, +48 MiB per 8 MB block), which would cut CLI worker parallelism.
The pass knob is memory-free, so K is not integrated.  The design lives
in the subagent report for a future offline max-ratio profile.

## 2026-12-14: shallower early DP passes, promising but not integrated

The match finder is 64% of elza encode Ir (cachegrind: find_frontier
3.80B of 5.94B for a 1 MB encode), and early DP passes only need
approximate prices.  Walking the chain at depth/4 for all but the last
two passes measured: 8 passes 256 KB enwik8 79,625 -> 79,630 B and
text.txt 42,749 -> 42,744 (size neutral) at +15..40% encode wall
(0.07 -> 0.09..0.10 MB/s; depth/8 slightly faster still).  4 passes:
79,659 -> 79,662 and 42,810 -> 42,804 at 0.11 -> 0.14 MB/s.  The
default 2-pass setting is unaffected (no early pass).  Not integrated:
the size is neutral and the timing gain is modest and noisy; it is a
candidate for the `elzai:KB:N` high-pass path if more files confirm it.

## 2026-12-14: min match length 2, no-op

Allowing normal (non-rep) matches of length 2 (LZMA allows them) changed
nothing on the gate files: 256 KB enwik8 79,829 (identical), text.txt
42,889 -> 42,887, book1 264,684 (identical). The DP already finds too few
worthwhile 2-byte matches to matter. Keeping the min length at 3.

## 2026-12-15: PPM v2 (the big one)

Lab `tmpbuild/ppm2` (ppmbench links ppm_lite.c + echo.c; the CLI is the
shipped check).  Baseline: 8 MB enwik8 2,115,600 B payload at 1.17 MB/s
encode, 1.32 MB/s decode.

| change | 8 MB enwik8 | verdict |
|---|---|---|
| update exclusion (only contexts >= coding order learn) | 2,086,448 (-1.38%), decode 1.98 MB/s | integrated |
| order 7 | -0.06% at 8 MB, +0.9% alice29, +1.6% dickens | only above 16 MiB |
| order 8 | 22,713,402 on 100 MB (order 7: 22,827,068) | integrated |
| table 2^21 + pool 32 MB | 23,116,617 on 100 MB (2^20/8 MB: 23,907,709) | integrated above 16 MiB |
| h22 p32 | 23,067,709 (-0.21% for +32 MB) | rejected |
| h21 p64 | 23,112,557 (pool saturated) | rejected |
| h22 p16 | 23,432,844 (bigger table alone hurts) | rejected |
| second SSE stage (nsym context) | 2,082,691, text -1.37%, json -2.44% | integrated |
| rescale threshold 1024 vs 4096 | -0.04..-0.06% | measured, not adopted |
| PPM-D escape mode (dead mode wired) | +0.44% | rejected |
| maturity gates (skip immature context) | worse at 2..6 | rejected |
| match model | +8.0% | rejected |

100 MB enwik8 auto: 24,283,695 -> 22,670,476 B (-6.64%), roundtrip
exact, -10.3% vs zstd -22.

## 2026-12-15: the osdb desync (PPM 256-symbol overflow)

The Silesia A/B showed osdb failing to roundtrip. The old binary failed
against itself, so it was an old bug. How it was found, in order:

1. bisect by input size: fails from 256 KB, first bad output byte 163647;
2. decision trace (order, total, escape count, found flag per coded
   context): first decision mismatch at byte 163646 - the same context
   had total 297 on the encoder and 1615 on the decoder;
3. checkpoint hash of the whole model every 512 bytes: first differing
   checkpoint at 163840;
4. table dump: the context was identical in both models, so the model
   itself was inconsistent, not desynced: its stored total (meta) did
   not match the sum of its symbol counts;
5. invariant check in the update path (meta total == sum of counts):
   aborted at byte 133274 on a context with nsym 0, class 7, total 1318.

Root cause: nsym lived in 8 bits of meta. A context can hold all 256
symbols; the 256th add wrapped nsym to 0 and carried into the class
field. The next update treated the context as empty, leaked its pool
block and refilled it while keeping the old total. The encoder sums the
counts, the decoder's fast path trusts meta, so they desync silently.

Fix: meta = total:16 | nsym:9 | cls:7. Profile 29 and long payloads are
byte-identical; osdb roundtrips (2,482,523 B under ppmv2). Lesson: the
encoder/decoder fast-path asymmetry turns any model inconsistency into a
silent corruption, so the invariant matters more than any single path.

## 2026-12-15: Silesia old-vs-new auto A/B

The final binary (`/tmp/echo_v3final`) against the pre-PPM-v2 binary on
every Silesia file, auto profile, with a decode check of every output:

| file | old | new | delta |
|---|---|---|---|
| dickens | 2,370,576 | 2,365,327 | -5,249 |
| osdb | 2,695,309 | 2,482,523 | -212,786 |
| reymont | 1,163,549 | 1,151,141 | -12,408 |
| webster | 7,157,693 | 6,938,834 | -218,859 |
| mozilla, mr, nci, ooffice, samba, sao, xml, x-ray | | | 0 (auto keeps another profile) |
| **total** | **47,835,444** | **47,386,142** | **-449,302 (-0.94%)** |

Every output decoded exactly.  No file regressed.

## 2026-12-15: PPM v2 at scale

| corpus | model | size |
|---|---|---|
| enwik8 8 MB | shipped PPM | 2,115,600 |
| enwik8 8 MB | v2, order 6, 2^20/8 MB | 2,082,691 |
| enwik8 100 MB | shipped PPM | 24,283,695 |
| enwik8 100 MB | v2, order 8, 2^21/32 MB | 23,116,617 |
| enwik8 100 MB | v2, order 10 | 22,627,564 |
| enwik9 prefix 200 MB | v1, 2^22/32 MB | 48,278,565 |
| enwik9 prefix 200 MB | v2, order 8, 2^22/128 MB | 46,034,935 |
| enwik9 1 GB | `long` (v1 PPM, order 6, 2^22/128 MB) | 202,611,221 |
| enwik9 1 GB | v2, order 8 | 189,791,468 |
| enwik9 1 GB | v2, order 10 | 186,371,536 (CLI 186,371,543, exact) |

Order 10 loses at 8 MB and wins from 100 MB up; the order and geometry
scale with the declared size.

## 2026-12-15: elza decode decision census (G1, in progress)

Instrumented the shipped decoder, 1 MB enwik8 (`elzai:1024`), counted
every binary decision by category:

| category | count / MB |
|---|---|
| distance direct (raw high bits) | 712,300 |
| distance slot tree (6/match) | 591,132 |
| length (choice + trees, approx) | ~640,000 |
| align tree (4/match) | 348,300 |
| literal tree, plain | 280,776 |
| literal tree, matched | 217,120 |
| is_match flags | 163,508 |
| rep flags / short bits | 101,271 |
| distance special bits | 44,889 |

About 3.1M decisions per MB, ~72.5M Ir decode. The trees (slot, align,
length, literal) are the bulk of the modeled decisions. Pairing two
tree bits cannot save the renormalisation between them (the second
interval bound is a function of the already-renormalised range), so the
only path to a large win is a different table-driven entropy backend,
which is the next thing to prototype. The census is the ceiling
estimate for any decision-reduction idea.

## 2026-12-15: elza lc=4 (G1 follow-up), rejected

Halving the literal context table (48 KB -> 24 KB at lc=4) to fit L1:
1 MB enwik8 306,479 -> 306,669 B (worse), text.txt 42,889 -> 42,748
(better), mozilla 113,742 -> 113,754.  Decode +2.1% / +0.9% / +6.6%
(best of 20).  Mixed size for a 2-7% decode gain, and lc is baked into
the stream format (a new block codec id would be needed).  Rejected.

## 2026-12-15: A1 sectioned-format feasibility (in progress)

Token dump of the final elza pass on 256 KB enwik8 (79,829 B total),
lab `/home/timmy/tmpbuild/elza_sec`:

| sequence symbol | static entropy |
|---|---|
| literal run length | 5,520 B |
| match length | 11,884 B |
| distance slot | 14,773 B |
| rep index | 112 B |
| raw extra distance bits (lower bound) | 30,483 B |
| **sequence side total** | **~62.8 KB (79%)** |

So sequences carry ~79% of the payload and the majority of the binary
decisions, and their static entropy is close to what the adaptive
binary model spends (distance 58.4% + length 14.3% + rep 1.3% + flags
3.4% = 77.4%). A table-driven sequence section (FSE/rANS on ll/ml/slot,
raw extra bits) is therefore the right prototype: it can plausibly cut
decode decisions by half at a small ratio cost. The literal section
stays on the arithmetic tree for now. Next: implement the two-section
prototype and measure decode wall and exact size against the gate.

Size check before building it (256 KB enwik8, per 256 KB):
order-0 static sections with all extra bits raw cost
5,520 (ll) + 11,884 (ml) + 14,773 (slot) + 112 (rep) + ~22,300 (direct)
+ ~10,900 (align) + ~1,400 (special) = ~66.9 KB, against 61.8 KB for the
current adaptive binary model: +6.4%. The gap is exactly the context the
binary model exploits (slot by length class, flags by state, ...), so a
sectioned design only passes the 1% gate with context-conditioned,
adaptively rebuilt tables - which costs decode work and shrinks the
speed win. The prototype must therefore include context tables, not
plain order-0 rANS, or it is a foregone failure.

## 2026-12-15: A1 sectioned prototype - speed gate reached, size gate open

Lab `/home/timmy/tmpbuild/elza_sec/secbench.c`: elza parse, sequences in
three static byte-rANS streams (literal-run length, match length,
rep-index-or-distance-slot) with raw extra bits, literals on the same
binary arithmetic tree as elza (no is_match flag - the sequence section
already says where literals go). Roundtrip exact on enwik256k and
text.txt.

| | elza | sectioned (order-0 tables) |
|---|---|---|
| 256 KB enwik8 size | 79,829 | 85,465 (+7.1%) |
| 256 KB enwik8 decode | 25.7 MB/s | **48.5-50.0 MB/s (1.9x)** |

Variant 2 (secbench_v2.c): keep the is_match flags and the literal tree
in the arithmetic section (elza's better-modeled part) and table-drive
only match length and distance slot.  Size 85,369 (vs 85,465) - the
flag cost exactly offsets removing the literal-run symbol - and decode
is unchanged at 50.0 MB/s (129.5 on text).  The lesson: static tables
have no context, and the ~7% gap is context, so it can only be closed
by adaptively rebuilt tables (LZHAM-style), not by moving symbols
between sections.

Variant 3 (secbench_ad.c): adaptively rebuilt tables - counts shared by
both sides, table rebuilt every SEG_K symbols, nothing transmitted.
SEG_K 2048: 88,413 B at 21.1 MB/s (size worse than static and speed
below elza - the 4096-slot decode-table rebuild costs 2 writes per
symbol).  SEG_K 16384: 100,398 B at 42.1 MB/s (fast again, but the
uniform initial table wastes probability mass for 16K symbols before it
adapts).  So adaptivity trades exactly the speed it needs: small
segments adapt but rebuild too often, large segments are fast but
stale.

So the decode speed gate (>= 20%) is reachable with a lot of margin,
but the order-0 sequence tables cost 7% and the gate needs <= 1%. The
gap is exactly the context the binary model has: slot conditioned on
length class, flags on state, and modeled align bits. Next: context-
conditioned tables (and their header cost) to close 7% -> 1%, then
re-measure both gates. Bugs found on the way (all fixed): a byte-width
symbol count, 8-bit symbol ids truncating order-8 symbols, and an
encoder/decoder table mismatch from re-normalising transmitted
frequencies (now rebuilt verbatim from the transmitted table).

## 2026-12-15: A3 CM decode profile (no >=10% lever found)

Lab `/home/timmy/tmpbuild/cm2` (echo.c -g, max profile, text.txt,
cachegrind): 3.25B Ir total for encode+decode; decode_byte 1.045B
(32.1%) and push_byte 282M (8.7%) are the decode.  Inside decode_byte
the cost is spread: stretch-table lookups 228M + 138M (11.2%), slot
table addressing 99M (3.1%), entry loads 41M + 45M, NEON mixer work
~362M (11.1% of the whole run).  No line is above ~7% of the run: the
model, not a hotspot, is the cost - the same conclusion as the recorded
frontier report.  The branchless range step gave ~1% here (reverted,
unlike elza's +22%), and model pruning is rejected (+8.1% binary).
>= 10% at <= 1% size has no measured path; the boundary result stands at
2.55x decode at +0.57% with 16 MB blocks and 4 threads.

## 2026-12-15: A2 fast-tier decode (independent subagent lab)

`/home/timmy/tmpbuild/zf3`.  Baseline best-of-20 (median of 5): text
314.8 MB/s at 51,347 B; csv 99.7 at 332,119; binary 119.1 at 147,849.
Profile: 6.6 / 28.0 / 16.9 Ir per byte for text / csv / binary, spread
across sequence symbols (40-55%), literals (16-45%) and match copy
(13-28%); renorm is rare.  New idea measured: a paired Huffman literal
table (2^11 entries, two literals per lookup when their codes fit,
decoder-only so the wire is identical) - text 322.8 -> 306.6 MB/s,
csv 100.2 -> 91.4, binary 118.5 -> 103.5: slower on all three (the wider
table thrashes L1 and lengthens the serial literal chain).  REJECTED.
No >= 10% equal-size win exists in the measured record; the only faster
decoder (ZF4) already ships as the opt-in zf4 profile at a size cost.

## Failed directions worth remembering

- CM literal coder inside elza: no gain, 2-4x slower (SPEC 19).
- Rank-coded distances: undecodable (SPEC 21).
- ROLZ parse: lower coverage (SPEC 22).
- Short rep with a static price: the price model cannot see the rep
  cache benefit; it would need a state-conditioned price.

## 2026-12-15: PPM top-tier order sweep (no-op - order is already maxed)

`PPM_MAXORDER` is 10 and the >= 128 MiB tier already runs order 10
(`PPM_V2_ORDER_HUGE`), so "higher tiers for 1 GB+" cannot mean a higher
order without changing the model's fixed arrays.  Measured on enwik8full
at the top-tier geometry (hb 22, pool 128 MB): order 10 = 23,218,626 B;
"order 11" and "order 12" produce byte-identical output because the
lab clamps at the same max (the 12 run was killed once this was clear).
The same geometry on 100 MB is worse than the shipped mid tier
(23,218,626 vs 22,670,476) - expected, the top tier is tuned for 1 GB,
where order 10 beats order 8 by 1.8% (186,371,536 vs 189,791,468,
recorded in ppm_lite.h).  The open top-tier variable is the pool size,
being swept now.

Pool sweep on the 200 MB enwik9 slice (order 10, hb 22): 64 MB =
128 MB = 256 MB = 47,787,825 B, byte-identical - the pool saturates
below 64 MB at 200 MB, so the shipped 128 MB pool is oversized there
(and the 256 MB run was 5% slower for nothing).  The decisive test is
the full 1 GB file, where the pool actually fills.  Result on enwik9
with the shipped code path (ppmv2, single stream, exact roundtrip):
pool 256 MB = 186,366,199 B vs 128 MB = 186,371,536 B, i.e. -5,337 B
(-0.003%) for +128 MB of memory.  No gain: the pool is saturated at
128 MB even on 1 GB, so the shipped geometry is confirmed optimal and
the top-tier variable is closed.

## 2026-12-15: auto BCJ default for executables (SHIPPED)

Routing audit: auto never tried the BCJ path, while `bin`/`bcj` beat it on
every ELF measured.  The `bcj` token already implemented the right
behaviour (detect, then MAX + filter), so auto now takes the same path by
default.  Gains -5 to -10% on all eight ELFs tried, never a loss;
non-executables byte-identical.  SPEC 42.

## 2026-12-15: auto uses BIN contexts on executables (SHIPPED)

After item 42 (auto BCJ default), auto still trailed `bin` on ELFs.  A
subagent lab (/home/timmy/tmpbuild/sub_binclosing) traced the gap to the
base profile: BIN differs from MAX only in M_RUN (2^10 table,
same-byte-run context), M_WORD (prev bytes + pos&1) and M_SPARSE
(prev[1],prev[3],prev[5]) contexts.  Switching auto to BIN on detected
executables gains another 1.2-1.9% on 13/13 ELFs (never loses) and is
byte-identical to `bin` on the ELFs tested; non-executables unchanged.
SPEC 43.

## 2026-12-15: PPM match model (REJECTED)

Every PPM construction passes use_match=0.  Enabling it for ppmv2 in a
worktree: text.txt 60,250 vs 52,473 (+14.8%), 100 MB enwik8 24,868,074
vs 22,670,476 (+9.7%), roundtrip exact.  The match model as wired hurts
the PPM escape structure; rejected.

## 2026-12-15: mid-tier hash bits 22 (REJECTED)

The 16-128 MiB tier uses order 8 / 2^21 / 32 MB pool.  Raising the table
to 2^22 in a worktree gives 22,681,115 B on 100 MB enwik8 vs 22,670,476:
+10,639 B (+0.047%) AND 32 MB more memory.  hb 21 stands.

## 2026-12-15: PPM escape-APM rate 4 (REJECTED)

PPM_APM_RATE is 5.  Rebuilding with 4 gives 22,736,802 B on 100 MB
enwik8 ppmv2 vs 22,670,476: +66,326 B (+0.29%).  Rate 5 stands.

## 2026-12-15: Silesia nci profile sweep (routing gap found)

corpora/silesia/nci, 33,553,445 B: zstd -22 1,664,988; echo auto
1,882,203; text 1,882,203 (auto picks text); long 1,854,790; ppmv2
2,266,055; elza 2,465,119; numeric 24,786,145; nci 1,614,070.  The
`nci` profile is 14.2% smaller than auto and 3.1% smaller than zstd -22,
but auto never picks it on this file.  Handed to the routing survey
(sub_routing) to find whether nci is a trial, pruned, or cut by the
bounded limit.  Also re-measured: ooffice auto 2,356,012 vs zstd best
point 2,595,311 - a 9.2% win, correcting the stale +5.6% loss line.

## 2026-12-15: auto NCI trial on record-like text (SHIPPED)

Routing survey (sub_routing lab): nci is the best single profile on
8/19 core files and auto never encoded it.  Gate record_like() +
bounded trial; 6 improved / 13 unchanged / 0 regressed.  Verified in the
repo: text.txt 41,748, telemetry 13,090, Silesia nci 1,614,070 (was
1,882,203, roundtrip checked), csv unchanged 161,662.  SPEC 44.

## 2026-12-15: bounded text trial on compressible binaries (SHIPPED)

kennedy.xls (Canterbury, 1 MB) was auto's worst Canterbury gap: auto
30,101 (= elza) while text/long give 27,504 (-8.6%).  Its printable
fraction is 17.6% - below random's 39.5% - so a content gate cannot
find it; the text CM simply models its binary structure better.  Gate
on compressibility (best < inlen/20) plus a bounded trial instead:
kennedy 27,504, sao and libcrypto.a unchanged, random unchanged.
SPEC 45.

## 2026-12-15: parallel decode scaling stalls at 1.5x (open lead)

bench/bench_parallel.c, 16 MB enwik8 slice, pturbo: encode 177.2 ->
350.3 (2 thr, 1.98x) -> 586.1 MB/s (4 thr, 3.3x); decode 760.8 ->
1166.0 (1.53x) -> 1147.3 MB/s (1.51x) - 4 threads no better than 2.
zstd in the same bench: encode 87.2 -> 147.7 -> 181.7, decode 327.5 ->
330.8 -> 358.1 (single-threaded decoder by design).  Encode scales
near-linearly but decode does not: fixing the decode path is the
strongest 10x-over-zstd candidate (zstd decode cannot use cores at all),
queued for a profiling subagent.

## 2026-12-15: Silesia big-file routing scan (no change)

auto vs nci vs long, exact bytes: mr 2,386,073 / 2,405,173 / 2,349,161
(long wins, 1.55%); mozilla 14,690,734 / 15,302,474 / 15,414,379 (auto
wins); webster 6,938,834 / 8,455,691 / 6,983,580 (auto wins).  Only mr
leaves anything to `long`, and long is an expensive trial (CM+PPM race),
so it is not worth adding to every auto run for one rare 1.5%.

## 2026-12-15: pturbo fair-share scheduling (SHIPPED)

sub_pardec lab.  Caller-idles-while-worker-drains defect fixed with a
fair-share quota.  +26% median where scheduling binds (8 blocks / 2
participants, 724 -> 909 MB/s); at 4 threads the 0.9 GB/s memory
bandwidth ceiling of this box caps decode regardless (no-pool pthread
decode scales identically 1.4-1.5x; memcpy probe saturates at 4
threads).  Encode reaches 3.3x because it runs far below the ceiling.
Wire format unchanged, all tests pass.  SPEC 46.

## 2026-12-15: tiny-message latency is capped ~2.1x (not a 10x dimension)

64-byte message, 200 runs each (ms per enc): raw 2.32 (process
startup floor), auto 2.37, fast 4.29, small 4.66, zstd -1 4.54.  The
scorecard's 1000 enc+dec round trips give echo 5,293 ms vs zstd
9,488 ms (1.8x).  Even an instantaneous echo codec could not beat
~9.5/4.6 = 2.1x because two execs per round trip dominate on this
host.  Latency is not a path to 10x.

## 2026-12-15: auto matches ppmv2 at 200 MB (no routing gap)

200 MB enwik9 slice: auto 45,656,407 (0.218) and ppmv2 45,656,407 -
byte-identical sizes.  The 221,026,428 auto figure recorded for 1 GB in
PERFORMANCE.md predates the PPM v2 integration and must not be cited;
a fresh 1 GB auto run is measuring the true number.

## 2026-12-15: size-gated NCI geometry (SHIPPED)

sub_nci2 lab.  Scale sweep on the 19-file survey (small band):
+0 1,516,093 / 28,916 KiB, +1 1,515,478 / 35,044, +2 1,514,958 / 44,792,
+4 1,513,987 / 102,392.  +1 is the knee; large files stay at +4
(unchanged).  Verified in the repo: text.txt RSS 34,728 KiB, Silesia nci
1,614,070.  SPEC 47.

## 2026-12-15: full Silesia re-measure after the auto improvements

echo auto vs zstd -22, exact bytes, all 12 files won (previously 9/12):
dickens 2,365,327/2,849,945; mozilla 14,690,734/15,071,672; mr
2,386,073/3,106,737; nci 1,614,070/1,664,988; ooffice
2,356,012/2,595,377; osdb 2,482,523/3,100,177; reymont
1,151,141/1,348,462; samba 3,720,755/3,894,675; sao 4,723,377/5,000,576;
webster 6,938,834/8,679,705; xml 444,659/453,209; x-ray
3,684,408/5,129,827.  Totals 46,557,913 vs 52,895,350 = -12.0%.
(Correction 2026-12-23, SPEC 68: the zstd numbers in this entry were
measured with `zstd -22` without `--ultra`, which clamps to level 19;
the true zstd --ultra -22 baseline is 52,369,178 B and nci is a loss.
See SPEC 68 for the fresh per-file numbers.)

## 2026-12-15: final scorecard after all changes

15 wins / 1 loss / 1 tie of 17.  The single loss is peak RSS at the size
profile: 34,668 vs 12,236 KiB (102,196 before the NCI2 size-gated
geometry; the base model still allocates its tables regardless of input
size, so a full win would need size-derived base geometry, a format-wide
change).  Parallel 4 threads: encode 436.9 vs 154.9 MB/s, decode
1005.4 vs 344.0 (zstd's decoder is single-threaded by design).

## 2026-12-15: 1 GB auto re-measure (stale figure corrected)

enwik9 auto: 186,371,543 B (ratio 0.186) in 6,673 s (0.15 MB/s) - exactly
the ppmv2 size, confirming auto already picks the PPM v2 encoding at
1 GB.  Decode verified byte-identical (1,144.8 s, 0.87 MB/s).  The 221,026,428 figure in SPEC/PERFORMANCE predates PPM v2 and
is superseded.

## 2026-12-15: PPM escape-APM blend sweep (not adopted)

100 MB enwik8, ppmv2: blend 4 (shipped) 22,670,476; blend 3 22,650,769
(-0.087%, best, exact roundtrip); blend 2 22,703,741 (+0.147%).  The
curve peaks at 3, but the win is too small to justify a new profile id.

## 2026-12-15: bounded bin trial in auto (REJECTED)

bin vs the current auto on binaries: obj2 70,826 vs 71,737 (-1.3%),
sao 4,720,715 vs 4,723,377 (-0.06%), bitstream.bin 156,482 vs 156,356
(auto wins), segments.bin 357,137 vs 163,476 (auto wins 2.2x).  One
more slow CM trial on every compressible binary for a 1.3% win on one
file is not worth it.

## 2026-12-16: third text-CM APM stage, order-2 keyed (NEAR MISS)

The text CM already has APM1 (prev byte x agreement x bit) and APM2
(match state x length x bit); an agreement-keyed third stage was
previously rejected.  New: APM3 keyed on the hashed order-2 pair x bit
(32,768 rows, 2.06 MiB), blend 2, rate 10.  Sizes: text.txt 41,978 ->
41,716 (-0.62%), english -0.12%, json -1.08%, logs -0.99%, enwik8 12 MiB
slice -1.41% (total -1.37%).  Decode: +15% on text.txt, +9.8% on the
slice - over the 10% gate; cheaper variants (10-bit hash, high bits only)
lose 0.2-0.4 points of the gain.  NOT ADOPTED as-is; would need profile
34 and ~80-150 lines of plumbing if the speed cost were ever accepted.

## 2026-12-16: ESP/2 v4 lean header (SHIPPED)

sub_sesshdr lab.  Per-message header was 8.75-9.97 B in v3; v4 removes
1-2 B (marker carries flags, profile/lanes implied when MAX/1).  The
coded payload is byte-identical across v2/v3/v4, so this is pure
framing.  64 B-message sessions shrink 25.8% vs v2; the 1 KB session
tax drops from +4.76% to +3.04% over the equivalent single stream.
Remaining tax is the model restart + reset, not framing.  SPEC 48.

## 2026-12-16: small-profile trial band (REJECTED)

small vs auto on text slices: 8 KiB 2,816 vs 2,834 (-18 B, 0.6%),
16 KiB 4,334 vs 4,318 (auto wins), 32 KiB 8,696 vs 8,387, 64 KiB
14,092 vs 13,700.  Only the 8 KiB point helps, by 0.6%; not worth
another auto trial.

## 2026-12-22: neural mixer / nonlinear SSE stage (SHIPPED as profile 34)

Gate: >= 3% ratio at <= 10% decode cost on text.txt + enwik8 8 MB.
The win is a nonlinear SSE stage, not an MLP: re-key APM2 to the
partial-byte tree node x previous-byte high nibble (4096 rows, rate 10,
blend 2/4) and rebalance APM1 to 2/4.  text.txt 40,506 payload vs
41,973 (-3.50%), enwik8 8 MB 2,301,467 vs 2,382,213 (-3.39%), enwik8
1 MB -3.19%; decode Ir +0.01% (2,208,533,065 vs 2,208,304,679).
Rejected with numbers on the same base: feature-expansion mixer inputs
(+42..+539 B text, +2,798..+5,417 B enwik8 1 MB), residual MLP H=2/4
fixed (+676/+906 B) and trained (+2,033/+3,594 B), logit blend
(+357 B), dynamic APM2 rate (+128..+144 B), third APM stage (+3..+278
B), APM2 rate 9/11 and blend 3/4, APM1 blend 4 / rate 10/12 / ctx
64-66.  Integrated as opt-in profile 34 `neural` (separate echonn.o,
compact container); existing profiles byte-identical.  SPEC 51.
