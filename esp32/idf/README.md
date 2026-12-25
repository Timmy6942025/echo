# Echo ESP-IDF firmware for ESP32-S3

Real ESP-IDF v5.3 project that runs the unmodified Echo predictor sources on
an ESP32-S3 and measures encode/decode throughput, cycles/byte, PSRAM use and
roundtrip correctness on the three embedded `tests/data/` corpora. It also
runs zstd (levels 1, 3 and 19) on the same chip and corpora for comparison.

## Hardware

- ESP32-S3 (QFN56, rev v0.2), 240 MHz, 40 MHz crystal
- 8 MB embedded octal PSRAM (AP_3v3)
- 16 MB quad SPI flash (Puya PY25Q128HA, JEDEC 0x85 0x2018)
- USB-Serial/JTAG console (`303a:1001`) on `/dev/ttyACM0`

## Build

```sh
source /home/timmy/esp/esp-idf/export.sh
cd esp32/idf
idf.py set-target esp32s3
idf.py build
```

The first configure downloads `rderr/esp-idf-zstd` 1.5.7 from the ESP-IDF
component registry (internet required; `espressif/zstd` does not exist in the
registry). The component is cached in `managed_components/` (gitignored).

The build uses `-Os -ffunction-sections -fdata-sections` and
`-Wl,--gc-sections` (ESP-IDF defaults plus explicit flags on the echo
component). `set(COMPONENTS main)` trims the build to the components main
actually requires.

## Flash and capture

```sh
idf.py -p /dev/ttyACM0 flash
python capture.py --port /dev/ttyACM0 --out results/console.log
```

`capture.py` reopens the port across USB-Serial/JTAG re-enumeration and stops
when the firmware prints `ECHO_DONE`. The firmware waits 3 s after boot so the
host can open the port. The console is USB-Serial/JTAG
(`CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG=y`); 115200 is passed to the host reader
(USB CDC ignores the baud rate).

## What is compiled

`components/echo_codec/CMakeLists.txt` compiles the unmodified repository sources
`src/echo.c`, `src/proto.c`, `src/session.c` and `src/numeric.c` three times
with the `tiny`, `balanced` and `max` flags from `esp32/build.sh`:

| profile | flags |
|---|---|
| tiny | `ECHO_HIBITS=11 ECHO_HIBITS_HI=8 ECHO_MATCH_BITS=13 ECHO_MATCH_CANDS=2 ECHO_MATCH_VMAX=32 ECHO_APM1_SHIFT=5 ECHO_APM1_CTX=0 ECHO_HIST_MAX=(1u<<20) ECHO_DROP=ECHO_DROP_LITE` |
| balanced | `ECHO_HIBITS=12 ECHO_HIBITS_HI=9 ECHO_MATCH_BITS=15 ECHO_MATCH_CANDS=3 ECHO_MATCH_VMAX=64 ECHO_APM1_SHIFT=4 ECHO_APM1_CTX=0 ECHO_HIST_MAX=(1u<<20) ECHO_DROP=ECHO_DROP_FAST` |
| max | `ECHO_HIBITS=13 ECHO_HIBITS_HI=10 ECHO_MATCH_BITS=16 ECHO_MATCH_CANDS=3 ECHO_MATCH_VMAX=64 ECHO_APM1_SHIFT=2 ECHO_APM1_CTX=0 ECHO_HIST_MAX=(1u<<20) ECHO_DROP=0u` |

Each copy is renamed with `-DECHO_PREFIX=<profile>_` and
`components/echo_codec/rename.h`, so one firmware image contains all three
profiles. `src/fb.c` (needed by `session.c`) is compiled once with
`-DRECIP=0`: Xtensa GCC has no `__uint128_t`, and `RECIP=0` selects the
portable exact-division path in `fb.c`. The host build is unchanged.

`src/echo.h` now guards `ECHO_HIST_MAX` with `#ifndef`, so `-DECHO_HIST_MAX`
takes effect without the guarded-copy workaround that `esp32/build.sh` used.

## Memory and measurement

`main/echo_wrap.c` provides `__wrap_malloc/calloc/realloc/free` (linked with
`-Wl,--wrap=...`). Allocations of 4096 B or more go to
`heap_caps_malloc(..., MALLOC_CAP_SPIRAM)` (predictor tables, history buffer,
output buffers, zstd contexts/workspace); smaller allocations stay in internal
RAM. If a PSRAM allocation fails it falls back to internal RAM.

`main/main.c` embeds `tests/data/telemetry.txt` (177,500 B), `tele2.txt`
(373,835 B) and `json.txt` (386,700 B) with `target_add_binary_data`. For each
profile and corpus it:

1. allocates the encoder in PSRAM, calls `echo_stream_enc_init()` (measures
   init time and PSRAM/internal RAM used by the predictor tables),
2. times `echo_stream_encode()` with `esp_timer_get_time()` and
   `esp_cpu_get_cycle_count()` (32-bit cycle counter wrap is reconstructed
   from the timer),
3. frees the encoder, allocates the decoder, times `echo_stream_decode()`,
4. compares the decoded bytes with the original and prints one
   `ECHO_RESULT` line with frame/payload size, ratio, encode/decode us,
   cycles, MB/s, cycles/byte, init times, PSRAM/internal predictor bytes,
   peak PSRAM use and roundtrip PASS/FAIL.

The compressed payload is the `clen` field of the ESP/1 compact frame
(`varint plain_len | varint clen | payload`); the frame adds 5-6 bytes of
varint header. The host MCU results in `../RESULTS.md` include the CLI's
5-byte compact container header for these corpora, so host `comp - 5` should
equal the on-device payload exactly.

zstd uses the `rderr/esp-idf-zstd` component (zstd 1.5.7). `ZSTD_CCtx` and
`ZSTD_DCtx` are created before timing, so the timed region is
`ZSTD_compressCCtx()` / `ZSTD_decompressDCtx()` only (matching Echo's
excluded predictor init). Level 19 default parameters need ~8.5 MB of tables
for a 386 KB input; if the default level 19 fails to allocate, the firmware
runs a capped variant (`windowLog=19, chainLog=18, hashLog=18`) and labels it
`level=19c`.

## sdkconfig.defaults

- `CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ_240=y`
- `CONFIG_SPIRAM=y`, `CONFIG_SPIRAM_MODE_OCT=y`, `CONFIG_SPIRAM_SPEED_80M=y`
- `CONFIG_ESPTOOLPY_FLASHSIZE_16MB=y`, `CONFIG_ESPTOOLPY_FLASHMODE_DIO=y`,
  `CONFIG_ESPTOOLPY_FLASHFREQ_80M=y`
- `CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG=y`
- `CONFIG_ESP_MAIN_TASK_STACK_SIZE=32768`
- `CONFIG_ESP_TASK_WDT_EN=n` (the benchmark runs long without yielding)
- `CONFIG_COMPILER_OPTIMIZATION_SIZE=y` (`-Os`)
- `CONFIG_PARTITION_TABLE_CUSTOM=y` with `partitions.csv` (4 MB factory app)

## Results

See `../RESULTS.md` §7 for the firmware, host reference payload sizes and
the on-device status. `capture.py --out results/console.log` writes the
captured console log there once the board is flashed.
