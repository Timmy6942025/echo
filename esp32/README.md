# Echo on ESP32-S3 — porting guide

This directory contains a **working cross-platform build recipe and measurements**,
not a firmware project. The C sources under `../` (`echo.c`, `proto.c`, `cli.c`)
are compiled unchanged; only the compile-time knobs change. All numbers here
were measured on the Raspberry Pi 4B reference host — no ESP32 hardware was
available, so no ESP32 throughput is claimed as measured.

## 1. The hard limit

The upstream predictor is **not** an MCU design:

| Component | Full profile |
|---|---:|
| 6 × 2^16 byte-context tables × 32 B | 12,582,912 B |
| 6 × 2^11 byte-context tables × 32 B | 393,216 B |
| 5 × 2^19 match tables × 4 B | 10,485,760 B |
| Flat models, APM, ind_tab, LUTs, mixer | 324,032 B |
| **Per-predictor total** | **23,785,920 B (22.68 MiB)** |
| History buffer cap | 67,108,864 B (64 MiB) |

ESP32-S3 "Plus" modules have **8 MiB PSRAM** and **512 KiB internal SRAM**.
The full profile cannot fit, and the default 64 MiB history cap cannot fit
either. There is no compiler trick that changes this: you must shrink the
tables with `ECHO_HIBITS`, `ECHO_HIBITS_HI`, `ECHO_MATCH_BITS` and
`ECHO_APM1_SHIFT`, and lower `ECHO_HIST_MAX`.

## 2. Caveat: two macros are not actually knobs in upstream

`echo.h` defines `ECHO_MATCH_BITS` and `ECHO_HIST_MAX` **unconditionally**:

```c
#define ECHO_MATCH_BITS 19
#define ECHO_HIST_MAX (1u << 26)
```

`-DECHO_MATCH_BITS=13` is silently overridden by that header. `build.sh`
works around this by generating a guarded copy of `echo.h` in
`esp32/build/<profile>/echo.h` (with `#ifndef`/`#endif` inserted around those
two lines) and compiling the real `.c` files through symlinks so the quoted
`#include "echo.h"` resolves to the guarded copy. In a real firmware fork,
just add the guards to `echo.h` and delete the workaround.

## 3. Profiles and exact flags

`echo_mcu_config.h` documents every value. Three MCU candidates are measured:

| Profile | Flags (all passed to `gcc`) |
|---|---|
| `tiny` | `-DECHO_HIBITS=11 -DECHO_HIBITS_HI=8 -DECHO_MATCH_BITS=13 -DECHO_MATCH_CANDS=2 -DECHO_MATCH_VMAX=32 -DECHO_APM1_SHIFT=5 -DECHO_HIST_MAX='(1u<<20)' -DECHO_DROP=ECHO_DROP_LITE` |
| `balanced` (recommended) | `-DECHO_HIBITS=12 -DECHO_HIBITS_HI=9 -DECHO_MATCH_BITS=15 -DECHO_MATCH_CANDS=3 -DECHO_MATCH_VMAX=64 -DECHO_APM1_SHIFT=4 -DECHO_HIST_MAX='(1u<<20)' -DECHO_DROP=ECHO_DROP_FAST` |
| `max` | `-DECHO_HIBITS=13 -DECHO_HIBITS_HI=10 -DECHO_MATCH_BITS=16 -DECHO_MATCH_CANDS=4 -DECHO_MATCH_VMAX=64 -DECHO_APM1_SHIFT=2 -DECHO_HIST_MAX='(1u<<20)' -DECHO_DROP=0u` |
| `full` (baseline, will not fit) | `-DECHO_HIBITS=16 -DECHO_HIBITS_HI=11 -DECHO_MATCH_BITS=19 -DECHO_MATCH_CANDS=4 -DECHO_MATCH_VMAX=64 -DECHO_APM1_SHIFT=0 -DECHO_HIST_MAX='(1u<<26)' -DECHO_DROP=0u` |

All builds use `-O3 -std=c11 -Wall -Wextra -lm`. For ESP-IDF use
`-Os -ffunction-sections -Wl,--gc-sections` instead; do **not** pass
`-march=native` to Xtensa GCC.

Build and measure:

```sh
cd /home/timmy/echo/esp32
./build.sh          # prints the exact memory arithmetic; writes echo_mcu (balanced)
./bench.sh          # 3 corpora x 4 profiles, enc -> dec -> cmp, writes RESULTS data
```

## 4. Which models to drop, and why

`ECHO_DROP` is a bitmask (see `echo.h` for `ECHO_M_*`). `echo_predictor_init()`
passes it to `echo_predictor_set_mask()`, so dropped models contribute a
neutral 0.5 probability and zero mixer weight. **Encoder and decoder must use
the same mask** (and, for the CLI, the same runtime profile selection).

| Mask | Dropped models | Active | Rationale |
|---|---|---:|---|
| `ECHO_DROP_FAST` `0x8f8` | O5, O6, O7, O8, O10, POS4 | 11/17 | High-order byte contexts: each costs a separate random table access per byte but has few observations on short machine-generated records. Best speed/ratio compromise on the Pi. |
| `ECHO_DROP_LITE` `0x169fc` | FAST + O4, WORD, O1, PREFIX, MATCH_B | 6/17 | Keeps only O2, O3, SPARSE, IND, O0, MATCH_A. Roughly halves predictor work, but costs 10–27 % compressed size on the measured corpora. |
| `0` | none | 17/17 | Best ratio, highest CPU cost. |

**Brutal truth: `ECHO_DROP` saves CPU, not RAM in this source.**
`echo_predictor_init()` `calloc`s all 12 entry tables and all 5 match tables
unconditionally. A fork that wants the RAM back must skip those allocations
for dropped models (and skip the corresponding `free`s), and keep the mask
identical on both endpoints. The profiles below save RAM **only** by shrinking
table bits.

## 5. Memory arithmetic (from `./build.sh`)

`EchoEntry` is 32 B (`uint16_t p[8]` + `uint8_t n[8]` + `uint32_t chk` + pad),
`EchoSlot` is 8 B, `EchoApm` knots are `uint16_t`.

```
entry_big   = 6 * 2^HIBITS     * 32 B
entry_small = 6 * 2^HIBITS_HI  * 32 B
match       = 5 * 2^MATCH_BITS * 4 B
flat        = (2^3+2^11+2^11+2^12+2^12) * 8 = 98,368 B   (fixed in echo.c)
apm1        = (2048 >> APM1_SHIFT) * 33 * 2 B
apm2        = 64 * 33 * 2 = 4,224 B                       (fixed)
ind_tab     = 65,536 B                                    (fixed)
LUT RAM     = 4096*2 + 4096*2 + 1024*2 = 18,432 B         (frozen tables in flash)
mixer       = 32 * 18 * 4 = 2,304 B                        (fixed)
sizeof(EchoPredictor) = 3,160 B
```

| Group | tiny | balanced | max | full |
|---|---:|---:|---:|---:|
| entry big | 6·2^11·32 = 393,216 | 6·2^12·32 = 786,432 | 6·2^13·32 = 1,572,864 | 6·2^16·32 = 12,582,912 |
| entry small | 6·2^8·32 = 49,152 | 6·2^9·32 = 98,304 | 6·2^10·32 = 196,608 | 6·2^11·32 = 393,216 |
| match | 5·2^13·4 = 163,840 | 5·2^15·4 = 655,360 | 5·2^16·4 = 1,310,720 | 5·2^19·4 = 10,485,760 |
| flat | 98,368 | 98,368 | 98,368 | 98,368 |
| apm1 | 64·33·2 = 4,224 | 128·33·2 = 8,448 | 512·33·2 = 33,792 | 2048·33·2 = 135,168 |
| apm2 + ind_tab | 69,760 | 69,760 | 69,760 | 69,760 |
| LUT RAM + mixer | 20,736 | 20,736 | 20,736 | 20,736 |
| **Per predictor** | **799,296 (0.76 MiB)** | **1,737,408 (1.66 MiB)** | **3,302,848 (3.15 MiB)** | **23,785,920 (22.68 MiB)** |
| History cap | 1,048,576 | 1,048,576 | 1,048,576 | 67,108,864 |

These are the *heap* tables. Add the growth history buffer (up to the cap), one
compressed output buffer per message, and the FreeRTOS/heap overhead. With
8 MiB PSRAM: tiny leaves room for several sessions; balanced fits one or two;
max fits exactly one and only if messages are small; full fits zero.

`ECHO_HIST_MAX` matters: the reference doubles the history buffer up to 64 MiB
and `memmove`s half of it when the cap is reached. Every MCU profile above caps
it at 1 MiB, which is a protocol-visible constant — encoder and decoder must
agree, and both must use the same build.

## 6. Ratio and throughput tradeoff (measured on Pi 4B)

Full numbers, commands and verification are in `RESULTS.md`. Summary:

| Profile | telemetry.txt | tele2.txt | json.txt | vs full (size) | Encode CPU MB/s |
|---|---:|---:|---:|---|---:|
| tiny | 16,380 B | 68,378 B | 40,074 B | +10.6 / +24.9 / +26.9 % | 0.25–0.28 |
| balanced | 15,422 B | 58,258 B | 34,148 B | +4.1 / +6.4 / +8.2 % | 0.20–0.25 |
| max | 15,274 B | 56,316 B | 32,744 B | +2.9 / +3.7 % | 0.15–0.17 |
| full | 14,814 B | 54,735 B | 31,568 B | baseline | 0.13–0.15 |

On this host, `balanced` keeps ~92–96 % of the full compression ratio while
running ~1.2–1.9× faster and using 1/13 of the memory. `tiny` is the fallback
when 1.7 MiB per session is too much.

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
- `size_t` is 32-bit on ESP32-S3. The chosen powers of two (≤ 2^16 slots)
  and 1 MiB history cap are safe. `ECHO_MATCH_SIZE = 1u << ECHO_MATCH_BITS`
  must stay below 2^31.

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
  `echo_predictor_init()` — a full free/realloc cycle of 0.8–3.2 MiB. On
  PSRAM this fragments the heap; consider longer sync intervals or reusing a
  preallocated predictor with explicit state reset.

The CLI's `fopen`/`fread`/`clock()` code is host-only. On the device, call
`echo_stream_enc_init()` / `echo_stream_encode()` / `echo_stream_dec_init()` /
`echo_stream_decode()` directly (`proto.h`).

## 9. What will NOT work

- **Full profile on any ESP32-S3**: 22.68 MiB of tables plus a 64 MiB history
  cap exceeds 8 MiB PSRAM by ~3×.
- **Internal SRAM only**: even `tiny` needs ~0.78 MiB of tables, more than the
  512 KiB SRAM before stack, heap and code. PSRAM is mandatory.
- **Plain `-DECHO_MATCH_BITS=...` against the unmodified `echo.h`**: silently
  ignored (see §2). Use the guarded header or patch upstream.
- **Long continuous sessions with default `ECHO_HIST_MAX`**: the history grows
  to 64 MiB and will exhaust PSRAM after ~8 MiB of input. Use a 1 MiB cap and
  accept that repeat distance beyond 1 MiB is invisible.
- **High-throughput links**: see `RESULTS.md` for measured Pi rates and the
  explicit scaling arithmetic. This is a low-airtime protocol for slow links,
  not a Wi-Fi bulk compressor.
- **Multiple independent sessions on `max`**: every `EchoPredictor` owns a
  full table set; two `max` predictors need ~6.3 MiB before history.
- **Lossy transport without SYNC frames**: the protocol is stateful; a single
  lost frame permanently desynchronises the decoder until the next SYNC.
- **Hardware CRC32C**: `proto.c` uses ARM CRC intrinsics when available. On
  Xtensa it uses the portable byte-at-a-time fallback (correct, slower).
- **`zstd`-like random access / seeking**: state is sequential and shared for
  the whole session.
- **Messages above `ECHO_MAX_MSG` (2^28)**: rejected by the protocol; use
  small frames (a few KiB) on the MCU.
