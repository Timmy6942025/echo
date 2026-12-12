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

Properties: encode/decode roundtrips across 14 profiles, ESP/2 session
roundtrips across message size/sync/FEC modes, ESP/2 frame-loss recovery
against an independent SYNC-reset model, FEC single-loss repair,
predictor reset/reuse (sync 1 vs 0, stream reuse, resync after
loss/truncation), boundary sizes 0..4097, mutated-stream and
mutated-session no-crash, encode determinism, and parallel container
roundtrip/determinism.
