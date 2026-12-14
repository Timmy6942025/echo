| codec | corpus | bytes | encode s | wall s | roundtrip |
|---|---|---:|---:|---:|---|
| core (16:23 snapshot) | binary.bin | 134,251 | 1.819 | 1.827 | byte-exact |
| core (16:23 snapshot) | telemetry.txt | 14,276 | 0.886 | 0.900 | byte-exact |
| core (16:23 snapshot) | text.txt | 42,956 | 2.133 | 2.143 | byte-exact |
| recommended variant | binary.bin | 124,350 | 1.930 | 1.945 | byte-exact |
| recommended variant | telemetry.txt | 14,341 | 0.948 | 0.954 | byte-exact |
| recommended variant | text.txt | 43,400 | 2.298 | 2.307 | byte-exact |
| zstd -19 | binary.bin | 128,174 | 0.388 | 0.388 | byte-exact |
| zstd -19 | telemetry.txt | 24,134 | 0.452 | 0.452 | byte-exact |
| zstd -19 | text.txt | 44,173 | 0.399 | 0.399 | byte-exact |
