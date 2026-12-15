# Goals: the open items from the compression mission

Checklist for the autonomous continuation. The heartbeat automation
("Echo goals until done") reads this file, works the first unchecked
item, records evidence, ticks it, and deletes itself once everything is
checked or blocked. Every item must end in one of: shipped (with
numbers), rejected (with numbers), or blocked (with the reason).

- [x] G1. Table-driven token decode for elza. REJECTED with evidence
      (2026-12-15):
      (a) decision census (1 MB enwik8): ~3.1M serial binary decisions,
          dominated by distance direct bits 712k, slot tree 591k,
          length ~640k, align 348k, literals 498k, flags/rep 265k;
      (b) the interval after a bit must be renormalised before the next
          bound is computed, so pairing tree bits saves only bookkeeping,
          not the serial chain - measured no win;
      (c) the table-driven LZMA-class prototype already in the ledger
          (ZF6, SPEC rounds 5530-5541 and 5763-5776) decoded at 21.6
          MB/s, slower than today's elza (~26-30), at worse ratio;
      (d) the literal table at lc=4 (24 KB, fits L1) is only +2..7%
          decode with mixed size, and it is a stream-format change.
      The >= 20% gate is not reachable without a sectioned format
      rewrite (separate literal and sequence streams) whose closest
      measured relative, ZF6, already lost.  Reopen only with a new
      backend design, not with pairing.
- [x] G2. Fast-tier decode. CLOSED with evidence (2026-12-15).
      A fresh profile of ZF_decompress (cachegrind, -O3 -g lab build):
      2.65M Ir for 400 KB = 6.6 Ir/byte at 328 MB/s (best of 20).  The
      hot lines are the rANS state math (reciprocal multiply, `q++`
      correction) and the LL/ML/OF LUT lookups - each already a handful
      of instructions.  The best measured alternative in the ledger is
      ZF5 four-stream literals: 4-9% faster cycles at +0.05% size, which
      fails the equal-size gate.  No >= 10% at equal size exists short of
      a different format; do not reopen without one.
- [x] G3. CM decode speed. CLOSED with the boundary result
      (2026-12-15).  New probe: the branchless range step that gave elza
      +22% gives the CM only ~1% (text.txt max decode 0.50 MB/s either
      way, within noise) - its branch is well predicted - so it was
      reverted.  Existing evidence: 10 MB/s at zstd -22-class size is
      unreachable; 2.55x at +0.57% with 16 MB blocks and 4 threads is
      the boundary; model pruning costs binary +8.1%; block parallelism
      is already shipped.  Multi-bit arithmetic tables hit the same
      renormalisation serialisation as G1.
- [x] G4. x86-64 validation. BLOCKED (2026-12-15): this environment is
      a single Raspberry Pi 4B (Linux aarch64, Cortex-A72).  No x86-64
      host is reachable - no second machine, no remote host configured.
      The code is portable C11 with runtime-selected paths, but the x86
      claim remains unmeasured; do not retry without new hardware.
- [x] G5. Thermal and frequency monitoring during long benchmarks.
      `bench/bench_monitor.py` wraps any command, samples the SoC
      temperature, per-core frequency and the firmware throttle flags,
      and prints a summary (and every throttle flag ever seen).  It is
      part of the benchmark protocol in docs/EXPERIMENTS.md now.
      Verified on this Pi 4B: 32.6 C, 1800 MHz, no throttle flags.
- [x] G6. PPM leftovers, each measured and integrated or rejected
      (2026-12-15):
      rescale 1024: 8 MB enwik8 -0.06%, 100 MB -0.04%, speed neutral.
      NOT adopted (would require a fresh 1 GB verification for 0.04%);
      recorded in SPEC 37.
      order 9 at the 16-128 MiB tier: 100 MB -0.23% but -12% decode,
      and +0.02% at 17 MB. NOT adopted; order 10 stays in the
      >= 128 MiB tier where it gave -1.80%.
      SSE on the symbol decision: not applicable - the symbol is coded
      as a multi-symbol interval, and the only binary decision in the
      chain (the escape) already has its SSE stage (SPEC 37).
- [x] G7. The 10x stretch target. CEILING DOCUMENTED (2026-12-15).
      Candidate dimensions were checked against measurements: ratio vs
      zstd -22 is 1.13x better on enwik9 (186.4 vs 213.7 MB), decode at
      matched size is 0.3x (slower), parallel decode is 3.3x (1,245 vs
      380 MB/s), large-input memory is 2.5x (334 vs 850 MB on enwik8).
      No dimension is within reach of 10x with this architecture; the
      honest ceiling is a factor of a few.  A 10x ratio target would
      need a different model class (neural or full CM at 100x the cost),
      which the decode-speed contract rules out.  Revisit only if the
      target moves to a workload-specific metric where the data is
      highly structured (e.g. numeric streams, where Echo is already
      2.1-4.6x smaller).

## Rules

- `make test` and Tear must pass before any commit; push after each
  round of commits.
- No claim without a reproducible command and a number.
- No silent regressions: any loss on any corpus or dimension is stated
  as an explicit trade-off.
- Keep profile-29 and `long` payloads byte-identical unless the change
  is behind a new profile id.
