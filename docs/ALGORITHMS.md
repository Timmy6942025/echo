# Algorithms

A map of the codec family and the design decisions behind it. The wire
format and every experiment are in [SPEC.md](SPEC.md); this file is the
short explanation.

## The one idea

Both ends run the same predictor, so no model, dictionary or statistics
are transmitted. Only residual bits go on the wire. That is why Echo
streams cheaply across messages: there is no per-frame model to learn or
send. It is also why decode is CPU-bound: the decoder runs the model.

## The predictor (src/echo.c)

A fixed-point context-mixing model. Eighteen model inputs (byte orders,
match model, position and sparse contexts), a logistic mixer, and two
APM/SSE stages. All arithmetic is integer, and encoder and decoder run
the identical code path, so a one-bit difference is impossible by
construction rather than by convention.

Cost: O(bits x models) per byte, the slowest profile. It is the
small-input and binary specialist.

## PPM (src/ppm_lite.c)

Byte-level PPM with escape coding, exclusion, an APM on the escape
decision, a hash context table and a pooled symbol store. No model
bytes on the wire. The profile scales with the declared input size:
order 6 / 2^20 pairs / 8 MB pool below 16 MiB, order 8 / 2^21 pairs /
32 MB pool above, and 2^22 pairs / 128 MB pool above 128 MiB (the long
profile's geometry). Update exclusion (only contexts at or above the order
that coded a byte learn it) makes the model both smaller and faster,
since the skipped updates are work not done. This is the best default
on text.

Cost: O(order) hash lookups per byte. Serial by nature.

## elza (src/elza.c)

LZ77 with a binary arithmetic coder, LZMA-style model:

- literals: 8-bit tree conditioned on the previous byte (lc=5), with
  matched-literal coding after a match;
- lengths: low/mid trees conditioned on position state, high tree plain;
- distances: 6-bit slot tree conditioned on length, special low trees,
  raw direct high bits, modeled align bits;
- four repeat offsets, with the LZMA-style state machine (12 states).

Parsing is two-stage. A greedy pass meters the real prices, then a
shortest-path DP over (literal | rep match | normal match) parses the
whole block. Each pass re-meters prices on its own parse; the encoder
keeps the parse with the smallest exact encoded size, so more passes
never lose on size. The pass count is a runtime knob, `elzai:KB:N`
(1..16, default 2; `elzaf` defaults to 1), and encode time scales with
it, so the default is not the maximum.

Cost: encode O(n x depth x passes), decode O(n) with a serial range
coder. Encode is the slow side (0.01-0.07 MB/s, batch use); decode is
25.7 MB/s on the Pi 4B single-thread (1 MB enwik8, `elzai:1024`,
LTO+PGO).

## zfast (src/zfast.c)

LZ + canonical Huffman / rANS / tANS fast tier, the fast speed point
(230-350 MB/s decode against zstd -1's ~600). The opt-in `zfblk`
container is block-parallel.

## Session and transport (src/session.c, src/proto.c)

ESP/2 framing: sequence numbers, a reorder window, CRC32C plus periodic
digests, explicit resync, XOR FEC. This is the layer that makes a
persistent predictor usable on unreliable links.

## Choosing a profile

- small input: `auto` (trials choose the codec);
- large text, ratio: `auto` (PPM), `long` for very large inputs;
- large input, ratio with usable decode speed: `elzai:KB` (optionally
  `:N` passes);
- speed: `zfast`, `zf4`; parallel turbo is the `encpt`/`decpt`
  command, not a profile;
- structured records: `nci`; executables: `bin`.
