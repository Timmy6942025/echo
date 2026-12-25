# Echo MCU profiles — measured results

Refreshed **2026-12-24** (SPEC 87) on master `81314fe7`. Two measurement
sets live here:

- **Host Pi 4B (SPEC 71, 2026-12-23)**: the MCU profiles built with
  `./build.sh` and measured with `./bench.sh` in this directory against the
  parent `src/` sources. These are host numbers, not ESP32 timing.
- **ESP32-S3 (SPEC 87, 2026-12-24)**: the real ESP-IDF v5.3 firmware under
  `idf/`, built for the attached ESP32-S3 (240 MHz, 8 MB octal PSRAM, 16 MB
  flash, USB-Serial/JTAG). See §7 for the firmware, host reference payload
  sizes and the on-device status.

## Test environment

- Host: Raspberry Pi 4B, ARM64 Cortex-A72 (4 cores), Linux; `gcc (Debian 14.2.0-19) 14.2.0`.
- Flags: `-O3 -std=c11 -Wall -Wextra` plus the per-profile `-D` flags in `README.md` / `build.sh`.
- Corpora (relative to the repo root): `tests/data/telemetry.txt` 177,500 B; `tests/data/tele2.txt` 373,835 B; `tests/data/json.txt` 386,700 B.
- The Pi was shared with sibling crew jobs (`loadavg` 12.3 during the run), so **wall-clock times are noisy** (0.8 s to 21 s for the same work). `bench.sh` sets `ECHO_CPU_TIME=1` and reads the CLI's `cpu=` field (`CLOCK_PROCESS_CPUTIME_ID`, the process CPU time that replaced `clock()`; the CLI's `time=` field is now wall time). CPU times still varied by up to ~20% between two runs under load ~12; the table reports the **median of two runs** and the raw runs are in `esp32/build/bench/bench_run1.tsv` and `bench_run2.tsv`. Compressed sizes are deterministic and identical across both runs.
- `bench.sh` passes the explicit `max` runtime profile to the CLI. The CLI default `auto` now runs the full portfolio (prism/fwdelta/zf5/aurora/...), which bypasses the MCU predictor tables; the MCU profile comparison therefore measures the predictor profiles directly. `auto` sizes on master are reported in §5.
- Source integrity: `sha256sum -c esp32/build/bench/source_hashes.txt` reported `OK` for all `src/*.c` and `src/*.h` files after the benchmark, i.e. the binaries under test match the final sources used for this report.
- Artifacts: `esp32/build/bench/build_output.txt` (full memory arithmetic), `esp32/build/bench/bench.tsv` (raw measurements, run 2), `bench_run1.tsv`, `bench_stdout*.txt`, `esp32/build/bench/*.log` (CLI stderr), `esp32/build/build_output_clean.txt` (clean build log).

## 1. Encode: compressed size, ratio, CPU time

`ratio` is `compressed bytes / input bytes` including the CLI's 8-byte length header. `MB/s_cpu` is `raw bytes / median CPU seconds`.

| Profile | Corpus | Raw B | Compressed B | Ratio | CPU s (median of 2) | MB/s (CPU) | Round-trip |
|---|---|---:|---:|---:|---:|---:|---|
| tiny | telemetry.txt | 177,500 | 16,177 | 0.091 | 0.357 | 0.497 | PASS |
| tiny | tele2.txt | 373,835 | 69,208 | 0.185 | 0.854 | 0.438 | PASS |
| tiny | json.txt | 386,700 | 40,358 | 0.104 | 0.855 | 0.452 | PASS |
| balanced | telemetry.txt | 177,500 | 14,710 | 0.083 | 0.489 | 0.363 | PASS |
| balanced | tele2.txt | 373,835 | 54,681 | 0.146 | 1.204 | 0.310 | PASS |
| balanced | json.txt | 386,700 | 32,582 | 0.084 | 1.072 | 0.361 | PASS |
| max | telemetry.txt | 177,500 | 14,480 | 0.082 | 0.542 | 0.327 | PASS |
| max | tele2.txt | 373,835 | 53,472 | 0.143 | 1.326 | 0.282 | PASS |
| max | json.txt | 386,700 | 31,232 | 0.081 | 1.294 | 0.299 | PASS |
| full | telemetry.txt | 177,500 | 14,477 | 0.082 | 0.695 | 0.255 | PASS |
| full | tele2.txt | 373,835 | 52,605 | 0.141 | 1.788 | 0.209 | PASS |
| full | json.txt | 386,700 | 30,582 | 0.079 | 1.617 | 0.239 | PASS |

The `full` profile is the upstream-default predictor compile (HIBITS=16,
HI=11, MATCH_BITS=19, APM1_SHIFT=0, DROP=0, default mixer layout 0). It is
not the shipped `max` object: the top-level Makefile builds `echo.o` with
`-DECHO_MIX_LAYOUT=58 -DECHO_DROP=96`, so the shipped `max` profile's sizes
differ slightly. The old "full reproduces reference SPEC sizes exactly"
claim no longer holds after the predictor changes since 2026-12-14.

## 2. Cost relative to the full profile

Compressed size (lower is better; `+` means larger):

| Corpus | full B | tiny B | tiny vs full | balanced B | balanced vs full | max B | max vs full |
|---|---:|---:|---:|---:|---:|---:|---:|
| telemetry.txt | 14,477 | 16,177 | +11.7 % | 14,710 | +1.6 % | 14,480 | +0.0 % |
| tele2.txt | 52,605 | 69,208 | +31.6 % | 54,681 | +3.9 % | 53,472 | +1.6 % |
| json.txt | 30,582 | 40,358 | +32.0 % | 32,582 | +6.5 % | 31,232 | +2.1 % |

Encode CPU seconds (median of two runs; lower is better):

| Corpus | full | tiny | balanced | max |
|---|---:|---:|---:|---:|
| telemetry.txt | 0.695 | 0.357 | 0.489 | 0.542 |
| tele2.txt | 1.788 | 0.854 | 1.204 | 1.326 |
| json.txt | 1.617 | 0.855 | 1.072 | 1.294 |

Speedup vs full (median CPU): `tiny` 1.89–2.09×, `balanced` 1.42–1.51×,
`max` 1.25–1.35×. Interpretation: `balanced` gives up 1.6–6.5 % compression
for a 1.42–1.51× CPU speedup and 1/13.6 of the memory. `tiny` gives up
11.7–32.0 % compression for ~2× speed and 0.78 MiB of tables. `max` is close
to full ratio (0.0–2.1 % loss) but still needs 3.20 MiB per predictor and is
only 1.25–1.35× faster.

## 3. Memory measured from the macros (`./build.sh`)

| Profile | Tables (heap) | + LUTs + mixer | + history cap | Full model? | Active models |
|---|---:|---:|---:|---|---:|
| tiny | 782,784 B (0.75 MiB) | 820,672 B (0.78 MiB) | 1,048,576 B | no (`ECHO_DROP_LITE`) | 6/17 |
| balanced | 1,725,120 B (1.65 MiB) | 1,763,008 B (1.68 MiB) | 1,048,576 B | no (`ECHO_DROP_FAST`) | 11/17 |
| max | 3,315,904 B (3.16 MiB) | 3,353,792 B (3.20 MiB) | 1,048,576 B | yes | 17/17 |
| full | 23,900,352 B (22.79 MiB) | 23,938,240 B (22.83 MiB) | 67,108,864 B | yes | 17/17 |

`sizeof(EchoPredictor)` is 22,528 B (the mixer alone is 256×19×4 = 19,456 B).
`apm1` rows are `4096 >> ECHO_APM1_SHIFT`: 128 / 256 / 1024 / 4096 rows
(8,448 / 16,896 / 67,584 / 270,336 B) for tiny / balanced / max / full.
The reduced profiles pair `ECHO_APM1_SHIFT` with `ECHO_APM1_CTX=0`; the
default layout 2 ignores the shift and uses a fixed 2048-row context index,
which overflowed the shrunken table (fixed in SPEC 71). `full` keeps the
upstream default layout 2 and therefore allocates 4096 rows (2048 used).

`ECHO_DROP` does not remove allocations in the MCU profiles: `echo_predictor_init()`
allocates all 12 entry tables and 5 match tables unconditionally, and the
runtime `max` profile keeps the same compile-time mask. The drop column only
describes CPU work. Frozen LUTs occupy another 18,432 B of flash (and are
copied into 18,432 B of `.bss` RAM at startup). These are dense table
allocations; `calloc` pages are lazily touched, inputs ≤ 32 KiB use the
sparse entry/match maps from SPEC 62, and `tbl_alloc` adds up to 72 B of
alignment overhead per table. `ECHO_HIST_MAX=1 MiB` keeps `hist_len` below
`ECHO_MATCH_GATE=4 MiB`, so the match tables stay at `ECHO_MATCH_BITS`;
inputs ≥ 4 MiB trigger the size-gated entry-table scaling (+2 bits) unless
`ECHO_SCALE_MIN` is overridden.

## 4. Round-trip verification

`bench.sh` ran `enc` then `dec` then `cmp -s <original> <restored>` for all 12
profile/corpus combinations: **12 / 12 PASS** in both runs. An independent
explicit check on the balanced binary:

```sh
cd esp32
./echo_mcu enc ../tests/data/telemetry.txt /tmp/mcu_telemetry.enc max
# in=177500 enc=14710 ratio=0.083 time=1.954s (wall; 0.09 MB/s)
./echo_mcu dec /tmp/mcu_telemetry.enc /tmp/mcu_telemetry.dec
# out=177500 time=1.434s (0.12 MB/s)
cmp ../tests/data/telemetry.txt /tmp/mcu_telemetry.dec && echo PASS
# PASS
sha256sum ../tests/data/telemetry.txt /tmp/mcu_telemetry.dec
# 720252bb22e484b56ed4487a16e08e2371c0334e8033d5e642c59189c1441314  (both files)
```

## 5. New codecs/profiles on master (reachability and `auto`)

The MCU binaries link the full CLI codec portfolio (numeric, fb/fb5/fblocal,
fastlz/fastlzh/adlit, plz, pecho, turbo/pturbo, ranku, zfast/zfca/zf5, bcj,
ppm_lite, elza/elza_fast/elza64, prism, aurora2, echotxt/echonn/echosmall),
so the new profiles and codecs are **reachable** in the host-measured MCU
build. They are not governed by the MCU table-size macros: `neural` (34)
uses the separate text-tuned `echonn.o` object with its own fixed table
geometry; `prism` (35) and `fwdelta` (36) use the main predictor with
NCI_SG/MAX scaling; `zf5` (38), `elza64` (codec 4), `aurora` (codec 5,
including `aurora:fast`), Helix v5 and VAX BCJ have their own tables/codecs.
A firmware fork that wants the MCU memory budget back should exclude them
from the link (they are not needed for the reduced CM profiles).

`auto` on master picks the new portfolio and is much smaller than the pure
predictor profiles (all round-trips PASS):

| Profile | telemetry.txt | tele2.txt | json.txt |
|---|---:|---:|---:|
| tiny | 12,080 | 35,111 | 19,741 |
| balanced | 12,051 | 33,754 | 19,322 |
| max | 12,057 | 33,796 | 19,333 |
| full | 12,063 | 33,781 | 19,328 |

On `telemetry.txt` with `echo_mcu` (balanced), explicit new-profile checks
all round-trip: `auto` 12,051 B (= `prism` 12,051 B), `neural` 13,765 B,
`fwdelta` 177,504 B (raw fallback on text), `zf5` 29,463 B, `zf5blk` 29,477 B,
`aurora` 25,237 B, `aurora:fast` 25,095 B, `elza64:1024` 24,583 B,
`helix:1024` 32,309 B. These sizes are not comparable to the MCU predictor
table: they use codecs whose memory is not reduced by the MCU flags.

## 6. Throughput on ESP32-S3 — host scaling arithmetic (not a measurement)

Measured Pi CPU throughput for the recommended profile is **0.310–0.363 MB/s**
(`balanced`, 310–363 KB/s). Scaling only by clock ratio:

```
Pi Cortex-A72 ~1.5 GHz / ESP32-S3 240 MHz = 6.25x slower clock
0.310–0.363 MB/s / 6.25 = 0.050–0.058 MB/s = 50–58 KB/s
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
| Clock only (optimistic) | 6.25× | 50–58 KB/s | 3.1–3.6 s |
| + moderate PSRAM/soft-mul cost | 12.5× | 25–29 KB/s | 6.1–7.1 s |
| + severe cost | 37.5× | 8–10 KB/s | 18–21 s |

For `tiny`, substitute 70–80 KB/s in the clock-only row; for `max`,
45–52 KB/s; for `full`, 33–41 KB/s. These are arithmetic extrapolations from
measured Pi numbers with stated assumptions; the real ESP32-S3 number could
be outside this range. **Benchmark on real hardware before making a product
claim.**

## 7. ESP-IDF firmware on ESP32-S3 (SPEC 87)

`esp32/idf/` is a real ESP-IDF v5.3 project for the ESP32-S3 (8 MB octal
PSRAM, 16 MB flash, USB-Serial/JTAG console). It compiles the unmodified
`src/echo.c`, `proto.c`, `session.c`, `numeric.c` three times with the
`tiny`/`balanced`/`max` flags from §3 (symbol-prefixed via
`components/echo_codec/rename.h`), embeds `tests/data/telemetry.txt`,
`tele2.txt` and `json.txt`, and runs encode+decode roundtrips plus zstd
1.5.7 levels 1/3/19 on the chip. Predictor tables are allocated in PSRAM
with `heap_caps_malloc(MALLOC_CAP_SPIRAM)` via
`--wrap=malloc/calloc/realloc/free` (allocations >= 4096 B); measurements
use `esp_timer_get_time()` and `esp_cpu_get_cycle_count()`.

Build: `idf.py set-target esp32s3 && idf.py build` (ESP-IDF v5.3,
xtensa-esp-elf 13.2.0, `-Os`), image `build/echo_esp32s3.bin` 1,548,816 B
(63% free in the 4 MB factory partition). `src/echo.h` now guards
`ECHO_HIST_MAX` with `#ifndef` so `-DECHO_HIST_MAX=(1u<<20)` takes effect;
the host LTO build is byte-identical to master 95e11ef9 (1,294,868 B,
sha256 5b975b3e...) and `make test` passes (RC=0).

Host reference payload sizes (same flags, `/tmp/echo41_hostref`, raw
`echo_encode` payload = host CLI comp minus the 5-byte compact container
header):

| Profile | telemetry.txt | tele2.txt | json.txt |
|---|---:|---:|---:|
| tiny | 16,172 | 69,203 | 40,353 |
| balanced | 14,705 | 54,676 | 32,577 |
| max | 14,475 | 53,467 | 31,227 |

Host zstd 1.5.7 (CLI): -1 32,447 / 92,554 / 63,192; -3 32,818 / 94,756 /
64,384; -19 24,134 / 75,792 / 50,896.

On-device status: **NOT MEASURED — hardware blocker.** The ESP32-S3
enumerated at 22:42 UTC (USB-Serial/JTAG 303a:1001, serial
E8:3D:C1:FB:ED:D0) and `esptool.py --no-stub flash_id` read the 16 MB
Puya PY25Q128HA (JEDEC 0x85 0x2018) with SFDP. From the first flash
attempt (23:25 UTC) the flash stopped responding: `flash_id` reads
manufacturer 0x1f, device 0xffff ("Detected flash size: Unknown"),
`read_flash_status` 0x1f1f, SFDP `FF FF FF FF`; the stub fails "Unable to
verify flash chip connection", and `--no-stub write_flash`/`read_flash`
hang at "Erasing flash..." / "Configuring flash size..." then "Serial
data stream stopped". The Pi logged "Undervoltage detected"
(`vcgencmd get_throttled` = 0x50000). A root-hub port power cycle
re-enumerated the hub and board but did not recover the flash; RAM
programs loaded with `esptool --no-stub load_ram` calling the ROM
`esp_rom_spiflash_read_user_cmd` (0xAB/0xFF/0x66/0x99) did not recover it
either. The board disconnected from USB at 23:53:02 UTC and did not
re-enumerate; the XIAO never enumerated on USB. No on-device timing or
size is claimed. The firmware image is built and ready to flash once the
board is power-cycled/replaced.

## 8. Verdict

- **Viable:** `balanced` (1.68 MiB tables, 1 MiB history) is the recommended
  ESP32-S3 Plus profile. It keeps 93.5–98.4 % of full compression, runs
  1.42–1.51× faster than full on the host, and needs PSRAM, not internal
  SRAM. `tiny` (0.78 MiB) is the fallback for RAM-constrained or
  latency-sensitive deployments, at an 11.7–32.0 % ratio penalty and ~2×
  speed.
- **Marginal:** `max` (3.20 MiB) fits one session in 8 MiB PSRAM but leaves
  little room for history, output buffers and heap fragmentation. Use only if
  those extra 0.0–2.1 % of bytes matter.
- **Not viable:** the `full` profile (22.83 MiB + 64 MiB history cap).
- Expect roughly **tens of KB/s at best, single-digit to ~10 KB/s at worst**
  on the S3 from the arithmetic above. Echo remains useful only when airtime
  is far more expensive than CPU time (e.g., sub-9.6 kb/s links); it is not a
  high-throughput replacement for zstd on a Wi-Fi link.
- **Firmware ready, on-device run blocked:** `esp32/idf/` builds a
  1,548,816 B ESP-IDF v5.3 image containing all three profiles and zstd
  1.5.7; the attached ESP32-S3's flash stopped responding before the image
  could be written and the board then disconnected from USB (§7). On-device
  numbers remain unmeasured until the board is power-cycled or replaced.
