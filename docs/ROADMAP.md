# Roadmap

Priorities follow [OBJECTIVE.md](OBJECTIVE.md): potential size of the
win, probability of getting it, whether it addresses a fundamental
bottleneck, and portability. Current bottlenecks are decode speed of
the ratio-optimal tiers and the elza parse/ratio gap on large inputs.

## Now

1. **elza decode speed.** 24 MB/s single-thread vs zstd -19's 84.7 at
   similar size. The profile is flat (range coder chain, literal tree),
   so the next experiments are structural: a multi-bit arithmetic decode
   table for length/distance tokens, and a literal decode that halves
   the dependent lookup chain. Gate: +20% decode at <= 1% size loss.
2. **elza parse quality.** The DP converges slowly (0.2-0.5% from 2 to
   8 passes). Try state-conditioned prices and exact tree prices to
   reach the converged parse in 2 passes. Gate: 8-pass size at 2-pass
   encode cost.
3. **Fast tier decode.** zfast 230-350 MB/s vs zstd ~600. Remaining
   ideas are layout changes (literal streams, wider rANS states). Gate:
   +15% decode at equal size.

## Next

4. **ARM64 BCJ for the elza path.** The CM family has BCJ filters; the
   elza container path does not apply one. Cheap at decode, 0-3% on
   mixed data, more on executables.
5. **Delta filters for numeric data.** Trivial decode cost, large wins
   on sensor/tabular data (the numeric profile already shows 2x on
   sensor streams).
6. **PPM + LZ hybrid probe.** LZP front end before PPM-lite on text.
   Expected 3-8% ratio, decode cost unknown. Prototype before
   committing.

## Watch

- Table-driven entropy coding for the middle tier (LZHAM-style). Big
  effort, large speed payoff, real ratio risk.
- Block-level codec switching with better predictors (the current
  `auto` trial already does this).
- Neural predictors: out of reach on the Pi 4B, keep for a future port.

## Done recently

- Literal DP prices split by matched-literal state (SPEC 36).
- Branchless range-decoder step: +10-47% elza decode wall at +0.04% Ir,
  streams identical (SPEC 35).
- elza DP best-of retention and the `elzai:KB:N` pass knob (SPEC 34).
- Match-copy vectorization, DP ring buffer, DP record shrink, word
  match extension, table-driven probability update (SPEC 23-29).
- PPM decode speed rounds 1-3, `long` and `nci` profiles, block-parallel
  elza encode, `elzaf` fast encode.
