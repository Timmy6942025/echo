#!/usr/bin/env python3
"""Byte-exact round-trip check for every candidate profile on every corpus.

Uses a 64 KiB prefix of each corpus so all 10 x 10 enc/dec pairs are cheap.
Writes verify.json and fails loudly on any mismatch.
"""

import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from autotune import ECHO_CLI, PROFILES, SAMPLE_BYTES, _run, sha256

DATA = "/home/timmy/echo"
HERE = os.path.dirname(os.path.abspath(__file__))
WORK = os.path.join(HERE, "verify_work")
CORPORA = ["telemetry.txt", "tele2.txt", "logs.txt", "json.txt", "csv.txt",
           "text.txt", "source.txt", "english.txt", "binary.bin", "random.bin"]


def main():
    os.makedirs(WORK, exist_ok=True)
    checks = []
    ok_all = True
    for name in CORPORA:
        sample = os.path.join(WORK, name + ".sample")
        with open(os.path.join(DATA, name), "rb") as src, open(sample, "wb") as dst:
            dst.write(src.read(SAMPLE_BYTES))
        want = sha256(sample)
        for profile in PROFILES:
            enc = os.path.join(WORK, name + "." + profile + ".enc")
            dec = os.path.join(WORK, name + "." + profile + ".dec")
            _run([ECHO_CLI, "enc", sample, enc, profile])
            _run([ECHO_CLI, "dec", enc, dec])
            ok = sha256(dec) == want and os.path.getsize(dec) == os.path.getsize(sample)
            checks.append({"corpus": name, "profile": profile, "ok": ok,
                           "sample_bytes": os.path.getsize(sample),
                           "encoded_bytes": os.path.getsize(enc)})
            ok_all &= ok
        print("%-14s %s" % (name, "OK" if all(c["ok"] for c in checks
                                              if c["corpus"] == name) else "FAIL"))
    with open(os.path.join(HERE, "verify.json"), "w") as f:
        json.dump({"checks": checks, "all_ok": ok_all}, f, indent=2)
    print("round trips: %d/%d OK" %
          (sum(1 for c in checks if c["ok"]), len(checks)))
    return 0 if ok_all else 1


if __name__ == "__main__":
    sys.exit(main())
