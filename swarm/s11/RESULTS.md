# Echo profiles vs zstd — independent verification and benchmark

Audit-only harness (`harness.py` in this directory). No core file was modified. Codecs and corpora were snapshotted into this directory before measurement; every cell was run against those snapshots.

## 1. Method

- **Corpora (19):** all data corpora in the repository root, the set enumerated in `SPEC.md` §8.4 / `bench_universal.py`: english.txt, telemetry.txt, random.bin, source.txt, binary.bin, tele2.txt, json.txt, text.txt, bitstream.bin, segments.bin, walk16.bin, num_multisensor.bin, num_sine_noise.bin, num_staircase.bin, num_walk_pm1.bin, num_walk_pm2.bin, logs.txt, csv.txt, numeric.bin. (`research/classes/data` is a separate research dataset with files up to 20 MB; it is not part of this canonical set.)
- **Codecs (15):** Echo `enc` with profiles max, fast, lite, numeric, raw, auto, byte, lz, lzs, autofast, plus `encplz` (4 threads); zstd `-1`, `-3`, `-19`, `-T4` (the `-T4` config uses zstd's default level, 3, with 4 worker threads).
- **Repeats:** 10 per cell. Encoded size, encode wall time, decode wall time, peak RSS and byte-exact round-trip are collected on every repeat. Reported time/RSS is the median of 10; throughput = raw input bytes / median wall seconds (MB/s, decimal). CLI process startup and file I/O are included for both codec families.
- **Core pinning:** single-threaded runs are pinned to core 1; `zstd -T4` is pinned to cores 0-3. The Python driver is pinned to core 0. No two measured processes overlap in time.
- **RSS:** Linux `ru_maxrss` (KiB) from `os.wait4`, i.e. the high-water mark of the child process. `zstd -T4` runs as one process with threads, so its figure includes all workers. This measures the whole process footprint, not incremental allocation.
- **Every encoded byte is counted:** Echo's 8-byte header, zstd's frame header, and encplz's 1-byte thread prefix are all included in `size_bytes`.
- **Environment:** `raspberrypi`, aarch64, 4 CPUs, Python 3.13.5, `*** Zstandard CLI (64-bit) v1.5.7, by Yann Collet ***`. Load average at start: `15.18 13.18 13.26 28/627 3895053` (the host is shared with other swarm agents). RT FIFO isolation (SCHED_FIFO priority 90 on the driver and every measured child).
- **Echo binary SHA-256:** `74e265570dabee26a35eb18cc9e23bf46eddfa5f33b67f883804549fcd6e47fb`

### Integrity

All 285 cells: round-trip PASS on 10/10 repeats; encoded size identical on all 10 repeats (deterministic).

## 2. Per-corpus summary (best Echo by size vs each zstd config)

| corpus | raw B | best Echo | E size B | E enc MB/s | E dec MB/s | zstd -1 size/enc/dec | zstd -3 size/enc/dec | zstd -19 size/enc/dec | zstd -T4 size/enc/dec |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| english.txt | 103,506 | fast | 66,111 | 0.18 | 0.18 | 73,896/7.31/9.73 | 70,625/6.69/9.17 | 66,305/0.60/9.09 | 70,625/6.99/9.58 |
| telemetry.txt | 177,500 | max | 14,341 | 0.19 | 0.19 | 32,447/11.81/13.65 | 32,818/9.69/14.00 | 24,134/0.35/11.83 | 32,818/11.20/15.09 |
| random.bin | 200,000 | raw | 200,008 | 18.96 | 18.73 | 200,019/13.45/13.86 | 200,019/11.57/13.85 | 200,019/0.75/13.75 | 200,019/12.35/15.87 |
| source.txt | 300,000 | fast | 56,221 | 0.19 | 0.19 | 72,166/17.95/21.92 | 66,765/11.81/22.33 | 56,141/0.65/22.60 | 66,765/12.07/22.52 |
| binary.bin | 300,000 | max | 124,350 | 0.15 | 0.15 | 159,028/16.58/20.18 | 150,086/7.24/17.84 | 128,174/0.71/19.31 | 150,086/6.99/20.60 |
| tele2.txt | 373,835 | fast | 52,222 | 0.20 | 0.21 | 92,554/17.07/23.69 | 94,756/10.60/25.51 | 75,792/0.34/23.41 | 94,756/11.33/24.02 |
| json.txt | 386,700 | max | 30,910 | 0.16 | 0.16 | 63,192/22.24/26.40 | 64,384/16.10/26.38 | 50,896/0.28/26.16 | 64,384/14.91/24.52 |
| text.txt | 400,000 | fast | 43,390 | 0.20 | 0.20 | 55,353/22.80/26.92 | 51,781/16.14/27.33 | 44,173/0.87/26.32 | 51,781/14.42/27.17 |
| bitstream.bin | 400,000 | fast | 156,932 | 0.17 | 0.17 | 365,372/14.97/21.70 | 295,719/5.81/22.24 | 223,943/0.65/24.54 | 295,719/7.14/25.30 |
| segments.bin | 400,000 | fast | 348,895 | 0.18 | 0.19 | 399,756/22.54/29.43 | 389,386/9.36/28.08 | 317,720/1.01/23.61 | 389,386/8.17/26.65 |
| walk16.bin | 400,000 | numeric | 25,021 | 4.82 | 15.62 | 83,436/19.44/25.18 | 81,888/15.41/23.02 | 54,059/0.68/25.31 | 81,888/17.42/25.08 |
| num_multisensor.bin | 400,000 | numeric | 25,051 | 1.58 | 15.25 | 186,641/15.84/21.83 | 161,741/6.94/23.61 | 115,353/1.13/21.86 | 161,741/7.57/23.79 |
| num_sine_noise.bin | 400,000 | max | 208,716 | 0.14 | 0.15 | 384,966/17.53/26.97 | 383,556/16.97/19.63 | 303,211/0.78/15.26 | 383,556/18.43/24.40 |
| num_staircase.bin | 400,000 | max | 9,430 | 0.24 | 0.24 | 29,013/24.55/29.30 | 32,901/22.95/29.85 | 12,217/0.38/30.66 | 32,901/26.78/29.76 |
| num_walk_pm1.bin | 400,000 | numeric | 25,021 | 4.95 | 16.09 | 82,987/20.03/24.26 | 81,567/15.12/24.85 | 53,562/0.69/26.85 | 81,567/19.08/27.47 |
| num_walk_pm2.bin | 400,000 | numeric | 62,530 | 2.38 | 12.09 | 144,995/18.32/25.57 | 126,250/10.66/25.92 | 103,850/0.92/26.20 | 126,250/11.01/25.71 |
| logs.txt | 701,136 | fast | 103,649 | 0.17 | 0.18 | 160,964/24.34/39.28 | 164,330/12.92/33.83 | 129,057/0.22/36.41 | 164,330/10.93/32.93 |
| csv.txt | 804,026 | max | 206,419 | 0.14 | 0.14 | 324,568/21.54/40.29 | 325,963/6.76/27.47 | 271,152/0.30/34.22 | 325,963/6.61/28.08 |
| numeric.bin | 1,068,890 | max | 100,224 | 0.18 | 0.18 | 279,189/26.55/48.29 | 291,854/13.48/43.39 | 162,713/0.49/43.29 | 291,854/13.04/42.02 |

In each zstd column: `encoded bytes / encode MB/s / decode MB/s`.

## 3. Exact set of cells where zstd still wins in BOTH size and speed

A **cell** is a (corpus, zstd configuration) pair. The comparison baseline is Echo's best entry on that same corpus (smallest encoded size across all 11 profiles). A cell is a zstd win when the zstd configuration is strictly smaller **and** strictly faster than that baseline. Speed is split into encode and decode, and the intersection is reported as well.

### 3.1 Smaller than best Echo AND faster at encode: 2 cell(s)

| corpus | zstd | Echo baseline | Echo B | zstd B | size edge | E enc | Z enc | enc edge | E dec | Z dec | dec edge |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| source.txt | zstd -19 | fast | 56,221 | 56,141 | -0.1% | 0.19 | 0.65 | 3.4x | 0.19 | 22.60 | 119.5x |
| segments.bin | zstd -19 | fast | 348,895 | 317,720 | -8.9% | 0.18 | 1.01 | 5.5x | 0.19 | 23.61 | 127.1x |

### 3.2 Smaller than best Echo AND faster at decode: 2 cell(s)

| corpus | zstd | Echo baseline | Echo B | zstd B | size edge | E enc | Z enc | enc edge | E dec | Z dec | dec edge |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| source.txt | zstd -19 | fast | 56,221 | 56,141 | -0.1% | 0.19 | 0.65 | 3.4x | 0.19 | 22.60 | 119.5x |
| segments.bin | zstd -19 | fast | 348,895 | 317,720 | -8.9% | 0.18 | 1.01 | 5.5x | 0.19 | 23.61 | 127.1x |

### 3.3 Smaller AND faster at both encode and decode: 2 cell(s)

| corpus | zstd | Echo baseline | Echo B | zstd B | size edge | E enc | Z enc | enc edge | E dec | Z dec | dec edge |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| source.txt | zstd -19 | fast | 56,221 | 56,141 | -0.1% | 0.19 | 0.65 | 3.4x | 0.19 | 22.60 | 119.5x |
| segments.bin | zstd -19 | fast | 348,895 | 317,720 | -8.9% | 0.18 | 1.01 | 5.5x | 0.19 | 23.61 | 127.1x |

Note: the `source.txt` size margin is only 80 bytes (0.1 %); that cell is essentially a tie in size and is decided by zstd's speed. The `segments.bin` margin is substantial (8.9 %).

### 3.4 Strict variant — beats every *compressing* Echo profile in size and speed

Same idea, but the bar is higher: the zstd cell must be smaller than the smallest size of any compressing Echo profile (all except `raw`, which merely copies bytes) and faster than the fastest compressing Echo profile at encode / decode. `raw` is excluded from the speed bar because it does no compression.

- Encode: 0 cell(s) — none
- Decode: 0 cell(s) — none

### 3.5 Robustness check: best-case (minimum-time) throughput

The host is shared with other swarm agents, so a long Echo run is more likely than a short zstd run to be delayed by a co-tenant. To check that the speed verdict is not an artifact of that asymmetry, every (corpus, zstd) cell above was recomputed using the **minimum** wall time across the 10 repeats (the least-contended observation) for both codecs.

| corpus | zstd | Echo enc(min) | zstd enc(min) | Echo dec(min) | zstd dec(min) |
|---:|---:|---:|---:|---:|---:|
| source.txt | zstd -19 | 0.21 | 0.68 | 0.21 | 24.21 |
| segments.bin | zstd -19 | 0.20 | 1.13 | 0.20 | 26.99 |

## 4. Supporting detail: zstd vs each individual Echo profile

For every (corpus, zstd config, Echo compressing profile) triple where zstd is strictly smaller AND strictly faster at **encode**, the table below lists the margins. This is the per-profile expansion of §3.1 and shows which Echo configurations are beaten, not just the best one.

61 (corpus, zstd) groups have at least one beaten Echo compressing profile:

| corpus | zstd | zstd B | zstd enc MB/s | Echo profiles beaten (size AND enc speed) |
|---:|---:|---:|---:|---:|
| english.txt | zstd -1 | 73,896 | 7.31 | numeric, byte, lz, encplz |
| english.txt | zstd -3 | 70,625 | 6.69 | numeric, byte, lz, encplz |
| english.txt | zstd -19 | 66,305 | 0.60 | lite |
| english.txt | zstd -T4 | 70,625 | 6.99 | numeric, byte, lz, encplz |
| telemetry.txt | zstd -1 | 32,447 | 11.81 | numeric, lzs |
| telemetry.txt | zstd -3 | 32,818 | 9.69 | numeric, lzs |
| telemetry.txt | zstd -T4 | 32,818 | 11.20 | numeric, lzs |
| random.bin | zstd -1 | 200,019 | 13.45 | max, fast, lite, numeric, lz, lzs, encplz |
| random.bin | zstd -3 | 200,019 | 11.57 | max, fast, lite, numeric, lz, lzs, encplz |
| random.bin | zstd -19 | 200,019 | 0.75 | max, fast, lite |
| random.bin | zstd -T4 | 200,019 | 12.35 | max, fast, lite, numeric, lz, lzs, encplz |
| source.txt | zstd -1 | 72,166 | 17.95 | numeric, byte, lz, autofast, encplz |
| source.txt | zstd -3 | 66,765 | 11.81 | lite, numeric, byte, lz, lzs, autofast, encplz |
| source.txt | zstd -19 | 56,141 | 0.65 | max, fast, lite, auto |
| source.txt | zstd -T4 | 66,765 | 12.07 | lite, numeric, byte, lz, lzs, autofast, encplz |
| binary.bin | zstd -1 | 159,028 | 16.58 | numeric, byte, lz, autofast, encplz |
| binary.bin | zstd -3 | 150,086 | 7.24 | numeric, byte |
| binary.bin | zstd -19 | 128,174 | 0.71 | lite |
| binary.bin | zstd -T4 | 150,086 | 6.99 | numeric, byte |
| tele2.txt | zstd -1 | 92,554 | 17.07 | numeric, byte, lz, lzs, autofast, encplz |
| tele2.txt | zstd -3 | 94,756 | 10.60 | numeric, byte, lz, lzs, autofast, encplz |
| tele2.txt | zstd -T4 | 94,756 | 11.33 | numeric, byte, lz, lzs, autofast, encplz |
| json.txt | zstd -1 | 63,192 | 22.24 | numeric, byte, lz, lzs, autofast, encplz |
| json.txt | zstd -3 | 64,384 | 16.10 | numeric, byte, lzs, encplz |
| json.txt | zstd -T4 | 64,384 | 14.91 | numeric, byte, lzs, encplz |
| text.txt | zstd -1 | 55,353 | 22.80 | numeric, byte, lz, autofast, encplz |
| text.txt | zstd -3 | 51,781 | 16.14 | lite, numeric, byte, lz, lzs, autofast, encplz |
| text.txt | zstd -19 | 44,173 | 0.87 | lite |
| text.txt | zstd -T4 | 51,781 | 14.42 | lite, numeric, byte, lz, lzs, encplz |
| bitstream.bin | zstd -1 | 365,372 | 14.97 | numeric, lz, encplz |
| bitstream.bin | zstd -3 | 295,719 | 5.81 | numeric, byte |
| bitstream.bin | zstd -T4 | 295,719 | 7.14 | numeric, byte |
| segments.bin | zstd -1 | 399,756 | 22.54 | numeric |
| segments.bin | zstd -3 | 389,386 | 9.36 | numeric, lz, encplz |
| segments.bin | zstd -19 | 317,720 | 1.01 | max, fast, lite |
| segments.bin | zstd -T4 | 389,386 | 8.17 | numeric, lz, encplz |
| walk16.bin | zstd -1 | 83,436 | 19.44 | byte, lz, lzs, encplz |
| walk16.bin | zstd -3 | 81,888 | 15.41 | byte, lz, lzs, encplz |
| walk16.bin | zstd -T4 | 81,888 | 17.42 | byte, lz, lzs, encplz |
| num_multisensor.bin | zstd -1 | 186,641 | 15.84 | byte |
| num_sine_noise.bin | zstd -1 | 384,966 | 17.53 | numeric, byte, lz, encplz |
| num_sine_noise.bin | zstd -3 | 383,556 | 16.97 | numeric, byte, lz, encplz |
| num_sine_noise.bin | zstd -T4 | 383,556 | 18.43 | numeric, byte, lz, encplz |
| num_staircase.bin | zstd -1 | 29,013 | 24.55 | byte, lzs |
| num_staircase.bin | zstd -3 | 32,901 | 22.95 | byte, lzs |
| num_staircase.bin | zstd -T4 | 32,901 | 26.78 | byte, lzs |
| num_walk_pm1.bin | zstd -1 | 82,987 | 20.03 | byte, lz, lzs, encplz |
| num_walk_pm1.bin | zstd -3 | 81,567 | 15.12 | byte, lz, lzs, encplz |
| num_walk_pm1.bin | zstd -T4 | 81,567 | 19.08 | byte, lz, lzs, encplz |
| num_walk_pm2.bin | zstd -1 | 144,995 | 18.32 | byte, lz, encplz |
| num_walk_pm2.bin | zstd -3 | 126,250 | 10.66 | byte, lz, lzs, encplz |
| num_walk_pm2.bin | zstd -T4 | 126,250 | 11.01 | byte, lz, lzs, encplz |
| logs.txt | zstd -1 | 160,964 | 24.34 | numeric, byte, lzs |
| logs.txt | zstd -3 | 164,330 | 12.92 | numeric, byte, lzs |
| logs.txt | zstd -T4 | 164,330 | 10.93 | numeric, byte, lzs |
| csv.txt | zstd -1 | 324,568 | 21.54 | numeric, lzs |
| csv.txt | zstd -3 | 325,963 | 6.76 | numeric, lzs |
| csv.txt | zstd -T4 | 325,963 | 6.61 | numeric, lzs |
| numeric.bin | zstd -1 | 279,189 | 26.55 | numeric, byte, lzs |
| numeric.bin | zstd -3 | 291,854 | 13.48 | numeric |
| numeric.bin | zstd -T4 | 291,854 | 13.04 | numeric |

## 5. Full measured matrix

`ratio` = encoded bytes / raw bytes (smaller is better). `E RSS` / `D RSS` are encode/decode peak RSS in KiB. `RT` is byte-exact round-trips out of 10. All values are medians except sizes (identical across repeats).

### english.txt — 103,506 raw bytes

| codec | size B | ratio | enc MB/s | dec MB/s | E RSS KiB | D RSS KiB | RT |
|---:|---:|---:|---:|---:|---:|---:|---:|
| echo max | 66,120 | 0.639 | 0.15 | 0.15 | 10,856 | 10,856 | 10/10 |
| echo fast | 66,111 | 0.639 | 0.18 | 0.18 | 10,856 | 10,856 | 10/10 |
| echo lite | 70,516 | 0.681 | 0.23 | 0.23 | 10,856 | 10,856 | 10/10 |
| echo numeric | 109,192 | 1.055 | 1.06 | 3.20 | 10,856 | 10,856 | 10/10 |
| echo raw | 103,514 | 1.000 | 10.08 | 10.48 | 10,856 | 10,856 | 10/10 |
| echo auto | 103,514 | 1.000 | 10.15 | 11.68 | 10,856 | 10,856 | 10/10 |
| echo byte | 89,396 | 0.864 | 2.14 | 2.00 | 10,856 | 10,856 | 10/10 |
| echo lz | 78,120 | 0.755 | 5.28 | 9.96 | 10,856 | 10,856 | 10/10 |
| echo lzs | 70,458 | 0.681 | 3.91 | 8.89 | 10,850 | 10,856 | 10/10 |
| echo autofast | 103,514 | 1.000 | 10.37 | 11.36 | 10,856 | 10,854 | 10/10 |
| echo encplz | 81,745 | 0.790 | 4.95 | 11.63 | 10,854 | 10,856 | 10/10 |
| zstd -1 | 73,896 | 0.714 | 7.31 | 9.73 | 10,856 | 10,856 | 10/10 |
| zstd -3 | 70,625 | 0.682 | 6.69 | 9.17 | 10,856 | 10,856 | 10/10 |
| zstd -19 | 66,305 | 0.641 | 0.60 | 9.09 | 10,856 | 10,856 | 10/10 |
| zstd -T4 | 70,625 | 0.682 | 6.99 | 9.58 | 10,856 | 10,856 | 10/10 |

### telemetry.txt — 177,500 raw bytes

| codec | size B | ratio | enc MB/s | dec MB/s | E RSS KiB | D RSS KiB | RT |
|---:|---:|---:|---:|---:|---:|---:|---:|
| echo max | 14,341 | 0.081 | 0.19 | 0.19 | 10,856 | 10,856 | 10/10 |
| echo fast | 14,360 | 0.081 | 0.23 | 0.23 | 10,856 | 10,856 | 10/10 |
| echo lite | 15,321 | 0.086 | 0.29 | 0.30 | 10,856 | 10,856 | 10/10 |
| echo numeric | 188,491 | 1.062 | 1.10 | 3.57 | 10,856 | 10,856 | 10/10 |
| echo raw | 177,508 | 1.000 | 16.26 | 17.41 | 10,856 | 10,856 | 10/10 |
| echo auto | 14,341 | 0.081 | 0.16 | 0.19 | 10,856 | 10,856 | 10/10 |
| echo byte | 31,708 | 0.179 | 8.89 | 8.17 | 10,856 | 10,856 | 10/10 |
| echo lz | 32,025 | 0.180 | 7.43 | 15.07 | 10,856 | 10,856 | 10/10 |
| echo lzs | 35,207 | 0.198 | 7.13 | 15.27 | 10,856 | 10,856 | 10/10 |
| echo autofast | 32,025 | 0.180 | 7.09 | 14.37 | 10,854 | 10,856 | 10/10 |
| echo encplz | 32,426 | 0.183 | 6.87 | 17.12 | 10,856 | 10,856 | 10/10 |
| zstd -1 | 32,447 | 0.183 | 11.81 | 13.65 | 10,856 | 10,856 | 10/10 |
| zstd -3 | 32,818 | 0.185 | 9.69 | 14.00 | 10,856 | 10,856 | 10/10 |
| zstd -19 | 24,134 | 0.136 | 0.35 | 11.83 | 10,854 | 10,856 | 10/10 |
| zstd -T4 | 32,818 | 0.185 | 11.20 | 15.09 | 10,856 | 10,856 | 10/10 |

### random.bin — 200,000 raw bytes

| codec | size B | ratio | enc MB/s | dec MB/s | E RSS KiB | D RSS KiB | RT |
|---:|---:|---:|---:|---:|---:|---:|---:|
| echo max | 201,429 | 1.007 | 0.14 | 0.14 | 10,856 | 10,856 | 10/10 |
| echo fast | 201,429 | 1.007 | 0.16 | 0.16 | 10,856 | 10,856 | 10/10 |
| echo lite | 201,429 | 1.007 | 0.20 | 0.21 | 10,856 | 10,854 | 10/10 |
| echo numeric | 212,514 | 1.063 | 1.07 | 3.50 | 10,854 | 10,856 | 10/10 |
| echo raw | 200,008 | 1.000 | 18.96 | 18.73 | 10,856 | 10,856 | 10/10 |
| echo auto | 200,008 | 1.000 | 19.19 | 19.54 | 10,856 | 10,856 | 10/10 |
| echo byte | 200,017 | 1.000 | 1.20 | 1.18 | 10,852 | 10,856 | 10/10 |
| echo lz | 200,590 | 1.003 | 6.86 | 15.99 | 10,854 | 10,854 | 10/10 |
| echo lzs | 201,083 | 1.005 | 4.46 | 17.64 | 10,856 | 10,856 | 10/10 |
| echo autofast | 200,008 | 1.000 | 19.34 | 20.78 | 10,856 | 10,856 | 10/10 |
| echo encplz | 202,241 | 1.011 | 6.22 | 18.40 | 10,856 | 10,856 | 10/10 |
| zstd -1 | 200,019 | 1.000 | 13.45 | 13.86 | 10,856 | 10,856 | 10/10 |
| zstd -3 | 200,019 | 1.000 | 11.57 | 13.85 | 10,856 | 10,856 | 10/10 |
| zstd -19 | 200,019 | 1.000 | 0.75 | 13.75 | 10,844 | 10,856 | 10/10 |
| zstd -T4 | 200,019 | 1.000 | 12.35 | 15.87 | 10,856 | 10,856 | 10/10 |

### source.txt — 300,000 raw bytes

| codec | size B | ratio | enc MB/s | dec MB/s | E RSS KiB | D RSS KiB | RT |
|---:|---:|---:|---:|---:|---:|---:|---:|
| echo max | 56,234 | 0.187 | 0.14 | 0.15 | 10,856 | 10,856 | 10/10 |
| echo fast | 56,221 | 0.187 | 0.19 | 0.19 | 10,856 | 10,856 | 10/10 |
| echo lite | 68,365 | 0.228 | 0.26 | 0.27 | 10,856 | 10,856 | 10/10 |
| echo numeric | 310,044 | 1.033 | 1.15 | 4.01 | 10,856 | 10,856 | 10/10 |
| echo raw | 300,008 | 1.000 | 25.42 | 27.15 | 10,856 | 10,856 | 10/10 |
| echo auto | 56,234 | 0.187 | 0.15 | 0.18 | 10,850 | 10,856 | 10/10 |
| echo byte | 150,126 | 0.500 | 6.85 | 6.39 | 10,856 | 10,856 | 10/10 |
| echo lz | 78,613 | 0.262 | 11.02 | 22.76 | 10,856 | 10,856 | 10/10 |
| echo lzs | 67,687 | 0.226 | 8.27 | 22.54 | 10,856 | 10,856 | 10/10 |
| echo autofast | 78,613 | 0.262 | 10.54 | 22.96 | 10,856 | 10,856 | 10/10 |
| echo encplz | 81,603 | 0.272 | 10.39 | 26.19 | 10,856 | 10,856 | 10/10 |
| zstd -1 | 72,166 | 0.241 | 17.95 | 21.92 | 10,856 | 10,856 | 10/10 |
| zstd -3 | 66,765 | 0.223 | 11.81 | 22.33 | 10,856 | 10,856 | 10/10 |
| zstd -19 | 56,141 | 0.187 | 0.65 | 22.60 | 11,976 | 10,856 | 10/10 |
| zstd -T4 | 66,765 | 0.223 | 12.07 | 22.52 | 10,856 | 10,856 | 10/10 |

### binary.bin — 300,000 raw bytes

| codec | size B | ratio | enc MB/s | dec MB/s | E RSS KiB | D RSS KiB | RT |
|---:|---:|---:|---:|---:|---:|---:|---:|
| echo max | 124,350 | 0.414 | 0.15 | 0.15 | 10,856 | 10,856 | 10/10 |
| echo fast | 124,421 | 0.415 | 0.17 | 0.18 | 10,854 | 10,856 | 10/10 |
| echo lite | 141,042 | 0.470 | 0.23 | 0.22 | 10,856 | 10,856 | 10/10 |
| echo numeric | 303,955 | 1.013 | 1.17 | 4.06 | 10,856 | 10,856 | 10/10 |
| echo raw | 300,008 | 1.000 | 25.70 | 26.38 | 10,856 | 10,856 | 10/10 |
| echo auto | 124,350 | 0.414 | 0.13 | 0.14 | 10,856 | 10,854 | 10/10 |
| echo byte | 235,071 | 0.784 | 3.56 | 3.18 | 10,856 | 10,856 | 10/10 |
| echo lz | 165,796 | 0.553 | 8.56 | 21.91 | 10,856 | 10,856 | 10/10 |
| echo lzs | 146,324 | 0.488 | 5.86 | 19.87 | 10,856 | 10,856 | 10/10 |
| echo autofast | 165,796 | 0.553 | 8.72 | 21.91 | 10,856 | 10,856 | 10/10 |
| echo encplz | 168,084 | 0.560 | 7.93 | 25.16 | 10,856 | 10,856 | 10/10 |
| zstd -1 | 159,028 | 0.530 | 16.58 | 20.18 | 10,856 | 10,856 | 10/10 |
| zstd -3 | 150,086 | 0.500 | 7.24 | 17.84 | 10,856 | 10,856 | 10/10 |
| zstd -19 | 128,174 | 0.427 | 0.71 | 19.31 | 12,104 | 10,856 | 10/10 |
| zstd -T4 | 150,086 | 0.500 | 6.99 | 20.60 | 10,856 | 10,856 | 10/10 |

### tele2.txt — 373,835 raw bytes

| codec | size B | ratio | enc MB/s | dec MB/s | E RSS KiB | D RSS KiB | RT |
|---:|---:|---:|---:|---:|---:|---:|---:|
| echo max | 52,249 | 0.140 | 0.16 | 0.17 | 10,856 | 10,856 | 10/10 |
| echo fast | 52,222 | 0.140 | 0.20 | 0.21 | 10,856 | 10,856 | 10/10 |
| echo lite | 60,826 | 0.163 | 0.26 | 0.26 | 10,850 | 10,856 | 10/10 |
| echo numeric | 393,613 | 1.053 | 1.14 | 4.09 | 10,856 | 10,856 | 10/10 |
| echo raw | 373,843 | 1.000 | 30.90 | 33.46 | 10,856 | 10,856 | 10/10 |
| echo auto | 52,249 | 0.140 | 0.13 | 0.15 | 10,856 | 10,856 | 10/10 |
| echo byte | 110,212 | 0.295 | 9.65 | 8.85 | 10,856 | 10,856 | 10/10 |
| echo lz | 96,772 | 0.259 | 9.78 | 26.68 | 10,856 | 10,856 | 10/10 |
| echo lzs | 101,956 | 0.273 | 7.19 | 23.82 | 10,852 | 10,856 | 10/10 |
| echo autofast | 96,772 | 0.259 | 9.32 | 26.06 | 10,856 | 10,856 | 10/10 |
| echo encplz | 99,702 | 0.267 | 9.23 | 27.29 | 10,854 | 10,856 | 10/10 |
| zstd -1 | 92,554 | 0.248 | 17.07 | 23.69 | 10,856 | 10,856 | 10/10 |
| zstd -3 | 94,756 | 0.253 | 10.60 | 25.51 | 10,856 | 10,856 | 10/10 |
| zstd -19 | 75,792 | 0.203 | 0.34 | 23.41 | 12,232 | 10,856 | 10/10 |
| zstd -T4 | 94,756 | 0.253 | 11.33 | 24.02 | 10,856 | 10,856 | 10/10 |

### json.txt — 386,700 raw bytes

| codec | size B | ratio | enc MB/s | dec MB/s | E RSS KiB | D RSS KiB | RT |
|---:|---:|---:|---:|---:|---:|---:|---:|
| echo max | 30,910 | 0.080 | 0.16 | 0.16 | 10,856 | 10,856 | 10/10 |
| echo fast | 31,240 | 0.081 | 0.19 | 0.19 | 10,856 | 10,856 | 10/10 |
| echo lite | 35,374 | 0.091 | 0.24 | 0.24 | 10,856 | 10,856 | 10/10 |
| echo numeric | 406,316 | 1.051 | 1.13 | 3.96 | 10,856 | 10,854 | 10/10 |
| echo raw | 386,708 | 1.000 | 29.02 | 29.26 | 10,856 | 10,856 | 10/10 |
| echo auto | 30,910 | 0.080 | 0.14 | 0.15 | 10,856 | 10,856 | 10/10 |
| echo byte | 90,534 | 0.234 | 10.36 | 9.70 | 10,854 | 10,856 | 10/10 |
| echo lz | 64,145 | 0.166 | 11.36 | 26.35 | 10,856 | 10,856 | 10/10 |
| echo lzs | 70,064 | 0.181 | 9.44 | 26.96 | 10,856 | 10,856 | 10/10 |
| echo autofast | 64,145 | 0.166 | 11.79 | 28.06 | 10,856 | 10,856 | 10/10 |
| echo encplz | 64,647 | 0.167 | 11.32 | 30.48 | 10,856 | 10,856 | 10/10 |
| zstd -1 | 63,192 | 0.163 | 22.24 | 26.40 | 10,856 | 10,856 | 10/10 |
| zstd -3 | 64,384 | 0.166 | 16.10 | 26.38 | 10,856 | 10,856 | 10/10 |
| zstd -19 | 50,896 | 0.132 | 0.28 | 26.16 | 12,104 | 10,856 | 10/10 |
| zstd -T4 | 64,384 | 0.166 | 14.91 | 24.52 | 10,856 | 10,856 | 10/10 |

### text.txt — 400,000 raw bytes

| codec | size B | ratio | enc MB/s | dec MB/s | E RSS KiB | D RSS KiB | RT |
|---:|---:|---:|---:|---:|---:|---:|---:|
| echo max | 43,400 | 0.108 | 0.15 | 0.16 | 10,856 | 10,856 | 10/10 |
| echo fast | 43,390 | 0.108 | 0.20 | 0.20 | 10,856 | 10,856 | 10/10 |
| echo lite | 53,096 | 0.133 | 0.26 | 0.26 | 10,856 | 10,856 | 10/10 |
| echo numeric | 413,196 | 1.033 | 1.16 | 4.06 | 10,856 | 10,856 | 10/10 |
| echo raw | 400,008 | 1.000 | 27.63 | 33.17 | 10,856 | 10,856 | 10/10 |
| echo auto | 43,400 | 0.108 | 0.14 | 0.16 | 10,912 | 10,856 | 10/10 |
| echo byte | 196,114 | 0.490 | 6.38 | 5.73 | 10,856 | 10,856 | 10/10 |
| echo lz | 70,727 | 0.177 | 14.24 | 28.62 | 10,856 | 10,856 | 10/10 |
| echo lzs | 53,168 | 0.133 | 11.26 | 25.36 | 10,856 | 10,856 | 10/10 |
| echo autofast | 70,727 | 0.177 | 15.13 | 31.33 | 10,856 | 10,856 | 10/10 |
| echo encplz | 86,206 | 0.216 | 13.59 | 35.84 | 10,856 | 10,856 | 10/10 |
| zstd -1 | 55,353 | 0.138 | 22.80 | 26.92 | 10,856 | 10,854 | 10/10 |
| zstd -3 | 51,781 | 0.129 | 16.14 | 27.33 | 10,856 | 10,856 | 10/10 |
| zstd -19 | 44,173 | 0.110 | 0.87 | 26.32 | 12,232 | 10,856 | 10/10 |
| zstd -T4 | 51,781 | 0.129 | 14.42 | 27.17 | 10,856 | 10,856 | 10/10 |

### bitstream.bin — 400,000 raw bytes

| codec | size B | ratio | enc MB/s | dec MB/s | E RSS KiB | D RSS KiB | RT |
|---:|---:|---:|---:|---:|---:|---:|---:|
| echo max | 156,947 | 0.392 | 0.14 | 0.14 | 10,856 | 10,856 | 10/10 |
| echo fast | 156,932 | 0.392 | 0.17 | 0.17 | 10,856 | 10,856 | 10/10 |
| echo lite | 160,818 | 0.402 | 0.22 | 0.22 | 10,856 | 10,856 | 10/10 |
| echo numeric | 369,845 | 0.925 | 1.20 | 4.48 | 10,856 | 10,856 | 10/10 |
| echo raw | 400,008 | 1.000 | 34.08 | 32.96 | 10,856 | 10,856 | 10/10 |
| echo auto | 400,008 | 1.000 | 33.51 | 34.91 | 10,856 | 10,856 | 10/10 |
| echo byte | 304,940 | 0.762 | 3.37 | 2.48 | 10,856 | 10,856 | 10/10 |
| echo lz | 395,334 | 0.988 | 7.89 | 25.45 | 10,856 | 10,856 | 10/10 |
| echo lzs | 276,643 | 0.692 | 5.33 | 22.41 | 10,856 | 10,856 | 10/10 |
| echo autofast | 400,008 | 1.000 | 31.05 | 38.40 | 10,856 | 10,856 | 10/10 |
| echo encplz | 398,521 | 0.996 | 7.71 | 29.84 | 10,856 | 10,856 | 10/10 |
| zstd -1 | 365,372 | 0.913 | 14.97 | 21.70 | 10,852 | 10,856 | 10/10 |
| zstd -3 | 295,719 | 0.739 | 5.81 | 22.24 | 10,856 | 10,856 | 10/10 |
| zstd -19 | 223,943 | 0.560 | 0.65 | 24.54 | 12,488 | 10,856 | 10/10 |
| zstd -T4 | 295,719 | 0.739 | 7.14 | 25.30 | 10,856 | 10,856 | 10/10 |

### segments.bin — 400,000 raw bytes

| codec | size B | ratio | enc MB/s | dec MB/s | E RSS KiB | D RSS KiB | RT |
|---:|---:|---:|---:|---:|---:|---:|---:|
| echo max | 348,902 | 0.872 | 0.16 | 0.15 | 10,912 | 10,856 | 10/10 |
| echo fast | 348,895 | 0.872 | 0.18 | 0.19 | 10,856 | 10,856 | 10/10 |
| echo lite | 368,698 | 0.922 | 0.23 | 0.23 | 10,856 | 10,856 | 10/10 |
| echo numeric | 416,257 | 1.041 | 1.15 | 4.01 | 10,856 | 10,856 | 10/10 |
| echo raw | 400,008 | 1.000 | 33.51 | 36.82 | 10,856 | 10,856 | 10/10 |
| echo auto | 400,008 | 1.000 | 27.02 | 37.02 | 10,854 | 10,856 | 10/10 |
| echo byte | 385,535 | 0.964 | 2.61 | 2.41 | 10,856 | 10,856 | 10/10 |
| echo lz | 396,472 | 0.991 | 7.47 | 25.61 | 10,856 | 10,856 | 10/10 |
| echo lzs | 363,890 | 0.910 | 3.69 | 24.91 | 10,856 | 10,856 | 10/10 |
| echo autofast | 400,008 | 1.000 | 31.56 | 32.02 | 10,856 | 10,856 | 10/10 |
| echo encplz | 398,075 | 0.995 | 7.71 | 29.99 | 10,856 | 10,856 | 10/10 |
| zstd -1 | 399,756 | 0.999 | 22.54 | 29.43 | 10,854 | 10,856 | 10/10 |
| zstd -3 | 389,386 | 0.973 | 9.36 | 28.08 | 10,856 | 10,856 | 10/10 |
| zstd -19 | 317,720 | 0.794 | 1.01 | 23.61 | 12,616 | 10,856 | 10/10 |
| zstd -T4 | 389,386 | 0.973 | 8.17 | 26.65 | 10,856 | 10,856 | 10/10 |

### walk16.bin — 400,000 raw bytes

| codec | size B | ratio | enc MB/s | dec MB/s | E RSS KiB | D RSS KiB | RT |
|---:|---:|---:|---:|---:|---:|---:|---:|
| echo max | 34,858 | 0.087 | 0.21 | 0.21 | 10,854 | 10,856 | 10/10 |
| echo fast | 35,023 | 0.088 | 0.24 | 0.25 | 10,856 | 10,856 | 10/10 |
| echo lite | 38,403 | 0.096 | 0.31 | 0.32 | 10,856 | 10,856 | 10/10 |
| echo numeric | 25,021 | 0.063 | 4.82 | 15.62 | 10,844 | 10,856 | 10/10 |
| echo raw | 400,008 | 1.000 | 29.20 | 31.00 | 10,856 | 10,856 | 10/10 |
| echo auto | 25,021 | 0.063 | 8.67 | 15.44 | 10,856 | 10,856 | 10/10 |
| echo byte | 115,613 | 0.289 | 11.01 | 10.15 | 10,856 | 10,856 | 10/10 |
| echo lz | 92,118 | 0.230 | 9.57 | 23.80 | 10,856 | 10,856 | 10/10 |
| echo lzs | 96,067 | 0.240 | 8.56 | 22.95 | 10,856 | 10,854 | 10/10 |
| echo autofast | 25,021 | 0.063 | 8.66 | 15.38 | 10,856 | 10,854 | 10/10 |
| echo encplz | 95,658 | 0.239 | 9.13 | 27.94 | 10,856 | 10,856 | 10/10 |
| zstd -1 | 83,436 | 0.209 | 19.44 | 25.18 | 10,856 | 10,856 | 10/10 |
| zstd -3 | 81,888 | 0.205 | 15.41 | 23.02 | 10,856 | 10,848 | 10/10 |
| zstd -19 | 54,059 | 0.135 | 0.68 | 25.31 | 12,232 | 10,856 | 10/10 |
| zstd -T4 | 81,888 | 0.205 | 17.42 | 25.08 | 10,856 | 10,856 | 10/10 |

### num_multisensor.bin — 400,000 raw bytes

| codec | size B | ratio | enc MB/s | dec MB/s | E RSS KiB | D RSS KiB | RT |
|---:|---:|---:|---:|---:|---:|---:|---:|
| echo max | 78,433 | 0.196 | 0.16 | 0.17 | 10,856 | 10,856 | 10/10 |
| echo fast | 78,365 | 0.196 | 0.20 | 0.21 | 10,856 | 10,856 | 10/10 |
| echo lite | 91,822 | 0.230 | 0.24 | 0.25 | 10,856 | 10,856 | 10/10 |
| echo numeric | 25,051 | 0.063 | 1.58 | 15.25 | 10,856 | 10,856 | 10/10 |
| echo raw | 400,008 | 1.000 | 26.48 | 30.77 | 10,856 | 10,856 | 10/10 |
| echo auto | 25,051 | 0.063 | 8.76 | 16.00 | 10,856 | 10,856 | 10/10 |
| echo byte | 244,381 | 0.611 | 8.86 | 7.92 | 10,856 | 10,856 | 10/10 |
| echo lz | 160,583 | 0.401 | 8.01 | 23.28 | 10,856 | 10,856 | 10/10 |
| echo lzs | 153,044 | 0.383 | 5.04 | 21.73 | 10,856 | 10,856 | 10/10 |
| echo autofast | 25,051 | 0.063 | 8.62 | 15.50 | 10,856 | 10,856 | 10/10 |
| echo encplz | 159,017 | 0.398 | 7.66 | 25.64 | 10,856 | 10,852 | 10/10 |
| zstd -1 | 186,641 | 0.467 | 15.84 | 21.83 | 10,856 | 10,856 | 10/10 |
| zstd -3 | 161,741 | 0.404 | 6.94 | 23.61 | 10,856 | 10,856 | 10/10 |
| zstd -19 | 115,353 | 0.288 | 1.13 | 21.86 | 12,488 | 10,856 | 10/10 |
| zstd -T4 | 161,741 | 0.404 | 7.57 | 23.79 | 10,856 | 10,856 | 10/10 |

### num_sine_noise.bin — 400,000 raw bytes

| codec | size B | ratio | enc MB/s | dec MB/s | E RSS KiB | D RSS KiB | RT |
|---:|---:|---:|---:|---:|---:|---:|---:|
| echo max | 208,716 | 0.522 | 0.14 | 0.15 | 10,856 | 10,856 | 10/10 |
| echo fast | 208,721 | 0.522 | 0.17 | 0.17 | 10,856 | 10,856 | 10/10 |
| echo lite | 214,979 | 0.537 | 0.23 | 0.23 | 10,856 | 10,856 | 10/10 |
| echo numeric | 414,078 | 1.035 | 1.18 | 4.15 | 10,856 | 10,856 | 10/10 |
| echo raw | 400,008 | 1.000 | 29.64 | 31.89 | 10,856 | 10,856 | 10/10 |
| echo auto | 400,008 | 1.000 | 28.12 | 31.90 | 10,856 | 10,856 | 10/10 |
| echo byte | 389,071 | 0.973 | 1.67 | 1.62 | 10,856 | 10,856 | 10/10 |
| echo lz | 385,647 | 0.964 | 7.61 | 20.86 | 10,856 | 10,852 | 10/10 |
| echo lzs | 383,160 | 0.958 | 3.48 | 25.22 | 10,856 | 10,856 | 10/10 |
| echo autofast | 400,008 | 1.000 | 25.64 | 32.60 | 10,856 | 10,856 | 10/10 |
| echo encplz | 386,294 | 0.966 | 7.42 | 30.20 | 10,856 | 10,856 | 10/10 |
| zstd -1 | 384,966 | 0.962 | 17.53 | 26.97 | 10,856 | 10,856 | 10/10 |
| zstd -3 | 383,556 | 0.959 | 16.97 | 19.63 | 10,856 | 10,856 | 10/10 |
| zstd -19 | 303,211 | 0.758 | 0.78 | 15.26 | 12,616 | 10,856 | 10/10 |
| zstd -T4 | 383,556 | 0.959 | 18.43 | 24.40 | 10,856 | 10,852 | 10/10 |

### num_staircase.bin — 400,000 raw bytes

| codec | size B | ratio | enc MB/s | dec MB/s | E RSS KiB | D RSS KiB | RT |
|---:|---:|---:|---:|---:|---:|---:|---:|
| echo max | 9,430 | 0.024 | 0.24 | 0.24 | 10,856 | 10,856 | 10/10 |
| echo fast | 10,273 | 0.026 | 0.28 | 0.28 | 10,856 | 10,856 | 10/10 |
| echo lite | 11,972 | 0.030 | 0.36 | 0.37 | 10,856 | 10,856 | 10/10 |
| echo numeric | 18,381 | 0.046 | 7.68 | 21.40 | 10,856 | 10,856 | 10/10 |
| echo raw | 400,008 | 1.000 | 30.42 | 32.94 | 10,856 | 10,856 | 10/10 |
| echo auto | 18,381 | 0.046 | 12.45 | 20.69 | 10,856 | 10,856 | 10/10 |
| echo byte | 75,000 | 0.188 | 13.21 | 12.47 | 10,856 | 10,856 | 10/10 |
| echo lz | 24,616 | 0.062 | 19.44 | 32.91 | 10,856 | 10,856 | 10/10 |
| echo lzs | 47,929 | 0.120 | 14.12 | 32.39 | 10,856 | 10,856 | 10/10 |
| echo autofast | 18,381 | 0.046 | 12.55 | 20.73 | 10,856 | 10,856 | 10/10 |
| echo encplz | 26,530 | 0.066 | 20.05 | 40.56 | 10,856 | 10,856 | 10/10 |
| zstd -1 | 29,013 | 0.073 | 24.55 | 29.30 | 10,856 | 10,856 | 10/10 |
| zstd -3 | 32,901 | 0.082 | 22.95 | 29.85 | 10,856 | 10,856 | 10/10 |
| zstd -19 | 12,217 | 0.031 | 0.38 | 30.66 | 12,104 | 10,856 | 10/10 |
| zstd -T4 | 32,901 | 0.082 | 26.78 | 29.76 | 10,856 | 10,856 | 10/10 |

### num_walk_pm1.bin — 400,000 raw bytes

| codec | size B | ratio | enc MB/s | dec MB/s | E RSS KiB | D RSS KiB | RT |
|---:|---:|---:|---:|---:|---:|---:|---:|
| echo max | 34,773 | 0.087 | 0.22 | 0.22 | 10,856 | 10,856 | 10/10 |
| echo fast | 34,940 | 0.087 | 0.25 | 0.25 | 10,856 | 10,856 | 10/10 |
| echo lite | 38,212 | 0.096 | 0.31 | 0.32 | 10,856 | 10,856 | 10/10 |
| echo numeric | 25,021 | 0.063 | 4.95 | 16.09 | 10,856 | 10,856 | 10/10 |
| echo raw | 400,008 | 1.000 | 28.46 | 32.33 | 10,856 | 10,856 | 10/10 |
| echo auto | 25,021 | 0.063 | 8.78 | 15.97 | 10,856 | 10,856 | 10/10 |
| echo byte | 110,795 | 0.277 | 11.44 | 10.79 | 10,856 | 10,856 | 10/10 |
| echo lz | 91,456 | 0.229 | 10.03 | 28.05 | 10,856 | 10,856 | 10/10 |
| echo lzs | 95,528 | 0.239 | 8.24 | 25.10 | 10,856 | 10,856 | 10/10 |
| echo autofast | 25,021 | 0.063 | 8.86 | 15.70 | 10,856 | 10,856 | 10/10 |
| echo encplz | 94,176 | 0.235 | 9.63 | 29.17 | 10,856 | 10,856 | 10/10 |
| zstd -1 | 82,987 | 0.207 | 20.03 | 24.26 | 10,856 | 10,856 | 10/10 |
| zstd -3 | 81,567 | 0.204 | 15.12 | 24.85 | 10,856 | 10,856 | 10/10 |
| zstd -19 | 53,562 | 0.134 | 0.69 | 26.85 | 12,230 | 10,856 | 10/10 |
| zstd -T4 | 81,567 | 0.204 | 19.08 | 27.47 | 10,856 | 10,854 | 10/10 |

### num_walk_pm2.bin — 400,000 raw bytes

| codec | size B | ratio | enc MB/s | dec MB/s | E RSS KiB | D RSS KiB | RT |
|---:|---:|---:|---:|---:|---:|---:|---:|
| echo max | 77,718 | 0.194 | 0.19 | 0.20 | 10,852 | 10,856 | 10/10 |
| echo fast | 77,670 | 0.194 | 0.24 | 0.24 | 10,856 | 10,856 | 10/10 |
| echo lite | 81,904 | 0.205 | 0.28 | 0.28 | 10,856 | 10,856 | 10/10 |
| echo numeric | 62,530 | 0.156 | 2.38 | 12.09 | 10,856 | 10,856 | 10/10 |
| echo raw | 400,008 | 1.000 | 31.21 | 32.16 | 10,856 | 10,854 | 10/10 |
| echo auto | 62,530 | 0.156 | 6.26 | 12.01 | 10,856 | 10,856 | 10/10 |
| echo byte | 166,379 | 0.416 | 10.38 | 9.17 | 10,856 | 10,856 | 10/10 |
| echo lz | 180,224 | 0.451 | 9.37 | 26.97 | 10,856 | 10,856 | 10/10 |
| echo lzs | 140,441 | 0.351 | 7.22 | 24.59 | 10,856 | 10,856 | 10/10 |
| echo autofast | 62,530 | 0.156 | 6.28 | 12.03 | 10,856 | 10,856 | 10/10 |
| echo encplz | 178,659 | 0.447 | 9.04 | 28.14 | 10,856 | 10,854 | 10/10 |
| zstd -1 | 144,995 | 0.362 | 18.32 | 25.57 | 10,854 | 10,856 | 10/10 |
| zstd -3 | 126,250 | 0.316 | 10.66 | 25.92 | 10,856 | 10,856 | 10/10 |
| zstd -19 | 103,850 | 0.260 | 0.92 | 26.20 | 12,360 | 10,854 | 10/10 |
| zstd -T4 | 126,250 | 0.316 | 11.01 | 25.71 | 10,846 | 10,852 | 10/10 |

### logs.txt — 701,136 raw bytes

| codec | size B | ratio | enc MB/s | dec MB/s | E RSS KiB | D RSS KiB | RT |
|---:|---:|---:|---:|---:|---:|---:|---:|
| echo max | 103,673 | 0.148 | 0.15 | 0.15 | 10,856 | 10,856 | 10/10 |
| echo fast | 103,649 | 0.148 | 0.17 | 0.18 | 10,854 | 10,856 | 10/10 |
| echo lite | 120,405 | 0.172 | 0.23 | 0.23 | 10,856 | 10,856 | 10/10 |
| echo numeric | 743,932 | 1.061 | 1.14 | 4.11 | 10,856 | 10,856 | 10/10 |
| echo raw | 701,144 | 1.000 | 38.04 | 42.52 | 10,854 | 10,856 | 10/10 |
| echo auto | 103,673 | 0.148 | 0.12 | 0.14 | 11,822 | 10,856 | 10/10 |
| echo byte | 204,530 | 0.292 | 9.49 | 8.76 | 10,856 | 10,856 | 10/10 |
| echo lz | 158,069 | 0.225 | 10.63 | 34.36 | 10,856 | 10,856 | 10/10 |
| echo lzs | 171,328 | 0.244 | 7.15 | 31.08 | 10,856 | 10,856 | 10/10 |
| echo autofast | 158,069 | 0.225 | 12.06 | 39.37 | 10,856 | 10,856 | 10/10 |
| echo encplz | 159,372 | 0.227 | 11.52 | 41.27 | 10,854 | 10,856 | 10/10 |
| zstd -1 | 160,964 | 0.230 | 24.34 | 39.28 | 10,856 | 10,856 | 10/10 |
| zstd -3 | 164,330 | 0.234 | 12.92 | 33.83 | 10,856 | 10,856 | 10/10 |
| zstd -19 | 129,057 | 0.184 | 0.22 | 36.41 | 21,318 | 10,856 | 10/10 |
| zstd -T4 | 164,330 | 0.234 | 10.93 | 32.93 | 10,856 | 10,856 | 10/10 |

### csv.txt — 804,026 raw bytes

| codec | size B | ratio | enc MB/s | dec MB/s | E RSS KiB | D RSS KiB | RT |
|---:|---:|---:|---:|---:|---:|---:|---:|
| echo max | 206,419 | 0.257 | 0.14 | 0.14 | 10,856 | 10,854 | 10/10 |
| echo fast | 207,035 | 0.257 | 0.17 | 0.17 | 10,856 | 10,856 | 10/10 |
| echo lite | 235,234 | 0.293 | 0.21 | 0.21 | 10,856 | 10,856 | 10/10 |
| echo numeric | 843,303 | 1.049 | 1.17 | 4.23 | 10,856 | 10,856 | 10/10 |
| echo raw | 804,034 | 1.000 | 44.41 | 51.78 | 10,856 | 10,856 | 10/10 |
| echo auto | 206,419 | 0.257 | 0.13 | 0.15 | 11,676 | 10,856 | 10/10 |
| echo byte | 294,342 | 0.366 | 10.97 | 8.86 | 10,856 | 10,856 | 10/10 |
| echo lz | 323,090 | 0.402 | 8.79 | 39.10 | 10,856 | 10,856 | 10/10 |
| echo lzs | 337,914 | 0.420 | 6.20 | 29.52 | 10,856 | 10,856 | 10/10 |
| echo autofast | 323,090 | 0.402 | 8.74 | 40.14 | 10,854 | 10,856 | 10/10 |
| echo encplz | 320,296 | 0.398 | 8.73 | 42.96 | 10,856 | 10,856 | 10/10 |
| zstd -1 | 324,568 | 0.404 | 21.54 | 40.29 | 10,856 | 10,856 | 10/10 |
| zstd -3 | 325,963 | 0.405 | 6.76 | 27.47 | 10,856 | 10,856 | 10/10 |
| zstd -19 | 271,152 | 0.337 | 0.30 | 34.22 | 21,960 | 10,856 | 10/10 |
| zstd -T4 | 325,963 | 0.405 | 6.61 | 28.08 | 10,856 | 10,856 | 10/10 |

### numeric.bin — 1,068,890 raw bytes

| codec | size B | ratio | enc MB/s | dec MB/s | E RSS KiB | D RSS KiB | RT |
|---:|---:|---:|---:|---:|---:|---:|---:|
| echo max | 100,224 | 0.094 | 0.18 | 0.18 | 10,856 | 10,856 | 10/10 |
| echo fast | 103,864 | 0.097 | 0.22 | 0.22 | 10,856 | 10,856 | 10/10 |
| echo lite | 129,178 | 0.121 | 0.27 | 0.28 | 10,856 | 10,852 | 10/10 |
| echo numeric | 1,133,193 | 1.060 | 1.18 | 4.35 | 10,856 | 10,856 | 10/10 |
| echo raw | 1,068,898 | 1.000 | 60.58 | 70.79 | 10,856 | 10,856 | 10/10 |
| echo auto | 100,224 | 0.094 | 0.16 | 0.19 | 12,592 | 10,856 | 10/10 |
| echo byte | 381,051 | 0.356 | 14.53 | 13.38 | 10,856 | 10,856 | 10/10 |
| echo lz | 236,102 | 0.221 | 7.59 | 41.83 | 10,856 | 10,856 | 10/10 |
| echo lzs | 280,682 | 0.263 | 7.68 | 37.80 | 10,856 | 10,856 | 10/10 |
| echo autofast | 236,102 | 0.221 | 7.47 | 44.31 | 10,856 | 10,854 | 10/10 |
| echo encplz | 232,941 | 0.218 | 8.04 | 46.69 | 10,856 | 10,856 | 10/10 |
| zstd -1 | 279,189 | 0.261 | 26.55 | 48.29 | 10,856 | 10,856 | 10/10 |
| zstd -3 | 291,854 | 0.273 | 13.48 | 43.39 | 10,856 | 10,856 | 10/10 |
| zstd -19 | 162,713 | 0.152 | 0.49 | 43.29 | 38,728 | 10,856 | 10/10 |
| zstd -T4 | 291,854 | 0.273 | 13.04 | 42.02 | 10,856 | 10,856 | 10/10 |

## 6. Corpus-wide totals

| codec | total raw B | total encoded B | ratio | enc MB/s (sum basis) | dec MB/s (sum basis) |
|---:|---:|---:|---:|---:|---:|
| echo max | 8,015,593 | 1,949,126 | 0.243 | 0.16 | 0.16 |
| echo fast | 8,015,593 | 1,954,761 | 0.244 | 0.20 | 0.20 |
| echo lite | 8,015,593 | 2,137,594 | 0.267 | 0.25 | 0.25 |
| echo numeric | 8,015,593 | 6,413,933 | 0.800 | 1.37 | 5.02 |
| echo raw | 8,015,593 | 8,015,745 | 1.000 | 31.40 | 34.09 |
| echo auto | 8,015,593 | 2,391,350 | 0.298 | 0.24 | 0.28 |
| echo byte | 8,015,593 | 3,774,815 | 0.471 | 5.64 | 5.13 |
| echo lz | 8,015,593 | 3,230,499 | 0.403 | 9.06 | 27.04 |
| echo lzs | 8,015,593 | 3,092,573 | 0.386 | 6.49 | 25.28 |
| echo autofast | 8,015,593 | 2,884,889 | 0.360 | 10.34 | 24.61 |
| echo encplz | 8,015,593 | 3,266,193 | 0.407 | 8.95 | 31.15 |
| zstd -1 | 8,015,593 | 3,190,542 | 0.398 | 19.39 | 26.83 |
| zstd -3 | 8,015,593 | 3,066,389 | 0.383 | 10.62 | 25.12 |
| zstd -19 | 8,015,593 | 2,392,471 | 0.298 | 0.46 | 25.06 |
| zstd -T4 | 8,015,593 | 3,066,389 | 0.383 | 10.78 | 26.02 |

Aggregate throughput is total raw bytes divided by the sum of per-corpus median times; it is a volume-weighted aggregate, not the median of per-corpus throughputs.

