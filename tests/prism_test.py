#!/usr/bin/env python3
"""Verify the prism profile (35): structured-data transform round-trips,
gate sizes, auto selection, old-profile isolation and corruption safety."""
import os
import random
import subprocess
import sys
import tempfile

ECHO = "./echo"
TMP = tempfile.mkdtemp(prefix="echo_prism_")
FAILS = 0

# Echo auto baselines (non-LTO build, before prism) and the 30% gate.
CORPORA = [
    ("tests/data/tele2.txt", 48673, 34071),
    ("tests/data/numeric.bin", 71738, 50216),
    ("tests/data/json.txt", 25303, None),
    ("tests/data/logs.txt", 93233, None),
    ("tests/data/csv.txt", 161662, None),
    ("tests/data/telemetry.txt", 13083, None),
]


def run(args, check=True):
    r = subprocess.run(args, capture_output=True)
    if check and r.returncode != 0:
        raise RuntimeError(f"{args} failed: {r.stderr.decode(errors='replace')}")
    return r


def parse_header(blob):
    if not blob:
        return None
    if (len(blob) >= 4 and 0xB0 <= blob[0] <= 0xB3 and
            (blob[0] - 0x9F) != len(blob) - 1):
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
        return blob[i], lanes, length
    if blob[0] == 0xFF:
        i = 1
        length = 0
        shift = 0
        while True:
            length |= (blob[i] & 0x7F) << shift
            shift += 7
            i += 1
            if not (blob[i - 1] & 0x80):
                break
        return 4, 1, length
    if blob[0] >= 0xA0 and (blob[0] - 0x9F) == len(blob) - 1:
        return 4, 1, blob[0] - 0x9F
    hdr = int.from_bytes(blob[:8], "big")
    return (hdr >> 59) & 31, ((hdr >> 57) & 3) + 1, hdr & ((1 << 57) - 1)


def roundtrip(name, data, profile, expect_profile=None, max_size=None,
              allow_raw=False):
    global FAILS
    src = os.path.join(TMP, "in.bin")
    enc = os.path.join(TMP, "out.echo")
    dec = os.path.join(TMP, "out.bin")
    with open(src, "wb") as f:
        f.write(data)
    run([ECHO, "enc", src, enc, profile])
    blob = open(enc, "rb").read()
    hdr = parse_header(blob)
    run([ECHO, "dec", enc, dec])
    got = open(dec, "rb").read()
    ok = got == data and hdr is not None and hdr[2] == len(data)
    if expect_profile is not None:
        ok = ok and hdr[0] == expect_profile
    if allow_raw:
        ok = ok and hdr[0] in (35, 33, 4)
    if max_size is not None:
        ok = ok and len(blob) <= max_size
    # determinism
    enc2 = os.path.join(TMP, "out2.echo")
    run([ECHO, "enc", src, enc2, profile])
    ok = ok and open(enc2, "rb").read() == blob
    print(f"{'ok  ' if ok else 'FAIL'} {name:28} {len(data):8} -> {len(blob):8} "
          f"profile={hdr[0] if hdr else '?'} lanes={hdr[1] if hdr else '?'}")
    if not ok:
        FAILS += 1
    return blob


def main():
    global FAILS
    rng = random.Random(20261222)

    # 1. Corpora: explicit prism profile, gate sizes, auto selection.
    for fn, auto_base, gate in CORPORA:
        if not os.path.exists(fn):
            continue
        raw = open(fn, "rb").read()
        blob = roundtrip(os.path.basename(fn) + " prism", raw, "prism",
                         expect_profile=35, max_size=gate)
        if gate is not None and len(blob) > gate:
            print(f"FAIL {fn}: {len(blob)} > gate {gate}")
            FAILS += 1
        # auto must pick prism (strictly smaller than the old auto baseline)
        enc = os.path.join(TMP, "auto.echo")
        run([ECHO, "enc", fn, enc, "auto"])
        ab = open(enc, "rb").read()
        ah = parse_header(ab)
        run([ECHO, "dec", enc, os.path.join(TMP, "auto.out")])
        aok = (open(os.path.join(TMP, "auto.out"), "rb").read() == raw and
               ah is not None and ah[0] == 35 and len(ab) <= len(blob) and
               len(ab) < auto_base)
        print(f"{'ok  ' if aok else 'FAIL'} {os.path.basename(fn) + ' auto':28} "
              f"{len(raw):8} -> {len(ab):8} profile={ah[0] if ah else '?'} "
              f"(old auto {auto_base}, {100.0 * (auto_base - len(ab)) / auto_base:.2f}% smaller)")
        if not aok:
            FAILS += 1

    # 2. Old-profile isolation: prose must not enter the prism trial, and
    #    explicit old profiles keep their wire ids.
    if os.path.exists("tests/data/text.txt"):
        raw = open("tests/data/text.txt", "rb").read()
        enc = os.path.join(TMP, "prose.echo")
        run([ECHO, "enc", "tests/data/text.txt", enc, "auto"])
        blob = open(enc, "rb").read()
        hdr = parse_header(blob)
        run([ECHO, "dec", enc, os.path.join(TMP, "prose.out")])
        ok = (open(os.path.join(TMP, "prose.out"), "rb").read() == raw and
              hdr is not None and hdr[0] != 35)
        print(f"{'ok  ' if ok else 'FAIL'} prose auto stays off prism   "
              f"{len(raw):8} -> {len(blob):8} profile={hdr[0] if hdr else '?'}")
        if not ok:
            FAILS += 1
    if os.path.exists("tests/data/tele2.txt"):
        raw = open("tests/data/tele2.txt", "rb").read()
        enc = os.path.join(TMP, "ncisg.echo")
        run([ECHO, "enc", "tests/data/tele2.txt", enc, "ncisg"])
        blob = open(enc, "rb").read()
        hdr = parse_header(blob)
        run([ECHO, "dec", enc, os.path.join(TMP, "ncisg.out")])
        ok = (open(os.path.join(TMP, "ncisg.out"), "rb").read() == raw and
              hdr is not None and hdr[0] == 33)
        print(f"{'ok  ' if ok else 'FAIL'} ncisg explicit profile         "
              f"{len(raw):8} -> {len(blob):8} profile={hdr[0] if hdr else '?'}")
        if not ok:
            FAILS += 1

    # 3. Synthetic structured inputs (CSV, JSONL, key=value log).
    csv = ["id,ts,value,flag,label"]
    for i in range(4000):
        csv.append(f"{i},{1700000000 + i * 7},{20.0 + (i % 37) * 0.25:.2f},"
                   f"{'true' if i % 3 else 'false'},sensor-{i % 12:02d}")
    roundtrip("synthetic csv", ("\n".join(csv) + "\n").encode(), "prism",
              expect_profile=35)
    jsonl = []
    for i in range(3000):
        jsonl.append('{"id":%d,"ts":%d,"temp":%.2f,"ok":%s,"dev":"d%d"}' % (
            i, 1700000000 + i * 5, 21.5 + (i % 23) * 0.1,
            "true" if i % 2 else "false", i % 8))
    roundtrip("synthetic jsonl", ("\n".join(jsonl) + "\n").encode(), "prism",
              expect_profile=35)
    log = []
    for i in range(4000):
        log.append(f"2026-12-22T10:{i // 60 % 60:02d}:{i % 60:02d}Z "
                   f"{'INFO' if i % 5 else 'WARN'} mod{i % 7} "
                   f"req={i * 2654435761 & 0xffffffff:08x} dur={i % 97}ms")
    roundtrip("synthetic log", ("\n".join(log) + "\n").encode(), "prism",
              expect_profile=35)

    # 4. Edge cases: explicit prism must always round-trip (raw fallback).
    for name, data in [
        ("empty", b""),
        ("one byte", b"x"),
        ("tiny csv", b"a,b\n1,2\n"),
        ("nul bytes", b"a,b\n1,2\n\x00\x00\x00" * 100),
        ("random binary", bytes(rng.getrandbits(8) for _ in range(4096))),
        ("prose", b"the quick brown fox jumps over the lazy dog\n" * 500),
    ]:
        roundtrip("edge " + name, data, "prism", allow_raw=True)

    # 5. Corruption fuzz: mutated/truncated prism frames must exit 0/1.
    if os.path.exists("tests/data/telemetry.txt"):
        raw = open("tests/data/telemetry.txt", "rb").read()
        src = os.path.join(TMP, "fuzz.in")
        with open(src, "wb") as f:
            f.write(raw)
        enc = os.path.join(TMP, "fuzz.echo")
        run([ECHO, "enc", src, enc, "prism"])
        base = open(enc, "rb").read()
        crashes = 0
        for t in range(80):
            buf = bytearray(base)
            if t % 2 == 0:
                buf = buf[:rng.randrange(0, len(buf))]
            else:
                for _ in range(1 + rng.randrange(4)):
                    i = rng.randrange(len(buf))
                    buf[i] ^= 1 << rng.randrange(8)
            p = os.path.join(TMP, "fuzz.mut")
            with open(p, "wb") as f:
                f.write(buf)
            r = subprocess.run([ECHO, "dec", p, os.path.join(TMP, "fuzz.out")],
                               capture_output=True)
            if r.returncode not in (0, 1):
                crashes += 1
        if crashes:
            FAILS += 1
            print(f"FAIL prism fuzz: {crashes} crashes")
        else:
            print("ok   prism fuzz              80 mutated frames")

    print()
    if FAILS:
        print(f"{FAILS} FAILURE(S)")
        sys.exit(1)
    print("all prism tests passed")


if __name__ == "__main__":
    main()
