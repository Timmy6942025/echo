#!/usr/bin/env python3
"""Agent 21 — turn raw measurements into RESULTS.md tables."""
import csv, json, os
from collections import defaultdict

HERE = os.path.dirname(os.path.abspath(__file__))

def load_csv(path):
    with open(path) as f:
        return [r for r in csv.DictReader(f)]

def i(r, k): return int(r[k])
def f(r, k): return float(r[k])

def echo_sizes():
    p = os.path.join(HERE, "echo_sizes.csv")
    if not os.path.exists(p): return {}
    with open(p) as f:
        return {r["corpus"]: int(r["bytes_with_header"]) for r in csv.DictReader(f)}

def main():
    rows = load_csv(os.path.join(HERE, "zstd_bench.csv"))
    bycorpus = defaultdict(list)
    for r in rows: bycorpus[r["corpus"]].append(r)
    esz = echo_sizes()

    md = []
    A = md.append
    A("# Agent 21 — favorable-to-zstd fair baseline (exact measurements)\n")
    A("All numbers below are measured, not estimated. Source data: `zstd_bench.csv`,")
    A("`latency.csv`, `cli_latency.json` in this directory. Build/run scripts are")
    A("`zstd_bench.c`, `latency.c`, `cli_latency.py`.\n")

    # ---- summary ----
    A("## 1. Headline: best zstd size and peak throughput per corpus\n")
    A("`total` = zstd frame + trained dictionary bytes (dictionaries trained in-sample")
    A("from each corpus; best of 1/4/16 KiB). `frame` = frame only, dictionary bytes")
    A("not counted. Echo sizes are measured with this tree's `./echo enc` (8-byte header")
    A("included). Ratios are zstd / Echo, so >1 means zstd is larger.\n")
    A("| corpus | raw B | Echo B | best zstd total B | zstd/Echo | best zstd frame B | zstd/Echo (frame) |")
    A("|---|---:|---:|---:|---:|---:|---:|")
    tot = defaultdict(int)
    for c, rs in bycorpus.items():
        raw = i(rs[0], "raw_bytes")
        best = min(rs, key=lambda r: i(r, "total_bytes_with_dict"))
        bestf = min(rs, key=lambda r: i(r, "compressed_bytes"))
        b = i(best, "total_bytes_with_dict"); bf = i(bestf, "compressed_bytes")
        e = esz.get(c, 0)
        tot["raw"] += raw; tot["echo"] += e; tot["best"] += b; tot["frame"] += bf
        A(f"| {c} | {raw:,} | {e:,} | {b:,} | {b/e:.3f}x | {bf:,} | {bf/e:.3f}x |")
    A(f"| **TOTAL (10)** | {tot['raw']:,} | {tot['echo']:,} | {tot['best']:,} | "
      f"{tot['best']/tot['echo']:.3f}x | {tot['frame']:,} | {tot['frame']/tot['echo']:.3f}x |")
    A("")

    A("Peak in-process zstd encode throughput (median of 3 trials of means; `max` =")
    A("best of the 3 trials). Echo throughput from `echo_sizes.csv`.\n")
    A("| corpus | best zstd MB/s (median) | config | best zstd MB/s (max trial) | Echo MB/s |")
    A("|---|---:|---|---:|---:|")
    for c, rs in bycorpus.items():
        b = max(rs, key=lambda r: f(r, "mb_per_s_median"))
        m = max(rs, key=lambda r: f(r, "mb_per_s_max"))
        cfg = f"L{b['level']} T{b['workers']} dict={int(b['dict_bytes'])//1024}K"
        es = esz.get(c, 0)
        # Echo MB/s from separate file if available
        em = echo_mbps().get(c, 0)
        A(f"| {c} | {f(b,'mb_per_s_median'):.2f} | {cfg} | {f(m,'mb_per_s_max'):.2f} | {em:.2f} |")
    A("")

    # ---- full config tables ----
    A("## 2. Full configuration sweep (size, total-with-dict, throughput)\n")
    A("Every row is a measured configuration. `dict=0K` means no dictionary.")
    A("`ok=1` means byte-exact round-trip verified.\n")
    for c, rs in bycorpus.items():
        A(f"### {c} ({i(rs[0],'raw_bytes'):,} B raw)\n")
        A("| level | T | dict B | frame B | frame+dict B | MB/s (median) | MB/s (max) | RT |")
        A("|---:|---:|---:|---:|---:|---:|---:|---:|")
        for r in sorted(rs, key=lambda r: (i(r, "dict_bytes"), i(r, "level"), i(r, "workers"))):
            A(f"| {r['level']} | {r['workers']} | {i(r,'dict_bytes'):,} | "
              f"{i(r,'compressed_bytes'):,} | {i(r,'total_bytes_with_dict'):,} | "
              f"{f(r,'mb_per_s_median'):.2f} | {f(r,'mb_per_s_max'):.2f} | {r['roundtrip_ok']} |")
        A("")

    with open(os.path.join(HERE, "RESULTS.md"), "w") as f:
        f.write("\n".join(md) + "\n")
    print(f"wrote RESULTS.md part 1 ({len(md)} lines)")

def echo_mbps():
    p = os.path.join(HERE, "echo_sizes.csv")
    if not os.path.exists(p): return {}
    with open(p) as f:
        return {r["corpus"]: float(r["mb_per_s"]) for r in csv.DictReader(f)}

if __name__ == "__main__":
    main()
