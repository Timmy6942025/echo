# Echo on ESP32-S3 — porting guide

This directory contains a **working cross-platform build recipe and measurements**,
not a firmware project. The C sources under `../src` are compiled unchanged;
only the compile-time knobs change. All numbers here were measured on the
Raspberry Pi 4B reference host — no ESP32 hardware was available, so no ESP32
throughput is claimed as measured. Refreshed 2026-12-23 on master `8414672c`
(SPEC 71); see `RESULTS.md` for the dated tables.

## 1. The hard limit

The upstream predictor is **not** an MCU design:

| Component | Full profile |
|---|---:|
| 6 × 2^16 byte-context tables × 32 B | 12,582,912 B |
| 6 × 2^11 byte-context tables × 32 B | 393,216 B |
| 5 × 2^19 match tables × 4 B | 10,485,760 B |
| Flat models, APM, ind_tab, LUTs, mixer | 476,352 B |
| **Per-predictor total** | **23,938,240 B (22.83 MiB)** |
| History buffer cap | 67,108,864 B (64 MiB) |

ESP32-S3 "Plus" modules have **8 MiB PSRAM** and **512 KiB internal SRAM**.
The full profile cannot fit, and the default 64 MiB history cap cannot fit
either. There is no compiler trick that changes this: you must shrink the
tables with `ECHO_HIBITS`, `ECHO_HIBITS_HI`, `ECHO_MATCH_BITS` and
`ECHO_APM1_SHIFT`, and lower `ECHO_HIST_MAX`.

## 2. `ECHO_HIST_MAX` is now a knob in upstream

`echo.h` used to define `ECHO_HIST_MAX` **unconditionally**:

```c
#define ECHO_HIST_MAX (1u << 26)
```

`-DECHO_HIST_MAX=...` was silently overridden by that header. SPEC 87 added
the `#ifndef` guard in `src/echo.h` (matching `ECHO_MATCH_BITS`), so a plain
`-DECHO_HIST_MAX=...` now takes effect and the real firmware under `idf/`
compiles the sources directly. `build.sh` still generates a guarded copy of
`echo.h` in `esp32/build/<profile>/echo.h` and compiles the real `.c` files
through symlinks; the extra guard is harmless and the host MCU results are
unchanged.

Two more upstream details the reduced profiles must respect:

- **APM1 layout.** `echo.h` defaults `ECHO_APM1_CTX=2`, whose context index is
  fixed at 2048 rows and ignores `ECHO_APM1_SHIFT`. Pairing a non-default
  `ECHO_APM1_SHIFT` with layout 2 overflows the `ECHO_APM1_ROWS =
  (4096 >> ECHO_APM1_SHIFT)` table. The reduced profiles pass
  `-DECHO_APM1_CTX=0`, which uses the shift and fits those rows exactly;
  `full` keeps the upstream default layout 2.
- **Match candidates.** The match finder has three candidate slots
  (`c1,c2,c3`); `ECHO_MATCH_CANDS` is capped at 3 in `echo.c` (SPEC 71 fixed
  an out-of-bounds read when it was set to 4). `max`/`full` use 3.

## 3. Profiles and exact flags

`echo_mcu_config.h` documents every value. Three MCU candidates are measured:

| Profile | Flags (all passed to `gcc`) |
|---|---|
| `tiny` | `-DECHO_HIBITS=11 -DECHO_HIBITS_HI=8 -DECHO_MATCH_BITS=13 -DECHO_MATCH_CANDS=2 -DECHO_MATCH_VMAX=32 -DECHO_APM1_SHIFT=5 -DECHO_APM1_CTX=0 -DECHO_HIST_MAX='(1u<<20)' -DECHO_DROP=ECHO_DROP_LITE` |
| `balanced` (recommended) | `-DECHO_HIBITS=12 -DECHO_HIBITS_HI=9 -DECHO_MATCH_BITS=15 -DECHO_MATCH_CANDS=3 -DECHO_MATCH_VMAX=64 -DECHO_APM1_SHIFT=4 -DECHO_APM1_CTX=0 -DECHO_HIST_MAX='(1u<<20)' -DECHO_DROP=ECHO_DROP_FAST` |
| `max` | `-DECHO_HIBITS=13 -DECHO_HIBITS_HI=10 -DECHO_MATCH_BITS=16 -DECHO_MATCH_CANDS=3 -DECHO_MATCH_VMAX=64 -DECHO_APM1_SHIFT=2 -DECHO_APM1_CTX=0 -DECHO_HIST_MAX='(1u<<20)' -DECHO_DROP=0u` |
| `full` (baseline, will not fit) | `-DECHO_HIBITS=16 -DECHO_HIBITS_HI=11 -DECHO_MATCH_BITS=19 -DECHO_MATCH_CANDS=3 -DECHO_MATCH_VMAX=64 -DECHO_APM1_SHIFT=0 -DECHO_HIST_MAX='(1u<<26)' -DECHO_DROP=0u` |

All builds use `-O3 -std=c11 -Wall -Wextra`. For ESP-IDF use
`-Os -ffunction-sections -Wl,--gc-sections` instead; do **not** pass
`-march=native` to Xtensa GCC.

`build.sh` compiles the shared codec portfolio once with the same per-object
flags as the top-level Makefile (numeric, fb/fb5/fblocal, fastlz/fastlzh/adlit,
plz, pecho, turbo/pturbo, ranku, zfast/zfca/zf5, bcj, ppm_lite,
elza/elza_fast/elza64, prism, aurora2, echotxt/echonn/echosmall) and links it
into every profile binary; only `echo.c` and `cli.c` are compiled per profile.
The new profiles/codecs are therefore reachable in the host-measured MCU
build, but they are not governed by the MCU table macros (see §8/§9).

Build and measure:

```sh
cd esp32
./build.sh          # prints the exact memory arithmetic; writes echo_mcu (balanced)
./bench.sh          # 3 corpora x 4 profiles, enc -> dec -> cmp, writes RESULTS data
```

`bench.sh` passes the explicit `max` runtime profile to the CLI: the default
`auto` portfolio now picks prism/fwdelta/zf5/aurora and bypasses the MCU
predictor tables. It also sets `ECHO_CPU_TIME=1` and reads the CLI's `cpu=`
field (`CLOCK_PROCESS_CPUTIME_ID`); the CLI's `time=` field is wall time.

## 4. Which models to drop, and why

`ECHO_DROP` is a bitmask (see `echo.h` for `ECHO_M_*`). `echo_predictor_init()`
passes it to `echo_predictor_set_mask()`, so dropped models contribute a
neutral 0.5 probability and zero mixer weight. **Encoder and decoder must use
the same mask** (and, for the CLI, the same runtime profile selection).

| Mask | Dropped models | Active | Rationale |
|---|---|---:|---|
| `ECHO_DROP_FAST` `0x8f8` | O5, O6, O7, O8, O10, POS4 | 11/17 | High-order byte contexts: each costs a separate random table access per byte but has few observations on short machine-generated records. Best speed/ratio compromise on the Pi. |
| `ECHO_DROP_LITE` `0x169fc` | FAST + O4, WORD, O1, PREFIX, MATCH_B | 6/17 | Keeps only O2, O3, SPARSE, IND, O0, MATCH_A. Roughly halves predictor work, but costs 11.7–32.0 % compressed size on the measured corpora. |
| `0` | none | 17/17 | Best ratio, highest CPU cost. |

**Brutal truth: `ECHO_DROP` saves CPU, not RAM in the MCU profiles.**
`echo_predictor_init()` `calloc`s all 12 entry tables and all 5 match tables
unconditionally, and the runtime `max` profile keeps the same compile-time
mask (so no tables are released). A fork that wants the RAM back must skip
those allocations for dropped models (and skip the corresponding `free`s),
and keep the mask identical on both endpoints. The profiles below save RAM
**only** by shrinking table bits.

## 5. Memory arithmetic (from `./build.sh`)

`EchoEntry` is 32 B (`uint16_t p[8]` + `uint8_t n[8]` + `uint32_t chk` + pad),
`EchoSlot` is 8 B, `EchoApm` knots are `uint16_t`.

```
entry_big   = 6 * 2^HIBITS     * 32 B
entry_small = 6 * 2^HIBITS_HI  * 32 B
match       = 5 * 2^MATCH_BITS * 4 B
flat        = (2^3+2^11+2^11+2^12+2^12) * 8 = 98,368 B   (fixed in echo.c)
apm1        = ECHO_APM1_ROWS * 33 * 2 = (4096 >> APM1_SHIFT) * 66 B
apm2        = 64 * 33 * 2 = 4,224 B                       (fixed)
ind_tab     = 65,536 B                                    (fixed)
LUT RAM     = 4096*2 + 4096*2 + 1024*2 = 18,432 B         (frozen tables in flash)
mixer       = 256 * 19 * 4 = 19,456 B                      (ECHO_MIXCTX=256)
sizeof(EchoPredictor) = 22,528 B
```

| Group | tiny | balanced | max | full |
|---|---:|---:|---:|---:|
| entry big | 6·2^11·32 = 393,216 | 6·2^12·32 = 786,432 | 6·2^13·32 = 1,572,864 | 6·2^16·32 = 12,582,912 |
| entry small | 6·2^8·32 = 49,152 | 6·2^9·32 = 98,304 | 6·2^10·32 = 196,608 | 6·2^11·32 = 393,216 |
| match | 5·2^13·4 = 163,840 | 5·2^15·4 = 655,360 | 5·2^16·4 = 1,310,720 | 5·2^19·4 = 10,485,760 |
| flat | 98,368 | 98,368 | 98,368 | 98,368 |
| apm1 | 128·33·2 = 8,448 | 256·33·2 = 16,896 | 1024·33·2 = 67,584 | 4096·33·2 = 270,336 |
| apm2 + ind_tab | 69,760 | 69,760 | 69,760 | 69,760 |
| LUT RAM + mixer | 37,888 | 37,888 | 37,888 | 37,888 |
| **Per predictor** | **820,672 (0.78 MiB)** | **1,763,008 (1.68 MiB)** | **3,353,792 (3.20 MiB)** | **23,938,240 (22.83 MiB)** |
| History cap | 1,048,576 | 1,048,576 | 1,048,576 | 67,108,864 |

These are the *dense* heap tables. Add the growth history buffer (up to the
cap), one compressed output buffer per message, and the FreeRTOS/heap
overhead. `calloc` pages are lazily touched, inputs ≤ 32 KiB use the sparse
entry/match maps from SPEC 62, and `tbl_alloc` adds up to 72 B of alignment
overhead per table. With 8 MiB PSRAM: tiny leaves room for several sessions;
balanced fits one or two; max fits exactly one and only if messages are small;
full fits zero.

`ECHO_HIST_MAX` matters: the reference doubles the history buffer up to 64 MiB
and `memmove`s half of it when the cap is reached. Every MCU profile above caps
it at 1 MiB, which is a protocol-visible constant — encoder and decoder must
agree, and both must use the same build. The 1 MiB cap also keeps `hist_len`
below `ECHO_MATCH_GATE` (4 MiB), so the match tables stay at `ECHO_MATCH_BITS`;
inputs ≥ 4 MiB trigger the size-gated entry-table scaling (+2 bits) unless
`ECHO_SCALE_MIN` is overridden.

## 6. Ratio and throughput tradeoff (measured on Pi 4B)

Full numbers, commands and verification are in `RESULTS.md`. Summary
(2026-12-23, master `8414672c`, median of two runs):

| Profile | telemetry.txt | tele2.txt | json.txt | vs full (size) | Encode CPU MB/s |
|---|---:|---:|---:|---|---:|
| tiny | 16,177 B | 69,208 B | 40,358 B | +11.7 / +31.6 / +32.0 % | 0.44–0.50 |
| balanced | 14,710 B | 54,681 B | 32,582 B | +1.6 / +3.9 / +6.5 % | 0.31–0.36 |
| max | 14,480 B | 53,472 B | 31,232 B | +0.0 / +1.6 / +2.1 % | 0.28–0.33 |
| full | 14,477 B | 52,605 B | 30,582 B | baseline | 0.21–0.26 |

On this host, `balanced` keeps 93.5–98.4 % of the full compression ratio while
running 1.42–1.51× faster and using 1/13.6 of the memory. `tiny` is the
fallback when 1.68 MiB per session is too much.

## 7. Data types, alignment, endianness

- `EchoEntry` (32 B) and `EchoSlot` (8 B) only need 4-byte alignment;
  `heap_caps_malloc` returns suitably aligned memory (at least 4, typically
  8/16 B). The `uint64_t` fields live inside the `EchoPredictor` struct on the
  stack/static, where the compiler aligns them — no heap array of 64-bit
  values exists in this implementation.
- The history buffer is `uint8_t *`. `proto.c` loads a 64-bit value with
  `memcpy`, so there is no unaligned-load trap. Do not "optimise" that to a
  `uint64_t *` cast on Xtensa.
- The range coder multiplies a 64-bit range by a 16-bit probability
  (`echo.c: echo_enc_bit/echo_dec_bit`). ESP32-S3 has no 64×64 hardware
  multiply; GCC calls a libgcc software routine. This is likely the dominant
  MCU cost, together with PSRAM latency on the 12 random table lookups per
  byte.
- All wire fields are explicit: big-endian 64-bit length in the CLI file
  header, LEB128 varints in the protocol, integer-only fixed-point predictor
  and frozen LUTs. With identical compile-time flags, encoder and decoder are
  bit-exact across ARM64 and Xtensa. Changing any table-size bit or drop mask
  changes the bitstream: it is a protocol parameter, not a local tuning knob.
- `size_t` is 32-bit on ESP32-S3. The MCU profiles' chosen powers of two
  (≤ 2^16 match slots) and 1 MiB history cap are safe.
  `ECHO_MATCH_SIZE = 1u << ECHO_MATCH_BITS` must stay below 2^31.

## 8. Replacing `malloc`/`calloc` with PSRAM

`echo.c` and `proto.c` use plain `calloc`/`malloc`/`realloc`/`free`. With
ESP-IDF you can redirect them at link time (global, including libc's own
allocations):

```c
/* esp32/psram_wrap.c — add to your IDF component */
#include <stddef.h>
#include <esp_heap_caps.h>

void *__wrap_malloc(size_t n) {
    return heap_caps_malloc(n, MALLOC_CAP_SPIRAM);
}
void *__wrap_calloc(size_t n, size_t s) {
    return heap_caps_calloc(n, s, MALLOC_CAP_SPIRAM);
}
void *__wrap_realloc(void *p, size_t n) {
    return heap_caps_realloc(p, n, MALLOC_CAP_SPIRAM);
}
void __wrap_free(void *p) { heap_caps_free(p); }
```

Link with:

```
-Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free
```

and enable `CONFIG_SPIRAM=y` plus the malloc/caps support in `menuconfig`.
Caveats:

- This wraps **all** allocations in the firmware, including stdio; if that is
  unacceptable, fork `echo.c` and replace its allocator calls with a small
  `echo_alloc()` that uses `heap_caps_malloc(..., MALLOC_CAP_SPIRAM)`.
  `heap_caps_realloc` only works reliably on pointers allocated by the same
  caps allocator, so keep all four functions consistent.
- `malloc` failure currently calls `abort()` in `echo.c`. On an MCU, change
  those to a clean error return and check the result of
  `echo_predictor_init()`.
- The 18 KiB frozen LUTs start in flash and are `memcpy`'d into `.bss` by
  `echo_init_tables()`. A fork can use the flash tables directly to save that
  RAM; keep the values byte-identical.
- Periodic `SYNC` frames call `echo_predictor_free()` followed by
  `echo_predictor_init()` — a full free/realloc cycle of 0.8–3.4 MiB. On
  PSRAM this fragments the heap; consider longer sync intervals or reusing a
  preallocated predictor with explicit state reset.
- The session layer now defers predictor setup to the first message
  (`echo_predictor_init_hint`, SPEC 67) and initialises directly in sparse
  mode for messages ≤ 32 KiB. On the MCU this cuts startup latency and RSS
  for small messages; the persistent predictor is still allocated on the
  first message.
- The host CLI links the full codec portfolio (prism/fwdelta/zf5/aurora/
  elza64/neural/...), so those tokens are reachable in the measured MCU
  binaries, but their tables are not reduced by the MCU flags. A firmware
  fork should exclude them from the link to save flash/RAM.

The CLI's `fopen`/`fread`/`CLOCK_PROCESS_CPUTIME_ID` code is host-only. On the
device, call `echo_stream_enc_init()` / `echo_stream_encode()` /
`echo_stream_dec_init()` / `echo_stream_decode()` directly (`proto.h`).

## 9. What will NOT work

- **Full profile on any ESP32-S3**: 22.83 MiB of tables plus a 64 MiB history
  cap exceeds 8 MiB PSRAM by ~3×.
- **Internal SRAM only**: even `tiny` needs ~0.78 MiB of tables, more than the
  512 KiB SRAM before stack, heap and code. PSRAM is mandatory.
- **Plain `-DECHO_HIST_MAX=...` against the unmodified `echo.h`**: silently
  ignored (see §2). Use the guarded header or patch upstream. (`ECHO_MATCH_BITS`
  is now guarded in `echo.h`.)
- **Long continuous sessions with default `ECHO_HIST_MAX`**: the history grows
  to 64 MiB and will exhaust PSRAM after ~8 MiB of input. Use a 1 MiB cap and
  accept that repeat distance beyond 1 MiB is invisible.
- **Inputs ≥ 4 MiB with the MCU profiles**: `echo_predictor_scale_tables()`
  grows the entry tables by 2 bits at `ECHO_SCALE_MIN` (4 MiB), multiplying
  entry-table memory by ~4×. Keep messages/inputs below 4 MiB or override
  `ECHO_SCALE_MIN` in a firmware fork.
- **High-throughput links**: see `RESULTS.md` for measured Pi rates and the
  explicit scaling arithmetic. This is a low-airtime protocol for slow links,
  not a Wi-Fi bulk compressor.
- **Multiple independent sessions on `max`**: every `EchoPredictor` owns a
  full table set; two `max` predictors need ~6.4 MiB before history.
- **Lossy transport without SYNC frames**: the protocol is stateful; a single
  lost frame permanently desynchronises the decoder until the next SYNC.
- **Hardware CRC32C**: `proto.c` uses ARM CRC intrinsics when available. On
  Xtensa it uses the portable byte-at-a-time fallback (correct, slower).
- **`zstd`-like random access / seeking**: state is sequential and shared for
  the whole session.
- **Messages above `ECHO_MAX_MSG` (2^28)**: rejected by the protocol; use
  small frames (a few KiB) on the MCU.

## 10. Real ESP-IDF firmware (`idf/`)

`esp32/idf/` is a real ESP-IDF v5.3 project for the ESP32-S3 (8 MB octal
PSRAM, 16 MB flash, USB-Serial/JTAG console). It compiles the unmodified
`src/echo.c`, `proto.c`, `session.c`, `numeric.c` three times with the
`tiny`/`balanced`/`max` flags above (symbol-prefixed via
`components/echo_codec/rename.h`), embeds the three `tests/data/` corpora, and
runs encode+decode roundtrips plus zstd levels 1/3/19 on the chip. Predictor
tables are allocated in PSRAM with `heap_caps_malloc(MALLOC_CAP_SPIRAM)` via
`--wrap=malloc/calloc/realloc/free`; measurements use
`esp_timer_get_time()` and `esp_cpu_get_cycle_count()`.

```sh
source /home/timmy/esp/esp-idf/export.sh
cd esp32/idf
idf.py set-target esp32s3
idf.py build
idf.py -p /dev/ttyACM0 flash
python capture.py --port /dev/ttyACM0 --out results/console.log
```

See `idf/README.md` for the hardware details, flags, memory wrapper, zstd
component (`rderr/esp-idf-zstd` 1.5.7; `espressif/zstd` is not in the
registry) and the exact output format. The firmware builds to
`idf/build/echo_esp32s3.bin` (1,548,816 B, fits the 4 MB factory partition).
