| codec | corpus | bytes | encode s | wall s | roundtrip |
|---|---|---:|---:|---:|---|
| core (16:23 snapshot) | binary.bin | 134,251 | 1.830 | 1.840 | byte-exact |
| core (16:23 snapshot) | telemetry.txt | 14,276 | 0.890 | 0.896 | byte-exact |
| core (16:23 snapshot) | text.txt | 42,956 | 2.188 | 2.197 | byte-exact |
| rebased variant | binary.bin | 123,883 | 1.941 | 1.950 | byte-exact |
| rebased variant | telemetry.txt | 14,366 | 0.946 | 0.953 | byte-exact |
| rebased variant | text.txt | 43,571 | 2.299 | 2.317 | byte-exact |
| zstd -19 | binary.bin | 128,174 | 0.377 | 0.377 | byte-exact |
| zstd -19 | telemetry.txt | 24,134 | 0.447 | 0.447 | byte-exact |
| zstd -19 | text.txt | 44,173 | 0.394 | 0.394 | byte-exact |
