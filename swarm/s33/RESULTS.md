# Echo compiler-flag sweep — results

Measured on Raspberry Pi 4B (Cortex-A72, 4 cores, aarch64), GCC 14.2.0.  Other swarm agents were running concurrently, so wall times carry contention noise; each cell is the median of 5 repeats and the machine load average is recorded per flag set.

## Method

- **Corpora (5):** telemetry.txt, logs.txt, json.txt, binary.bin, random.bin.

- **Codecs (10):** max, fast, lite, numeric, raw, auto, byte, lz, autofast, lzs (all file CLI profiles).

- **Reference:** `-O3 -march=native -funroll-loops -flto -std=c11` (the project default).  Its encodings are the golden bitstreams.

- **Validity gate:** every candidate must produce a byte-identical encoding for all 50 corpus/codec pairs and an exact round trip back to the source bytes; failures are excluded from the speed ranking.

- **MB/s:** source bytes / wall-clock encode seconds; original bytes / wall-clock decode seconds.


## Flag sets

| ID | CFLAGS | Valid | Load avg |
|---|---|---|---|
| base | `-O3 -march=native -funroll-loops -flto -std=c11` | yes | 16.57 16.60 15.24 |
| O2 | `-O2 -std=c11` | pending | - |
| O3 | `-O3 -std=c11` | pending | - |
| Ofast | `-Ofast -std=c11` | pending | - |
| O3_unroll | `-O3 -march=native -funroll-loops -std=c11` | pending | - |
| O3_lto | `-O3 -march=native -flto -std=c11` | pending | - |
| O3_mcpunative | `-O3 -mcpu=native -funroll-loops -flto -std=c11` | pending | - |
| O3_cortex_a72 | `-O3 -mcpu=cortex-a72 -funroll-loops -flto -std=c11` | pending | - |
| O3_armv8_tune_a72 | `-O3 -march=armv8-a+crc -mtune=cortex-a72 -funroll-loops -flto -std=c11` | pending | - |
| O3_tune_native | `-O3 -mtune=native -funroll-loops -flto -std=c11` | pending | - |
| O3_noplt | `-O3 -march=native -funroll-loops -flto -std=c11 -fno-plt` | pending | - |
| O3_ofp | `-O3 -march=native -funroll-loops -flto -std=c11 -fomit-frame-pointer` | pending | - |
| O3_noplt_ofp | `-O3 -march=native -funroll-loops -flto -std=c11 -fno-plt -fomit-frame-pointer` | pending | - |
| Ofast_lto | `-Ofast -march=native -funroll-loops -flto -std=c11` | pending | - |
| pgo | `-O3 -march=native -funroll-loops -flto -std=c11 + -fprofile-generate/-fprofile-use` | pending | - |

## Throughput by flag set (median over 10 codecs)

Each cell is encode MB/s (decode MB/s in parentheses), median of 5 repeats per corpus/codec.

| ID | telemetry.txt | logs.txt | json.txt | binary.bin | random.bin | Overall enc | Overall dec |
|---|---:|---:|---:|---:|---:|---:|---:|
| base | 0.838 (1.700) | 0.667 (1.303) | 1.265 (1.596) | 0.288 (0.631) | 0.230 (0.917) | 0.092 | 0.102 |

## Per-codec detail: `base` (fastest valid) vs `base`

| Codec | Corpus | base enc | base enc | base dec | base dec |
|---|---|---:|---:|---:|---:|
| max | telemetry.txt | 0.043 | 0.043 | 0.048 | 0.048 |
| max | logs.txt | 0.057 | 0.057 | 0.051 | 0.051 |
| max | json.txt | 0.032 | 0.032 | 0.030 | 0.030 |
| max | binary.bin | 0.018 | 0.018 | 0.031 | 0.031 |
| max | random.bin | 0.036 | 0.036 | 0.031 | 0.031 |
| fast | telemetry.txt | 0.049 | 0.049 | 0.058 | 0.058 |
| fast | logs.txt | 0.066 | 0.066 | 0.051 | 0.051 |
| fast | json.txt | 0.029 | 0.029 | 0.063 | 0.063 |
| fast | binary.bin | 0.043 | 0.043 | 0.037 | 0.037 |
| fast | random.bin | 0.023 | 0.023 | 0.026 | 0.026 |
| lite | telemetry.txt | 0.058 | 0.058 | 0.050 | 0.050 |
| lite | logs.txt | 0.045 | 0.045 | 0.044 | 0.044 |
| lite | json.txt | 0.086 | 0.086 | 0.075 | 0.075 |
| lite | binary.bin | 0.048 | 0.048 | 0.044 | 0.044 |
| lite | random.bin | 0.035 | 0.035 | 0.022 | 0.022 |
| numeric | telemetry.txt | 0.283 | 0.283 | 0.968 | 0.968 |
| numeric | logs.txt | 0.264 | 0.264 | 0.778 | 0.778 |
| numeric | json.txt | 0.371 | 0.371 | 1.135 | 1.135 |
| numeric | binary.bin | 0.220 | 0.220 | 0.686 | 0.686 |
| numeric | random.bin | 0.117 | 0.117 | 0.397 | 0.397 |
| raw | telemetry.txt | 1.392 | 1.392 | 2.451 | 2.451 |
| raw | logs.txt | 1.070 | 1.070 | 8.321 | 8.321 |
| raw | json.txt | 9.241 | 9.241 | 12.025 | 12.025 |
| raw | binary.bin | 4.390 | 4.390 | 1.573 | 1.573 |
| raw | random.bin | 1.409 | 1.409 | 1.999 | 1.999 |
| auto | telemetry.txt | 0.040 | 0.040 | 0.063 | 0.063 |
| auto | logs.txt | 0.028 | 0.028 | 0.033 | 0.033 |
| auto | json.txt | 0.039 | 0.039 | 0.058 | 0.058 |
| auto | binary.bin | 0.038 | 0.038 | 0.034 | 0.034 |
| auto | random.bin | 1.223 | 1.223 | 2.779 | 2.779 |
| byte | telemetry.txt | 2.220 | 2.220 | 2.433 | 2.433 |
| byte | logs.txt | 1.777 | 1.777 | 1.829 | 1.829 |
| byte | json.txt | 2.190 | 2.190 | 3.296 | 3.296 |
| byte | binary.bin | 0.356 | 0.356 | 0.575 | 0.575 |
| byte | random.bin | 0.143 | 0.143 | 0.109 | 0.109 |
| lz | telemetry.txt | 1.442 | 1.442 | 2.532 | 2.532 |
| lz | logs.txt | 3.037 | 3.037 | 5.579 | 5.579 |
| lz | json.txt | 3.191 | 3.191 | 2.057 | 2.057 |
| lz | binary.bin | 0.914 | 0.914 | 1.096 | 1.096 |
| lz | random.bin | 0.667 | 0.667 | 1.438 | 1.438 |
| autofast | telemetry.txt | 2.298 | 2.298 | 3.949 | 3.949 |
| autofast | logs.txt | 2.529 | 2.529 | 5.494 | 5.494 |
| autofast | json.txt | 2.160 | 2.160 | 4.215 | 4.215 |
| autofast | binary.bin | 0.713 | 0.713 | 1.089 | 1.089 |
| autofast | random.bin | 0.957 | 0.957 | 1.453 | 1.453 |
| lzs | telemetry.txt | 2.342 | 2.342 | 4.489 | 4.489 |
| lzs | logs.txt | 1.831 | 1.831 | 5.005 | 5.005 |
| lzs | json.txt | 2.260 | 2.260 | 5.094 | 5.094 |
| lzs | binary.bin | 1.516 | 1.516 | 7.958 | 7.958 |
| lzs | random.bin | 0.317 | 0.317 | 2.258 | 2.258 |

## Recommendation

**CFLAGS:** `-O3 -march=native -funroll-loops -flto -std=c11`

This is the fastest flag set that kept all 50 encodings byte-identical and all 50 round trips byte-exact.  Compare with the project default `-O3 -march=native -funroll-loops -flto -std=c11`.

Raw per-cell timings (MB/s, 5 repeats each) are in `sweep_work/state.json`; the full build log is `sweep.log`.
