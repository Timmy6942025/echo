#!/usr/bin/env python3
"""Interleaved A/B CLI benchmark between two binaries.

Usage: python3 bench_ab.py <binA> <binB> [pairs] [warmups]
Runs encoding on 1K/16K/64K/177K/400K x byte/lz/raw/autofast, alternating
order, reporting median wall ms and median child-CPU ms (wait4 rusage).
"""
import os
import statistics
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
A = str(HERE / sys.argv[1])
B = str(HERE / sys.argv[2])
N = int(sys.argv[3]) if len(sys.argv) > 3 else 40
WARM = int(sys.argv[4]) if len(sys.argv) > 4 else 6
SIZES = ["1k", "16k", "64k", "177k", "400k"]
PROFILES = ["byte", "lz", "raw", "autofast"]
OUT = str(HERE / "out" / "bench_ab.enc")
DEVNULL = os.open("/dev/null", os.O_WRONLY)


def run(binary, inp, prof):
    pid = os.fork()
    if pid == 0:
        os.dup2(DEVNULL, 1); os.dup2(DEVNULL, 2)
        os.execv(binary, [binary, "enc", str(HERE / f"in_{inp}.bin"), OUT, prof])
        os._exit(127)
    t0 = time.perf_counter_ns()
    _, status, ru = os.wait4(pid, 0)
    t1 = time.perf_counter_ns()
    if status != 0:
        raise RuntimeError(f"{binary} {inp} {prof} status={status}")
    return ((t1 - t0) / 1e6, (ru.ru_utime + ru.ru_stime) * 1000.0)

import time
print(f"# A={Path(A).name} B={Path(B).name} pairs={N} warm={WARM}")
print(f"{'input':>7} {'profile':>9} | {'wallA':>8} {'wallB':>8} {'d%':>7} "
      f"| {'cpuA':>8} {'cpuB':>8} {'d%':>7}")
for sz in SIZES:
    for prof in PROFILES:
        for _ in range(WARM):
            run(A, sz, prof); run(B, sz, prof)
        wa, wb, ca, cb = [], [], [], []
        for i in range(N):
            if i & 1:
                b = run(B, sz, prof); a = run(A, sz, prof)
            else:
                a = run(A, sz, prof); b = run(B, sz, prof)
            wa.append(a[0]); ca.append(a[1]); wb.append(b[0]); cb.append(b[1])
        ma, mb = statistics.median(wa), statistics.median(wb)
        ka, kb = statistics.median(ca), statistics.median(cb)
        print(f"{sz:>7} {prof:>9} | {ma:8.3f} {mb:8.3f} {(ma-mb)/ma*100:6.1f}% "
              f"| {ka:8.3f} {kb:8.3f} {(ka-kb)/ka*100:6.1f}%")
