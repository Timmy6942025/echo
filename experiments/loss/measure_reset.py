#!/usr/bin/env python3
"""Measure full model reset vs the experimental in-place reset."""
import json
import re
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parent
for src, out, extra in (("src", "reset_full", []),
                        ("src_imp", "reset_soft", ["-DSOFT"])):
    exe = ROOT / "work" / out
    subprocess.run(["gcc", "-O3", "-march=native", "-std=c11", *extra,
                    "-I" + src, "-o", str(exe),
                    str(ROOT / "reset_bench.c"),
                    str(ROOT / src / "echo.c"), "-lm"], check=True)
full = subprocess.run([str(ROOT / "work" / "reset_full")],
                      capture_output=True, text=True, check=True).stdout
soft = subprocess.run([str(ROOT / "work" / "reset_soft")],
                      capture_output=True, text=True, check=True).stdout
f = float(re.search(r"full_us=([0-9.]+)", full).group(1))
s = float(re.search(r"soft_us=([0-9.]+)", soft).group(1))
out = dict(full_us=f, soft_us=s, speedup=f / s)
(ROOT / "work" / "reset_bench.json").write_text(json.dumps(out, indent=2))
print(out)
