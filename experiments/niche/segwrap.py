#!/usr/bin/env python3
"""Segments wrapper: per-block alphabet rank remapping + Echo.

The file consists of short blocks whose bytes are drawn from a small,
changing alphabet. Echo's byte-context models index by absolute byte value,
so every alphabet switch invalidates them; zstd's block-level FSE/Huffman
tables adapt to the local alphabet instead. This wrapper first maps each
block to dense ranks 0..k-1 (k = number of distinct bytes in the block),
then lets Echo compress the rank stream. The alphabet lists are kept as
side information and counted on the wire.

This module is importable; `python3 segwrap.py --sweep` measures sizes.
"""
from __future__ import annotations

import struct
import subprocess
from pathlib import Path

import measure as M

MAGIC = b"ECH1"


def remap(data: bytes, block: int):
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


def unmap(ranks: bytes, side: bytes, expected: int, block: int):
    out = bytearray()
    p = 0
    for off in range(0, expected, block):
        n = side[p]; p += 1
        alpha = side[p:p + n]; p += n
        m = min(block, expected - off)
        out.extend(alpha[r] for r in ranks[off:off + m])
    assert p == len(side), (p, len(side))
    return bytes(out)


def wrap_encode(data: bytes, block: int, profile: str, exe=None):
    exe = exe or M.ECHO
    ranks, side = remap(data, block)
    rf = M.WORK / "segwrap_ranks.bin"
    ef = M.WORK / "segwrap_echo.bin"
    rf.write_bytes(ranks)
    subprocess.run([str(exe), "enc", rf, ef, profile], check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    estream = ef.read_bytes()
    # side info is compressed with the same codec as a second stream only if
    # that is smaller; here keep it raw (it is already only ~10% of the file).
    hdr = MAGIC + struct.pack("<HII", block, (len(data) + block - 1) // block,
                              len(estream))
    return hdr + estream + side


def wrap_decode(blob: bytes, out_file: Path, exe=None):
    exe = exe or M.ECHO
    assert blob[:4] == MAGIC
    block, nblocks, elen = struct.unpack("<HII", blob[4:14])
    estream = blob[14:14 + elen]
    side = blob[14 + elen:]
    # recover plaintext length from the echo header (top 3 bits + lanes)
    h = int.from_bytes(estream[:8], "big")
    expected = h & ((1 << 61) - 1)
    ef = M.WORK / "segwrap_dec_in.bin"
    rf = M.WORK / "segwrap_dec_ranks.bin"
    ef.write_bytes(estream)
    subprocess.run([str(exe), "dec", ef, rf], check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    out_file.write_bytes(unmap(rf.read_bytes(), side, expected, block))
    return expected


if __name__ == "__main__":
    import json
    data = (M.SNAPSHOT / "segments.bin").read_bytes()
    results = {}
    print(f"raw={len(data)} B", flush=True)
    for block in [64, 96, 128, 160, 192, 256, 320, 384, 512, 768, 1024, 2048]:
        ranks, side = remap(data, block)
        for profile in ["max", "fast"]:
            rf = M.WORK / f"sw_{block}_{profile}_ranks.bin"
            ef = M.WORK / f"sw_{block}_{profile}_echo.bin"
            rf.write_bytes(ranks)
            subprocess.run([M.ECHO, "enc", rf, ef, profile], check=True,
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            total = 14 + ef.stat().st_size + len(side)
            df = M.WORK / f"sw_{block}_{profile}.dec"
            blob = (MAGIC + struct.pack("<HII", block,
                                       (len(data) + block - 1) // block,
                                       ef.stat().st_size) +
                    ef.read_bytes() + side)
            wrap_decode(blob, df)
            ok = df.read_bytes() == data
            results[f"{block}/{profile}"] = {"total": total, "echo": ef.stat().st_size,
                                             "side": len(side), "rt": ok}
            print(f"block={block:5d} {profile:5s} echo={ef.stat().st_size:7d} "
                  f"side={len(side):7d} total={total:7d} rt={ok}", flush=True)
    (M.ROOT / "work" / "segwrap_sweep.json").write_text(json.dumps(results, indent=2))
