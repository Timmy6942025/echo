| codec | corpus | bytes | encode s | wall s | roundtrip |
|---|---|---:|---:|---:|---|
| core baseline | binary.bin | 133,527 | 1.951 | 1.968 | byte-exact |
| core baseline | telemetry.txt | 14,247 | 0.973 | 0.983 | byte-exact |
| core baseline | text.txt | 42,638 | 2.330 | 2.343 | byte-exact |
| final variant | binary.bin | 123,598 | 2.070 | 2.085 | byte-exact |
| final variant | telemetry.txt | 14,321 | 1.050 | 1.061 | byte-exact |
| final variant | text.txt | 43,313 | 2.529 | 2.541 | byte-exact |
| zstd -19 | binary.bin | 128,174 | 0.375 | 0.375 | byte-exact |
| zstd -19 | telemetry.txt | 24,134 | 0.446 | 0.446 | byte-exact |
| zstd -19 | text.txt | 44,173 | 0.394 | 0.394 | byte-exact |
