#!/usr/bin/env python3
"""Parallel turbo container tests: round-trip, determinism, thread counts,
and clean refusal of truncated or corrupted containers (never a crash)."""
import os
import random
import subprocess
import sys
import tempfile

ECHO = "./echo"
TMP = tempfile.mkdtemp(prefix="echo_pt_")
FAILS = 0


def run(args, **kw):
    return subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.PIPE, **kw)


def check(name, cond, detail=""):
    global FAILS
    if cond:
        print(f"ok   {name}")
    else:
        FAILS += 1
        print(f"FAIL {name} {detail}")


def roundtrip(name, data, threads):
    src = os.path.join(TMP, "in.bin")
    enc = os.path.join(TMP, "out.ptb")
    dec = os.path.join(TMP, "out.bin")
    with open(src, "wb") as f:
        f.write(data)
    r = run([ECHO, "encpt", src, enc, str(threads)])
    if r.returncode != 0:
        check(f"{name} t={threads}", False, r.stderr.decode(errors="replace"))
        return
    r = run([ECHO, "decpt", enc, dec])
    if r.returncode != 0:
        check(f"{name} t={threads}", False, r.stderr.decode(errors="replace"))
        return
    with open(dec, "rb") as f:
        got = f.read()
    check(f"{name} t={threads}", got == data, f"{len(data)} -> {len(got)}")

    # determinism within a thread count
    enc2 = os.path.join(TMP, "out2.ptb")
    run([ECHO, "encpt", src, enc2, str(threads)])
    with open(enc, "rb") as f:
        a = f.read()
    with open(enc2, "rb") as f:
        b = f.read()
    check(f"{name} t={threads} deterministic", a == b)


def main():
    random.seed(1234)
    sizes = [0, 1, 3, 63, 255, 4096, 65535, 65536, 262144, 600000, 2000000]
    for n in sizes:
        data = bytes(random.getrandbits(8) for _ in range(n))
        if n >= 4096:
            # make it compressible: repeating alphabet with noise
            data = bytes((i * 7 + (i // 97)) & 0x3F for i in range(n))
        for th in (1, 2, 4, 8):
            roundtrip(f"size={n}", data, th)

    # real corpora
    for f in ("tests/data/text.txt", "tests/data/csv.txt",
              "tests/data/telemetry.txt", "tests/data/binary.bin"):
        if not os.path.exists(f):
            continue
        with open(f, "rb") as fh:
            data = fh.read()
        for th in (1, 4):
            roundtrip(f, data, th)

    # corrupted containers: truncation and bit flips must not crash
    src = os.path.join(TMP, "fuzz.bin")
    with open(src, "wb") as f:
        f.write(bytes((i * 37) % 251 for i in range(300000)))
    enc = os.path.join(TMP, "fuzz.ptb")
    run([ECHO, "encpt", src, enc, "4"])
    with open(enc, "rb") as f:
        base = f.read()
    crashes = 0
    cases = 0
    for t in range(200):
        buf = bytearray(base)
        if t % 2 == 0:
            cut = random.randrange(0, len(buf))
            buf = buf[:cut]
        else:
            for _ in range(1 + random.randrange(4)):
                i = random.randrange(len(buf))
                buf[i] ^= 1 << random.randrange(8)
        out = os.path.join(TMP, "fz.out")
        with open(enc, "wb") as f:
            f.write(buf)
        r = run([ECHO, "decpt", enc, out])
        cases += 1
        if r.returncode not in (0, 1):
            crashes += 1
    check(f"corrupt containers ({cases} cases)", crashes == 0, f"{crashes} crashes")

    print(f"\n{FAILS} failures")
    return 1 if FAILS else 0


if __name__ == "__main__":
    sys.exit(main())
