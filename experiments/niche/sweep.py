#!/usr/bin/env python3
"""Compile-time model sweep on a private copy of the core. Measures exact
compressed sizes (deterministic) on source.txt and segments.bin, with
byte-exact round trips. No core file is touched."""
import json
import os
import shutil
import subprocess
from pathlib import Path

import measure as M

ROOT = M.ROOT
SRC = ROOT / "src"
VAR = ROOT / "variants"
VAR.mkdir(exist_ok=True)

CONFIGS = {
    "base": {},
    "mix32_cl1023_m0_s12": {"MIXCTX": 32, "MIX_SHIFT": 12, "COUNT_LIMIT": 1023, "MATCH_MARGIN": 0},
    "mix32_s11": {"MIXCTX": 32, "MIX_SHIFT": 11},
    "mix64_s11": {"MIXCTX": 64, "MIX_SHIFT": 11},
    "mix128_s11": {"MIXCTX": 128, "MIX_SHIFT": 11},
    "mix256_s12": {"MIX_SHIFT": 12},
    "mix256_s10": {"MIX_SHIFT": 10},
    "cl1023": {"COUNT_LIMIT": 1023},
    "margin0": {"MATCH_MARGIN": 0},
    "wclamp16": {"WCLAMP": 65536},
    "apm1s2": {"APM1_SHIFT": 2},
    "mix64_cl1023": {"MIXCTX": 64, "COUNT_LIMIT": 1023},
    "mix32_cl1023": {"MIXCTX": 32, "COUNT_LIMIT": 1023},
    "mix32_cl1023_m0_s11": {"MIXCTX": 32, "COUNT_LIMIT": 1023, "MATCH_MARGIN": 0, "MIX_SHIFT": 11},
}

# Defines that are unconditional in echo.h (edit the copy).
HEADER_EDITS = {
    "MIXCTX": ("#define ECHO_MIXCTX 256", "#define ECHO_MIXCTX {}"),
}
# The mixer-context formula must agree with the table size.
CTX_FORMULA_OLD = "int mctx = ((cls << 2) | (p->pos & 3)) << 5 | (j << 2) | mstate;"
CTX_FORMULA = {
    32: "int mctx = (j << 2) | mstate;",
    64: "int mctx = ((p->pos & 1) << 5) | (j << 2) | mstate;",
    128: "int mctx = (((cls << 1) | (p->pos & 3)) << 5) | (j << 2) | mstate;",
    256: CTX_FORMULA_OLD,
}
# Defines guarded by #ifndef (pass via -D).
IFNDEF = {
    "MIX_SHIFT": "ECHO_MIX_SHIFT",
    "COUNT_LIMIT": "ECHO_COUNT_LIMIT",
    "MATCH_MARGIN": "ECHO_MATCH_MARGIN",
    "WCLAMP": "ECHO_WCLAMP",
    "APM1_SHIFT": "ECHO_APM1_SHIFT",
}

CORPORA = ["source.txt", "segments.bin"]

def build(name, cfg):
    d = VAR / name
    if d.exists():
        shutil.rmtree(d)
    d.mkdir()
    for f in SRC.iterdir():
        if f.suffix in (".c", ".h") or f.name == "Makefile":
            shutil.copy2(f, d / f.name)
    hh = d / "echo.h"
    txt = hh.read_text()
    for k, (old, new) in HEADER_EDITS.items():
        if k in cfg:
            assert old in txt, (name, k)
            txt = txt.replace(old, new.format(cfg[k]), 1)
    hh.write_text(txt)
    if "MIXCTX" in cfg:
        ec = d / "echo.c"
        et = ec.read_text()
        assert CTX_FORMULA_OLD in et, name
        ec.write_text(et.replace(CTX_FORMULA_OLD, CTX_FORMULA[cfg["MIXCTX"]], 1))
    defs = [f"-D{IFNDEF[k]}={v}" for k, v in cfg.items() if k in IFNDEF]
    env = os.environ.copy()
    env["CFLAGS"] = " ".join(defs)
    r = subprocess.run(["make", "echo"], cwd=d, env=env,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if r.returncode:
        print(r.stdout.decode()[-2000:])
        raise RuntimeError(f"build failed {name}")
    return d / "echo"

results = {}
for name, cfg in CONFIGS.items():
    exe = build(name, cfg)
    rec = {}
    for cn in CORPORA:
        corpus = M.SNAPSHOT / cn
        ef = M.WORK / f"sw_{name}_{cn}.bin"
        df = M.WORK / f"sw_{name}_{cn}.dec"
        cmd = [exe, "enc", corpus, ef, "max"]
        subprocess.run([str(c) for c in cmd], stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL, check=True)
        ok = M.roundtrip(corpus, [exe, "dec", ef, df], df)
        rec[cn] = {"size": ef.stat().st_size, "rt": ok}
        if not ok:
            raise RuntimeError(f"roundtrip failed {name} {cn}")
    results[name] = {"cfg": cfg, **rec}
    print(f"{name:24s} source={rec['source.txt']['size']:7d}  segments={rec['segments.bin']['size']:7d}", flush=True)

(ROOT / "work" / "sweep.json").write_text(json.dumps(results, indent=2))
print("wrote work/sweep.json")
