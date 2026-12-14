#!/usr/bin/env python3
"""Interleaved A/B CLI benchmark.

For each (input, profile) pair we run base then opt back-to-back, N times,
and record both external wall time (perf_counter around fork/exec/wait4) and
child CPU time (wait4 rusage), which is immune to scheduler noise from the
other swarm agents hammering this 4-core box.

Usage: python3 bench_pair.py [pairs] [warmups]
"""
import os
import statistics
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
BASE = str(HERE / "echo_base")
OPT = str(HERE / "echo_opt")
N = int(sys.argv[1]) if len(sys.argv) > 1 else 50
WARM = int(sys.argv[2]) if len(sys.argv) > 2 else 8
SIZES = ["1k", "16k", "64k", "177k", "400k"]
PROFILES = ["byte", "lz", "raw", "autofast"]
OUT = str(HERE / "out" / "bench_pair.enc")
DEVNULL = os.open("/dev/null", os.O_WRONLY)


def run(binary, inp, prof):
    pid = os.fork()
    if pid == 0:
        os.dup2(DEVNULL, 1)
        os.dup2(DEVNULL, 2)
        os.execv(binary, [binary, "enc", str(HERE / f"in_{inp}.bin"), OUT, prof])
        os._exit(127)
    t0 = time.perf_counter_ns()
    _, status, ru = os.wait4(pid, 0)
    t1 = time.perf_counter_ns()
    if status != 0:
        raise RuntimeError(f"{binary} {inp} {prof} status={status}")
    return ((t1 - t0) / 1e6, (ru.ru_utime + ru.ru_stime) * 1000.0)  # ms


def stats(xs):
    s = sorted(xs)
    return statistics.median(s), s[0], statistics.mean(s)


print(f"# pairs={N} warm={WARM}  wall_ms / cpu_ms (median, min, mean)")
print(f"{'input':>7} {'profile':>9} | {'wall_b':>8} {'wall_o':>8} {'d%':>7} "
      f"| {'cpu_b':>8} {'cpu_o':>8} {'d%':>7} | {'wallmin_b':>9} {'wallmin_o':>9}")
rows = []
for sz in SIZES:
    for prof in PROFILES:
        for _ in range(WARM):
            run(BASE, sz, prof)
            run(OPT, sz, prof)
        wb, wo, cb, co = [], [], [], []
        for i in range(N):
            # alternate order to cancel drift
            if i & 1:
                o = run(OPT, sz, prof)
                b = run(BASE, sz, prof)
            else:
                b = run(BASE, sz, prof)
                o = run(OPT, sz, prof)
            wb.append(b[0]); cb.append(b[1]); wo.append(o[0]); co.append(o[1])
        mb, mnb, _ = stats(wb)
        mo, mno, _ = stats(wo)
        cbmed = statistics.median(cb)
        comed = statistics.median(co)
        dw = (mb - mo) / mb * 100
        dc = (cbmed - comed) / cbmed * 100
        rows.append((sz, prof, mb, mo, mnb, mno, cbmed, comed, dw, dc))
        print(f"{sz:>7} {prof:>9} | {mb:8.3f} {mo:8.3f} {dw:6.1f}% "
              f"| {cbmed:8.3f} {comed:8.3f} {dc:6.1f}% | {mnb:9.3f} {mno:9.3f}")
print("# SUMMARY (median wall ms):")
for r in rows:
    print(f"  {r[0]:>6} {r[1]:>9}: {r[2]:.3f} -> {r[3]:.3f} ms ({r[8]:+.1f}%)")
