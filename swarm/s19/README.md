# Agent 19 — FastLZ parameter tuner

Everything here is self-contained in this directory; `/home/timmy/echo` (core)
is only read, never modified. `fastlz.c` / `fastlz.h` are a timestamped
snapshot of the core codec taken at the start of this task.

- `tune.c` — exhaustive staged parameter search for one corpus.
  Stage 1: 6,144-config full factorial over seven parse parameters.
  Stage 2: full entropy/maxMatch cross product on the 24 best parses.
  Stage 3: full-domain sweeps of all eleven parameters to a fixed point.
  Stage 4: full pairwise sweeps of the seven parse parameters.
  Every config is compressed, decoded, and compared byte-for-byte; only
  configs with a byte-exact round trip and ≥10 MB/s CPU-time encode can win.
  zstd -1/-19 sizes and speeds are measured in the same process via libzstd.
- `verify.c` — independent disk-level round-trip check of each winning blob.
- `run.sh` — builds both tools, tunes the ten standard corpora (two workers
  at a time), verifies all winners, and calls `report.py`.
- `report.py` — writes `RESULTS.md` from `results/*.txt`.
- `results/*.txt` — per-corpus winner, config, evaluation counts, zstd numbers.
- `out/*.flz` — winning compressed streams.
- `logs/` — per-corpus tuner logs and orchestrator log.

Run everything:

```sh
bash /home/timmy/echo/swarm/s19/run.sh
```

`RESULTS.md` is the deliverable table.
