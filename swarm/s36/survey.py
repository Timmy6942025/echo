#!/usr/bin/env python3
"""Agent 36 — survey lossless transforms feeding the Echo lz/byte CLI.

For every transform we:
  1. encode original -> (T, metadata)
  2. write T to a temp file, compress with ./echo enc <T> <out> <mode>
  3. record compressed size (includes Echo's 8-byte header) + len(metadata)
  4. decode with ./echo dec, inverse-transform, assert byte-exact equality

Modes surveyed: lz and byte (the two CLI coders named in the task).
Corpus focus: the three WORST corpora (source.txt, text.txt, binary.bin),
plus csv.txt (column-major) and a couple of others for context.
"""
import os, subprocess, sys, struct, json

ECHO = "/home/timmy/echo/echo"
SRC = "/home/timmy/echo"
WORK = "/home/timmy/echo/swarm/s36"
TMP = os.path.join(WORK, "_tmp")
os.makedirs(TMP, exist_ok=True)

# ---------------------------------------------------------------- transforms

def t_delta(data):
    out = bytearray(len(data)); prev = 0
    for i, b in enumerate(data):
        out[i] = (b - prev) & 0xFF; prev = b
    return bytes(out), b""

def i_delta(t, m):
    out = bytearray(len(t)); prev = 0
    for i, v in enumerate(t):
        prev = (prev + v) & 0xFF; out[i] = prev
    return bytes(out)

def t_xordelta(data):
    out = bytearray(len(data)); prev = 0
    for i, b in enumerate(data):
        out[i] = b ^ prev; prev = b
    return bytes(out), b""

def i_xordelta(t, m):
    out = bytearray(len(t)); prev = 0
    for i, v in enumerate(t):
        prev ^= v; out[i] = prev
    return bytes(out)

def t_plane(k):
    def enc(data):
        n = len(data); out = bytearray(n); idx = 0
        for p in range(k):
            for i in range(p, n, k):
                out[idx] = data[i]; idx += 1
        return bytes(out), bytes([k])
    return enc

def i_plane(t, m):
    k = m[0]; n = len(t); out = bytearray(n); idx = 0
    for p in range(k):
        for i in range(p, n, k):
            out[i] = t[idx]; idx += 1
    return bytes(out)

def t_bitplane(data):
    n = len(data); out = bytearray()
    for bit in range(7, -1, -1):
        acc = 0; cnt = 0
        for b in data:
            acc = (acc << 1) | ((b >> bit) & 1); cnt += 1
            if cnt == 8:
                out.append(acc); acc = 0; cnt = 0
        if cnt: out.append(acc << (8 - cnt))
    return bytes(out), struct.pack(">I", n)

def i_bitplane(t, m):
    n = struct.unpack(">I", m)[0]
    plane_bytes = (n + 7) // 8          # each plane is byte-aligned
    out = bytearray(n)
    for p, bit in enumerate(range(7, -1, -1)):
        base = p * plane_bytes * 8
        for i in range(n):
            q = base + i
            b = (t[q >> 3] >> (7 - (q & 7))) & 1
            out[i] |= b << bit
    return bytes(out)

def t_csv_colmajor(data):
    """Transpose a uniform numeric CSV: rows by '\n', fields by ','.
    Metadata = rows, cols, delim. Output = for each column, its fields joined
    by '\n', columns separated by '\x00' (CSV numeric data never contains NUL).
    """
    delim = b","
    lines = data.split(b"\n")
    # drop trailing empty line
    if lines and lines[-1] == b"": lines = lines[:-1]
    nrows = len(lines)
    fields = [ln.split(delim) for ln in lines]
    ncols = len(fields[0])
    if any(len(f) != ncols for f in fields):
        return None, None  # not uniform
    cols = [ [fields[r][c] for r in range(nrows)] for c in range(ncols) ]
    out = bytearray(); marker = b"\x00"
    for col in cols:
        out += delim.join(col) + marker
    trailing = 1 if data.endswith(b"\n") else 0
    meta = struct.pack(">IIII", nrows, ncols, delim[0], trailing)
    return bytes(out), meta

def i_csv_colmajor(t, m):
    nrows, ncols, d, trailing = struct.unpack(">IIII", m); delim = bytes([d])
    marker = b"\x00"
    raw = t.split(marker)
    assert len(raw) == ncols + 1 and raw[-1] == b"", (len(raw), raw[-1][:10])
    cols = [c.split(delim) for c in raw[:ncols]]
    lines = [ delim.join(cols[c][r] for c in range(ncols)) for r in range(nrows) ]
    res = b"\n".join(lines)
    if trailing: res += b"\n"
    return res

SHT_NOBITS = 8

def _parse_elf(data):
    """Return (ranges, kind) where ranges is a list of dicts with off,size,type,name.
    Uses section headers when present, else program headers (truncated ELF)."""
    if data[:4] != b"\x7fELF" or data[4] != 2: return None, None
    shoff = struct.unpack_from("<Q", data, 0x28)[0]
    shentsize = struct.unpack_from("<H", data, 0x3A)[0]
    shnum = struct.unpack_from("<H", data, 0x3C)[0]
    shstrndx = struct.unpack_from("<H", data, 0x3E)[0]
    if shoff and shnum and shentsize >= 64 and shoff + shnum * shentsize <= len(data):
        shs = []
        for i in range(shnum):
            o = shoff + i * shentsize
            name, typ = struct.unpack_from("<II", data, o)
            off, size = struct.unpack_from("<QQ", data, o + 24)
            shs.append({"off": off, "size": size, "type": typ, "name": name})
        stroff = shs[shstrndx]["off"]; strsize = shs[shstrndx]["size"]
        strtab = data[stroff:stroff + strsize]
        rng = []
        for s in shs:
            if s["type"] == SHT_NOBITS or s["size"] <= 0: continue
            if s["off"] <= 0 or s["off"] + s["size"] > len(data): continue
            end = strtab.find(b"\x00", s["name"])
            s["sname"] = strtab[s["name"]:end].decode("latin1") if end >= 0 else ""
            rng.append(s)
        return rng, "section"
    # fallback: program headers
    phoff = struct.unpack_from("<Q", data, 0x20)[0]
    phentsize = struct.unpack_from("<H", data, 0x36)[0]
    phnum = struct.unpack_from("<H", data, 0x38)[0]
    if not phoff or not phnum or phentsize < 56: return None, None
    rng = []
    for i in range(phnum):
        o = phoff + i * phentsize
        if o + 56 > len(data): break
        typ, flags = struct.unpack_from("<II", data, o)
        off, vaddr, paddr, filesz, memsz, align = struct.unpack_from("<QQQQQQ", data, o + 8)
        if filesz <= 0 or off <= 0 or off + filesz > len(data): continue
        rng.append({"off": off, "size": filesz, "type": typ, "sname": "ph%d" % typ})
    return (rng if rng else None), "segment"

def t_elf_reorder(data, order_key="type"):
    rng, kind = _parse_elf(data)
    if not rng: return None, None
    content = rng
    covered = set()
    for s in content:
        covered.update(range(s["off"], s["off"] + s["size"]))
    structural = bytes(b for i, b in enumerate(data) if i not in covered)
    # order: group by type then name (heuristic: homogeneous content adjacent)
    if order_key == "type":
        ordered = sorted(content, key=lambda s: (s["type"], s["sname"]))
    elif order_key == "name":
        ordered = sorted(content, key=lambda s: s["sname"])
    else:
        ordered = content
    out = bytearray()
    ranges = []
    for s in ordered:
        ranges.append((s["off"], s["size"]))
        out += data[s["off"]:s["off"] + s["size"]]
    out += structural
    # metadata: count, then (off:u32, size:u32) per section in NEW order
    meta = bytearray(struct.pack(">H", len(ranges)))
    for off, size in ranges:
        meta += struct.pack(">II", off, size)
    return bytes(out), bytes(meta)

def i_elf_reorder(t, m):
    cnt = struct.unpack_from(">H", m, 0)[0]
    ranges = [struct.unpack_from(">II", m, 2 + 8 * i) for i in range(cnt)]
    total_size = sum(sz for _, sz in ranges)
    struct_bytes = t[total_size:]
    covered = set()
    for off, size in ranges: covered.update(range(off, off + size))
    n_struct = len(t) - total_size
    N = len(covered) + n_struct          # original length
    out = bytearray(N); pos = 0
    for off, size in ranges:
        out[off:off + size] = t[pos:pos + size]; pos += size
    cur = 0
    for i in range(N):
        if i not in covered:
            out[i] = struct_bytes[cur]; cur += 1
    assert cur == n_struct
    return bytes(out)

# ---------------------------------------------------------------- harness

TRANSFORMS = [
    ("identity",       lambda d: (d, b""),                    lambda t, m: t),
    ("delta",          t_delta,                                i_delta),
    ("xordelta",       t_xordelta,                             i_xordelta),
    ("plane2",         t_plane(2),                             i_plane),
    ("plane4",         t_plane(4),                             i_plane),
    ("plane8",         t_plane(8),                             i_plane),
    ("bitplane",       t_bitplane,                             i_bitplane),
    ("csv_colmajor",   t_csv_colmajor,                         i_csv_colmajor),
    ("elf_type",       lambda d: t_elf_reorder(d, "type"),     i_elf_reorder),
    ("elf_name",       lambda d: t_elf_reorder(d, "name"),     i_elf_reorder),
]

def enc_dec(data, mode, tag):
    tf = os.path.join(TMP, tag + ".bin")
    cf = os.path.join(TMP, tag + ".echo")
    rf = os.path.join(TMP, tag + ".restored")
    with open(tf, "wb") as f: f.write(data)
    p = subprocess.run([ECHO, "enc", tf, cf, mode], stdout=subprocess.DEVNULL,
                       stderr=subprocess.PIPE)
    if p.returncode != 0:
        raise RuntimeError("enc failed: " + p.stderr.decode())
    csize = os.path.getsize(cf)
    p = subprocess.run([ECHO, "dec", cf, rf], stdout=subprocess.DEVNULL,
                       stderr=subprocess.PIPE)
    if p.returncode != 0:
        raise RuntimeError("dec failed: " + p.stderr.decode())
    with open(rf, "rb") as f: restored = f.read()
    assert restored == data, "echo echo-level round trip failed"
    return csize

def run():
    corpora = [
        ("source.txt", "source.txt"),
        ("text.txt",   "text.txt"),
        ("binary.bin", "binary.bin"),
        ("csv.txt",    "csv.txt"),
        ("english.txt","english.txt"),
        ("logs.txt",   "logs.txt"),
        ("json.txt",   "json.txt"),
    ]
    results = {}
    for label, fn in corpora:
        path = os.path.join(SRC, fn)
        if not os.path.exists(path): continue
        with open(path, "rb") as f: data = f.read()
        results[label] = {"orig": len(data), "modes": {}}
        for mode in ("lz", "byte"):
            rows = []
            for tname, enc, dec in TRANSFORMS:
                T, meta = enc(data)
                if T is None:
                    continue
                tag = "%s_%s_%s" % (label, mode, tname)
                csize = enc_dec(T, mode, tag)
                back = dec(T, meta)
                ok = (back == data)
                if not ok:
                    print("ROUND TRIP FAIL: %s %s %s" % (label, mode, tname), file=sys.stderr)
                rows.append({"transform": tname, "echo_size": csize,
                             "meta": len(meta), "total": csize + len(meta),
                             "ok": ok})
            results[label]["modes"][mode] = rows
    with open(os.path.join(WORK, "survey_results.json"), "w") as f:
        json.dump(results, f, indent=2)
    # print compact table
    for label, r in results.items():
        print("\n=== %s (orig %d) ===" % (label, r["orig"]))
        for mode in ("lz", "byte"):
            print(" mode %s:" % mode)
            base = next(x["total"] for x in r["modes"][mode] if x["transform"] == "identity")
            for x in sorted(r["modes"][mode], key=lambda z: z["total"]):
                delta = x["total"] - base
                pct = 100.0 * delta / base
                print("   %-14s total=%7d (echo=%7d meta=%3d)  %+7d (%+.2f%%) %s" %
                      (x["transform"], x["total"], x["echo_size"], x["meta"],
                       delta, pct, "OK" if x["ok"] else "FAIL"))
    return results

if __name__ == "__main__":
    run()
