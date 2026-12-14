#!/usr/bin/env python3
"""Deterministic 4 MiB mixed machine-data corpus for the s35 benchmark.

Built only from corpora already shipped with Echo, so the measurement is
reproducible from the repository alone.  The mix is deliberately compressible
(telemetry / logs / JSON / source) to exercise both coders meaningfully.
"""
from pathlib import Path

CORE = Path(__file__).resolve().parent.parent.parent          # /home/timmy/echo
OUT = Path(__file__).resolve().parent / "data" / "4mb.bin"
PARTS = ["telemetry.txt", "logs.txt", "json.txt", "source.txt", "text.txt"]

TARGET = 4 * 1024 * 1024
data = bytearray()
for name in PARTS:
    p = CORE / name
    if p.exists():
        data += p.read_bytes()
if not data:
    raise SystemExit("no source corpora found")

# Repeat the mix until exactly 4 MiB, then truncate.
out = bytearray()
while len(out) < TARGET:
    out += data[: TARGET - len(out)]
assert len(out) == TARGET
OUT.parent.mkdir(parents=True, exist_ok=True)
OUT.write_bytes(out)
print(f"wrote {OUT} ({len(out)} bytes, mix={','.join(PARTS)})")
