#!/usr/bin/env python3
"""Build fb_opt.c variants and measure size + encode speed on corpora."""
import os, re, subprocess, sys, json

HERE = os.path.dirname(os.path.abspath(__file__))
DATA = "/home/timmy/echo"
CC = "gcc"
CFLAGS = "-O3 -mcpu=cortex-a72 -std=c11 -D_POSIX_C_SOURCE=200809L -w"
PAT = re.compile(r"n=(\d+)\s+enc=(\d+)\s+cfg=(\S+)\s+e_ns=(\d+)/(\d+)\s+d_ns=(\d+)/(\d+)\s+rt=(\d+)")


def build(name, defs):
    src = os.path.join(HERE, "fb_opt.c")
    obj = os.path.join(HERE, "_sw_" + name + ".o")
    exe = os.path.join(HERE, "_sw_" + name)
    d = " ".join(defs)
    subprocess.run(f"{CC} {CFLAGS} {d} -c {src} -o {obj}", shell=True, check=True)
    subprocess.run(f"{CC} {CFLAGS} {d} {HERE}/bench.c {obj} -lm -o {exe}", shell=True, check=True)
    return exe


def run(exe, fn):
    p = subprocess.run(["sudo", "-n", "chrt", "-f", "50", "taskset", "-c", "3",
                        exe, os.path.join(DATA, fn)],
                       cwd=HERE, capture_output=True, text=True, timeout=120)
    if p.returncode != 0:
        raise RuntimeError(f"{exe}: rc={p.returncode} {p.stderr[:200]}")
    m = PAT.search(p.stdout)
    if not m:
        raise RuntimeError(f"unparsable: {p.stdout}")
    n, enc, cfg, em, eb, dm, db, rt = m.groups()
    n, enc = int(n), int(enc)
    em, dm = int(em), int(dm)
    return dict(n=n, enc=enc, cfg=cfg, embps=n / em * 1000, dmbps=n / dm * 1000, rt=rt)


def sweep(configs, files=("telemetry.txt",)):
    out = {}
    for name, defs in configs:
        try:
            exe = build(name, defs)
            row = {}
            for fn in files:
                row[fn] = run(exe, fn)
                assert row[fn]["rt"] == "1"
            out[name] = dict(defs=defs, **row)
            t = row[files[0]]
            print(f"{name:16s} {t['enc']:7d} B  e={t['embps']:6.2f} d={t['dmbps']:6.2f} MB/s  {t['cfg']}", flush=True)
        except Exception as e:
            print(f"{name:16s} FAILED: {e}", flush=True)
    return out


if __name__ == "__main__":
    spec = json.load(open(sys.argv[1]))
    res = sweep([(x["name"], x["defs"]) for x in spec], tuple(spec[0].get("files", ["telemetry.txt"])))
    if len(sys.argv) > 2:
        json.dump(res, open(sys.argv[2], "w"), indent=1)
