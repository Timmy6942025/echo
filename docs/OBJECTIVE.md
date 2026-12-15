# The Echo objective: win the envelope, not one benchmark

Written 2026-12-14.  This is the standing contract for Echo's development.
`docs/SPEC.md` is the experiment ledger; this file is the goal and the rules
for what counts as progress.

## Mission

Make Echo a genuine successor to zstd across the dimensions people actually
choose a compressor for - ratio, encode speed, decode speed, memory, latency,
parallelism, streaming, small inputs, embedded targets, resilience and format
stability - rather than a specialist that wins a ratio benchmark on a handful
of corpora and loses everywhere else.

The ambition, per dimension (directional; not a promise):

| dimension | ambition |
|---|---|
| compression ratio | significantly better |
| compression speed | significantly faster |
| decompression speed | significantly faster |
| memory usage | substantially lower |
| latency | lower |
| multithreading | better scaling |
| streaming | better throughput and latency |
| small files | less overhead |
| embedded hardware | excellent performance |
| error resilience | better recovery |
| compatibility | stable, reliable format |

The 10x stretch: on *selected* workloads, 10x better in one dimension (e.g.
10x compression efficiency or 10x decode speed at matched size) and half the
memory.  These are research targets, never universal claims.  What makes a
compressor interesting is the workloads where it is dramatically better.

## The improvement contract

No change is accepted on one number.  Every claim must survive:

1. **Exact sizes** on the standard corpora (Canterbury, Calgary, Silesia,
   enwik8) and the project scorecard - never a single dataset.
2. **CPU arbitrated by Ir** (cachegrind), wall time reported for the shipped
   binary; **memory by VmHWM**, not estimates.
3. **Correctness**: roundtrip on multiple inputs, identity samples,
   `make test`, and UBSAN/valgrind (ASAN cannot run on this host) for any new
   parsing or decoding code.
4. **No silent regressions**: any loss on any corpus or dimension must be
   stated as part of an explicit, measured trade-off.  A ratio win that costs
   10x encode, or a speed win that costs 5x memory, is a trade, not an
   improvement.
5. **A zstd comparison** at an equivalent setting (level, threads, memory
   budget), not just "better than before".
6. **Reproducibility**: the command that produced the number goes in the
   ledger entry.
7. **Rejections are recorded with numbers** in `docs/SPEC.md`.  A negative
   result that closes a direction is progress.

## Experimental branch policy

- The working tree is a git repo: `master` is always the verified state;
  ambitious changes live on the `experiment` branch and merge only after the
  improvement contract is satisfied.
- Larger labs live outside the tree in `/home/timmy/tmpbuild/<name>/`; only
  measured wins are integrated.
- Wire compatibility is kept for shipped profiles: old streams must decode,
  and defaults stay byte-identical unless a new profile/codec id is used.
- The architecture is not sacred.  If replacing a component yields a large
  win, the question is "how much better does Echo get", not "how do we
  preserve today's Echo".

## Where Echo stands (measured, 2026-12-14)

Ahead: ratio on all standard corpora vs zstd's best point (Canterbury -20.8%,
Calgary -12.8%, Silesia -8.7%, enwik8 -10.3%, enwik9 -11.2% with `ppmv2`),
parallel decode (1,093 MB/s vs 388 at 4 threads), large-input memory
(enwik8 334 MB vs 850 MB at zstd -22), streaming/session features.

Behind or mixed: CM encode and decode speed (0.2-0.7 MB/s vs zstd -19's
1.3 encode / 84.7 decode), fast-tier decode (~230-350 vs ~600 MB/s),
small-input RSS at 64 KiB and below, and the general-purpose level ladder
(zstd offers one tool at every speed; Echo is a family of profiles).

This is the gap the program below is for.

## Current program (open fronts)

- **P1 - match/distance structure.**  Distance coding is 58% of elza's bits.
  Forward-hash-chain rank coding was measured and is undecodable (the bucket
  at a match is a function of the distance being coded); ROLZ/LZP-style
  backward-context indexing is the decodable relative, but its greedy parse
  covers 54% of enwik8 bytes vs 93% for the forward index (SPEC 22), so it is
  parked.  Distance coding itself is within ~1.5 bits/match of its empirical
  entropy (align/low bits are exactly uniform).
- **P2 - decode speed of the CM tier.**  The profile is flat: the model
  itself is the cost.  Moving this needs a different coder or model
  structure, not a hot-spot patch.
- **P3 - fast tier.**  zfast is competitive on size but behind on decode
  throughput; the container is already parallel.
