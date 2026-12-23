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
32 MB pool above, and 2^22 pairs / 128 MB pool / order 10 above 128 MiB. Update exclusion (only contexts at or above the order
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

## Aurora (src/aurora2.c)

LZ77 + context-modeled static Huffman, the fast high-ratio point
(`aurora[:KB]`, block codec 5, AUR2 container: 16-byte file header +
8-byte block headers, 8 MB blocks, raw fallback):

- match finder: bt4 binary tree, forward DP optimal parse (3 iterations,
  token penalty 16, max match 4096), 4 repeat offsets;
- distances: 2-slot/pow2 coding, 4 contexts by length bucket;
- lengths: 4 contexts by previous length bucket;
- literals: 16 contexts from a char-class map (or a learned 256-byte
  cmap trial on the final tokens, whichever is smaller);
- entropy: flat-table Huffman (literal maxlen 11, sequence maxlen 9).

The decoder is two-phase chunked (1024 tokens per chunk, 64-bit packed
tokens, 3-token prefetch of the next match source, conditional refill
before distance, literal refill threshold 16). On 8 MB enwik8 it is
2,368,945 B (zstd -19 2,365,824) at 11.96 Ir/byte, 94-95 MB/s median
in-process CPU decode (best 105.5 MB/s) on the shared Pi; text.txt
43,936 B at 228-261 MB/s (SPEC 61).

`aurora:fast` (SPEC 65) is the encode-speed preset on the same AUR2
format and decoder: greedy depth 8 / nice 32 / hashbits 18, DP depth 48 /
nice 128 / hashbits 18, a 29-entry length candidate list, tail 1, and an
adaptive DP pass count (1 pass for text-like blocks with >=90% printable
ASCII/whitespace, 2 passes for binary blocks, where the greedy price
model is a poor fit).  Pure optimizations shared with the default preset:
8-byte match extension in the bt4 insert and path-free DP backtracking
(no 32 MB path array; tokens are reversed in place).  On 8 MB enwik8
`aurora:fast` is 2,380,221 B (+0.48%) at 44.3 s wall median / 33.28 s CPU
median (default 78.28 s CPU on the same box; SPEC 61's 231 s wall under
load 12-14), decode 110.97 MB/s median CPU (13.04 Ir/byte for the fast
stream vs 11.96); text.txt 44,006 B (+0.16%) at 0.916 s CPU median.
Default `aurora` streams are byte-identical.

## zfast (src/zfast.c)

LZ + canonical Huffman / rANS / tANS fast tier, the fast speed point
(230-350 MB/s decode against zstd -1's ~600). The opt-in `zfblk`
container is block-parallel.

## Helix v5 block container (src/cli.c, profile 22 version 5)

Opt-in `helix:KB[:zf4|elza|cm[:DICT_KB[:z]]]`. A 20-byte header carries
the version (5), flags, entropy-layer id, block size, sub-block count,
shared dictionary length and a reserved model-seed length; a manifest of
`{codec, bflags, varint enc_len, varint raw_len}` entries follows, then
the shared dictionary store (raw or ZF4-compressed) and the sub-block
payloads. Sub-blocks are independently decodable: codec 1 is ZF4 (static
entropy layer), codec 3 is elza and codec 2 is CM/MAX (range-coded, fresh
model per block, optionally warmed from the shared dictionary). The
dictionary is a prefix of the original data stored once; sub-blocks cover
the rest. v1/v2 block containers and zfblk v1 are untouched. On 8 MB
enwik8 `helix:1024` is 3,207,629 B (+0.343% vs zfast) and decodes with
4.33x critical-path scaling on 4 threads (SPEC 52).

## Session and transport (src/session.c, src/proto.c)

ESP/2 framing: sequence numbers, a reorder window, CRC32C plus periodic
digests, explicit resync, XOR FEC. This is the layer that makes a
persistent predictor usable on unreliable links.

## Choosing a profile

- small input: `auto` (trials choose the codec);
- large text, ratio: `auto` (PPM), `long` for very large inputs;
- large input, ratio with usable decode speed: `elzai:KB` (optionally
  `:N` passes);
- high-ratio at ~100 MB/s decode: `aurora` (8 MB blocks; `aurora:KB`
  for smaller blocks); `aurora:fast` for faster encode at +0.51% on
  8 MB enwik8;
- speed: `zfast`, `zf4`; parallel turbo is the `encpt`/`decpt`
  command, not a profile;
- structured records: `nci`; executables: `bin`.
