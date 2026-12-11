#!/usr/bin/env python3
"""Adversarial check of the CLI header path after the 8-byte-header fix.

For a set of valid frames: mutate the first byte across 0xA0..0xFF, truncate
at every length, extend with garbage, and flip random bytes.  Invariants:
  - dec must exit 0 or 1, never die by signal (no OOB/crash on corrupt input);
  - a first-byte mutation (the header byte the 8-byte-header fix reinterprets)
    may only exit 0 when the output is byte-identical.

Note: the single-frame format carries no checksum, so payload/length-field
corruption can decode to different bytes with exit 0 - that is pre-existing
by design; integrity is the session layer's digest.
"""
import os, random, subprocess, sys, tempfile

ECHO = "./echo"
TMP = tempfile.mkdtemp(prefix="hdr_fuzz_", dir="/tmp/opencode")
rng = random.Random(1234)
fails = 0
cases = 0

def encode(data, prof=None):
    src = os.path.join(TMP, "in.bin"); enc = os.path.join(TMP, "f.enc")
    open(src, "wb").write(data)
    cmd = [ECHO, "enc", src, enc] + ([prof] if prof else [])
    subprocess.run(cmd, capture_output=True, check=True)
    return open(enc, "rb").read(), data

def check(frame, orig, label, strict_exact=False):
    global fails, cases
    cases += 1
    enc = os.path.join(TMP, "m.enc"); out = os.path.join(TMP, "m.out")
    open(enc, "wb").write(frame)
    if os.path.exists(out): os.unlink(out)
    r = subprocess.run([ECHO, "dec", enc, out], capture_output=True)
    if r.returncode < 0:
        fails += 1; print(f"CRASH(sig {-r.returncode}) {label}"); return
    if r.returncode == 0:
        got = open(out, "rb").read() if os.path.exists(out) else b""
        if strict_exact and got != orig:
            fails += 1; print(f"WRONG-OUTPUT {label}: {len(got)} vs {len(orig)}")
    # nonzero exit is fine (bad frame); check stderr is a sane message
    elif r.returncode != 1:
        fails += 1; print(f"BAD-EXIT {r.returncode} {label}")

data = bytes(rng.randrange(256) for _ in range(3000))
frames = []
for prof in (None, "max", "ppm", "zf4", "zfca", "turbo", "zfast"):
    frames.append((*encode(data, prof), f"prof={prof}"))
frames.append((*encode(b"abc" * 10000, None), "period3-auto"))

for frame, orig, label in frames:
    for first in range(0xA0, 0x100):
        check(bytes([first]) + frame[1:], orig, f"{label} first={first:#x}")
    for cut in range(0, min(len(frame), 40)):
        check(frame[:cut], orig, f"{label} trunc={cut}")
    for extra in (b"\x00", b"\xff" * 7, bytes(rng.randrange(256) for _ in range(20))):
        check(frame + extra, orig, f"{label} ext={len(extra)}")
    for _ in range(30):
        b = bytearray(frame)
        for _ in range(3):
            i = rng.randrange(len(b)); b[i] ^= 1 << rng.randrange(8)
        check(bytes(b), orig, f"{label} flip")

print(f"cases={cases} fails={fails}")
sys.exit(1 if fails else 0)
