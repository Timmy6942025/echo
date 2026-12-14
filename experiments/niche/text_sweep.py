#!/usr/bin/env python3
"""Focused model sweep around the source.txt text profile.

Builds self-contained copies of the core with the given compile-time knobs,
measures exact sizes on five corpora, verifies byte-exact round trips, and
writes work/text_sweep.json. No core file is touched.
"""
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

BASE = {"MIXCTX": 32, "MIX_SHIFT": 12, "COUNT_LIMIT": 1023, "MATCH_MARGIN": 0}
CFGS = {
    "text0": BASE,
    "text_w16": {**BASE, "WCLAMP": 65536},
    "text_apm10": {**BASE, "APM_SHIFT": 10},
    "text_apm12": {**BASE, "APM_SHIFT": 12},
    "text_apm1s2": {**BASE, "APM1_SHIFT": 2},
    "text_vmax32": {**BASE, "MATCH_VMAX": 32},
    "text_apm10_w16": {**BASE, "APM_SHIFT": 10, "WCLAMP": 65536},
    "text_apm12_w16": {**BASE, "APM_SHIFT": 12, "WCLAMP": 65536},
}
CTX_OLD = "int mctx = ((cls << 2) | (p->pos & 3)) << 5 | (j << 2) | mstate;"
CTX_NEW = "int mctx = (j << 2) | mstate;"
IFNDEF = {
    "MIX_SHIFT": "ECHO_MIX_SHIFT",
    "COUNT_LIMIT": "ECHO_COUNT_LIMIT",
    "MATCH_MARGIN": "ECHO_MATCH_MARGIN",
    "WCLAMP": "ECHO_WCLAMP",
    "APM_SHIFT": "ECHO_APM_SHIFT",
    "APM1_SHIFT": "ECHO_APM1_SHIFT",
    "MATCH_VMAX": "ECHO_MATCH_VMAX",
}
CORPORA = ["source.txt", "telemetry.txt", "tele2.txt", "text.txt", "segments.bin"]


def build(name, cfg):
    d = VAR / name
    if d.exists():
        shutil.rmtree(d)
    d.mkdir()
    for f in SRC.iterdir():
        if f.suffix in (".c", ".h") or f.name == "Makefile":
            shutil.copy2(f, d / f.name)
    hh = d / "echo.h"
    t = hh.read_text()
    assert "#define ECHO_MIXCTX 256" in t
    hh.write_text(t.replace("#define ECHO_MIXCTX 256", "#define ECHO_MIXCTX 32", 1))
    ec = d / "echo.c"
    t = ec.read_text()
    assert CTX_OLD in t
    ec.write_text(t.replace(CTX_OLD, CTX_NEW, 1))
    env = os.environ.copy()
    env["CFLAGS"] = " ".join(f"-D{IFNDEF[k]}={v}" for k, v in cfg.items() if k in IFNDEF)
    r = subprocess.run(["make", "echo"], cwd=d, env=env,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if r.returncode:
        raise RuntimeError(r.stdout.decode()[-2000:])
    return d / "echo"


results = {}
for name, cfg in CFGS.items():
    exe = build(name, cfg)
    rec = {"cfg": cfg}
    for cn in CORPORA:
        corpus = M.SNAPSHOT / cn
        ef = M.WORK / f"tx_{name}_{cn}.bin"
        df = M.WORK / f"tx_{name}_{cn}.dec"
        subprocess.run([exe, "enc", corpus, ef, "max"], check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        ok = M.roundtrip(corpus, [exe, "dec", ef, df], df)
        assert ok, (name, cn)
        rec[cn] = {"size": ef.stat().st_size, "rt": ok}
    results[name] = rec
    print(name, " ".join(f"{cn}={rec[cn]['size']}" for cn in CORPORA), flush=True)

(ROOT / "work" / "text_sweep.json").write_text(json.dumps(results, indent=2))
print("wrote work/text_sweep.json")
