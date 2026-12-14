#!/usr/bin/env python3
"""Measure zstd -19 and the smallest round-trip-verified Echo encoding
for each of the ten corpora.  Writes sizes.json (exact byte counts)."""
import json, os, subprocess, sys

ROOT = "/home/timmy/echo"
TMP = os.path.dirname(os.path.abspath(__file__)) + "/tmp"
os.makedirs(TMP, exist_ok=True)
ECHO = ROOT + "/echo"

CORPORA = [
    "telemetry.txt", "tele2.txt", "logs.txt", "json.txt", "csv.txt",
    "text.txt", "source.txt", "english.txt", "binary.bin", "random.bin",
]
PROFILES = ["max", "fast", "lite", "auto", "autofast", "byte", "lz", "lzs",
            "numeric", "raw"]

def run(cmd, **kw):
    kw.setdefault("stdout", subprocess.DEVNULL)
    kw.setdefault("stderr", subprocess.DEVNULL)
    return subprocess.run(cmd, **kw)

def size(p):
    return os.path.getsize(p)

out = {}
for name in CORPORA:
    src = ROOT + "/" + name
    if not os.path.exists(src):
        print("MISSING", name, file=subprocess.stderr)
        continue
    raw = size(src)
    rec = {"raw": raw}

    # zstd -19 (the benchmark's baseline) and the strongest available zstd
    for tag, cmd in [
        ("zstd19", ["zstd", "-q", "-19", "-f", "-o", TMP + "/z19.zst", src]),
        ("zstd22long", ["zstd", "-q", "-22", "--long=27", "-f", "-o",
                        TMP + "/z22.zst", src]),
    ]:
        run(cmd, check=True)
        rec[tag] = size(TMP + "/z19.zst" if tag == "zstd19" else TMP + "/z22.zst")
    run(["xz", "-9", "-c", src], stdout=open(TMP + "/x9.xz", "wb"), check=True)
    rec["xz9"] = size(TMP + "/x9.xz")

    echo_sizes = {}
    best_name, best_size = None, None
    for prof in PROFILES:
        enc = f"{TMP}/{name}.{prof}.echo"
        dec = f"{TMP}/{name}.{prof}.restored"
        r = run([ECHO, "enc", src, enc, prof])
        if r.returncode != 0 or not os.path.exists(enc):
            continue
        s = size(enc)
        ok = run([ECHO, "dec", enc, dec]).returncode == 0
        if ok and size(dec) == raw and open(dec, "rb").read() == open(src, "rb").read():
            echo_sizes[prof] = s
            if best_size is None or s < best_size:
                best_name, best_size = prof, s
        os.remove(enc)
        if os.path.exists(dec):
            os.remove(dec)
    rec["echo_profiles"] = echo_sizes
    rec["echo_best"] = best_size
    rec["echo_best_profile"] = best_name
    out[name] = rec
    print(f"{name:15} raw={raw:8d} zstd19={rec['zstd19']:8d} "
          f"echo_best={best_size:8d} ({best_name}) zstd22={rec['zstd22long']:8d}")

with open(os.path.dirname(os.path.abspath(__file__)) + "/sizes.json", "w") as f:
    json.dump(out, f, indent=2)
print("wrote sizes.json")
