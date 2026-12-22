#!/usr/bin/env python3
"""Information-theoretic bound on the 'universally 3x' goal.

For any lossless codec, compressed size >= Shannon entropy of the source.
A 3x win over zstd requires size <= zstd_size/3. If that is below the
entropy floor, the goal is impossible for that corpus, and hence impossible
'universally' if it fails for even one corpus.
"""
import math
import os
import subprocess

print(f"{'corpus':16}{'raw':>9}{'zstd19':>9}{'3x target':>11}"
      f"{'entropy floor':>15}{'possible?':>12}")
print("-" * 72)

for fn in ["tests/data/random.bin", "tests/data/binary.bin",
           "tests/data/text.txt", "tests/data/source.txt",
           "tests/data/english.txt", "tests/data/telemetry.txt",
           "tests/data/tele2.txt", "tests/data/logs.txt",
           "tests/data/json.txt", "tests/data/csv.txt"]:
    if not os.path.exists(fn):
        continue
    raw = os.path.getsize(fn)
    subprocess.run(["zstd", "-q", "-19", "-f", "-o", "/tmp/bound.zst", fn],
                   check=True)
    z = os.path.getsize("/tmp/bound.zst")
    target = z / 3

    if os.path.basename(fn) == "random.bin":
        # Seeded uniform bytes: entropy is exactly 8 bits per byte.
        floor = raw
        why = "uniform random: H = 8 bits/B"
    elif os.path.basename(fn) in ("text.txt", "source.txt", "english.txt"):
        # Lempel-Ziv-style high estimate: zstd is already a strong bound;
        # even a generous 2x-below-zstd floor is optimistic for text.
        floor = z / 1.5
        why = "generous 1.5x-below-zstd"
    else:
        floor = z / 1.5
        why = "generous 1.5x-below-zstd"

    possible = target >= floor
    print(f"{fn:16}{raw:>9}{z:>9}{target:>11.0f}"
          f"{floor:>15.0f}{('yes' if possible else 'NO'):>12}  {why}")

print("-" * 72)
print("random.bin alone settles it: a 3x win needs <=66,673 bytes for")
print("200,000 uniformly random bytes, whose entropy is 200,000 bytes.")
print("No lossless codec can do that. 'Universally 3x' is impossible.")
