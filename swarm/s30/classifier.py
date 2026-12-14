#!/usr/bin/env python3
"""4KB-sample auto profile classifier for Echo.

Reads at most 4096 bytes, extracts cheap deterministic features, classifies the
input into one of five families, and returns the Echo profile that gives the
best size/speed trade-off for that family.

Candidate profiles: max, numeric, byte, lz, lzs, raw.
Families: text, binary (ELF), csv (structured), sensor (streams), incompressible.

This module is self-contained: it does not import or modify the Echo core.
"""
from __future__ import annotations

import math

SAMPLE_BYTES = 4096

# Profiles used by the driver (exact CLI spellings accepted by ./echo enc).
PROFILES = ("max", "numeric", "byte", "lz", "lzs", "raw")


def extract_features(sample: bytes) -> dict:
    """Compute integer/cheap-float features from a <=4KB sample."""
    n = len(sample)
    if n == 0:
        return dict(n=0, H=0.0, printable=0.0, digit=0.0, letter=0.0,
                    delim=0.0, brace=0.0, zero=0.0, high=0.0, uniq=0,
                    gram=0.0, d16=0.0, elf=False)

    hist = [0] * 256
    for b in sample:
        hist[b] += 1

    # Shannon entropy (bits/byte). One pass over 256 bins, no libm dependency
    # in the caller; math.log2 is fine here (classification is off the hot path).
    H = 0.0
    for c in hist:
        if c:
            p = c / n
            H -= p * math.log2(p)

    printable = sum(c for b, c in enumerate(hist)
                    if 0x20 <= b <= 0x7E or b in (9, 10, 13)) / n
    digit = sum(hist[b] for b in range(0x30, 0x3A)) / n
    letter = sum(c for b, c in enumerate(hist)
                 if 0x41 <= b <= 0x5A or 0x61 <= b <= 0x7A) / n
    delim = (hist[44] + hist[59] + hist[9]) / n          # ',' ';' TAB
    brace = (hist[0x7B] + hist[0x7D] + hist[0x5B] + hist[0x5D] +
             hist[0x22]) / n                             # {} [] "
    zero = hist[0] / n
    high = sum(c for b, c in enumerate(hist) if b >= 0x80) / n
    uniq = sum(1 for c in hist if c)
    gram = len({sample[i:i + 4] for i in range(0, n - 3, 4)}) / max(1, (n - 3) // 4)

    # Fraction of 16-bit LE neighbours whose delta is in [-2, 2].  Detects the
    # smooth integer streams the `numeric` profile is designed for.
    small = total = 0
    for i in range(2, n - 1, 2):
        pv = sample[i - 2] | (sample[i - 1] << 8)
        cv = sample[i] | (sample[i + 1] << 8)
        d = cv - pv
        if d > 32767:
            d -= 65536
        elif d < -32768:
            d += 65536
        if -2 <= d <= 2:
            small += 1
        total += 1
    d16 = small / total if total else 0.0

    return dict(n=n, H=H, printable=printable, digit=digit, letter=letter,
                delim=delim, brace=brace, zero=zero, high=high,
                uniq=uniq, gram=gram, d16=d16, elf=sample[:4] == b"\x7fELF")


def classify(sample: bytes) -> tuple[str, str, dict]:
    """Return (family, profile, features) using only the supplied sample."""
    f = extract_features(sample)
    if f["n"] < 256:
        return "tiny", "raw", f

    # 1. ELF / executable images: large zero runs, very low printable ratio.
    if f["elf"] or (f["printable"] < 0.55 and f["zero"] > 0.15 and f["H"] < 5.5):
        return "binary", "lzs", f

    # 2. Incompressible: entropy near 8 and almost no repeated 4-byte grams.
    if f["H"] > 7.0 or (f["gram"] > 0.95 and f["uniq"] > 200):
        return "incompressible", "raw", f

    # 3. Raw smooth numeric stream (16-bit LE small deltas) -> numeric coder.
    if f["d16"] > 0.5 and f["printable"] < 0.5:
        return "sensor", "numeric", f

    # 4. Dense structured CSV: digits dominate, letters almost absent.
    if f["digit"] > 0.5 and f["letter"] < 0.2 and f["delim"] > 0.05:
        return "csv", "byte", f

    # 5. JSON / brace-heavy records are text, not CSV.
    if f["brace"] > 0.15:
        return "text", "lz", f

    # 6. Sensor telemetry text (key=value / sensor,id fields).
    if f["delim"] > 0.03 and f["digit"] > 0.2 and f["letter"] > 0.25:
        return "sensor", "byte", f

    # 7. Prose, source code, logs.
    return "text", "lz", f


def sample_file(path: str, n: int = SAMPLE_BYTES) -> bytes:
    with open(path, "rb") as fh:
        return fh.read(n)
