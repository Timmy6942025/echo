#!/usr/bin/env python3
"""Run the full per-block hybrid matrix and record exact measurements.

Everything is self-contained in experiments/hybrid/. Core sources are read
only; no file outside this directory is written.
"""
import json
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
BIN = os.path.join(HERE, "hybrid")
OUT = os.path.join(HERE, "results.jsonl")
CLASS = os.path.join(HERE, "classes.txt")

REQUIRED = ["tele2.txt", "telemetry.txt", "json.txt", "text.txt",
            "binary.bin", "random.bin"]
EXTRA = ["walk16.bin", "num_multisensor.bin", "num_staircase.bin",
         "num_walk_pm1.bin"]
BLOCKS = [4096, 8192, 16384, 32768, 65536]
STRATEGIES = ["strict", "budget", "oracle"]
REPS = 3


def run():
    with open(CLASS, "w") as cf:
        for name in REQUIRED + EXTRA:
            for bs in BLOCKS:
                r = subprocess.run([BIN, "classify", os.path.join(ROOT, name),
                                    str(bs)], capture_output=True, text=True)
                line = r.stdout.strip()
                cf.write(line + "\n")
                print(line, flush=True)
    t_start = time.monotonic()
    with open(OUT, "w") as f:
        for strategy in STRATEGIES:
            for bs in BLOCKS:
                for name in REQUIRED + EXTRA:
                    cmd = [BIN, "run", strategy, os.path.join(ROOT, name),
                           str(bs), str(REPS)]
                    t0 = time.monotonic()
                    p = subprocess.run(cmd, capture_output=True, text=True)
                    dt = time.monotonic() - t0
                    if p.returncode != 0:
                        print("FAILED", cmd, p.stderr, file=sys.stderr)
                        continue
                    for line in p.stdout.strip().splitlines():
                        obj = json.loads(line)
                        obj["wall_s"] = round(dt, 3)
                        f.write(json.dumps(obj) + "\n")
                    f.flush()
                    obj = json.loads(p.stdout.strip().splitlines()[-1])
                    ratio = obj["echo_size"] / obj["zstd_size"]
                    sp = obj["zstd_total_s"] / obj["echo_total_s"]
                    print(f"{strategy:7s} {bs:6d} {name:22s} "
                          f"size={obj['echo_size']:8d}/{obj['zstd_size']:8d} "
                          f"({ratio:.3f}) speed={sp:.2f}x wall={dt:.1f}s",
                          flush=True)
    print(f"TOTAL WALL {time.monotonic()-t_start:.1f}s", flush=True)


if __name__ == "__main__":
    run()
