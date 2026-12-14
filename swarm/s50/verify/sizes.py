#!/usr/bin/env python3
"""Fresh current-core size verification. Writes sizes.json; no core edits."""
import hashlib, json, os, subprocess, time
from pathlib import Path

ROOT = Path("/home/timmy/echo")
ECHO = Path("/home/timmy/echo/swarm/s50/verify/echo")
WORK = Path("/home/timmy/echo/swarm/s50/verify/work")
WORK.mkdir(exist_ok=True)
CORPORA = [
    "telemetry.txt", "tele2.txt", "logs.txt", "json.txt", "csv.txt",
    "text.txt", "source.txt", "english.txt", "binary.bin", "random.bin",
    "numeric.bin", "bitstream.bin", "segments.bin", "walk16.bin",
    "num_multisensor.bin", "num_sine_noise.bin", "num_staircase.bin",
    "num_walk_pm1.bin", "num_walk_pm2.bin",
]
PROFILES = ["max", "fast", "auto", "numeric", "raw"]
Z = {
    "zstd -1": ["-1"],
    "zstd -3": ["-3"],
    "zstd -19": ["-19"],
    "zstd -19long": ["-19", "--long=27"],
}

def run(cmd):
    r = subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return r.returncode

out = {"echo_sha256": hashlib.sha256(ECHO.read_bytes()).hexdigest(), "rows": []}
for name in CORPORA:
    src = ROOT / name
    if not src.exists():
        continue
    row = {"name": name, "raw": src.stat().st_size, "echo": {}, "zstd": {}, "rt": {}}
    for p in PROFILES:
        enc = WORK / f"{name}.{p}.enc"
        dec = WORK / f"{name}.{p}.dec"
        enc.unlink(missing_ok=True); dec.unlink(missing_ok=True)
        if run([str(ECHO), "enc", str(src), str(enc), p]) or not enc.exists():
            row["echo"][p] = None
            continue
        row["echo"][p] = enc.stat().st_size
        rc = run([str(ECHO), "dec", str(enc), str(dec)])
        row["rt"][p] = (rc == 0 and dec.exists() and dec.read_bytes() == src.read_bytes())
    for label, flags in Z.items():
        z = WORK / f"{name}.{label.replace(' ','_')}.zst"
        zd = WORK / f"{name}.{label.replace(' ','_')}.dec"
        z.unlink(missing_ok=True); zd.unlink(missing_ok=True)
        rc = run(["zstd", "-q", "-f", "-o", str(z), str(src)] + flags)
        row["zstd"][label] = z.stat().st_size if rc == 0 and z.exists() else None
        rc2 = run(["zstd", "-q", "-d", "-f", "-o", str(zd), str(z)])
        row.setdefault("zrt", {})[label] = (rc2 == 0 and zd.exists() and zd.read_bytes() == src.read_bytes())
    out["rows"].append(row)
    (WORK / "sizes.json").write_text(json.dumps(out, indent=2) + "\n")
    print(name, row["echo"], row["zstd"], flush=True)
(WORK / "sizes.json").write_text(json.dumps(out, indent=2) + "\n")
print("DONE")
