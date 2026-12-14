#!/usr/bin/env python3
"""Run every final variant on every corpus with an RT-priority, core-pinned
process.  Parses bench.c's output, verifies byte-exact round trips, and writes
results.json.  Three repeats per (variant, file), as measured inside bench.c.
"""
import json
import os
import re
import subprocess

HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.path.abspath(os.path.join(HERE, "..", ".."))
FILES = ["telemetry.txt", "tele2.txt", "text.txt", "binary.bin", "random.bin"]
VARIANTS = ["f_o0", "f_o1", "f_o2", "f_o2s1", "f_o3", "f_o3s1", "f_o3h13"]
PAT = re.compile(r"n=(\d+)\s+enc=(\d+)\s+cfg=(\S+)\s+e_ns=(\d+)/(\d+)\s+d_ns=(\d+)/(\d+)\s+rt=(\d+)")


def run(cmd):
    # sudo chrt -f 50 isolates the measurement from other tenants on the box
    p = subprocess.run(["sudo", "-n", "chrt", "-f", "50", "taskset", "-c", "3"] + cmd,
                       cwd=HERE, capture_output=True, text=True, timeout=120)
    if p.returncode != 0:
        raise RuntimeError(f"{cmd}: rc={p.returncode} {p.stderr[:300]}")
    return p.stdout.strip()


results = {}
for v in VARIANTS:
    results[v] = {}
    for fn in FILES:
        path = os.path.join(DATA, fn)
        out = run([os.path.join(HERE, v), path])
        m = PAT.search(out)
        if not m:
            raise RuntimeError(f"unparsable: {out}")
        n, enclen, cfg, em, eb, dm, db, rt = m.groups()
        n, enclen = int(n), int(enclen)
        em, eb, dm, db = map(int, (em, eb, dm, db))
        assert rt == "1", f"round trip failed: {v} {fn}"
        results[v][fn] = {
            "raw": n, "compressed": enclen, "config": cfg,
            "enc_ns_mean": em, "enc_ns_best": eb,
            "dec_ns_mean": dm, "dec_ns_best": db,
            "enc_MBps": n / em * 1000, "dec_MBps": n / dm * 1000,
            "rt": True,
        }
        print(f"{v:9s} {fn:14s} {enclen:7d} B  e={results[v][fn]['enc_MBps']:6.2f} "
              f"d={results[v][fn]['dec_MBps']:6.2f} MB/s  rt=1", flush=True)

with open(os.path.join(HERE, "results.json"), "w") as f:
    json.dump(results, f, indent=2)
print("wrote results.json")
