#!/usr/bin/env python3
"""Analyse s32 sweep output. Usage: python3 analyze.py"""
import os
import re

HERE = os.path.dirname(os.path.abspath(__file__))
FILES = ["telemetry.txt", "tele2.txt", "logs.txt", "json.txt", "csv.txt",
         "text.txt", "source.txt", "english.txt", "binary.bin", "random.bin"]
ZSTD = {}
for line in open(os.path.join(HERE, "zstd_ref.txt")):
    parts = line.split()
    if len(parts) == 3:
        ZSTD[parts[0]] = int(parts[2])


def load(path):
    rows = {}
    with open(path) as f:
        for line in f:
            t = line.split()
            if len(t) < 5 or t[-1] != "OK":
                continue
            label = t[0]
            total = int(t[1])
            sizes = [int(x) for x in t[2:12]]
            enc = float(t[12])
            dec = float(t[22]) if len(t) > 22 else 0.0
            rows[label] = dict(total=total, sizes=sizes, enc=enc, dec=dec)
    return rows


sets = {}
for tag in ["base", "nr3", "nr4", "nr5", "nr6"]:
    p = os.path.join(HERE, "sweep_%s.txt" % tag)
    if os.path.exists(p):
        sets[tag] = load(p)

print("zstd -1 totals: all=%d textbin=%d" %
      (sum(ZSTD.values()),
       sum(ZSTD[f] for f in ["text.txt", "source.txt", "english.txt", "binary.bin"])))

# baseline reference = production LZ config under core (nr_bits=5)
ref = sets.get("nr5", {}).get("lz_of2_r8_nr0")
if ref:
    print("production baseline (of=2,r=8,nr=0,NR_BITS=5): total=%d enc=%.3f MB/s" %
          (ref["total"], ref["enc"]))
    for f, s in zip(FILES, ref["sizes"]):
        print("  %-16s %8d  zstd-1 %8d  %+.2f%%" %
              (f, s, ZSTD.get(f, 0), (ZSTD.get(f, s) - s) / ZSTD.get(f, s) * 100))

# rank all configs by total size
allrows = []
for tag, rows in sets.items():
    for label, r in rows.items():
        allrows.append((r["total"], tag, label, r))
allrows.sort()
print("\nTop 25 by total size (all 10 corpora):")
print("%8s %-6s %-24s %8s %8s" % ("total", "build", "config", "delta", "enc MB/s"))
for total, tag, label, r in allrows[:25]:
    d = total - ref["total"] if ref else 0
    print("%8d %-6s %-24s %+8d %8.3f" % (total, tag, label, d, r["enc"]))

# text/binary subset
idx = [FILES.index(f) for f in ["text.txt", "source.txt", "english.txt", "binary.bin"]]
sub = []
for tag, rows in sets.items():
    for label, r in rows.items():
        sub.append((sum(r["sizes"][i] for i in idx), tag, label, r))
sub.sort()
print("\nTop 15 by text+binary size (text, source, english, binary):")
for total, tag, label, r in sub[:15]:
    print("%8d %-6s %-24s enc=%.3f" % (total, tag, label, r["enc"]))

# best per build
for tag, rows in sets.items():
    best = min(rows.items(), key=lambda kv: kv[1]["total"])
    print("\nBest %s: %s total=%d enc=%.3f" % (tag, best[0], best[1]["total"], best[1]["enc"]))
