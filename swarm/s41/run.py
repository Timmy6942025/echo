#!/usr/bin/env python3
"""Agent 41: measure zstd -1 baselines and run the FastLZ hash sweep.

Writes zstd.tsv and raw.tsv in this directory; report.py turns those into
RESULTS.md.  Re-running `python3 run.py` repeats every measurement.
"""
import os
import subprocess
import sys

CORE = "/home/timmy/echo"
HERE = os.path.dirname(os.path.abspath(__file__))

# Canonical 10 corpora from bench_all.py, then the 9 additional corpora used
# by experiments/harness/bench_universal.py.
STANDARD = [
    "telemetry.txt", "tele2.txt", "logs.txt", "json.txt", "csv.txt",
    "text.txt", "source.txt", "english.txt", "binary.bin", "random.bin",
]
EXTRA = [
    "numeric.bin", "bitstream.bin", "segments.bin", "walk16.bin",
    "num_multisensor.bin", "num_sine_noise.bin", "num_staircase.bin",
    "num_walk_pm1.bin", "num_walk_pm2.bin",
]
ALL = STANDARD + EXTRA

ITERS = int(os.environ.get("ITERS", "3"))
REPS = int(os.environ.get("REPS", "5"))


def main():
    present = [n for n in ALL if os.path.isfile(os.path.join(CORE, n))]
    missing = [n for n in ALL if n not in present]
    if missing:
        print("missing corpora: " + ", ".join(missing), file=sys.stderr)

    # zstd -1 baseline: exact frame size, deterministic, one run per file.
    zrows = []
    for name in present:
        path = os.path.join(CORE, name)
        out = subprocess.run(["zstd", "-q", "-1", "-f", "-c", path],
                             stdout=subprocess.PIPE, check=True).stdout
        zrows.append((name, os.path.getsize(path), len(out)))
        print("zstd -1 %-22s %9d -> %9d" % (name, os.path.getsize(path), len(out)))
    with open(os.path.join(HERE, "zstd.tsv"), "w") as f:
        f.write("# corpus\traw\tzstd1\n")
        for r in zrows:
            f.write("%s\t%d\t%d\n" % r)

    # The C harness sweeps all 18 configurations over all present corpora.
    cmd = [os.path.join(HERE, "bench"), str(ITERS), str(REPS)] + \
          [os.path.join(CORE, n) for n in present]
    print("running: " + " ".join(cmd), flush=True)
    with open(os.path.join(HERE, "raw.tsv"), "w") as f:
        subprocess.run(cmd, stdout=f, check=True, cwd=HERE)
    print("done: ITERS=%d REPS=%d corpora=%d" % (ITERS, REPS, len(present)))


if __name__ == "__main__":
    main()
