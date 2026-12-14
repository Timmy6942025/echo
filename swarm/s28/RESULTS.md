# Token-cache layer results

All sizes are bytes. **Dictionary bytes are included in every total.**
Timings are CPU `process_time`, median of 2 runs (host is heavily loaded;
wall-clock is unreliable). Throughput = MiB of original data per CPU second.

Configuration: block size 4,096 B; token dictionary budget 4,096 B; at most 48 entries; patterns 16..256 bytes; inner codec zstd level 1.

## Size comparison (dictionary bytes counted)

| file | original | tokens | tok dict | layer total | zstd-1/blk | zstd-1 whole | zstd+dict total (dict bytes) | layer vs zstd1/blk | layer vs zstd+dict |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| logs.txt | 701,136 | 48 | 1,020 | 170,269 | 193,575 | 160,960 | 168,662 | 0.880 | 1.010 |
| csv.txt | 804,026 | 0 | 23 | 330,579 | 327,634 | 324,564 | 329,729 | 1.009 | 1.003 |
| json.txt | 386,700 | 48 | 1,021 | 76,536 | 72,536 | 63,188 | 68,358 | 1.055 | 1.120 |
| tele2.txt | 373,835 | 48 | 1,082 | 107,728 | 106,749 | 92,550 | 100,570 | 1.009 | 1.071 |
| telemetry.txt | 177,500 | 48 | 934 | 39,475 | 34,076 | 32,443 | 36,639 | 1.158 | 1.077 |
| source.txt | 300,000 | 23 | 4,117 | 103,639 | 98,916 | 72,162 | 73,850 | 1.048 | 1.403 |
| text.txt | 400,000 | 26 | 4,106 | 157,832 | 155,873 | 55,349 | 57,797 | 1.013 | 2.731 |
| english.txt | 103,506 | 48 | 1,138 | 77,555 | 76,199 | 73,892 | 73,716 | 1.018 | 1.052 |
| segments.bin | 400,000 | 0 | 23 | 367,886 | 366,729 | 399,752 | 397,862 | 1.003 | 0.925 |
| binary.bin | 300,000 | 48 | 929 | 181,935 | 181,682 | 159,024 | 155,531 | 1.001 | 1.170 |
| bitstream.bin | 400,000 | 0 | 23 | 353,005 | 352,477 | 365,333 | 322,958 | 1.001 | 1.093 |
| numeric.bin | 1,068,890 | 1 | 40 | 242,222 | 236,738 | 279,185 | 244,372 | 1.023 | 0.991 |
| random.bin | 200,000 | 0 | 23 | 200,856 | 200,490 | 200,015 | 201,814 | 1.002 | 0.995 |

## Speed comparison (CPU seconds, median of 2)

| file | mine (one-time) | layer encode | layer decode | zstd-1/blk enc | zstd-1/blk dec | zstd-1 whole enc | layer enc MiB/s | zstd-1 whole MiB/s |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| logs.txt | 1.096 | 0.208 | 0.033 | 0.011 | 0.005 | 0.010 | 3.2 | 69.9 |
| csv.txt | 0.901 | 0.029 | 0.016 | 0.016 | 0.005 | 0.016 | 26.9 | 47.1 |
| json.txt | 0.599 | 0.135 | 0.018 | 0.005 | 0.002 | 0.004 | 2.7 | 97.6 |
| tele2.txt | 0.596 | 0.083 | 0.013 | 0.006 | 0.002 | 0.006 | 4.3 | 63.5 |
| telemetry.txt | 0.349 | 0.047 | 0.008 | 0.002 | 0.001 | 0.002 | 3.6 | 112.3 |
| source.txt | 0.424 | 0.061 | 0.006 | 0.004 | 0.002 | 0.003 | 4.7 | 93.2 |
| text.txt | 0.551 | 0.079 | 0.007 | 0.006 | 0.002 | 0.002 | 4.9 | 153.4 |
| english.txt | 0.169 | 0.022 | 0.002 | 0.002 | 0.001 | 0.001 | 4.4 | 77.5 |
| segments.bin | 0.252 | 0.009 | 0.005 | 0.006 | 0.003 | 0.002 | 43.8 | 198.1 |
| binary.bin | 0.361 | 0.066 | 0.006 | 0.006 | 0.002 | 0.004 | 4.4 | 69.6 |
| bitstream.bin | 0.362 | 0.013 | 0.004 | 0.009 | 0.002 | 0.008 | 29.9 | 48.0 |
| numeric.bin | 1.151 | 0.033 | 0.017 | 0.020 | 0.009 | 0.016 | 30.7 | 64.9 |
| random.bin | 0.133 | 0.002 | 0.002 | 0.001 | 0.000 | 0.001 | 82.1 | 336.1 |

## Round-trip verification

| file | token-cache | zstd -1 | zstd + dict |
|---|---|---|---|
| logs.txt | PASS | PASS | PASS |
| csv.txt | PASS | PASS | PASS |
| json.txt | PASS | PASS | PASS |
| tele2.txt | PASS | PASS | PASS |
| telemetry.txt | PASS | PASS | PASS |
| source.txt | PASS | PASS | PASS |
| text.txt | PASS | PASS | PASS |
| english.txt | PASS | PASS | PASS |
| segments.bin | PASS | PASS | PASS |
| binary.bin | PASS | PASS | PASS |
| bitstream.bin | PASS | PASS | PASS |
| numeric.bin | PASS | PASS | PASS |
| random.bin | PASS | PASS | PASS |

## Detailed per-file numbers

### logs.txt

- original: 701,136 bytes
- token dict: 48 entries, 949 raw bytes, 1,020 bytes on wire (headers + length bytes + patterns)
- token-cache blocks payload: 169,249 bytes; whole container: 170,269 bytes (ratio 0.2428)
- zstd -1 per-block: 193,575 bytes (ratio 0.2761)
- zstd -1 whole file: 160,960 bytes (ratio 0.2296)
- zstd dictionary: 4,096 bytes; compressed: 164,566 bytes; total: 168,662 bytes (ratio 0.2406)
- times (s): mine 1.0963, layer enc 0.2081, layer dec 0.0326, zstd-1/blk enc 0.0111, zstd-1 whole enc 0.0096
- throughput (MiB/s): layer enc 3.2, zstd-1 whole enc 69.9

### csv.txt

- original: 804,026 bytes
- token dict: 0 entries, 0 raw bytes, 23 bytes on wire (headers + length bytes + patterns)
- token-cache blocks payload: 330,556 bytes; whole container: 330,579 bytes (ratio 0.4112)
- zstd -1 per-block: 327,634 bytes (ratio 0.4075)
- zstd -1 whole file: 324,564 bytes (ratio 0.4037)
- zstd dictionary: 4,096 bytes; compressed: 325,633 bytes; total: 329,729 bytes (ratio 0.4101)
- times (s): mine 0.9013, layer enc 0.0285, layer dec 0.0160, zstd-1/blk enc 0.0164, zstd-1 whole enc 0.0163
- throughput (MiB/s): layer enc 26.9, zstd-1 whole enc 47.1

### json.txt

- original: 386,700 bytes
- token dict: 48 entries, 950 raw bytes, 1,021 bytes on wire (headers + length bytes + patterns)
- token-cache blocks payload: 75,515 bytes; whole container: 76,536 bytes (ratio 0.1979)
- zstd -1 per-block: 72,536 bytes (ratio 0.1876)
- zstd -1 whole file: 63,188 bytes (ratio 0.1634)
- zstd dictionary: 4,096 bytes; compressed: 64,262 bytes; total: 68,358 bytes (ratio 0.1768)
- times (s): mine 0.5992, layer enc 0.1352, layer dec 0.0178, zstd-1/blk enc 0.0045, zstd-1 whole enc 0.0038
- throughput (MiB/s): layer enc 2.7, zstd-1 whole enc 97.6

### tele2.txt

- original: 373,835 bytes
- token dict: 48 entries, 1,011 raw bytes, 1,082 bytes on wire (headers + length bytes + patterns)
- token-cache blocks payload: 106,646 bytes; whole container: 107,728 bytes (ratio 0.2882)
- zstd -1 per-block: 106,749 bytes (ratio 0.2856)
- zstd -1 whole file: 92,550 bytes (ratio 0.2476)
- zstd dictionary: 4,096 bytes; compressed: 96,474 bytes; total: 100,570 bytes (ratio 0.2690)
- times (s): mine 0.5956, layer enc 0.0835, layer dec 0.0127, zstd-1/blk enc 0.0061, zstd-1 whole enc 0.0056
- throughput (MiB/s): layer enc 4.3, zstd-1 whole enc 63.5

### telemetry.txt

- original: 177,500 bytes
- token dict: 48 entries, 863 raw bytes, 934 bytes on wire (headers + length bytes + patterns)
- token-cache blocks payload: 38,541 bytes; whole container: 39,475 bytes (ratio 0.2224)
- zstd -1 per-block: 34,076 bytes (ratio 0.1920)
- zstd -1 whole file: 32,443 bytes (ratio 0.1828)
- zstd dictionary: 4,096 bytes; compressed: 32,543 bytes; total: 36,639 bytes (ratio 0.2064)
- times (s): mine 0.3490, layer enc 0.0469, layer dec 0.0082, zstd-1/blk enc 0.0021, zstd-1 whole enc 0.0015
- throughput (MiB/s): layer enc 3.6, zstd-1 whole enc 112.3

### source.txt

- original: 300,000 bytes
- token dict: 23 entries, 4,071 raw bytes, 4,117 bytes on wire (headers + length bytes + patterns)
- token-cache blocks payload: 99,522 bytes; whole container: 103,639 bytes (ratio 0.3455)
- zstd -1 per-block: 98,916 bytes (ratio 0.3297)
- zstd -1 whole file: 72,162 bytes (ratio 0.2405)
- zstd dictionary: 4,096 bytes; compressed: 69,754 bytes; total: 73,850 bytes (ratio 0.2462)
- times (s): mine 0.4239, layer enc 0.0605, layer dec 0.0065, zstd-1/blk enc 0.0044, zstd-1 whole enc 0.0031
- throughput (MiB/s): layer enc 4.7, zstd-1 whole enc 93.2

### text.txt

- original: 400,000 bytes
- token dict: 26 entries, 4,057 raw bytes, 4,106 bytes on wire (headers + length bytes + patterns)
- token-cache blocks payload: 153,726 bytes; whole container: 157,832 bytes (ratio 0.3946)
- zstd -1 per-block: 155,873 bytes (ratio 0.3897)
- zstd -1 whole file: 55,349 bytes (ratio 0.1384)
- zstd dictionary: 4,096 bytes; compressed: 53,701 bytes; total: 57,797 bytes (ratio 0.1445)
- times (s): mine 0.5513, layer enc 0.0785, layer dec 0.0074, zstd-1/blk enc 0.0063, zstd-1 whole enc 0.0025
- throughput (MiB/s): layer enc 4.9, zstd-1 whole enc 153.4

### english.txt

- original: 103,506 bytes
- token dict: 48 entries, 1,067 raw bytes, 1,138 bytes on wire (headers + length bytes + patterns)
- token-cache blocks payload: 76,417 bytes; whole container: 77,555 bytes (ratio 0.7493)
- zstd -1 per-block: 76,199 bytes (ratio 0.7362)
- zstd -1 whole file: 73,892 bytes (ratio 0.7139)
- zstd dictionary: 4,096 bytes; compressed: 69,620 bytes; total: 73,716 bytes (ratio 0.7122)
- times (s): mine 0.1691, layer enc 0.0223, layer dec 0.0020, zstd-1/blk enc 0.0016, zstd-1 whole enc 0.0013
- throughput (MiB/s): layer enc 4.4, zstd-1 whole enc 77.5

### segments.bin

- original: 400,000 bytes
- token dict: 0 entries, 0 raw bytes, 23 bytes on wire (headers + length bytes + patterns)
- token-cache blocks payload: 367,863 bytes; whole container: 367,886 bytes (ratio 0.9197)
- zstd -1 per-block: 366,729 bytes (ratio 0.9168)
- zstd -1 whole file: 399,752 bytes (ratio 0.9994)
- zstd dictionary: 4,096 bytes; compressed: 393,766 bytes; total: 397,862 bytes (ratio 0.9947)
- times (s): mine 0.2524, layer enc 0.0087, layer dec 0.0048, zstd-1/blk enc 0.0063, zstd-1 whole enc 0.0019
- throughput (MiB/s): layer enc 43.8, zstd-1 whole enc 198.1

### binary.bin

- original: 300,000 bytes
- token dict: 48 entries, 858 raw bytes, 929 bytes on wire (headers + length bytes + patterns)
- token-cache blocks payload: 181,006 bytes; whole container: 181,935 bytes (ratio 0.6065)
- zstd -1 per-block: 181,682 bytes (ratio 0.6056)
- zstd -1 whole file: 159,024 bytes (ratio 0.5301)
- zstd dictionary: 4,096 bytes; compressed: 151,435 bytes; total: 155,531 bytes (ratio 0.5184)
- times (s): mine 0.3612, layer enc 0.0655, layer dec 0.0059, zstd-1/blk enc 0.0058, zstd-1 whole enc 0.0041
- throughput (MiB/s): layer enc 4.4, zstd-1 whole enc 69.6

### bitstream.bin

- original: 400,000 bytes
- token dict: 0 entries, 0 raw bytes, 23 bytes on wire (headers + length bytes + patterns)
- token-cache blocks payload: 352,982 bytes; whole container: 353,005 bytes (ratio 0.8825)
- zstd -1 per-block: 352,477 bytes (ratio 0.8812)
- zstd -1 whole file: 365,333 bytes (ratio 0.9133)
- zstd dictionary: 4,096 bytes; compressed: 318,862 bytes; total: 322,958 bytes (ratio 0.8074)
- times (s): mine 0.3623, layer enc 0.0128, layer dec 0.0040, zstd-1/blk enc 0.0089, zstd-1 whole enc 0.0079
- throughput (MiB/s): layer enc 29.9, zstd-1 whole enc 48.0

### numeric.bin

- original: 1,068,890 bytes
- token dict: 1 entries, 16 raw bytes, 40 bytes on wire (headers + length bytes + patterns)
- token-cache blocks payload: 242,182 bytes; whole container: 242,222 bytes (ratio 0.2266)
- zstd -1 per-block: 236,738 bytes (ratio 0.2215)
- zstd -1 whole file: 279,185 bytes (ratio 0.2612)
- zstd dictionary: 4,096 bytes; compressed: 240,276 bytes; total: 244,372 bytes (ratio 0.2286)
- times (s): mine 1.1511, layer enc 0.0332, layer dec 0.0166, zstd-1/blk enc 0.0197, zstd-1 whole enc 0.0157
- throughput (MiB/s): layer enc 30.7, zstd-1 whole enc 64.9

### random.bin

- original: 200,000 bytes
- token dict: 0 entries, 0 raw bytes, 23 bytes on wire (headers + length bytes + patterns)
- token-cache blocks payload: 200,833 bytes; whole container: 200,856 bytes (ratio 1.0043)
- zstd -1 per-block: 200,490 bytes (ratio 1.0025)
- zstd -1 whole file: 200,015 bytes (ratio 1.0001)
- zstd dictionary: 4,096 bytes; compressed: 197,718 bytes; total: 201,814 bytes (ratio 1.0091)
- times (s): mine 0.1329, layer enc 0.0023, layer dec 0.0015, zstd-1/blk enc 0.0011, zstd-1 whole enc 0.0006
- throughput (MiB/s): layer enc 82.1, zstd-1 whole enc 336.1

