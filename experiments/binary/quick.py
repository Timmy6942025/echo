#!/usr/bin/env python3
"""Quick single-file size+time+roundtrip check: quick.py BINARY FILE [profile]."""
import hashlib
import os
import re
import subprocess
import sys
import time

binary, src = sys.argv[1], sys.argv[2]
profile = sys.argv[3] if len(sys.argv) > 3 else None
tmp = "/home/timmy/echo/experiments/binary/tmp/q.enc"
dec = "/home/timmy/echo/experiments/binary/tmp/q.dec"
args = [binary, "enc", src, tmp] + ([profile] if profile else [])
best = None
for _ in range(2):
    t0 = time.perf_counter()
    r = subprocess.run(args, capture_output=True, text=True)
    wt = time.perf_counter() - t0
    if r.returncode:
        print(r.stderr); sys.exit(1)
    m = re.search(r"time=([0-9.]+)s", r.stderr)
    et = float(m.group(1)) if m else wt
    if best is None or et < best[0]:
        best = (et, wt, os.path.getsize(tmp))
et, wt, size = best
subprocess.run([binary, "dec", tmp, dec], check=True, capture_output=True)
ok = open(src, "rb").read() == open(dec, "rb").read()
print(f"{size} enc={et:.3f}s wall={wt:.3f}s roundtrip={'OK' if ok else 'FAIL'}")
