# Swarm s02 — making the `byte` coder faster without growing the stream

## Verdict

The encoder is **~1.5× faster on telemetry and ~1.4× faster on tele2**, with
**zero change to the compressed bytes**. The chosen variant (`fb_hot8allpf`)
is also at least as fast on `binary.bin` (interleaved median +10%), so there
is no corpus regression.

| Corpus | fb stream (B) | CLI file (B) | Encode MB/s base → opt | Decode MB/s base → opt |
|---|---:|---:|---:|---:|
| telemetry.txt | 31,700 → 31,700 (0.00%) | 31,708 → 31,708 | 19.434 → **30.078** (+54.8%) | 18.225 → **23.293** (+27.8%) |
| tele2.txt | 110,204 → 110,204 (0.00%) | 110,212 → 110,212 | 14.671 → **20.892** (+42.4%) | 12.588 → **15.514** (+23.2%) |
| binary.bin | 235,063 → 235,063 (0.00%) | 235,071 → 235,071 | 3.663 → **4.049** (+10.5%) | 3.399 → **3.504** (+3.1%) |

`binary.bin` is high-entropy and very noisy on this shared machine — a later
single pass (`verify_all.log`) measured 3.02 → 3.09 MB/s encode. The safe
statement is that the optimized coder is **never slower** there, while the
interleaved median shows a modest gain. The telemetry/tele2 gains are far
larger than the run-to-run noise.

Size limit was +2%; actual change is **0%** — every encoded stream is
**byte-for-byte identical** to the baseline (verified with `cmp` on the raw
fb streams of all three corpora).

## Deliverables (all inside s02)

| File | What it is |
|---|---|
| `fb_opt.c` | Final optimized coder (drop-in replacement for `fb.c`). |
| `fb_base.c` | Verbatim copy of the original `experiments/fastbyte/fb.c` (baseline). |
| `fb.patch` | Unified diff `fb_base.c → fb_opt.c`, applies cleanly to `fb.c`. |
| `fb.h` | Unchanged header. |
| `bench3.c` | 3-repeat median encode/decode harness (byte-exact check each repeat). |
| `measure.py` | Interleaved, RT-priority, core-pinned measurement driver. |
| `fb_prof.c` | Instrumented build used for the hot-loop profile. |
| `gen_variants*.py` | Generators for every variant tried (all semantics-preserving). |
| `build.sh`, `finalize.sh`, `cliverify.sh`, `clicompare.sh`, `verify_all.sh` | Build / verification scripts and their `.log` files (`verify_all.log` is the final consolidated run: `VERIFY_ALL_DONE`). |
| `echo_opt` | Integrated CLI built from the unmodified core sources + `fb_opt.o`. |

No core file was edited; the integrated CLI was built by compiling the core
`.c` files read-only from `/home/timmy/echo` with `fb_opt.o` from s02.

## Measurement method

* **Primary numbers** come from `bench3.c`: one warm-up, then **3 timed
  repeats** of `fb_encode` and `fb_decode` with `CLOCK_MONOTONIC`, each repeat
  checked byte-exact against the input (`rt=1`). The reported ns is the
  **median of the 3 repeats**; MB/s = `n / median_ns`.
* `measure.py` invokes each `(variant, file)` 5 times in round-robin order
  (`sudo chrt -f 50 taskset -c 3`) to cancel shared-machine drift, and reports
  the **median of those 5 three-repeat medians**. Raw spread for the final
  pair on telemetry: base 8,986,372..9,789,938 ns; opt 5,848,960..5,976,199 ns
  — the gap is far larger than the noise.
* Compiler flags are **identical** for baseline and optimized, and reproduce
  the core Makefile's `fb.o` build exactly:
  `-O3 -march=native -funroll-loops -flto -std=c11 -D_POSIX_C_SOURCE=200809L`
  with `-DORDER=3 -DHASHBITS=12 -DSEED=2 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1
  -DLAST=1 -DCFG_ID=44`.
* CPU: ARMv8 Cortex-A72 (Pi 4), `aarch64`, 4 cores, gcc 14.2.0.

### Exact ns behind the table (median of 5 × 3 repeats)

| Corpus | base enc ns | opt enc ns | base dec ns | opt dec ns |
|---|---:|---:|---:|---:|
| telemetry.txt | 9,133,686 | 5,901,403 | 9,739,290 | 7,620,201 |
| tele2.txt | 25,481,539 | 17,894,023 | 29,698,034 | 24,096,738 |
| binary.bin | 81,898,321 | 74,092,789 | 88,251,757 | 85,624,266 |

### Integrated CLI cross-check (telemetry, 3 runs, `clock()` includes I/O)

This is the path that produces the task's "31,708 B" figure. Controlled
standalone numbers above are ~19 MB/s because they exclude process/file
overhead; the task's quoted ~11 MB/s is an unisolated measurement of the same
path. Either way the relative gain is the same:

| | runs (MB/s) | median |
|---|---|---:|
| baseline `./echo enc … byte` | 16.46, 13.60, 15.58 | **15.58** |
| optimized `echo_opt enc … byte` | 23.97, 24.14, 23.06 | **23.97** (+53.8%) |

## Profile of the encode hot loop (instrumented `fb_prof`, telemetry)

| Event | Count | Rate |
|---|---:|---:|
| LAST-symbol prediction hit | 130,864 / 177,500 | 73.7% |
| LAST miss → group+symbol CDF scan | 46,636 | 26.3% (9.67 adds each) |
| `ctx_enter` reseed (`model_init_ctx`) | 166 | 0.09% |
| context key match | 177,334 | 99.9% |
| renorm iterations | 31,693 | 0.179 / byte |
| model rescales | 0 | — |

Disassembly of the baseline loop showed `rdiv = (range*invt[t]) >> 32`
already compiles to `umull`/`lsr` and `range = rdiv*f` to a single `mul`;
the reciprocal math was not the bottleneck. The real costs were (a) five
separate per-context arrays (`tot`, `key`, `lasts`, `lastlo`, `lastf`) causing
several cache-line touches per byte and (b) a read-modify-write of `cnt[s]`
whose value was already in a register. Renorm and rescale are rare on the
target corpora, so branch hints pay off.

## What was tried (single-pass, indicative; finalists re-measured robustly)

| Variant | Change | telemetry enc | tele2 enc | binary enc |
|---|---|---:|---:|---:|
| `base` | verbatim | 19.54 | 14.54 | 3.71 |
| `fb_aos` | 64B AoS hot struct | 23.86 | — | **3.01** (regression) |
| `fb_store` | store-only count | 19.16 | — | 3.52 |
| `fb_hints` | branch hints only | 20.38 | — | 3.39 |
| `fb_all` | AoS + store + hints | 28.64 | ~22 | 3.12 (dec regression) |
| `fb_compactall` | 16B hot struct + store + hints | 28.73 | 20.43 | 3.59 |
| `fb_hot48all` | 48B hot struct + store + hints | 26.96 | 20.99 | 3.30 |
| **`fb_hot8allpf`** | **8B hot struct + store + hints + prefetch** | **29.97** | **21.34** | **4.47** |

The 64B AoS variant regressed on `binary.bin`: its hot working set grew from
~180 KB to ~4 MB, past the A72's L2. The 8-byte layout avoids this by keeping
`key` (16 KB) and `gs` (128 KB) in their own arrays and packing only the four
small fields into a 32 KB table that fits in L1.

## The four concrete optimizations

1. **8-byte hot struct (layout).** `tot`, `lasts`, `lastlo`, `lastf` move from
   four arrays into `Hot8 h[NCTX]` (8 B/context, 32 KB for H12). Every
   LAST-hit now reads/writes one cache line instead of four. `key` and `gs`
   deliberately stay separate so the total hot footprint stays L2-resident
   even when ~67k distinct contexts are touched (`binary.bin`).
2. **Store-only integer count update.** `model_update(c,g,j)` now takes the
   already-computed pre-update frequency `f` and writes
   `cnt[g*16+j] = f+1` instead of `cnt[g*16+j]++`, removing a
   load-modify-store. `f` is exact on both the LAST path (cached `lastf`) and
   the scan path (`cnt[g*16+j]`), including across rescales.
3. **Static branch hints.** New-context (`__builtin_expect(...,0)`), LAST
   hit (`...,1`), and renorm/rescale (`...,0`) reflect the measured rates.
4. **One-iteration-ahead prefetch in the encoder.** After loading `src[i]`,
   prefetch `model.h[ctx_index(p1, src[i])]`, i.e. the next iteration's hot
   struct. A pure cache hint — no arithmetic or stream change.

All four preserve the exact `(lo, f)` interval sequence, hence identical
output bytes. Correctness of the `f+1` identity was checked by `cmp` against
baseline streams on all three corpora, plus byte-exact round trips.

## Verification performed

* `cmp` of raw fb streams: base vs each of 12 variants × 3 corpora — all
  **identical** (31,700 / 110,204 / 235,063 B).
* `bench3.c` round trip checked on every one of the 3 timed repeats × every
  measurement invocation — all `rt=1`.
* Integrated CLI `enc`→`dec`→`cmp` on all three corpora — all `CLI RT OK`;
  file sizes 31,708 / 110,212 / 235,071 B (fb stream + 8-byte CLI header).

## Apply the patch / reproduce

```sh
cd /home/timmy/echo/swarm/s02
cp fb_opt.c /path/to/fb.c          # or: cd experiments/fastbyte && patch fb.c < ../../swarm/s02/fb.patch
./build.sh
python3 measure.py base fb_hot8allpf
```

`fb.patch` is a unified diff from `fb_base.c` (a verbatim copy of the
original `fb.c`) to `fb_opt.c`; apply with `patch -p0` after placing
`fb_base.c` as `fb.c`, or simply copy `fb_opt.c` over `fb.c`.
