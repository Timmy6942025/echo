# Echo stress / property-test results

Date: 2026-11-28. Platform: aarch64 (ARM64), gcc `-O3 -march=native -std=c11`.
All runs used the CLI binary and sources listed under “Versions tested” below.

## Harness files

| File | Purpose |
| --- | --- |
| `longtest.c` | 12 MB one-shot round trip; 72 MB rollover; 300 init/free cycles; direct ESP/1 API status checks |
| `stress.py` | 152 CLI-level property cases (round trip + deterministic re-encode) |
| `stream_fuzz.py` | 45 framed-stream cases (sizes, profiles, sync, loss, corruption, truncation, seq wrap) |

Build commands used:

```
cc -O3 -march=native -std=c11 -Wall -Wextra -o longtest2 longtest.c echo.c proto.c -lm
python3 stress.py
python3 stream_fuzz.py
```

Individual longtest modes: `--one`, `--rollfast`, `--rollfull` (slow), `--life`, `--proto`.

## Results summary

| Suite / test | Result | Counts / measurements |
| --- | --- | --- |
| `longtest --one` | PASS | 12,582,912 bytes; encode 84.18 s, decode 83.58 s; 5,616,047 compressed bytes (ratio 0.44632); byte-exact |
| `longtest --rollfast` | PASS | 72 MB through one long-lived predictor pair; rollover at ~65 MB, `hist_len` 67,108,864 → 34,603,008; 1 rollover; 302.8 s total |
| `longtest --life` | PASS | 300 init/free cycles; RSS 1,828 KB → 1,864 KB (+36 KB) |
| `longtest --proto` | PASS | clean robust stream OK; dropped frame → `ECHO_ERR_DESYNC` at frames 5–7, recovery at SYNC frame 8, exact tail; flipped payload bit → `ECHO_ERR_CRC` then DESYNC until next SYNC |
| `stress.py` (final) | PASS | **152 passed, 0 failed**; 3,293,558 bytes; 53.6 s |
| `stream_fuzz.py` (final) | PASS | **45 passed, 0 failed** |

### `stress.py` detail

- Categories: edge 1, small (sizes 1–100) 100, pattern 6, entropy 1, mixed 1, large 2 (1 MiB structured + 1 MiB high-entropy), randomized 36, runtime-profile 5 (`max`, `fast`, `lite`, `1`, `2`).
- Every case asserts (a) `enc` → `dec` is byte-exact and (b) re-encoding the same input produces byte-identical compressed output.
- An earlier run before profile cases was 147 passed / 0 failed (3,211,638 bytes, 61.1 s); the final run supersedes it.

### `stream_fuzz.py` detail

- 30 cases: frame sizes 1, 7, 64, 512, 65,536 bytes × compact, robust (no sync), and robust with `sync` 1 / 7 / 50 / 0. All 30 round-tripped byte-exactly with the expected frame count.
- 1 parse check + 6 frame-loss scenarios (robust, sync interval 7): dropped non-SYNC frame 10, frames 10+11, SYNC frame 14, frames 9+14+15, last frame, first frame. Decoder reported 0–9 bad (DESYNC) frames exactly where expected and the post-SYNC tail was byte-exact in every case.
- 80 random single-bit flips inside compressed payloads (40 with no sync, 40 with `sync 7`): 3 clean decodes, 77 CRC/DESYNC outcomes, 0 crashes, 0 unexpected outputs.
- 127 truncation cut points (including every 1/60th of the stream plus 60 random cuts, plus 0/1/2/3/4/5/last byte): 0 crashes; output always a byte-exact prefix of the original.
- 2 empty-stream cases (compact/robust): one empty frame, empty decode, 0 bad frames.
- 60 header / length-varint / CRC-trailer bit flips: 0 crashes, no output longer than the input.
- 2 sequence-wrap cases: 65,540 one-byte frames (seq crosses `0xffff → 0`) with `sync 0` and `sync 1000`; 65,540 frames decoded, 0 bad, byte-exact (1.2 s / 5.3 s).

## Bugs found

**No bug in `echo.c`, `proto.c`, `cli.c` or the protocol was found by these harnesses.**

Harness-side issues found and fixed (not product bugs):

1. The first C-level drop-recovery test expected 8 messages after recovery instead of 16; statuses were already correct. Fixed the expectation; test then passed.
2. Concurrent rebuilds by other agents briefly removed/replaced `./echo`, producing transient `FileNotFoundError`/`PermissionError`. Both Python harnesses now retry the exec for up to 10 s rather than misreporting a protocol failure.
3. The original fully-coded 72 MB rollover test was too slow for this session (see below); a faster predictor-driven rollover test was added and completed.

## Tests not fully completed / limitations

- **Fully arithmetic-coded 72 MB rollover**: not completed. Two attempts were interrupted by harness server restarts; the best partial run reached 50,331,648 / 75,497,472 bytes in 666.8 s with **zero block mismatches**, but stopped before the 64 MB boundary. The completed `--rollfast` test did cross the boundary (63 MB streamed through `echo_predictor_push_byte` on both endpoints, then 9 MB coded through `echo_encode`/`echo_decode`, rollover observed at ~65 MB), so the rollover itself **was** exercised and verified; what was not completed is a rollover where all 72 MB were arithmetic-coded.
- Repeated server restarts also cancelled the first one-shot and rollover background runs; the one-shot test was re-run to completion against the final source version.
- Long inputs above 12 MB in a single `echo_encode`/`echo_decode` call were not tested (speed is ~0.15 MB/s).
- The new ESP/2 multi-stream commands `senc2`/`sdec2` added by another agent during this work were out of scope and were not stress-tested here.
- A 16-bit sequence gap of exactly 65,536 frames is inherently undetectable from `seq` alone; this theoretical limitation was noted but not exercised (would require ~65,536 dropped frames).
- Memory checking used `/proc/self/statm` RSS deltas over 300 init/free cycles; ASan/Valgrind were not run.

## Versions tested

Final CLI-driven suites ran with an unchanged `./echo` binary (md5 `8ac1efac8021df9ff02859bc5e1d2280`). Source md5s at final measurement:

```
8cc482e60107d56c1759d105b612b5f1  echo.c
afa060dbdd68209da5803031cf725185  proto.c
a4199d89f9671e5ec7c40af723e108f7  echo.h
a39b0c12d88aa0ede4789125aa6ddc83  proto.h
3a2079b33c34102dfd9abc25d65bc7bc  cli.c
f07e0dbf1e7bc70e350d48689bf6806a  tables.h
```

Earlier source versions were in use during some interrupted/partial runs; only the final, complete results above should be treated as the verified baseline.

## Final re-validation (2026-11-28, after audit fixes and session layer)

The two CLI-driven suites were re-run against the final, fully integrated
binary (including all audit fixes, runtime profiles and ESP/2 CLI commands):

```
python3 stress.py        -> passed: 152  failed: 0  total bytes: 3293558
python3 stream_fuzz.py   -> passed: 45   failed: 0
```

Final source hashes at re-validation:

```
8cc482e60107d56c1759d105b612b5f1  echo.c
a4199d89f9671e5ec7c40af723e108f7  echo.h
afa060dbdd68209da5803031cf725185  proto.c
a39b0c12d88aa0ede4789125aa6ddc83  proto.h
3a2079b33c34102dfd9abc25d65bc7bc  cli.c
0bba15f0fec93e6c265753877041c7e9  session.c
5ec42fecaa5a7d0fec79e27f1f1aea4c  session.h
f07e0dbf1e7bc70e350d48689bf6806a  tables.h
```
