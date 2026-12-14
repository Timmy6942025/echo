# Hybrid per-block mode selector — results

All numbers below are **measured on this host** (Pi 4B-class aarch64, November 2026), with 3 repetitions per cell and the minimum encode+decode time reported. Every compressed stream was decoded byte-exactly (`echo_ok`, `zstd_ok` are both 1 for every row). The complete raw dataset is `results.jsonl` and `all_results.csv` in this directory.

## What was built

`hybrid.c` links the untouched core sources (`../../echo.c`, `../../numeric.c`) and implements:

- **Block analyzer** (`classify`, ≤512 B entropy sample, ≤4 KB stride sample). Classes: `incompressible` (CLI-estimator entropy > 7.5 bits/B), `smooth-16bit` (best 1/2/4-lane fraction of 16-bit deltas in [−2,+2] ≥ 0.90), `structured-text` (≥90 % printable and ≥5 % structural characters), `mixed` (everything else).

- **Mode selector**: tries the five Echo modes in measured speed order raw → numeric → lite → fast → max and takes the first whose encoded block fits the size target. General-mode trials use a scratch predictor so rejected candidates never alter the real coder state. Named strategies: `strict` (class → raw/numeric/max), `budget` (target = entropy estimate + 16 B), `oracle` (target = zstd −1's exact block frame size, obtained in an untimed prepass).

- **Fair framing**: both codecs get exactly the same 4-byte big-endian length prefix per block. Echo payloads carry the normal CLI 8-byte header; zstd payloads are one `ZSTD_compressCCtx(..., level=1)` frame per block. Classification and framing are inside Echo's timed encode path; zstd pays no classifier. Echo's general predictor persists across blocks with the same mode (as in the core protocol); zstd frames are independent. Predictors are reset between repetitions, so no pass benefits from a warmed model.

- `make` reproduces the binary; `python3 run_all.py` reruns every measurement (~34 min on this machine).

## Verdict

**Echo hybrid is BOTH smaller and faster than zstd −1 only on incompressible data.** There are **14 of 150 measured cells** where Echo wins on size *and* on encode+decode time; all of them are `random.bin` cells where every block was classified `incompressible` and coded `raw`. Example (4 KB blocks):

- size: **200,588 B** vs 200,686 B (0.049% smaller)

- time: **0.619 ms** vs 1.168 ms (1.89× faster)

This is the theoretically possible case: random bytes cannot be compressed by either codec, so the winner is decided by framing overhead and by refusing to attempt compression. Echo's 8-byte block header beats zstd's ~13-byte frame header, and `raw` is a memcpy while zstd −1 still scans every block. Every other corpus contains blocks that zstd codes at 10–110 MB/s while Echo needs 0.10–0.27 MB/s (general) or 1–9 MB/s (numeric). Measured slowdown is 405–2700× on the four text corpora, 339–1260× on binary.bin and 1.65–41× on the smooth numeric corpora, so no strategy can win both on those blocks.

One cell (`budget`, random.bin, 64 KB) is a 0.96× timing near-tie (0.772 ms vs 0.738 ms) caused by measuring only four blocks; the `strict` and `oracle` measurements at the same block size both show Echo 2×+ faster, and Echo is smaller in all 15 random cells.


## Aggregate over the six required corpora (one block size at a time)

| Strategy | KB | Echo B | zstd B | Δsize | Echo enc+dec s | zstd enc+dec s | Echo/zstd slowdown |
|---|---:|---:|---:|---:|---:|---:|---:|
| strict | 4 | 470,863 | 753,214 | -37.49% | 42.104 | 0.060 | 699.7× |
| strict | 8 | 468,049 | 711,832 | -34.25% | 37.020 | 0.039 | 944.2× |
| strict | 16 | 466,646 | 688,405 | -32.21% | 42.294 | 0.043 | 989.0× |
| strict | 32 | 465,955 | 666,264 | -30.06% | 39.776 | 0.039 | 1020.1× |
| strict | 64 | 465,595 | 646,852 | -28.02% | 30.841 | 0.028 | 1097.6× |
| budget | 4 | 511,270 | 753,214 | -32.12% | 47.158 | 0.067 | 700.7× |
| budget | 8 | 508,451 | 711,832 | -28.57% | 39.923 | 0.051 | 790.1× |
| budget | 16 | 507,054 | 688,405 | -26.34% | 35.551 | 0.039 | 913.1× |
| budget | 32 | 506,366 | 666,264 | -24.00% | 33.532 | 0.035 | 946.3× |
| budget | 64 | 502,826 | 646,852 | -22.27% | 30.332 | 0.029 | 1048.8× |
| oracle | 4 | 509,828 | 753,214 | -32.31% | 17.448 | 0.037 | 471.7× |
| oracle | 8 | 505,815 | 711,832 | -28.94% | 19.009 | 0.036 | 529.0× |
| oracle | 16 | 505,728 | 688,405 | -26.54% | 16.402 | 0.030 | 540.1× |
| oracle | 32 | 504,547 | 666,264 | -24.27% | 16.832 | 0.031 | 539.5× |
| oracle | 64 | 502,988 | 646,852 | -22.24% | 12.913 | 0.024 | 539.6× |

Echo is smaller in every aggregate row, but never faster: the slowdown is 2–3 orders of magnitude. Removing random.bin from the aggregate does not help, because it is the only corpus where Echo wins on speed.

## 1a. Why random wins (exact framing arithmetic)

| KB | Echo B above raw | zstd B above raw | blocks | Echo ms | zstd ms | speedup |
|---|---:|---:|---:|---:|---:|---:|
| 4 | 588 | 686 | 49 | 0.619 | 1.168 | 1.89× |
| 8 | 300 | 350 | 25 | 0.723 | 1.677 | 2.32× |
| 16 | 156 | 182 | 13 | 0.503 | 1.137 | 2.26× |
| 32 | 84 | 98 | 7 | 0.483 | 1.483 | 3.07× |
| 64 | 48 | 56 | 4 | 0.772 | 0.738 | 0.96× |

Echo costs 8 bytes of header + 4 bytes of framing per block (12 B/block); zstd −1 costs a ~13-byte frame plus 4 bytes of framing (~17 B/block). Both store the payload verbatim, so Echo is smaller by construction, and its `raw` path never invokes the range coder.


## 1. Required corpora, `budget` strategy (all block sizes)

| File | KB | Echo B | zstd B | Δsize | Echo enc+dec ms | zstd enc+dec ms | Echo/zstd slowdown | modes R/N/L/F/M |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| tele2.txt | 4 | 61,975 | 107,117 | -42.14% | 9210.450 | 10.898 | 845.2× | 0/0/92/0/0 |
| tele2.txt | 8 | 61,390 | 100,033 | -38.63% | 10281.268 | 14.963 | 687.1× | 0/0/46/0/0 |
| tele2.txt | 16 | 61,105 | 97,186 | -37.13% | 8017.620 | 11.321 | 708.2× | 0/0/23/0/0 |
| tele2.txt | 32 | 60,967 | 92,716 | -34.24% | 8918.079 | 6.828 | 1306.1× | 0/0/12/0/0 |
| tele2.txt | 64 | 60,892 | 92,462 | -34.14% | 6436.479 | 6.267 | 1027.0× | 0/0/6/0/0 |
| telemetry.txt | 4 | 15,868 | 34,252 | -53.67% | 4421.008 | 2.992 | 1477.6× | 0/0/44/0/0 |
| telemetry.txt | 8 | 15,589 | 33,763 | -53.83% | 6803.700 | 2.520 | 2699.9× | 0/0/22/0/0 |
| telemetry.txt | 16 | 15,452 | 33,822 | -54.31% | 2825.440 | 2.598 | 1087.5× | 0/0/11/0/0 |
| telemetry.txt | 32 | 15,387 | 33,062 | -53.46% | 2222.998 | 2.528 | 879.4× | 0/0/6/0/0 |
| telemetry.txt | 64 | 15,350 | 32,918 | -53.37% | 2815.914 | 2.820 | 998.6× | 0/0/3/0/0 |
| json.txt | 4 | 36,554 | 72,916 | -49.87% | 12532.788 | 26.516 | 472.7× | 0/0/95/0/0 |
| json.txt | 8 | 35,971 | 67,281 | -46.54% | 9657.543 | 8.830 | 1093.7× | 0/0/48/0/0 |
| json.txt | 16 | 35,669 | 65,202 | -45.29% | 8107.491 | 6.094 | 1330.4× | 0/0/24/0/0 |
| json.txt | 32 | 35,518 | 63,044 | -43.66% | 8293.554 | 8.778 | 944.8× | 0/0/12/0/0 |
| json.txt | 64 | 35,442 | 62,977 | -43.72% | 6995.048 | 5.095 | 1372.9× | 0/0/6/0/0 |
| text.txt | 4 | 54,321 | 156,265 | -65.24% | 11375.748 | 7.849 | 1449.3× | 0/0/98/0/0 |
| text.txt | 8 | 53,702 | 138,318 | -61.17% | 7168.340 | 15.308 | 468.3× | 0/0/49/0/0 |
| text.txt | 16 | 53,401 | 126,524 | -57.79% | 8261.202 | 7.453 | 1108.4× | 0/0/25/0/0 |
| text.txt | 32 | 53,251 | 114,432 | -53.46% | 8879.076 | 10.360 | 857.1× | 0/0/13/0/0 |
| text.txt | 64 | 53,175 | 97,423 | -45.42% | 7217.790 | 5.795 | 1245.5× | 0/0/7/0/0 |
| binary.bin | 4 | 141,964 | 181,978 | -21.99% | 9617.763 | 17.880 | 537.9× | 0/0/74/0/0 |
| binary.bin | 8 | 141,499 | 172,087 | -17.77% | 6011.700 | 7.230 | 831.5× | 0/0/37/0/0 |
| binary.bin | 16 | 141,271 | 165,489 | -14.63% | 8339.161 | 10.332 | 807.1× | 0/0/19/0/0 |
| binary.bin | 32 | 141,159 | 162,912 | -13.35% | 5218.308 | 5.459 | 955.9× | 0/0/10/0/0 |
| binary.bin | 64 | 137,919 | 161,016 | -14.34% | 6865.820 | 8.205 | 836.8× | 0/0/4/1/0 |
| random.bin | 4 | 200,588 | 200,686 | -0.05% | 0.619 | 1.168 | 0.5× | 49/0/0/0/0 |
| random.bin | 8 | 200,300 | 200,350 | -0.02% | 0.723 | 1.677 | 0.4× | 25/0/0/0/0 |
| random.bin | 16 | 200,156 | 200,182 | -0.01% | 0.503 | 1.137 | 0.4× | 13/0/0/0/0 |
| random.bin | 32 | 200,084 | 200,098 | -0.01% | 0.483 | 1.483 | 0.3× | 7/0/0/0/0 |
| random.bin | 64 | 200,048 | 200,056 | -0.00% | 0.772 | 0.738 | 1.0× | 4/0/0/0/0 |


## 2. Required corpora, `strict` strategy (class → raw/numeric/max)

| File | KB | Echo B | zstd B | Δsize | Echo enc+dec ms | zstd enc+dec ms | Echo/zstd slowdown | modes R/N/L/F/M |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| tele2.txt | 4 | 53,399 | 107,117 | -50.15% | 7880.356 | 11.927 | 660.7× | 0/0/0/0/92 |
| tele2.txt | 8 | 52,819 | 100,033 | -47.20% | 12896.397 | 11.040 | 1168.2× | 0/0/0/0/46 |
| tele2.txt | 16 | 52,530 | 97,186 | -45.95% | 8642.347 | 10.059 | 859.2× | 0/0/0/0/23 |
| tele2.txt | 32 | 52,392 | 92,716 | -43.49% | 9221.014 | 10.485 | 879.4× | 0/0/0/0/12 |
| tele2.txt | 64 | 52,317 | 92,462 | -43.42% | 8599.503 | 5.599 | 1535.9× | 0/0/0/0/6 |
| telemetry.txt | 4 | 14,887 | 34,252 | -56.54% | 4625.939 | 2.979 | 1552.8× | 0/0/0/0/44 |
| telemetry.txt | 8 | 14,610 | 33,763 | -56.73% | 5066.751 | 2.729 | 1856.6× | 0/0/0/0/22 |
| telemetry.txt | 16 | 14,471 | 33,822 | -57.21% | 3109.957 | 7.316 | 425.1× | 0/0/0/0/11 |
| telemetry.txt | 32 | 14,407 | 33,062 | -56.42% | 2855.956 | 2.729 | 1046.5× | 0/0/0/0/6 |
| telemetry.txt | 64 | 14,370 | 32,918 | -56.35% | 3127.073 | 2.366 | 1321.7× | 0/0/0/0/3 |
| json.txt | 4 | 32,095 | 72,916 | -55.98% | 13006.322 | 17.835 | 729.3× | 0/0/0/0/95 |
| json.txt | 8 | 31,504 | 67,281 | -53.18% | 6162.869 | 6.230 | 989.2× | 0/0/0/0/48 |
| json.txt | 16 | 31,205 | 65,202 | -52.14% | 11358.865 | 6.570 | 1728.9× | 0/0/0/0/24 |
| json.txt | 32 | 31,052 | 63,044 | -50.75% | 10084.311 | 5.290 | 1906.3× | 0/0/0/0/12 |
| json.txt | 64 | 30,976 | 62,977 | -50.81% | 6437.035 | 5.031 | 1279.5× | 0/0/0/0/6 |
| text.txt | 4 | 44,622 | 156,265 | -71.44% | 10233.833 | 7.403 | 1382.4× | 0/0/0/0/98 |
| text.txt | 8 | 44,007 | 138,318 | -68.18% | 7013.077 | 7.435 | 943.3× | 0/0/0/0/49 |
| text.txt | 16 | 43,705 | 126,524 | -65.46% | 9784.778 | 7.651 | 1278.9× | 0/0/0/0/25 |
| text.txt | 32 | 43,553 | 114,432 | -61.94% | 9089.492 | 12.229 | 743.3× | 0/0/0/0/13 |
| text.txt | 64 | 43,480 | 97,423 | -55.37% | 6413.218 | 4.947 | 1296.4× | 0/0/0/0/7 |
| binary.bin | 4 | 125,272 | 181,978 | -31.16% | 6357.126 | 18.763 | 338.8× | 0/0/0/0/74 |
| binary.bin | 8 | 124,809 | 172,087 | -27.47% | 5880.464 | 10.240 | 574.3× | 0/0/0/0/37 |
| binary.bin | 16 | 124,579 | 165,489 | -24.72% | 9397.560 | 7.459 | 1259.9× | 0/0/0/0/19 |
| binary.bin | 32 | 124,467 | 162,912 | -23.60% | 8524.835 | 7.167 | 1189.5× | 0/0/0/0/10 |
| binary.bin | 64 | 124,404 | 161,016 | -22.74% | 6263.253 | 9.104 | 688.0× | 0/0/0/0/5 |
| random.bin | 4 | 200,588 | 200,686 | -0.05% | 0.698 | 1.266 | 0.6× | 49/0/0/0/0 |
| random.bin | 8 | 200,300 | 200,350 | -0.02% | 0.564 | 1.534 | 0.4× | 25/0/0/0/0 |
| random.bin | 16 | 200,156 | 200,182 | -0.01% | 0.511 | 3.710 | 0.1× | 13/0/0/0/0 |
| random.bin | 32 | 200,084 | 200,098 | -0.01% | 0.534 | 1.092 | 0.5× | 7/0/0/0/0 |
| random.bin | 64 | 200,048 | 200,056 | -0.00% | 0.467 | 1.051 | 0.4× | 4/0/0/0/0 |


## 3. Required corpora, `oracle` strategy (zstd size as exact target)

| File | KB | Echo B | zstd B | Δsize | Echo enc+dec ms | zstd enc+dec ms | Echo/zstd slowdown | modes R/N/L/F/M |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| tele2.txt | 4 | 61,773 | 107,117 | -42.33% | 3880.687 | 7.142 | 543.4× | 0/0/91/1/0 |
| tele2.txt | 8 | 61,059 | 100,033 | -38.96% | 3540.497 | 7.519 | 470.9× | 0/0/45/1/0 |
| tele2.txt | 16 | 61,105 | 97,186 | -37.13% | 3634.563 | 7.214 | 503.8× | 0/0/23/0/0 |
| tele2.txt | 32 | 60,967 | 92,716 | -34.24% | 4045.264 | 6.070 | 666.4× | 0/0/12/0/0 |
| tele2.txt | 64 | 60,892 | 92,462 | -34.14% | 3185.346 | 6.329 | 503.3× | 0/0/6/0/0 |
| telemetry.txt | 4 | 15,770 | 34,252 | -53.96% | 1704.362 | 2.811 | 606.3× | 0/0/43/1/0 |
| telemetry.txt | 8 | 15,589 | 33,763 | -53.83% | 1681.199 | 2.708 | 620.8× | 0/0/22/0/0 |
| telemetry.txt | 16 | 15,452 | 33,822 | -54.31% | 1513.692 | 3.320 | 455.9× | 0/0/11/0/0 |
| telemetry.txt | 32 | 15,387 | 33,062 | -53.46% | 1878.632 | 2.551 | 736.4× | 0/0/6/0/0 |
| telemetry.txt | 64 | 15,350 | 32,918 | -53.37% | 1403.703 | 2.237 | 627.5× | 0/0/3/0/0 |
| json.txt | 4 | 36,413 | 72,916 | -50.06% | 4787.997 | 10.347 | 462.7× | 0/0/94/1/0 |
| json.txt | 8 | 35,754 | 67,281 | -46.86% | 5677.724 | 10.177 | 557.9× | 0/0/47/1/0 |
| json.txt | 16 | 35,669 | 65,202 | -45.29% | 4220.133 | 5.482 | 769.8× | 0/0/24/0/0 |
| json.txt | 32 | 35,518 | 63,044 | -43.66% | 3659.035 | 5.056 | 723.7× | 0/0/12/0/0 |
| json.txt | 64 | 35,442 | 62,977 | -43.72% | 2624.108 | 4.178 | 628.1× | 0/0/6/0/0 |
| text.txt | 4 | 53,836 | 156,265 | -65.55% | 3674.706 | 8.343 | 440.5× | 0/0/96/2/0 |
| text.txt | 8 | 52,578 | 138,318 | -61.99% | 4146.287 | 7.636 | 543.0× | 0/0/47/2/0 |
| text.txt | 16 | 52,552 | 126,524 | -58.46% | 3928.559 | 6.760 | 581.1× | 0/0/24/1/0 |
| text.txt | 32 | 51,432 | 114,432 | -55.05% | 4350.864 | 10.742 | 405.0× | 0/0/12/1/0 |
| text.txt | 64 | 50,159 | 97,423 | -48.51% | 2897.381 | 5.066 | 571.9× | 0/0/6/1/0 |
| binary.bin | 4 | 141,448 | 181,978 | -22.27% | 3399.055 | 6.982 | 486.8× | 0/0/71/3/0 |
| binary.bin | 8 | 140,535 | 172,087 | -18.33% | 3962.765 | 6.535 | 606.4× | 0/0/34/3/0 |
| binary.bin | 16 | 140,794 | 165,489 | -14.92% | 3104.264 | 6.408 | 484.4× | 0/0/18/1/0 |
| binary.bin | 32 | 141,159 | 162,912 | -13.35% | 2898.215 | 5.775 | 501.9× | 0/0/10/0/0 |
| binary.bin | 64 | 141,097 | 161,016 | -12.37% | 2801.659 | 5.119 | 547.3× | 0/0/5/0/0 |
| random.bin | 4 | 200,588 | 200,686 | -0.05% | 0.746 | 1.364 | 0.5× | 49/0/0/0/0 |
| random.bin | 8 | 200,300 | 200,350 | -0.02% | 0.758 | 1.360 | 0.6× | 25/0/0/0/0 |
| random.bin | 16 | 200,156 | 200,182 | -0.01% | 0.429 | 1.181 | 0.4× | 13/0/0/0/0 |
| random.bin | 32 | 200,084 | 200,098 | -0.01% | 0.331 | 1.008 | 0.3× | 7/0/0/0/0 |
| random.bin | 64 | 200,048 | 200,056 | -0.00% | 0.642 | 1.000 | 0.6× | 4/0/0/0/0 |


## 4. Both-win cells (Echo smaller **and** faster)

| File | KB | Echo B | zstd B | Δsize | Echo enc+dec ms | zstd enc+dec ms | Echo/zstd slowdown | modes R/N/L/F/M | strategy |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|

| random.bin | 4 | 200,588 | 200,686 | -0.05% | 0.698 | 1.266 | 0.6× | 49/0/0/0/0 | strict |
| random.bin | 8 | 200,300 | 200,350 | -0.02% | 0.564 | 1.534 | 0.4× | 25/0/0/0/0 | strict |
| random.bin | 16 | 200,156 | 200,182 | -0.01% | 0.511 | 3.710 | 0.1× | 13/0/0/0/0 | strict |
| random.bin | 32 | 200,084 | 200,098 | -0.01% | 0.534 | 1.092 | 0.5× | 7/0/0/0/0 | strict |
| random.bin | 64 | 200,048 | 200,056 | -0.00% | 0.467 | 1.051 | 0.4× | 4/0/0/0/0 | strict |
| random.bin | 4 | 200,588 | 200,686 | -0.05% | 0.619 | 1.168 | 0.5× | 49/0/0/0/0 | budget |
| random.bin | 8 | 200,300 | 200,350 | -0.02% | 0.723 | 1.677 | 0.4× | 25/0/0/0/0 | budget |
| random.bin | 16 | 200,156 | 200,182 | -0.01% | 0.503 | 1.137 | 0.4× | 13/0/0/0/0 | budget |
| random.bin | 32 | 200,084 | 200,098 | -0.01% | 0.483 | 1.483 | 0.3× | 7/0/0/0/0 | budget |
| random.bin | 4 | 200,588 | 200,686 | -0.05% | 0.746 | 1.364 | 0.5× | 49/0/0/0/0 | oracle |
| random.bin | 8 | 200,300 | 200,350 | -0.02% | 0.758 | 1.360 | 0.6× | 25/0/0/0/0 | oracle |
| random.bin | 16 | 200,156 | 200,182 | -0.01% | 0.429 | 1.181 | 0.4× | 13/0/0/0/0 | oracle |
| random.bin | 32 | 200,084 | 200,098 | -0.01% | 0.331 | 1.008 | 0.3× | 7/0/0/0/0 | oracle |
| random.bin | 64 | 200,048 | 200,056 | -0.00% | 0.642 | 1.000 | 0.6× | 4/0/0/0/0 | oracle |


## 5. Supplementary smooth-16bit corpora, `budget`

| File | KB | Echo B | zstd B | Δsize | Echo enc+dec ms | zstd enc+dec ms | Echo/zstd slowdown | modes R/N/L/F/M |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| walk16.bin | 4 | 27,002 | 100,329 | -73.09% | 71.758 | 13.773 | 5.2× | 0/98/0/0/0 |
| walk16.bin | 8 | 26,029 | 95,077 | -72.62% | 58.608 | 7.976 | 7.3× | 0/49/0/0/0 |
| walk16.bin | 16 | 25,545 | 91,414 | -72.06% | 108.642 | 15.651 | 6.9× | 0/25/0/0/0 |
| walk16.bin | 32 | 25,285 | 90,221 | -71.97% | 45.375 | 6.578 | 6.9× | 0/13/0/0/0 |
| walk16.bin | 64 | 25,158 | 89,040 | -71.75% | 97.799 | 11.244 | 8.7× | 0/7/0/0/0 |
| num_multisensor.bin | 4 | 28,884 | 166,072 | -82.61% | 153.966 | 26.021 | 5.9× | 0/98/0/0/0 |
| num_multisensor.bin | 8 | 27,052 | 163,459 | -83.45% | 57.920 | 11.774 | 4.9× | 0/49/0/0/0 |
| num_multisensor.bin | 16 | 26,095 | 163,252 | -84.02% | 103.791 | 25.306 | 4.1× | 0/25/0/0/0 |
| num_multisensor.bin | 32 | 25,598 | 174,278 | -85.31% | 49.006 | 9.103 | 5.4× | 0/13/0/0/0 |
| num_multisensor.bin | 64 | 25,333 | 175,935 | -85.60% | 92.087 | 13.296 | 6.9× | 0/7/0/0/0 |
| num_staircase.bin | 4 | 20,219 | 25,347 | -20.23% | 60.644 | 11.584 | 5.2× | 0/98/0/0/0 |
| num_staircase.bin | 8 | 19,323 | 23,813 | -18.86% | 26.596 | 4.562 | 5.8× | 0/49/0/0/0 |
| num_staircase.bin | 16 | 18,861 | 24,153 | -21.91% | 57.575 | 8.756 | 6.6× | 0/25/0/0/0 |
| num_staircase.bin | 32 | 18,631 | 24,731 | -24.67% | 26.710 | 3.831 | 7.0× | 0/13/0/0/0 |
| num_staircase.bin | 64 | 18,509 | 25,709 | -28.01% | 54.557 | 8.339 | 6.5× | 0/7/0/0/0 |
| num_walk_pm1.bin | 4 | 27,010 | 99,678 | -72.90% | 93.031 | 12.220 | 7.6× | 0/98/0/0/0 |
| num_walk_pm1.bin | 8 | 26,028 | 94,735 | -72.53% | 63.029 | 8.030 | 7.8× | 0/49/0/0/0 |
| num_walk_pm1.bin | 16 | 25,544 | 91,171 | -71.98% | 93.442 | 12.444 | 7.5× | 0/25/0/0/0 |
| num_walk_pm1.bin | 32 | 25,285 | 89,457 | -71.74% | 45.732 | 6.383 | 7.2× | 0/13/0/0/0 |
| num_walk_pm1.bin | 64 | 25,158 | 88,478 | -71.57% | 99.788 | 11.161 | 8.9× | 0/7/0/0/0 |


These confirm the second half of the theory: numeric coding is dramatically smaller (25 KB vs 83–187 KB) but its measured encode+decode throughput is ~2–4 MB/s, below zstd −1, so the size win never comes with a speed win.


## 6. Classification counts

From `classes.txt` (incompressible / smooth16 / text / mixed):

| File | KB | incompr | smooth16 | text | mixed |
|---|---:|---:|---:|---:|---:|
| tele2.txt | 4 | 0 | 0 | 92 | 0 |
| tele2.txt | 8 | 0 | 0 | 46 | 0 |
| tele2.txt | 16 | 0 | 0 | 23 | 0 |
| tele2.txt | 32 | 0 | 0 | 12 | 0 |
| tele2.txt | 64 | 0 | 0 | 6 | 0 |
| telemetry.txt | 4 | 0 | 0 | 44 | 0 |
| telemetry.txt | 8 | 0 | 0 | 22 | 0 |
| telemetry.txt | 16 | 0 | 0 | 11 | 0 |
| telemetry.txt | 32 | 0 | 0 | 6 | 0 |
| telemetry.txt | 64 | 0 | 0 | 3 | 0 |
| json.txt | 4 | 0 | 0 | 95 | 0 |
| json.txt | 8 | 0 | 0 | 48 | 0 |
| json.txt | 16 | 0 | 0 | 24 | 0 |
| json.txt | 32 | 0 | 0 | 12 | 0 |
| json.txt | 64 | 0 | 0 | 6 | 0 |
| text.txt | 4 | 0 | 0 | 96 | 2 |
| text.txt | 8 | 0 | 0 | 48 | 1 |
| text.txt | 16 | 0 | 0 | 25 | 0 |
| text.txt | 32 | 0 | 0 | 13 | 0 |
| text.txt | 64 | 0 | 0 | 7 | 0 |
| binary.bin | 4 | 0 | 0 | 0 | 74 |
| binary.bin | 8 | 0 | 0 | 0 | 37 |
| binary.bin | 16 | 0 | 0 | 0 | 19 |
| binary.bin | 32 | 0 | 0 | 0 | 10 |
| binary.bin | 64 | 0 | 0 | 0 | 5 |
| random.bin | 4 | 49 | 0 | 0 | 0 |
| random.bin | 8 | 25 | 0 | 0 | 0 |
| random.bin | 16 | 13 | 0 | 0 | 0 |
| random.bin | 32 | 7 | 0 | 0 | 0 |
| random.bin | 64 | 4 | 0 | 0 | 0 |
| walk16.bin | 4 | 0 | 98 | 0 | 0 |
| walk16.bin | 8 | 0 | 49 | 0 | 0 |
| walk16.bin | 16 | 0 | 25 | 0 | 0 |
| walk16.bin | 32 | 0 | 13 | 0 | 0 |
| walk16.bin | 64 | 0 | 7 | 0 | 0 |
| num_multisensor.bin | 4 | 0 | 98 | 0 | 0 |
| num_multisensor.bin | 8 | 0 | 49 | 0 | 0 |
| num_multisensor.bin | 16 | 0 | 25 | 0 | 0 |
| num_multisensor.bin | 32 | 0 | 13 | 0 | 0 |
| num_multisensor.bin | 64 | 0 | 7 | 0 | 0 |
| num_staircase.bin | 4 | 0 | 98 | 0 | 0 |
| num_staircase.bin | 8 | 0 | 49 | 0 | 0 |
| num_staircase.bin | 16 | 0 | 25 | 0 | 0 |
| num_staircase.bin | 32 | 0 | 13 | 0 | 0 |
| num_staircase.bin | 64 | 0 | 7 | 0 | 0 |
| num_walk_pm1.bin | 4 | 0 | 98 | 0 | 0 |
| num_walk_pm1.bin | 8 | 0 | 49 | 0 | 0 |
| num_walk_pm1.bin | 16 | 0 | 25 | 0 | 0 |
| num_walk_pm1.bin | 32 | 0 | 13 | 0 | 0 |
| num_walk_pm1.bin | 64 | 0 | 7 | 0 | 0 |

## Reproduce

```sh
cd /home/timmy/echo/experiments/hybrid
make && python3 run_all.py && python3 make_report.py
```
