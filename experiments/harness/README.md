# Harness files

- `bench_universal.py` — the complete measurement script. Runs every corpus
  against every Echo profile and zstd -1/-3/-19/-19 --long=27, plus zstd with
  best-of trained dictionaries (dictionary bytes counted). Measures compressed
  size with all overhead, encode/decode wall time and throughput (median of 3),
  per-process peak RSS via `os.wait4`, and 1000-iteration tiny-message latency
  for 1/16/64-byte inputs. Verifies every decode byte-exactly.
- `results.json` — full raw measurements (all repetitions, RSS samples,
  dictionary training times, tiny-message samples).
- `BENCH.md` — generated report: size/time/throughput/RSS/dictionary/tiny
  tables plus the explicit list of dimensions where zstd still wins.
- `run.log` — stdout of the full run.
- `results_partial.json` — checkpoint; an interrupted run resumes from it
  (a different binary hash, rep count or tiny-iteration count forces a restart).
- `snapshot/` — frozen copy of the binary and corpora taken at startup, so a
  concurrent rebuild of `/home/timmy/echo/echo` cannot invalidate a long run.
- `rsswrap.c` / `rsswrap` — ~1 MB exec launcher used to measure each codec's own
  peak RSS without inheriting the Python parent's pages.
- `.work/` — temporary compressed files and dictionary samples.

Re-measure only peak RSS (fast, no size/time work repeated):

```sh
python3 bench_universal.py --rss-only
```

Reproduce:

```sh
cd /home/timmy/echo/experiments/harness
python3 bench_universal.py            # full run (~30-45 min on this Pi)
python3 bench_universal.py --quick    # smoke test (2 corpora, 1 rep, 10 iters)
```

Regenerate the report from existing measurements without re-running anything:

```sh
python3 -c "import json,importlib.util; s=importlib.util.spec_from_file_location('b','bench_universal.py'); m=importlib.util.module_from_spec(s); s.loader.exec_module(m); print(m.write_report(json.load(open('results.json'))))"
```

No file outside this directory is modified by the harness.
