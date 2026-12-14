#!/usr/bin/env python3
"""Systematic XOR FEC wrapper for complete framed messages.

This is an experimental framing layer (not part of core Echo): every group of
K data frames gets one parity frame = XOR of the data frames, padded with zero
bytes to the longest frame in the group.  A group with exactly one missing data
frame and a received parity frame can be repaired without waiting for a SYNC.

Container format used by loss_tool: [u8 type][u32 len][bytes].
Parity payload: u32 seq_count, u16 max_len, u32 seq[], u16 len[], xor bytes.
"""
import struct


def parse_container(data):
    entries = []
    pos = 4  # CT_MAGIC
    n = struct.unpack_from(">I", data, pos)[0]
    pos += 4
    while pos + 5 <= len(data):
        t = chr(data[pos])
        ln = struct.unpack_from(">I", data, pos + 1)[0]
        pos += 5
        entries.append((t, data[pos:pos + ln]))
        pos += ln
    assert len(entries) == n, (len(entries), n)
    return entries


def write_container(entries, path):
    with open(path, "wb") as f:
        f.write(struct.pack(">II", 0x4C4F5353, len(entries)))
        for t, b in entries:
            f.write(t.encode() + struct.pack(">I", len(b)) + b)


def frame_seq(frame, mode):
    if mode == "robust":
        return (frame[2] << 8) | frame[3]
    if mode in ("session", "sessioncrc"):
        return int.from_bytes(frame[2:6], "big")
    if mode == "zstd":
        return int.from_bytes(frame[1:5], "big")
    raise ValueError(mode)


def varint(buf, pos):
    v = 0
    shift = 0
    while True:
        x = buf[pos]
        pos += 1
        v |= (x & 0x7F) << shift
        if not x & 0x80:
            return v, pos
        shift += 7


def echo_frame_parts(frame, mode):
    """Return (seq, flags, payload_off, trailer_len, plain_len, clen)."""
    if mode == "robust":
        off = 4
        seq = (frame[2] << 8) | frame[3]
    else:
        off = 10
        seq = int.from_bytes(frame[2:6], "big")
    flags = frame[1] & 0x0F
    plen, off = varint(frame, off)
    clen, off = varint(frame, off)
    trailer = (4 if flags & 0x02 else 0) + (8 if flags & 0x08 else 0)
    return seq, flags, off, trailer, plen, clen


def add_parity(entries, mode, group):
    """Insert parity frames every `group` data frames; returns parity byte count."""
    out = []
    dframes = [b for t, b in entries if t == "D"]
    total = 0
    for gstart in range(0, len(dframes), group):
        grp = dframes[gstart:gstart + group]
        out.extend(("D", b) for b in grp)
        seqs = [frame_seq(b, mode) for b in grp]
        lens = [len(b) for b in grp]
        mx = max(lens)
        xor = bytearray(mx)
        for b in grp:
            for i, x in enumerate(b):
                xor[i] ^= x
        par = struct.pack(">IH", len(grp), mx)
        par += b"".join(struct.pack(">I", s) for s in seqs)
        par += b"".join(struct.pack(">H", n) for n in lens)
        par += bytes(xor)
        out.append(("P", par))
        total += len(par)
    return out, total


def repair(entries, mode):
    """Repair groups with exactly one missing data frame. Returns (entries, n)."""
    parity = [b for t, b in entries if t == "P"]
    data = [(t, b) for t, b in entries if t == "D"]
    present = {}
    for _, b in data:
        present[frame_seq(b, mode)] = b
    recovered = 0
    for par in parity:
        np = struct.unpack_from(">I", par, 0)[0]
        mx = struct.unpack_from(">H", par, 4)[0]
        seqs = list(struct.unpack_from(">" + "I" * np, par, 6))
        lens = list(struct.unpack_from(">" + "H" * np, par, 6 + 4 * np))
        xor = bytearray(par[6 + 4 * np + 2 * np:6 + 4 * np + 2 * np + mx])
        missing = [s for s in seqs if s not in present]
        if len(missing) != 1:
            continue
        s = missing[0]
        for os in seqs:
            if os == s:
                continue
            b = present[os]
            for i, x in enumerate(b):
                xor[i] ^= x
        idx = seqs.index(s)
        if len(xor) < lens[idx]:
            continue
        present[s] = bytes(xor[:lens[idx]])
        recovered += 1
    # Emit data frames in seq order so a stateful decoder sees the recovered
    # frame exactly where the original was, including any reordering repair.
    ordered = []
    seen = set()
    for par in parity:
        np = struct.unpack_from(">I", par, 0)[0]
        for s in struct.unpack_from(">" + "I" * np, par, 6):
            if s not in seen and s in present:
                ordered.append(("D", present[s]))
                seen.add(s)
    for _, b in data:
        s = frame_seq(b, mode)
        if s not in seen:
            ordered.append(("D", b))
            seen.add(s)
    return ordered, recovered
