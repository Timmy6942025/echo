# Echo MCU profiles — measured results (host, not ESP32)

All numbers below were produced by `./build.sh` and `./bench.sh` in this
directory against the parent directory's existing `echo.c`, `proto.c`,
`cli.c`, `echo.h`, `tables.h`. **No ESP32 hardware was used.** No ESP32 timing
is presented as measured.

## Test environment

- Host: Raspberry Pi 4B, ARM64 Cortex-A72 (4 cores), Linux; `gcc (Debian 14.2.0-19) 14.2.0`.
- Flags: `-O3 -std=c11 -Wall -Wextra -lm` plus the per-profile `-D` flags in `README.md` / `build.sh`.
- Corpora (relative to `/home/timmy/echo`): `telemetry.txt` 177,500 B; `tele2.txt` 373,835 B; `json.txt` 386,700 B.
- The Pi was shared with other compilation/test jobs (`loadavg` 7–10 during the run), so **wall-clock times are noisy** (0.9 s to 23 s for the same work). `bench.sh` uses the CLI's `clock()` CPU time as the primary timing signal; those numbers are stable across runs. Raw wall times remain in `esp32/build/bench/bench.tsv`.
- Source integrity: `sha256sum -c esp32/build/source_hashes.txt` reported `OK` for all five core files after the benchmark, i.e. the binaries under test match the final sources used for this report.
- Artifacts: `esp32/build/build_output.txt` (full memory arithmetic), `esp32/build/bench/bench.tsv` (raw measurements), `esp32/build/bench/*.log` (CLI stderr).

## 1. Encode: compressed size, ratio, CPU time

`ratio` is `compressed bytes / input bytes` including the CLI's 8-byte length header. `MB/s_cpu` is `raw bytes / clock() seconds`.

| Profile | Corpus | Raw B | Compressed B | Ratio | CPU s | MB/s (CPU) | Round-trip |
|---|---|---:|---:|---:|---:|---:|---|
| tiny | telemetry.txt | 177,500 | 16,380 | 0.092 | 0.630 | 0.282 | PASS |
| tiny | tele2.txt | 373,835 | 68,378 | 0.183 | 1.473 | 0.254 | PASS |
| tiny | json.txt | 386,700 | 40,074 | 0.104 | 1.409 | 0.274 | PASS |
| balanced | telemetry.txt | 177,500 | 15,422 | 0.087 | 0.771 | 0.230 | PASS |
| balanced | tele2.txt | 373,835 | 58,258 | 0.156 | 1.907 | 0.196 | PASS |
| balanced | json.txt | 386,700 | 34,148 | 0.088 | 1.570 | 0.246 | PASS |
| max | telemetry.txt | 177,500 | 15,274 | 0.086 | 1.037 | 0.171 | PASS |
| max | tele2.txt | 373,835 | 56,316 | 0.151 | 2.382 | 0.157 | PASS |
| max | json.txt | 386,700 | 32,744 | 0.085 | 2.535 | 0.153 | PASS |
| full | telemetry.txt | 177,500 | 14,814 | 0.083 | 1.169 | 0.152 | PASS |
| full | tele2.txt | 373,835 | 54,735 | 0.146 | 2.939 | 0.127 | PASS |
| full | json.txt | 386,700 | 31,568 | 0.082 | 2.973 | 0.130 | PASS |

`full` reproduces the reference `SPEC.md` sizes exactly (14,814 / 54,735 / 31,568 B), which is a useful sanity check that the profile flags are the only difference.

## 2. Cost relative to the full profile

Compressed size (lower is better; `+` means larger):

| Corpus | full B | tiny B | tiny vs full | balanced B | balanced vs full | max B | max vs full |
|---|---:|---:|---:|---:|---:|---:|---:|
| telemetry.txt | 14,814 | 16,380 | +10.6 % | 15,422 | +4.1 % | 15,274 | +3.1 % |
| tele2.txt | 54,735 | 68,378 | +24.9 % | 58,258 | +6.4 % | 56,316 | +2.9 % |
| json.txt | 31,568 | 40,074 | +26.9 % | 34,148 | +8.2 % | 32,744 | +3.7 % |

Encode CPU seconds (lower is better):

| Corpus | full | tiny | balanced | max |
|---|---:|---:|---:|---:|
| telemetry.txt | 1.169 | 0.630 | 0.771 | 1.037 |
| tele2.txt | 2.939 | 1.473 | 1.907 | 2.382 |
| json.txt | 2.973 | 1.409 | 1.570 | 2.535 |

Interpretation: `balanced` gives up 4–8 % compression for a 1.2–1.9× CPU
speedup and 1/13 of the memory. `tiny` gives up 11–27 % compression for about
2× speed and 0.76 MiB of tables. `max` is close to full ratio (3–4 % loss) but
still needs 3.15 MiB per predictor and is only ~1.1–1.2× faster.

## 3. Memory measured from the macros (`./build.sh`)

| Profile | Tables (heap) | + LUTs + mixer | + history cap | Full model? | Active models |
|---|---:|---:|---:|---|---:|
| tiny | 778,560 B (0.74 MiB) | 799,296 B (0.76 MiB) | 1,048,576 B | no (`ECHO_DROP_LITE`) | 6/17 |
| balanced | 1,716,672 B (1.64 MiB) | 1,737,408 B (1.66 MiB) | 1,048,576 B | no (`ECHO_DROP_FAST`) | 11/17 |
| max | 3,282,112 B (3.13 MiB) | 3,302,848 B (3.15 MiB) | 1,048,576 B | yes | 17/17 |
| full | 23,765,184 B (22.66 MiB) | 23,785,920 B (22.68 MiB) | 67,108,864 B | yes | 17/17 |

`ECHO_DROP` does not remove allocations in the current `echo.c`; the drop
column only describes CPU work. Frozen LUTs occupy another 18,432 B of flash
(and are copied into 18,432 B of `.bss` RAM at startup); `sizeof(EchoPredictor)` is 3,160 B.

## 4. Round-trip verification

`bench.sh` ran `enc` then `dec` then `cmp -s <original> <restored>` for all 12
profile/corpus combinations: **12 / 12 PASS**. An independent explicit check:

```sh
cd /home/timmy/echo
./esp32/echo_mcu enc telemetry.txt /tmp/mcu_telemetry.enc
# in=177500 enc=15422 ratio=0.087 time=0.745s (0.24 MB/s)
./esp32/echo_mcu dec /tmp/mcu_telemetry.enc /tmp/mcu_telemetry.dec
# out=177500 time=0.738s (0.24 MB/s)
cmp telemetry.txt /tmp/mcu_telemetry.dec && echo PASS
# PASS
sha256sum telemetry.txt /tmp/mcu_telemetry.dec
# 720252bb22e484b56ed4487a16e08e2371c0334e8033d5e642c59189c1441314  (both files)
```

## 5. Throughput on ESP32-S3 — scaling arithmetic, NOT a measurement

Measured Pi CPU throughput for the recommended profile is **0.196–0.246 MB/s**
(`balanced`, 196–246 KB/s). Scaling only by clock ratio:

```
Pi Cortex-A72 ~1.5 GHz / ESP32-S3 240 MHz = 6.25x slower clock
0.196–0.246 MB/s / 6.25 = 0.031–0.039 MB/s = 31–39 KB/s
```

That is an optimistic ceiling. The ESP32-S3 additionally pays for:

- PSRAM random accesses instead of LPDDR4/cache-friendly DRAM (12 context
  lookups per byte, plus 5 match tables);
- software 64×64 multiply in the range coder (Xtensa has no such instruction);
- a slower single issue core, and `-Os` rather than this host's `-O3`.

Applying a conservative 2× / 4× / 6× penalty on top of the clock ratio gives
the following **scenarios, not measured values**:

| Scenario | Effective slowdown vs Pi | `balanced` throughput | Time to encode 177.5 KB telemetry |
|---|---:|---:|---:|
| Clock only (optimistic) | 6.25× | 31–39 KB/s | 4.6–5.7 s |
| + moderate PSRAM/soft-mul cost | 12.5× | 16–20 KB/s | 9–11 s |
| + severe cost | 37.5× | 5–7 KB/s | 27–35 s |

For `tiny`, substitute 41–45 KB/s in the clock-only row. These are arithmetic
extrapolations from measured Pi numbers with stated assumptions; the real
ESP32-S3 number could be outside this range. **Benchmark on real hardware
before making a product claim.**

## 6. Verdict

- **Viable:** `balanced` (1.66 MiB tables, 1 MiB history) is the recommended
  ESP32-S3 Plus profile. It keeps 92–96 % of full compression and needs PSRAM,
  not internal SRAM. `tiny` (0.76 MiB) is the fallback for RAM-constrained or
  latency-sensitive deployments, at a 11–27 % ratio penalty.
- **Marginal:** `max` (3.15 MiB) fits one session in 8 MiB PSRAM but leaves
  little room for history, output buffers and heap fragmentation. Use only if
  those extra 3–4 % of bytes matter.
- **Not viable:** the `full` profile (22.68 MiB + 64 MiB history cap).
- Expect roughly **tens of KB/s at best, single-digit KB/s at worst** on the
  S3 from the arithmetic above. Echo remains useful only when airtime is far
  more expensive than CPU time (e.g. sub-9.6 kb/s links); it is not a
  high-throughput replacement for zstd on a Wi-Fi link.
