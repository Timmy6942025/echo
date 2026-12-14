#!/usr/bin/env python3
"""Measure peak RSS (/proc/self/status VmHWM), encoded size, throughput and
round-trip correctness for the byte and lz profiles, baseline vs optimized.

Usage: python3 bench.py [--reps N] [--quick]
"""
import os
import re
import subprocess
import sys
import time
import statistics

HERE = os.path.dirname(os.path.abspath(__file__))
CORPUS = os.path.join(os.path.dirname(HERE), "..")  # /home/timmy/echo
CORPORA = [
    "telemetry.txt", "tele2.txt", "logs.txt", "json.txt", "csv.txt",
    "text.txt", "source.txt", "english.txt", "binary.bin", "random.bin",
]
TMP = os.path.join(HERE, "out")
os.makedirs(TMP, exist_ok=True)

HWM = re.compile(r"RSS_HWM_KB\s+(\d+)")
STAT = re.compile(r"time=([0-9.]+)s \((?:[0-9.]+) MB/s\)")


def run(cmd):
    t0 = time.perf_counter()
    p = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    wall = time.perf_counter() - t0
    m = HWM.search(p.stderr.decode("ascii", "replace"))
    if not m:
        raise RuntimeError("no RSS probe in %s: %s" % (cmd, p.stderr.decode()[:400]))
    s = STAT.search(p.stderr.decode("ascii", "replace"))
    secs = float(s.group(1)) if s else 0.0
    if p.returncode:
        raise RuntimeError("cmd failed %s: %s" % (cmd, p.stderr.decode()[:400]))
    return int(m.group(1)), secs, wall


def measure(binary, profile, path, reps):
    raw = os.path.getsize(path)
    enc_path = os.path.join(TMP, "e.bin")
    dec_path = os.path.join(TMP, "d.bin")
    rss_enc, rss_dec, sizes, mbs = [], [], [], []
    for _ in range(reps):
        r, secs, _ = run([binary, "enc", path, enc_path, profile])
        rss_enc.append(r)
        size = os.path.getsize(enc_path)
        sizes.append(size)
        mbs.append(raw / secs / 1e6 if secs else 0)
        r, _, _ = run([binary, "dec", enc_path, dec_path])
        rss_dec.append(r)
        with open(path, "rb") as f:
            orig = f.read()
        with open(dec_path, "rb") as f:
            rest = f.read()
        assert orig == rest, "round trip failure %s %s" % (profile, path)
    return {
        "raw": raw,
        "size": sizes[0],
        "enc_kb": int(statistics.median(rss_enc)),
        "dec_kb": int(statistics.median(rss_dec)),
        "peak_kb": max(int(statistics.median(rss_enc)), int(statistics.median(rss_dec))),
        "mbs": statistics.median(mbs),
    }


def main():
    reps = 3
    if "--reps" in sys.argv:
        reps = int(sys.argv[sys.argv.index("--reps") + 1])
    prof = ["byte", "lz"]
    print("profile corpus             raw      size   encRSS  decRSS  peakRSS   MB/s")
    print("-" * 78)
    results = {}
    for profile in prof:
        for name in CORPORA:
            path = os.path.join(CORPUS, name)
            if not os.path.exists(path):
                continue
            d = {}
            for tag, binary in (("base", "./echo_base"), ("opt", "./echo_opt")):
                d[tag] = measure(binary, profile, path, reps)
            results[(profile, name)] = d
            b, o = d["base"], d["opt"]
            print("%-7s %-16s %7d %8d %7dK %7dK %8dK %6.2f" %
                  (profile, name, b["raw"], b["size"], b["enc_kb"], b["dec_kb"],
                   b["peak_kb"], b["mbs"]))
            print("%-7s %-16s %7d %8d %7dK %7dK %8dK %6.2f  "
                  "RSS %.2fx size %s speed %.2fx" %
                  ("  ->opt", name, o["raw"], o["size"], o["enc_kb"], o["dec_kb"],
                   o["peak_kb"], o["mbs"],
                   b["peak_kb"] / o["peak_kb"],
                   "OK" if o["size"] == b["size"] else "DIFF",
                   o["mbs"] / b["mbs"] if b["mbs"] else 0))
    return results


if __name__ == "__main__":
    main()
