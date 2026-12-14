"""Lossless transforms for Agent 36.

Two prototypes:
  csv_colmajor : transpose a uniform delimiter-separated table column-major
  plane        : byte-plane split (de-interleave bytes by index mod k)

Both expose encode(data) -> (stream, metadata) and decode(stream, metadata) -> data.
Metadata is small and explicit; original length is recovered from the stream
length (plane) or from metadata (csv).
"""
import struct

# ---------------------------------------------------------------- CSV column-major

def csv_encode(data, delim=b","):
    """Return (column-major stream, metadata) or (None, None) if inapplicable."""
    if b"\x00" in data:
        return None, None                      # NUL is the column separator
    lines = data.split(b"\n")
    trailing = 0
    if lines and lines[-1] == b"":
        lines = lines[:-1]
        trailing = 1
    if not lines:
        return None, None
    fields = [ln.split(delim) for ln in lines]
    ncols = len(fields[0])
    if ncols < 2 or any(len(f) != ncols for f in fields):
        return None, None                      # not a uniform table
    out = bytearray()
    for c in range(ncols):
        out += delim.join(f[c] for f in fields)
        out += b"\x00"                         # column boundary
    meta = struct.pack(">IIII", len(fields), ncols, delim[0], trailing)
    return bytes(out), meta

def csv_decode(stream, meta):
    nrows, ncols, d, trailing = struct.unpack(">IIII", meta)
    delim = bytes([d])
    parts = stream.split(b"\x00")
    if len(parts) != ncols + 1 or parts[-1] != b"":
        raise ValueError("bad csv stream")
    cols = [p.split(delim) for p in parts[:ncols]]
    if any(len(c) != nrows for c in cols):
        raise ValueError("bad csv column size")
    res = b"\n".join(delim.join(cols[c][r] for c in range(ncols))
                     for r in range(nrows))
    if trailing:
        res += b"\n"
    return res

# ---------------------------------------------------------------- byte-plane split

def plane_encode(data, k):
    if k < 2 or len(data) == 0:
        return None, None
    n = len(data)
    out = bytearray(n)
    idx = 0
    for p in range(k):
        for i in range(p, n, k):
            out[idx] = data[i]
            idx += 1
    return bytes(out), bytes([k])

def plane_decode(stream, meta):
    k = meta[0]
    n = len(stream)
    out = bytearray(n)
    idx = 0
    for p in range(k):
        for i in range(p, n, k):
            out[i] = stream[idx]
            idx += 1
    return bytes(out)

# ---------------------------------------------------------------- registry

TRANSFORMS = {
    "csv":      (lambda d: csv_encode(d),           csv_decode),
    "plane2":   (lambda d: plane_encode(d, 2),      plane_decode),
    "plane4":   (lambda d: plane_encode(d, 4),      plane_decode),
    "plane8":   (lambda d: plane_encode(d, 8),      plane_decode),
}

# container: b"E36\x01" + tid(1) + metalen(4, BE) + meta + echo-file
MAGIC = b"E36\x01"
TID = {"csv": 0, "plane2": 1, "plane4": 2, "plane8": 3}
TID_NAME = {v: k for k, v in TID.items()}

def pack(tname, meta, echo_file):
    return MAGIC + bytes([TID[tname]]) + struct.pack(">I", len(meta)) + meta + echo_file

def unpack(buf):
    if buf[:4] != MAGIC:
        raise ValueError("not an E36 archive")
    tid = buf[4]
    mlen = struct.unpack(">I", buf[5:9])[0]
    meta = buf[9:9 + mlen]
    echo = buf[9 + mlen:]
    return TID_NAME[tid], meta, echo
