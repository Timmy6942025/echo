#!/usr/bin/env python3
"""Compare byte-identical compressed output across all build profiles."""
import hashlib
import os
from pathlib import Path

D = Path(__file__).resolve().parent
BUILDS = ["gcc-O0", "gcc-O2", "gcc-O3", "gcc-O3-native", "gcc-Os",
          "clang-O2", "clang-O3-native", "gcc-O2-fastmath"]
CORPORA = ["english.txt", "source.txt", "json.txt", "num_walk_pm1.bin", "random.bin"]
PROFILES = ["max", "fast", "lite", "numeric", "raw", "auto"]

rows = []
mismatch = 0
for c in CORPORA:
    for p in PROFILES:
        hashes = {}
        sizes = {}
        for b in BUILDS:
            f = D / "enc" / b / f"{c}.{p}.echo"
            if not f.exists():
                hashes[b] = "MISSING"
                sizes[b] = -1
                continue
            data = f.read_bytes()
            hashes[b] = hashlib.sha256(data).hexdigest()
            sizes[b] = len(data)
        distinct = sorted(set(hashes.values()))
        ok = len(distinct) == 1
        if not ok:
            mismatch += 1
        rows.append((c, p, ok, hashes, sizes))

with (D / "logs" / "determinism.tsv").open("w") as f:
    f.write("corpus\tprofile\tall_identical\t" + "\t".join(BUILDS) + "\n")
    for c, p, ok, h, s in rows:
        f.write(f"{c}\t{p}\t{ok}\t" + "\t".join(h[b] for b in BUILDS) + "\n")

with (D / "logs" / "sizes.tsv").open("w") as f:
    f.write("corpus\tprofile\t" + "\t".join(BUILDS) + "\n")
    for c, p, ok, h, s in rows:
        f.write(f"{c}\t{p}\t" + "\t".join(str(s[b]) for b in BUILDS) + "\n")

lines = []
lines.append(f"Comparisons: {len(rows)} (corpus x profile)")
lines.append(f"All-byte-identical: {sum(1 for r in rows if r[2])}/{len(rows)}")
lines.append(f"Mismatches: {mismatch}")
for c, p, ok, h, s in rows:
    if not ok:
        groups = {}
        for b in BUILDS:
            groups.setdefault(h[b], []).append(b)
        lines.append(f"MISMATCH {c}/{p}: " + " | ".join(
            ",".join(v) + "=" + k[:16] for k, v in groups.items()))
# Fast-math-specific differences
fm = [f"{c}/{p}" for c, p, ok, h, s in rows
      if h["gcc-O2-fastmath"] != h["gcc-O2"]]
lines.append(f"fast-math differs from gcc-O2 on {len(fm)}/{len(rows)}: {', '.join(fm) or 'none'}")
# Native-specific differences
nt = [f"{c}/{p}" for c, p, ok, h, s in rows
      if h["gcc-O3-native"] != h["gcc-O2"]]
lines.append(f"gcc-O3-native differs from gcc-O2 on {len(nt)}/{len(rows)}: {', '.join(nt) or 'none'}")
(D / "logs" / "determinism-summary.txt").write_text("\n".join(lines) + "\n")
print("\n".join(lines))
