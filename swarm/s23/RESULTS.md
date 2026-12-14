# Echo determinism audit — results (Agent 23)

## Scope

- Builds: O0, O2, O3, Ofast (only `-O` level varied; all other flags identical)
- Profiles: max, fast, lite, numeric, raw, auto, byte, lz, lzs, autofast, plz
- Inputs: 53 (19 corpora + 34 deterministic fuzz inputs)
- Processes per combination: 2 (independent OS processes, sequential)
- Combinations: 2332 = 4 builds x 11 profiles x 53 inputs
- Encoder invocations: 4664
- Cross-process comparisons: 2332
- Cross-build equivalence groups: 583 = 11 profiles x 53 inputs (8 hashes each)
- Comparison primitive: SHA-256 of the complete encoded file (header + payload)

## Verdict

**PASS — no nondeterminism found.** All 2240 combinations that produced an encoded stream were byte-identical across all 4 builds and both processes. The 23 remaining combinations failed to encode in *all eight* runs identically (tiny-input rejections), so they are deterministic failures rather than nondeterminism; see below.

## Exact counts

| Metric | Count |
|---|---:|
| Input files | 53 |
| &nbsp;&nbsp;corpora | 19 |
| &nbsp;&nbsp;fuzz (empty, 1B, odd lengths, structured) | 34 |
| Profiles | 11 |
| Builds | 4 |
| Processes per combo | 2 |
| (build,profile,input) combinations | 2332 |
| Encoder invocations | 4664 |
| &nbsp;&nbsp;produced a stream (rc=0) | 4480 |
| &nbsp;&nbsp;rejected tiny input (rc!=0) | 184 |
| Successful (build,profile,input) combos | 2240 |
| Cross-process equality checks (successful combos) | 2240 |
| Cross-build equality groups with output | 560 |
| Groups where all 8 runs rejected the input | 23 |
| Cross-process failures (mismatched streams) | 0 |
| Cross-build failures (mismatched streams) | 0 |
| Decode round-trip checks | 0 |
| Decode failures | 0 |
| Audit wall time (s) | 2254.9 |

### Failures by profile

| Profile | Inputs | Cross-build failures | Cross-process failures |
|---|---:|---:|---:|
| max | 53 | 0 | 0 |
| fast | 53 | 0 | 0 |
| lite | 53 | 0 | 0 |
| numeric | 53 | 0 | 0 |
| raw | 53 | 0 | 0 |
| auto | 53 | 0 | 0 |
| byte | 53 | 0 | 0 |
| lz | 53 | 0 | 0 |
| lzs | 53 | 0 | 0 |
| autofast | 53 | 0 | 0 |
| plz | 53 | 0 | 0 |

## Deterministic encoder rejections on tiny inputs (not nondeterminism)

184 of 4664 invocations returned rc!=0. Every one of these failed identically in all 4 builds and both processes, so no output existed to compare; they are an input-size limitation, not nondeterminism. Breakdown by profile:

| Profile | Failed invocations | (profile,input) pairs | Inputs rejected |
|---|---:|---:|---|
| byte | 8 | 1 | fuzz_empty.bin |
| lz | 48 | 6 | fuzz_1B.bin, fuzz_empty.bin, fuzz_rand_odd3.bin, fuzz_rand_odd5.bin, fuzz_rand_odd7.bin, fuzz_rand_odd9.bin |
| lzs | 48 | 6 | fuzz_1B.bin, fuzz_empty.bin, fuzz_rand_odd3.bin, fuzz_rand_odd5.bin, fuzz_rand_odd7.bin, fuzz_rand_odd9.bin |
| plz | 80 | 10 | fuzz_1B.bin, fuzz_empty.bin, fuzz_rand_odd15.bin, fuzz_rand_odd17.bin, fuzz_rand_odd3.bin, fuzz_rand_odd31.bin, fuzz_rand_odd33.bin, fuzz_rand_odd5.bin, fuzz_rand_odd7.bin, fuzz_rand_odd9.bin |

Distinct rejection messages:

- 8 x `byte encode failed`
- 48 x `lz encode failed: header space`
- 48 x `lz size encode failed`
- 80 x `plz encode failed`

### Cross-process failures by build

| Build | Combinations | Failures |
|---|---:|---:|
| O0 | 583 | 0 |
| O2 | 583 | 0 |
| O3 | 583 | 0 |
| Ofast | 583 | 0 |

## Method notes

- Sources were copied verbatim from `/home/timmy/echo` into `src/`; core was never edited.
- Four binaries were built from the identical source tree with flags `-std=c11 -march=native -funroll-loops -flto -Wall -Wextra` plus exactly one of `-O0`, `-O2`, `-O3`, `-Ofast`.
- `plz` was exercised through the `encplz` command with a fixed thread count of 4.
- Encoded files include the 8-byte Echo header (profile/lanes/length), so profile-selection differences are captured too.
- Every encoder ran in a fresh `subprocess` (two per combination), so heap layout, ASLR and thread scheduling are independent between runs.
- `-Ofast` was included specifically to exercise `-ffast-math`. The only floating-point decision in the encoder is `auto`'s numeric-stream score (`small / total` vs `0.9`); a replica scan of all 53 inputs found no score on the 0.9 boundary, so no input could flip between builds there.
- Decode round-trip verification was disabled for this run (it would double wall time); the audited property is byte-exact equality of encoded streams.
- The 8-byte header is part of the hashed bytes, so any difference in auto-selected profile or lane count would be detected.

