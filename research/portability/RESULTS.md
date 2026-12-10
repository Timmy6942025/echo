# Echo portability & determinism audit

**Scope.** Only `research/portability/` was created/edited. No core source file
(`echo.c`, `cli.c`, `proto.c`, `session.c`, `numeric.c`, headers, Makefile) was
modified. Everything below was executed on the test machine; raw logs are in
`research/portability/logs/`.

**Machine / toolchain.** `uname -m` → `aarch64`; GCC `(Debian 14.2.0-19) 14.2.0`;
Clang `Debian clang version 18.1.8 (18+b1)` (binary `clang-18`; plain `clang`
is not installed); `zstd` CLI v1.5.7; valgrind present; `gcc -march=native`
expands to `-mcpu=cortex-a72+crc` (HW CRC32C path in `proto.c` is active for
native builds, table path for generic builds).

---

## 1. Build matrix (exact commands)

`build.sh` compiles all five translation units from `/home/timmy/echo` into
separate binaries under `research/portability/bin/`:

```sh
gcc   -O0 -std=c11 -Wall -Wextra echo.c cli.c proto.c session.c numeric.c -lm -o bin/echo-gcc-O0
gcc   -O2 -std=c11 -Wall -Wextra echo.c cli.c proto.c session.c numeric.c -lm -o bin/echo-gcc-O2
gcc   -O3 -std=c11 -Wall -Wextra echo.c cli.c proto.c session.c numeric.c -lm -o bin/echo-gcc-O3
gcc   -O3 -march=native -std=c11 -Wall -Wextra echo.c cli.c proto.c session.c numeric.c -lm -o bin/echo-gcc-O3-native
gcc   -Os -std=c11 -Wall -Wextra echo.c cli.c proto.c session.c numeric.c -lm -o bin/echo-gcc-Os
clang-18 -O2 -std=c11 -Wall -Wextra echo.c cli.c proto.c session.c numeric.c -lm -o bin/echo-clang-O2
clang-18 -O3 -march=native -std=c11 -Wall -Wextra echo.c cli.c proto.c session.c numeric.c -lm -o bin/echo-clang-O3-native
gcc   -O2 -ffast-math -std=c11 -Wall -Wextra echo.c cli.c proto.c session.c numeric.c -lm -o bin/echo-gcc-O2-fastmath
```

All eight builds succeeded, no compiler warnings at `-Wall -Wextra`.
Binary SHA-256 values: `logs/build.log`.

**ILP32.** `-mabi=ilp32` is accepted by aarch64 GCC and produces 32-bit
objects, but cannot be linked here (no ILP32 libc/libm/libgcc in the sysroot):

```sh
gcc -mabi=ilp32 -O2 -std=c11 -Wall -Wextra -c echo.c -o logs/echo-ilp32.o
file logs/echo-ilp32.o
# ELF 32-bit LSB relocatable, ARM aarch64, version 1 (SYSV), not stripped
gcc -mabi=ilp32 logs/probe.c -o logs/probe
# /usr/bin/ld: skipping incompatible /usr/lib/gcc/aarch64-linux-gnu/14/libgcc.a when searching for -lgcc
# /usr/bin/ld: cannot find -lgcc: No such file or directory
gcc -mabi=ilp32 echo.c cli.c proto.c session.c numeric.c -lm -o logs/echo-ilp32
# /usr/bin/ld: cannot find -lm: No such file or directory
```

All five sources compile cleanly to ILP32 objects (`logs/ilp32-compile.log`:
`echo rc=0 ... numeric rc=0`), so no compile-time LP64-only error blocks a
32-bit build, but **no ILP32 executable could be run**. `-m32` / `-mx32` are rejected
(`unrecognized command-line option`) on aarch64. This is an untested port,
not a claimed pass.

---

## 2. Corpora, profiles, and byte-identity experiment

Five corpora (existing files in `/home/timmy/echo`): `english.txt` (103,506 B),
`source.txt` (300,000 B), `json.txt` (386,700 B), `num_walk_pm1.bin`
(400,000 B), `random.bin` (200,000 B). Six CLI profiles: `max`, `fast`, `lite`,
`numeric`, `raw`, `auto`.

```sh
./verify.sh
# for every build b, corpus c, profile p:
#   bin/echo-$b enc "$c" "enc/$b/$c.$p.echo" "$p"
python3 compare.py
```

240 encodings, then SHA-256 comparison per (corpus, profile) across all eight
bins (`logs/determinism.tsv`, `logs/sizes.tsv`):

```
Comparisons: 30 (corpus x profile)
All-byte-identical: 30/30
Mismatches: 0
fast-math differs from gcc-O2 on 0/30: none
gcc-O3-native differs from gcc-O2 on 0/30: none
```

Output size was also identical in every cell (full table in `logs/sizes.tsv`).
Reference SHA-256 hashes (identical for all eight builds in every row):

| Corpus | Profile | Bytes (all 8 builds) | SHA-256 (all 8 builds) |
|---|---|---:|---|
| english.txt | max | 65842 | `1c6d1d0f669287eafae5d8565e4f3024d87f7b50a10e4ff5b0a488c29cc39d1a` |
| english.txt | fast | 65834 | `40e627b88ac02c937e31175e1ccba3e412598da6126da91e3f18ec92d3dbc127` |
| english.txt | lite | 70151 | `81308fe60d58b5f26bd3fc12b752430b5dcb45b0705ecbfd3b9805120d9b3d62` |
| english.txt | numeric | 109192 | `4790fa83b694b45eac83ed4455126f0e8e47ee294074b328bb111dcf78941d2e` |
| english.txt | raw | 103514 | `f7aeb2e38abfbde4f2227644ff6606a76d8295c1c9756e72e6cd50fc4c12790e` |
| english.txt | auto | 65842 | `1c6d1d0f669287eafae5d8565e4f3024d87f7b50a10e4ff5b0a488c29cc39d1a` |
| source.txt | max | 54904 | `b1c6d84cce7b1e6eb333ad5df056a9c6f48e5ab120d9f0c7f2f30e6ff804a1b3` |
| source.txt | fast | 55008 | `74af5ecc331ccd62fd3cebedbed0d582b4d0539aa2ea0f141290a17811efa4c8` |
| source.txt | lite | 67145 | `7458cede54c153f4b449463b489ef5eac94a448c9abf5ff6c3994715b7ae8312` |
| source.txt | numeric | 310044 | `f5205511c33898138e9a1729c5c085930460c4e7669e49799b565d682d4b8774` |
| source.txt | raw | 300008 | `869c799b6bb00fd129281b3358e7a839c87d6042ba27767ddf4a5e98f284cd0b` |
| source.txt | auto | 54904 | `b1c6d84cce7b1e6eb333ad5df056a9c6f48e5ab120d9f0c7f2f30e6ff804a1b3` |
| json.txt | max | 29808 | `aea08798dcfce124c4a4928b48f03d9b730054773127592091e8162427b86131` |
| json.txt | fast | 30154 | `8d30141be2bccb09e9b8bf3fabf4ef180b26f914f19c67dc97027de9d92d7406` |
| json.txt | lite | 34261 | `604c976a994ba37e0a16071da03450d0d5b65ec5252d5f6a9f7f7a09478fc18b` |
| json.txt | numeric | 406316 | `be7f2bf6b865228b4dc01ddf075b824dfc16006096139512a49bddfc7b95b3b6` |
| json.txt | raw | 386708 | `f100f247ba451482d845c398ee4df818d384703f8443557c398713adb9449042` |
| json.txt | auto | 29808 | `aea08798dcfce124c4a4928b48f03d9b730054773127592091e8162427b86131` |
| num_walk_pm1.bin | max | 34809 | `fb0882b8da583566bec0d0ae7e84d58b7ea61ae27ea574bb114ac61336b84e8a` |
| num_walk_pm1.bin | fast | 35030 | `9c5242d76661edefa1982ecc455bf841d7716393b8c6751f699e53c117416bdd` |
| num_walk_pm1.bin | lite | 38398 | `47a0d5ae1c71c6b9f5a813bcf4487f39e05a442ca1a04f5ceaa35fd13d7f0c1e` |
| num_walk_pm1.bin | numeric | 25021 | `c42b39c29a82166e501dc7ec5d8a5bfb634ec1e255bdb587fb5bb9e58ecc8862` |
| num_walk_pm1.bin | raw | 400008 | `f1fed4fe541a9ba3f06929e785bfa354abd7d691fc3a70b41f66c99e17713688` |
| num_walk_pm1.bin | auto | 25021 | `c42b39c29a82166e501dc7ec5d8a5bfb634ec1e255bdb587fb5bb9e58ecc8862` |
| random.bin | max | 201399 | `13b6693b2b597faa5fc2298ac8773f3b1df0734ac1dd1f3b40dbfb640ad826db` |
| random.bin | fast | 201399 | `f01f59f6cda55415361ad245b5e7c746c776d241000105bec21e81b896893532` |
| random.bin | lite | 201408 | `715e24b5cdd2eb7720419ead47bc840d9ebe393e55281e6e4fa4594d25cc0bf3` |
| random.bin | numeric | 212514 | `ceed61bb1d45cbc19c2eb88e98c1fe735c898b61c9518c600ef7a11cd430056d` |
| random.bin | raw | 200008 | `f2350089ab98a98d22c0ed569534100c8573658c82879b5461b839bb220cba9b` |
| random.bin | auto | 200008 | `f2350089ab98a98d22c0ed569534100c8573658c82879b5461b839bb220cba9b` |

**Entropy-threshold stress.** `cli.c`'s `auto` profile branches on a
floating-point Shannon estimate (`H > 7.5`). A 16,384-byte corpus with measured
`H = 7.499924` (one byte value at p≈0.13238, other 255 values uniform) was
encoded with all eight builds via
`bin/echo-$b enc corpora_small/entropy_near75.bin logs/entropy.$b.echo auto`:

```
gcc-O0               d2a3c86b5432ab91 15549
gcc-O2               d2a3c86b5432ab91 15549
gcc-O3               d2a3c86b5432ab91 15549
gcc-O3-native        d2a3c86b5432ab91 15549
gcc-Os               d2a3c86b5432ab91 15549
clang-O2             d2a3c86b5432ab91 15549
clang-O3-native      d2a3c86b5432ab91 15549
gcc-O2-fastmath      d2a3c86b5432ab91 15549
```

All chose `max` (header profile 0) and produced identical bytes; even the
`-ffast-math` build, whose binary has no `log2@GLIBC` dynamic symbol, agreed.
This is empirical, not a formal guarantee (see §4).

---

## 3. Cross-build encode → decode

`crossdecode.sh` decoded frames produced by one build with every other build
and compared the recovered bytes to the original input with `cmp`:

```
CROSS-DECODE pass=330 fail=0
```

Breakdown: 240 primary cases (5 corpora × 6 profiles, encoder `gcc-O2`, decoded
by all 8 binaries) + 90 reverse-direction cases (encoders `clang-O3-native`,
`gcc-O2-fastmath`, `gcc-O0` × decoders `gcc-O0`, `gcc-O3-native` × corpora ×
`max`/`numeric`/`auto`). Raw per-case rc's are in `logs/crossdecode.log`; every
`cmp` succeeded. No decoder from any build rejected or mis-decoded any other
build's frame, including frames encoded by `-march=native` and decoded by
generic binaries.

**ESP/1 framing / CRC32C (HW vs table).** `framing.sh` encoded 8 KiB slices of
`english.txt` and `num_walk_pm1.bin` with `senc 512` (compact) and
`senc 512 robust` (CRC32C) under all eight builds. All eight encoders produced
identical frame bytes in all four cells:

```
FRAME english8k.txt   compact gcc-O0 sha=d7d3df609d088f4fefdcd0d8d84d763f8474a6ccdab560d0bc24741f844b7f5e size=5635
FRAME english8k.txt   robust  gcc-O0 sha=165130c1c50943e6abe04a27a90767ddc829a61e2cebf3da92be982fe02ce9f0 size=5763
FRAME numeric8k.bin   compact gcc-O0 sha=d4bd6008d7ea92c5e1f7cf2c045e0d5ee4edc1af160b208caddbbc972c9a22a6 size=1037
FRAME numeric8k.bin   robust  gcc-O0 sha=a7a871afa2273a5b781bcaa53615c81cd3f0e97c6440481ea4e61543a5ccd211 size=1165
```

(the same SHA is reported for `gcc-O0`, `gcc-O2`, `gcc-O3`, `gcc-O3-native`,
`gcc-Os`, `clang-O2`, `clang-O3-native`, `gcc-O2-fastmath` in
`logs/frame-hashes.txt`). This confirms that the ARM HW CRC32C path enabled by
`-march=native` (`-mcpu=cortex-a72+crc`) and the portable table path
(`proto.c:43-66`) yield the same frame bytes.

Cross-decoding those frames: **64/64 PASS, 0 FAIL** with the correct CLI
profile (`sdec` for compact, `sdec robust` for robust;
`logs/frame-xdec-corrected.txt`). The first run of `framing.sh` reported
32/32 FAIL for robust frames because the script invoked plain `sdec` for them;
the decoder correctly treated the profile mismatch as one bad frame
(`logs/framing.log`: `stream: 3 frames ok, 1 bad`). The script was fixed and
re-run; all 64 pass. This was a test-harness error, not an Echo defect.

**ESP/2 session layer.** With a 4,096-byte input and
`senc2 512 fast streams 4 digest 20` (multi-stream, per-frame digests), all
eight builds produced the same 2,301-byte session stream
(`logs/session/session-hashes.txt`, all SHA-256 prefixes `86dd6e928adabe25`).
All 16 combinations of 8 encoders × 2 decoders (`gcc-O0`, `clang-O3-native`)
decoded back byte-identically to the input: 16 PASS / 0 FAIL
(`logs/session/crossdecode.txt`).

---

## 4. Sources of nondeterminism / portability hazards

### 4.1 Implementation-defined arithmetic right shift of negative values

`SPEC.md` §3.4 already documents the GCC/Clang dependency. The exact sites
where a **negative** signed value is right-shifted (C11: implementation-defined;
GCC/Clang: arithmetic):

| file:line | expression |
|---|---|
| `echo.c:105` | `p += (int32_t)(((int64_t)(target - p) * echo_rate_lut[n]) >> 16);` |
| `echo.c:146` | `v0 += ((target - v0) * (128 - w)) >> ECHO_APM_SHIFT;` |
| `echo.c:147` | `v1 += ((target - v1) * w) >> ECHO_APM_SHIFT;` |
| `echo.c:329` | `acc >>= 16;` (`acc` is `int64_t`, may be negative) |
| `echo.c:367` | `pv += ((target - pv) * (int32_t)echo_rate_lut[n]) >> 16;` |
| `echo.c:394` | `int64_t d = ((int64_t)err * bs->st[k]) >> ECHO_MIX_SHIFT;` |
| `echo.c:399` | `int64_t db = ((int64_t)err * 256) >> (ECHO_MIX_SHIFT + 2);` |

No UB was observed under UBSan (§5). Making these explicitly arithmetic
(e.g. helper using `uint64_t` with sign correction) would remove the
implementation-defined dependency, but that is a core-file change and was
**not** made here.

### 4.2 libm / floating point in the CLI `auto` profile

The *codec* is integer-only: `echo.c:15-21` copies frozen LUTs from `tables.h`
and there is no libm call in `echo.c`, `numeric.c`, `proto.c` or `session.c`.
However the whole `echo` CLI does call libm:

| file:line | issue |
|---|---|
| `cli.c:10` | `#include <math.h>` |
| `cli.c:81-85` | `double H`, division, and `H -= q * log2(q);` |
| `cli.c:86` | profile decision `if (H > 7.5)` |
| `cli.c:97,113-116` | `double` ratio `small/total` and `best_score > 0.9` decide numeric lanes |

`readelf -Ws bin/echo-*` shows `log2@GLIBC_2.29` on all normal builds; the
`-ffast-math` build has no `log2` symbol. This contradicts the blanket claim
"no runtime `libm`" in `SPEC.md:43` / "The codec never calls `libm`" in
`SPEC.md:128` if read as a claim about the CLI. It did **not** change output in
the tested matrix (including the threshold corpus), but IEEE-754 `log2` is
not guaranteed bit-identical across libm versions/platforms and `-ffast-math`
permits reassociation. A fixed-point entropy LUT in `cli.c` would close this
gap; not changed here (core file).

### 4.3 Endianness

Portable by construction: header and framing integers are byte-wise
big-endian (`cli.c:35-41`, `proto.c:149-160`, `proto.c:198-201`,
`session.c:38-49`, `session.c:169`, `session.c:187`), numeric samples are
explicit little-endian (`numeric.c:80`, `numeric.c:104-105`), and the range
coder is byte-oriented (`echo.c:589-616`, `echo.c:639-705`).
`proto.c:6-7` enables the ARM HW CRC path only when
`__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__`; the 8-byte `memcpy` at
`proto.c:58` feeding `__crc32cd` therefore cannot be byte-reversed on a
big-endian host. No big-endian machine was available to run a test.

### 4.4 Unaligned access / aliasing

No wide-pointer casts were found. The only bulk load is `memcpy(&v, data, 8)`
at `proto.c:58`, which is alignment-safe by C semantics; `memmove` at
`echo.c:414` and `echo.c:437` operates on byte arrays. No output-affecting
strict-aliasing issue was found; `-O2/-O3/-O3 -march=native/-Os` all agree.

### 4.5 Narrowing conversions (implementation-defined, not UB)

`numeric.c:69` casts a value in `[-65535, 65535]` to `int16_t`, and
`numeric.c:82` casts `uint16_t - uint16_t` (computed in `int`) to `int16_t`;
on a non-two's-complement `int16_t` target the result would be
implementation-defined. GCC/Clang (and the aarch64 LP64 targets tested here)
wrap as expected. `numeric.c:49` and `numeric.c:103` use unsigned 16-bit
wraps, which are fully defined.

### 4.6 Process-global lazy init (thread safety)

`echo_init_tables()` uses a plain `static int done` (`echo.c:16-18`) and
`echo_crc32c()` uses `static int crc_ready` (`proto.c:41`, `proto.c:65`), both
non-atomic. Two threads racing the first call could both initialise; the LUT
data is identical so the result is still bit-identical, but this is a data
race under a C memory model and should use `call_once`/atomics before any
multithreaded use. Not exercised by the single-threaded CLI.

### 4.7 Unsupported runtime dimensions

ILP32 could not be linked/run (§1); big-endian, 32-bit `int`, MSVC, and
cross-libm experiments could not be run. GCC/Clang arithmetic-shift semantics
are relied on (§4.1). Timing/clock calls (`cli.c:68,146,191,226,279,312,348`)
only print stderr statistics and never enter the compressed bytes.

---

## 5. Sanitizers / valgrind

`sanitize.sh` first made 16 KiB slices of four corpora, then ran:

```sh
gcc -O1 -g -fsanitize=undefined -fno-omit-frame-pointer -std=c11 echo.c cli.c proto.c session.c numeric.c -lm -o bin/echo-ubsan
gcc -O1 -g -fsanitize=address   -fno-omit-frame-pointer -std=c11 echo.c cli.c proto.c session.c numeric.c -lm -o bin/echo-asan
UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=0 bin/echo-ubsan enc|dec <slice> <out> <profile>   # 4 corpora x 6 profiles x enc/dec
ASAN_OPTIONS=detect_leaks=1:halt_on_error=0 bin/echo-asan enc|dec <slice> <out> <profile>       # 2 corpora x 3 profiles x enc/dec
```

```
ubsan build rc=0
UBSAN runtime errors: 0
asan build rc=0
ASAN errors: 0
```

(Exact output: `logs/ubsan-summary.txt`, `logs/asan-summary.txt`.) UBSan does
not flag arithmetic right shifts of negative values: those are
implementation-defined rather than undefined, so §4.1 remains a documented
compiler dependency rather than a detected error.

Valgrind (`--error-exitcode=99 --leak-check=full --track-origins=yes`) was run
for `max`, `numeric` and `auto` enc+dec on the 16 KiB English and numeric
slices:

```
==3343496== All heap blocks were freed -- no leaks are possible
==3343496== ERROR SUMMARY: 0 errors from 0 contexts (suppressed: 0 from 0)
...
```

All 12 runs (6 enc + 6 dec) exited rc=0, reported `in use at exit: 0 bytes in
0 blocks`, no invalid reads/writes and no uninitialised values
(`logs/valgrind.log`, `logs/valgrind-summary.txt`). No valgrind run had a
nonzero error summary. Note the interesting case `numeric.c:69` / `numeric.c:82`
narrowing conversions (§4.5) are implementation-defined, not UB, so valgrind
and UBSan cannot flag them.

---

## 6. Comparison with zstd's guarantees

Authoritative statements:

* RFC 8878 (zstd compressed data format), §3 "Compression Algorithm": the
  format is "independent of the CPU type, operating system, file system, and
  character set"
  (<https://www.rfc-editor.org/rfc/rfc8878>); `doc/zstd_compression_format.md`
  repeats this and defines all integers in little-endian order.
* Yann Collet (Cyan4973), zstd issue #2949 (2021-12-22):
  "zstd is deterministic given a same input, a same set of parameters, and a
  same version. 'set of parameter' can be reduced to compressionLevel only."
  (<https://github.com/facebook/zstd/issues/2949>)
* Yann Collet, zstd issue #2079 (2020-04-10): "zstd is fully deterministic …
  for a given file, and a given version of zstd, compressed outcome is always
  the same for the same set of compression parameters … though the nb of
  compression threads can be anything … The objective is to make the
  compression step reproducible when executed on different hardware with
  different thread capabilities." CLI default and `--single-thread` produce
  different (but each deterministic) outputs; libzstd API defaults to the
  latter.
* Nick Terrell (terrelln), same issue (2021-03-16): "The compressed output may
  (and does often) change between zstd versions. But, we guarantee both
  forward and backward compatibility between zstd versions. … determinism
  between versions no, compatibility yes."

Local control (`zstd_check.sh`, zstd CLI v1.5.7), same input + level compressed
twice to two files:

```
ZSTD english.txt level=3 IDENTICAL sha256=114bce644183738a4b7c99ec37205a052d9bf118eea5c50e97903e492a087cc8
ZSTD english.txt level=19 IDENTICAL sha256=9175f9f8d69afe4aca34180cb7fd66bd0288adc89547178647f0906fa5e748ac
ZSTD source.txt level=3 IDENTICAL sha256=07bf84878c8286ba6d45506e9826c058aff483d9bf2e73ef0cd985b7ff926b74
ZSTD source.txt level=19 IDENTICAL sha256=c03d7bfe8dc8b278df4248fb4bddbec5624b40f3858e9adee0cf3ad1a1c1c908
ZSTD json.txt level=3 IDENTICAL sha256=8514e71922ecc1b568981352146d364f76f4853cc56eb3af0b2d97926d906d8c
ZSTD json.txt level=19 IDENTICAL sha256=4705aaf5ab252d384d1b6e619660fd59c6d66f82c4c7e2a20acfbb31c3267a45
ZSTD num_walk_pm1.bin level=3 IDENTICAL sha256=203a8cac0f2692e75da4d7b27760d411cb0b34b3f464f5457bc4d164b9af841f
ZSTD num_walk_pm1.bin level=19 IDENTICAL sha256=ded5b2cb01d6a15a0bfe968e1aa551dc0b71162e4812bb36f4f9f028907cb426
ZSTD random.bin level=3 IDENTICAL sha256=055d92332899a9b5a72d1551a1454105dcc7937887f7c71831baf09652d3a1e5
ZSTD random.bin level=19 IDENTICAL sha256=055d92332899a9b5a72d1551a1454105dcc7937887f7c71831baf09652d3a1e5
```

`zstd -19 -T1`, `-19 -T4`, and `-19 --single-thread` also produced the same
bytes on `source.txt` (all `c03d7bfe8dc8b278…`, 56,141 B).

| Property | Echo (measured / documented) | zstd (documented) |
|---|---|---|
| Same input + params + version + compiler/flags → same bytes | 30/30 cases, 8 builds | Explicit guarantee |
| Same input across compiler/optimisation variants | 8/8 builds tested (incl. Clang and `-ffast-math`) | Maintainer explicitly claims reproducibility across hardware and thread counts; compiler/flag variation not separately specified |
| Format portability across CPU/OS | Byte-wise header/framing, guarded HW CRC; big-endian not run | Explicit format guarantee (RFC 8878) |
| Cross-version byte stability | Not guaranteed (SPEC version 0.3) | Explicitly *not* guaranteed; forward/backward decompression compatibility guaranteed |
| Formal semantics relied upon | GCC/Clang arithmetic right shift; FP `log2` in CLI `auto` | Integer/format spec, no libm in codec |
| Integrity / interop verification | CRC32C + optional digest in framing (HW/SW paths agree) | Optional xxHash64 content checksum |

---

## 7. Verdict

**Empirically: PASS.** On this aarch64 host, Echo produced byte-identical
output for all 8 compiler/flag combinations on all 5 corpora × 6 profiles
(30/30 groups), including `-O0`, `-O2`, `-O3`, `-Os`, `-O3 -march=native`,
Clang 18 `-O2`/`-O3 -march=native`, and the adversarial `-ffast-math` build.
Cross-build decode was 330/330, ESP/1 framing 64/64 after correcting the test
harness, ESP/2 session streams 16/16, UBSan/ASan/valgrind all clean, and the
HW-vs-table CRC32C paths emitted identical frames. By measurable behaviour on
the tested platform, Echo is at least as deterministic as zstd.

**Formally / as a portability guarantee: NO.** Echo cannot be claimed "at
least as portable/deterministic as zstd" in the sense zstd documents it:

1. zstd's determinism and format portability are explicit, maintainer-stated
   guarantees covering different hardware and thread counts (§6). Echo's
   byte-identity rests on compiler-specific arithmetic-shift semantics
   (`SPEC.md:478`, seven exact sites in §4.1) plus an untested assumption that
   libm's `log2` in the CLI `auto` profile rounds identically everywhere
   (`cli.c:81-86`). `-ffast-math` happened to agree, but is not covered by any
   guarantee.
2. zstd's wire format is specified as CPU/OS-independent; Echo's framing is
   empirically byte-wise endian-clean, but big-endian and ILP32 execution were
   **not** verified (no ILP32 sysroot, no big-endian host), and the HW CRC path
   is gated by a compile-time endian check rather than tested on both.
3. Echo's lazy global initialisation (`echo.c:16-18`, `proto.c:41`) is not
   thread-safe; zstd's API uses separate per-thread contexts (a single
   `ZSTD_CCtx` must not be shared concurrently).
4. Both lack cross-version compressed-byte stability (zstd states this
   openly; Echo's SPEC is version 0.3), so neither wins on that axis.

**Bottom line:** Echo matches zstd's *observed* determinism on the tested
GCC/Clang aarch64 matrix, but its *guarantees* are narrower: the verdict is
"as deterministic as zstd in practice here, less portable by specification".
To close the gap, the changes in §8 should be made and the missing platforms
tested.

---

## 8. Recommended improvements (NOT applied — core files untouched)

1. Replace the seven negative-value `>>` sites (`echo.c:105,146,147,329,367,394,399`)
   with an explicitly defined arithmetic-shift helper so the codec is
   C11-portable rather than GCC/Clang-only. A ready-to-review, **not applied**
   helper is `portable_shift.h`, using an unsigned-magnitude floor division
   that is safe for `INT64_MIN`. It was validated independently:

   ```sh
   gcc -O2 -std=c11 -Wall -Wextra -I. testshift.c -o /tmp/testshift && /tmp/testshift
   # portable_ashr64 matches GCC arithmetic shift on all test values
   ```

   (test values included `INT64_MIN`, `INT64_MAX`, `±1`, `±65535`, `±32767`
   and shift counts 1..62.) The header lists the exact seven suggested line
   replacements; each must be re-verified with `verify.sh` before adoption.
2. Remove libm from the CLI `auto` heuristic: use the frozen integer LUTs in
   `tables.h` to approximate `log2` in fixed point for `cli.c:81-86`, and
   replace the `double` lane score at `cli.c:97-116` with an integer
   comparison (`small*10 >= total*9`). This makes "no runtime libm" literally
   true for the whole binary and removes a cross-libm risk.
3. Replace `static int done` / `static int crc_ready` (`echo.c:16-18`,
   `proto.c:41`) with `pthread_once`/C11 atomics, or document single-thread
   init as a requirement.
4. Add this build matrix to CI and add big-endian (QEMU) plus a real ILP32
   sysroot run; assert byte-identical `sha256` and cross-build decode.
5. Make the CLI print a machine-readable mode/profile and hash to stderr so
   determinism assertions can be automated without parsing the ratio line.

---

## 9. Reproduce / file index

```sh
cd /home/timmy/echo/research/portability
./build.sh          # 8 binaries + ILP32 probe + libm symbol scan -> logs/build.log
./verify.sh         # 240 encodings -> enc/, logs/enc.log, logs/encode-progress.log
python3 compare.py  # logs/determinism.tsv, sizes.tsv, determinism-summary.txt
./crossdecode.sh    # logs/crossdecode.log, crossdecode-summary.txt
./framing.sh        # logs/frame*, ESP/1 CRC HW vs SW
./sanitize.sh       # logs/ubsan*, asan*, valgrind*
./zstd_check.sh     # logs/zstd/*
# phase2.sh is the wrapper that ran compare/crossdecode/framing/sanitize in order
# proposed-but-not-applied portability helper: portable_shift.h + testshift.c
```

`enc/` holds every build's compressed output; `logs/` holds every raw command
output referenced above. `build.sh` uses only absolute-local paths and writes
nowhere outside `research/portability/`.
