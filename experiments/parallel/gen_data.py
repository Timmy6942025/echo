#!/usr/bin/env python3
"""Deterministic 4-8 MB corpora for the parallel-Echo experiment.

Each output is a plain concatenation of the existing corpora in /home/timmy/echo.
No randomness is used; run order is fixed so results are reproducible.
"""
import os
from pathlib import Path

SRC = Path("/home/timmy/echo")
OUT = Path("/home/timmy/echo/experiments/parallel/data")
OUT.mkdir(parents=True, exist_ok=True)

RECIPES = {
    "telemetry.txt": [("telemetry.txt", 24)],
    "tele2.txt": [("tele2.txt", 12)],
    "text.txt": [("text.txt", 1), ("english.txt", 1), ("source.txt", 1),
                 ("csv.txt", 1), ("json.txt", 1), ("logs.txt", 1),
                 ("text.txt", 1), ("english.txt", 1), ("source.txt", 1),
                 ("csv.txt", 1), ("json.txt", 1), ("logs.txt", 1)],
    "binary.bin": [("binary.bin", 1), ("bitstream.bin", 1), ("numeric.bin", 1),
                   ("segments.bin", 1), ("walk16.bin", 1), ("random.bin", 1),
                   ("binary.bin", 1), ("bitstream.bin", 1), ("numeric.bin", 1),
                   ("segments.bin", 1), ("walk16.bin", 1), ("random.bin", 1)],
}

for name, parts in RECIPES.items():
    dst = OUT / name
    with open(dst, "wb") as w:
        for src, count in parts:
            data = (SRC / src).read_bytes()
            for _ in range(count):
                w.write(data)
    print(f"{dst}: {dst.stat().st_size} bytes  <- " +
          ", ".join(f"{s}x{n}" for s, n in parts))
