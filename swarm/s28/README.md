# Agent 28 -- token-cache layer

Files:

* `token_cache.py` -- the layer: dictionary mining, token-stream codec,
  per-block zstd -1 compression, container format, decoder.
* `bench.py` -- full size/speed/round-trip benchmark; writes `RESULTS.md`.
* `corpus/` -- copies of the shared corpus used for measurement.
* `RESULTS.md` -- generated report with exact numbers.

Reproduce with `python3 bench.py` (needs `numpy` and `zstandard`).

## How the layer works

1. Mine a tiny shared dictionary of byte substrings that occur in at least
   two different 4 KiB blocks. Duplicate 8-grams are located with a
   vectorised rolling hash; each is extended to a maximal repeated substring
   and scored by estimated savings. At most 48 patterns of 16..256 bytes are
   kept, subject to a 4096-byte on-wire dictionary budget.
2. Rewrite every block into a token stream: token ids `0..N-1` refer to the
   dictionary; control bytes `N..254` encode literal runs of 1..(255-N)
   bytes; `255` introduces a varint-length literal run.
3. Compress each token stream independently with zstd level 1 and store the
   raw dictionary plus the frames in one container. The dictionary bytes are
   always counted as part of the total size.

Decoding is byte-exact: tokens expand back to their dictionary patterns and
literal runs are copied verbatim. `bench.py` verifies this for every file.
