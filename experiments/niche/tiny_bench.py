#!/usr/bin/env python3
"""1000-iteration tiny-message CLI latency, same method as harness/BENCH.md."""
import json
import statistics
from pathlib import Path

import measure as M

ITERS = 1000
payloads = {n: bytes(((i * 37 + 11) & 0xFF) for i in range(n)) for n in (1, 16, 64)}
EXES = {
    "echo:auto(base)": ("echo", M.ECHO, "auto"),
    "echo:auto(fixed)": ("echo", M.ROOT / "variants" / "tiny_auto" / "echo", "auto"),
    "echo:raw": ("echo", M.ECHO, "raw"),
    "zstd -1": ("zstd", M.ZSTD, []),
    "zstd -19": ("zstd", M.ZSTD, ["-19"]),
}

results = {"iterations": ITERS}
for n, payload in payloads.items():
    inf = M.WORK / f"tinyniche_in_{n}.bin"
    inf.write_bytes(payload)
    rows = {}
    for name, (kind, exe, prof) in EXES.items():
        encf = M.WORK / f"tinyniche_{n}_{name.replace(' ', '_').replace('(', '').replace(')', '')}.bin"
        decf = M.WORK / f"tinyniche_{n}_{name.replace(' ', '_').replace('(', '').replace(')', '')}.dec"
        if kind == "echo":
            enc = [exe, "enc", inf, encf, prof]
            dec = [exe, "dec", encf, decf]
        else:
            enc = [exe, "-q", "-f", "-o", encf, inf] + prof
            dec = [exe, "-q", "-d", "-f", "-o", decf, encf]
        ew, dw = [], []
        for _ in range(ITERS):
            w, _r, rc = M.run_timed(enc)
            assert rc == 0, (name, n, "enc")
            ew.append(w)
        for _ in range(ITERS):
            w, _r, rc = M.run_timed(dec)
            assert rc == 0, (name, n, "dec")
            dw.append(w)
        ok = decf.read_bytes() == payload
        rows[name] = {"encode_us": statistics.median(ew) * 1e6,
                      "decode_us": statistics.median(dw) * 1e6,
                      "size": encf.stat().st_size, "rt": ok}
        print(f"{n:3d}B {name:18s} enc={rows[name]['encode_us']:9.1f}us "
              f"dec={rows[name]['decode_us']:9.1f}us size={rows[name]['size']:4d} rt={ok}",
              flush=True)
    results[str(n)] = rows

(M.ROOT / "work" / "tiny.json").write_text(json.dumps(results, indent=2))
print("wrote work/tiny.json")
