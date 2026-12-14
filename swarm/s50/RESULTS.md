# Agent 50 — final evidence audit: does Echo currently beat zstd?

Date: 2026-11-29. Workspace: `/home/timmy/echo/swarm/s50/` only. No core file was
edited. Every number below is either (a) freshly measured in this workspace from
a byte-copy of the current core sources, (b) quoted from an existing measured
report with a `file:line` citation, or (c) explicitly labelled as a command
output produced here. Nothing is extrapolated or invented.

## Audit basis (read this first)

* Current core sources were copied to `swarm/s50/verify/` and built there.
  `swarm/s50/verify/core_now.sha:1-8` proves the four key sources are
  byte-identical to the live core (e.g. `echo.c` SHA-256
  `c982f646…f6219` in both locations). The built binary SHA-256 is
  `74e265570dabee26a35eb18cc9e23bf46eddfa5f33b67f883804549fcd6e47fb`
  (`s50/verify/work/sizes.json:2`), the same binary hash used by s11
  (`swarm/s11/RESULTS.md:14`).
* Fresh sizes for all 19 corpora and all four zstd levels are in
  `s50/verify/sizes.log:1-19` (raw `s50/verify/work/sizes.json`). Verification
  command output here:
  `echo_rt_false []`, `zstd_rt_false []`, `rows 19` — all 19×5 Echo and 19×4
  zstd round-trips were byte-exact.
* **Important caveat:** `experiments/harness/BENCH.md` benchmarks a *frozen,
  stale* binary (sha `d51fd30b…`, `BENCH.md:5`). It predates the prefix-model
  fix, the binary-alignment fix and the current source state. Its size columns
  (e.g. telemetry 14,247 B, binary 133,527 B) and its "zstd wins on
  binary.bin" verdict (`BENCH.md:288`) are **not** the current core. This is
  confirmed independently by `experiments/niche/RESULTS.md:17-23`. The
  *methodology* and the speed/RSS/tiny-latency measurements in BENCH remain the
  best universal measurements available and are cited as such, but size
  verdicts use the fresh measurements in `s50/verify/sizes.log` superseding
  them. The speed, RSS and tiny-latency numbers in BENCH are still the only
  universal measurements available; no later universal run exists, and the
  order-of-magnitude gaps they report (5–80× on CPU, 2–8× on RSS) are far
  larger than any size-related change between the two binaries.

## Numbered verdict table

"Beats" means strictly better, at equal treatment of overhead (Echo's 8-byte
header, zstd's frame header and dictionary bytes all counted).

| # | Dimension | Current verdict | One-line evidence |
|---:|---|---|---|
| 1 | Size, 19 corpora | **WIN 17/19, LOSS 2/19** (`source.txt` by 80–92 B; `segments.bin` by 31,175 B, 9.8%) | `s50/verify/sizes.log:1-19` |
| 2 | Encode speed | **LOSS** (compressing profiles: zstd faster on 18/19, median 12×, up to 80×) | `BENCH.md:284`; `experiments/speed/RESULTS.md:3-7` |
| 3 | Decode speed | **LOSS** (zstd faster on 19/19, median 6×; hard coder ceiling 7.871 MB/s < zstd's slowest 8.881 MB/s) | `BENCH.md:286`; `experiments/niche/RESULTS.md:129-146` |
| 4 | Model bytes on wire | **WIN** (Echo 0; zstd 1–16 KiB whenever a dictionary is used; 0 training time) | `BENCH.md:309-310`; `BENCH.md:176-232` |
| 5 | Peak RSS | **LOSS for compressing profiles** (general profiles lose on 11/19, up to 7.8×; leanest compressing config loses 1/19). WIN only for `raw`/`numeric` vs zstd's leanest | `BENCH.md:292-294`; `BENCH.md:150-168` |
| 6 | Tiny-message latency / size | **MIXED**: size WIN 1/16/64 B; decode latency WIN (zstd wins 0 sizes); encode latency LOSS at 64 B on the current core (12,435 µs vs 7,765 µs) | `BENCH.md:296-300`, `BENCH.md:240-271` |
| 7 | Determinism | **MIXED**: empirical WIN/tie (0 mismatches in 2,240 cross-build groups and 30/30 corpus×profile groups); formal LOSS (zstd guarantees portable format; Echo relies on implementation-defined shifts and CLI `libm`) | `swarm/s23/RESULTS.md:15-17,37-38`; `research/portability/RESULTS.md:385-416,372-379` |
| 8 | Loss / reorder behaviour | **MIXED**: WIN at ≤2% frame loss with periodic SYNC (1.24× correct-bytes-per-sent-byte at 1%), LOSS at ≥3% (0.95× at 3%, 0.79× at 5%); ESP/2 matches zstd on duplicates and reorder | `experiments/loss/RESULTS.md:203-220,224-228` |

### Verdict 1 — size on each corpus (fresh, current core)

Best Echo profile (any of max/fast/auto/numeric/raw) vs best zstd level tested
(-1/-3/-19/-19 --long=27), no dictionary. All bytes include headers.

| Corpus | Best Echo (profile) | Best zstd | Winner |
|---|---:|---:|:---:|
| telemetry.txt | 14,341 (max/auto) | 24,134 | Echo |
| tele2.txt | 52,222 (fast) | 75,792 | Echo |
| logs.txt | 103,649 (fast) | 129,057 | Echo |
| json.txt | 30,910 (max/auto) | 50,896 | Echo |
| csv.txt | 206,419 (max/auto) | 271,152 | Echo |
| text.txt | 43,390 (fast) | 44,173 | Echo |
| source.txt | 56,221 (fast) | 56,129 (`-19 --long=27`) | **zstd** by 92 B (0.16%) |
| english.txt | 66,111 (fast) | 66,305 | Echo |
| binary.bin | 124,350 (max/auto) | 128,174 | Echo |
| random.bin | 200,008 (raw/auto) | 200,019 | Echo by 11 B (max loses: 201,429) |
| numeric.bin | 100,224 (max/auto) | 162,713 | Echo |
| bitstream.bin | 156,932 (fast) | 223,943 | Echo |
| segments.bin | 348,895 (fast) | 317,720 | **zstd** by 31,175 B (9.8%; 35,908 B with 1 KiB dict, `BENCH.md:288`) |
| walk16.bin | 25,021 (numeric/auto) | 54,059 | Echo (2.16×) |
| num_multisensor.bin | 25,051 (numeric/auto) | 115,353 | Echo (4.60×) |
| num_sine_noise.bin | 208,716 (max/auto) | 303,211 | Echo |
| num_staircase.bin | 9,430 (max) | 12,142 | Echo |
| num_walk_pm1.bin | 25,021 (numeric/auto) | 53,562 | Echo |
| num_walk_pm2.bin | 62,530 (numeric/auto) | 103,850 | Echo |

Evidence: `s50/verify/sizes.log:1-19`. Cross-check of the first ten rows by
another agent with the same binary: `swarm/s21/echo_tp.log:1-10` (e.g.
`binary.bin: enc=124350 ok=1`), and `swarm/s24/RESULTS.md:10-21` (same best
Echo/zstd sizes; its "best Echo" agrees everywhere except where a later agent
found the 56,221 B text profile).

**Verdict 1 is a WIN overall, not a universal win.** Two honest caveats:
* `source.txt` is effectively at its entropy floor: 56,221 B = 1.032× floor
  (`swarm/s24/RESULTS.md:18,112`), so no large win is available there.
* `segments.bin` is 4,167 independent 96-byte blocks with a tiny per-block
  alphabet; Echo's absolute-byte contexts cannot exploit that
  (`experiments/niche/RESULTS.md:43-52`).

### Verdict 2 — encode speed

* Universal CLI-level measurement (frozen binary, both codecs charged process
  startup + I/O): zstd's fastest entry beats the fastest *compressing* Echo
  profile on **18/19** corpora, median 12.3×, range 1.0–79.8×
  (`BENCH.md:284`). Examples from that line: tele2.txt 7.26 MB/s (zstd -1) vs
  0.091 MB/s (echo:lite), 80×.
* The speed experiment reached 0.29 MB/s on five corpora (1.98× faster than
  its own baseline) and states plainly "the speed goal was not reached"
  (`experiments/speed/RESULTS.md:3-7`); the range coder alone caps at 2.12 MB/s
  and random table access caps the workload at ~1.41 MB/s
  (`experiments/speed/RESULTS.md:104-115`).
* NEON analysis: full Echo encode 0.15–0.19 MB/s; even with a free predictor,
  its binary range coder is 2.2–8.4 MB/s; "Echo-style arithmetic coding cannot
  reach 15 MB/s on this CPU" (`experiments/neon/RESULTS.md:143-148`).
* In-process libzstd is faster still: 94.75 MB/s encode on telemetry with
  level 1 (`experiments/fastbyte/RESULTS.md:16-19`), 122 MB/s
  (`experiments/fastlz/RESULTS.md:35-43`). Echo's fastest compressing profile
  on telemetry in the CLI harness is 0.287 MB/s (`BENCH.md:54`).
* Exceptions that are *not* compression: `raw` is a memcpy (10–52 MB/s,
  `BENCH.md:54-72`); the niche `tiny_auto` patch is faster than zstd at 64 B
  but is not in the core (`experiments/niche/RESULTS.md:154-183`).

### Verdict 3 — decode speed

* zstd's fastest decoder beats the fastest compressing Echo decoder on
  **19/19** corpora, median 6.2×, range 1.3–154.9× (`BENCH.md:286`).
* A hard, measured ceiling: an empty range coder with no model at all decodes
  8,000,000 bits at **7.871 MB/s**, while zstd's *slowest* decoder in the
  universal harness is 8.881 MB/s; a zero-model Echo build manages only
  0.38–0.50 MB/s (`experiments/niche/RESULTS.md:129-146`). The verdict there
  is "UNCLOSABLE at profile level — would need a new byte-symbol coder"
  (`experiments/niche/RESULTS.md:32`).

### Verdict 4 — model bytes

* Echo transmits zero model/dictionary bytes by design (`SPEC.md:41-43`); the
  universal harness confirms Echo 0 and zstd 1–16 KiB whenever a trained
  dictionary is used (`BENCH.md:309-310`, training costs in `BENCH.md:174-232`).
* Dictionaries actually paid off in 5 trained configurations and training cost
  0.1–1.5 s per corpus; Echo has no training step (`BENCH.md:302`).
* Caveat: zstd with no dictionary also sends zero model bytes; Echo's win here
  is that it needs no training/shipping step and still compresses across
  messages, not that zstd is always forced to send a dictionary.

### Verdict 5 — peak RSS

* Corrected, uncontaminated per-process measurement: zstd -1 uses less RSS than
  Echo's general profiles (max/fast/lite/auto) on **11/19** corpora, e.g.
  english.txt 2,664 KiB vs 20,832 KiB (7.8×), binary.bin 3,332 vs 21,460
  (`BENCH.md:294` and table `BENCH.md:150-168`).
* Among genuinely compressing configurations zstd wins 1/19, because Echo's
  `numeric` mode is lean (2,336–5,292 KiB) (`BENCH.md:292`, table
  `BENCH.md:150-168`).
* Echo's *leanest* entry (`raw`, a memcpy) beats zstd -1 on all corpora
  (`BENCH.md:290`), but that is not compression.
* The same conclusion was reproduced independently with a smaller table set:
  general `max` 7,136–10,720 KiB vs zstd -1 2,820–5,320 KiB; a lean-table+lite
  build wins on RSS but costs +9–28% size (`experiments/niche/RESULTS.md:185-219`).
  The earlier opposite claim was explicitly retracted as contaminated
  (`SPEC.md:426-431`).

### Verdict 6 — tiny messages

* Encoded size: Echo wins at 1, 16 and 64 B (9/14, 24/29, 72/77 bytes;
  `BENCH.md:240-271`, summary `BENCH.md:300`).
* Decode latency (median of 1,000 CLI calls): Echo wins at all three sizes
  (`BENCH.md:240-271`, summary `BENCH.md:298: "zstd wins on 0 sizes"`). This is
  dominated by process spawn (floor 2,837.9 µs, `BENCH.md:236`).
* Encode latency: zstd wins at 64 B — 7,765.1 µs vs echo:auto 12,435.4 µs
  (`BENCH.md:296`, row `BENCH.md:267`). At 1 B and 16 B Echo's best entry is
  faster (`BENCH.md:240-260`).
* The current core's `auto` heuristic runs the predictor on a 64 B
  high-entropy payload before falling back to raw; an offline 13-line `cli.c`
  patch fixes it to 15,276 µs vs zstd -1's 20,457 µs (interleaved measurement)
  but is **not** in the core (`experiments/niche/RESULTS.md:154-183`).
  Batching/framing variants that reduce 1-byte wire bytes by up to 9.86× are
  likewise experiments only (`experiments/tiny/RESULTS.md:67-105`).

### Verdict 7 — determinism

* Empirically Echo is at least as deterministic as zstd on the tested host:
  30/30 corpus×profile groups byte-identical across 8 compiler/flag builds
  (`research/portability/RESULTS.md:71-80`), 330/330 cross-build decodes and
  16/16 ESP/2 session cross-decodes (`research/portability/RESULTS.md:146-190`),
  UBSan/ASan/Valgrind clean (`research/portability/RESULTS.md:285-323`).
  A second audit found 0 cross-process and 0 cross-build failures across 2,240
  successful combinations (`swarm/s23/RESULTS.md:15-17,37-38`).
* Formally Echo is weaker: 7 implementation-defined negative right shifts
  (`research/portability/RESULTS.md:196-215`), `libm` `log2` in the CLI `auto`
  heuristic (`research/portability/RESULTS.md:217-237`), non-thread-safe lazy
  init (`research/portability/RESULTS.md:267-274`), untested big-endian/ILP32
  (`research/portability/RESULTS.md:239-252,276-282`). zstd's determinism and
  CPU/OS-independent format are explicit maintainer guarantees
  (`research/portability/RESULTS.md:327-370`). The audit's own verdict:
  "as deterministic as zstd in practice here, less portable by specification"
  (`research/portability/RESULTS.md:414-416`). Both lack cross-version
  compressed-byte stability (`research/portability/RESULTS.md:411-412`).

### Verdict 8 — loss / reorder behaviour

* Measured on 500 messages of tele2.txt with CTR32C/CRC and periodic SYNC: at
  1% frame loss Echo ESP/1 sync=25 delivers 316,737 B from 72,232 B sent
  (efficiency 4.385) vs zstd's 369,795 B from 104,477 B (3.539) = **1.24× in
  Echo's favour**; at 2% it is 1.10×; from 3% upward zstd wins (0.95× at 3%,
  0.87× at 4%, 0.79× at 5%) (`experiments/loss/RESULTS.md:203-220`). Crossover
  is between 2% and 3% (`experiments/loss/RESULTS.md:225`).
* Clean-link framing: Echo ESP/1 sync=25 72,232 B vs zstd 103,453 B + 1,024 B
  dictionary = 104,477 B, i.e. 1.45× smaller (`experiments/loss/RESULTS.md:224`).
* Duplicates: ESP/2 already ignores `seq < expected` and delivered all 500
  messages at 1/5% duplication, same as zstd
  (`experiments/loss/RESULTS.md:77-78,91-92,116-117`); baseline ESP/1 did not
  (`experiments/loss/RESULTS.md:41-42,55-56,226`). Reorder: ESP/2 sync=25
  delivered 373,835 B at 1% vs zstd 373,835 B
  (`experiments/loss/RESULTS.md:93,118`). ESP/2 SYNC/digest semantics have no
  zstd equivalent (`SPEC.md:225-250,254-283`).
* Cost of loss: a CRC failure consumes model state before detection, so a
  desynchronised decoder must wait for the next SYNC (`SPEC.md:264-265`); an
  in-place "soft reset" was measured slower than `free`+`init`
  (`experiments/loss/RESULTS.md:231-233`).
* CPU: clean-link Echo decode 0.125 MB/s vs zstd 0.651 MB/s in that harness
  (`experiments/loss/RESULTS.md:229`) — Echo's loss advantage is a *bandwidth*
  advantage, not a CPU one.

## Can any pending swarm result change a losing verdict?

I inspected all swarm directories and their most recent artifacts. Agents
still producing files at audit time include s02, s03, s04, s05, s06, s08, s09,
s10, s11, s14, s15, s17, s18, s19, s21, s22, s23, s25, s26, s27, s28, s29,
s30, s31, s32, s33, s35, s36, s37, s39, s40, s41, s42, s43, s44, s45, s46,
s47, s49 (evidence: `s50/verify/recent.txt:1-120`, timestamps 20:19–20:32 UTC
on 2026-11-29). "Pending" below means a result exists but is not in the current
core binary; it cannot change what Echo *currently* does.

| Losing dimension | Could pending work change it? | Specific pending/offline evidence |
|---|---|---|
| Size: `source.txt` | **Yes, plausibly — but only as an offline patch.** A text-oriented model profile already achieves 55,564 B vs zstd 56,141/56,129 (`experiments/niche/RESULTS.md:27-31,89-114`), and s30's oracle lists 56,221 B as best current fast (`swarm/s30/RESULTS.md:49-62`). Entropy floor is 54,500 B (`swarm/s24/RESULTS.md:18`), so little further room. No core change landed. | `experiments/niche/RESULTS.md:89-114`; `swarm/s30/RESULTS.md:49-62`; `swarm/s24/RESULTS.md:18,112` |
| Size: `segments.bin` | **Yes, but only with a wrapper, not with core changes.** A 96-byte alphabet-rank wrapper produced 186,383 B (40.5% below zstd's 313,013 B with dict), byte-exact (`experiments/niche/RESULTS.md:29,43-83`). Without it the core is 348,895 B and loses. Pending general coder work (s19 FastLZ tuner, s42 literal-entropy coder, s37 byte-coder sweep, s05/s06/s14 FastLZ variants, s26 hybrid) could in principle find a rank-free fix, but none has reported a verified result beating 317,720 B on this corpus. | `experiments/niche/RESULTS.md:43-83`; `swarm/s42/NOTES.md:1-3` ("Work in progress"); `swarm/s19/README.md:24-28` (`RESULTS.md` is the deliverable; not present yet) |
| Encode speed | **No, not at comparable compression.** Completed fast-coder sweeps are still much slower than zstd in-process: FastLZ 17.78 MB/s vs zstd 122 MB/s on telemetry (`experiments/fastlz/RESULTS.md:9-17,35-43`); byte coder 20.24 MB/s vs 94.75 MB/s (`experiments/fastbyte/RESULTS.md:16-19`); s02's optimized byte coder 30.08 MB/s (`swarm/s02/RESULTS.md:5-14`); s40's whole-corpus FastLZ frontier tops out at 4.6 MB/s aggregate vs zstd -1's 16.2 MB/s (`swarm/s40/RESULTS.md:138-161`). The 96 MB/s NEON rANS prototype does not compress at all (`experiments/neon/RESULTS.md:103-122,149-157`). Pending s19/s32/s14/s26/s37/s05/s06/s41/s45 might improve individual cells, but none has demonstrated a size-preserving win over zstd -1, and the predictor's memory-latency ceiling is measured (`experiments/speed/RESULTS.md:104-123`). | `experiments/fastlz/RESULTS.md:9-17`; `experiments/fastbyte/RESULTS.md:16-19`; `swarm/s02/RESULTS.md:5-14`; `swarm/s40/RESULTS.md:138-161`; `experiments/neon/RESULTS.md:143-157` |
| Decode speed | **No.** The measured empty-coder ceiling (7.871 MB/s) is below zstd's slowest decoder (8.881 MB/s) (`experiments/niche/RESULTS.md:129-146`). Pending parallel decoders (s18 `fb_par.c`, s45 `bench_decode.c`, s05 `bench_dec.c`) may improve their own coder, but nothing measured changes the fact that every real Echo profile is 20–100× slower. | `experiments/niche/RESULTS.md:32,129-146`; `BENCH.md:286` |
| RSS (compressing profiles) | **No free win.** `leanlite` beats zstd -1 on RSS but gives up 9–28% size (`experiments/niche/RESULTS.md:203-217`); the memory experiment's best variant still needs 7.62 MiB fixed footprint (`experiments/memory/RESULTS.md:3-7`). No pending result removes ~8 MiB of tables while keeping ratio. s22's RSS harness is a measurement tool, not a fix. | `experiments/niche/RESULTS.md:185-219`; `experiments/memory/RESULTS.md:3-7,33-50`; `swarm/s22/` (`bench.py`, `rsswrap.c`) |
| Tiny encode latency (64 B) | **Yes — an offline fix already exists.** `experiments/niche/RESULTS.md:154-183` measures 15,276 µs vs zstd 20,457 µs with a +13-line `cli.c` change; it is not applied to core. Pending s49 header work (`swarm/s49/vhdr_selftest.c`), s21 `latency.c`, and s30's classifier also target this area, but none is integrated. As of now the current core loses. | `BENCH.md:296`; `experiments/niche/RESULTS.md:154-183`; `s50/verify/recent.txt:21,30` |
| Formal determinism / portability | **No pending result changes it.** `research/portability/RESULTS.md:422-449` lists four concrete fixes, explicitly "NOT applied — core files untouched", including `portable_shift.h` and an integer `log2`. s47 is running an O0/Ofast source audit (`swarm/s47/audit.py`) and s23 already confirmed empirical determinism; neither adds a portability guarantee. | `research/portability/RESULTS.md:422-449`; `swarm/s23/RESULTS.md:15-17`; `s50/verify/recent.txt:3` |
| Loss behaviour at ≥3% loss | **No measured pending result flips the crossover.** The 2–3% crossover is a consequence of the stateful reset cost, not a tuning parameter; SYNC interval only trades clean-link bytes for resync delay (`experiments/loss/RESULTS.md:121-130,225`). FEC improves 5% drop delivery but costs parity bytes and does not beat zstd's efficiency at that rate (`experiments/loss/RESULTS.md:160-195`). Pending s49 header work is unrelated. Echo's wins at ≤2% and on duplicates/reorder (ESP/2) stand. | `experiments/loss/RESULTS.md:121-130,160-195,203-225` |

## Bottom line (honest)

* Echo currently **beats zstd on compressed size on 17 of 19 corpora**, on
  **model bytes**, on **tiny-message wire size and tiny decode latency**, and
  on **low-loss framed transport** (≤2% frame loss with periodic SYNC) and
  duplicate/reorder handling in ESP/2.
* Echo currently **does not beat zstd on encode speed, decode speed, peak RSS
  of compressing profiles, 64-byte encode latency, or formal portability
  guarantees**; it also loses on exactly two corpora (`source.txt` narrowly,
  `segments.bin` clearly) and at ≥3% frame loss.
* Empirical determinism is a tie (both deterministic on tested platforms);
  zstd wins the stronger *specification* claim.
* Several offline/pending results could flip individual losses (notably the
  `segments.bin` rank wrapper, the `source.txt` text profile and the 64 B
  `auto` fix), but none of them is in the current core, so they do not change
  the "currently" verdicts above.

## Reproduction

```sh
cd /home/timmy/echo/swarm/s50/verify
# sources copied from /home/timmy/echo; sha256 comparison in core_now.sha
make && sha256sum echo && python3 sizes.py
python3 -c "import json;d=json.load(open('work/sizes.json'));\
print([(r['name'],r['echo'],r['zstd']) for r in d['rows']])"
```
