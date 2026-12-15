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
- [ ] G2. Fast-tier decode. Find and ship a verified zfast decode
      speedup (>= 10% wall at equal size on text/csv/binary), or close
      the frontier with the final evidence. Many restructurings are
      already rejected (SPEC rounds around lines 2428-2546): do not
      repeat them.
- [ ] G3. CM decode speed. Attempt the remaining structural options
      (multi-bit arithmetic tables, model pruning already rejected,
      block-level parallelism already shipped). Ship any verified win
      or record the boundary result.
- [ ] G4. x86-64 validation. Build and benchmark on x86-64 if any such
      machine is reachable from this environment. If none is, record
      that as blocked with the evidence and stop retrying.
- [x] G5. Thermal and frequency monitoring during long benchmarks.
      `bench/bench_monitor.py` wraps any command, samples the SoC
      temperature, per-core frequency and the firmware throttle flags,
      and prints a summary (and every throttle flag ever seen).  It is
      part of the benchmark protocol in docs/EXPERIMENTS.md now.
      Verified on this Pi 4B: 32.6 C, 1800 MHz, no throttle flags.
- [ ] G6. PPM leftovers, each measured and integrated or rejected:
      rescale threshold 1024 (-0.04% measured, not adopted), an SSE
      stage on the symbol decision, order 9 at 100 MB and 1 GB.
      Any change to the >= 128 MiB tier needs the 1 GB enwik9
      verification re-run.
- [ ] G7. The 10x stretch target. Pick one concrete dimension where an
    order-of-magnitude result is plausible (e.g. ratio vs zstd on a
    specific workload class, or decode speed at matched size on a
    specific tier), define the metric, and pursue it until it is
    achieved or the honest ceiling is measured and documented.

## Rules

- `make test` and Tear must pass before any commit; push after each
  round of commits.
- No claim without a reproducible command and a number.
- No silent regressions: any loss on any corpus or dimension is stated
  as an explicit trade-off.
- Keep profile-29 and `long` payloads byte-identical unless the change
  is behind a new profile id.
