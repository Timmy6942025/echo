#!/usr/bin/env python3
"""bench.py BINARY [REPS] [PROFILE] — size/time/round-trip on the 5 corpora.

Usage:
  python3 bench.py ./echo_base 3 max
  python3 bench.py ./echo_fast 3 max

Prints one line per file: name, encoded bytes (incl. 8-byte header), best
encode time in seconds, MB/s, and whether enc->dec->cmp succeeded.
"""
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
FILES = ["telemetry.txt", "tele2.txt", "text.txt", "source.txt", "binary.bin"]


def run(binary, f, profile, tmp):
    enc_path = tmp / (f + ".echo")
    dec_path = tmp / (f + ".out")
    times = []
    size = None
    for _ in range(3):
        proc = subprocess.run([str(binary), "enc", str(HERE / f), str(enc_path), profile],
                              capture_output=True, text=True)
        if proc.returncode:
            raise RuntimeError(f"enc failed: {proc.stderr}")
        m = re.search(r"time=([0-9.]+)s", proc.stderr)
        if m:
            times.append(float(m.group(1)))
        size = enc_path.stat().st_size
    dec = subprocess.run([str(binary), "dec", str(enc_path), str(dec_path), profile],
                         capture_output=True, text=True)
    ok = dec.returncode == 0 and (HERE / f).read_bytes() == dec_path.read_bytes()
    return size, min(times) if times else 0.0, ok


def main():
    binary = Path(sys.argv[1]).resolve()
    reps = int(sys.argv[2]) if len(sys.argv) > 2 else 3
    profile = sys.argv[3] if len(sys.argv) > 3 else "max"
    total_size = 0
    total_time = 0.0
    print(f"{'file':16} {'bytes':>8} {'secs':>8} {'MB/s':>7}  rt")
    with tempfile.TemporaryDirectory(prefix="echobench_") as td:
        tmp = Path(td)
        for f in FILES:
            size, sec, ok = run(binary, f, profile, tmp)
            total_size += size
            total_time += sec
            raw = (HERE / f).stat().st_size
            rate = raw / sec / 1e6 if sec else 0
            print(f"{f:16} {size:8d} {sec:8.4f} {rate:7.2f}  {'OK' if ok else 'FAIL'}")
            if not ok:
                sys.exit(1)
    raw_total = sum((HERE / f).stat().st_size for f in FILES)
    print(f"{'TOTAL':16} {total_size:8d} {total_time:8.4f} "
          f"{raw_total / total_time / 1e6:7.2f}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
