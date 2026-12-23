# Architecture audit and research programme (2026-12-16)

This document starts the architectural-reinvention programme.  It replaces
"optimise the current components" with "find the best practical design,
measured against zstd and the strongest open codecs".  `docs/SPEC.md` remains
the experiment ledger; this file is the map of the territory and the gates.

All numbers below are measured on the primary Raspberry Pi 4B (Cortex-A72,
4 cores, 8 GB, aarch64), single thread unless stated.  The machine is shared
with the research labs, so wall times are medians and are re-checked when the
box is idle; sizes are deterministic and are the primary evidence.

## 1. What exists today

| engine | algorithm | 8 MB enwik8 | decode | encode | role |
|---|---|---:|---:|---:|---|
| `ppmv2` | PPM, order 8/10, update exclusion | **2,082,697 B** | ~2.0 MB/s | ~0.2 MB/s | max ratio, large text |
| `max` (CM) | 18-input context mixer + APM/SSE | 2,428,477 B | ~0.4 MB/s | ~0.2 MB/s | binary / fallback |
| `long` | long-range CM racing PPM | 2.37 MB (8 MB) | ~0.9 MB/s | slow | long-range duplicates |
| `elza` | LZ77 + LZMA-style binary CM + price DP | 2,363,346 B | 23.5 MB/s | 0.01-0.2 MB/s | ratio at moderate speed |
| `zfast` (ZF3) | LZ77 + Huffman / rANS / tANS | 3,196,672 B | 93 MB/s | 24 MB/s | fast tier |
| `zf4` | ZF3 + shared tANS bit container | 3,198,191 B | 123 MB/s | 21 MB/s | fastest tier |
| `fast`/`lite` | small CM variants | - | - | - | small inputs |
| `turbo`/`pturbo` | LZ + parallel containers | - | **>1 GB/s (4T)** | - | throughput |
| `blocki` | independent CM blocks | - | 2.2-2.5x (4T) | - | parallel CM |
| `session` | ESP/2 framing + persistent predictor | - | - | - | messages, FEC, streaming |
| `numeric`, `bcj` | delta / executable filters | - | - | - | preprocessing |

The format is stable and old streams decode.  Profiles are added; existing
bytes do not change.  `auto` runs bounded trials and keeps the smallest
profile, so it is a portfolio selector rather than a single engine.

## 2. The measured envelope and the hole

8 MB slice of enwik8, single thread:

| codec | size (B) | decode | encode | source |
|---|---:|---:|---:|---|
| zstd -19 | 2,365,824 | ~94 MB/s (100 MB) | 1.3 MB/s | zstd 1.5.7 |
| zstd -22 | 2,365,824 | ~94 MB/s | 0.4 MB/s | same file |
| xz -9 (LZMA) | 2,304,152 | 27.4 MB/s | 0.66 MB/s | xz 5.x |
| bzip2 -9 | 2,448,077 | 7.15 MB/s | 4.12 MB/s | bzip2 1.0.8 |
| **Brotli q11** | **2,288,519** | **81 MB/s** | 0.18 MB/s | libbrotli 1.1.0 |
| Echo `ppmv2` | **2,082,697** | 1.95 MB/s | 0.15 MB/s | this tree |
| Echo `elza` | 2,363,346 | 23.5 MB/s | 0.07 MB/s | this tree |
| Echo `zfast` | 3,196,672 | 93 MB/s | 24 MB/s | this tree |
| Echo `zf4` | 3,198,191 | 123 MB/s | 21 MB/s | this tree |

100 MB of enwik8:

| codec | size (B) | decode |
|---|---:|---:|
| zstd -19 / -22 | 26,944,227 | 94 MB/s |
| Brotli q11 | 25,742,001 | 56 MB/s (loaded box) |
| Echo `auto` (PPM) | **22,670,476** | ~2 MB/s |
| Echo `elza` (4T, 8 MB blocks) | ~29.0 MB | ~55 MB/s |

The hole is explicit: **there is no Echo engine between 2.36 MB at
23 MB/s (elza) and 3.20 MB at 93 MB/s (zfast)**.  zstd -19 and Brotli both
occupy the 2.29-2.37 MB at 80-95 MB/s point.  Brotli q11 even beats
zstd -19 by 3.3% at 86% of its decode speed.  On this hardware that point is
not a theoretical curiosity; it is the mainstream "good ratio, fast decode"
operating point that Echo cannot serve.

The portfolio picture is more nuanced than a single aggregate:

- Echo `auto` wins Canterbury aggregate **404,790 vs Brotli 490,662** and
  Calgary **796,389 vs 856,672**, but Brotli wins **5/11** Canterbury and
  **10/18** Calgary files (small text, source, objects).
- On `text.txt` (400 KB), Brotli q11 is **40,028 B** vs Echo auto
  **41,978 B** (-4.6%) at **123 MB/s** vs ~2 MB/s.
- On Silesia `nci`, Brotli q11 is **1,519,768 B** vs Echo auto
  **1,614,070 B** (-5.8%) at **211 MB/s**.
- On 8 MB enwik8, Echo PPM is **2,082,697** vs Brotli **2,288,519**
  (-9.0%), so Echo's max-ratio engine still owns large natural text.
- On structured files (JSON/CSV/logs/telemetry) Echo auto is 2-4x smaller
  than Brotli and zstd at 0.1-0.2 MB/s.

So the right architecture is a **portfolio**: a Brotli-class fast tier for
small/medium/structured files, Echo's PPM/CM for large text and maximum
ratio, and domain transforms for machine data.  The current `auto` already
selects among engines, but it has no Brotli-class candidate.

## 3. Deepest architectural bottlenecks

1. **Serial bit-level adaptive coding.**  CM/PPM/elza pay a per-bit
   model-update plus range-coder dependency chain.  Measured costs: PPM
   ~923 Ir/byte, 18-model CM ~3,853 Ir/byte, elza ~99 Ir/byte.  On a
   Cortex-A72 at 1.8 GHz, even 4 IPC caps this at a few MB/s.  This is
   structural: it is why the "10 MB/s at zstd -22 size" frontier failed and
   why elza is 4x slower than zstd -19 at the same size.  More hot-spot
   patches will not close it; the entropy layer has to change.
2. **No static/table-driven high-ratio entropy layer.**  zfast's Huffman /
   rANS / tANS decodes fast but its parse and context model are shallow
   (3.20 MB, 35% worse than zstd -19).  elza has the parse but codes every
   token through the serial binary CM.  ZF6 (LZMA-class range-coded LZ)
   reached 21.6 MB/s, not 100; a range coder is still serial.  Brotli's
   answer is static Huffman tables with context maps plus a strong parse,
   which is exactly the missing layer.
3. **Block independence vs model sharing.**  CM/PPM models reset at block
   boundaries, so parallel decode costs ratio (2.2-2.5x at +1.2% size for
   large blocks; small blocks cost 7-9%).  The session predictor persists
   across messages, which is a real advantage, but the block container has
   no shared-dictionary/model-snapshot mechanism.  A format that carries a
   compact shared dictionary or model seed could improve both ratio and
   parallel scaling.
4. **Encoder speed.**  elza's optimal parse is 0.01-0.2 MB/s; CM/PPM
   encode is 0.1-0.4 MB/s.  This limits practical use to archival or
   background jobs.  A fast high-ratio tier must also have a usable
   encoder (target 1-5 MB/s at the 100 MB/s decode point).
5. **Small-input memory.**  Auto's trials raise peak RSS to 11-35 MB at
   512 B-1 MiB, vs zstd 2.5-22 MB.  The base tables and the trial's live
   state dominate; the size-gated NCI geometry already cut the worst case
   from 102 MB to 35 MB.  This is a portfolio/trial-policy problem as much
   as a table-layout problem.
6. **No level ladder.**  zstd exposes -1..-22 with a smooth trade-off.
   Echo exposes named profiles and an `auto` trial selector.  Users cannot
   ask for "zstd -9-class size at zstd -1-class speed" and get a coherent
   answer.  An envelope-aware selector is a product gap, not just a codec
   gap.

## 4. Radically different designs

### A. Aurora - Brotli-class LZ + context-modeled static entropy

**Hypothesis.**  Most of Brotli q11's advantage over zfast is not a better
match finder but context modeling and a static, table-driven entropy layer
that decodes at 80-120 MB/s.  Echo has the match finder/optimal parse
(elza) and the fast entropy machinery (zfast), but has never combined them
with literal context maps and block-level static tables.

**Design.**  LZ77, 4-16 MB window, 4-byte hash chains, repeat offsets,
price-metered optimal parse.  1-4 MB independently decodable blocks.
Literals: static Huffman/rANS with contexts keyed on the previous byte
(4-16 groups, then a full context map).  Lengths/distances: static
Huffman/rANS with state and slot contexts; distance = slot + low bits.
Decoder: 8-11 bit table-driven Huffman, interleaved streams, vectorized
match copy.  No per-bit arithmetic coding in the hot path.

**Gate.**  8 MB enwik8 <= 2,400,000 B at >= 100 MB/s single-thread decode;
`text.txt` <= zstd -19 at >= 150 MB/s; exact roundtrip.  Encoder may be
slow in the first prototype.  If the gate is met, integrate as a new block
codec and an `auto` candidate.

**Risk.**  Static tables lose adaptation on heterogeneous data; table
overhead can eat the gain; a good parse is a large amount of work.  The
Brotli q11 existence proof (2.29 MB at 81 MB/s) makes the target credible.

**Status (2026-12-23): SHIPPED (SPEC 61, codec id 5 `aurora[:KB]`).**
8 MB enwik8 2,368,945 B (gate <= 2,400,000 by 31,055 B; zstd -19
2,365,824, +0.13%) at 11.96 Ir/byte (100.3M Ir/decode), 105.4 MB/s
median in-process CPU decode (range 91.7-108.4) on the shared Pi under
load ~15 (zf4 CLI baseline 70.8 MB/s CPU on the same box); text.txt 43,936 B (gate <= 44,173 by 237 B) at 228-261 MB/s
decode; exact roundtrip, make test and Tear pass.  The shipped design
differs from the sketch above in the details: bt4 binary-tree finder +
forward DP optimal parse (3 iterations), 4 repeat offsets, 2-slot/pow2
distance coding, 4 distance contexts by length bucket, 4 length
contexts by previous length bucket, 16 literal contexts (char-class map
with a learned cmap trial), flat-table Huffman (literal maxlen 11,
sequence maxlen 9), two-phase chunked decoder (1024 tokens, 3-token
match prefetch).  `auto` runs a bounded strict-< trial only in the
high-entropy path (wins on long-period data; CM/PPM win compressible
files).  It is +0.13% vs zstd -19 on 8 MB enwik8 and 3.4% behind
Brotli q11 (2,288,519 B) - the remaining gap is the static-table
overhead and the 16-context literal model.  Encode-speed follow-up
(SPEC 65): `aurora:fast` 8 MB enwik8 2,380,221 B (+0.48%) at 44.3 s wall
median (<=77 s gate) / 33.28 s CPU median (2.35x vs default 78.28 s CPU on
the same box), decode 110.97 MB/s median CPU unchanged; default `aurora`
byte-identical.

### B. Crystal - semi-static / two-pass CM or PPM + rANS

**Hypothesis.**  The max-ratio tier is 100x slower than zstd because both
the model and the coder are serial.  If the model is built in a first pass
and encoded as compact tables, the decoder can use table lookups and rANS,
trading a small ratio loss for a 5-20x decode speedup.

**Design.**  Two-pass encoder: pass 1 collects context statistics (or
compresses a cheap representation), pass 2 encodes with per-context static
frequency tables and rANS.  Tables are quantized, pruned and themselves
compressed.  Blocks 1-4 MB.  Possible variants: static PPM with escape
tables; context mixing with a fixed mixer and per-context histograms;
a "model as data" stream that the decoder rebuilds before the residual.

**Gate.**  8 MB enwik8 <= 2,150,000 B (within 3% of PPM) at >= 5 MB/s
single-thread decode; exact roundtrip.  This would replace the 0.3-2 MB/s
tier for large files.

**Risk.**  Table overhead and model-building cost can dominate; the
decoder may end up memory-bound (the earlier MDL/static-table probe hit
576 Ir/byte and 16 LL misses/byte).  This is the highest-risk, highest-
payoff design.

### C. Prism - structured-data transforms

**Hypothesis.**  JSON, JSONL, CSV, SQL, logs and telemetry carry schema and
repetition that generic LZ/CM models discover slowly.  A reversible
tokenization/columnization transform can expose them, then any backend
(zfast, Aurora, PPM) compresses the result.

**Design.**  JSON: separate keys, string values, numbers and punctuation;
dictionary repeated keys; columnize arrays of objects.  CSV/SQL: transpose
columns, type-detect, delta/varint numeric columns, dictionary strings.
Logs: mine line templates, replace variable fields with typed tokens,
delta timestamps.  Telemetry: delta/varint/columnar.  All transforms must
be byte-exact reversible and carry a small header.

**Gate.**  >=30% smaller than Echo auto on at least two structured files,
or >=5x smaller than zstd -19 on one, with exact roundtrip and a decode
cost that is not worse than the backend's.

**Risk.**  Transform metadata can outweigh the gain on small files;
detection can misfire; the C implementation is substantial.  But this is
the most direct route to a 10x advantage on a representative workload.

### D. Helix - format and parallel-decode redesign

**Hypothesis.**  The current block container caps parallel decode at
2.2-2.5x because each block resets the model and large blocks are needed
for ratio.  A v5 format with independently decodable sub-blocks, a shared
dictionary/model seed, and explicit stream boundaries can scale better
without the ratio penalty.

**Design.**  Block header carries a compact shared context (dictionary
prefix, model seed or histogram); sub-blocks are independently decodable
and can reference the shared dictionary; a range-coded or static entropy
layer per sub-block; a manifest for parallel scheduling.  Keep v2-v4
decoders.

**Gate.**  >=4x decode scaling on 4 cores at <=1% size loss vs the
single-stream profile; streaming latency not worse; old streams decode.

**Risk.**  Shared-state transmission can cost more than it saves; the
format is a long-term compatibility commitment.  Do this after Aurora/
Crystal define the entropy layer.

### E. Neural / MLP mixer

**Hypothesis.**  The current logistic mixer is linear in the model inputs.
A tiny quantized MLP (e.g., 18 inputs, 4-8 hidden units) could capture
nonlinear interactions and improve ratio by 1-5%.

**Gate.**  >=3% ratio at <=10% decode cost on text/enwik8.  On this CPU the
extra MACs are likely to cost more than 10%, so this is a later,
opportunistic experiment; it is not a speed play.

### F. BWT / grammar / context-tree weighting

These are real alternatives but the literature and our own measurements
suggest they do not beat PPM/CM on ratio at this scale, and their decode is
not faster than a static Huffman LZ.  Keep them as fallback research, not
the main track.  Reopen only with a specific mechanism that addresses the
known gap (e.g., a BWT + rANS design that beats PPM on enwik8 at >=10 MB/s).

## 5. Prioritised programme

Focus (2026-12-23): **B1 Aurora** shipped (SPEC 61); **B5 Envelope
selector** is the active track and B0 is supporting infrastructure.
B2, B3, B4 and B6 are parked until B5 ships or closes with evidence -
six parallel bets spread effort too thin for a single-researcher tree.

| track | status | first experiment | gate | why |
|---|---|---|---|---|
| **B1 Aurora** | **shipped (SPEC 61)** | codec id 5 `aurora[:KB]` | met: 2,368,945 B @ 105.4 MB/s median CPU (range 91.7-108.4), text 43,936 B @ 228-261 MB/s | fills the biggest envelope hole; Brotli proves it |
| **B5 Envelope selector** | **active** | `auto` with a speed/ratio budget | beat zstd at every budget point | product coherence |
| **B0 Research infrastructure** | **active (support)** | core-pinned matrix, Tear PTB1 | tear-test extended, roundtrip + corruption per codec | keeps the evidence honest |
| **B2 Prism** | parked | Python transforms on JSON/CSV/logs | >=30% over auto on 2 files | direct route to a 10x domain win |
| **B3 Crystal** | parked | static PPM/CM + rANS on 8 MB | <=2.15 MB @ >=5 MB/s | 5-20x on the max-ratio tier |
| **B4 Helix** | **achieved (SPEC 52)** | v5 block format with shared dictionary | 4x decode at <=1% size | parallel/streaming leadership |
| **B6 Neural mixer** | parked | MLP vs logistic mixer | >=3% at <=10% decode | opportunistic ratio |

The order is deliberate: Aurora has the clearest existence proof and the
largest practical payoff, and the selector turns the engines into a
coherent product; Prism, Crystal, Helix and the neural mixer wait until
those two have landed (or been closed with evidence).

## 6. Experiment infrastructure

- **Isolation.**  All prototypes live in `/home/timmy/tmpbuild/<lab>`;
  `/home/timmy/echo` stays green and is integrated only after a gate.
- **Measurement.**  Exact sizes are the primary evidence.  CPU is
  arbitrated by Ir (cachegrind); wall times are medians of repeated runs
  with `taskset` core pinning, and are re-checked when the box is idle.
  Peak memory is VmHWM, not estimates.
- **Thermals.**  `bench/bench_monitor.py` records temperature, frequency
  and throttle flags around long runs.
- **Correctness.**  Roundtrip on edge cases (empty, 1 B, random, zeros,
  large text), corruption fuzzing, and `make test`/Tear before integration.
- **Tear.**  The existing 10 properties cover the shipped format.  Add
  PTB1 block-independence at real split sizes, structured frame corruption,
  and a stateful ESP/2 session model; the lab prototype runs in ~14.5 s.
- **Remote workers.**  The secondary Pi 4B and the MacBook are not
  currently reachable from this host (no SSH config/keys; only the router
  is on the LAN).  Until they are, pin experiments to cores and report
  contention.  When available, use the second Pi for independent
  regression/benchmark runs and the MacBook for large builds.

## 7. Decision log

- 2026-12-23: B1 Aurora shipped as codec id 5 (SPEC 61).  8 MB enwik8
  2,368,945 B at 11.96 Ir/byte (100.3M Ir/decode), 105.4 MB/s median
  in-process CPU decode (range 91.7-108.4) under load ~15; text.txt
  43,936 B at 228-261 MB/s; exact roundtrip, make test and Tear pass.
  auto runs a bounded strict-< trial in the high-entropy path only.
  The decode optimisation pass (noinline literal/copy chunk executor,
  repeat-offset ring, 3-token match prefetch) cut 8 MB decode Ir 4.0%
  (209.0M -> 200.6M for 2 decodes) with byte-identical output.
- 2026-12-16: Brotli q11 measured at 2,288,519 B / 81 MB/s (8 MB enwik8)
  and 25,742,001 B / 56 MB/s (100 MB), beating zstd -19 by 3.3-4.5% at
  comparable decode speed.  This establishes the fast high-ratio target and
  the existence proof for Aurora.
- 2026-12-16: Brotli beats Echo auto on 5/11 Canterbury and 10/18 Calgary
  files, and on `text.txt` and Silesia `nci`, but Echo auto wins the corpus
  aggregates and large enwik8.  The portfolio strategy is confirmed; no
  single engine is universally best.
- 2026-12-16: The secondary Pi and MacBook are not reachable; local
  core-pinned measurement remains the norm.
