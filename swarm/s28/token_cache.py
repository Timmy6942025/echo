#!/usr/bin/env python3
"""token_cache.py -- a shared token-dictionary pre-compression layer.

A tiny dictionary of byte substrings that repeat *across blocks* is mined once
from the input.  Each block is then rewritten to a compact token stream and
compressed independently with zstd -1.  The dictionary itself is shipped on
the wire and is always included in the reported byte count.

Token-stream format (byte aligned):
    0 .. 127   token: dictionary entry id
    128 .. 254 literal run of (byte - 127) bytes, followed by those bytes
    255        literal run: varint length, then that many bytes

Container format (little endian):
    "TKC1" magic, u8 version, u16 flags, u32 original length,
    u16 token count, u16 dict pattern bytes, u32 block size, u32 block count,
    [token count] {u8 len, pattern bytes},
    [block count] {u32 zstd frame length, zstd frame}
"""

import collections
import re
import struct

import numpy as np
import zstandard as zstd

MAGIC = b"TKC1"
VERSION = 1
TOKEN_LIMIT = 64           # default maximum dictionary entries
LONG = 255                 # 255 + varint for long literal runs
# Token ids are 0..N-1 where N is the dictionary size stored in the header.
# Control bytes N..254 encode short literal runs of 1..(255-N) bytes.
HEADER = struct.Struct("<4sBHIHHII")


# ---------------------------------------------------------------------------
# varints
# ---------------------------------------------------------------------------
def put_varint(out, value):
    while value >= 0x80:
        out.append((value & 0x7F) | 0x80)
        value >>= 7
    out.append(value)


def get_varint(buf, pos):
    shift = 0
    val = 0
    while True:
        if pos >= len(buf) or shift > 63:
            raise ValueError("malformed varint")
        b = buf[pos]
        pos += 1
        val |= (b & 0x7F) << shift
        if not b & 0x80:
            return val, pos
        shift += 7


# ---------------------------------------------------------------------------
# substring extension helpers
# ---------------------------------------------------------------------------
def lcp_right(data, a, b, limit):
    hi = min(limit, len(data) - a, len(data) - b)
    lo = 0
    while lo < hi:
        mid = (lo + hi + 1) // 2
        if data[a:a + mid] == data[b:b + mid]:
            lo = mid
        else:
            hi = mid - 1
    return lo


def lcp_left(data, a, b, limit):
    hi = min(limit, a, b)
    lo = 0
    while lo < hi:
        mid = (lo + hi + 1) // 2
        if data[a - mid:a] == data[b - mid:b]:
            lo = mid
        else:
            hi = mid - 1
    return lo


# ---------------------------------------------------------------------------
# dictionary mining
# ---------------------------------------------------------------------------
def mine_dictionary(data, block_size=4096, dict_budget=4096,
                    max_entries=TOKEN_LIMIT, min_len=16, max_len=256, kgram=8):
    """Return (patterns, stats): repeated byte substrings shared by blocks.

    Vectorised polynomial hashing finds duplicate k-grams; each distinct hash
    group is extended to a maximal repeated substring, scored by estimated
    savings, and greedily selected under the on-wire dictionary byte budget.
    """
    n = len(data)
    stats = {"kgram_count": 0, "candidates": 0, "dict_pattern_bytes": 0,
             "dict_wire_bytes": HEADER.size}
    if n < 2 * max(min_len, kgram):
        return [], stats

    a = np.frombuffer(data, dtype=np.uint8)
    width = n - kgram + 1
    h = np.zeros(width, dtype=np.uint64)
    for j in range(kgram):
        h = h * np.uint64(257) + a[j:j + width].astype(np.uint64)

    order = np.argsort(h, kind="stable")
    hs = h[order]
    starts = np.concatenate(([0], np.flatnonzero(hs[1:] != hs[:-1]) + 1))
    ends = np.concatenate((starts[1:], [hs.size]))
    counts = ends - starts
    stats["kgram_count"] = int((counts > 1).sum())

    groups = np.flatnonzero(counts >= 2)
    if groups.size == 0:
        return [], stats
    groups = groups[np.argsort(-counts[groups], kind="stable")[:3000]]

    rough = []
    for gi in groups:
        s, e = int(starts[gi]), int(ends[gi])
        pos = [int(p) for p in order[s:min(e, s + 32)]]
        kg = data[pos[0]:pos[0] + kgram]
        pos = [p for p in pos if data[p:p + kgram] == kg]
        if len(pos) < 2:
            continue
        blocks = {p // block_size for p in pos}
        if len(blocks) < 2:
            continue
        p0, p1 = pos[0], pos[-1]
        if p0 > p1:
            p0, p1 = p1, p0
        left = lcp_left(data, p0, p1, min(24, max_len // 2))
        right = lcp_right(data, p0, p1, max_len)
        pat = data[p0 - left:p0 + right]
        if len(pat) > max_len:
            pat = pat[:max_len]
        if len(pat) > 255:  # u8 length prefix in the container
            pat = pat[:255]
        if len(pat) < min_len:
            continue
        rough.append(((len(pat) + 1) * (int(counts[gi]) - 1), pat))

    stats["candidates"] = len(rough)
    if not rough:
        return [], stats

    rough.sort(key=lambda x: (-x[0], x[1]))
    del rough[600:]

    scored = []
    for _, pat in rough:
        occ = data.count(pat)
        if occ >= 2:
            scored.append(((len(pat) + 1) * (occ - 1) - (len(pat) + 1), pat))
    scored.sort(key=lambda x: (-x[0], x[1]))

    chosen = []
    used = 0
    for _, pat in scored:
        if len(chosen) >= max_entries:
            break
        cost = len(pat) + 1
        if used + cost > dict_budget:
            continue
        if any(pat in c or c in pat for c in chosen):
            continue
        chosen.append(pat)
        used += cost

    stats["dict_pattern_bytes"] = sum(len(p) for p in chosen)
    stats["dict_wire_bytes"] = HEADER.size + sum(len(p) + 1 for p in chosen)
    return chosen, stats


# ---------------------------------------------------------------------------
# stream codec
# ---------------------------------------------------------------------------
def encode_stream(block, regex, by_id, base):
    out = bytearray()
    if regex is None:
        _emit_literals(out, block, base)
        return bytes(out)
    last = 0
    for m in regex.finditer(block):
        s, e = m.span()
        if s > last:
            _emit_literals(out, block[last:s], base)
        out.append(by_id[m.group()])
        last = e
    if last < len(block):
        _emit_literals(out, block[last:], base)
    return bytes(out)


def _emit_literals(out, lit, base):
    size = len(lit)
    if 1 <= size <= 254 - base:
        out.append(base + size)
    elif size:
        out.append(LONG)
        put_varint(out, size)
    out.extend(lit)


def decode_stream(raw, patterns):
    base = len(patterns)
    out = bytearray()
    i = 0
    n = len(raw)
    while i < n:
        c = raw[i]
        i += 1
        if c < base:
            out.extend(patterns[c])
        elif c < LONG:
            size = c - base
            if i + size > n:
                raise ValueError("literal run overrun")
            out.extend(raw[i:i + size])
            i += size
        else:
            size, i = get_varint(raw, i)
            if i + size > n:
                raise ValueError("literal run overrun")
            out.extend(raw[i:i + size])
            i += size
    return bytes(out)


# ---------------------------------------------------------------------------
# container
# ---------------------------------------------------------------------------
def pack(data, patterns, comps, block_size):
    pat_bytes = b"".join(bytes([len(p)]) + p for p in patterns)
    out = bytearray(HEADER.pack(MAGIC, VERSION, 0, len(data), len(patterns),
                                sum(len(p) for p in patterns),
                                block_size, len(comps)))
    out.extend(pat_bytes)
    for c in comps:
        out.extend(struct.pack("<I", len(c)))
        out.extend(c)
    return bytes(out)


def unpack(blob):
    (magic, ver, flags, orig_len, tok_count, dict_bytes,
     block_size, nblocks) = HEADER.unpack_from(blob, 0)
    if magic != MAGIC or ver != VERSION:
        raise ValueError("bad token-cache container")
    pos = HEADER.size
    patterns = []
    for _ in range(tok_count):
        plen = blob[pos]
        pos += 1
        patterns.append(blob[pos:pos + plen])
        pos += plen
    dict_wire = pos
    comps = []
    for _ in range(nblocks):
        clen = struct.unpack_from("<I", blob, pos)[0]
        pos += 4
        comps.append(blob[pos:pos + clen])
        pos += clen
    return {"original_len": orig_len, "patterns": patterns,
            "dict_pattern_bytes": dict_bytes, "dict_wire_bytes": dict_wire,
            "block_size": block_size, "comps": comps,
            "block_payload": sum(len(c) + 4 for c in comps),
            "total": len(blob)}


# ---------------------------------------------------------------------------
# high level layer
# ---------------------------------------------------------------------------
class Layer:
    def __init__(self, patterns, level=1):
        self.patterns = list(patterns)
        self.level = level
        self._cctx = zstd.ZstdCompressor(level=level)
        self._dctx = zstd.ZstdDecompressor()
        if self.patterns:
            by_id = {p: i for i, p in enumerate(self.patterns)}
            ordered = sorted(self.patterns, key=lambda p: (-len(p), p))
            self._regex = re.compile(b"|".join(re.escape(p) for p in ordered))
            self._by_id = by_id
        else:
            self._regex = None
            self._by_id = {}

    def encode(self, data, block_size=4096):
        blocks = [data[i:i + block_size] for i in range(0, len(data), block_size)]
        base = len(self.patterns)
        comps = [self._cctx.compress(encode_stream(b, self._regex, self._by_id, base))
                 for b in blocks]
        return pack(data, self.patterns, comps, block_size)

    def decode(self, blob):
        info = unpack(blob)
        out = bytearray()
        for comp in info["comps"]:
            out.extend(decode_stream(self._dctx.decompress(comp), info["patterns"]))
        if len(out) != info["original_len"]:
            raise ValueError("decoded length mismatch")
        return bytes(out)


if __name__ == "__main__":
    import sys
    path = sys.argv[1]
    bs = int(sys.argv[2]) if len(sys.argv) > 2 else 4096
    data = open(path, "rb").read()
    pats, st = mine_dictionary(data, block_size=bs)
    layer = Layer(pats)
    blob = layer.encode(data, bs)
    info = unpack(blob)
    print(path, "orig", len(data), "tokens", len(pats), st)
    print("wire", len(blob), "dict_wire", info["dict_wire_bytes"],
          "blocks", info["block_payload"], "roundtrip", layer.decode(blob) == data)
