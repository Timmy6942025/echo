#!/usr/bin/env python3
"""Replica of cli.c's auto-profile 16-bit delta score, to find inputs whose
score sits exactly on the 0.9 decision boundary (a potential -Ofast FP hazard)."""
from pathlib import Path

ROOT = Path(__file__).resolve().parent
for p in sorted((ROOT / "inputs").iterdir()):
    if not p.is_file():
        continue
    b = p.read_bytes()
    n = len(b)
    if n < 4 or (n & 1):
        print(f"{p.name:32s} n={n:8d} (skipped: odd/too short)")
        continue
    lim = n if n < 8192 else 8192
    best = 0.0
    best_st = 0
    for st in (1, 2, 4):
        step = st * 2
        small = total = 0
        for i in range(step, lim - 1, 2):
            if (i // 2) % st == 0:
                pv = b[i - step] | (b[i - step + 1] << 8)
                cv = b[i] | (b[i + 1] << 8)
                d = cv - pv
                if d > 32767: d -= 65536
                if d < -32768: d += 65536
                if -2 <= d <= 2: small += 1
                total += 1
        score = small / total if total else 0.0
        if score > best:
            best, best_st = score, st
    flag = "  <-- BOUNDARY" if best == 0.9 else ""
    print(f"{p.name:32s} n={n:8d} best_score={best:.12f} st={best_st}{flag}")
