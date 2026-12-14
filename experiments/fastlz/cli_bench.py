#!/usr/bin/env python3
"""End-to-end CLI throughput: process startup + file I/O + compression.
Reports median of 3 repeats of N invocations, in MB/s of input."""
import os, subprocess, sys, time, statistics, tempfile

N = int(os.environ.get("N", "10"))
PARAMS = os.environ.get("FLZ_PARAMS", "")
files = sys.argv[1:] or [
    "/home/timmy/echo/telemetry.txt", "/home/timmy/echo/tele2.txt",
    "/home/timmy/echo/text.txt", "/home/timmy/echo/binary.bin",
    "/home/timmy/echo/random.bin"]
env = dict(os.environ)
if PARAMS:
    env["FLZ_PARAMS"] = PARAMS
tmp = tempfile.mktemp(dir="/tmp", suffix=".out")
for f in files:
    n = os.path.getsize(f)
    times = {}
    for name, cmd in [
        ("zstd-1", ["zstd", "-1", "-f", "-q", "-c", f]),
        ("fastlz", ["./fastlz_cli", "enc", f, tmp]),
    ]:
        reps = []
        for _ in range(3):
            t0 = time.perf_counter()
            for _ in range(N):
                with open(os.devnull, "wb") as dn:
                    subprocess.run(cmd, stdout=dn if name == "zstd-1" else None,
                                   stderr=subprocess.DEVNULL, check=True, env=env)
            reps.append((time.perf_counter() - t0) / N)
        times[name] = statistics.median(reps)
    print(f"{os.path.basename(f):14} zstd {n/times['zstd-1']/1e6:7.2f} MB/s "
          f"({times['zstd-1']*1e3:6.2f} ms)   fastlz {n/times['fastlz']/1e6:7.2f} MB/s "
          f"({times['fastlz']*1e3:6.2f} ms)")
os.path.exists(tmp) and os.unlink(tmp)
