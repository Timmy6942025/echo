#!/usr/bin/env python3
"""Print median-time and min-time Pareto frontiers from results.json."""
import json
import os

D = os.path.dirname(os.path.abspath(__file__))
with open(os.path.join(D, "results.json")) as f:
    data = json.load(f)
agg = data["agg"]
cfgs = [(int(k.split("-")[0]), int(k.split("-")[1]), int(k.split("-")[2]))
        for k in agg]


def frontier(key):
    out = []
    for a in cfgs:
        dom = False
        for b in cfgs:
            if a == b:
                continue
            if (agg[f"{b[0]}-{b[1]}-{b[2]}"]["size"] <=
                    agg[f"{a[0]}-{a[1]}-{a[2]}"]["size"] and
                    agg[f"{b[0]}-{b[1]}-{b[2]}"][key] >=
                    agg[f"{a[0]}-{a[1]}-{a[2]}"][key] and
                    (agg[f"{b[0]}-{b[1]}-{b[2]}"]["size"] <
                     agg[f"{a[0]}-{a[1]}-{a[2]}"]["size"] or
                     agg[f"{b[0]}-{b[1]}-{b[2]}"][key] >
                     agg[f"{a[0]}-{a[1]}-{a[2]}"][key])):
                dom = True
                break
        if not dom:
            out.append(a)
    return sorted(out, key=lambda c: agg[f"{c[0]}-{c[1]}-{c[2]}"]["size"])


for key in ("mbps", "min_mbps"):
    fr = frontier(key)
    print(key, len(fr))
    for c in fr:
        a = agg[f"{c[0]}-{c[1]}-{c[2]}"]
        print(f"  lazy={c[0]} C={c[1]} ins={c[2]:3d}  size={a['size']:>9,} "
              f"vsz={a['ratio_zstd']:.3f}  {key}={a[key]:.1f}")
