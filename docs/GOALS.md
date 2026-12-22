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

Focus (2026-12-22): two tracks are active - **B1 Aurora** (the fast
high-ratio engine) and **B5 Envelope selector** (the speed/ratio
interface).  B0 is the supporting infrastructure.  B2, B3, B4 and B6 are
parked until B1 and B5 have shipped or been closed with evidence; they
stay in the ledger below so the work is not lost, but they are not
picked up by the heartbeat automation.

### Active

- [ ] B1. Aurora: a Brotli-class LZ77 + context-modeled static
      Huffman/rANS codec.  Gate: <= 2,400,000 B on the 8 MB enwik8 slice at
      >= 100 MB/s single-thread decode, and <= zstd -19 on `text.txt` at
      >= 150 MB/s, exact roundtrip.  Reference: Brotli q11 2,288,519 B at
      81 MB/s; zstd -19 2,365,824 B at ~94 MB/s; Echo elza 2,363,346 B at
      23.5 MB/s.
- [ ] B5. Envelope selector: an `auto`/level interface that beats zstd at
      every speed/ratio budget point on the standard corpora, including
      small inputs and streaming.  Gate: >= 90% of budget points won on
      the 42-file portfolio, no correctness regressions.
- [ ] B0. Research infrastructure: core-pinned reproducible benchmark
      matrix, thermal logging, Tear PTB1 block-independence and structured
      corruption properties, and an experiment ledger entry for every
      prototype.  Gate: `make tear-test` extended without exceeding its
      normal timeout, and every new codec has an automated roundtrip and
      corruption case.

### Parked (revisit after B1/B5)

- [ ] B2. Prism: reversible structured-data transforms (JSON/JSONL, CSV,
      SQL, logs, telemetry).  Gate: >= 30% smaller than Echo `auto` on at
      least two structured files, or >= 5x smaller than zstd -19 on one,
      with exact roundtrip and a decode cost no worse than the backend.
- [ ] B3. Crystal: semi-static / two-pass CM or PPM + rANS.  Gate:
      <= 2,150,000 B on 8 MB enwik8 (within 3% of PPM) at >= 5 MB/s
      single-thread decode, exact roundtrip.
      Measured 2026-12-22 (lab /home/timmy/tmpbuild/crystal, SPEC 52):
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
- [ ] B4. Helix: v5 block format with independently decodable sub-blocks
      and a shared dictionary/model seed.  Gate: >= 4x decode scaling on
      4 cores at <= 1% size loss vs the single-stream profile; old streams
      still decode; streaming latency not worse.
- [ ] B6. Neural mixer: a tiny quantized MLP or nonlinear SSE stage.
      Gate: >= 3% ratio at <= 10% decode cost on text + enwik8; otherwise
      record the negative result and close the direction.

## Achieved

- [x] A5. Thermal/frequency/throttle monitoring around benchmarks:
      `bench/bench_monitor.py` shipped and verified on the Pi 4B
      (32.6 C, 1800 MHz, no throttle flags).

## Not achieved yet (achievable, keep going)

- [ ] A1. WALL (2026-12-15, measured).  Table-driven token decoding for
      elza, ACHIEVED only if a prototype gives >= 20% elza decode wall
      at <= 1% size loss on the gate files and ships.  The sectioned
      prototype (separate literal and sequence streams) roundtrips:
      static rANS sequences 85,465 B at 49 MB/s (speed gate met at 1.9x,
      size +7.1% vs the 1% gate); flags kept binary 85,369 at 50 MB/s;
      adaptively rebuilt tables 88,413 at 21.1 MB/s (SEG_K 2048),
      100,398 at 42.1 (16K), 89,753 at 37.6 (4K, narrow alphabets).  No
      configuration meets both gates, and the published state of the art
      of this design (LZHAM) claims only LZMA-like ratio at higher
      speed, i.e. 1-5% worse than LZMA-class - wider than our 1% gate.
      Reopen only with a new entropy-backend idea.
- [ ] A2. WALL (2026-12-15, measured, independent subagent lab
      /home/timmy/tmpbuild/zf3).  Fast-tier decode, ACHIEVED only if a
      zfast decode speedup of >= 10% wall at equal size ships.  Baseline
      (best of 20, median of 5): text 314.8 MB/s at 51,347 B, csv 99.7
      at 332,119, binary 119.1 at 147,849.  Profile: zfast decode is 6.6
      (text) / 28.0 (csv) / 16.9 (binary) Ir/byte, spread over symbols
      40-55%, literals 16-45%, copy 13-28%; renorm is rare.  New idea
      tried this round: a paired Huffman literal table (2^11 entries, two
      literals per lookup, wire-identical) - text -5.0%, csv -8.7%,
      binary -12.6% (slower), rejected.  Twelve restructurings are
      already in the ledger.  The only faster decoder in the tree is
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
- [ ] A6. A 10x advantage over zstd in at least one dimension on a
      representative workload. ACTIVE HUNT (not written off). Classes
      where the architecture can plausibly get there:
      (a) ratio on long-range-redundant streams (logs, archives, VM
          images, source trees with recurring structure);
      (b) ratio on structured machine data (numeric/telemetry, where
          Echo is already 2.06-4.6x vs zstd -19);
      (c) parallel scaling on many-core hosts (already 3.3x encode on 4
          cores; the block container was designed to scale with cores).
          Decode on this host is capped by memory bandwidth (~0.9 GB/s at
          4 threads, measured 2026-12-15 with a no-pool pthread control),
          not by the pool; fair-share scheduling shipped for the cases
          where scheduling does bind (+26% median).
      Achieved only when a >= 10x factor is measured on a workload that
      is not contrived. Best factors so far (2026-12-15): 3.3x (parallel
      encode on 4 cores; decode capped by this host's memory bandwidth),
      3.5x (session at 64 B messages vs dictionary zstd, fair; 7.6x vs plain per-message zstd), 2.0x
      (JSON), 1.9x (SQL), 1.8x (machine text), 1.6x (64 MiB memory cap),
      1.15x (enwik9 ratio, 186.37 vs 213.72 MB zstd -22).  13.7x appears
      only on degenerate zero data.  The ratio half of the hunt is bounded
      by entropy (see the Bound entry below); the hunt continues on
      non-ratio dimensions.
      Full hunt log (18 workload classes plus the entropy bound):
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
