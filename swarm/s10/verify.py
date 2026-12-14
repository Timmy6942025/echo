#!/usr/bin/env python3
"""Byte-exact verification: opt vs base encoded output and decode round trips."""
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
BASE = str(HERE / "echo_base")
OPT = str(HERE / "echo_opt")
SIZES = ["1k", "16k", "64k", "177k", "400k"]
PROFILES = ["byte", "lz", "raw", "autofast", "auto", "numeric", "max", "fast", "lite"]
OUT = HERE / "out" / "verify"
OUT.mkdir(parents=True, exist_ok=True)


def run(binary, args):
    r = subprocess.run([binary] + args, stdout=subprocess.DEVNULL,
                       stderr=subprocess.PIPE)
    if r.returncode != 0:
        raise RuntimeError(f"failed {binary} {args}: {r.stderr!r}")
    return r.stderr


def enc(binary, inp, out, prof):
    run(binary, ["enc", str(HERE / f"in_{inp}.bin"), str(out), prof])


def dec(binary, inp, out):
    return run(binary, ["dec", str(inp), str(out)])


fails = 0
checks = 0
for sz in SIZES:
    orig = (HERE / f"in_{sz}.bin").read_bytes()
    for prof in PROFILES:
        b_enc, o_enc = OUT / f"b_{sz}_{prof}.enc", OUT / f"o_{sz}_{prof}.enc"
        enc(BASE, sz, b_enc, prof)
        enc(OPT, sz, o_enc, prof)
        b, o = b_enc.read_bytes(), o_enc.read_bytes()
        checks += 1
        if b != o:
            print(f"FAIL enc mismatch {sz}/{prof}: base={len(b)} opt={len(o)}")
            fails += 1
            continue
        for binary, tag in ((BASE, "base"), (OPT, "opt")):
            d = OUT / f"{tag}_{sz}_{prof}.dec"
            dec(binary, o_enc, d)
            checks += 1
            if d.read_bytes() != orig:
                print(f"FAIL roundtrip {tag} {sz}/{prof}")
                fails += 1
print(f"checks={checks} failures={fails}")
sys.exit(1 if fails else 0)
