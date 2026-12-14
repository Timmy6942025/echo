#!/usr/bin/env python3
"""Driver: build message corpora, compile the C harness, run every benchmark.

Reads core data files but never writes to the core tree.  All artifacts stay in
/home/timmy/echo/swarm/s44/.  Writes results.json.
"""
import ctypes
import ctypes.util
import json
import os
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
CORE = "/home/timmy/echo"
WORK = os.path.join(HERE, "work")
TEXT = ("telemetry.txt", "tele2.txt", "json.txt", "logs.txt", "csv.txt",
        "text.txt", "english.txt", "source.txt")
CHUNKED = ("binary.bin", "random.bin")
LIMIT = 2000
CHUNK = 128


def messages(name):
    path = os.path.join(CORE, name)
    with open(path, "rb") as f:
        data = f.read()
    if name.endswith(".txt"):
        out = [ln + b"\n" for ln in data.splitlines() if ln and len(ln) <= 255]
    else:
        out = [data[i:i + CHUNK] for i in range(0, len(data), CHUNK)]
    return out[:LIMIT]


def write_msgfile(msgs, path):
    with open(path, "wb") as f:
        for m in msgs:
            f.write(struct.pack("<I", len(m)))
            f.write(m)


def resolve_zstd():
    """Full path to libzstd.so.1 (gcc needs a path, not a bare soname)."""
    out = subprocess.run(["ldconfig", "-p"], capture_output=True, text=True).stdout
    machine = os.uname().machine
    cands = []
    for line in out.splitlines():
        if "libzstd.so.1" in line and "=>" in line:
            p = line.split("=>", 1)[1].strip()
            if machine in p:
                cands.append(p)
    if not cands:
        raise RuntimeError("libzstd.so.1 not found in ldconfig -p")
    return cands[0]


def compile_all():
    zpath = resolve_zstd()
    cmds = [
        ["gcc", "-O2", "-o", os.path.join(HERE, "tinybench"),
         os.path.join(HERE, "tiny.c"), os.path.join(HERE, "bench.c"), zpath],
        ["gcc", "-O2", "-fPIC", "-shared", "-o", os.path.join(HERE, "libtiny.so"),
         os.path.join(HERE, "tiny.c")],
    ]
    for c in cmds:
        subprocess.run(c, check=True, cwd=HERE)
    return zpath


def zstd_lib_sizes(zpath, msgs):
    lib = ctypes.CDLL(zpath)
    lib.ZSTD_compressBound.argtypes = [ctypes.c_size_t]
    lib.ZSTD_compressBound.restype = ctypes.c_size_t
    lib.ZSTD_compress.argtypes = [ctypes.c_void_p, ctypes.c_size_t,
                                  ctypes.c_void_p, ctypes.c_size_t, ctypes.c_int]
    lib.ZSTD_compress.restype = ctypes.c_size_t
    lib.ZSTD_isError.argtypes = [ctypes.c_size_t]
    lib.ZSTD_isError.restype = ctypes.c_uint
    out = []
    for m in msgs:
        cap = lib.ZSTD_compressBound(len(m))
        buf = ctypes.create_string_buffer(cap)
        n = lib.ZSTD_compress(buf, cap, m, len(m), 1)
        assert not lib.ZSTD_isError(n)
        out.append(n)
    return out


def zstd_cli_sizes(msgs):
    d = os.path.join(WORK, "zcheck")
    os.makedirs(d, exist_ok=True)
    out = []
    for i, m in enumerate(msgs):
        src = os.path.join(d, "m")
        dst = os.path.join(d, "z")
        with open(src, "wb") as f:
            f.write(m)
        subprocess.run(["zstd", "-q", "-1", "-f", "-o", dst, src], check=True)
        out.append(os.path.getsize(dst))
    return out


def main():
    os.makedirs(WORK, exist_ok=True)
    zpath = compile_all()
    results = []
    check = []
    for name in TEXT + CHUNKED:
        msgs = messages(name)
        mf = os.path.join(WORK, name + ".msg")
        write_msgfile(msgs, mf)
        p = subprocess.run([os.path.join(HERE, "tinybench"), mf],
                           capture_output=True, text=True, check=True)
        row = json.loads(p.stdout.strip().splitlines()[-1])
        assert row["rt_tiny"] == 1 and row["rt_zstd"] == 1, row
        results.append(row)
        print("%-16s n=%5d raw=%8d tiny=%8d zstd=%8d  tiny/zstd=%.3f" %
              (name, row["nmsgs"], row["raw_bytes"], row["tiny_bytes"],
               row["zstd_bytes"], row["tiny_bytes"] / row["zstd_bytes"]),
              flush=True)
        # Verify that in-process libzstd framing == the zstd -1 CLI, byte for byte.
        sample = msgs[:50]
        a = zstd_lib_sizes(zpath, sample)
        b = zstd_cli_sizes(sample)
        check.append({"name": name, "sample": len(sample),
                      "lib_sizes_equal_cli": a == b,
                      "lib_sum": sum(a), "cli_sum": sum(b)})
    meta = {
        "zstd_lib": zpath,
        "zstd_cli_version": subprocess.run(["zstd", "--version"],
                                           capture_output=True, text=True).stdout.strip(),
        "gcc": subprocess.run(["gcc", "--version"], capture_output=True,
                              text=True).stdout.splitlines()[0],
        "toolchain": os.uname().machine,
    }
    with open(os.path.join(HERE, "results.json"), "w") as f:
        json.dump({"meta": meta, "rows": results, "cli_check": check}, f, indent=2)
    print("\nwrote results.json")
    return 0


if __name__ == "__main__":
    sys.exit(main())
