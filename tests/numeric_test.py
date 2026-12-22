#!/usr/bin/env python3
"""Verify the numeric profile: byte-exact round-trips and lane auto-selection."""
import os
import struct
import subprocess
import tempfile

FILES = ["tests/data/num_walk_pm1.bin", "tests/data/num_walk_pm2.bin",
         "tests/data/num_sine_noise.bin", "tests/data/num_staircase.bin",
         "tests/data/num_multisensor.bin", "tests/data/tele2.txt"]


def main():
    ok = 0
    fail = 0
    d = tempfile.mkdtemp(prefix="echo_num_")
    for fn in FILES:
        if not os.path.exists(fn):
            continue
        raw = open(fn, "rb").read()
        subprocess.run(["./echo", "enc", fn, d + "/e", "numeric"],
                       stderr=subprocess.DEVNULL, check=True)
        blob = open(d + "/e", "rb").read()
        if 0xB0 <= blob[0] <= 0xB3 and (blob[0] - 0x9F) != len(blob) - 1:
            # compact container: marker | varint orig | profile byte
            lanes = (blob[0] & 3) + 1
            i = 1
            length = 0
            shift = 0
            while True:
                length |= (blob[i] & 0x7F) << shift
                shift += 7
                i += 1
                if not (blob[i - 1] & 0x80):
                    break
            profile = blob[i]
        else:
            hdr = int.from_bytes(blob[:8], "big")
            profile = (hdr >> 59) & 31
            lanes = ((hdr >> 57) & 3) + 1
            length = hdr & ((1 << 57) - 1)
        subprocess.run(["./echo", "dec", d + "/e", d + "/out"],
                       stderr=subprocess.DEVNULL, check=True)
        got = open(d + "/out", "rb").read()
        good = (got == raw and profile == 3 and length == len(raw))
        print(f"{'ok  ' if good else 'FAIL'} {fn:24} profile={profile} "
              f"lanes={lanes} len={length} bytes={os.path.getsize(d+'/e')}")
        ok += good
        fail += (not good)

    # Lane selection must be deterministic.
    fn = "tests/data/num_multisensor.bin"
    if os.path.exists(fn):
        for i in range(3):
            subprocess.run(["./echo", "enc", fn, d + f"/e{i}", "numeric"],
                           stderr=subprocess.DEVNULL, check=True)
        blobs = [open(d + f"/e{i}", "rb").read() for i in range(3)]
        deterministic = blobs[0] == blobs[1] == blobs[2]
        print(f"{'ok  ' if deterministic else 'FAIL'} lane selection deterministic")
        ok += deterministic
        fail += (not deterministic)

    if ok + fail == 0:
        # A tree without corpora must not read as a silent pass.
        print("numeric_test: SKIP (no numeric corpora present)")
        return 0
    print(f"\n{ok} passed, {fail} failed")
    return 1 if fail else 0


if __name__ == "__main__":
    raise SystemExit(main())
