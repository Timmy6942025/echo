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


def run(args, env=None):
    r = subprocess.run(args, capture_output=True, env=env)
    if r.returncode != 0:
        raise RuntimeError(f"{args} failed: {r.stderr.decode(errors='replace')}")
    return r


def compact_profile(path):
    b = open(path, "rb").read()
    if len(b) < 3 or (b[0] & 0xFC) != 0xB0:
        return None
    i = 1
    while i < len(b) and (b[i] & 0x80):
        i += 1
    return b[i + 1] if i + 1 < len(b) else None


def roundtrip(name, data, expect_identical=True, profile=None, env=None):
    global FAILS
    src = os.path.join(TMP, "in.bin")
    enc = os.path.join(TMP, "out.echo")
    dec = os.path.join(TMP, "out.bin")
    with open(src, "wb") as f:
        f.write(data)
    cmd = [ECHO, "enc", src, enc] + ([profile] if profile else [])
    run(cmd, env=env)
    run([ECHO, "dec", enc, dec])
    with open(dec, "rb") as f:
        got = f.read()
    if got != data:
        FAILS += 1
        print(f"FAIL {name}: round-trip mismatch ({len(data)} -> {len(got)})")
        return
    # determinism: same input must produce byte-identical output
    enc2 = os.path.join(TMP, "out2.echo")
    run([ECHO, "enc", src, enc2] + ([profile] if profile else []), env=env)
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

    # 1a. Block profile at tiny sizes: the compact block marker collides with
    # other header forms at one exact total length, so tiny payloads are where
    # container bugs live (a 1-byte elzai stream once failed to decode).
    for n in range(1, 25):
        roundtrip(f"elzai {n}B", bytes((i * 37 + 11) & 0xFF for i in range(n)),
                  profile="elzai:4")
    for n in range(1, 25):
        roundtrip(f"zf5 {n}B", bytes((i * 37 + 11) & 0xFF for i in range(n)),
                  profile="zf5")
        roundtrip(f"zf5blk {n}B", bytes((i * 37 + 11) & 0xFF for i in range(n)),
                  profile="zf5blk:4")
    for n in range(1, 25):
        roundtrip(f"zf6 {n}B", bytes((i * 37 + 11) & 0xFF for i in range(n)),
                  profile="zf6")
        roundtrip(f"zf6blk {n}B", bytes((i * 37 + 11) & 0xFF for i in range(n)),
                  profile="zf6blk:4")
        roundtrip(f"zf7 {n}B", bytes((i * 37 + 11) & 0xFF for i in range(n)),
                  profile="zf7")
        roundtrip(f"zf7blk {n}B", bytes((i * 37 + 11) & 0xFF for i in range(n)),
                  profile="zf7blk:4")
        roundtrip(f"cmfast {n}B", bytes((i * 37 + 11) & 0xFF for i in range(n)),
                  profile="cmfast")
        roundtrip(f"cmfast2 {n}B", bytes((i * 37 + 11) & 0xFF for i in range(n)),
                  profile="cmfast2")
        roundtrip(f"fppm {n}B", bytes((i * 37 + 11) & 0xFF for i in range(n)),
                  profile="fppm")
    for n in range(1, 25):
        roundtrip(f"aurora6 {n}B", bytes((i * 37 + 11) & 0xFF for i in range(n)),
                  profile="aurora6")
        roundtrip(f"aurora6x {n}B", bytes((i * 37 + 11) & 0xFF for i in range(n)),
                  profile="aurora6x")
        roundtrip(f"aurora6blk {n}B", bytes((i * 37 + 11) & 0xFF for i in range(n)),
                  profile="aurora6blk:4")
    for n in range(1, 25):
        roundtrip(f"aurora3 {n}B", bytes((i * 37 + 11) & 0xFF for i in range(n)),
                  profile="aurora3")
        roundtrip(f"aurora3blk {n}B", bytes((i * 37 + 11) & 0xFF for i in range(n)),
                  profile="aurora3blk:4")
        roundtrip(f"aurora4 {n}B", bytes((i * 37 + 11) & 0xFF for i in range(n)),
                  profile="aurora4")
    for n in range(1, 25):
        roundtrip(f"aurora {n}B", bytes((i * 37 + 11) & 0xFF for i in range(n)),
                  profile="aurora:4")
        roundtrip(f"aurora fast {n}B", bytes((i * 37 + 11) & 0xFF for i in range(n)),
                  profile="aurora:fast:4")
        roundtrip(f"helix {n}B", bytes((i * 37 + 11) & 0xFF for i in range(n)),
                  profile="helix:4")
        roundtrip(f"elza64 {n}B", bytes((i * 37 + 11) & 0xFF for i in range(n)),
                  profile="elza64:4")
        roundtrip(f"neural {n}B", bytes((i * 37 + 11) & 0xFF for i in range(n)),
                  profile="neural")
    roundtrip("helix empty", b"", profile="helix:4")
    roundtrip("helix empty elza z", b"", profile="helix:4:elza:2:1")

    # 1a2. Helix v5 container: independent sub-blocks, shared dictionary,
    # multi-thread decode, and the old block containers still round-trip.
    for name, data in [
        ("helix text", b"the quick brown fox jumps over the lazy dog.\n" * 200),
        ("helix repetitive", bytes(range(64)) * 100),
        ("helix random-ish", bytes((i * 73 + 19) & 0xFF for i in range(5000))),
    ]:
        roundtrip("helix zf4: " + name, data, profile="helix:4")
        roundtrip("helix elza: " + name, data, profile="helix:4:elza:4")
        roundtrip("helix elza z: " + name, data, profile="helix:4:elza:4:1")
        roundtrip("helix elza z token: " + name, data, profile="helix:4:elza:4:z")
        roundtrip("helix cm: " + name, data, profile="helix:4:cm:4")
    # The :z token must select the compressed dictionary: same bytes as :1.
    zsrc = os.path.join(TMP, "v5z.in")
    with open(zsrc, "wb") as f:
        f.write(b"the quick brown fox jumps over the lazy dog.\n" * 200)
    zout = {}
    for tok in ("1", "z"):
        p = os.path.join(TMP, "v5z_" + tok + ".echo")
        run([ECHO, "enc", zsrc, p, "helix:4:elza:4:" + tok])
        with open(p, "rb") as f:
            zout[tok] = f.read()
    if zout["1"] != zout["z"]:
        FAILS += 1
        print("FAIL helix :z differs from :1")
    else:
        print("ok   helix :z == :1")
    for prof in ("helix:4", "helix:4:elza:2", "helix:4:cm:2"):
        data = (b"Helix v5 parallel decode test line.\n" * 700)
        src = os.path.join(TMP, "v5.in")
        with open(src, "wb") as f:
            f.write(data)
        enc = os.path.join(TMP, "v5.echo")
        run([ECHO, "enc", src, enc, prof])
        for th in ("1", "4"):
            dec = os.path.join(TMP, "v5.out")
            run([ECHO, "dec", enc, dec, th])
            got = open(dec, "rb").read()
            if got != data:
                FAILS += 1
                print(f"FAIL {prof} threads={th}: round-trip mismatch")
            else:
                print(f"ok   {prof} threads={th} {len(data)} -> {os.path.getsize(enc)}")
    for prof in ("block:4", "blocki:4", "zfblk:4"):
        roundtrip("old " + prof, b"old container stream test\n" * 300, profile=prof)

    # 1a3. Helix v5 corruption: truncation and bit flips must never crash.
    vrng = random.Random(20261222)
    src = os.path.join(TMP, "v5fuzz.bin")
    with open(src, "wb") as f:
        f.write(bytes((i * 29 + 5) & 0xFF for i in range(9000)))
    enc = os.path.join(TMP, "v5fuzz.echo")
    run([ECHO, "enc", src, enc, "helix:4:elza:2"])
    with open(enc, "rb") as f:
        base = f.read()
    crashes = 0
    for t in range(120):
        buf = bytearray(base)
        if t % 2 == 0:
            buf = buf[:vrng.randrange(0, len(buf))]
        else:
            for _ in range(1 + vrng.randrange(4)):
                i = vrng.randrange(len(buf))
                buf[i] ^= 1 << vrng.randrange(8)
        p = os.path.join(TMP, "v5fuzz.in")
        with open(p, "wb") as f:
            f.write(buf)
        r = subprocess.run([ECHO, "dec", p, os.path.join(TMP, "v5fuzz.out")],
                           capture_output=True)
        if r.returncode not in (0, 1):
            crashes += 1
    if crashes:
        FAILS += 1
        print(f"FAIL helix v5 fuzz: {crashes} crashes")
    else:
        print("ok   helix v5 fuzz        120 mutated frames")

    # 1b. Fast byte-level coder profile
    for name in ("generated text", "repetitive", "random-ish"):
        if name == "generated text":
            data = b"The quick brown fox jumps over the lazy dog.\n" * 200
        elif name == "repetitive":
            data = bytes(range(64)) * 100
        else:
            data = bytes((i * 73 + 19) & 0xFF for i in range(5000))
        roundtrip("byte profile: " + name, data, profile="byte")
        roundtrip("lz profile: " + name, data, profile="lz")
        roundtrip("lzs profile: " + name, data, profile="lzs")
        roundtrip("o5 profile: " + name, data, profile="o5")
        roundtrip("lzsf profile: " + name, data, profile="lzsf")
        roundtrip("elzai profile: " + name, data, profile="elzai:4")
        roundtrip("elza64 profile: " + name, data, profile="elza64:4")
        roundtrip("neural profile: " + name, data, profile="neural")
        roundtrip("aurora profile: " + name, data, profile="aurora")
        roundtrip("aurora fast profile: " + name, data, profile="aurora:fast")
    # Aurora multi-chunk decode: enough tokens to cross the 1024-token chunk
    # boundary, plus a long match and a literal-only tail.
    aurora_big = (b"The quick brown fox jumps over the lazy dog. " * 1500
                  + bytes((i * 131 + 7) & 0xFF for i in range(3000))
                  + b"abcabcabc" * 2000)
    roundtrip("aurora multi-chunk", aurora_big, profile="aurora")
    roundtrip("cmfast empty", b"", profile="cmfast")
    roundtrip("cmfast text", (b"the quick brown fox jumps over the lazy dog. " * 400),
              profile="cmfast")
    roundtrip("cmfast2 empty", b"", profile="cmfast2")
    roundtrip("cmfast2 text", (b"the quick brown fox jumps over the lazy dog. " * 400),
              profile="cmfast2")
    roundtrip("fppm empty", b"", profile="fppm")
    roundtrip("fppm text", (b"the quick brown fox jumps over the lazy dog. " * 400),
              profile="fppm")
    roundtrip("fppm repetitive", bytes(range(64)) * 100, profile="fppm")
    roundtrip("fppm random-ish", bytes((i * 73 + 19) & 0xFF for i in range(5000)),
              profile="fppm")
    roundtrip("fppm multi-block", aurora_big, profile="fppmblk:4")
    # FPPM block codec 9: parallel decode of mode-0 blocks (threads 4).
    # Text blocks pick mode 0 (PPM), so the worker threads exercise the
    # shared divtab/invtab tables from blk_worker.
    fppm_par = b"the quick brown fox jumps over the lazy dog. " * 1500
    fsrc = os.path.join(TMP, "fppmblk_par.in")
    with open(fsrc, "wb") as f:
        f.write(fppm_par)
    fenc = os.path.join(TMP, "fppmblk_par.echo")
    run([ECHO, "enc", fsrc, fenc, "fppmblk:4"])
    for th in ("1", "4", "4", "4"):
        fdec = os.path.join(TMP, "fppmblk_par.out")
        run([ECHO, "dec", fenc, fdec, th])
        got = open(fdec, "rb").read()
        if got != fppm_par:
            FAILS += 1
            print(f"FAIL fppmblk threads={th}: round-trip mismatch")
        else:
            print(f"ok   fppmblk threads={th} {len(fppm_par)} -> {os.path.getsize(fenc)}")
    # ZF5 (profile 38 / block codec 6): text, repetitive, random-ish, and a
    # multi-block payload that crosses the 4 KiB block boundary.
    roundtrip("zf5 text", b"the quick brown fox jumps over the lazy dog.\n" * 200,
              profile="zf5")
    roundtrip("zf5 repetitive", bytes(range(64)) * 100, profile="zf5")
    roundtrip("zf5 random-ish", bytes((i * 73 + 19) & 0xFF for i in range(5000)),
              profile="zf5")
    roundtrip("zf5 multi-block", aurora_big, profile="zf5")
    roundtrip("zf5blk multi-block", aurora_big, profile="zf5blk:4")
    # Aurora6 (profile 52 / block codec 11): text, repetitive, random-ish,
    # and a multi-block payload that crosses the 4 KiB block boundary.
    roundtrip("aurora6 text", b"the quick brown fox jumps over the lazy dog.\n" * 200,
              profile="aurora6")
    roundtrip("aurora6 repetitive", bytes(range(64)) * 100, profile="aurora6")
    roundtrip("aurora6 random-ish", bytes((i * 73 + 19) & 0xFF for i in range(5000)),
              profile="aurora6")
    roundtrip("aurora6 multi-block", aurora_big, profile="aurora6")
    roundtrip("aurora6x text", b"the quick brown fox jumps over the lazy dog.\n" * 200,
              profile="aurora6x")
    roundtrip("aurora6x repetitive", bytes(range(64)) * 100, profile="aurora6x")
    roundtrip("aurora6x random-ish", bytes((i * 73 + 19) & 0xFF for i in range(5000)),
              profile="aurora6x")
    roundtrip("aurora6x multi-block", aurora_big, profile="aurora6x")
    roundtrip("aurora6blk multi-block", aurora_big, profile="aurora6blk:4")
    # Aurora6 block codec 11: parallel decode of independent blocks
    # (threads 4) exercises the shared init tables from blk_worker.
    a6_par = b"the quick brown fox jumps over the lazy dog. " * 1500
    a6src = os.path.join(TMP, "aurora6blk_par.in")
    with open(a6src, "wb") as f:
        f.write(a6_par)
    a6enc = os.path.join(TMP, "aurora6blk_par.echo")
    run([ECHO, "enc", a6src, a6enc, "aurora6blk:4"])
    for th in ("1", "4", "4", "4"):
        a6dec = os.path.join(TMP, "aurora6blk_par.out")
        run([ECHO, "dec", a6enc, a6dec, th])
        got = open(a6dec, "rb").read()
        if got != a6_par:
            FAILS += 1
            print(f"FAIL aurora6blk threads={th}: round-trip mismatch")
        else:
            print(f"ok   aurora6blk threads={th} {len(a6_par)} -> {os.path.getsize(a6enc)}")
    # ZF5 malformed input: a truncated stream must be rejected cleanly.
    zsrc = os.path.join(TMP, "zf5_trunc.in")
    zenc = os.path.join(TMP, "zf5_trunc.echo")
    with open(zsrc, "wb") as f:
        f.write(b"the quick brown fox jumps over the lazy dog.\n" * 200)
    run([ECHO, "enc", zsrc, zenc, "zf5"])
    with open(zenc, "rb") as f:
        zbuf = f.read()
    zp = os.path.join(TMP, "zf5_trunc.bad")
    with open(zp, "wb") as f:
        f.write(zbuf[:len(zbuf) // 2])
    r = subprocess.run([ECHO, "dec", zp, os.path.join(TMP, "zf5_trunc.out")],
                       capture_output=True)
    if r.returncode != 1:
        FAILS += 1
        print(f"FAIL zf5 truncated: expected clean rejection, got rc={r.returncode}")
    else:
        print("ok   zf5 truncated rejected")
    # ZF5 crafted streams: both must be rejected cleanly (no OOB read/write).
    def zf5_varint(v):
        out = bytearray()
        while True:
            b = v & 0x7F
            v >>= 7
            if v:
                out.append(b | 0x80)
            else:
                out.append(b)
                return bytes(out)

    def zf5_cli_frame(raw_len, payload):
        return bytes([0xB0]) + zf5_varint(raw_len) + bytes([38]) + payload

    # (a) joint lens mode 2 with cnt > ZNPAIR (3172): stack overflow attempt.
    bad_joint = (b"ZF5\0" + zf5_varint(100) + zf5_varint(1) + zf5_varint(0) +
                 zf5_varint(0) + zf5_varint(8) + bytes([1]) +
                 bytes([3, 0]) +                      # lit lens: single symbol 0
                 bytes([2, 0xA0, 0x0F]) + b"\x00" * 2000 +  # joint lens: mode 2, cnt=4000
                 bytes([3, 0]) +                      # of lens: single symbol 0
                 b"\x00" * 8 + b"\x00" * 8)           # empty lit + 8 B seq + 8 zero tail
    zp = os.path.join(TMP, "zf5_joint_overflow.bad")
    with open(zp, "wb") as f:
        f.write(zf5_cli_frame(100, bad_joint))
    r = subprocess.run([ECHO, "dec", zp, os.path.join(TMP, "zf5_joint_overflow.out")],
                       capture_output=True)
    if r.returncode != 1:
        FAILS += 1
        print(f"FAIL zf5 joint lens overflow: expected clean rejection, got rc={r.returncode}")
    else:
        print("ok   zf5 joint lens overflow rejected")

    # (b) header litLen=0/totlit=0 with a sequence stream that emits literals:
    # the fast path must not read past the literal buffer.
    zsrc2 = os.path.join(TMP, "zf5_lit_oob.in")
    zenc2 = os.path.join(TMP, "zf5_lit_oob.echo")
    with open(zsrc2, "wb") as f:
        f.write(b"the quick brown fox jumps over the lazy dog.\n" * 200)
    run([ECHO, "enc", zsrc2, zenc2, "zf5"])
    with open(zenc2, "rb") as f:
        zf = f.read()
    i = 1
    while zf[i] & 0x80:
        i += 1
    i += 2
    pay = zf[i:]
    if pay[:4] != b"ZF5\0":
        FAILS += 1
        print("FAIL zf5 lit OOB: ZF5 payload not found")
    else:
        j = 4
        vals = []
        for _ in range(5):
            v = 0
            sh = 0
            while True:
                b = pay[j]
                j += 1
                v |= (b & 0x7F) << sh
                if not (b & 0x80):
                    break
                sh += 7
            vals.append(v)
        raw_len, seq_cnt, lit_len, totlit, seq_len = vals
        seq_mode = pay[j]
        j += 1
        lens_len = len(pay) - j - lit_len - seq_len - 8
        lens = pay[j:j + lens_len]
        seq = pay[j + lens_len + lit_len:j + lens_len + lit_len + seq_len]
        new_pay = (b"ZF5\0" + zf5_varint(raw_len) + zf5_varint(seq_cnt) +
                   zf5_varint(0) + zf5_varint(0) + zf5_varint(seq_len) +
                   bytes([seq_mode]) + lens + seq + b"\x00" * 8)
        zp2 = os.path.join(TMP, "zf5_lit_oob.bad")
        with open(zp2, "wb") as f:
            f.write(zf5_cli_frame(raw_len, new_pay))
        r = subprocess.run([ECHO, "dec", zp2, os.path.join(TMP, "zf5_lit_oob.out")],
                           capture_output=True)
        if r.returncode != 1:
            FAILS += 1
            print(f"FAIL zf5 lit OOB: expected clean rejection, got rc={r.returncode}")
        else:
            print("ok   zf5 lit OOB rejected")
    # (c) empty literal and sequence streams: zf5_br_init must not shift a
    # 64-bit value by 64 when a stream has length 0 (SPEC 93).
    empty_zf5 = (b"ZF5\0" + zf5_varint(0) + zf5_varint(0) + zf5_varint(0) +
                 zf5_varint(0) + zf5_varint(0) + bytes([0]) +
                 bytes([3, 0]) * 4 + b"\x00" * 8)
    zp3 = os.path.join(TMP, "zf5_empty.bad")
    zo3 = os.path.join(TMP, "zf5_empty.out")
    with open(zp3, "wb") as f:
        f.write(zf5_cli_frame(0, empty_zf5))
    r = subprocess.run([ECHO, "dec", zp3, zo3], capture_output=True)
    if r.returncode != 0 or open(zo3, "rb").read() != b"":
        FAILS += 1
        print(f"FAIL zf5 empty streams: rc={r.returncode}")
    else:
        print("ok   zf5 empty streams")
    # ZF6 (profile 39 / block codec 7): text, repetitive, random-ish, and a
    # multi-block payload that crosses the 4 KiB block boundary.
    roundtrip("zf6 text", b"the quick brown fox jumps over the lazy dog.\n" * 200,
              profile="zf6")
    roundtrip("zf6 repetitive", bytes(range(64)) * 100, profile="zf6")
    roundtrip("zf6 random-ish", bytes((i * 73 + 19) & 0xFF for i in range(5000)),
              profile="zf6")
    roundtrip("zf6 multi-block", aurora_big, profile="zf6")
    roundtrip("zf6blk multi-block", aurora_big, profile="zf6blk:4")
    # ZF6 malformed input: a truncated stream must be rejected cleanly.
    z6src = os.path.join(TMP, "zf6_trunc.in")
    z6enc = os.path.join(TMP, "zf6_trunc.echo")
    with open(z6src, "wb") as f:
        f.write(b"the quick brown fox jumps over the lazy dog.\n" * 200)
    run([ECHO, "enc", z6src, z6enc, "zf6"])
    with open(z6enc, "rb") as f:
        z6buf = f.read()
    z6p = os.path.join(TMP, "zf6_trunc.bad")
    with open(z6p, "wb") as f:
        f.write(z6buf[:len(z6buf) // 2])
    r = subprocess.run([ECHO, "dec", z6p, os.path.join(TMP, "zf6_trunc.out")],
                       capture_output=True)
    if r.returncode != 1:
        FAILS += 1
        print(f"FAIL zf6 truncated: expected clean rejection, got rc={r.returncode}")
    else:
        print("ok   zf6 truncated rejected")
    # ZF6 crafted streams: malformed header/lens/table/token/escape/offset
    # must be rejected cleanly (no OOB read/write).
    def zf6_varint(v):
        out = bytearray()
        while True:
            b = v & 0x7F
            v >>= 7
            if v:
                out.append(b | 0x80)
            else:
                out.append(b)
                return bytes(out)

    def zf6_cli_frame(raw_len, payload):
        return bytes([0xB0]) + zf6_varint(raw_len) + bytes([39]) + payload

    def zf6_stream(raw_len, seq_count, rec_len, ext_len, tail_len, ntok,
                   tok_mode, lens_bytes, table, tokstream, rec, ext, tail):
        hdr = (b"ZF6\0" + zf6_varint(raw_len) + zf6_varint(seq_count) +
               zf6_varint(rec_len) + zf6_varint(ext_len) +
               zf6_varint(tail_len) + zf6_varint(ntok) + bytes([tok_mode]))
        if tok_mode == 1:
            hdr += lens_bytes
        return hdr + table + tokstream + rec + ext + tail + b"\x00" * 32

    def zf6_table(entries):
        return b"".join(e.to_bytes(4, "little") for e in entries)

    esc = 0x80000000
    normal = 0x400  # ll=0, ml=4, rk=0
    crafted = [
        ("bad magic", b"ZF7\0" + b"\x00" * 40),
        ("short header", b"ZF6\0" + zf6_varint(100) + b"\x00" * 40),
        ("ntok too large", zf6_stream(100, 0, 0, 0, 0, 4096, 0, b"",
                                      b"", b"", b"", b"", b"")),
        ("bad huffman lens", zf6_stream(100, 1, 0, 0, 0, 2, 1,
                                        zf6_varint(0) * 4 + bytes([0xCC]),
                                        zf6_table([normal, esc]), b"", b"", b"", b"")),
        ("oversubscribed huffman", zf6_stream(100, 1, 0, 0, 0, 4, 1,
                                              zf6_varint(0) * 4 + bytes([0x11, 0x01]),
                                              zf6_table([normal, normal, normal, esc]),
                                              b"", b"", b"", b"")),
        ("bad table last", zf6_stream(100, 0, 0, 0, 0, 2, 0, b"",
                                      zf6_table([normal, normal]), b"", b"", b"", b"")),
        ("bad token", zf6_stream(0, 1, 0, 0, 0, 2, 0, b"",
                                 zf6_table([normal, esc]), b"\x05", b"", b"", b"")),
        ("truncated payload", zf6_stream(0, 0, 100, 0, 0, 2, 0, b"",
                                         zf6_table([normal, esc]), b"", b"", b"", b"")),
        ("bad escape", zf6_stream(0, 1, 0, 0, 0, 2, 0, b"",
                                  zf6_table([normal, esc]), b"\x01", b"", b"", b"")),
        ("bad offset zero", zf6_stream(100, 1, 2, 0, 0, 2, 0, b"",
                                       zf6_table([0xC0400, esc]), b"\x00",
                                       b"\x00\x00", b"", b"")),
        ("bad offset huge", zf6_stream(100, 1, 2, 0, 0, 2, 0, b"",
                                       zf6_table([0xC0400, esc]), b"\x00",
                                       b"\xff\xff", b"", b"")),
    ]
    for name, payload in crafted:
        zp = os.path.join(TMP, "zf6_crafted.bad")
        with open(zp, "wb") as f:
            f.write(zf6_cli_frame(100, payload))
        r = subprocess.run([ECHO, "dec", zp, os.path.join(TMP, "zf6_crafted.out")],
                           capture_output=True)
        if r.returncode != 1:
            FAILS += 1
            print(f"FAIL zf6 crafted {name}: expected clean rejection, got rc={r.returncode}")
        else:
            print(f"ok   zf6 crafted {name} rejected")
    # ZF6 Huffman token mode with seqCount 1 and 5: the four token streams
    # are split ceil(n/4) each, so the tail streams are empty; the decoder
    # must not underflow their lengths (regression: n3 = n - 3*seg).
    lens1 = bytes([0x11])  # token 0 len 1, token 1 len 1
    tab1 = zf6_table([0x401, esc])  # ll=1, ml=4, rk=0 (rep offset 1)
    for name, raw_len, seq_count, hlen, tokstream, rec, want in [
        ("tokmode1 seq1", 5, 1, [1, 0, 0, 0], b"\x00", b"A", b"AAAAA"),
        ("tokmode1 seq5", 25, 5, [1, 1, 1, 0], b"\x00\x00\x00", b"ABCDE",
         b"AAAAABBBBBCCCCCDDDDDEEEEE"),
    ]:
        payload = zf6_stream(raw_len, seq_count, len(rec), 0, 0, 2, 1,
                             bytes(hlen) + lens1, tab1, tokstream, rec,
                             b"", b"")
        zp = os.path.join(TMP, "zf6_huff.bad")
        zo = os.path.join(TMP, "zf6_huff.out")
        with open(zp, "wb") as f:
            f.write(zf6_cli_frame(raw_len, payload))
        r = subprocess.run([ECHO, "dec", zp, zo], capture_output=True)
        if r.returncode != 0 or open(zo, "rb").read() != want:
            FAILS += 1
            print(f"FAIL zf6 {name}: rc={r.returncode}")
        else:
            print(f"ok   zf6 {name}")
    # ZF7 (profile 51 / block codec 10): text, repetitive, random-ish, and
    # a multi-block payload that crosses the 4 KiB block boundary.
    roundtrip("zf7 text", b"the quick brown fox jumps over the lazy dog.\n" * 200,
              profile="zf7")
    roundtrip("zf7 repetitive", bytes(range(64)) * 100, profile="zf7")
    roundtrip("zf7 random-ish", bytes((i * 73 + 19) & 0xFF for i in range(5000)),
              profile="zf7")
    roundtrip("zf7 multi-block", aurora_big, profile="zf7")
    roundtrip("zf7blk multi-block", aurora_big, profile="zf7blk:4")
    # ZF7 malformed input: a truncated stream must be rejected cleanly.
    z7src = os.path.join(TMP, "zf7_trunc.in")
    z7enc = os.path.join(TMP, "zf7_trunc.echo")
    with open(z7src, "wb") as f:
        f.write(b"the quick brown fox jumps over the lazy dog.\n" * 200)
    run([ECHO, "enc", z7src, z7enc, "zf7"])
    with open(z7enc, "rb") as f:
        z7buf = f.read()
    z7p = os.path.join(TMP, "zf7_trunc.bad")
    with open(z7p, "wb") as f:
        f.write(z7buf[:len(z7buf) // 2])
    r = subprocess.run([ECHO, "dec", z7p, os.path.join(TMP, "zf7_trunc.out")],
                       capture_output=True)
    if r.returncode != 1:
        FAILS += 1
        print(f"FAIL zf7 truncated: expected clean rejection, got rc={r.returncode}")
    else:
        print("ok   zf7 truncated rejected")
    # ZF7 crafted streams: malformed header/lens/table/token/escape/offset
    # must be rejected cleanly (no OOB read/write).
    def zf7_varint(v):
        out = bytearray()
        while True:
            b = v & 0x7F
            v >>= 7
            if v:
                out.append(b | 0x80)
            else:
                out.append(b)
                return bytes(out)

    def zf7_cli_frame(raw_len, payload):
        return bytes([0xB0]) + zf7_varint(raw_len) + bytes([51]) + payload

    def zf7_stream(raw_len, seq_count, rec_len, ext_len, tail_len, ntok,
                   tok_mode, lens_bytes, table, tokstream, rec, ext, tail):
        hdr = (b"ZF7\0" + zf7_varint(raw_len) + zf7_varint(seq_count) +
               zf7_varint(rec_len) + zf7_varint(ext_len) +
               zf7_varint(tail_len) + zf7_varint(ntok) + bytes([tok_mode]))
        if (tok_mode & 0x7F) == 1:
            hdr += lens_bytes
        return hdr + table + tokstream + rec + ext + tail + b"\x00" * 32

    def zf7_table(entries):
        return b"".join(e.to_bytes(4, "little") for e in entries)

    esc = 0xFFFFF
    normal = 0xC0400  # ll=0, ml=4, rk=3
    # Complete 258-symbol Huffman table: symbol 0 has a 1-bit code, symbols
    # 1..256 have 9-bit codes (Kraft 1/2 + 256/512 = 1), escape unused.
    lens258_arr = [1] + [9] * 256 + [0]
    lens258 = bytes(lens258_arr[i] | ((lens258_arr[i + 1] if i + 1 < len(lens258_arr) else 0) << 4)
                    for i in range(0, len(lens258_arr), 2))
    tab258 = zf7_table([0x401] * 257 + [esc])
    crafted = [
        ("bad magic", b"ZF6\0" + b"\x00" * 40),
        ("short header", b"ZF7\0" + zf7_varint(100) + b"\x00" * 40),
        ("ntok too large", zf7_stream(100, 0, 0, 0, 0, 4096, 0, b"",
                                      b"", b"", b"", b"", b"")),
        ("bad huffman lens", zf7_stream(100, 1, 0, 0, 0, 2, 1,
                                        zf7_varint(0) * 3 + bytes([0xCC]),
                                        zf7_table([normal, esc]), b"", b"", b"", b"")),
        ("bad huffman table", zf7_stream(100, 1, 0, 0, 0, 2, 1,
                                         zf7_varint(0) * 3 + bytes([0x22]),
                                         zf7_table([normal, esc]), b"", b"", b"", b"")),
        ("oversubscribed huffman", zf7_stream(100, 1, 0, 0, 0, 4, 1,
                                              zf7_varint(0) * 3 + bytes([0x11, 0x01]),
                                              zf7_table([normal, normal, normal, esc]),
                                              b"", b"", b"", b"")),
        ("bad table last", zf7_stream(100, 0, 0, 0, 0, 2, 0, b"",
                                      zf7_table([normal, normal]), b"", b"", b"", b"")),
        ("bad token", zf7_stream(0, 1, 0, 0, 0, 2, 0, b"",
                                 zf7_table([normal, esc]), b"\x05", b"", b"", b"")),
        ("truncated payload", zf7_stream(0, 0, 100, 0, 0, 2, 0, b"",
                                         zf7_table([normal, esc]), b"", b"", b"", b"")),
        ("bad escape", zf7_stream(0, 1, 0, 0, 0, 2, 0, b"",
                                  zf7_table([normal, esc]), b"\x01", b"", b"", b"")),
        ("bad offset zero", zf7_stream(100, 1, 2, 0, 0, 2, 0, b"",
                                       zf7_table([normal, esc]), b"\x00",
                                       b"\x00\x00", b"", b"")),
        ("bad offset huge", zf7_stream(100, 1, 2, 0, 0, 2, 0, b"",
                                       zf7_table([normal, esc]), b"\x00",
                                       b"\xff\xff", b"", b"")),
    ]
    for name, payload in crafted:
        zp = os.path.join(TMP, "zf7_crafted.bad")
        with open(zp, "wb") as f:
            f.write(zf7_cli_frame(100, payload))
        r = subprocess.run([ECHO, "dec", zp, os.path.join(TMP, "zf7_crafted.out")],
                           capture_output=True)
        if r.returncode != 1:
            FAILS += 1
            print(f"FAIL zf7 crafted {name}: expected clean rejection, got rc={r.returncode}")
        else:
            print(f"ok   zf7 crafted {name} rejected")
    # Huffman token mode (tokMode=1) stream bounds: hlen 0 with a large
    # seqCount used to read past the input buffer in the chunk readers.
    crafted_huff = [
        ("huffman hlen zero", 1000000,
         zf7_stream(1000000, 100000, 0, 0, 0, 2, 1,
                    zf7_varint(0) * 3 + bytes([0x11]),
                    zf7_table([normal, esc]), b"", b"", b"", b"")),
        ("huffman hlen short", 1000000,
         zf7_stream(1000000, 100000, 0, 0, 0, 2, 1,
                    zf7_varint(1) + zf7_varint(0) * 2 + bytes([0x11]),
                    zf7_table([normal, esc]), b"\x00", b"", b"", b"")),
        # 15 tokens with 1-bit codes consume 15 bits < 32 (no refill), so
        # the refill bound alone would not catch an empty stream.
        ("huffman lookahead", 1000,
         zf7_stream(1000, 15, 0, 0, 0, 2, 1,
                    zf7_varint(0) * 3 + bytes([0x11]),
                    zf7_table([normal, esc]), b"", b"", b"", b"")),
        # 1-byte streams whose 0xFF bytes decode to 9-bit codes: 9 bits
        # consumed from an 8-bit stream must be rejected after decoding.
        ("huffman bits past stream", 20,
         zf7_stream(20, 4, 4, 0, 0, 258, 1,
                    zf7_varint(1) * 3 + lens258,
                    tab258, b"\xff\xff\xff\xff", b"AAAA", b"", b"")),
    ]
    for name, raw_len, payload in crafted_huff:
        zp = os.path.join(TMP, "zf7_crafted.bad")
        with open(zp, "wb") as f:
            f.write(zf7_cli_frame(raw_len, payload))
        r = subprocess.run([ECHO, "dec", zp, os.path.join(TMP, "zf7_crafted.out")],
                           capture_output=True)
        if r.returncode != 1:
            FAILS += 1
            print(f"FAIL zf7 crafted {name}: expected clean rejection, got rc={r.returncode}")
        else:
            print(f"ok   zf7 crafted {name} rejected")
    # ZF7 Huffman token mode with seqCount 1 and 5: the four token streams
    # are split ceil(n/4) each, so the tail streams are empty; the decoder
    # must not underflow their lengths (regression: n3 = n - 3*seg).
    lens1 = bytes([0x11])  # token 0 len 1, token 1 len 1
    tab1 = zf7_table([0x401, esc])  # ll=1, ml=4, rk=0 (rep offset 1)
    for name, raw_len, seq_count, hlen, tokstream, rec, want in [
        ("tokmode1 seq1", 5, 1, [1, 0, 0], b"\x00", b"A", b"AAAAA"),
        ("tokmode1 seq5", 25, 5, [1, 1, 1], b"\x00\x00\x00\x00", b"ABCDE",
         b"AAAAABBBBBCCCCCDDDDDEEEEE"),
    ]:
        lens_bytes = b"".join(zf7_varint(h) for h in hlen) + lens1
        payload = zf7_stream(raw_len, seq_count, len(rec), 0, 0, 2, 1,
                             lens_bytes, tab1, tokstream, rec, b"", b"")
        zp = os.path.join(TMP, "zf7_huff.bad")
        zo = os.path.join(TMP, "zf7_huff.out")
        with open(zp, "wb") as f:
            f.write(zf7_cli_frame(raw_len, payload))
        r = subprocess.run([ECHO, "dec", zp, zo], capture_output=True)
        if r.returncode != 0 or open(zo, "rb").read() != want:
            FAILS += 1
            print(f"FAIL zf7 {name}: rc={r.returncode}")
        else:
            print(f"ok   zf7 {name}")
    # Aurora3 (profile 41 / block codec 8): text, repetitive, random-ish,
    # multi-block, truncation and malformed block headers.
    roundtrip("aurora3 text", b"the quick brown fox jumps over the lazy dog.\n" * 200,
              profile="aurora3")
    roundtrip("aurora3 repetitive", bytes(range(64)) * 100, profile="aurora3")
    roundtrip("aurora3 random-ish", bytes((i * 73 + 19) & 0xFF for i in range(5000)),
              profile="aurora3")
    roundtrip("aurora3 multi-block", aurora_big, profile="aurora3")
    roundtrip("aurora3blk multi-block", aurora_big, profile="aurora3blk:4")
    # Long match (len >= 258, length code >= 32) followed by more tokens:
    # exercises the previous-length context after a long match.
    a3long = bytes((i * 37 + 11) & 0xFF for i in range(1024))
    roundtrip("aurora3 long match", a3long + a3long + b"tail" + a3long[:512] + b"end",
              profile="aurora3")
    # Match source offset beyond 24 bits (16 MiB): the decoder must not
    # truncate the source offset when executing a chunk.
    import random as _random
    a3head = _random.Random(1234).randbytes(1 << 20)
    a3far = a3head + b"\x00" * (16 * 1024 * 1024) + a3head[:4096]
    roundtrip("aurora3 far backref", a3far, profile="aurora3")
    # Chunk-boundary context: the super-table command loop must keep the
    # previous rep-match context across a 960-token chunk boundary when
    # lenctx/runctx mode 1 is selected.  Force the mode-1 config on a 40 KB
    # input with >960 tokens.
    a3x = 2
    def _a3nxt():
        nonlocal a3x
        a3x = (1664525 * a3x + 1013904223) & 0xFFFFFFFF
        return (a3x >> 16) & 0xFF
    a3blk = bytes(_a3nxt() for _ in range(64))
    a3chunk = bytearray()
    for _ in range(700):
        b = bytearray(a3blk)
        for _ in range(3):
            b[_a3nxt() % 64] = _a3nxt()
        a3chunk += b
    a3cb = bytes(a3chunk[:40000])
    a3src = os.path.join(TMP, "aurora3_cb.in")
    a3enc = os.path.join(TMP, "aurora3_cb.echo")
    a3dec = os.path.join(TMP, "aurora3_cb.out")
    with open(a3src, "wb") as f:
        f.write(a3cb)
    env = dict(os.environ, A3_CFGONLY="9", A3_TOKENPEN="4")
    r = subprocess.run([ECHO, "enc", a3src, a3enc, "aurora3f"], capture_output=True, env=env)
    if r.returncode != 0:
        FAILS += 1
        print(f"FAIL aurora3 chunk-boundary: encode rc={r.returncode}")
    else:
        with open(a3enc, "rb") as f:
            a3buf = f.read()
        a3off = 1
        while a3off < len(a3buf) and (a3buf[a3off] & 0x80):
            a3off += 1
        a3pay = a3off + 2
        flags = a3buf[a3pay + 1] if a3pay + 1 < len(a3buf) else 0
        if ((flags >> 4) & 3) != 1 or ((flags >> 6) & 3) != 1:
            FAILS += 1
            print(f"FAIL aurora3 chunk-boundary: expected lenctx/runctx 1, got flags 0x{flags:02x}")
        else:
            r = subprocess.run([ECHO, "dec", a3enc, a3dec], capture_output=True)
            with open(a3dec, "rb") as f:
                got = f.read() if r.returncode == 0 else b""
            if r.returncode != 0 or got != a3cb:
                FAILS += 1
                print(f"FAIL aurora3 chunk-boundary: decode rc={r.returncode} len={len(got)}")
            else:
                print("ok   aurora3 chunk-boundary")
    a3src = os.path.join(TMP, "aurora3_trunc.in")
    a3enc = os.path.join(TMP, "aurora3_trunc.echo")
    with open(a3src, "wb") as f:
        f.write(b"the quick brown fox jumps over the lazy dog.\n" * 200)
    run([ECHO, "enc", a3src, a3enc, "aurora3"])
    with open(a3enc, "rb") as f:
        a3buf = f.read()
    a3p = os.path.join(TMP, "aurora3_trunc.bad")
    with open(a3p, "wb") as f:
        f.write(a3buf[:len(a3buf) // 2])
    r = subprocess.run([ECHO, "dec", a3p, os.path.join(TMP, "aurora3_trunc.out")],
                       capture_output=True)
    if r.returncode != 1:
        FAILS += 1
        print(f"FAIL aurora3 truncated: expected clean rejection, got rc={r.returncode}")
    else:
        print("ok   aurora3 truncated rejected")
    # Locate the compact profile byte (41) after the b0 + varint(orig) header.
    a3off = 1
    while a3off < len(a3buf) and (a3buf[a3off] & 0x80):
        a3off += 1
    a3pay = a3off + 2
    for name, mut in [
        ("bad magic bits", lambda b: b.__setitem__(a3pay, b[a3pay] & 0xFC)),
        ("bad flags2 combo", lambda b: b.__setitem__(a3pay + 6, 0x0A)),
        ("bad nctx", lambda b: b.__setitem__(a3pay, (b[a3pay] & 0xE3) | (7 << 2))),
    ]:
        bad = bytearray(a3buf)
        if a3pay + 6 < len(bad):
            mut(bad)
            bp = os.path.join(TMP, "aurora3_crafted.bad")
            with open(bp, "wb") as f:
                f.write(bad)
            r = subprocess.run([ECHO, "dec", bp, os.path.join(TMP, "aurora3_crafted.out")],
                               capture_output=True)
            if r.returncode != 1:
                FAILS += 1
                print(f"FAIL aurora3 crafted {name}: expected clean rejection, got rc={r.returncode}")
            else:
                print(f"ok   aurora3 crafted {name} rejected")
    roundtrip("aurora3s text", b"the quick brown fox jumps over the lazy dog.\n" * 200,
              profile="aurora3s")
    roundtrip("aurora3s repetitive", bytes(range(64)) * 100, profile="aurora3s")
    roundtrip("aurora3s random-ish", bytes((i * 73 + 19) & 0xFF for i in range(5000)),
              profile="aurora3s")
    a3s_src = os.path.join(TMP, "aurora3s_cfg.in")
    a3s_enc = os.path.join(TMP, "aurora3s_cfg.echo")
    a3s_dec = os.path.join(TMP, "aurora3s_cfg.out")
    a3s_data = (b"int main(void) { return 0; }\n" * 80 +
                bytes((i * 29 + 7) & 0xFF for i in range(1024)))
    with open(a3s_src, "wb") as f:
        f.write(a3s_data)
    a3s_bad = 0
    for ci in range(20):
        env = dict(os.environ, A3_CFGONLY=str(ci))
        r = subprocess.run([ECHO, "enc", a3s_src, a3s_enc, "aurora3s"], capture_output=True, env=env)
        if r.returncode != 0:
            a3s_bad += 1
            print(f"FAIL aurora3s config {ci}: encode rc={r.returncode}")
            continue
        with open(a3s_enc, "rb") as f:
            buf = f.read()
        off = 1
        while off < len(buf) and (buf[off] & 0x80):
            off += 1
        pay = off + 2
        if pay + 6 >= len(buf) or buf[off + 1] != 44:
            a3s_bad += 1
            print(f"FAIL aurora3s config {ci}: profile byte {buf[off + 1] if off + 1 < len(buf) else -1}")
            continue
        b0, b1, b2 = buf[pay], buf[pay + 1], buf[pay + 2]
        nctx = (b0 >> 2) & 7
        nd = ((b0 >> 5) & 7) + 1
        raw = b2 & 15
        nt = (b2 >> 4) + 1
        if (b0 & 3) != 3 or nd != 1 or raw > 2 or nt > (1 << nctx) or (b1 & 0x3C) != 0 or (b1 >> 4) != 0:
            a3s_bad += 1
            print(f"FAIL aurora3s config {ci}: header {b0:02x} {b1:02x} {b2:02x}")
            continue
        r = subprocess.run([ECHO, "dec", a3s_enc, a3s_dec], capture_output=True)
        with open(a3s_dec, "rb") as f:
            got = f.read() if r.returncode == 0 else b""
        if r.returncode != 0 or got != a3s_data:
            a3s_bad += 1
            print(f"FAIL aurora3s config {ci}: decode rc={r.returncode} len={len(got)}")
    if a3s_bad:
        FAILS += 1
    else:
        print("ok   aurora3s configs 0-19")

    # Small-file command tables with two 1-bit codes (hdec_build maxlen 7,
    # size 128): the pattern fill must not write past the 128-entry table.
    # paper2 prefixes 32/100/150/300 exercise the small-file paths (300
    # triggers size=128 l1n=2 for aurora3s46); sum prefixes 200/300 trigger
    # size=128 l1n=2 for all three presets.
    p2pre = (
        b'.pn 0\n.ls1\n.EQ\ndelim $$\n.EN\n.ev1\n.ps-2\n.vs-2\n.ev\n\\&\n.sp 10\n.'
        b'ps+4\n.ce\nCOMPUTER (IN)SECURITY \\(em\n.sp\n.ce\nINFILTRATING OPE'
        b'N SYSTEMS\n.ps-4\n.sp4\n.ce\nIan H. Witten\n.sp2\n.ce4\nDepartment '
        b'of Computer Science\nThe University of Calgary\n2500 Universit'
        b'y Drive NW\nCalgary, Canada T2N 1N4\n.sp2\n.ce2\nNovember 1986\nR')
    for n in (32, 100, 150, 300):
        for prof in ("aurora3s", "aurora3s46", "aurora3s27"):
            roundtrip(f"aurora3s small cmd {n} {prof}", p2pre[:n], profile=prof)
    sumpre = (
        b'\x7fELF\x01\x02\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x02\x00\x02\x00\x00\x00\x01\x00\x01\x0b\x98\x00\x00\x004\x00\x00\x91P\x00\x00\x00\x00\x004\x00 \x00\x05\x00(\x00\x1a\x00\x17\x00\x00\x00\x06\x00\x00\x004'
        b'\x00\x01\x004\x00\x00\x00\x00\x00\x00\x00\xa0\x00\x00\x00\xa0\x00\x00\x00\x05\x00\x00\x00\x00\x00\x00\x00\x03\x00\x00\x00\xd4\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x11\x00\x00\x00\x00\x00\x00\x00\x04\x00\x00\x00\x00\x00\x00\x00\x01'
        b'\x00\x00\x00\x00\x00\x01\x00\x00\x00\x00\x00\x00\x00\x00$\x03\x00\x00$\x03\x00\x00\x00\x05\x00\x01\x00\x00\x00\x00\x00\x01\x00\x00$\x04\x00\x02$\x04\x00\x00\x00\x00\x00\x00\x01\xcc\x00\x00\x03<\x00\x00\x00\x07\x00\x01\x00\x00'
        b'\x00\x00\x00\x02\x00\x00$\x08\x00\x02$\x08\x00\x00\x00\x00\x00\x00\x00\x88\x00\x00\x00\x00\x00\x00\x00\x07\x00\x00\x00\x00/usr/lib/ld.so.1\x00\x00\x00\x00\x00\x00\x00C\x00\x00\x00R'
        b'\x00\x00\x00B\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x005\x00\x00\x00/\x00\x00\x00\x00\x00\x00\x00M\x00\x00\x00\x00\x00\x00\x00K\x00\x00\x00@\x00\x00\x002\x00\x00\x008\x00\x00\x00\x1c\x00\x00\x00>')
    for n in (200, 300):
        for prof in ("aurora3s", "aurora3s46", "aurora3s27"):
            roundtrip(f"aurora3s small cmd sum {n} {prof}", sumpre[:n], profile=prof)
    # SPARC BCJ wrapper (aurora6bcj): filters SPARC ELF inputs only; on
    # other inputs it must match aurora6 byte for byte.
    roundtrip("aurora6bcj sum prefix", sumpre[:300], profile="aurora6bcj")
    roundtrip("aurora6bcj text", b"the quick brown fox jumps over the lazy dog.\n" * 200,
              profile="aurora6bcj")
    for prof in ("aurora6", "aurora6bcj"):
        src = os.path.join(TMP, "in.bin")
        enc = os.path.join(TMP, f"bcj_{prof}.echo")
        with open(src, "wb") as f:
            f.write(b"the quick brown fox jumps over the lazy dog.\n" * 200)
        run([ECHO, "enc", src, enc, prof])
    if open(os.path.join(TMP, "bcj_aurora6.echo"), "rb").read() != \
       open(os.path.join(TMP, "bcj_aurora6bcj.echo"), "rb").read():
        FAILS += 1
        print("FAIL aurora6bcj non-SPARC differs from aurora6")
    else:
        print("ok   aurora6bcj non-SPARC identical to aurora6")
    # Aurora4 (profile 42, same block codec 8, raw format version 1):
    # 64-context literal tables, 9-byte block header, greedy+DP parse.
    roundtrip("aurora4 text", b"the quick brown fox jumps over the lazy dog.\n" * 200,
              profile="aurora4")
    roundtrip("aurora4 repetitive", bytes(range(64)) * 100, profile="aurora4")
    roundtrip("aurora4 random-ish", bytes((i * 73 + 19) & 0xFF for i in range(5000)),
              profile="aurora4")
    roundtrip("aurora4 multi-block", aurora_big, profile="aurora4")
    roundtrip("aurora4 long match", a3long + a3long + b"tail" + a3long[:512] + b"end",
              profile="aurora4")
    # Shallow parse for speed: the 4 KiB tail still matches the head at a
    # >16 MiB distance, which is the decoder path under test.
    roundtrip("aurora4 far backref", a3far, profile="aurora4",
              env=dict(os.environ, A3_DEPTH="8", A3_NICE="32", A3_ITERS="1"))
    a4src = os.path.join(TMP, "aurora4_trunc.in")
    a4enc = os.path.join(TMP, "aurora4_trunc.echo")
    with open(a4src, "wb") as f:
        f.write(b"the quick brown fox jumps over the lazy dog.\n" * 200)
    run([ECHO, "enc", a4src, a4enc, "aurora4"])
    with open(a4enc, "rb") as f:
        a4buf = f.read()
    a4p = os.path.join(TMP, "aurora4_trunc.bad")
    with open(a4p, "wb") as f:
        f.write(a4buf[:len(a4buf) // 2])
    r = subprocess.run([ECHO, "dec", a4p, os.path.join(TMP, "aurora4_trunc.out")],
                       capture_output=True)
    if r.returncode != 1:
        FAILS += 1
        print(f"FAIL aurora4 truncated: expected clean rejection, got rc={r.returncode}")
    else:
        print("ok   aurora4 truncated rejected")
    a4off = 1
    while a4off < len(a4buf) and (a4buf[a4off] & 0x80):
        a4off += 1
    a4pay = a4off + 2
    for name, mut in [
        ("bad version", lambda b: b.__setitem__(a4pay, (b[a4pay] & 0xFC) | 2)),
        ("bad raw_sel", lambda b: b.__setitem__(a4pay + 7, 32)),
        ("bad nt", lambda b: b.__setitem__(a4pay + 8, 65)),
        ("bad flags2 combo", lambda b: b.__setitem__(a4pay + 6, 0x0A)),
    ]:
        bad = bytearray(a4buf)
        if a4pay + 8 < len(bad):
            mut(bad)
            bp = os.path.join(TMP, "aurora4_crafted.bad")
            with open(bp, "wb") as f:
                f.write(bad)
            r = subprocess.run([ECHO, "dec", bp, os.path.join(TMP, "aurora4_crafted.out")],
                               capture_output=True)
            if r.returncode != 1:
                FAILS += 1
                print(f"FAIL aurora4 crafted {name}: expected clean rejection, got rc={r.returncode}")
            else:
                print(f"ok   aurora4 crafted {name} rejected")
    roundtrip("aurora fast multi-chunk", aurora_big, profile="aurora:fast")
    roundtrip("aurora fast block token", aurora_big, profile="aurora:4:fast")
    # Aurora malformed input: the four-slot distance flag (bit 2 of the block
    # flags byte) is not emitted and its tables are not built; a crafted
    # stream that sets it must be rejected cleanly, never read past them.
    asrc = os.path.join(TMP, "aurora_flag.in")
    aenc = os.path.join(TMP, "aurora_flag.echo")
    with open(asrc, "wb") as f:
        f.write(b"the quick brown fox jumps over the lazy dog.\n" * 200)
    run([ECHO, "enc", asrc, aenc, "aurora"])
    with open(aenc, "rb") as f:
        abuf = bytearray(f.read())
    amagic = abuf.find(b"AUR2")
    if amagic < 0 or amagic + 20 > len(abuf):
        FAILS += 1
        print("FAIL aurora dist4 flag: AUR2 header not found")
    else:
        abuf[amagic + 19] |= 0x04
        ap = os.path.join(TMP, "aurora_flag.bad")
        with open(ap, "wb") as f:
            f.write(abuf)
        r = subprocess.run([ECHO, "dec", ap, os.path.join(TMP, "aurora_flag.out")],
                           capture_output=True)
        if r.returncode != 1:
            FAILS += 1
            print(f"FAIL aurora dist4 flag: expected clean rejection, got rc={r.returncode}")
        else:
            print("ok   aurora dist4 flag rejected")

    # 1d. Delta-transform profile (16-bit deltas + MAX predictor)
    import math
    delta_data = b"".join(
        int(20000 + 15000 * math.sin(i / 37.0) + ((i * 29) % 61) - 30).to_bytes(2, "little", signed=False)
        for i in range(4000))
    for name, data in [("delta sine", delta_data),
                       ("delta text", b"the quick brown fox\n" * 300),
                       ("delta odd", bytes((i * 91 + 7) & 0xFF for i in range(1001))),
                       ("delta empty", b"")]:
        roundtrip(name, data, profile="delta")

    # 1e. Zigzag-varint delta profile
    for name, data in [("varint sine", delta_data),
                       ("varint pm2", bytes((i // 2 + (i % 2)) & 0xFF for i in range(4000))),
                       ("varint text", b"the quick brown fox\n" * 300),
                       ("varint odd", bytes((i * 91 + 7) & 0xFF for i in range(1001))),
                       ("varint empty", b"")]:
        roundtrip(name, data, profile="varint")

    # 1f. Fixed-width lane delta profile (profile 36)
    fw_ts32 = b"".join(
        ((1700000000 + i * 1000 + ((i * 7) % 3) - 1) & 0xFFFFFFFF).to_bytes(4, "little")
        for i in range(4000))
    fw_ts64 = b"".join(
        (1700000000000000000 + i * 1000000000).to_bytes(8, "little")
        for i in range(1000))
    fw_rec12 = b"".join(
        ((1700000000 + i) & 0xFFFFFFFF).to_bytes(4, "little") +
        (((i // 4) % 7 - 3) & 0xFFFF).to_bytes(2, "little") +
        (((i // 4) % 5 - 2) & 0xFFFF).to_bytes(2, "little") +
        (((i // 8) % 3 - 1) & 0xFFFF).to_bytes(2, "little") +
        ((i % 4) & 0xFFFF).to_bytes(2, "little")
        for i in range(1000))
    for name, data in [("fwdelta ts32 jitter", fw_ts32),
                       ("fwdelta ts64", fw_ts64),
                       ("fwdelta rec12", fw_rec12),
                       ("fwdelta text", b"the quick brown fox\n" * 300),
                       ("fwdelta odd", bytes((i * 91 + 7) & 0xFF for i in range(1001))),
                       ("fwdelta empty", b"")]:
        roundtrip(name, data, profile="fwdelta")
    roundtrip("auto fwdelta ts32", fw_ts32)

    # 1g. a.out VAX executable: auto detects the format and applies the VAX
    # PC-relative filter (BCJ filter id 5, base profile BIN).
    ao = bytearray(1024 + 256)
    ao[0] = 0x0b; ao[1] = 0x01
    ao[4] = 0x00; ao[5] = 0x01
    for i in range(32):
        off = 1024 + i * 8
        ao[off] = 0xEF
        d = (1024 - (off + 1)) & 0xFFFFFFFF
        ao[off + 1:off + 5] = d.to_bytes(4, "little")
    src = os.path.join(TMP, "aout.in")
    enc = os.path.join(TMP, "aout.echo")
    dec = os.path.join(TMP, "aout.out")
    with open(src, "wb") as f: f.write(ao)
    run([ECHO, "enc", src, enc, "auto"])
    run([ECHO, "dec", enc, dec])
    if open(dec, "rb").read() != bytes(ao):
        FAILS += 1
        print("FAIL aout vax: round-trip mismatch")
    elif compact_profile(enc) != 27:
        FAILS += 1
        print("FAIL aout vax: auto did not use the BCJ profile")
    else:
        print(f"ok   aout vax auto      {len(ao):8} -> {os.path.getsize(enc):8}")

    # 1h. Medium binary LZ trial: a 128 KiB non-text, non-numeric stream with
    # repeated 16-bit words passes the zfast gate and auto picks the elzaf
    # block container (profile 22).
    rng2 = random.Random(1234)
    base = bytearray()
    for _ in range(2048):
        w = (rng2.randrange(0x20) << 8) | rng2.randrange(256)
        base += w.to_bytes(2, "big")
    data = bytearray()
    while len(data) < 128 * 1024:
        blk = bytearray(base)
        for _ in range(10):
            p = rng2.randrange(len(blk)); blk[p] = rng2.randrange(256)
        data += blk
    data = bytes(data[:128 * 1024])
    src = os.path.join(TMP, "med.in")
    enc = os.path.join(TMP, "med.echo")
    dec = os.path.join(TMP, "med.out")
    with open(src, "wb") as f: f.write(data)
    run([ECHO, "enc", src, enc, "auto"])
    run([ECHO, "dec", enc, dec])
    if open(dec, "rb").read() != data:
        FAILS += 1
        print("FAIL medium binary elzaf: round-trip mismatch")
    elif compact_profile(enc) != 22:
        FAILS += 1
        print("FAIL medium binary elzaf: auto did not pick the block profile")
    else:
        print(f"ok   medium binary elzaf {len(data):8} -> {os.path.getsize(enc):8}")

    # 1i. MDL/SDF chemical-record gate: a small (<= 4 MiB) MDL file must
    # keep the normal auto path (not the > 4 MiB aurora5 fast path) and
    # round-trip.  The full 33.5 MB Silesia nci auto path is measured in
    # SPEC 100 (aurora5, profile 47).
    mdl_rec = (b"155542\n  Echo test 01010100000 2D\n\n"
               b"  2  1  0  0  0  0  0  0  0  0  1 V2000\n"
               b"    2.0000    0.0000    0.0000 C   0  0  0  0  0  0  0  0  0  0  0  0\n"
               b"    3.0000    0.0000    0.0000 N   0  0  0  0  0  0  0  0  0  0  0  0\n"
               b"  1  2  1  0  0  0  0\nM  END\n> <NSC>\n155542\n\n$$$$\n")
    mdl = (mdl_rec * (65536 // len(mdl_rec) + 1))[:65536]
    src = os.path.join(TMP, "mdl.in")
    enc = os.path.join(TMP, "mdl.echo")
    dec = os.path.join(TMP, "mdl.out")
    with open(src, "wb") as f: f.write(mdl)
    run([ECHO, "enc", src, enc, "auto"])
    run([ECHO, "dec", enc, dec])
    if open(dec, "rb").read() != mdl:
        FAILS += 1
        print("FAIL mdl small: round-trip mismatch")
    elif compact_profile(enc) == 47:
        FAILS += 1
        print("FAIL mdl small: auto used the >4 MiB aurora5 fast path")
    else:
        print(f"ok   mdl small auto     {len(mdl):8} -> {os.path.getsize(enc):8}")

    # 1c. Parallel stateless LZ
    for name, data in [("plz text", b"the quick brown fox\n"*500),
                       ("plz random", bytes((i*97+13)&0xFF for i in range(5000)))]:
        src = os.path.join(TMP, "in.bin")
        with open(src, "wb") as f: f.write(data)
        run([ECHO, "encplz", src, os.path.join(TMP, "p.plz"), "2"])
        run([ECHO, "decplz", os.path.join(TMP, "p.plz"), os.path.join(TMP, "p.out")])
        got = open(os.path.join(TMP, "p.out"), "rb").read()
        print(("ok   " if got == data else "FAIL ") + name)
        if got != data: FAILS += 1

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

    # 3a. Compact raw marker boundaries (0xA0..0xFE = lengths 1..95)
    for n in (1, 7, 8, 15, 63, 95, 96, 127, 200):
        data = bytes((i * 37 + 11) & 0xFF for i in range(n))
        src = os.path.join(TMP, "rawmark.in")
        with open(src, "wb") as f: f.write(data)
        enc = os.path.join(TMP, "rawmark.echo")
        run([ECHO, "enc", src, enc, "raw"])
        sz = os.path.getsize(enc)
        want = n + (1 if n <= 95 else 1 + len(bytes([n])) if n < 128 else 1 + 2)
        run([ECHO, "dec", enc, os.path.join(TMP, "rawmark.out")])
        got = open(os.path.join(TMP, "rawmark.out"), "rb").read()
        print(("ok   " if got == data and sz == want else "FAIL ") +
              f"raw marker n={n} size={sz}")
        if got != data or sz != want: FAILS += 1

    # 3b. Compact raw frames: truncation and bit flips must be rejected
    #     cleanly (exit 0/1), never crash.
    src = os.path.join(TMP, "rawfuzz.bin")
    with open(src, "wb") as f:
        f.write(bytes((i * 13 + 7) & 0xFF for i in range(4096)))
    enc = os.path.join(TMP, "rawfuzz.echo")
    run([ECHO, "enc", src, enc, "raw"])
    with open(enc, "rb") as f:
        base = f.read()
    crashes = 0
    for t in range(160):
        buf = bytearray(base)
        if t % 2 == 0:
            buf = buf[:rng.randrange(0, len(buf))]
        else:
            for _ in range(1 + rng.randrange(4)):
                i = rng.randrange(len(buf))
                buf[i] ^= 1 << rng.randrange(8)
        p = os.path.join(TMP, "rawfuzz.in")
        with open(p, "wb") as f:
            f.write(buf)
        r = subprocess.run([ECHO, "dec", p, os.path.join(TMP, "rawfuzz.out")],
                           capture_output=True)
        if r.returncode not in (0, 1):
            crashes += 1
    if crashes:
        FAILS += 1
        print(f"FAIL compact raw fuzz: {crashes} crashes")
    else:
        print("ok   compact raw fuzz      160 mutated frames")

    # 3c. Varint frames: mutations must never crash.
    src = os.path.join(TMP, "varfuzz.bin")
    with open(src, "wb") as f:
        f.write(b"".join(int(1000 + 800 * math.sin(i / 23.0)).to_bytes(2, "little", signed=False)
                         for i in range(3000)))
    enc = os.path.join(TMP, "varfuzz.echo")
    run([ECHO, "enc", src, enc, "varint"])
    with open(enc, "rb") as f:
        base = f.read()
    crashes = 0
    for t in range(80):
        buf = bytearray(base)
        if t % 2 == 0:
            buf = buf[:rng.randrange(0, len(buf))]
        else:
            for _ in range(1 + rng.randrange(4)):
                i = rng.randrange(len(buf))
                buf[i] ^= 1 << rng.randrange(8)
        p = os.path.join(TMP, "varfuzz.in")
        with open(p, "wb") as f:
            f.write(buf)
        r = subprocess.run([ECHO, "dec", p, os.path.join(TMP, "varfuzz.out")],
                           capture_output=True)
        if r.returncode not in (0, 1):
            crashes += 1
    if crashes:
        FAILS += 1
        print(f"FAIL varint fuzz: {crashes} crashes")
    else:
        print("ok   varint fuzz          80 mutated frames")

    # 3d. Fixed-width lane delta frames: mutations must never crash.
    src = os.path.join(TMP, "fwfuzz.bin")
    with open(src, "wb") as f:
        f.write(fw_ts32)
    enc = os.path.join(TMP, "fwfuzz.echo")
    run([ECHO, "enc", src, enc, "fwdelta"])
    with open(enc, "rb") as f:
        base = f.read()
    crashes = 0
    for t in range(80):
        buf = bytearray(base)
        if t % 2 == 0:
            buf = buf[:rng.randrange(0, len(buf))]
        else:
            for _ in range(1 + rng.randrange(4)):
                i = rng.randrange(len(buf))
                buf[i] ^= 1 << rng.randrange(8)
        p = os.path.join(TMP, "fwfuzz.in")
        with open(p, "wb") as f:
            f.write(buf)
        r = subprocess.run([ECHO, "dec", p, os.path.join(TMP, "fwfuzz.out")],
                           capture_output=True)
        if r.returncode not in (0, 1):
            crashes += 1
    if crashes:
        FAILS += 1
        print(f"FAIL fwdelta fuzz: {crashes} crashes")
    else:
        print("ok   fwdelta fuzz         80 mutated frames")

    # 3e. elza64 block frames: mutations must never crash.
    src = os.path.join(TMP, "e64fuzz.bin")
    with open(src, "wb") as f:
        f.write((b"the quick brown fox jumps over the lazy dog\n" * 400) +
                bytes((i * 37 + 11) & 0xFF for i in range(2000)))
    enc = os.path.join(TMP, "e64fuzz.echo")
    run([ECHO, "enc", src, enc, "elza64:4"])
    with open(enc, "rb") as f:
        base = f.read()
    crashes = 0
    for t in range(80):
        buf = bytearray(base)
        if t % 2 == 0:
            buf = buf[:rng.randrange(0, len(buf))]
        else:
            for _ in range(1 + rng.randrange(4)):
                i = rng.randrange(len(buf))
                buf[i] ^= 1 << rng.randrange(8)
        p = os.path.join(TMP, "e64fuzz.in")
        with open(p, "wb") as f:
            f.write(buf)
        r = subprocess.run([ECHO, "dec", p, os.path.join(TMP, "e64fuzz.out")],
                           capture_output=True)
        if r.returncode not in (0, 1):
            crashes += 1
    if crashes:
        FAILS += 1
        print(f"FAIL elza64 fuzz: {crashes} crashes")
    else:
        print("ok   elza64 fuzz          80 mutated frames")

    # 3e2. fastrec profile (55) session roundtrip: v6 full-profile preamble
    # (0xE7) with short frames, and the block container enc/dec.
    frblob = b"".join(('sensor,%d,temp=%d.%02d,hum=%d.%02d,ok=%d\n' %
                       (i % 16, 22 + (i % 3), (i * 7) % 100,
                        42 + (i % 5), (i * 13) % 100, 0 if i % 50 == 0 else 1)).encode()
                      for i in range(400))
    for frargs in (["senc3", "64", "fastrec"], ["senc3", "256", "fastrec"],
                   ["senc2", "64", "fastrec", "chdr5"]):
        enc = subprocess.run([ECHO] + frargs, input=frblob, capture_output=True)
        if enc.returncode != 0:
            FAILS += 1
            print(f"FAIL fastrec encode {frargs}")
            continue
        dec = subprocess.run([ECHO, "sdec3"], input=enc.stdout, capture_output=True)
        if dec.returncode != 0 or dec.stdout != frblob:
            FAILS += 1
            print(f"FAIL fastrec roundtrip {frargs}")
        else:
            print(f"ok   fastrec session     {' '.join(frargs)} {len(enc.stdout)} B")
    frsrc = os.path.join(TMP, "fastrec.in")
    with open(frsrc, "wb") as f:
        f.write(frblob)
    frenc = os.path.join(TMP, "fastrec.echo")
    frdec = os.path.join(TMP, "fastrec.out")
    r = subprocess.run([ECHO, "enc", frsrc, frenc, "fastrec"], capture_output=True)
    if r.returncode != 0:
        FAILS += 1
        print("FAIL fastrec block encode")
    else:
        r = subprocess.run([ECHO, "dec", frenc, frdec], capture_output=True)
        if r.returncode != 0 or open(frdec, "rb").read() != frblob:
            FAILS += 1
            print("FAIL fastrec block roundtrip")
        else:
            print(f"ok   fastrec block       {os.path.getsize(frenc)} B")

    # 3e3. fastrec2 profile (56) session roundtrip: same-key residual
    # transform over v6 full-profile preamble and the block container.
    for frargs in (["senc3", "64", "fastrec2"], ["senc3", "256", "fastrec2"],
                   ["senc2", "64", "fastrec2", "chdr5"]):
        enc = subprocess.run([ECHO] + frargs, input=frblob, capture_output=True)
        if enc.returncode != 0:
            FAILS += 1
            print(f"FAIL fastrec2 encode {frargs}")
            continue
        dec = subprocess.run([ECHO, "sdec3"], input=enc.stdout, capture_output=True)
        if dec.returncode != 0 or dec.stdout != frblob:
            FAILS += 1
            print(f"FAIL fastrec2 roundtrip {frargs}")
        else:
            print(f"ok   fastrec2 session    {' '.join(frargs)} {len(enc.stdout)} B")
    fr2enc = os.path.join(TMP, "fastrec2.echo")
    fr2dec = os.path.join(TMP, "fastrec2.out")
    r = subprocess.run([ECHO, "enc", frsrc, fr2enc, "fastrec2"], capture_output=True)
    if r.returncode != 0:
        FAILS += 1
        print("FAIL fastrec2 block encode")
    else:
        r = subprocess.run([ECHO, "dec", fr2enc, fr2dec], capture_output=True)
        if r.returncode != 0 or open(fr2dec, "rb").read() != frblob:
            FAILS += 1
            print("FAIL fastrec2 block roundtrip")
        else:
            print(f"ok   fastrec2 block      {os.path.getsize(fr2enc)} B")

    # 3f. v5 session streams: mutations/truncations must never crash.
    src = os.path.join(TMP, "v5fuzz.bin")
    with open(src, "wb") as f:
        f.write(b"".join(('{"id":%d,"v":%d}\n' % (i, i * 7)).encode()
                         for i in range(200)))
    v5blob = open(src, "rb").read()
    for v5args in (["senc3", "64", "fast"], ["senc3", "64", "smart"],
                   ["senc3", "64", "fastrec"], ["senc3", "256", "fastrec"],
                   ["senc3", "64", "fastrec2"], ["senc3", "256", "fastrec2"],
                   ["senc2", "64", "fast", "chdr5", "sync", "10", "digest", "5"]):
        enc = subprocess.run([ECHO] + v5args, input=v5blob, capture_output=True)
        if enc.returncode != 0:
            FAILS += 1
            print(f"FAIL v5 fuzz encode {v5args}")
            continue
        base = enc.stdout
        crashes = 0
        for t in range(40):
            buf = bytearray(base)
            if t % 2 == 0:
                buf = buf[:rng.randrange(0, len(buf))]
            else:
                for _ in range(1 + rng.randrange(4)):
                    i = rng.randrange(len(buf))
                    buf[i] ^= 1 << rng.randrange(8)
            try:
                r = subprocess.run([ECHO, "sdec3"], input=bytes(buf),
                                   capture_output=True, timeout=20)
                if r.returncode != 0:
                    crashes += 1
            except subprocess.TimeoutExpired:
                crashes += 1
        if crashes:
            FAILS += 1
            print(f"FAIL v5 session fuzz {' '.join(v5args)}: {crashes} crashes")
        else:
            print(f"ok   v5 session fuzz     40 mutated streams ({' '.join(v5args)})")

    # 3g. Corrupt header with an implausible output length: the ratio guard
    # alone allows (inlen << 20) bytes (1 TiB for a 1 MiB frame); the
    # decoder must reject it instead of allocating/prefaulting that much
    # (SPEC 93).
    zsrc3 = os.path.join(TMP, "huge_orig.in")
    zenc3 = os.path.join(TMP, "huge_orig.echo")
    with open(zsrc3, "wb") as f:
        f.write(b"the quick brown fox jumps over the lazy dog.\n" * 200)
    run([ECHO, "enc", zsrc3, zenc3, "zf5"])
    with open(zenc3, "rb") as f:
        zf = f.read()
    i = 1
    while zf[i] & 0x80:
        i += 1
    i += 2
    pay = zf[i:]
    if pay[:4] != b"ZF5\0":
        FAILS += 1
        print("FAIL huge orig: ZF5 payload not found")
    else:
        def put_varint(v):
            out = bytearray()
            while True:
                b = v & 0x7F
                v >>= 7
                if v:
                    out.append(b | 0x80)
                else:
                    out.append(b)
                    return bytes(out)
        pad = pay + b"\x00" * (1048576 - len(pay))
        huge = bytes([0xB0]) + put_varint(1 << 40) + bytes([38]) + pad
        hp = os.path.join(TMP, "huge_orig.bad")
        with open(hp, "wb") as f:
            f.write(huge)
        r = subprocess.run([ECHO, "dec", hp, os.path.join(TMP, "huge_orig.out")],
                           capture_output=True)
        if r.returncode != 1 or b"frame too large" not in r.stderr:
            FAILS += 1
            print(f"FAIL huge orig: rc={r.returncode} err={r.stderr[:80]!r}")
        else:
            print("ok   huge orig rejected")

    # 3h. sdec with empty/garbage input: zero decoded bytes must not pass a
    # NULL buffer to fwrite (SPEC 93).
    for name, args, data in [
        ("sdec empty", ["sdec"], b""),
        ("sdec garbage", ["sdec"], b"\x00" * 16),
        ("sdec robust garbage", ["sdec", "robust"], b"\x00" * 16),
    ]:
        r = subprocess.run([ECHO] + args, input=data, capture_output=True)
        if r.returncode != 0 or r.stdout != b"":
            FAILS += 1
            print(f"FAIL {name}: rc={r.returncode} out={len(r.stdout)}")
        else:
            print(f"ok   {name}")

    # 4. Corpus files present in the directory
    for name in ["tests/data/telemetry.txt", "tests/data/source.txt",
                 "tests/data/english.txt", "tests/data/binary.bin",
                 "tests/data/random.bin"]:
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
