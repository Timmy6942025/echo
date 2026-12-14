#!/usr/bin/env python3
"""Prepare all corpora plus deterministic fuzz inputs for the determinism audit."""
import os
import random
import shutil
from pathlib import Path

ROOT = Path(__file__).resolve().parent
CORE = ROOT.parent.parent          # /home/timmy/echo
INS = ROOT / "inputs"
INS.mkdir(exist_ok=True)

# --- all corpus files present in the core tree (flat, top-level data files) ---
CORPORA = [
    "binary.bin", "bitstream.bin", "csv.txt", "english.txt", "json.txt",
    "logs.txt", "numeric.bin", "num_multisensor.bin", "num_sine_noise.bin",
    "num_staircase.bin", "num_walk_pm1.bin", "num_walk_pm2.bin",
    "random.bin", "segments.bin", "source.txt", "tele2.txt",
    "telemetry.txt", "text.txt", "walk16.bin",
]
for name in CORPORA:
    src = CORE / name
    if src.exists():
        shutil.copyfile(src, INS / name)
    else:
        print("MISSING CORPUS:", name)

# --- deterministic fuzz inputs ---
rng = random.Random(20261129)  # fixed seed => reproducible

def emit(name, data):
    (INS / name).write_bytes(data)

emit("fuzz_empty.bin", b"")                       # 0 bytes
emit("fuzz_1B.bin", b"\x41")                      # exactly 1 byte

# odd lengths around important code thresholds
ODD_LENGTHS = [3, 5, 7, 9, 15, 17, 31, 33, 63, 65, 127, 129,
               255, 257, 511, 513, 1023, 1025, 2047, 2049,
               4095, 4097, 8191, 8193, 16383, 16385]
for n in ODD_LENGTHS:
    emit(f"fuzz_rand_odd{n}.bin", bytes(rng.randrange(256) for _ in range(n)))

# structured odd-length edge cases
emit("fuzz_zeros_odd.bin", bytes(1023))
emit("fuzz_ff_odd.bin", b"\xff" * 1023)
emit("fuzz_alt_odd.bin", bytes((i & 1) for i in range(1023)))
emit("fuzz_incr_odd.bin", bytes(i & 0xFF for i in range(1023)))
emit("fuzz_period3_odd.bin", bytes((i % 3) for i in range(1023)))
emit("fuzz_lowdelta16_odd.bin",
     bytes(b for i in range(0, 1024, 2)
           for b in ((i // 2) & 0xFF, ((i // 2) >> 8) & 0xFF))[:1023])

files = sorted(p for p in INS.iterdir() if p.is_file())
print(f"prepared {len(files)} input files ({len(CORPORA)} corpora, "
      f"{len(files)-len(CORPORA)} fuzz) into {INS}")
for p in files:
    print(f"  {p.name:32s} {p.stat().st_size:>8d} bytes")
