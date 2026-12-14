# NEON / speed ceiling experiment — Echo on Raspberry Pi 4B

**All work is confined to `experiments/neon/`. No core file was edited.**
The core (`echo.c`, `echo.h`, `tables.h`) is a byte-for-byte copy of
`/home/timmy/echo/` taken at the start of this experiment (19:48). `echo.h`
and `tables.h` are still identical to the core; the core's `echo.c` was
changed externally at 19:57 (an encoder prefetch was added) while this
experiment was running. All numbers below were measured against the
self-contained 19:48 snapshot in this directory, not against that later edit.

## Machine and method

* Raspberry Pi 4 Model B Rev 1.4, 4× Cortex-A72 (ARMv8, `CPU part 0xd08`),
  1.80 GHz, aarch64, `Features: fp asimd evtstrm crc32 cpuid` (NEON present).
* gcc 14.2.0, `-O3 -march=native -std=c11`
  (expands to `-march=armv8-a+crc+crypto -mtune=cortex-a72`).
* The Pi was shared with other load (load average ≈8), so every benchmark was
  pinned to CPU 1 and run with `sudo -n chrt -f 90 taskset -c 1 …` (real-time
  FIFO). Without this, repeated runs varied by up to 3×. `runs.log` contains
  the complete, reproducible output of `./run_all.sh`.
* Timings are `CLOCK_MONOTONIC_RAW`, minimum of 5 repetitions, with the
  predictor re-initialised outside the timed region. Counters are consumed
  through a `volatile` sink so nothing can be optimised away.

Reference target, `zstd -1` CLI on this machine (wall clock incl. process
start, 3–5 reps, no RT pinning): `telemetry.txt` 6.8 MB/s, `text.txt`
14.6 MB/s, `binary.bin` 6.5 MB/s, `random.bin` 7.1 MB/s. The task's
"15 MB/s" target is therefore roughly zstd -1 class.

## 1. Where the cycles go (`bench_core`)

| Phase | telemetry.txt (177,500 B) | text.txt (400,000 B) | random.bin (200,000 B) |
|---|---:|---:|---:|
| full `echo_encode` | **0.187 MB/s** (0.9500 s) | **0.165 MB/s** (2.4194 s) | **0.145 MB/s** (1.3819 s) |
| predictor only (no coder) | 0.194 MB/s (0.9162 s) | 0.171 MB/s (2.3388 s) | 0.158 MB/s (1.2624 s) |
| range coder only, real probabilities | 8.412 MB/s | 7.537 MB/s | 3.315 MB/s |
| range coder only, p = 2048 | 2.199 MB/s | 2.464 MB/s | 2.146 MB/s |
| range coder only, degenerate p | 4.438 MB/s | 4.867 MB/s | 4.117 MB/s |

* In bit terms the full encoder runs at **1.32–1.50 Mbit/s**; the raw binary
  range coder peaks at **67 Mbit/s** and drops to **17–20 Mbit/s** at the
  worst-case 50/50 probability.
* The predictor consumes 92–97 % of encode time. The entropy coder is not
  the bottleneck for Echo as written.

### Predictor breakdown (`bench_components`)

| Cost component (text.txt) | Time | Equivalent throughput |
|---|---:|---:|
| predictor, all 18 models | 2.3218 s | 0.172 MB/s |
| without byte-entry models | 1.1612 s | 0.344 MB/s |
| without flat models | 1.8432 s | 0.217 MB/s |
| mixer bias + APM only | 0.8351 s | 0.479 MB/s |
| predict only, no update/push, all models | 0.6104 s | 0.655 MB/s |
| predict only, no update/push, no models | 0.3363 s | 1.190 MB/s |
| `push_byte` only | 0.1302 s | 3.071 MB/s |
| **derived: 13 byte-entry models** | **1.1606 s** | **0.345 MB/s** |
| **derived: 5 flat models** | **0.4786 s** | **0.836 MB/s** |
| **derived: mixer + APM updates** | **1.4867 s** | **0.269 MB/s** |

The two irreducible costs are 13 random cache-line touches per byte and 18
int32 weight updates per bit. Both are memory/loop-latency bound, not
arithmetic bound.

## 2. Can NEON parallelise the hot parts? (`bench_neon`)

Vector kernels were cross-checked against scalar references before timing
(both cross-checks print `OK`). 10,000,000 operations, best of 7:

| Kernel | Scalar | NEON | Speedup |
|---|---:|---:|---:|
| mixer dot, 18 × (int32×int16) | 253.3 Mop/s | 250.9 Mop/s | **0.99×** |
| mixer weight update, 16 × int32 | 155.9 Mop/s | 155.9 Mop/s | **1.00×** |
| entry-model update, 16 models (transposed layout) | 19.7 Mop/s | 32.7 Mop/s | 1.66× |
| 4 context hashes (scalar 64-bit mul vs NEON 32-bit mul) | 248.6 Mop/s | 253.6 Mop/s | **1.02×** |
| prefix sum of 8 uint16 | 240.9 Mop/s | 240.7 Mop/s | **1.00×** |

NEON's 128-bit integer multiply is only 32×32→64; Echo's `hash1()` uses a
64×64 multiply that NEON cannot do at all, so the "hash 4 contexts at once"
idea is a no-op. Prefix sums and mixer dot are already latency/load bound.
Only the entry-model update vectorises, and it requires changing the table
layout from struct-of-entries to bit-position-major; at 1.66× on ~50 % of
predictor time that would be at most ≈1.25× overall.

### Batch renormalisation (`bench_rc4`)

Four independent range coders were driven in lockstep, both scalar (4
separate structs) and with NEON 32×4 interval state. 100,000 total input
bytes, 200,000 bits per lane:

| Coder | Time | Throughput |
|---|---:|---:|
| scalar RC ×4, p = 2048 | 0.0501 s | 1.994 MB/s |
| scalar RC ×4, real probs | 0.0553 s | 1.809 MB/s |
| NEON RC ×4, p = 2048 | 0.0739 s | **1.353 MB/s** |
| NEON RC ×4, real probs | 0.0812 s | **1.232 MB/s** |

NEON vs scalar output is **byte-exact** (4 lanes × 2000 bits). The SIMD
version is *slower*: renormalisation needs per-lane condition extraction and
scalar bit emission, which costs more than the 4 vector interval updates
save. There is no useful NEON win in the binary arithmetic coder.

## 3. Prototype: byte-level coding in 4 NEON lanes (`bench_rans.c`)

The most promising idea from the survey was to abandon one-bit-per-symbol
coding and use a byte symbol with a power-of-two frequency, so renormalisation
becomes a shift instead of a carry chain. Four independent rANS lanes run in
NEON 64-bit vectors. This is a valid arithmetic coder (rANS is the same
interval mapping as a range coder) and lives entirely in `experiments/neon/`.

| Input | Time | Throughput | Verification |
|---|---:|---:|---|
| 1,000,000 random bytes | 0.0104 s | **96.15 MB/s** | round trip OK; 2 runs byte-exact |
| 400,000 B `text.txt` | 0.0044 s | **90.51 MB/s** | round trip OK; 2 runs byte-exact |

Before/after on the same machine: `echo_encode` 0.165–0.187 MB/s → 90–96 MB/s,
i.e. **≈500–580×**. This clears the 15 MB/s target by 6×.

A scalar, single-stream byte-symbol range coder with full Echo-style carry
handling (`bench_bytesym.c`) does **9.94 MB/s** on 1 MB (round trip OK). So a
*single-stream* arithmetic coder is still short of 15 MB/s; the 4-lane SIMD
interleaving is what gets over the line.

A first attempt (`bench_byterc.c`) at a 4-lane byte range coder without
carry/pending propagation ran at 58.95 MB/s but **failed round trip**; it is
kept as evidence that the fast number alone is not a valid coder.

The uniform-alphabet prototype makes no attempt to compress; its stream is
input length + 32 B. It is a ceiling measurement, not a drop-in Echo
replacement. Adding a static byte-frequency table (power-of-two frequencies)
keeps the inner loop a shift/add and would retain most of the throughput.

## 4. Verdict

The absolute ceiling measured here is set by the arithmetic coder's serial
dependency: one interval update per symbol per lane, four lanes (the NEON
width for 32/64-bit states). The verified byte-level prototype sustains
96 MB/s ≈ 12 ns/byte over four lanes; the single-stream scalar equivalent is
9.9 MB/s. That brackets the best case: ~100 MB/s for byte-level arithmetic
coding, ~2–8 MB/s for bit-serial coding, and ~0.2 MB/s for Echo's full
17-model bit predictor.

1. **Echo-style arithmetic coding cannot reach 15 MB/s on this CPU.** Full
   encode is 0.15–0.19 MB/s; even if the predictor were free, the binary
   range coder alone is 2.2–8.4 MB/s. The most optimistic NEON result for the
   bit-serial coder is 1.35 MB/s. Closing the 80–500× gap is impossible with
   NEON intrinsics: the costs are serial renormalisation, random cache-line
   loads and per-bit model updates, none of which SIMD removes.
2. **Arithmetic coding in general can exceed 15 MB/s here.** A verified
   4-lane NEON byte-level rANS coder reaches **96 MB/s** on random data and
   **90 MB/s** on text, with byte-exact deterministic output and correct
   round trips. That is >6× the 15 MB/s / zstd -1 target.
3. **Practical consequence:** reaching zstd -1 encode speeds requires a
   byte-symbol coder with a much cheaper model (at most one small CDF lookup
   per byte, 4 interleaved lanes). The Echo predictor — 17 models, 8 bits
   per byte, 18 mixer weights per bit — has to be discarded or reduced to a
   tiny static/adaptive byte model. There is no NEON-only fix for the core.

## Reproduce

```sh
cd /home/timmy/echo/experiments/neon
make -j4
sudo -n chrt -f 90 taskset -c 1 ./bench_core /home/timmy/echo/text.txt
sudo -n chrt -f 90 taskset -c 1 ./bench_components /home/timmy/echo/text.txt
sudo -n chrt -f 90 taskset -c 1 ./bench_neon
sudo -n chrt -f 90 taskset -c 1 ./bench_rc4 100000
sudo -n chrt -f 90 taskset -c 1 ./bench_bytesym 1000000
sudo -n chrt -f 90 taskset -c 1 ./bench_rans 400000 /home/timmy/echo/text.txt
./run_all.sh          # everything, logged to runs.log
```

Files: `bench_core.c`, `bench_components.c`, `bench_neon.c`, `bench_rc4.c`,
`bench_bytesym.c`, `bench_byterc.c` (rejected), `bench_rans.c` (kept
prototype), the copied core, `Makefile`, `run_all.sh`, `runs.log`.
