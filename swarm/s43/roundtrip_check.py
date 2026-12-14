#!/usr/bin/env python3
"""Correct per-profile round-trip check: encode -> decode -> compare immediately."""
import os
import subprocess

CORE = "/home/timmy/echo"
TMP = "/home/timmy/echo/swarm/s43"
PROFILES = ["max", "fast", "lite", "raw", "auto", "byte", "lz", "lzs"]

for p in PROFILES:
    e = os.path.join(TMP, "rt_check_" + p + ".enc")
    d = os.path.join(TMP, "rt_check_" + p + ".dec")
    subprocess.run([os.path.join(CORE, "echo"), "enc", "telemetry.txt", e, p],
                   cwd=CORE, stdout=subprocess.DEVNULL,
                   stderr=subprocess.DEVNULL, check=True)
    subprocess.run([os.path.join(CORE, "echo"), "dec", e, d], cwd=CORE,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True)
    src = open(os.path.join(CORE, "telemetry.txt"), "rb").read()
    out = open(d, "rb").read()
    print(f"{p:10} enc={os.path.getsize(e):>7} rt={'OK' if src == out else 'FAIL'}")
