#!/usr/bin/env python3
"""Measure raw / zstd -19 / zstd -19 --long=27 / Echo sizes and entropy floors.

Usage: python3 measure.py FILE [FILE ...]
Option: --no-entropy to skip entropy estimation (large files).

Entropy estimates are empirical conditional entropies in bits/byte:
  H0 = -sum p log2 p                 (order 0)
  Hk = H(X_t | X_{t-1} ... X_{t-k})   for k = 1,2,3,4 (sample capped)
These are upper bounds on the true entropy rate if the source has memory
beyond k; for deterministic finite-state sources Hk -> 0 once k covers the
state, which is the "Shannon floor permits it" test.
"""
import collections
import json
import math
import os
import subprocess
import sys
import tempfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
ECHO = os.path.join(ROOT, "echo")
ENT_SAMPLES = 400_000


def cmd_size(args, out):
    with open(out, "wb") as f:
        subprocess.run(args, stdout=f, stderr=subprocess.DEVNULL, check=True)
    return os.path.getsize(out)


def entropies(data):
    n = len(data)
    res = {}
    c0 = collections.Counter(data)
    res["H0"] = -sum((v / n) * math.log2(v / n) for v in c0.values())
    for k in (1, 2, 3):
        m = min(n - k, ENT_SAMPLES)
        if m <= 0:
            res[f"H{k}"] = None
            continue
        joint = collections.Counter(data[i:i + k + 1] for i in range(m))
        ctx = collections.Counter(data[i:i + k] for i in range(m))
        # H(X_t | X_{t-k..t-1}) = H(k+1-gram) - H(k-gram), both per sample.
        hj = -sum((v / m) * math.log2(v / m) for v in joint.values())
        hc = -sum((v / m) * math.log2(v / m) for v in ctx.values())
        res[f"H{k}"] = max(0.0, hj - hc)
    return res


def measure(path, do_entropy=True):
    raw = os.path.getsize(path)
    with tempfile.TemporaryDirectory(prefix="ecmeasure_") as d:
        e = cmd_size([ECHO, "enc", path, d + "/e"], d + "/e")
        subprocess.run([ECHO, "dec", d + "/e", d + "/rt"],
                       stderr=subprocess.DEVNULL, check=True)
        assert open(d + "/rt", "rb").read() == open(path, "rb").read(), \
            "Echo round-trip failed"
        z = cmd_size(["zstd", "-q", "-19", "-f", "-o", d + "/z", path], d + "/z")
        zl = cmd_size(["zstd", "-q", "-19", "--long=27", "-f", "-o", d + "/zl", path], d + "/zl")
    ent = entropies(open(path, "rb").read()) if do_entropy else {}
    return {
        "file": os.path.basename(path),
        "raw": raw, "echo": e, "zstd19": z, "zstd19_long27": zl,
        "zstd/echo": round(z / e, 4),
        "zstdlong/echo": round(zl / e, 4),
        "echo/raw": round(e / raw, 4),
        "entropy": {k: round(v, 4) if v is not None else None
                    for k, v in ent.items()},
    }


if __name__ == "__main__":
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    do_entropy = "--no-entropy" not in sys.argv
    rows = [measure(p, do_entropy) for p in args]
    for r in rows:
        print(json.dumps(r))
    print(f"{'file':22}{'raw':>10}{'echo':>10}{'zstd19':>10}{'long27':>10}"
          f"{'z/e':>7}{'zl/e':>7}{'H0':>7}{'H1':>7}{'H2':>7}")
    print("-" * 97)
    for r in rows:
        h = r["entropy"]
        print(f"{r['file']:22}{r['raw']:>10}{r['echo']:>10}{r['zstd19']:>10}"
              f"{r['zstd19_long27']:>10}{r['zstd/echo']:>7.2f}{r['zstdlong/echo']:>7.2f}"
              f"{h.get('H0', 0):>7.2f}{h.get('H1', 0):>7.2f}{h.get('H2', 0):>7.2f}")
