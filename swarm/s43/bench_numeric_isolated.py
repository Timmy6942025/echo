#!/usr/bin/env python3
"""Benchmark Echo's numeric profile against optimally configured zstd.

Corpora are 16-bit little-endian sensor streams. Echo's numeric mode codes
only delta symbols; zstd -19 sees raw bytes. --long=27 gives zstd its maximum
128 MB window. Every Echo result is verified by byte-exact round-trip.

Usage: python3 bench_numeric.py
"""
import os
import subprocess

FILES = ["num_walk_pm1.bin", "num_walk_pm2.bin", "num_sine_noise.bin",
         "num_staircase.bin", "num_multisensor.bin"]

print(f"{'corpus':22}{'raw':>9}{'echo-num':>10}{'zstd19':>9}"
      f"{'zstd-long':>10}{'zstd/echo':>11}")
print("-" * 72)
ratios = []
for fn in FILES:
    if not os.path.exists(fn):
        continue
    raw = os.path.getsize(fn)
    subprocess.run(["./echo", "enc", fn, "/home/timmy/echo/swarm/s43/num_en.echo", "numeric"],
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True)
    e = os.path.getsize("/home/timmy/echo/swarm/s43/num_en.echo")
    subprocess.run(["./echo", "dec", "/home/timmy/echo/swarm/s43/num_en.echo", "/home/timmy/echo/swarm/s43/num_en.out"],
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True)
    if open(fn, "rb").read() != open("/home/timmy/echo/swarm/s43/num_en.out", "rb").read():
        raise RuntimeError(f"round-trip failed: {fn}")
    subprocess.run(["zstd", "-q", "-19", "-f", "-o", "/home/timmy/echo/swarm/s43/num_en.zst", fn], check=True)
    z = os.path.getsize("/home/timmy/echo/swarm/s43/num_en.zst")
    subprocess.run(["zstd", "-q", "-19", "--long=27", "-f", "-o", "/tmp/enl.zst", fn],
                   check=True)
    zl = os.path.getsize("/tmp/enl.zst")
    best = min(z, zl)
    ratios.append(best / e)
    print(f"{fn:22}{raw:>9}{e:>10}{z:>9}{zl:>10}{best/e:>10.2f}x")

print("-" * 72)
print(f"minimum zstd/echo ratio: {min(ratios):.2f}x   maximum: {max(ratios):.2f}x")
