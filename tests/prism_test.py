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

    # 4b. Review round-1 regressions: DELTA2, wide bitpack, decimal
    #     powers, JSON whitespace after commas, multiline singleton
    #     arrays, and >4096 JSONL shapes (must decline, not misencode).
    quad = ["v"] + [str(i * i) for i in range(1, 401)]
    roundtrip("quadratic DELTA2", ("\n".join(quad) + "\n").encode(), "prism",
              expect_profile=35)
    x = 88172645463325252
    wide = []
    for i in range(300):
        x = (x * 6364136223846793005 + 1442695040888963407) & ((1 << 64) - 1)
        v = x & ((1 << 62) - 1)
        wide.append(str(-v if i & 1 else v))
    roundtrip("wide bitpack", ("v\n" + "\n".join(wide) + "\n").encode(),
              "prism", expect_profile=35)
    dec = ["v"] + [str(10000000000 if i & 1 else i % 7) for i in range(300)]
    roundtrip("decimal powers 1e10", ("\n".join(dec) + "\n").encode(),
              "prism", expect_profile=35)
    spaced = "".join('{"a":%d, "b":%d}\n' % (i, i % 5) for i in range(120))
    roundtrip("jsonl space after comma", spaced.encode(), "prism",
              expect_profile=35)
    tabbed = "".join('{"a":%d,\t"b":%d}\n' % (i, i % 5) for i in range(120))
    roundtrip("jsonl tab after comma", tabbed.encode(), "prism",
              expect_profile=35)
    arr = '[\n  {"a": "' + "xyz" * 80 + '"}\n]\n'
    roundtrip("multiline singleton array", arr.encode(), "prism",
              expect_profile=35)
    many = "".join('{"k%d":%d}\n' % (i, i) for i in range(4100))
    roundtrip("jsonl 4100 shapes", many.encode(), "prism", allow_raw=True)

    # 4c. Malformed mode-0 prism payloads: decoder must reject cleanly
    #     (exit 1, never crash) and DELTA2 heads 1,4 + second diff 2 -> 9.
    def varint(v):
        out = bytearray()
        while v >= 0x80:
            out.append((v & 0x7F) | 0x80)
            v >>= 7
        out.append(v)
        return bytes(out)

    def bstr(b):
        return varint(len(b)) + b

    def make_pz2(colblob, nvals=1):
        b = bytearray(b"PZ2\x01\x00")
        b += bstr(b"")
        b += varint(1) + bstr(b"x" + b"\x00" * nvals)
        b += varint(nvals)
        for _ in range(nvals):
            b += bytes([0]) + varint(0)
        b += varint(1) + bytes([1, 0])
        b += varint(0) + varint(1) + bstr(colblob)
        return bytes(b)

    def make_frame(orig_len, pz2):
        payload = bytes([1, 0]) + varint(len(pz2)) + pz2
        return bytes([0xB0]) + varint(orig_len) + bytes([35]) + payload

    bad_cases = [
        ("zpads width=255",
         bytes([3, 1, 0, 255, 0, 0, 3]) + varint(1) + varint(0) + varint(0), 2),
        ("raw nhead=2",
         bytes([3, 0, 0, 0, 0, 0, 3]) + varint(3) + varint(2) +
         varint(0) + varint(0) + varint(0), 2),
        ("const 100M budget",
         bytes([5]) + varint(100000000) + bstr(b"a"), 1),
        ("bitpack w=64 truncated",
         bytes([3, 0, 0, 0, 0, 0, 2]) + varint(2) + varint(0) + varint(0) +
         varint(1) + bytes([64, 1, 2, 3, 4]), 4),
    ]
    for name, colblob, orig in bad_cases:
        frame = make_frame(orig, make_pz2(colblob))
        p = os.path.join(TMP, "bad.echo")
        with open(p, "wb") as f:
            f.write(frame)
        r = subprocess.run([ECHO, "dec", p, os.path.join(TMP, "bad.out")],
                           capture_output=True)
        ok = r.returncode == 1
        print(f"{'ok  ' if ok else 'FAIL'} malformed {name:24} rc={r.returncode}")
        if not ok:
            FAILS += 1
    # 4097 shapes frame
    b = bytearray(b"PZ2\x01\x00") + bstr(b"") + varint(4097)
    for _ in range(4097):
        b += bstr(b"a\x00") + varint(1) + bytes([0]) + varint(0)
    b += varint(0) + bytes([1]) + varint(0) + varint(0)
    frame = make_frame(2, bytes(b))
    p = os.path.join(TMP, "bad.echo")
    with open(p, "wb") as f:
        f.write(frame)
    r = subprocess.run([ECHO, "dec", p, os.path.join(TMP, "bad.out")],
                       capture_output=True)
    ok = r.returncode == 1
    print(f"{'ok  ' if ok else 'FAIL'} malformed {'4097 shapes':24} rc={r.returncode}")
    if not ok:
        FAILS += 1
    # DELTA2 valid: heads 1,4 + second diff 2 -> 1,4,9
    colblob = (bytes([3, 0, 0, 0, 0, 2, 3]) + varint(3) + varint(2) +
               varint(2) + varint(8) + varint(4))
    frame = make_frame(4, make_pz2(colblob, 3))
    p = os.path.join(TMP, "d2.echo")
    with open(p, "wb") as f:
        f.write(frame)
    r = subprocess.run([ECHO, "dec", p, os.path.join(TMP, "d2.out")],
                       capture_output=True)
    got = open(os.path.join(TMP, "d2.out"), "rb").read() if r.returncode == 0 else b""
    ok = r.returncode == 0 and got == b"x149"
    print(f"{'ok  ' if ok else 'FAIL'} delta2 heads 1,4 -> {got!r}")
    if not ok:
        FAILS += 1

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
