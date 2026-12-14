#!/usr/bin/env python3
"""Show best offset mode per corpus from sweep_nr4.txt (r=8, nr=1)."""
import os
HERE = os.path.dirname(os.path.abspath(__file__))
F = ["telemetry", "tele2", "logs", "json", "csv", "text", "source",
     "english", "binary", "random"]
rows = {}
for line in open(os.path.join(HERE, "sweep_nr4.txt")):
    t = line.split()
    if t[-1] != "OK" or "_r8_" not in t[0]:
        continue
    rows[t[0]] = [int(x) for x in t[2:12]]
for i, f in enumerate(F):
    vals = [(v[i], k) for k, v in rows.items()]
    vals.sort()
    best = vals[0]
    fixed = rows["lz_of2_r8_nr0"][i]
    print("%-10s best=%-20s %8d  of2/nr0=%8d  gain=%+6d  of0=%d of1=%d of2=%d of3=%d" %
          (f, best[1], best[0], fixed, fixed - best[0],
           rows["lz_of0_r8_nr1"][i], rows["lz_of1_r8_nr1"][i],
           rows["lz_of2_r8_nr1"][i], rows["lz_of3_r8_nr1"][i]))
