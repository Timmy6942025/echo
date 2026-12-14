# Block-static 16-bit coder with shared-derived frequencies — RESULT

Implemented in `ts16.c`: a block-static range/tANS-style byte coder with
M=16384 frequencies. Each block's frequency table is derived from the raw
bytes of the preceding block, which both endpoints have already decoded, so
**zero model bytes are transmitted**. The first block uses a fixed smoothed
table. Both blocks and the range-coder state are carried across boundaries;
byte-exact round trips pass.

## Measured (Pi 4B, -O3 -march=native -flto, in-process)

| corpus | raw | encoded | zstd -19 | encode | decode | round-trip |
|---|---:|---:|---:|---:|---:|:--:|
| telemetry.txt | 177,500 | 128,575 | 24,134 | 12.6 MB/s | 7.5 MB/s | PASS |
| tele2.txt | 373,835 | 254,038 | 75,792 | 11.6 MB/s | 11.8 MB/s | PASS |
| text.txt | 400,000 | 284,277 | 44,173 | 10.9 MB/s | 11.2 MB/s | PASS |
| binary.bin | 300,000 | 262,840 | 128,174 | 9.4 MB/s | 8.5 MB/s | PASS |
| random.bin | 200,000 | 200,050 | 200,019 | 8.4 MB/s | 9.0 MB/s | PASS |

With 16 KB blocks: telemetry 111,287 B, tele2 243,496 B, text 275,465 B —
still far larger than zstd.

## Verdict

Byte-exact and zero model bytes, but **worse than zstd on both size and
speed**. The shared-derived table cannot model field-level structure the way
Echo's online predictor or zstd's trained dictionary can; it only captures a
smooth order-0 histogram, leaving ~0.6–0.7 bytes/byte on structured data. The
block-local arithmetic coder also stays around 9–13 MB/s, below zstd -1's
CLI 13–29 MB/s and far below its in-process 90–122 MB/s.

This design does not close the gap. Core files were not modified.
