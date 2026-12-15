# Goals

A goal counts as COMPLETED only when it is ACHIEVED - measured, and
shipped if it is a code win. "Investigated with evidence" is NOT
completion; those stay unchecked and the evidence goes in the notes.
The heartbeat automation ("Echo goals until done") reads this file,
works the first unchecked achievable goal, and deletes itself only when
nothing achievable is left.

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
- [ ] A2. Fast-tier decode, ACHIEVED only if a zfast decode speedup of
      >= 10% wall at equal size ships. Status: not achieved. Profile:
      6.6 Ir/byte at 328 MB/s; the best known alternative (ZF5
      4-stream literals) is 4-9% faster at +0.05% size.
- [ ] A3. CM decode speed, ACHIEVED only if a CM decode speedup of
      >= 10% at <= 1% size ships. Status: not achieved. The branchless
      step gave ~1% (reverted); the boundary result is 2.55x at +0.57%
      with 16 MB blocks and 4 threads.

## Not achievable in this environment (do not retry without new means)

- [ ] A4. x86-64 validation. No x86-64 machine is reachable from this
      ARM Pi 4B. Achievable only with new hardware or a remote host.
- [ ] A6. A 10x advantage over zstd in at least one dimension on a
      representative workload. ACTIVE HUNT (not written off). Classes
      where the architecture can plausibly get there:
      (a) ratio on long-range-redundant streams (logs, archives, VM
          images, source trees with recurring structure);
      (b) ratio on structured machine data (numeric/telemetry, where
          Echo is already 2.06-4.6x vs zstd -19);
      (c) parallel scaling on many-core hosts (already 3.3x on 4 cores;
          the block container was designed to scale with cores).
      Achieved only when a >= 10x factor is measured on a workload that
      is not contrived. Best factors so far: 3.3x (parallel decode),
      2.5x (large-input memory), 2.1-4.6x (numeric ratio), 1.13x
      (enwik9 ratio). The hunt continues each heartbeat.
      First hunt (backup-class tar of the working tree, 2.74 GB):
      zstd -22 --long already reaches 287.4 MB (9.5x below raw), so a
      10x-over-zstd ratio there would need 28.7 MB, far below the unique
      content. Long-range redundancy is zstd's home turf once its window
      is large; the promising classes stay structured machine data and
      scaling, and the hunt continues.

## Measured, not adopted (recorded, not completion)

- PPM rescale threshold 1024: -0.04..-0.06%, speed neutral.
- PPM order 9 at the 16-128 MiB tier: -0.23% at 100 MB, -12% decode.
- SSE stage on the PPM symbol decision: not applicable (multi-symbol
  interval; the escape APM is the binary stage).
