# 4-lane NEON-style rANS — FAILED (bit-order invariant not satisfied)

`nr2.c` implements four-lane rANS with power-of-two frequencies (2/4/8)
derived from the already-decoded previous 16 KB block, variable-bit renorm,
explicit per-lane bit counts, and a reverse bit reader. Zero model bytes on
the wire. Header parsing and state placement were fixed during debugging.

## Measured

```
telemetry.txt raw=177500 enc=157388 ok=0 encode=39.18 MB/s decode=31.55 MB/s
tele2.txt     raw=373835 enc=330317 ok=0 encode=39.21 MB/s decode=32.12 MB/s
text.txt      raw=400000 enc=359375 ok=0 encode=36.88 MB/s decode=32.97 MB/s
binary.bin    raw=300000 enc=279280 ok=0 encode=36.53 MB/s decode=32.36 MB/s
random.bin    raw=200000 enc=203165 ok=0 encode=35.48 MB/s decode=31.87 MB/s
```

All corpora fail byte-exact round-trip. Output is only slightly smaller than
raw and far larger than zstd -19 (157,388 B vs 24,134 B on telemetry). The
interleaved forward bit writer / reverse bit reader invariant is still wrong;
fixing it requires further redesign. Core unchanged.
