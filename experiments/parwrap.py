#!/usr/bin/env python3
"""Parallel multi-process container: split into blocks, code each with an
independent Echo profile, concatenate. Both encode and decode run blocks in
parallel. Metadata (block count + per-block lengths) is counted on the wire.

Usage:
  python3 parwrap.py enc IN OUT [profile] [blocks]
  python3 parwrap.py dec IN OUT
"""
import multiprocessing as mp
import os
import struct
import subprocess
import sys
import tempfile

MAGIC = b"PRL1"
ECHO = os.path.join(os.path.dirname(os.path.abspath(__file__)), "echo")


def enc_block(args):
    idx, data, prof, d = args
    ip, op = d + f"/in{idx}", d + f"/out{idx}"
    with open(ip, "wb") as f:
        f.write(data)
    subprocess.run([ECHO, "enc", ip, op, prof], check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    out = open(op, "rb").read()
    return out


def enc(src, dst, profile="byte", blocks=4):
    data = open(src, "rb").read()
    n = min(blocks, max(1, len(data) // 64))
    size = (len(data) + n - 1) // n
    parts = [data[i:i + size] for i in range(0, len(data), size)]
    d = tempfile.mkdtemp(prefix="parwrap_")
    with mp.Pool(n) as pool:
        coded = pool.map(enc_block, [(i, p, profile, d) for i, p in enumerate(parts)])
    hdr = MAGIC + struct.pack(">II", n, len(data))
    for c in coded:
        hdr += struct.pack(">I", len(c))
    with open(dst, "wb") as f:
        f.write(hdr)
        for c in coded:
            f.write(c)
    return len(hdr) + sum(len(c) for c in coded)


def dec_block(args):
    idx, payload, d = args
    ip, op = d + f"/in{idx}", d + f"/out{idx}"
    with open(ip, "wb") as f:
        f.write(payload)
    subprocess.run([ECHO, "dec", ip, op], check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return open(op, "rb").read()


def dec(src, dst):
    blob = open(src, "rb").read()
    if blob[:4] != MAGIC or len(blob) < 12:
        raise SystemExit("bad parwrap file")
    n, rawlen = struct.unpack(">II", blob[4:12])
    lens = struct.unpack(">" + "I" * n, blob[12:12 + 4 * n])
    p = 12 + 4 * n
    parts = []
    for ln in lens:
        parts.append(blob[p:p + ln])
        p += ln
    if len(parts) != n or p != len(blob):
        raise SystemExit("truncated parwrap file")
    d = tempfile.mkdtemp(prefix="parwrap_")
    with mp.Pool(n) as pool:
        out = pool.map(dec_block, [(i, part, d) for i, part in enumerate(parts)])
    data = b"".join(out)[:rawlen]
    open(dst, "wb").write(data)


if __name__ == "__main__":
    if len(sys.argv) < 4 or sys.argv[1] not in ("enc", "dec"):
        print(__doc__)
        raise SystemExit(1)
    if sys.argv[1] == "enc":
        prof = sys.argv[4] if len(sys.argv) > 4 else "byte"
        nb = int(sys.argv[5]) if len(sys.argv) > 5 else 4
        n = enc(sys.argv[2], sys.argv[3], prof, nb)
        print(f"parwrap: {os.path.getsize(sys.argv[2])} -> {n} bytes")
    else:
        dec(sys.argv[2], sys.argv[3])
