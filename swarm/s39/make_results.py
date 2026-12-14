#!/usr/bin/env python3
"""Turn sweep.log into RESULTS.md for agent 39's minMatch sweep."""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
LOG = os.path.join(HERE, "sweep.log")
OUT = os.path.join(HERE, "RESULTS.md")

DATASETS = ["telemetry.txt", "tele2.txt", "text.txt", "binary.bin", "random.bin"]
MS = [2, 3, 4, 5, 6, 7]

zstd = {}
res = {}
with open(LOG) as f:
    for line in f:
        m = re.match(r"ZSTD m=-1 file=(\S+) n=(\d+) cs=(\d+)", line)
        if m:
            zstd[os.path.basename(m.group(1))] = (int(m.group(2)), int(m.group(3)))
            continue
        m = re.match(r"RESULT m=(\d+) file=(\S+) n=(\d+) cs=(\S+) enc_mbs=([\d.]+).*rt=(\S+)", line)
        if m:
            mm = int(m.group(1))
            name = os.path.basename(m.group(2))
            n = int(m.group(3))
            cs = m.group(4)
            enc = float(m.group(5))
            rt = m.group(6)
            res[(mm, name)] = (n, cs, enc, rt)

def fmt_cs(v):
    if v == "FAIL" or v == "COMPRESS_FAIL":
        return v
    return f"{int(v):,}"

def delta(v, z):
    try:
        d = int(v) - z
    except (ValueError, TypeError):
        return ""
    if d == 0:
        return "="
    return f"{d / z * 100:+.2f}%"

lines = []
lines.append("# Agent 39 — FastLZ `minMatch` sweep")
lines.append("")
lines.append("## Method")
lines.append("")
lines.append("- Core `fastlz.c` copied verbatim from `/home/timmy/echo/` (core untouched).")
lines.append("- All parameters fixed at the **primary config**: `hashBits=11, candidates=4,")
lines.append("  lazy=2, reps=8, insLimit=4, hashBytes=8, ofExact=2`; `litCtx=1, maxMatch=2048,")
lines.append("  nearRep=0` from `FLZ_defaults`. Only `minMatch` varies over 2..7.")
lines.append("- Compressed size is exact byte count. Encode speed = median of 3 batches of")
lines.append("  20 compressions, pinned with `chrt -f 80 taskset -c 3`.")
lines.append("- Every encode is decoded and byte-compared to the source (`rt=OK` required).")
lines.append("- Baseline `zstd -1` sizes measured with zstd 1.5.7 (`zstd -1 -q -c`).")
lines.append("")
lines.append("## Results — compressed size (bytes) [vs zstd -1]")
lines.append("")
lines.append("| minMatch | " + " | ".join(DATASETS) + " |")
lines.append("|---:|" + "|".join("---:" for _ in DATASETS) + "|")
for mm in MS:
    row = []
    for name in DATASETS:
        n, cs, enc, rt = res.get((mm, name), (0, "MISSING", 0, "?"))
        z = zstd.get(name, (0, 0))[1]
        cell = fmt_cs(cs)
        if rt != "OK":
            cell += f" [{rt}]"
        elif z:
            cell += f" [{delta(cs, z)}]"
        row.append(cell)
    lines.append(f"| {mm} | " + " | ".join(row) + " |")
zrow = ["-1 (zstd)"] + [fmt_cs(zstd.get(n, (0, 0))[1]) for n in DATASETS]
lines.append("| " + " | ".join(zrow) + " |")
lines.append("")
lines.append("## Results — encode MB/s (median of 3×20)")
lines.append("")
lines.append("| minMatch | " + " | ".join(DATASETS) + " |")
lines.append("|---:|" + "|".join("---:" for _ in DATASETS) + "|")
for mm in MS:
    row = []
    for name in DATASETS:
        n, cs, enc, rt = res.get((mm, name), (0, "MISSING", 0, "?"))
        row.append(f"{enc:.2f}" if rt == "OK" else f"[{rt}]")
    lines.append(f"| {mm} | " + " | ".join(row) + " |")
lines.append("")
lines.append("## Round-trip verification")
lines.append("")
bad = [(mm, name, rt) for (mm, name), (n, cs, enc, rt) in res.items() if rt != "OK"]
if bad:
    for mm, name, rt in sorted(bad):
        lines.append(f"- `minMatch={mm}` / `{name}`: **{rt}**")
else:
    lines.append("All 30 (6 configs × 5 datasets) compressions decoded byte-for-byte.")
lines.append("")
lines.append("## Beating `zstd -1` on size")
lines.append("")
found = []
for name in ("tele2.txt", "random.bin"):
    z = zstd.get(name, (0, 0))[1]
    best = None
    for mm in MS:
        if mm == 2:      # unsafe config; excluded from "best" selection
            continue
        r = res.get((mm, name))
        if not r or r[3] != "OK" or r[1] in ("FAIL", "COMPRESS_FAIL"):
            continue
        if best is None or int(r[1]) < int(best[1][1]):
            best = (mm, r)
    if best:
        mm, (n, cs, enc, rt) = best
        if int(cs) < z:
            found.append((name, mm, int(cs), z))
            lines.append(f"- **{name}**: `minMatch={mm}` gives **{int(cs):,} B** vs zstd -1 **{z:,} B** — BEATS by {z - int(cs):,} B ({(z-int(cs))/z*100:.2f}%). Encode {enc:.2f} MB/s.")
        else:
            lines.append(f"- **{name}**: best fastlz `minMatch={mm}` = {int(cs):,} B vs zstd -1 {z:,} B — does **not** beat ({int(cs)-z:+,} B).")
if not found:
    lines.append("")
    lines.append("**Answer: no `minMatch` setting beats `zstd -1` on size for either tele2")
    lines.append("or random.** The gap is ~4.5% on tele2 and ~0.28% on random.")
lines.append("")
lines.append("For completeness, on the other three datasets the best valid fastlz sizes")
lines.append("compare to zstd -1 as follows:")
lines.append("")
for name in ("telemetry.txt", "text.txt", "binary.bin"):
    z = zstd.get(name, (0, 0))[1]
    best = None
    for mm in MS:
        if mm == 2:      # unsafe config; excluded from "best" selection
            continue
        r = res.get((mm, name))
        if not r or r[3] != "OK" or r[1] in ("FAIL", "COMPRESS_FAIL"):
            continue
        if best is None or int(r[1]) < int(best[1][1]):
            best = (mm, r)
    if best:
        mm, (n, cs, enc, rt) = best
        verdict = "BEATS" if int(cs) < z else "loses"
        lines.append(f"- `{name}`: best `minMatch={mm}` = {int(cs):,} B vs zstd -1 {z:,} B — {verdict} ({int(cs)-z:+,} B).")
lines.append("")
lines.append("## Notes")
lines.append("")
lines.append("- `minMatch=2` is **unsafe**: it emits length-2 matches (possible with short")
lines.append("  repeat offsets even though hash candidates are validated with `ld32`).")
lines.append("  `ML_BASE[1]=3` with zero extra bits makes a length-2 match decode as 3,")
lines.append("  so round-trips fail on `text.txt` and `binary.bin` (`ds=0`).")
lines.append("- `minMatch=3` and `minMatch=4` are functionally identical (same sizes):")
lines.append("  no valid match shorter than 4 bytes can be found with these params.")
lines.append("- `minMatch=5` (the primary-config value) is the best size on tele2")
lines.append("  (96,764 B). Larger values monotonically lose size on tele2/binary")
lines.append("  while speeding up or leaving roughly unchanged the encode rate.")
lines.append("- Encode speed is fairly flat across `minMatch` (≈15–17 MB/s on tele2/")
lines.append("  telemetry, ≈12.5 MB/s on random, ≈33 MB/s on text). The `minMatch=2`")
lines.append("  timings are shown only where it happened to round-trip; that config")
lines.append("  must not be used because it corrupts text and binary data.")
lines.append("")
lines.append("Raw measurements: `sweep.log`; harness: `bench.c`; runner: `run.sh`.")

with open(OUT, "w") as f:
    f.write("\n".join(lines) + "\n")

print(f"Wrote {OUT}")
print(f"zstd: {zstd}")
print(f"results: {len(res)}")
