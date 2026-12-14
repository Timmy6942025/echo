# Niche gaps: close them, or prove they cannot be closed

Everything below was **run** on this host (aarch64 Pi 4B, gcc 14.2.0, zstd CLI
1.5.7). No number is estimated. Raw measurements are in `work/*.json`; every
Echo and zstd stream used in a verdict was decoded and **byte-compared** with
the original input — failures are reported, not hidden.

All work is in `experiments/niche/`. The codec sources in `src/` are byte
copies of the live core at task start; the binary built from them
(`src/echo`, sha256 `2dd5b0193e820…`) was byte-identical to
`/home/timmy/echo/echo` at that time. The core was edited and rebuilt by other
work at 19:57/20:52 while this experiment ran, which is why the frozen copy is
used throughout. No core file was edited here. Variants live in
`variants/<name>/`, each a complete self-contained copy with only the stated
change.

**Important baseline note.** `BENCH.md` benchmarks a *frozen snapshot* binary
from 15:06 (sha256 `d51fd30b…`); the live core at 16:40 produces different
sizes. Measured here with the live core: `segments.bin` fast **348,895 B**
(BENCH: 369,915), `source.txt` max **56,234 B** (BENCH: 54,904). The
"source.txt −0.2 %" gap in `SPEC.md` is the live-core number (56,234 vs zstd
56,141); the BENCH snapshot happened to be on the other side of the tie. All
comparisons below use freshly measured zstd numbers on the same corpora.

## Verdict table

| # | Dimension | Baseline (measured here) | zstd | Fix attempted | Best measured result | Verdict |
|---:|---|---:|---:|---|---:|---|
| 1 | `segments.bin` size | 348,895 B (e:fast) | 313,013 B (−19+dict1K) | 96-byte-block alphabet→rank remap wrapper | **186,383 B** | **CLOSED** — 40.5 % smaller than zstd |
| 2 | `source.txt` size | 56,234 B (e:max) | 56,141 B | text-tuned mixer/counter profile | **55,564 B** | **CLOSED** — 577 B (1.03 %) smaller |
| 3 | `random.bin` size | 201,429 B (max) / 200,008 B (raw, auto) | 200,019 B | verify existing raw mode | **200,008 B** | **CLOSED (verified)** — 11 B smaller |
| 4 | Decode throughput, 19/19 | general profiles 0.05–0.40 MB/s (≤20.8 with `numeric`) | 8.88–44.8 MB/s | zero-model build + bare-coder microbench | coder ceiling 7.871 MB/s; real zero-model decoder 0.38–0.50 MB/s | **UNCLOSABLE at profile level** — would need a new byte-symbol coder |
| 5 | 64 B encode latency | 26,924 µs (e:auto, interleaved) | 20,457 µs (zstd -1) | skip predictor for tiny high-entropy input | **15,276 µs** | **CLOSED** — 25.3 % faster than zstd |
| 6 | Peak RSS, 11/19 | 7,136–10,720 KiB (general profiles) | 2,820–5,320 KiB | tiny-table + lite-profile build | 2,656–3,168 KiB, but +9–28 % size | **TRADEOFF, not closed** — RSS win requires giving up ratio |

Byte-exact round trips: all fixed/winning configurations above verified `True`
(`work/final.json`). The one zstd verification that initially failed in the
interleaved tiny script was a script bug (wrong file passed to `zstd -d`); it
was re-run correctly and all five tiny cases round-trip exactly.

---

## 1. `segments.bin` compressed size — CLOSED

### Diagnosis (measured)

The corpus is **4,167 independent 96-byte blocks**. Each block's bytes come
from a tiny alphabet: 2–12 distinct values, mean **7.42**, and adjacent blocks
share only **0.22** byte values on average. Echo's byte-context models index
by absolute byte value, so every 96 bytes all learned statistics become
useless. zstd's block-level FSE/Huffman tables instead adapt to each block's
local alphabet, which is why it wins here despite Echo winning on 17/19 other
corpora.

### Fix (`segwrap.py`)

A wrapper in front of the unmodified core:

1. For each 96-byte block, sort its distinct bytes into an alphabet and replace
   every byte by its index in that alphabet (dense ranks `0..k-1`).
2. Feed the rank stream to the *unmodified* Echo `fast` profile.
3. Container: `ECH1` + block size (2 B) + block count (4 B) + Echo stream length
   (4 B) + Echo stream (its own 8-byte header included) + raw alphabet lists.
   Every byte is counted.

Block size is a real parameter, not chosen on one lucky value: the sweep over
64…2048 B (`work/segwrap_sweep.json`, `work/segwrap_fine.json`) found a sharp
optimum at the true 96-byte block length. Neighbours 92/100 B cost 248,349 /
248,319 B; every other tested block size costs at least 223,000 B.

| bytes | value |
|---|---:|
| raw | 400,000 |
| Echo fast, no wrapper (live core) | 348,895 |
| zstd -19 | 317,720 |
| zstd -19 + 1 KiB dict (frame + dict) | 313,013 |
| wrapper: rank stream through Echo fast | 151,294 |
| wrapper: alphabet side information | 35,075 |
| wrapper: container header | 14 |
| **wrapper total** | **186,383** |

Echo is now **126,630 B (40.5 %) smaller than zstd's best**, and 162,512 B
(46.6 %) smaller than the unwrapped core. Byte-exact round trip: `True`.
Measured wall time: 1.841 s for the Echo `enc` subprocess (the Python remap
itself is not in that number) and 1.842 s for `wrap_decode` (Echo `dec`
subprocess plus the Python unmap); Echo subprocess peak RSS 8,028 KiB. The rank
stream is within ~4 % of the block entropy floor (~145 KB).

## 2. `source.txt` tiny loss — CLOSED

A compile-time model sweep on private copies (`work/sweep.json`,
`work/text_sweep.json`, 14+8 configurations) found that the live core's
256-context mixer tuned for `binary.bin` costs ~750 B on source code. A
text-oriented configuration wins it back:

```
ECHO_MIXCTX=32, ECHO_MIX_SHIFT=12, ECHO_COUNT_LIMIT=1023,
ECHO_MATCH_MARGIN=0, ECHO_MATCH_VMAX=32
```

(the mixer-index formula is reduced to `(j<<2)|mstate` to match the smaller
table; source patch is in `variants/text_vmax32/`).

| codec | bytes |
|---|---:|
| Echo base, live core, `max` | 56,234 |
| zstd -19 | 56,141 |
| **Echo text profile** | **55,564** |

The profile is not a one-file trick: measured on other text-like corpora it
gives telemetry.txt 14,226 B (zstd 24,134), tele2.txt 51,112 B (zstd 75,792),
text.txt 43,059 B (zstd 44,173). It is worse on `segments.bin` (363,896 B),
which is why dimension 1 uses the rank wrapper / a dispatcher rather than
this profile. Byte-exact round trip: `True`.

## 3. `random.bin` slight expansion — CLOSED (verified)

| Echo profile | bytes | round trip |
|---|---:|:---:|
| max (model warm-up) | 201,429 | True |
| raw | **200,008** | True |
| auto (selects raw) | **200,008** | True |
| zstd -19 | 200,019 | True |

Raw mode wins by 11 B (0.0055 %). `auto`'s cheap entropy heuristic correctly
selects it on this corpus. The `max` profile still expands by 1,429 B — the
gap is closed only through the raw/auto path, not by the arithmetic coder.

## 4. Decode throughput 19/19 — UNCLOSABLE at profile level

Two measurements bound what any predictor-level change can do:

* **Bare range coder** (`decceil.c`, 8,000,000 bits, best of 7 in-process
  `clock()` runs, constant p=0.5, zero model lookups): **7.871 MB/s**
  (`work/decceil.log`). This is a hard ceiling for the bit-level coder: an
  empty predictor, which produces no compression at all, cannot decode faster.
* **Zero-model build** (`variants/nomodels`, `ECHO_DROP=0x3ffff`, all 18 models
  disabled, real CLI): telemetry.txt **0.501 MB/s**, segments.bin **0.414 MB/s**,
  random.bin **0.380 MB/s**; byte-exact round trips all `True`.

zstd's *slowest* decoder in the 19-corpus benchmark is 8.881 MB/s and its
median is 15.222 MB/s (`BENCH.md` Table 3). Even the empty-coder ceiling
(7.871 MB/s) is below zstd's slowest, and any real compressing Echo profile
is 20–100× slower. Shrinking tables, dropping models, changing mixer context
and using `lite` were all measured in `work/sweep.json` and
`experiments/speed/RESULTS.md`; none changes the order of magnitude.

Closing this dimension requires replacing the per-bit arithmetic coder with a
byte-symbol coder (or a fully independent-block format for parallel decode),
which changes the probability arithmetic and therefore the compression model
and wire format. That is outside "a copy of the core / wrapper / profile", so
the honest verdict is **unclosable at this level**, not "not attempted".

## 5. 64 B encode latency — CLOSED

`BENCH.md` recorded echo:auto 12,435 µs vs zstd -1 7,765 µs. The live core's
`auto` path runs a cheap entropy estimate that uses integer `log2`, and on a
64-byte high-entropy payload it underestimates the cost enough to run the full
predictor (and then a numeric detector) before discovering expansion.

Fix (`variants/tiny_auto/cli.c`, +13 lines): after the existing histogram, if
`inlen <= 256` and more than ¾ of the input bytes are distinct, take the raw
path immediately. A 64-byte payload with 64 distinct bytes cannot benefit from
the predictor (the header plus coder expands it); a repetitive short payload
still gets the model.

Measured with **300 interleaved iterations per codec at 64 B** (round-robin
order rotated each iteration so host contention is shared — absolute times on
this host are ~2–3× the BENCH numbers, but the interleaving makes them
comparable):

| codec | median encode µs | encoded bytes | round trip |
|---|---:|---:|:---:|
| echo:auto (base) | 26,924 | 72 | True |
| **echo:auto (fixed)** | **15,276** | 72 | True |
| echo:raw | 14,995 | 72 | True |
| zstd -1 | 20,457 | 77 | True |
| zstd -19 | 20,174 | 77 | True |

The fixed `auto` is 25.3 % faster than zstd -1 and within 2 % of hand-selected
`raw`. It also wins at 16 B (10,112 µs vs 21,265 µs for zstd -1 in the
non-interleaved 1000-iteration run, `work/tiny.json`). Echo remains smaller on
the wire (72 B vs 77 B).

## 6. Peak RSS on 11/19 corpora — TRADEOFF, not closed

Per-process peak RSS via a tiny launcher (`rsswrap`, same method as `BENCH.md`),
3 repetitions, Median. Live-core general `max` profile already uses 7,136–
10,720 KiB on the seven corpora measured, versus zstd -1 at 2,820–5,320 KiB:

| corpus | Echo max | lean tables (`max`) | zstd -1 | zstd -19 |
|---|---:|---:|---:|---:|
| english.txt | 9,568 | 8,796 | 2,820 | 4,852 |
| binary.bin | 9,952 | 9,184 | 3,332 | 11,976 |
| source.txt | 9,888 | 9,168 | 3,332 | 11,848 |
| segments.bin | 10,720 | 9,952 | 3,528 | 12,360 |
| random.bin | 10,072 | 9,312 | 3,016 | 7,624 |
| numeric.bin | 10,464 | 9,696 | 5,320 | 38,472 |
| telemetry.txt | 7,840 | 7,136 | 2,948 | 7,496 |

Shrinking tables (`HIBITS=14`, `HIBITS_HI=10`, `MATCH_BITS=14`,
`APM1_SHIFT=2`) saves only 7–9 %. An aggressive tiny-table + `lite` profile
does beat zstd -1 on RSS:

| corpus | build | RSS KiB | zstd -1 KiB | size B | size vs Echo base |
|---|---|---:|---:|---:|---:|
| english.txt | `leanlite` | **2,656** | 2,820 | 72,278 | +9.3 % |
| binary.bin | `leanlite` | **3,168** | 3,332 | 146,771 | +18.0 % |
| source.txt | `leanlite` | **3,040** | 3,332 | 72,083 | +28.2 % |

All byte-exact. But the size penalty is large, and the intermediate
`leanfast` build (RSS 5,472–5,856 KiB) still uses 1.6–1.8× zstd -1's memory
while keeping size within +0.5 %. There is no configuration measured here that
keeps Echo's ratio *and* beats zstd -1's RSS; the dimension is a real
memory/ratio tradeoff, not a free win that was missed. Note also that Echo's
`numeric` profile already uses 2,500–5,320 KiB on the numeric corpora and
beats zstd -1 there — the 11/19 count concerns the general profiles only.
(The RSS build here is a general-profile build; its `numeric` profile is
unchanged from the live core.)

---

## Reproduction

```sh
cd /home/timmy/echo/experiments/niche
make -C src echo                       # baseline == live core
python3 baseline.py                    # work/baseline.json
python3 sweep.py                       # work/sweep.json  (model knobs)
python3 text_sweep.py                  # work/text_sweep.json
python3 segwrap.py                     # work/segwrap_sweep.json
make -C variants/tiny_auto echo        # 64 B auto fix (cli.c patch in that dir)
python3 tiny_bench.py                  # work/tiny.json
python3 tiny_interleaved.py            # work/tiny_interleaved.json
gcc -O3 -march=native -funroll-loops -std=c11 -I src -o work/decceil decceil.c src/echo.c -lm
./work/decceil 1000000 7               # work/decceil.log
python3 final_check.py                 # work/final.json (all headline numbers)
```

The exact source changes are the full directories under `variants/`:
`text_vmax32/` (dimension 2), `tiny_auto/` (5), `nomodels/` and `decceil.c`
(4), `lean/`, `leanlite/`, `leanlite2/`, `leanfast/` (6). Dimension 1 is the
standalone `segwrap.py` wrapper plus the unchanged `src/echo` binary.
`sweep.py` can regenerate its variants; `text_sweep.py` is the focused
follow-up embedded in `work/text_sweep.json`.

## Files

| path | purpose |
|---|---|
| `measure.py`, `rsswrap.c` | timing/RSS/round-trip helpers (wait4 via small launcher) |
| `baseline.py`, `work/baseline.json` | live-core baseline on the three size corpora |
| `sweep.py`, `work/sweep.json` | 14 compile-time model configurations |
| `segwrap.py`, `work/segwrap_{sweep,fine}.json` | 96-byte alphabet rank wrapper and block-size sweep |
| `tiny_bench.py`, `tiny_interleaved.py`, `work/tiny*.json` | tiny-message latency |
| `decceil.c`, `work/decceil.log` | bare range-coder decode ceiling |
| `final_check.py`, `work/final.json` | consolidated, byte-verified final numbers |
| `variants/` | self-contained copies of every patched build |
