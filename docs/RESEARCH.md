# Research directions

This is the open research programme. The experiment ledger is
[SPEC.md](SPEC.md) and the goal contract is [OBJECTIVE.md](OBJECTIVE.md).
Nothing here counts until it is measured; entries say what is believed,
what has been tested and what is still unknown.

## Where the bits are

Measured on 256 KB enwik8 with elza (final parse, price units):

- distance coding 58.4%, literals 22.5%, length 14.3%, match flags 3.4%,
  rep flags and length 1.3%;
- matches cover 91.4% of bytes; a normal match costs 14.8 bits;
- distance price split: slot tree 30.5%, special bits 3.3%, direct high
  bits 42.1%, align 24.0%.

So the LZ distance price, not literals, is what separates elza from PPM.
Anything that makes distances cheaper without breaking decodability is
the largest lever on elza's ratio.

## Closed directions (evidence, not opinion)

- Rank-coded distances: undecodable. The hash-chain bucket at a match is
  a function of the distance being coded (SPEC 21).
- ROLZ/LZP backward-context parse: measured lower coverage (54% vs 93%
  greedy on 256 KB enwik8), parked (SPEC 22).
- CM mixing on elza literals: no size gain at 2-4x decode cost (SPEC 19).
- More distance states, lc/pb/lp sweeps, deeper match finder: all flat
  or worse (SPEC 16, 20, 33).
- Short rep, frontier length sampling, frontier width: flat or worse
  (SPEC 30-32).

## Live hypotheses

0. **PPM model quality.** Update exclusion is a 1.4-3.6% win and also
   removes work (decode 1.32 -> 1.98 MB/s on 8 MB enwik8). Order 7 helps
   large inputs but hurts small ones, so the order could scale with size
   like the geometry now does (threshold 16 MiB). The pool/table
   saturation point should be re-measured under the new model.

1. **Parse convergence.** The DP meters prices on a greedy path and then
   on its own path. More passes keep improving the parse (0.01-0.49% by
   8 passes, file-dependent) but individual files can regress, so the
   encoder keeps the best measured parse. The literal price split by
   state is integrated (SPEC 36); the length split was rejected. Open:
   can a better price model reach the 8-pass parse in 2 passes? A
   multi-state DP (K rep/state entries per position) was implemented and
   measured: +0.1-0.2% at 2 passes, but an extra pass is memory-free and
   nearly as good, so it is not integrated. A shallower match walk on
   early passes is size-neutral and 15-40% faster at 8 passes.
2. **Decode speed is the envelope bottleneck.** elza decodes at 25.7
   MB/s single-thread against zstd -19's 84.7 at similar size. The profile is
   flat: range renormalisation 21%, dec_bit ~39%, literal tree 11%, copy
   4%. A 2x decode win would matter more than another 0.5% of ratio.
3. **Table-driven token decoding.** Literature (LZHAM, Brotli) suggests
   replacing the serial binary chain for length/distance tokens with
   table-driven decoding (FSE/Huffman or a multi-bit arithmetic table).
   On a narrow OoO core like Cortex-A72 the relative win may be larger
   than on x86. The risk is a 1-3% ratio loss; the fast tier already
   owns the zstd-class speed point, so the trade has to be measured.
4. **Fast tier decode.** zfast decodes at 230-350 MB/s against zstd's
   ~600. Many restructuring attempts are recorded as rejected (the
   SPEC rounds around lines 2428-2546). Remaining ideas: literal-stream layout, wider rANS states.
5. **Preprocessing.** BCJ filters (x86/ARM/ARM-Thumb/ARM64) exist for
   the auto/bin/max/zfast paths but the elza profile does not use them. Delta filters for numeric data are
   cheap at decode. Expected 0-3% typical, more on executables and
   images.

## Literature worth reading

- 7-Zip history: the LZMA model barely changed after 2001; later work
  was match finders, encode/decode implementation and filters. Expect
  decoder engineering, not a model rewrite, to move the needle.
- Brotli (RFC 7932): context maps, context modes, near-rep distances,
  a static dictionary.
- zstd's optimal parser (zstd_opt.c): decode-cost-aware prices, a
  per-sequence penalty, offset penalties.
- LZHAM: LZMA-like ratio with 1.5-8x faster decode by trading model
  update rate and using table-driven literals.
- Zopfli: iterative re-pricing for deflate.
- FOT (frequency-ordered tokenization): a text transform reporting
  2.24 pp better xz size on enwik8.

Sources and URLs are in the session notes; the durable ones are the
RFCs and the published code.

## Unresolved questions

- Is the elza decode cost dominated by the range coder dependency chain
  or by model cache misses? The profile says the former, but no
  experiment has tried a multi-bit arithmetic decode table end to end.
- Can the DP reach its converged parse in fewer passes by blending the
  last two price sets instead of replacing them?
- Would a PPM model over LZ residual (LZP + PPM) beat both on text at
  an acceptable decode cost? Untested; PPM-lite leads by default (the
  `long` profile is smaller on large text) and MCM-class hybrids are
  10x slower.
