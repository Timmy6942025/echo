#!/usr/bin/env python3
"""Wall-clock benchmark of `echo enc` for the CLI-overhead study.

Usage: python3 bench.py <binary> [iterations] [warmups]
Pins itself to CPU 0 (call via taskset -c 0 for best stability).
"""
import subprocess
import statistics
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
BINARY = str(HERE / (sys.argv[1] if len(sys.argv) > 1 else "echo_base"))
N = int(sys.argv[2]) if len(sys.argv) > 2 else 60
WARM = int(sys.argv[3]) if len(sys.argv) > 3 else 10
SIZES = ["1k", "16k", "64k", "177k", "400k"]
PROFILES = ["byte", "lz", "raw", "autofast"]
OUT = str(HERE / "out" / "bench.enc")
(HERE / "out").mkdir(exist_ok=True)


def once(inp, prof):
    t0 = time.perf_counter_ns()
    r = subprocess.run([BINARY, "enc", str(HERE / f"in_{inp}.bin"), OUT, prof],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    t1 = time.perf_counter_ns()
    if r.returncode != 0:
        raise RuntimeError(f"{BINARY} enc {inp} {prof} failed: {r.returncode}")
    return (t1 - t0) / 1e6  # ms


print(f"# binary={Path(BINARY).name} N={N} warm={WARM} ms (wall, perf_counter)")
print(f"{'input':>8} {'profile':>9} {'median':>9} {'min':>9} {'mean':>9} {'p90':>9}")
results = {}
for sz in SIZES:
    for prof in PROFILES:
        for _ in range(WARM):
            once(sz, prof)
        ts = [once(sz, prof) for _ in range(N)]
        ts_sorted = sorted(ts)
        med = statistics.median(ts)
        mn = ts_sorted[0]
        mean = statistics.mean(ts)
        p90 = ts_sorted[int(0.9 * (N - 1))]
        results[(sz, prof)] = (med, mn)
        print(f"{sz:>8} {prof:>9} {med:9.3f} {mn:9.3f} {mean:9.3f} {p90:9.3f}")
