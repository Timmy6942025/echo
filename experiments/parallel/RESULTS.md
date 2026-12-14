# Parallel Echo vs zstd -1 (Pi 4B, 4x Cortex-A72)

Investigation: can 4-core parallelism make Echo faster than single-threaded `zstd -1` **without sacrificing ratio**?

## Verdict

**NO.** Parallel Echo never beats single-threaded `zstd -1` in both size and speed: it wins on size (4/4 corpora with 4 fresh or checkpointed blocks) but is 157-375x slower end-to-end. Splitting the stream also destroys most of Echo's ratio advantage — the exact opposite of the hypothesis.

* Size: 4-block fresh Echo was smaller than `zstd -1` on 4/4 corpora, by 1.12-1.50x. Single-stream Echo beat `zstd -1` by 2.92-4.02x, so the fresh-block split gives up roughly half to three quarters of that margin. 8 blocks already lose on telemetry (116,220 B vs 66,975 B for zstd).

* Speed: 4-block Echo was faster on 0/4 corpora. End-to-end wall time (encode + decode) was 157-375x that of single-thread `zstd -1`.

* Both size and speed: 0/4.

## Setup

* Host: Raspberry Pi 4B, 4x Cortex-A72, zstd 1.5.7. Other benchmark processes were active on the machine, so Echo **wall** times carry scheduler noise; the C tool also reports summed per-thread CPU time, which is the load-independent measure of work and of parallel scaling.

* Each 4-8 MB input is a deterministic concatenation of the existing corpora (see `gen_data.py`). No random data is used.

* `zstd` timings are min-of-5 runs (wall and child CPU via `getrusage`); Echo timings are one run each.

* Container header is `4 + 4 + 8 + 8 + 8*nblocks = 28 + 8*nblocks` bytes; `payload` is the sum of independently range-coded block streams. Reported *container* sizes include the header, so they are directly comparable with a `.zst` file.

* All round-trips were verified byte-exact (`ok=1`), and every container was decoded again with a different thread count (`cross_t1.ok=1`), confirming deterministic reconstruction independent of thread count.

## How the parallel codec works

`pecho.c` splits the input into `N` equal blocks (`start_i = len*i/N`). Each pthread worker owns a fresh `EchoPredictor` and calls the unmodified `echo_encode` / `echo_decode` from `../echo.c` on its block. Compressed blocks and their lengths are stored in one container; decoding reads the lengths and dispatches blocks to workers, writing each block into its own slice of the output buffer. No core file was modified.

Two ways of dealing with Echo's stateful predictor were measured:

1. **fresh** — every block starts from an all-zero predictor. Fully parallel, costs ratio because each block pays its own warm-up and cannot use matches from earlier blocks.

2. **warmbits / checkpoint** — block `i>0` first replays the last `W=65536` raw bytes of the preceding block (warmbits) or silently replays the first `W` bytes of the file (checkpoint) before coding its own bytes. In warmbits the replayed bytes are coded into the same range stream and discarded on decode, so decode stays fully parallel but the bytes are transmitted twice. In checkpoint mode the replay emits no bits, but decode becomes two stages: block 0, then all other blocks in parallel.

## Per-file results

### telemetry.txt — 4,260,000 input bytes

| Codec / configuration | Compressed size | Δ vs serial Echo | Encode (s) | Decode (s) | Enc+Dec (s) | Size vs zstd -1 |
|---|---:|---:|---:|---:|---:|---:|
| zstd -1 (single thread) | 66,975 B |  | 0.089 | 0.048 | 0.137 |  |
| zstd -1 -T4 (4 threads) | 66,975 B |  | 0.063 | 0.065 | 0.128 |  |
| Echo 1 block / 1 thread (baseline) | 17,129 B |  | 44.473 | 36.936 | 81.409 | 0.256x |
| Echo fresh, 2 blocks / 2 threads | 31,282 B | +82.63% | 26.904 | 25.063 | 51.967 | 0.467x |
| Echo fresh, 4 blocks / 4 threads | 59,592 B | +247.90% | 19.193 | 18.075 | 37.268 | 0.890x |
| Echo fresh, 8 blocks / 4 threads | 116,220 B | +578.50% | 19.023 | 19.388 | 38.412 | 1.735x |
| Echo warmbits, 4 blocks / 4 threads (W=64 KiB) | 59,787 B | +249.04% | 23.643 | 24.335 | 47.979 | 0.893x |
| Echo checkpoint, 4 blocks / 4 threads (W=64 KiB) | 44,823 B | +161.68% | 21.918 | 25.419 | 47.337 | 0.669x |

* Fresh-block ratio cost (serial → 4 blocks): **+42,463 B (+247.90%)**, and 8 blocks: +99,091 B (+578.50%).

* Checkpoint variant: +27,694 B (+161.68%) vs serial; warmbits: +42,658 B (+249.04%).

* Echo encode CPU work: serial 24.73s, T=4 27.04s summed over workers; encode wall 44.47s → 19.19s (**2.32x**). Decode wall 36.94s → 18.07s (**2.04x**).

* `zstd -1` encode 0.0889s / decode 0.0476s; `-T4` encode 0.0633s / decode 0.0647s. Echo fresh-4 total wall 37.27s vs zstd -1 total 0.1366s (**Echo fresh-4 is 273x slower**).

### tele2.txt — 4,486,020 input bytes

| Codec / configuration | Compressed size | Δ vs serial Echo | Encode (s) | Decode (s) | Enc+Dec (s) | Size vs zstd -1 |
|---|---:|---:|---:|---:|---:|---:|
| zstd -1 (single thread) | 241,481 B |  | 0.099 | 0.037 | 0.136 |  |
| zstd -1 -T4 (4 threads) | 241,481 B |  | 0.055 | 0.096 | 0.151 |  |
| Echo 1 block / 1 thread (baseline) | 60,009 B |  | 49.451 | 48.695 | 98.147 | 0.249x |
| Echo fresh, 2 blocks / 2 threads | 109,876 B | +83.10% | 40.127 | 34.158 | 74.285 | 0.455x |
| Echo fresh, 4 blocks / 4 threads | 209,592 B | +249.27% | 27.235 | 23.918 | 51.153 | 0.868x |
| Echo fresh, 8 blocks / 4 threads | 409,084 B | +581.70% | 22.549 | 22.063 | 44.612 | 1.694x |
| Echo warmbits, 4 blocks / 4 threads (W=64 KiB) | 209,334 B | +248.84% | 23.556 | 21.885 | 45.442 | 0.867x |
| Echo checkpoint, 4 blocks / 4 threads (W=64 KiB) | 181,083 B | +201.76% | 21.364 | 31.794 | 53.158 | 0.750x |

* Fresh-block ratio cost (serial → 4 blocks): **+149,583 B (+249.27%)**, and 8 blocks: +349,075 B (+581.70%).

* Checkpoint variant: +121,074 B (+201.76%) vs serial; warmbits: +149,325 B (+248.84%).

* Echo encode CPU work: serial 28.62s, T=4 32.66s summed over workers; encode wall 49.45s → 27.24s (**1.82x**). Decode wall 48.70s → 23.92s (**2.04x**).

* `zstd -1` encode 0.0991s / decode 0.0374s; `-T4` encode 0.0552s / decode 0.0957s. Echo fresh-4 total wall 51.15s vs zstd -1 total 0.1365s (**Echo fresh-4 is 375x slower**).

### text.txt — 5,390,736 input bytes

| Codec / configuration | Compressed size | Δ vs serial Echo | Encode (s) | Decode (s) | Enc+Dec (s) | Size vs zstd -1 |
|---|---:|---:|---:|---:|---:|---:|
| zstd -1 (single thread) | 1,504,153 B |  | 0.259 | 0.129 | 0.388 |  |
| zstd -1 -T4 (4 threads) | 1,504,153 B |  | 0.214 | 0.093 | 0.307 |  |
| Echo 1 block / 1 thread (baseline) | 515,930 B |  | 61.716 | 64.886 | 126.602 | 0.343x |
| Echo fresh, 2 blocks / 2 threads | 1,016,330 B | +96.99% | 41.858 | 45.790 | 87.648 | 0.676x |
| Echo fresh, 4 blocks / 4 threads | 1,005,964 B | +94.98% | 33.340 | 31.520 | 64.860 | 0.669x |
| Echo fresh, 8 blocks / 4 threads | 1,012,092 B | +96.17% | 30.248 | 21.868 | 52.116 | 0.673x |
| Echo warmbits, 4 blocks / 4 threads (W=64 KiB) | 1,051,091 B | +103.73% | 28.204 | 32.048 | 60.251 | 0.699x |
| Echo checkpoint, 4 blocks / 4 threads (W=64 KiB) | 997,562 B | +93.35% | 31.528 | 35.779 | 67.307 | 0.663x |

* Fresh-block ratio cost (serial → 4 blocks): **+490,034 B (+94.98%)**, and 8 blocks: +496,162 B (+96.17%).

* Checkpoint variant: +481,632 B (+93.35%) vs serial; warmbits: +535,161 B (+103.73%).

* Echo encode CPU work: serial 37.98s, T=4 38.23s summed over workers; encode wall 61.72s → 33.34s (**1.85x**). Decode wall 64.89s → 31.52s (**2.06x**).

* `zstd -1` encode 0.2593s / decode 0.1290s; `-T4` encode 0.2140s / decode 0.0930s. Echo fresh-4 total wall 64.86s vs zstd -1 total 0.3882s (**Echo fresh-4 is 167x slower**).

### binary.bin — 5,537,780 input bytes

| Codec / configuration | Compressed size | Δ vs serial Echo | Encode (s) | Decode (s) | Enc+Dec (s) | Size vs zstd -1 |
|---|---:|---:|---:|---:|---:|---:|
| zstd -1 (single thread) | 2,989,025 B |  | 0.324 | 0.106 | 0.430 |  |
| zstd -1 -T4 (4 threads) | 2,989,025 B |  | 0.207 | 0.121 | 0.329 |  |
| Echo 1 block / 1 thread (baseline) | 1,015,033 B |  | 74.844 | 57.169 | 132.013 | 0.340x |
| Echo fresh, 2 blocks / 2 threads | 2,013,840 B | +98.40% | 43.998 | 46.337 | 90.335 | 0.674x |
| Echo fresh, 4 blocks / 4 threads | 2,022,084 B | +99.21% | 32.809 | 34.892 | 67.701 | 0.677x |
| Echo fresh, 8 blocks / 4 threads | 2,012,016 B | +98.22% | 27.103 | 29.443 | 56.546 | 0.673x |
| Echo warmbits, 4 blocks / 4 threads (W=64 KiB) | 2,104,622 B | +107.35% | 30.339 | 32.592 | 62.931 | 0.704x |
| Echo checkpoint, 4 blocks / 4 threads (W=64 KiB) | 1,999,998 B | +97.04% | 26.642 | 39.220 | 65.862 | 0.669x |

* Fresh-block ratio cost (serial → 4 blocks): **+1,007,051 B (+99.21%)**, and 8 blocks: +996,983 B (+98.22%).

* Checkpoint variant: +984,965 B (+97.04%) vs serial; warmbits: +1,089,589 B (+107.35%).

* Echo encode CPU work: serial 42.04s, T=4 41.48s summed over workers; encode wall 74.84s → 32.81s (**2.28x**). Decode wall 57.17s → 34.89s (**1.64x**).

* `zstd -1` encode 0.3244s / decode 0.1059s; `-T4` encode 0.2071s / decode 0.1215s. Echo fresh-4 total wall 67.70s vs zstd -1 total 0.4303s (**Echo fresh-4 is 157x slower**).

## Analysis

* **The ratio cost is the decisive finding, and it is large.** These corpora are concatenations of the same source files, so a single Echo predictor exploits long-range self-similarity across the whole 4-8 MB stream (telemetry: 17,129 B serial). Cutting that stream into independent 1-2 MB blocks with fresh predictors costs +95% to +250% size (telemetry 4 blocks: 59,592 B; 8 blocks: 116,220 B). Splitting is therefore not ratio-neutral on this data: Echo's state IS most of its compression. The 64 KiB checkpoint recovers part of the loss (telemetry 44,823 B) because it pre-trains the models without retransmitting those bytes, but it cannot reproduce a full stream's history. Warmbits is no better than fresh: the replayed bytes are sent twice and buy almost no extra compression at this block size.

* **Parallel speedup is real but modest (about 1.6-2.3x wall).** Encode wall drops from 44-75 s to 19-33 s and decode from 37-65 s to 18-35 s, while summed worker CPU time is essentially unchanged — the gain comes from using more cores, not less work. It falls short of 4x because the shared machine had other active benchmark processes and because the checkpoint variant has a serial first stage. Even at a perfect 4x, Echo would still be two orders of magnitude slower than zstd -1.

* **zstd -1 is 157-375x faster end-to-end.** Its level-1 LZ codec encodes these files in 0.09-0.32 s and decodes them in 0.04-0.13 s (tens of MB/s per core), versus 19-33 s + 18-35 s for 4-thread Echo. `zstd -1 -T4` cuts encode time further (e.g. 0.324 s -> 0.207 s on binary.bin) but its decode time on these small frames can be slightly worse; the compressed size is identical to -T1.

* **Echo still wins on size, but the margin collapses.** Single-stream Echo is 2.9-4.0x smaller than `zstd -1`; 4-block Echo is only 1.1-1.5x smaller, and 8 blocks are already larger on telemetry. The hypothesis '4-core parallelism without sacrificing ratio' is false on these inputs: to get parallelism you either lose 2-3.5x in size (fresh) or must keep a stateful 2-stage dependency (checkpoint) that still loses 1.6-2.6x in size and most of the decode parallelism.

## Reproduction

```sh
cd /home/timmy/echo/experiments/parallel
python3 gen_data.py
gcc -O3 -march=native -flto -std=c11 -pthread -I.. pecho.c ../echo.c -lm -o pecho
python3 bench.py
python3 make_report.py
```

Raw measurements: `results.json`, `bench.log`, `bench.stdout`. Compressed artifacts are in `out/`.
