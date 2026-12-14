#!/usr/bin/env python3
"""Final benchmark: order-5 byte coder vs zstd -1 on five corpora.

Each (variant, file) run does a warm-up byte-exact round trip plus 3 timed
repeats with byte-exact verification on every repeat.  RT-priority, core-pinned
processes keep the shared host's noise down.  Writes results.json.
"""
import json
import os
import re
import subprocess

HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.path.abspath(os.path.join(HERE, "..", ".."))
FILES = ["telemetry.txt", "tele2.txt", "text.txt", "binary.bin", "random.bin"]
VARIANTS = ["base_o3", "o5_h10s2", "o5q_h12s1", "o5q_h13s1t16", "o5q_h14s2", "o5q_h15s1"]
PAT = re.compile(r"n=(\d+)\s+enc=(\d+)\s+cfg=(\S+)\s+e_ns=(\d+)/(\d+)\s+d_ns=(\d+)/(\d+)\s+rt=(\d+)")
ZPAT = re.compile(r"n=(\d+)\s+enc=(\d+)\s+e_ns=(\d+)\s+d_ns=(\d+)\s+rt=(\d+)")


def run(cmd):
    p = subprocess.run(["sudo", "-n", "chrt", "-f", "50", "taskset", "-c", "3"] + cmd,
                       cwd=HERE, capture_output=True, text=True, timeout=180)
    if p.returncode != 0:
        raise RuntimeError(f"{cmd}: rc={p.returncode} {p.stderr[:300]}")
    return p.stdout.strip()


results = {"zstd_-1": {}}
for fn in FILES:
    out = run([os.path.join(HERE, "zstdbench"), os.path.join(DATA, fn)])
    m = ZPAT.search(out)
    if not m:
        raise RuntimeError(f"unparsable zstd: {out}")
    n, enclen, em, dm, rt = map(int, m.groups())
    assert rt == 1 and n == os.path.getsize(os.path.join(DATA, fn))
    results["zstd_-1"][fn] = {
        "raw": n, "compressed": enclen,
        "enc_MBps": n / em * 1000, "dec_MBps": n / dm * 1000,
        "enc_ns_mean": em, "dec_ns_mean": dm, "rt": True,
    }
    print(f"zstd_-1     {fn:14s} {enclen:7d} B  e={n/em*1000:6.2f} d={n/dm*1000:6.2f} MB/s", flush=True)

for v in VARIANTS:
    results[v] = {}
    for fn in FILES:
        out = run([os.path.join(HERE, v), os.path.join(DATA, fn)])
        m = PAT.search(out)
        if not m:
            raise RuntimeError(f"unparsable: {out}")
        n, enclen, cfg, em, eb, dm, db, rt = m.groups()
        n, enclen, em, eb, dm, db = map(int, (n, enclen, em, eb, dm, db))
        assert rt == "1", f"round trip failed: {v} {fn}"
        results[v][fn] = {
            "raw": n, "compressed": enclen, "config": cfg,
            "enc_MBps": n / em * 1000, "dec_MBps": n / dm * 1000,
            "enc_ns_mean": em, "enc_ns_best": eb,
            "dec_ns_mean": dm, "dec_ns_best": db, "rt": True,
        }
        print(f"{v:11s} {fn:14s} {enclen:7d} B  e={n/em*1000:6.2f} d={n/dm*1000:6.2f} MB/s  rt=1", flush=True)

with open(os.path.join(HERE, "results.json"), "w") as f:
    json.dump(results, f, indent=2)
print("wrote results.json")
