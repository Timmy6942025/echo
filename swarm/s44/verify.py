#!/usr/bin/env python3
"""Independent byte-exact verification of the tiny fast path.

A separate Python implementation of the frozen canonical Huffman code reads
tinycode.h (the same header compiled into the C library).  It checks that:

  C encoder    == Python encoder  (frame bytes identical)
  C decoder(C frame)      == original
  Python decoder(C frame) == original
  C decoder(Python frame) == original

for every test message, including edge cases.  No core file is touched.
"""
import ctypes
import json
import os
import random
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


def parse_codebook(path):
    text = open(os.path.join(HERE, path)).read()
    def arr(name, cast):
        m = re.search(r"%s\[256\]\s*=\s*\{(.*?)\};" % name, text, re.S)
        vals = re.findall(r"(?:0x[0-9a-fA-F]+|\d+)", m.group(1))
        assert len(vals) == 256, (name, len(vals))
        return [cast(v, 0) for v in vals]
    lens = arr("TC_LEN", lambda v, b: int(v))
    codes = arr("TC_CODE", lambda v, b: int(v, 16))
    return lens, codes


LENS, CODES = parse_codebook("tinycode.h")
MAXBITS = 15
assert max(LENS) == MAXBITS


def py_encode(msg):
    n = len(msg)
    if n > 256:
        return None
    if n == 0:
        return bytes((2, 0))
    bits = sum(LENS[b] for b in msg)
    if bits + 7 < 8 * n:
        acc = 0
        nb = 0
        out = bytearray((1, n - 1))
        for b in msg:
            acc = (acc << LENS[b]) | CODES[b]
            nb += LENS[b]
            while nb >= 8:
                nb -= 8
                out.append((acc >> nb) & 0xFF)
                acc &= (1 << nb) - 1
        if nb:
            out.append((acc << (8 - nb)) & 0xFF)
        return bytes(out)
    return bytes((0, n - 1)) + msg


def build_dec_table():
    tab = [None] * (1 << MAXBITS)
    for s, l in enumerate(LENS):
        sh = MAXBITS - l
        base = CODES[s] << sh
        for i in range(1 << sh):
            tab[base + i] = (s, l)
    assert all(e is not None for e in tab)
    return tab


DEC = build_dec_table()


def py_decode(frame):
    if len(frame) < 2:
        return None
    tag, lb = frame[0], frame[1]
    if tag == 2:
        return b""
    n = lb + 1
    if tag == 0:
        return frame[2:2 + n] if len(frame) >= 2 + n else None
    if tag != 1 or n == 0 or n > 256:
        return None
    acc = 0
    nb = 0
    p = 2
    out = bytearray()
    avail = (len(frame) - 2) * 8
    for _ in range(n):
        while nb < MAXBITS and p < len(frame):
            acc = (acc << 8) | frame[p]
            p += 1
            nb += 8
        look = (acc >> (nb - MAXBITS)) if nb >= MAXBITS else (acc << (MAXBITS - nb))
        sym, l = DEC[look]
        if l > avail:
            return None
        avail -= l
        nb -= l
        acc &= (1 << nb) - 1
        out.append(sym)
    return bytes(out)


def main():
    lib = ctypes.CDLL(os.path.join(HERE, "libtiny.so"))
    lib.tiny_init.argtypes = []
    lib.tiny_init.restype = None
    lib.tiny_encode.argtypes = [ctypes.c_char_p, ctypes.c_size_t,
                                ctypes.c_void_p]
    lib.tiny_encode.restype = ctypes.c_size_t
    lib.tiny_decode.argtypes = [ctypes.c_void_p, ctypes.c_size_t,
                                ctypes.c_void_p, ctypes.POINTER(ctypes.c_size_t)]
    lib.tiny_decode.restype = ctypes.c_int
    lib.tiny_init()

    def c_encode(msg):
        out = ctypes.create_string_buffer(512)
        k = lib.tiny_encode(msg, len(msg), out)
        assert k
        return out.raw[:k]

    def c_decode(frame):
        out = ctypes.create_string_buffer(256)
        n = ctypes.c_size_t(0)
        ok = lib.tiny_decode(frame, len(frame), out, ctypes.byref(n))
        return out.raw[:n.value] if ok else None

    tests = []
    tests.append(b"")
    tests.append(b"a")
    tests.append(bytes(range(256)))
    tests.append(b"\x00" * 256)
    tests.append(b"z" * 256)
    rnd = random.Random(12345)
    for n in (1, 2, 3, 7, 16, 35, 64, 127, 128, 200, 255, 256):
        for _ in range(4):
            tests.append(bytes(rnd.randrange(256) for _ in range(n)))
    for name in ("telemetry.txt", "tele2.txt", "json.txt", "logs.txt",
                 "csv.txt", "text.txt", "english.txt", "source.txt"):
        p = os.path.join("/home/timmy/echo", name)
        with open(p, "rb") as f:
            lines = [ln + b"\n" for ln in f.read().splitlines() if ln and len(ln) <= 255]
        tests.extend(lines[:100])
    with open("/home/timmy/echo/random.bin", "rb") as f:
        data = f.read()
    tests.extend(data[i:i + 128] for i in range(0, 128 * 100, 128))

    fails = []
    stats = {"huff": 0, "raw": 0, "empty": 0}
    for m in tests:
        cf = c_encode(m)
        pf = py_encode(m)
        if cf != pf:
            fails.append(("encoder mismatch", m[:16], cf[:16], pf[:16]))
            continue
        stats[{2: "empty", 1: "huff", 0: "raw"}[cf[0]]] += 1
        if c_decode(cf) != m:
            fails.append(("c decode(c frame)", m[:16]))
        if py_decode(cf) != m:
            fails.append(("py decode(c frame)", m[:16]))
        if c_decode(pf) != m:
            fails.append(("c decode(py frame)", m[:16]))
    # Truncated frames must be rejected by both decoders.
    for fram in (b"", b"\x01", b"\x01\x20\x00", b"\x00\x20ab"):
        if c_decode(fram) is not None:
            fails.append(("c accepted truncated", fram))
        if py_decode(fram) is not None:
            fails.append(("py accepted truncated", fram))

    summary = {"messages_tested": len(tests), "split": stats,
               "failures": len(fails), "fail_examples": [str(f) for f in fails[:10]],
               "checks_per_message": 4}
    with open(os.path.join(HERE, "verify.json"), "w") as f:
        json.dump(summary, f, indent=2)
    print("messages tested: %d" % len(tests))
    print("split: huff=%d raw=%d empty=%d" % (stats["huff"], stats["raw"], stats["empty"]))
    print("failures: %d" % len(fails))
    for f in fails[:10]:
        print("  ", f)
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
