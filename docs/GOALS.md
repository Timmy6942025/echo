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

- [x] A1. WALL (2026-12-22, ACHIEVED, SPEC 52).  Decode-speed reopen:
      the elza decoder is rewritten byte-identically (src/elza.c) and a
      new 64-bit range-coder / 2-bit speculative-tree variant ships as
      block codec 4 (`elza64`).  Byte-identical rewrite: -10% Ir, -50%
      mispredicts, +18-26% CPU-time on the gate files, streams
      byte-identical.  `elza64`: text.txt 42,896 vs 42,889 (+7 B,
      +0.016%), enwik256k 79,836 vs 79,829 (+7 B, +0.009%); -15.5% Ir,
      -65% mispredicts; interleaved CPU-time +25.7% enwik256k and
      +21.1% text.txt (min +26.3% / +22.1%) vs baseline - the >= 20%
      decode gate at <= 1% size loss, shipped.  (Wall was measured
      under load 12-38; CPU-time is the arbiter, SPEC 52.)  The 2026-12-15
      sectioned rANS prototype remains rejected at +7.1% size.
- [ ] A2. WALL (2026-12-15, measured, independent subagent lab
      /home/timmy/tmpbuild/zf3; 2026-12-22 reopen closed negative,
      SPEC 52).  Fast-tier decode, ACHIEVED only if a zfast decode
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
