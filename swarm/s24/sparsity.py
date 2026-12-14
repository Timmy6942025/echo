#!/usr/bin/env python3
"""How much of each file sits in a once-only context at order 4?"""
import os
from collections import Counter
ROOT = "/home/timmy/echo"
for name in ["telemetry.txt","tele2.txt","logs.txt","json.txt","csv.txt",
             "text.txt","source.txt","english.txt","binary.bin","random.bin"]:
    d = open(ROOT+"/"+name,"rb").read()
    n = len(d)
    row = [name, f"n={n}"]
    for k in (2,3,4,5):
        c = Counter()
        mask = (1 << (8*k)) - 1
        ctx = 0
        for b in d:
            c[ctx] += 1
            ctx = ((ctx << 8) | b) & mask
        single_positions = sum(v for v in c.values() if v == 1)
        row.append(f"O{k}:ctx={len(c)},single={single_positions/n:.1%}")
    print("  ".join(row), flush=True)
