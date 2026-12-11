# Measured performance vs zstd 1.5.7

All numbers measured on a Raspberry Pi 4B (Cortex-A72, 4 cores), single
thread unless stated.  Reproduce with `bench_pareto.py` (standard corpora,
see `corpora/README.md`) and `bench_scorecard.py` (project dimensions).

## Size, best point per file vs zstd's best level (1..22)

| corpus | echo wins | aggregate vs zstd best point |
|---|---|---|
| Canterbury (11 files) | 11/11 | **-20.8%** (408,839 vs 516,281 B at zstd best point) |
| Calgary (18 files) | 15/18 | **-3.9%** (loses obj1 +260, obj2 +1,520, pic +1,018 B) |
| Silesia (12 files) | 5/12 | -1.3% aggregate, but zstd wins 7 files (webster +756 KB, nci +338 KB, mozilla +248 KB) |
| enwik8 (100 MB) | 1/1 | **-3.9% smaller** than zstd -22 (24,283,695 vs 25,272,471 B; PPM-lite auto) |

## Speed (64 KiB text / 400 KB text, medians)

| | echo | zstd |
|---|---|---|
| fast tier size vs zstd -1 (Canterbury+Calgary) | **3.2% smaller aggregate, wins 24/29 files** (zfast 1,791,673 vs 1,851,025 B) | - |
| fast tier size vs zstd -1 (Silesia) | **3.6% smaller aggregate, wins 15/16 files** (zfast 79,785,941 vs 82,762,756 B; only nci loses) | - |
| fast tier size vs zstd -1 (enwik8, 96 MB) | **7.1% smaller** (zfast 37,774,158 vs 40,675,947 B) | - |
| fast encode (zfast/ZF4) | ~350 MB/s | ~476 MB/s (zstd -1) |
| fast decode (zfast/ZF4) | ~230-350 MB/s | ~600 MB/s (zstd -1); echo wins on telemetry |
| CM encode (auto/max) | 0.2-0.4 MB/s | 1.3 MB/s (zstd -19) |
| CM decode (auto/max) | 0.3-0.7 MB/s | 34-104 MB/s |
| parallel decode (4 threads, pturbo) | **1,093 MB/s** | 388 MB/s |
| parallel CM decode (blocki, 4 threads) | 2.21x at +1.2% size | - |

## Peak RSS (encode, true VmHWM)

| input | echo auto | zstd -19 |
|---|---|---|
| 512 B | **2,456 KiB** | 2,492 KiB |
| 4 KiB | 4,168 | 2,620 |
| 16 KiB | 9,612 | 2,876 |
| 64 KiB | 9,616 | 3,900 |
| 1 MiB | **11,660 KiB** | 21,692 KiB |
| enwik8 | **334 MB** | 850 MB (zstd -22) |

## Incompressible data (10 MiB urandom)

echo falls back to raw: 10,485,765 B at ~315 MB/s (zstd -1: 10,486,014 B).

## Honest summary

echo wins decisively on small/classic corpora, incompressible overhead, memory
at the extremes, and multithreaded throughput; it is roughly level on Silesia
aggregate and now ahead of zstd -22 on large text (enwik8, -3.9%).

The predictor profiles decode 100x+ slower than zstd - the fast tier
(zfast/ZF4) is the zstd-class speed point, and the parallel containers
multiply it.
