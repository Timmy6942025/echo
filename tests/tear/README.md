# Tear property tests

Black-box property tests for the `echo` CLI, written with
[Tear](https://github.com/anomalyco/tear) (`@anomaly/tear/pbt`).

They found three real bug classes: empty input failing on the
`byte`/`o5` profiles, an abort on a corrupted container header, and a
segfault from a truncated payload / uninitialized AUTOFAST predictor.
See ../docs/SPEC.md for the fixes.

```sh
cd tests/tear
npm install        # or bun install
bun test --timeout 60000   # 100 cases per property
PBT_PROFILE=nightly bun test --timeout 60000   # 1,000 cases per property
ECHO_BIN=/path/to/echo bun test --timeout 60000   # test another build
```

Properties (`echo.prop.test.ts`): encode/decode roundtrips across 14
profiles, ESP/2 session roundtrips across message size/sync/FEC modes,
ESP/2 frame-loss recovery against an independent SYNC-reset model, FEC
single-loss repair, predictor reset/reuse (sync 1 vs 0, stream reuse,
resync after loss/truncation), boundary sizes 0..4097, mutated-stream and
mutated-session no-crash, encode determinism, and parallel container
roundtrip/determinism.

Infrastructure properties (`infra.prop.test.ts`): PTB1 block independence
at real split sizes (512 KiB..1 MiB, 1..4 threads; every block decoded
from a synthetic single-block container), structured ESP/2 frame
corruption across v2/v3/v4 headers and digest/FEC modes, a stateful ESP/2
session model compared byte-for-byte with `sdec2` across scripted drops,
duplicates, reorders, digest corruption, sequence jumps, SYNC toggles and
truncation, FEC single/double-loss repair, and roundtrip plus
corrupted-stream no-crash coverage for every shipped codec (35 profiles,
including elza/ppmv2/nci/bin/long/zf4/zfca/bcj).

Heavy process-spawning properties cap their default run count with
`.withOptions({ maxRuns: ... })` so they stay inside Tear's 30 s
generation budget on the shared Pi; `PBT_MAX_RUNS=1000` or
`PBT_PROFILE=nightly` still runs the full count.
