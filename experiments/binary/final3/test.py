#!/usr/bin/env python3
"""Echo test harness: round-trip, determinism, edge cases, fuzz."""
import os
import random
import subprocess
import sys
import tempfile

ECHO = "./echo"
TMP = tempfile.mkdtemp(prefix="echo_test_")
FAILS = 0


def run(args):
    r = subprocess.run(args, capture_output=True)
    if r.returncode != 0:
        raise RuntimeError(f"{args} failed: {r.stderr.decode(errors='replace')}")
    return r


def roundtrip(name, data, expect_identical=True):
    global FAILS
    src = os.path.join(TMP, "in.bin")
    enc = os.path.join(TMP, "out.echo")
    dec = os.path.join(TMP, "out.bin")
    with open(src, "wb") as f:
        f.write(data)
    run([ECHO, "enc", src, enc])
    run([ECHO, "dec", enc, dec])
    with open(dec, "rb") as f:
        got = f.read()
    if got != data:
        FAILS += 1
        print(f"FAIL {name}: round-trip mismatch ({len(data)} -> {len(got)})")
        return
    # determinism: same input must produce byte-identical output
    enc2 = os.path.join(TMP, "out2.echo")
    run([ECHO, "enc", src, enc2])
    with open(enc, "rb") as f:
        a = f.read()
    with open(enc2, "rb") as f:
        b = f.read()
    if a != b:
        FAILS += 1
        print(f"FAIL {name}: non-deterministic output")
        return
    raw = len(data)
    size = len(a)
    ratio = f"{size / raw:.3f}" if raw else "n/a"
    print(f"ok   {name:22} {raw:8} -> {size:8}  ({ratio})")


def main():
    global FAILS

    # 1. Edge cases
    roundtrip("empty", b"")
    roundtrip("one byte", b"\x00")
    roundtrip("one byte 0xff", b"\xff")
    roundtrip("two bytes", b"\x01\x02")
    roundtrip("7 bytes", bytes(range(7)))
    roundtrip("255 bytes asc", bytes(range(256))[1:])
    roundtrip("all zeros 4k", b"\x00" * 4096)
    roundtrip("all 0xff 4k", b"\xff" * 4096)
    roundtrip("alternating", b"\xaa\x55" * 2048)
    roundtrip("incrementing 64k", bytes(i & 0xFF for i in range(65536)))

    # 2. Structured patterns
    roundtrip("repeated line", b"the quick brown fox jumps\n" * 1000)
    roundtrip("period 3", b"abc" * 10000)
    roundtrip("period 251", bytes(i % 251 for i in range(50000)))
    roundtrip("long run", b"A" * 100000)
    roundtrip("json-ish", b'{"id":123,"temp":22.5,"ok":true}\n' * 2000)

    # 3. Random fuzz
    rng = random.Random(20261127)
    for i in range(24):
        n = rng.choice([1, 2, 3, 5, 17, 100, 1000, 5000, 40000])
        mode = i % 3
        if mode == 0:
            data = bytes(rng.getrandbits(8) for _ in range(n))
        elif mode == 1:
            alphabet = bytes(rng.getrandbits(8) for _ in range(rng.randint(2, 12)))
            data = bytes(rng.choice(alphabet) for _ in range(n))
        else:
            base = bytes(rng.getrandbits(8) for _ in range(rng.randint(1, 40)))
            data = (base * (n // len(base) + 1))[:n]
        roundtrip(f"fuzz[{i}] n={n} m={mode}", data)

    # 4. Corpus files present in the directory
    for name in ["telemetry.txt", "source.txt", "english.txt",
                 "binary.bin", "random.bin"]:
        if os.path.exists(name):
            with open(name, "rb") as f:
                roundtrip(name, f.read())

    print()
    if FAILS:
        print(f"{FAILS} FAILURE(S)")
        sys.exit(1)
    print("all tests passed")


if __name__ == "__main__":
    main()
