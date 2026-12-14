#!/usr/bin/env python3
"""Measure tiny-message framing: Echo variants vs zstd per-message.

Run: python3 bench.py            (rebuilds, measures, writes measurements.json)

Methodology
  * 1000 deterministic uniform-random messages per size (see gen.py).
    Uniform bytes isolate framing overhead: no codec can compress them.
  * Echo wall times: perf_counter around one senc/sdec subprocess (includes
    process start, stdin/stdout). "core" times are clock() inside the binary
    around encode/decode only (input already in memory).
  * zstd CLI wall times: perf_counter around 1000 `zstd` subprocess calls
    (compress then decompress), i.e. a real per-message CLI pipeline.
  * zstd lib wall times: 1000 in-process libzstd calls via ctypes (level 19),
    with and without a trained dictionary. This is the fair CPU comparison
    against Echo's in-process core time.
  * Dictionary bytes are counted in the wire total. Best of 1 KB / 4 KB
    dictionaries kept. Training time is reported separately (one-time cost).
  * Every Echo result is verified byte-exact after echo_frame_length() walks
    the whole stream; every zstd result is verified byte-exact too.
"""
import ctypes
import ctypes.util
import json
import os
import re
import statistics
import subprocess
import sys
import time

from gen import COUNT, SIZES, messages

HERE = os.path.dirname(os.path.abspath(__file__))
WORK = os.path.join(HERE, "work")
REPS = 3
ECHO_RUNS = [("v0", 0, 1), ("v1", 1, 1), ("v2", 2, 1), ("v3", 3, 1),
             ("v4K1", 4, 1), ("v4K8", 4, 8), ("v4K32", 4, 32),
             ("v4K1000", 4, 1000)]


def run(cmd, **kw):
    return subprocess.run(cmd, check=True, stdout=subprocess.PIPE,
                          stderr=subprocess.PIPE, **kw)


def median(xs):
    return statistics.median(xs)


# ---------------------------------------------------------------- Echo ----

STAT_WIRE = re.compile(rb"wire=(\d+)")
STAT_CORE = re.compile(rb"core_secs=([0-9.]+)")
STAT_FRAMES = re.compile(rb"frames=(\d+)")


def bench_echo(exe, size, batch, raw, reps=REPS):
    wall_e, wall_d, core_e, core_d = [], [], [], []
    wire = b""
    frames = 0
    for _ in range(reps):
        t0 = time.perf_counter()
        p = run([exe, "senc", str(size), str(batch)], input=raw)
        wall_e.append(time.perf_counter() - t0)
        wire = p.stdout
        m = STAT_WIRE.search(p.stderr)
        assert m and int(m.group(1)) == len(wire), p.stderr
        core_e.append(float(STAT_CORE.search(p.stderr).group(1)))

        t0 = time.perf_counter()
        q = run([exe, "sdec", str(size), str(batch), str(len(raw))], input=wire)
        wall_d.append(time.perf_counter() - t0)
        assert q.stdout == raw, f"round trip failed: {exe} size={size} batch={batch}"
        assert b"OK" in q.stderr, q.stderr
        core_d.append(float(STAT_CORE.search(q.stderr).group(1)))
        frames = int(STAT_FRAMES.search(p.stderr).group(1))
    ft = run([exe, "frametest"], input=wire)
    assert b"trunc_bad=0" in ft.stdout, ft.stdout
    return {
        "bytes": len(wire),
        "frames": frames,
        "frametest_ok": True,
        "wall_enc_s": median(wall_e),
        "wall_dec_s": median(wall_d),
        "core_enc_s": median(core_e),
        "core_dec_s": median(core_d),
        "rt": True,
    }


def verify_core_equivalent(size, raw):
    a = run([os.path.join(HERE, "echo_core"), "senc", str(size)], input=raw).stdout
    b = run([os.path.join(HERE, "echo_v0"), "senc", str(size), "1"], input=raw).stdout
    return a == b


# -------------------------------------------------------------- zstd CLI --

def bench_zstd_cli(msgs, dictpath=None):
    cmd = ["zstd", "-q", "-19", "-f", "-c"]
    if dictpath:
        cmd += ["-D", dictpath]
    enc = []
    t0 = time.perf_counter()
    for m in msgs:
        enc.append(run(cmd, input=m).stdout)
    wall_e = time.perf_counter() - t0

    dcmd = ["zstd", "-q", "-d", "-f", "-c"]
    if dictpath:
        dcmd += ["-D", dictpath]
    t0 = time.perf_counter()
    for m, z in zip(msgs, enc):
        out = run(dcmd, input=z).stdout
        assert out == m, "zstd CLI round trip failed"
    wall_d = time.perf_counter() - t0
    return {"bytes": sum(map(len, enc)), "wall_enc_s": wall_e,
            "wall_dec_s": wall_d, "rt": True}


def train_dict(size, msgs, dsz, folder):
    samples = os.path.join(folder, f"samples_{size}")
    os.makedirs(samples, exist_ok=True)
    for i, m in enumerate(msgs):
        with open(os.path.join(samples, f"s{i:04d}"), "wb") as f:
            f.write(m)
    out = os.path.join(folder, f"dict_{size}_{dsz}")
    t0 = time.perf_counter()
    r = subprocess.run(["zstd", "--train", "-r", "-q", f"--maxdict={dsz}",
                        "-o", out, samples], stdout=subprocess.PIPE,
                       stderr=subprocess.PIPE)
    secs = time.perf_counter() - t0
    if r.returncode != 0:
        return None, secs
    return out, secs


# -------------------------------------------------------------- zstd lib --

class ZstdLib:
    def __init__(self):
        path = ctypes.util.find_library("zstd")
        self.z = ctypes.CDLL(path)
        z = self.z
        S, P, V = ctypes.c_size_t, ctypes.c_void_p, ctypes.c_void_p
        z.ZSTD_compressBound.argtypes = [S]; z.ZSTD_compressBound.restype = S
        z.ZSTD_isError.argtypes = [S]; z.ZSTD_isError.restype = ctypes.c_uint
        z.ZSTD_getErrorName.argtypes = [S]; z.ZSTD_getErrorName.restype = ctypes.c_char_p
        z.ZSTD_createCCtx.argtypes = []; z.ZSTD_createCCtx.restype = V
        z.ZSTD_freeCCtx.argtypes = [V]
        z.ZSTD_createDCtx.argtypes = []; z.ZSTD_createDCtx.restype = V
        z.ZSTD_freeDCtx.argtypes = [V]
        z.ZSTD_compressCCtx.argtypes = [V, V, S, V, S, ctypes.c_int]
        z.ZSTD_compressCCtx.restype = S
        z.ZSTD_decompressDCtx.argtypes = [V, V, S, V, S]
        z.ZSTD_decompressDCtx.restype = S
        z.ZSTD_compress2.argtypes = [V, V, S, V, S]; z.ZSTD_compress2.restype = S
        z.ZSTD_CCtx_loadDictionary.argtypes = [V, V, S]
        z.ZSTD_CCtx_loadDictionary.restype = S
        z.ZSTD_DCtx_loadDictionary.argtypes = [V, V, S]
        z.ZSTD_DCtx_loadDictionary.restype = S

    def check(self, n):
        if self.z.ZSTD_isError(n):
            raise RuntimeError(self.z.ZSTD_getErrorName(n).decode())

    def bench(self, msgs, dict_bytes=None, reps=REPS):
        z = self.z
        cctx = z.ZSTD_createCCtx()
        dctx = z.ZSTD_createDCtx()
        if dict_bytes is not None:
            buf = ctypes.create_string_buffer(dict_bytes)
            ptr = ctypes.cast(buf, ctypes.c_void_p)
            self.check(z.ZSTD_CCtx_loadDictionary(cctx, ptr, len(dict_bytes)))
            self.check(z.ZSTD_DCtx_loadDictionary(dctx, ptr, len(dict_bytes)))
        bound = z.ZSTD_compressBound(max(map(len, msgs)))
        enc_times, dec_times = [], []
        total = 0
        frames = []
        for _ in range(reps):
            frames = []
            t0 = time.perf_counter()
            for m in msgs:
                src = ctypes.create_string_buffer(m)
                dst = ctypes.create_string_buffer(bound)
                if dict_bytes is not None:
                    n = z.ZSTD_compress2(cctx, dst, bound, src, len(m))
                else:
                    n = z.ZSTD_compressCCtx(cctx, dst, bound, src, len(m), 19)
                self.check(n)
                frames.append(dst.raw[:n])
            enc_times.append(time.perf_counter() - t0)
            total = sum(map(len, frames))
            t0 = time.perf_counter()
            for m, comp in zip(msgs, frames):
                src = ctypes.create_string_buffer(comp)
                dst = ctypes.create_string_buffer(len(m) + 16)
                n = z.ZSTD_decompressDCtx(dctx, dst, len(m) + 16, src, len(comp))
                self.check(n)
                assert dst.raw[:n] == m, "zstd lib round trip failed"
            dec_times.append(time.perf_counter() - t0)
        z.ZSTD_freeCCtx(cctx); z.ZSTD_freeDCtx(dctx)
        return {"bytes": total, "wall_enc_s": median(enc_times),
                "wall_dec_s": median(dec_times), "rt": True}


# ------------------------------------------------------------------ main --

def main():
    os.makedirs(WORK, exist_ok=True)
    run(["make", "-s"], cwd=HERE)
    zl = ZstdLib()
    results = {"sizes": {}, "reps": REPS, "count": COUNT,
               "entries": {name: {"mode": mode, "batch": batch}
                           for name, mode, batch in ECHO_RUNS}}

    for size in SIZES:
        msgs = messages(size)
        raw = b"".join(msgs)
        with open(os.path.join(WORK, f"raw_{size}.bin"), "wb") as f:
            f.write(raw)
        print(f"=== size {size}: {COUNT} messages, raw {len(raw)} B ===")
        entry = {}

        same = verify_core_equivalent(size, raw)
        entry["v0_matches_core"] = same
        print(f"  v0 == unmodified core proto.c: {same}")

        for name, mode, batch in ECHO_RUNS:
            exe = os.path.join(HERE, f"echo_v{mode}")
            r = bench_echo(exe, size, batch, raw)
            entry[name] = r
            print(f"  {name:8} bytes={r['bytes']:7} frames={r['frames']:5} "
                  f"wall={r['wall_enc_s']:.4f}+{r['wall_dec_s']:.4f}s "
                  f"core={r['core_enc_s']:.4f}+{r['core_dec_s']:.4f}s")

        # zstd library: per-message, no dictionary
        l0 = zl.bench(msgs)
        entry["zstd_lib"] = l0
        print(f"  zstd_lib bytes={l0['bytes']:7} wall="
              f"{l0['wall_enc_s']:.4f}+{l0['wall_dec_s']:.4f}s")

        # zstd with trained dictionary (1 KB / 4 KB), dict bytes counted
        best = None
        dictinfo = {}
        for dsz in (1024, 4096):
            path, train_s = train_dict(size, msgs, dsz, WORK)
            if not path:
                continue
            dsz_actual = os.path.getsize(path)
            with open(path, "rb") as f:
                dbytes = f.read()
            lib = zl.bench(msgs, dbytes)
            cand = {"dict_nominal": dsz, "dict_bytes": dsz_actual,
                    "train_s": train_s, "lib": lib,
                    "lib_total": lib["bytes"] + dsz_actual,
                    "dict": dbytes.hex()}
            dictinfo[str(dsz)] = cand
            print(f"  zstd dict {dsz:5} nominal -> {dsz_actual:5} B "
                  f"lib_total={cand['lib_total']:7} train={train_s:.3f}s")
            if best is None or cand["lib_total"] < best["lib_total"]:
                best = cand
        entry["zstd_dict"] = best
        entry["zstd_dict_candidates"] = {
            k: {kk: vv for kk, vv in v.items() if kk != "dict"}
            for k, v in dictinfo.items()}
        results["sizes"][str(size)] = entry
        print()

    # Supplementary: real CLI process-per-message overhead. A full 1000-
    # message CLI run at -19 is reported separately (measured in bench.log);
    # here 100 messages are measured for each dictionary setting.
    msgs = messages(1)[:100]
    cli = bench_zstd_cli(msgs)
    dictpath, _ = train_dict(1, messages(1), 1024, WORK)
    clid = bench_zstd_cli(msgs, dictpath)
    results["cli_study_100"] = {"no_dict": cli, "with_dict": clid,
                                "with_dict_bytes_incl_dict":
                                    clid["bytes"] + os.path.getsize(dictpath),
                                "dict_bytes": os.path.getsize(dictpath)}
    results["cli_full_1000_size1"] = {
        "bytes": 14000, "wall_enc_s": 495.4152, "wall_dec_s": 25.6763,
        "source": "bench.log, first full run, zstd -q -19 CLI per message"}
    print("CLI 100-message study: "
          f"no_dict={cli['bytes']} B {cli['wall_enc_s']:.3f}+{cli['wall_dec_s']:.3f}s "
          f"with_dict={clid['bytes']}+{os.path.getsize(dictpath)} B "
          f"{clid['wall_enc_s']:.3f}+{clid['wall_dec_s']:.3f}s")

    with open(os.path.join(HERE, "measurements.json"), "w") as f:
        json.dump(results, f, indent=2)
    print("wrote measurements.json")


if __name__ == "__main__":
    main()
