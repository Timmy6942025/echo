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
      2.9x (session at 64 B messages vs dictionary zstd, fair), 2.0x
      (JSON), 1.9x (SQL), 1.8x (machine text), 1.6x (64 MiB memory cap),
      1.15x (enwik9 ratio, 186.37 vs 213.72 MB zstd -22).  13.7x appears
      only on degenerate zero data.  The ratio half of the hunt is bounded
      by entropy (see the Bound entry below); the hunt continues on
      non-ratio dimensions.
First hunt (backup-class tar of the working tree, 2.74 GB):
      zstd -22 --long already reaches 287.4 MB (9.5x below raw), so a
      10x-over-zstd ratio there would need 28.7 MB, far below the unique
      content. Long-range redundancy is zstd's home turf once its window
      is large; the promising classes stay structured machine data and
      scaling, and the hunt continues.
Second hunt (2026-12-15): degenerate/sparse classes.  10 MB of
      zeros: echo 25 B vs zstd -22 342 B = 13.7x (the first measured
      10x), but the class is degenerate.  10 MB of a repeating 256-byte
      pattern: 870 vs 1,155 = 1.33x.  Mixed sparse+content does not hold
      10x (the content dominates).
Third hunt (2026-12-15): binary/source mix, Silesia samba 4 MB
      slice: echo auto 672,444 vs zstd -22 671,622 = 0.999x (no
      advantage; recorded so the class is not re-tried blindly).
Fourth hunt (2026-12-15): the memory-budget dimension, 8 MB
      enwik8 under ulimit -v.  At a 128 MiB cap echo auto gives
      2,082,697 B while zstd -12 and above fail and the best fitting zstd
      is -9 at 2,644,556 B (1.27x).  At a 64 MiB cap echo ppm gives
      2,115,606 B while zstd -3 and above fail and zstd -1 fits at
      3,443,447 B (1.63x).  Echo survives tighter caps, but the ratio
      advantage at a matched cap is 1.3-1.6x, not 10x.
Fifth hunt (2026-12-15): record/log/CSV machine text vs zstd -22:
      csv.txt 161,662 vs 271,152 (1.68x), logs.txt 97,219 vs 129,057
      (1.33x), telemetry.txt 13,663 vs 24,134 (1.77x).  Consistently
      ahead, nowhere near 10x.
Sixth hunt (2026-12-15): the random-access streaming dimension
      (Echo's session: every message independently decodable, model
      shared).  112 KB of 2000 small JSON messages, `senc2 MS fast chdr`.
      Against zstd per independent message (no shared state possible):
      64 B messages 19,949 vs 126,000 = 6.3x; 256 B 9,116 vs 31,536 =
      3.5x; 1 KB 5,999 vs 7,920 = 1.3x.  Against one zstd -19 stream:
      0.38x at 64 B (the session framing dominates), 0.79x at 256 B,
      and a WIN 1.26x at 1 KB (5,999 vs 7,566).  Best representative
      factor so far: 6.3x, on a dimension zstd cannot serve at all.
Seventh hunt (2026-12-15): the session dimension made fair -
      zstd can share state too, via a trained dictionary.  112 KB of
      2000 small JSON messages, `senc2 64`, per-message zstd -19:
      plain 124,470 B, with a 16 KiB trained dictionary 57,175 B.
      Echo session: fast 19,949, max 19,932 (senc2 takes fast/lite/numeric/byte only;
      64 B: the model barely adapts inside one message - an earlier
      note said ppm here, but senc2 ignores an unknown token).  So the honest
      factors are 6.2x vs dictionary-less zstd but only 2.9x vs
      dictionary-assisted zstd.  The 6.3x figure was the optimistic
      framing; 2.9x is the fair one.
Eighth hunt (2026-12-15): the same fair form at 1 KB messages
      (1000 x 1 KB of enwik8).  Echo session: fast 314,023, max 313,875.
      Per-message zstd -19: plain 557,058 (1.77x), with a trained
      112 KiB dictionary 329,267 (1.05x).  The session advantage shrinks
      as messages grow - dictionaries work better with more content -
      so the fair session result is 2.9x at 64 B and 1.05x at 1 KB.
Ninth hunt (2026-12-15): the same fair form at 10x the corpus
      (10,000 x 1 KB from enwik8).  Echo session: fast 3,188,614,
      max 3,187,916.  Per-message zstd -19: plain 5,725,599 (1.80x),
      with the 112 KiB dictionary 3,864,690 (1.21x).  The fair factor
      grows with corpus size (1.05x at 1 MB, 1.21x at 10 MB) as the
      capped dictionary runs out of reach, but stays far from 10x.
Tenth hunt (2026-12-15): executables, after auto began filtering
      them by default (SPEC 42).  vs zstd -22: binary.bin (ELF .so)
      112,459 vs 128,174 = 1.14x; /bin/bash 484,600 vs 546,647 = 1.13x.
      After the BIN-context follow-up (SPEC 43): binary.bin 110,364 =
      1.16x, /bin/bash 479,001 = 1.14x.
      This class used to LOSE to zstd -22 (elza+BCJ was -7% below it);
      the BCJ default flipped it to a win.  Still not 10x.
      Eleventh hunt (2026-12-15): objects and static archives, auto
      (now BCJ-filtered) vs zstd -22: libcrypto.a 12.2 MB 2,677,973 vs
      2,715,852 = 1.01x; gcrt1.o 771 vs 842 = 1.09x.  Parity again.
      Twelfth hunt (2026-12-15): integer time series (delta-friendly
      database/sensor columns) vs zstd -22: 2M monotone u64 timestamps
      (16 MB) numeric 2,516,275 vs 4,226,010 = 1.68x; 2M-value int32
      random walk (8 MB) 1,748,603 vs 2,298,325 = 1.31x.  numeric wins
      internally (auto picks it) but the factor vs zstd stays under 2x.
      Thirteenth hunt (2026-12-15): session overhead itself, 10 MB of
      1 KB messages: session max 3,187,916 vs single-stream max
      3,015,448 = +5.7% (session fast 3,188,614 vs single fast
      3,017,560, same +5.7%).  That is the measured price of independent
      per-message decodability - framing plus the reset of cross-message
      context - not a 21% tax (an earlier comparison mistakenly set the
      session against single-stream ppm).
      Fourteenth hunt (2026-12-15): structured binary classes vs
      zstd -22: Silesia osdb (database, 10 MB) auto 2,482,523 vs
      3,100,177 = 1.25x; Silesia xml (5.3 MB) 444,659 vs 453,209 = 1.02x.
      The 1-2x band again.
      Fifteenth hunt (2026-12-15): JSON and source code vs zstd -22:
      json.txt 25,165 vs 50,896 = 2.02x; 8 MB of generated JSONL
      450,416 vs 862,500 = 1.91x; source.txt 53,796 vs 56,141 = 1.04x.
      JSON is the best non-session class measured (schema repetition),
      source code is at parity.
      Sixteenth hunt (2026-12-15): SQL dump (3.4 MB of INSERT rows) auto
      223,072 vs zstd -22 405,934 = 1.82x.  Structured records keep
      landing at 1.8-2.0x.
      Seventeenth hunt (2026-12-15): base64 text (1.4 MB, MIME-style
      76-column wrap) auto 360,205 vs zstd -22 441,013 = 1.22x.
      Eighteenth hunt (2026-12-15): UTF-16LE text (800 KB, Windows-style
      wide chars) auto 45,474 vs zstd -22 48,165 = 1.06x.
      Bound (2026-12-15, bench/proof_impossible.py): a 10x ratio win needs
      zstd_size/10 >= source entropy.  On 200 KB of uniform random bytes
      the floor is exact (200,000 B) and the target is 20,002 B - a
      rigorous impossibility, and the same check fails on every corpus
      in the tree.  Ratio 10x can only exist where zstd is already 10x
      above entropy, which measured data does not contain; the honest
      hunt therefore continues on non-ratio dimensions (parallel
      throughput is the strongest).
      
## Measured, not adopted (recorded, not completion)

- PPM rescale threshold 1024: -0.04..-0.06%, speed neutral.
- PPM order 9 at the 16-128 MiB tier: -0.23% at 100 MB, -12% decode.
- SSE stage on the PPM symbol decision: not applicable (multi-symbol
  interval; the escape APM is the binary stage).
- PPM escape-APM blend (100 MB enwik8): 4 (shipped) 22,670,476;
  3 = 22,650,769 (-0.087%); 2 = 22,703,741 (+0.147%).  Blend 3 is the
  optimum but a 0.087% win does not justify a new profile id (it would
  change profile 32's streams).
