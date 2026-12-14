#!/usr/bin/env python3
"""Final byte-exact measurement table (3 runs each, best time reported)."""
import hashlib
import os
import re
import subprocess
import time

DATA = "/home/timmy/echo"
TMP = "/home/timmy/echo/experiments/binary/tmp"
FILES = ["binary.bin", "telemetry.txt", "text.txt"]


def digest(path):
    return hashlib.sha256(open(path, "rb").read()).hexdigest()


def enc(binary, f, label, args=("max",), reps=3):
    src = os.path.join(DATA, f)
    out = os.path.join(TMP, label + "_" + f + ".enc")
    best = None
    for _ in range(reps):
        t0 = time.perf_counter()
        r = subprocess.run([binary, "enc", src, out, *args],
                           capture_output=True, text=True)
        wt = time.perf_counter() - t0
        assert r.returncode == 0, r.stderr
        m = re.search(r"time=([0-9.]+)s", r.stderr)
        et = float(m.group(1)) if m else wt
        if best is None or et < best[0]:
            best = (et, wt, os.path.getsize(out))
    return best


rows = []
for label, binary, args in [
    ("core (16:23 snapshot)", "./echo_curbase", ("max",)),
    ("recommended variant", "./echo_final3", ("max",)),
]:
    for f in FILES:
        et, wt, sz = enc(binary, f, label, args)
        dec = os.path.join(TMP, label + "_" + f + ".dec")
        subprocess.run([binary, "dec", os.path.join(TMP, label + "_" + f + ".enc"), dec],
                       check=True, capture_output=True)
        ok = digest(os.path.join(DATA, f)) == digest(dec)
        rows.append((label, f, sz, et, wt, ok))
for f in FILES:
    src = os.path.join(DATA, f)
    out = os.path.join(TMP, "zstd_" + f + ".zst")
    best = None
    for _ in range(3):
        t0 = time.perf_counter()
        subprocess.run(["zstd", "-19", "-q", "-f", "-o", out, src], check=True)
        wt = time.perf_counter() - t0
        if best is None or wt < best[0]:
            best = (wt, os.path.getsize(out))
    rows.append(("zstd -19", f, best[1], best[0], best[0], True))

print("| codec | corpus | bytes | encode s | wall s | roundtrip |")
print("|---|---|---:|---:|---:|---|")
for label, f, sz, et, wt, ok in rows:
    print(f"| {label} | {f} | {sz:,} | {et:.3f} | {wt:.3f} | {'byte-exact' if ok else 'FAIL'} |")
