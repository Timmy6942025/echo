#!/usr/bin/env python3
"""Comprehensive Echo vs zstd benchmark: size, encode/decode throughput, RSS."""
import os, subprocess, time, resource, sys

CORPORA = ["tests/data/telemetry.txt","tests/data/tele2.txt","tests/data/logs.txt",
           "tests/data/json.txt","tests/data/csv.txt","tests/data/text.txt",
           "tests/data/source.txt","tests/data/english.txt","tests/data/binary.bin",
           "tests/data/random.bin"]
PROFILES = ["auto","max","autofast","lzs","lzsf","lz","numeric","byte","o5"]

def run(cmd):
    before = resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss
    t = time.perf_counter()
    r = subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    dt = time.perf_counter() - t
    after = resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss
    return r.returncode, dt, max(after, before)

def exact(a, b):
    return open(a, "rb").read() == open(b, "rb").read()

print(f"{'file':15}{'raw':>9}", end="")
for p in PROFILES:
    print(f"{p:>9}", end="")
print(f"{'zstd-1':>9}{'zstd-19':>9}")
print("-" * 130)
tot = {p: 0 for p in PROFILES}
tot["z1"] = tot["z19"] = tot["raw"] = 0
for f in CORPORA:
    if not os.path.exists(f): continue
    raw = os.path.getsize(f)
    tot["raw"] += raw
    print(f"{f:15}{raw:>9}", end="")
    for p in PROFILES:
        rc, et, rss = run(["./echo", "enc", f, "/tmp/e.bin", p])
        if rc:
            print(f"{'ERR':>9}", end=""); continue
        sz = os.path.getsize("/tmp/e.bin")
        rc2, dt, _ = run(["./echo", "dec", "/tmp/e.bin", "/tmp/d.bin"])
        ok = rc2 == 0 and exact(f, "/tmp/d.bin")
        tot[p] += sz
        print(f"{sz:>9}", end="")
    for tag, lvl in (("z1","-1"),("z19","-19")):
        rc, et, rss = run(["zstd", "-q", "-f", lvl, "-o", "/tmp/z.bin", f])
        sz = os.path.getsize("/tmp/z.bin")
        tot[tag] += sz
        print(f"{sz:>9}", end="")
    print()

print("-" * 130)
print(f"{'TOTAL':15}{tot['raw']:>9}", end="")
for p in PROFILES: print(f"{tot[p]:>9}", end="")
print(f"{tot['z1']:>9}{tot['z19']:>9}")

print()
print("Throughput / RSS on text.txt (400 KB, process-inclusive):")
for p in PROFILES:
    rc, et, rss = run(["./echo", "enc", "tests/data/text.txt", "/tmp/e.bin", p])
    rc2, dt, _ = run(["./echo", "dec", "/tmp/e.bin", "/tmp/d.bin"])
    raw = os.path.getsize("tests/data/text.txt")
    print(f"  {p:10} enc={raw/et/1e6:8.2f} MB/s  dec={raw/dt/1e6:8.2f} MB/s  RSS={rss/1024:7.2f} MiB")
for lvl in ("-1","-19"):
    rc, et, rss = run(["zstd","-q","-f",lvl,"-o","/tmp/z.bin","tests/data/text.txt"])
    rc2, dt, _ = run(["zstd","-q","-f","-d","-o","/tmp/zd.bin","/tmp/z.bin"])
    raw = os.path.getsize("tests/data/text.txt")
    print(f"  zstd{lvl:6} enc={raw/et/1e6:8.2f} MB/s  dec={raw/dt/1e6:8.2f} MB/s  RSS={rss/1024:7.2f} MiB")
