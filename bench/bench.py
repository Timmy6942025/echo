#!/usr/bin/env python3
"""Benchmark Echo against zstd/xz on several corpora."""
import os
import subprocess
import sys
import time

DATASETS = ["tests/data/telemetry.txt", "tests/data/source.txt",
            "tests/data/english.txt", "tests/data/binary.bin",
            "tests/data/random.bin"]
CODECS = [
    ("echo", ["./echo", "enc", "{in}", "{out}"]),
    ("zstd-19", ["zstd", "-q", "-19", "-c", "{in}"]),
    ("xz-9", ["xz", "-9", "-c", "{in}"]),
]


def run(name, cmd, infile, outfile):
    t0 = time.time()
    with open(outfile, "wb") as f:
        subprocess.run(cmd, stdout=f, check=True, stderr=subprocess.DEVNULL)
    return os.path.getsize(outfile), time.time() - t0


def main():
    print(f"{'dataset':14} {'raw':>9} " + " ".join(f"{n:>12}" for n, _ in CODECS))
    for ds in DATASETS:
        if not os.path.exists(ds):
            continue
        raw = os.path.getsize(ds)
        row = [f"{raw:>9}"]
        for name, cmd in CODECS:
            out = f"/tmp/bench_{name}.out"
            c = [x.replace("{in}", ds).replace("{out}", out) for x in cmd]
            if name == "echo":
                subprocess.run(c, check=True, stderr=subprocess.DEVNULL)
                size = os.path.getsize(out)
                dt = 0
            else:
                size, dt = run(name, c, ds, out)
            row.append(f"{size:>9} ({size/raw:.3f})")
        print(f"{ds:14} " + " ".join(row))


if __name__ == "__main__":
    main()
