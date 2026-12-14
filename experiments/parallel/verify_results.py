#!/usr/bin/env python3
"""Independent sanity checks on the benchmark artifacts (no core edits)."""
import json
from pathlib import Path

HERE = Path(__file__).resolve().parent
R = json.loads((HERE / "results.json").read_text())
errors = []

# Every Echo run and every cross-thread decode must be byte-exact.
for name, rec in R["files"].items():
    for cfg, r in rec["echo"].items():
        if r.get("ok") != 1:
            errors.append(f"{name}/{cfg}: round-trip ok={r.get('ok')}")
        x = r.get("cross_t1")
        if x is not None and x.get("ok") != 1:
            errors.append(f"{name}/{cfg}: cross-thread decode ok={x.get('ok')}")
    for t in ("t1", "t4"):
        z = rec["zstd"][t]
        if z["compressed"] > rec["size"] + 64:
            errors.append(f"{name}/zstd-{t}: implausible size {z['compressed']}")

    # Container header must agree with measured compressed size.
    for cfg in ("fresh4", "warmbits4", "checkpoint4"):
        p = HERE / "out" / f"{name}.p_{cfg}"
        b = p.read_bytes()
        n = int.from_bytes(b[8:12], "little")
        total = int.from_bytes(b[12:20], "little")
        warm = int.from_bytes(b[20:28], "little")
        if b[:4] != b"PECH" or n != 4 or total != rec["size"]:
            errors.append(f"{name}/{cfg}: bad header")
        off = 28 + 8 * n
        for i in range(n):
            clen = int.from_bytes(b[28 + 8 * i:36 + 8 * i], "little")
            off += clen
        if off != len(b):
            errors.append(f"{name}/{cfg}: block lengths sum to {off}, file is {len(b)}")
        if cfg == "fresh4" and warm != 0:
            errors.append(f"{name}/fresh4: warm={warm}")

print(f"checked {len(R['files'])} files")
if errors:
    print("FAIL:")
    for e in errors:
        print(" -", e)
    raise SystemExit(1)
print("PASS: all round-trips, cross-thread decodes and container headers valid")
