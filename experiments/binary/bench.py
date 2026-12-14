#!/usr/bin/env python3
"""Byte-exact benchmark for Echo variants on the three corpora."""
import hashlib
import os
import re
import subprocess
import sys
import time

FILES = ["binary.bin", "telemetry.txt", "text.txt"]
DATA = "/home/timmy/echo"
TMP = "/home/timmy/echo/experiments/binary/tmp"
os.makedirs(TMP, exist_ok=True)


def md5(path):
    h = hashlib.md5()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def run(binary, src, dst, args=()):
    t0 = time.perf_counter()
    r = subprocess.run([binary, "enc", src, dst, *args],
                       capture_output=True, text=True)
    wall = time.perf_counter() - t0
    if r.returncode:
        raise RuntimeError(r.stderr)
    m = re.search(r"time=([0-9.]+)s", r.stderr)
    enc_t = float(m.group(1)) if m else wall
    return os.path.getsize(dst), enc_t, wall


def measure(binary, label, profile=None, reps=2):
    out = []
    for f in FILES:
        src = os.path.join(DATA, f)
        enc = os.path.join(TMP, label + "_" + f + ".enc")
        dec = os.path.join(TMP, label + "_" + f + ".dec")
        args = (profile,) if profile else ()
        best = None
        for _ in range(reps):
            size, et, wt = run(binary, src, enc, args)
            if best is None or et < best[1]:
                best = (size, et, wt)
        size, et, wt = best
        subprocess.run([binary, "dec", enc, dec], check=True,
                       capture_output=True)
        ok = md5(src) == md5(dec)
        out.append((f, size, et, wt, ok))
    return out


if __name__ == "__main__":
    binary = sys.argv[1] if len(sys.argv) > 1 else "./echo"
    label = sys.argv[2] if len(sys.argv) > 2 else "base"
    profile = sys.argv[3] if len(sys.argv) > 3 else None
    for f, size, et, wt, ok in measure(binary, label, profile):
        print(f"{label:18s} {f:14s} {size:8d} enc={et:7.3f}s wall={wt:7.3f}s "
              f"roundtrip={'OK' if ok else 'FAIL'}")
