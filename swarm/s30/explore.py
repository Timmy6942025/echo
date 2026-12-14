#!/usr/bin/env python3
"""Exploratory sweep: measure size + wall speed for every Echo profile and zstd -1."""
import os, subprocess, time, sys

ECHO = "/home/timmy/echo/echo"
DATA = "/home/timmy/echo"
TMP = "/home/timmy/echo/swarm/s30/tmp"
os.makedirs(TMP, exist_ok=True)

CORPORA = [
    "telemetry.txt", "tele2.txt", "logs.txt", "json.txt", "csv.txt",
    "text.txt", "source.txt", "english.txt", "binary.bin", "random.bin",
]
PROFILES = ["max", "numeric", "byte", "lz", "lzs", "raw"]

def timed_run(cmd):
    t0 = time.perf_counter()
    subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True)
    return time.perf_counter() - t0

def measure(path, profile=None):
    out = os.path.join(TMP, "o.bin")
    cmdbase = [ECHO, "enc", path, out]
    if profile: cmdbase.append(profile)
    secs = timed_run(cmdbase)
    return os.path.getsize(out), secs

def measure_zstd(path, level="1"):
    out = os.path.join(TMP, "z.bin")
    secs = timed_run(["zstd", "-q", "-f", "-"+level, "-o", out, path])
    return os.path.getsize(out), secs

if __name__ == "__main__":
    reps = int(sys.argv[1]) if len(sys.argv) > 1 else 1
    print(f"{'corpus':15}{'raw':>8}", end="")
    for p in PROFILES: print(f"{p+'-sz':>10}{p+'-s':>8}", end="")
    print(f"{'zstd1-sz':>10}{'zstd1-s':>9}")
    print("-"*160)
    for name in CORPORA:
        path = os.path.join(DATA, name)
        if not os.path.exists(path): continue
        raw = os.path.getsize(path)
        # warm up
        for p in PROFILES: measure(path, p)
        measure_zstd(path)
        best = {p: (1<<60, 1e9) for p in PROFILES}
        zbest = (1<<60, 1e9)
        for _ in range(reps):
            for p in PROFILES:
                s, t = measure(path, p)
                best[p] = (min(best[p][0], s), min(best[p][1], t))
            s, t = measure_zstd(path)
            zbest = (min(zbest[0], s), min(zbest[1], t))
        print(f"{name:15}{raw:>8}", end="")
        for p in PROFILES:
            print(f"{best[p][0]:>10}{best[p][1]*1000:>7.1f}ms", end="")
        print(f"{zbest[0]:>10}{zbest[1]*1000:>8.1f}ms")
