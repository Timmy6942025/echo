#!/usr/bin/env python3
"""Byte-exact round-trip checks for echo_exp across sizes and profiles."""
import os, random, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
EXE = os.path.join(HERE, "echo_exp")
WORK = "/tmp/opencode/echo_exp_verify"
os.makedirs(WORK, exist_ok=True)


def rt(data, profile, tag):
    src = os.path.join(WORK, tag + ".in")
    enc = os.path.join(WORK, tag + ".enc")
    dec = os.path.join(WORK, tag + ".dec")
    with open(src, "wb") as f:
        f.write(data)
    cmd = [EXE, "enc", src, enc]
    if profile != "max":
        cmd.append(profile)
    subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL,
                   stderr=subprocess.DEVNULL)
    subprocess.run([EXE, "dec", enc, dec], check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    with open(dec, "rb") as f:
        got = f.read()
    if got != data:
        print(f"FAIL {tag}: {len(data)} -> {os.path.getsize(enc)} "
              f"round trip mismatch")
        sys.exit(1)
    return os.path.getsize(enc)


def main():
    rng = random.Random(1234567)
    cases = []
    for n in (0, 1, 2, 3, 7, 15, 16, 17, 255, 256, 4095, 4096, 65535):
        cases.append((f"rnd{n}", bytes(rng.randrange(256) for _ in range(n))))
    # Structured 16-bit walk data at several lengths.
    for n in (2, 20, 200, 2000, 20000):
        v = 30001
        vals = []
        for i in range(n):
            vals.append(v & 0xFFFF)
            v += rng.choice((-1, 1))
        b = bytearray()
        for x in vals:
            b += bytes((x & 0xFF, x >> 8))
        cases.append((f"walk{n}", bytes(b)))
    for prof in ("max", "fast", "lite"):
        for tag, data in cases:
            sz = rt(data, prof, f"{tag}_{prof}")
        print(f"profile {prof}: {len(cases)} round trips OK")
    # Real corpora at max profile.
    root = os.path.dirname(HERE)
    for name in ("walk16.bin", "telemetry.txt", "tele2.txt", "json.txt",
                 "text.txt", "logs.txt", "csv.txt"):
        data = open(os.path.join(root, name), "rb").read()
        sz = rt(data, "max", "real_" + name)
        print(f"{name:16} {len(data):>8} -> {sz:>8} OK")


if __name__ == "__main__":
    main()
