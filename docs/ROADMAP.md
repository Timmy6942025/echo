# Roadmap

Priorities follow [OBJECTIVE.md](OBJECTIVE.md): potential size of the
win, probability of getting it, whether it addresses a fundamental
bottleneck, and portability.  The current mission is the architectural
programme in [ARCHITECTURE.md](ARCHITECTURE.md); the goal ledger is
[GOALS.md](GOALS.md).

## Now (active focus)

1. **B1 Aurora - Brotli-class LZ77 + context-modeled static entropy.**
   The biggest envelope hole: Echo has no fast high-ratio tier (elza is
   zstd -19-class size at 24 MB/s decode; Brotli q11 is 2.29 MB at 81 MB/s
   on 8 MB enwik8).  Gate: <= 2,400,000 B on the 8 MB enwik8 slice at
   >= 100 MB/s single-thread decode, and <= zstd -19 on `text.txt` at
   >= 150 MB/s, exact roundtrip.
2. **B5 Envelope selector.**  Turn the profile portfolio into a coherent
   `auto`/level interface that beats zstd at every speed/ratio budget
   point on the standard corpora, including small inputs and streaming.
   Gate: >= 90% of budget points won on the 42-file portfolio, no
   correctness regressions.
3. **B0 Research infrastructure (support).**  Core-pinned reproducible
   benchmark matrix, thermal logging, Tear PTB1 block-independence and
   structured corruption properties, and an experiment ledger entry for
   every prototype.

## Parked (revisit after B1/B5)

- **B2 Prism** - reversible structured-data transforms (JSON/JSONL, CSV,
  SQL, logs, telemetry).
- **B3 Crystal** - semi-static / two-pass CM or PPM + rANS.
- **B4 Helix** - v5 block format with independently decodable sub-blocks
  and a shared dictionary/model seed.
- **B6 Neural mixer** - tiny quantized MLP or nonlinear SSE stage.

## Watch

- Table-driven entropy coding for the middle tier (LZHAM-style). Big
  effort, large speed payoff, real ratio risk.
- Block-level codec switching with better predictors (the current
  `auto` trial already does this).
- Neural predictors: out of reach on the Pi 4B, keep for a future port.

## Done recently

- Literal DP prices split by matched-literal state (SPEC 36).
- Branchless range-decoder step: +22% shipped elza decode (lab A/B
  +10..47% across data types) at +0.04% Ir, streams identical (SPEC 35).
- elza DP best-of retention and the `elzai:KB:N` pass knob (SPEC 34).
- Match-copy vectorization, DP ring buffer, DP record shrink, word
  match extension, table-driven probability update (SPEC 29).
- PPM decode speed rounds 2-3 (round 1 was held), `long` and `nci`
  profiles, block-parallel elza encode, `elzaf` fast encode.
