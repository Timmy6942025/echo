# S12 — Per-file automatic Echo profile tuner

## What was built

- **`autotune.py`** — a wrapper around the **existing** `/home/timmy/echo/echo`
  CLI. It reads the first **64 KiB** of a file, benchmarks all ten candidate
  profiles on that sample, picks the profile with the smallest
  **compressed size × encode time** score, and compresses the whole file with
  the winner. It then decodes the result and verifies a byte-exact round trip.
- **`benchmark.py`** — runs the tuner and `zstd -q -1` on all ten corpora with
  identical timing, verifies both round trips, and writes `results.json`.
- **`verify_profiles.py`** — exhaustive round-trip check of all 10 profiles ×
  10 corpora (64 KiB samples).
- **`make_report.py`** — regenerates this report from `results.json`.

Candidate profiles tried on every sample:
`max`, `fast`, `lite`, `byte`, `lz`, `lzs`, `numeric`, `raw`, `auto`, `autofast`.

## Method

1. Sample = first 65 536 bytes of the input.
2. For each profile: 5 fresh `echo enc` calls on the sample. Score =
   compressed bytes × **minimum wall-clock seconds**; the smallest score
   wins (ties → smaller sample → profile order). Both factors scale linearly
   with input size, so this ranking is also the whole-file ranking.
   Timing the CLI as a black box (process start + I/O + codec) keeps all
   profiles on an identical footing and stops the near-zero-time `raw` mode
   from winning every file.
3. Whole file is encoded once with the chosen profile. Speed is then measured
   with **11 fresh processes per codec**, recording both wall-clock time and
   child CPU time (`getrusage(RUSAGE_CHILDREN)`, user+sys), minimum over the 11.
4. Round trip: `echo dec` and `zstd -d`, compared byte-for-byte by SHA-256.

**Speed metric.** Child CPU time is the primary "faster" criterion: this host
was loaded (load average 7–10 on 4 cores) and process startup (~14 ms) dominates
wall-clock on these small inputs. Wall-clock numbers are reported too. Raw
per-run samples are in `results.json`.

Reproduce:

```sh
cd /home/timmy/echo/swarm/s12
python3 autotune.py /home/timmy/echo/telemetry.txt out.echo --json stats.json
python3 verify_profiles.py
python3 benchmark.py          # -> results.json
python3 make_report.py        # -> RESULTS.md
```

## Whole-file results: tuner vs zstd -1

CPU = minimum child CPU seconds; wall = minimum wall-clock seconds.

| corpus | raw B | tuner B | ratio | chosen profile | tuner CPU s | zstd CPU s | tuner wall s | zstd wall s | size Δ vs zstd | round trip |
|---|---:|---:|---:|---|---:|---:|---:|---:|---:|---|
| telemetry.txt | 177500 | 32025 | 0.180 | lz | 0.021306 | 0.011422 | 0.023533 | 0.019990 | +422 B (+1.30 %) | OK |
| tele2.txt | 373835 | 96772 | 0.259 | autofast | 0.035481 | 0.016636 | 0.060332 | 0.030547 | −4218 B (−4.56 %) | OK |
| logs.txt | 701136 | 158069 | 0.225 | lz | 0.057685 | 0.028022 | 0.160690 | 0.057629 | +2895 B (+1.80 %) | OK |
| json.txt | 386700 | 64145 | 0.166 | lz | 0.032630 | 0.019217 | 0.061580 | 0.044405 | −953 B (−1.51 %) | OK |
| csv.txt | 804026 | 294342 | 0.366 | byte | 0.068210 | 0.033015 | 0.078427 | 0.092435 | +30226 B (+9.31 %) | OK |
| text.txt | 400000 | 70727 | 0.177 | lz | 0.021250 | 0.015291 | 0.103089 | 0.033194 | −15374 B (−27.77 %) | OK |
| source.txt | 300000 | 67687 | 0.226 | lzs | 0.030336 | 0.012994 | 0.074945 | 0.032108 | +4479 B (+6.21 %) | OK |
| english.txt | 103506 | 103514 | 1.000 | auto | 0.005296 | 0.008526 | 0.016178 | 0.029172 | −29618 B (−40.08 %) | OK |
| binary.bin | 300000 | 165796 | 0.553 | lz | 0.031457 | 0.014648 | 0.077154 | 0.031293 | −6768 B (−4.26 %) | OK |
| random.bin | 200000 | 200008 | 1.000 | autofast | 0.006774 | 0.009456 | 0.016557 | 0.025317 | +11 B (+0.0055 %) | OK |

Size Δ = zstd − tuner; positive means the tuner produced the smaller file.

## Cases where the tuner is BOTH smaller and faster

**One case: `random.bin`.**

| corpus | tuner B | tuner CPU s | zstd B | zstd CPU s | smaller by | faster by |
|---|---:|---:|---:|---:|---:|---:|
| random.bin | 200008 | 0.006774 | 200019 | 0.009456 | 11 B (0.0055 %) | 1.40× |

Exact numbers:

- Tuner: **200 008 bytes** in **0.006774 s** CPU (0.016557 s wall),
  chosen profile `autofast` (which falls back to `raw` on high-entropy data).
- zstd -1: **200 019 bytes** in **0.009456 s** CPU (0.025317 s wall).
- Difference: **11 bytes smaller** and **0.002682 s / 1.396× less CPU time**
  (wall clock also favours the tuner by 0.008760 s).

Why: on incompressible data Echo stores the bytes verbatim with an 8-byte
header, while zstd emits a frame (~19 bytes of overhead) and still scans the
input. Both outputs are byte-exact round trips.

### All remaining cases (none is both smaller and faster)

Signs follow the table: `+` = tuner smaller, `−` = tuner larger.

- Smaller but slower (CPU): `telemetry.txt` (+422 B, 1.86× less CPU for zstd),
  `logs.txt` (+2895 B, 2.06×), `source.txt` (+4479 B, 2.34×), `tele2.txt`
  (−4218 B, 2.13×), `json.txt` (−953 B, 1.70×), `text.txt` (−15374 B, 1.39×),
  `binary.bin` (−6768 B, 2.15×).
- Faster but larger: `english.txt` — tuner 0.005296 s CPU vs zstd 0.008526 s
  (1.61× faster) but 103 514 B vs 73 896 B. The `size × time` score picks
  `auto`/raw here because the predictive modes are 40–80× slower on the sample
  for only ~1.4× better size.
- `csv.txt` is smaller (+30 226 B) and has a lower *wall* minimum
  (0.078427 s vs 0.092435 s), but it uses 2.07× **more** CPU
  (0.068210 s vs 0.033015 s). The wall result is a scheduling artifact (zstd's
  best wall sample still contains ~60 ms of stalls); CPU time is authoritative.

## Verification

- Whole-file Echo round trips: **10/10 byte-exact**.
- zstd round trips: **10/10 byte-exact**.
- Exhaustive check of every candidate profile on a 64 KiB prefix of every
  corpus: **100/100 byte-exact** (`verify.json`).

## Timing robustness

The benchmark was run three times. Wall-clock minima moved noticeably with
host load: on `random.bin`, run 1 gave Echo 0.022595 s vs zstd 0.032471 s
(Echo faster), run 2 gave Echo 0.017490 s vs zstd 0.013880 s (zstd faster),
and the final run gave Echo 0.016557 s vs zstd 0.025317 s (Echo faster).
Child CPU time was stable in every probe — e.g. Echo 0.0060 s vs zstd 0.0090 s
and Echo 0.006774 s vs zstd 0.009456 s. The reported conclusion therefore
uses CPU time, with wall clock shown for completeness.

## Notes

The `size × time` objective deliberately favours the fast LZ/byte/raw modes:
on a 64 KiB sample `max`/`auto` are ~40–80× slower for only ~2–3× better size.
That is why `lz`/`lzs`/`autofast` dominate the choices. Tuning itself costs
time (the sample benchmarks take ~24–52 s per corpus on this loaded host);
the comparison above measures the compression of the whole file with the
selected profile, not the one-off tuning cost.

## Artifacts

All files are inside `/home/timmy/echo/swarm/s12/`:
`autotune.py`, `benchmark.py`, `verify_profiles.py`, `make_report.py`,
`results.json`, `verify.json`, `RESULTS.md`, `bench_final.out`, and the
`work/` data. No core Echo source file was modified.
