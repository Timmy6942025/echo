# Agent 29 — Do page faults / lazy calloc pages dominate general predictor speed?

**Answer: No.** On the default ("MAX", all 17 models) general predictor, a fresh
encode of `telemetry.txt` incurs ~2,580 minor faults, but fault handling costs at
most a few tens of milliseconds out of ~1.04 s of CPU time. Eliminating ~700 of
those faults by pre-touching reduces *nothing* — CPU time and wall time do not
improve; pre-touching is slightly slower. `madvise()` is not usable in this
sandbox (all advice calls return `EINVAL`), and `mlock()` also fails to help.
**No variant changed the output bytes or the predictor digest.**

## Setup / method

* Workspace: `/home/timmy/echo/swarm/s29` (core files untouched).
* Machine: `Linux 6.18.60+rpt-rpi-v8`, aarch64, 4 CPUs, gcc 14.2.0.
  `/proc/self/statminflt` does **not** exist on this kernel; `perf` is not
  installed. Minor faults were read with `getrusage(RUSAGE_SELF).ru_minflt` and
  cross-checked against `/proc/self/stat` field 10 — the two agree exactly
  (e.g. baseline 2,582 vs 2,582; pre-touch 1,886 vs 1,886).
* `echo.c` was recompiled with `-Dcalloc=s29_calloc -Dmalloc=s29_malloc`
  (`run.sh`, `wrap.c`) so every predictor allocation can be treated with a
  different strategy. `bench.c` creates a fresh `EchoPredictor`, encodes the
  corpus, then frees the predictor on every repetition — the same lifecycle as
  one `echo enc` invocation. One warm-up repetition was discarded; 6 measured
  repetitions per strategy, process pinned with `taskset -c 1`.
* Corpus: `/home/timmy/echo/telemetry.txt`, 177,500 bytes, default profile.
* The box had load average ~11 on 4 CPUs (other swarm agents), so **wall time is
  very noisy**; `getrusage` CPU time is the reliable throughput metric. Wall
  numbers are reported for completeness but must not be interpreted as speedup.
* Output identity: every repetition produced 14,333 compressed bytes, FNV-1a64
  `00a05a8912a6752e`, stream digest `f722bdac1bcf2702`. This is byte-identical
  to the unmodified CLI payload (CLI file is 14,341 bytes = 8-byte protocol
  header + the same 14,333-byte payload; FNV-1a64 of the payload is
  `00a05a8912a6752e`).

## What is actually allocated lazily

From `echo.h` / `echo.c` (per predictor):

| allocation | bytes |
|---|---:|
| 8 order-2/3/4/word/sparse/ind entry tables: 8 × 2^15 × 32 | 8,388,608 |
| 5 high-order/POS4 entry tables: 5 × 2^11 × 32 | 327,680 |
| 5 flat tables: (8+2048+2048+4096+4096) × 8 | 98,368 |
| 4 match tables: 4 × 2^16 × 4 | 1,048,576 |
| `ind_tab` | 65,536 |
| APM1+APM2 | 139,392 |
| mixer `w[256][18]` (eagerly zeroed, not calloc'd) | 18,432 |
| **total** | **~10.07 MB (~2,460 pages)** |

~1886 of those pages are faulted in during a single encode; the rest are
small-heap pages or never touched.

## Exact measurements (6 reps, medians unless noted)

| strategy | minor faults init | minor faults code | total faults | CPU init (s) | CPU code (s) | **CPU total median (s)** | MB/s (CPU) | output identical |
|---|---:|---:|---:|---:|---:|---:|---:|:---:|
| BASE — plain lazy `calloc` | 362 | 2,220 | **2,582** | 0.0029 | 1.0377 | **1.0406** | 0.171 | yes |
| PRETOUCH — one zero store per 4 KiB page | 1,841 | 45 | **1,886** | 0.0172 | 1.0596 | **1.0702** | 0.166 | yes |
| FULLZERO — `malloc`+`memset` instead of `calloc` | 1,841 | 45 | **1,886** | 0.0195 | 1.1179 | **1.1376** | 0.156 | yes |
| MADV_WILLNEED (fails, `errno=22`) | 357 | 2,228 | 2,585 | 0.0044 | 1.0927 | 1.0973 | 0.162 | yes |
| MADV_POPULATE_WRITE (fails, `errno=22`) | 357 | 2,228 | 2,585 | 0.0052 | 1.0428 | 1.0463 | 0.170 | yes |
| MADV_HUGEPAGE (fails, `errno=22`) | 357 | 2,230 | 2,587 | 0.0038 | 1.0737 | 1.0767 | 0.165 | yes |
| MLOCK (works) | 1,841 | 45 | **1,886** | 0.0147 | 1.0437 | **1.0563** | 0.168 | yes |
| POPULATE_WRITE+MLOCK (3-rep pilot) | 1,841 | 46 | 1,887 | — | — | ~1.05 (mean) | ~0.17 | yes |

Wall-clock medians (noisy, load average ~11): BASE 3.506 s, PRETOUCH 5.245 s,
FULLZERO 5.650 s, MADV_WILLNEED 3.544 s, MADV_POPULATE_WRITE 2.463 s,
MADV_HUGEPAGE 2.963 s, MLOCK 2.483 s. The apparent wall "speedups" of the
madvise/mlock runs are scheduling artifacts: their CPU times are essentially
identical to baseline.

Raw per-rep data: `raw.csv`; run log: `log_telemetry.txt`; source: `bench.c`,
`wrap.c`, `run.sh`.

## Interpretation

1. **Fault count shift, not fault elimination.** Lazy calloc defers ~1,480
   faults from `predictor_init` into the coding loop (BASE 362 init / 2,220
   code). Pre-touch or `mlock` moves them back (1,841 init / 45 code). Total
   faults fall by ~696 (2,582 → 1,886), most likely because a lazy table page
   is first *read* (`e->chk` check → zero-page fault) and then *written*
   (`entry_fresh` → private-page fault), while a pre-touch store faults it once.
2. **Cost is negligible.** The extra CPU spent forcing pages in at init is
   ~12–17 ms; the entire coding loop is ~1.04 s. Even at ~10 µs/fault, 2,582
   faults ≈ 26 ms ≈ 2.5 % of runtime. Measured pre-touch is 2.9 % *slower*
   (1.0702 s vs 1.0406 s), `mlock` 1.5 % slower, full `memset` 9.3 % slower.
3. **The dominant cost is the predictor itself** — 17 models, mixer, and random
   access across 8+ MiB of context tables (cache/TLB misses and arithmetic),
   not page faults.
4. **`madvise()` is a no-op here**: `MADV_WILLNEED`, `MADV_POPULATE_WRITE`,
   `MADV_HUGEPAGE`, `MADV_DONTNEED` all return `EINVAL` (25 failed calls per
   rep). On a host where `MADV_POPULATE_WRITE` works it would behave like
   PRETOUCH/MLOCK and, by these numbers, would not improve throughput.

## Recommendation

Do **not** add pre-touching, `mlock`, or `madvise` to the general predictor path:
no measurable throughput gain, added startup work, extra code, and (for mlock)
an `RLIMIT_MEMLOCK` dependency. Output and round-trips are unchanged either way,
but the optimization targets the wrong bottleneck.
