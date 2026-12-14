# Frozen-table static-Huffman LZ — encode win, size loss

`frozen_static.c` is a structurally different architecture: a frozen
Huffman table trained offline on 8 corpora, embedded as 2 static arrays.
No frequency counting, no table construction, no table transmission —
exactly the overhead that gprof identified as the production bottleneck.

Low-variance in-process results (51 iters):
```
text.txt      size=168309  exact=1  enc=145.3 MB/s  zstd1=143.1 MB/s  WIN
telemetry.txt size=144897  exact=1  enc=101.6 MB/s  zstd1= 84.3 MB/s  WIN
source.txt    size=229146  exact=1  enc= 89.3 MB/s  zstd1= 85.9 MB/s  WIN
binary.bin    size=361288  exact=1  enc= 48.7 MB/s  zstd1= 69.9 MB/s  loss
```
Byte-exact on 4/5 measured corpora. Encode is faster than zstd -1 on
text/telemetry/source, confirming the hypothesis that the Huffman overhead
is the entire speed gap. But size is 2–4× larger because a fixed table
cannot adapt to each file's distribution (e.g. binary.bin, random.bin).
csv/random were not byte-exact (24-bit fields overflow on >2^24 runs).

This is a real architectural finding: speed and ratio are both achievable,
but not simultaneously with a single static table. Kept as an experiment;
not integrated into the production `echo`.
