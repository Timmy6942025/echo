#!/usr/bin/env python3
"""Interleaved 64 B encode-latency measurement (300 reps per codec).

Codecs are rotated in round-robin order every iteration so that host
contention is charged equally; median and mean are reported. Round trips are
checked after timing. Writes work/tiny_interleaved.json.
"""
import json
import statistics
import subprocess

import measure as M

N = 64
REPS = 300
payload = bytes(((i * 37 + 11) & 0xFF) for i in range(N))
inf = M.WORK / f"tinyniche_in_{N}.bin"
inf.write_bytes(payload)
cmds = {
    "echo:auto(base)": [M.ECHO, "enc", inf, M.WORK / "i64_base.bin", "auto"],
    "echo:auto(fixed)": [M.ROOT / "variants/tiny_auto/echo", "enc", inf,
                         M.WORK / "i64_fixed.bin", "auto"],
    "echo:raw": [M.ECHO, "enc", inf, M.WORK / "i64_raw.bin", "raw"],
    "zstd -1": [M.ZSTD, "-q", "-f", "-o", M.WORK / "i64_z1.zst", inf],
    "zstd -19": [M.ZSTD, "-q", "-f", "-o", M.WORK / "i64_z19.zst", inf, "-19"],
}
vals = {k: [] for k in cmds}
for it in range(REPS):
    order = list(cmds)
    order = order[it % len(order):] + order[:it % len(order)]
    for k in order:
        w, _r, rc = M.run_timed(cmds[k])
        assert rc == 0, (k, rc)
        vals[k].append(w)
results = {k: {"median_us": statistics.median(v) * 1e6,
               "mean_us": statistics.mean(v) * 1e6,
               "encoded_size": (cmds[k][3] if k.startswith("echo") else cmds[k][4]).stat().st_size}
           for k, v in vals.items()}
print(json.dumps(results, indent=2))

paths = {
    "echo:auto(base)": (M.WORK / "i64_base.bin",
                        lambda d: [M.ECHO, "dec", M.WORK / "i64_base.bin", d]),
    "echo:auto(fixed)": (M.WORK / "i64_fixed.bin",
                         lambda d: [M.ROOT / "variants/tiny_auto/echo", "dec",
                                    M.WORK / "i64_fixed.bin", d]),
    "echo:raw": (M.WORK / "i64_raw.bin",
                 lambda d: [M.ECHO, "dec", M.WORK / "i64_raw.bin", d]),
    "zstd -1": (M.WORK / "i64_z1.zst",
                lambda d: [M.ZSTD, "-q", "-d", "-f", "-o", d, M.WORK / "i64_z1.zst"]),
    "zstd -19": (M.WORK / "i64_z19.zst",
                 lambda d: [M.ZSTD, "-q", "-d", "-f", "-o", d, M.WORK / "i64_z19.zst"]),
}
rt = {}
for k, (f, decfn) in paths.items():
    d = M.WORK / f"i64_v_{k.replace(' ', '_').replace('(', '').replace(')', '')}.dec"
    rc = subprocess.run([str(x) for x in decfn(d)],
                        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode
    rt[k] = rc == 0 and d.read_bytes() == payload
print("roundtrip", rt)
(M.ROOT / "work" / "tiny_interleaved.json").write_text(
    json.dumps({"n": N, "reps": REPS, "results": results, "roundtrip": rt}, indent=2))
