#!/usr/bin/env python3
"""CLI-level property/stress tests for Echo.

Verifies for every case:
  * enc -> dec is byte-exact
  * re-encoding the same input is byte-identical (determinism)
  * neither command crashes or hangs

Cases cover empty input, sizes 1..100, 1 KiB, 64 KiB, 1 MiB, high-entropy
data, long runs, mixed alphabets and >=30 seeded randomized cases.
"""
import os
import random
import subprocess
import sys
import tempfile
import time

ECHO = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "echo")
TMP = tempfile.mkdtemp(prefix="echo_stress_", dir="/tmp/opencode")

stats = {"pass": 0, "fail": 0, "bytes": 0, "categories": {}, "seconds": 0.0}
failures = []


def run(args, timeout=300):
    for attempt in range(50):
        try:
            r = subprocess.run(args, capture_output=True, timeout=timeout)
            break
        except (FileNotFoundError, PermissionError, OSError):
            if attempt == 49:
                raise
            time.sleep(0.2)
    if r.returncode != 0:
        raise RuntimeError("%s exited %d: %s" % (
            " ".join(args[1:]), r.returncode, r.stderr.decode(errors="replace")))
    return r


def check_case(name, data, category, profile=None):
    t0 = time.time()
    src = os.path.join(TMP, "in.bin")
    e1 = os.path.join(TMP, "e1.bin")
    e2 = os.path.join(TMP, "e2.bin")
    out = os.path.join(TMP, "out.bin")
    with open(src, "wb") as f:
        f.write(data)
    try:
        enc_args = [ECHO, "enc", src, e1] + ([profile] if profile else [])
        run(enc_args)
        run([ECHO, "dec", e1, out])
        with open(out, "rb") as f:
            got = f.read()
        if got != data:
            raise AssertionError("round-trip mismatch: %d -> %d bytes" %
                                 (len(data), len(got)))
        run([ECHO, "enc", src, e2] + ([profile] if profile else []))
        with open(e1, "rb") as f:
            a = f.read()
        with open(e2, "rb") as f:
            b = f.read()
        if a != b:
            raise AssertionError("non-deterministic compressed output")
        stats["pass"] += 1
        c = stats["categories"].setdefault(category, [0, 0])
        c[0] += 1
        stats["bytes"] += len(data)
        status = "ok"
    except Exception as exc:
        stats["fail"] += 1
        c = stats["categories"].setdefault(category, [0, 0])
        c[1] += 1
        failures.append((name, str(exc)))
        status = "FAIL: %s" % exc
    stats["seconds"] += time.time() - t0
    print("%-4s %-34s %9d bytes  %s" % (status, name, len(data), category))
    sys.stdout.flush()


def patterns():
    """Deterministic named edge/pattern cases."""
    yield "empty", b"", "edge"
    for n in range(1, 101):
        yield "size-%d" % n, bytes((i * 37 + n) & 0xFF for i in range(n)), "small"
    yield "1K-zeros", b"\x00" * 1024, "pattern"
    yield "1K-ff", b"\xff" * 1024, "pattern"
    yield "1K-cycle256", bytes(i & 255 for i in range(1024)), "pattern"
    yield "64K-alt", b"\xaa\x55" * 32768, "pattern"
    yield "64K-text", (b"the quick brown fox jumps over the lazy dog\n" * 1500)[:65536], "pattern"
    yield "64K-entropy", bytes(random.Random(7).getrandbits(8) for _ in range(65536)), "entropy"
    yield "128K-longrun", b"Q" * 131072, "pattern"
    yield "256K-mixed-alpha", bytes(random.Random(8).choice(b"abcde") for _ in range(262144)), "mixed"
    yield "1M-structured", b"".join(
        b'{"id":%d,"ok":true,"v":3.14}\n' % i for i in range(40000)), "large"
    yield "1M-entropy", bytes(random.Random(9).getrandbits(8) for _ in range(1048576)), "large"


def profile_cases():
    """Extra: runtime profiles selected with the new CLI 5-arg enc form."""
    data = bytes((i * 31 + (i >> 5)) & 0xFF for i in range(16384))
    for prof in ("max", "fast", "lite", "1", "2"):
        yield "profile-%s" % prof, data, prof


def randomized():
    rng = random.Random(20261127)
    for i in range(36):
        n = rng.choice([1, 2, 3, 5, 17, 100, 999, 4096, 20000, 65536])
        mode = i % 6
        if mode == 0:
            data = bytes(rng.getrandbits(8) for _ in range(n))
            shape = "entropy"
        elif mode == 1:
            alpha = bytes(rng.getrandbits(8) for _ in range(rng.randint(2, 16)))
            data = bytes(rng.choice(alpha) for _ in range(n))
            shape = "mixed"
        elif mode == 2:
            base = bytes(rng.getrandbits(8) for _ in range(rng.randint(1, 64)))
            data = (base * (n // len(base) + 1))[:n]
            shape = "repeat"
        elif mode == 3:
            data = bytes((j % 251) for j in range(n))
            shape = "cycle"
        elif mode == 4:
            data = bytes(rng.choice(b"abcdef0123456789 \n\t") for _ in range(n))
            shape = "textish"
        else:
            half = n // 2
            data = bytes(rng.getrandbits(8) for _ in range(half)) + b"\x00" * (n - half)
            shape = "run+entropy"
        yield "fuzz[%02d] n=%d %s" % (i, n, shape), data, "random"


def main():
    for name, data, cat in list(patterns()) + list(randomized()):
        check_case(name, data, cat)
    for name, data, prof in profile_cases():
        check_case(name, data, "profile", prof)
    print("\n=== stress.py summary ===")
    print("passed: %d  failed: %d  total bytes: %d  wall: %.1fs" %
          (stats["pass"], stats["fail"], stats["bytes"], stats["seconds"]))
    for cat, (ok, bad) in sorted(stats["categories"].items()):
        print("  %-10s %4d ok  %d fail" % (cat, ok, bad))
    for name, why in failures:
        print("  FAILURE %s: %s" % (name, why))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
