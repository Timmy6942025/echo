#!/usr/bin/env python3
"""Independent check of SPEC.md section 3.5 profile size numbers.
Runs each profile through ./echo enc and verifies byte-exact round-trip.
Does not modify core; all outputs go to this directory / /tmp.
"""
import os
import subprocess

CORE = "/home/timmy/echo"
TMP = "/home/timmy/echo/swarm/s43"
os.makedirs(TMP, exist_ok=True)

PROFILES = ["max", "fast", "lite", "raw", "auto", "byte", "lz", "lzs"]
CORPORA = [
    "telemetry.txt", "tele2.txt", "logs.txt", "json.txt", "csv.txt",
    "text.txt", "source.txt", "english.txt", "binary.bin", "random.bin",
]
NINE = [c for c in CORPORA if c != "random.bin"]


def enc(fn, profile):
    out = os.path.join(TMP, "p_" + profile + ".bin")
    subprocess.run([os.path.join(CORE, "echo"), "enc", fn, out, profile],
                   cwd=CORE, stdout=subprocess.DEVNULL,
                   stderr=subprocess.DEVNULL, check=True)
    return os.path.getsize(out)


print("=== Single-file profile sizes (bytes) ===")
print(f"{'profile':10}{'telemetry.txt':>15}{'text.txt':>12}{'random.bin':>12}")
for p in PROFILES:
    row = [p]
    for fn in ("telemetry.txt", "text.txt", "random.bin"):
        row.append(str(enc(fn, p)))
    print(f"{row[0]:10}{row[1]:>15}{row[2]:>12}{row[3]:>12}")

print()
print("=== 9-corpus totals (all except random.bin) ===")
for p in ("max", "fast", "lite"):
    total = 0
    for fn in NINE:
        total += enc(fn, p)
    print(f"{p:10}{total:>12}")

print()
print("=== encplz (2 threads) on telemetry.txt ===")
out = os.path.join(TMP, "encplz.bin")
subprocess.run([os.path.join(CORE, "echo"), "encplz", "telemetry.txt", out, "2"],
               cwd=CORE, stdout=subprocess.DEVNULL,
               stderr=subprocess.DEVNULL, check=True)
print(f"encplz    telemetry.txt {os.path.getsize(out):>12}")

print()
print("=== zstd -1 on telemetry.txt (SPEC text: 32,447 B) ===")
out = os.path.join(TMP, "zstd1.bin")
subprocess.run(["zstd", "-q", "-1", "-f", "-o", out, "telemetry.txt"],
               cwd=CORE, check=True)
print(f"zstd -1   telemetry.txt {os.path.getsize(out):>12}")

print()
print("=== Round-trip verification for every profile on telemetry.txt ===")
for p in PROFILES:
    src = os.path.join(CORE, "telemetry.txt")
    e = os.path.join(TMP, "p_" + p + ".bin")
    d = os.path.join(TMP, "rt_" + p + ".bin")
    subprocess.run([os.path.join(CORE, "echo"), "dec", e, d], cwd=CORE,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True)
    ok = open(src, "rb").read() == open(d, "rb").read()
    print(f"{p:10} round-trip {'OK' if ok else 'FAIL'}")
