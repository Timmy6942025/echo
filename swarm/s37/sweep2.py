#!/usr/bin/env python3
"""Quick sweep: order-5 with quantized contexts, telemetry + tele2."""
import os
import re
import subprocess

HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.path.abspath(os.path.join(HERE, "..", ".."))
FILES = ["telemetry.txt", "tele2.txt"]
VARIANTS = ["o5q_h10s1", "o5q_h12s1", "o5q_h12s2", "o5q_h13s1",
            "o5q_h12s1t4", "o5q_h12s1t2", "o5q_h12s0"]
PAT = re.compile(r"n=(\d+)\s+enc=(\d+)\s+cfg=(\S+)\s+e_ns=(\d+)/(\d+)\s+d_ns=(\d+)/(\d+)\s+rt=(\d+)")


def run(cmd):
    p = subprocess.run(["sudo", "-n", "chrt", "-f", "50", "taskset", "-c", "3"] + cmd,
                       cwd=HERE, capture_output=True, text=True, timeout=120)
    if p.returncode != 0:
        raise RuntimeError(f"{cmd}: rc={p.returncode} {p.stderr[:300]}")
    return p.stdout.strip()


print(f"{'variant':12s} {'file':14s} {'bytes':>8s} {'enc MB/s':>9s} {'dec MB/s':>9s} rt")
for v in VARIANTS:
    for fn in FILES:
        out = run([os.path.join(HERE, v), os.path.join(DATA, fn)])
        m = PAT.search(out)
        if not m:
            raise RuntimeError(f"unparsable: {out}")
        n, enclen, cfg, em, eb, dm, db, rt = m.groups()
        n, enclen, em, dm = map(int, (n, enclen, em, dm))
        assert rt == "1", f"round trip failed: {v} {fn}"
        print(f"{v:12s} {fn:14s} {enclen:8d} {n/em*1000:9.2f} {n/dm*1000:9.2f} {rt}", flush=True)
