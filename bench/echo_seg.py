#!/usr/bin/env python3
"""Per-block alphabet-rank transform + Echo.

Some structured files consist of short blocks drawn from a small, changing
alphabet. Echo's byte-context models index by absolute byte value, so every
alphabet switch invalidates them. Mapping each block's bytes to dense ranks
0..k-1 first makes the contexts repeat; the alphabet lists are kept as side
information and counted on the wire.

Usage:
  python3 echo_seg.py enc IN OUT [block] [profile]
  python3 echo_seg.py dec IN OUT
"""
import os
import struct
import subprocess
import sys
import tempfile

MAGIC = b"ECH1"
ECHO = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "echo")


def remap(data, block):
    ranks = bytearray()
    side = bytearray()
    for off in range(0, len(data), block):
        chunk = data[off:off + block]
        alpha = sorted(set(chunk))
        rmap = {b: i for i, b in enumerate(alpha)}
        side.append(len(alpha))
        side.extend(alpha)
        ranks.extend(rmap[b] for b in chunk)
    return bytes(ranks), bytes(side)


def unmap(ranks, side, expected, block):
    out = bytearray()
    p = 0
    for off in range(0, expected, block):
        n = side[p]; p += 1
        alpha = side[p:p + n]; p += n
        m = min(block, expected - off)
        out.extend(alpha[r] for r in ranks[off:off + m])
    assert p == len(side), "corrupt side information"
    return bytes(out)


def enc(src, dst, block=96, profile="fast"):
    data = open(src, "rb").read()
    ranks, side = remap(data, block)
    d = tempfile.mkdtemp(prefix="echo_seg_")
    rp, ep = d + "/ranks", d + "/echo"
    open(rp, "wb").write(ranks)
    subprocess.run([ECHO, "enc", rp, ep, profile], check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    payload = open(ep, "rb").read()
    hdr = MAGIC + struct.pack(">III", block, len(side), len(payload))
    open(dst, "wb").write(hdr + side + payload)
    return len(hdr + side + payload)


def dec(src, dst):
    blob = open(src, "rb").read()
    if blob[:4] != MAGIC or len(blob) < 16:
        raise SystemExit("bad echo_seg file")
    block, slen, plen = struct.unpack(">III", blob[4:16])
    side = blob[16:16 + slen]
    payload = blob[16 + slen:16 + slen + plen]
    if len(side) != slen or len(payload) != plen:
        raise SystemExit("truncated echo_seg file")
    d = tempfile.mkdtemp(prefix="echo_seg_")
    ep, rp = d + "/echo", d + "/ranks"
    open(ep, "wb").write(payload)
    subprocess.run([ECHO, "dec", ep, rp], check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    ranks = open(rp, "rb").read()
    # original length = number of ranks (one rank per byte)
    out = unmap(ranks, side, len(ranks), block)
    open(dst, "wb").write(out)


if __name__ == "__main__":
    if len(sys.argv) < 4 or sys.argv[1] not in ("enc", "dec"):
        print(__doc__)
        raise SystemExit(1)
    if sys.argv[1] == "enc":
        b = int(sys.argv[4]) if len(sys.argv) > 4 else 96
        p = sys.argv[5] if len(sys.argv) > 5 else "fast"
        n = enc(sys.argv[2], sys.argv[3], b, p)
        print(f"seg: {os.path.getsize(sys.argv[2])} -> {n} bytes")
    else:
        dec(sys.argv[2], sys.argv[3])
