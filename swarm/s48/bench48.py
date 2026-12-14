#!/usr/bin/env python3
"""Agent 48: measured size-vs-speed Pareto frontier across all Echo codecs.

Echo numbers: in-process CLOCK_PROCESS_CPUTIME_ID timing (b48.c), byte-exact
round trip required. zstd -1: zstd's own in-process benchmark (-b1).
"""
import json, os, re, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
DATA = "/home/timmy/echo"
BIN = os.path.join(HERE, "bin")
OUT = os.path.join(HERE, "data")
os.makedirs(OUT, exist_ok=True)

CORPORA = [
    "telemetry.txt", "tele2.txt", "logs.txt", "json.txt", "csv.txt",
    "text.txt", "source.txt", "english.txt", "binary.bin", "random.bin",
    "num_walk_pm1.bin", "num_walk_pm2.bin", "num_sine_noise.bin",
    "num_staircase.bin", "num_multisensor.bin",
]
# (label, binary, driver config, repetitions)
CONFIGS = [
    ("echo-max",      "b48", "max",       3),
    ("echo-fast",     "b48", "fast",      3),
    ("echo-lite",     "b48", "lite",      3),
    ("echo-auto",     "b48", "auto",      3),
    ("echo-autofast", "b48", "autofast",  3),
    ("echo-numeric",  "b48", "numeric",   9),
    ("echo-raw",      "b48", "raw",      31),
    ("fb-44",         "b48", "byte",     15),
    ("fb-o2",         "b48_fb_o2",    "byte", 15),
    ("fb-o4",         "b48_fb_o4",    "byte", 15),
    ("fb-o5",         "b48_fb_o5",    "byte", 15),
    ("fb-noRecip",    "b48_fb_noRec", "byte", 15),
    ("fb-noScan",     "b48_fb_noScn", "byte", 15),
    ("fb-small",      "b48_fb_small", "byte", 15),
    ("flz-lz",        "b48", "flz_lz",   15),
    ("flz-lzs",       "b48", "flz_lzs",  15),
    ("flz-fast",      "b48", "flz_fast", 15),
    ("flz-s19tuned",  "b48", "flz_s19",  15),
    ("plz-1t",        "b48", "plz1",     15),
    ("plz-2t",        "b48", "plz2",     15),
    ("plz-4t",        "b48", "plz4",     15),
    ("plz-8t",        "b48", "plz8",     15),
]
LINE = re.compile(r"config=(\S+)\s+size=(\d+)\s+payload=(\d+)\s+"
                  r"med_cpu=([\d.]+)\s+mbps=([\d.]+)\s+rt=(\d)")
ZBENCH = re.compile(r"->\s*(\d+)\s+\(x[\d.]+\),\s*([\d.]+)\s+MB/s,\s*([\d.]+)\s+MB/s")


def measure_echo(binary, cfg, reps, corpus):
    exe = os.path.join(BIN, binary)
    if not os.path.exists(exe):
        return None, "binary missing: " + binary
    out = os.path.join(OUT, "_tmp.enc")
    try:
        p = subprocess.run([exe, cfg, os.path.join(DATA, corpus), out, str(reps)],
                           capture_output=True, text=True, timeout=900)
    except subprocess.TimeoutExpired:
        return None, "timeout"
    m = LINE.search(p.stdout)
    if not m:
        return None, "no output: " + (p.stderr[:160] or p.stdout[:160])
    size, mbps, rt = int(m.group(2)), float(m.group(5)), int(m.group(6))
    if rt != 1:
        return None, "round-trip failed"
    return dict(size=size, mbps=mbps, secs=float(m.group(4)), rt=rt), None


def measure_zstd(corpus):
    try:
        p = subprocess.run(["zstd", "-b1", os.path.join(DATA, corpus)],
                           capture_output=True, text=True, timeout=300)
    except subprocess.TimeoutExpired:
        return None, "zstd benchmark timeout"
    ms = ZBENCH.findall(p.stdout)
    if not ms:
        return None, "no zstd benchmark output: " + p.stdout[-200:]
    size = int(ms[-1][0])
    mbps = max(float(c) for sz, c, _d in ms if int(sz) == size)
    return dict(size=size, mbps=mbps), None


def pareto(points):
    out = []
    for a in points:
        if not any(b is not a and b["size"] <= a["size"] and b["mbps"] >= a["mbps"]
                   and (b["size"] < a["size"] or b["mbps"] > a["mbps"])
                   for b in points):
            out.append(a)
    return sorted(out, key=lambda x: (-x["mbps"], x["size"]))


def main():
    results = {"corpora": {}, "configs": [c[0] for c in CONFIGS],
               "protocol": "median CPU-time; Echo via b48.c, zstd -1 via zstd -b1"}
    only = sys.argv[1:]
    for corpus in CORPORA:
        if only and corpus not in only:
            continue
        path = os.path.join(DATA, corpus)
        if not os.path.exists(path):
            print("SKIP missing", corpus, flush=True)
            continue
        t0 = time.time()
        raw = os.path.getsize(path)
        z, zerr = measure_zstd(corpus)
        if z is None:
            print("zstd FAILED", corpus, zerr, flush=True)
            continue
        rows = {"zstd-1": dict(size=z["size"], mbps=z["mbps"], rt=1)}
        failures = {}
        for label, binary, cfg, reps in CONFIGS:
            r, err = measure_echo(binary, cfg, reps, corpus)
            (failures.__setitem__(label, err) if r is None
             else rows.__setitem__(label, r))
        points = [dict(name=k, size=v["size"], mbps=v["mbps"]) for k, v in rows.items()]
        frontier = pareto(points)
        zr = rows["zstd-1"]
        beat = [p["name"] for p in points if p["name"] != "zstd-1"
                and p["size"] < zr["size"] and p["mbps"] > zr["mbps"]]
        results["corpora"][corpus] = dict(
            raw=raw, rows=rows, failures=failures,
            frontier=[p["name"] for p in frontier], beat_zstd1_both=beat)
        print(f"{corpus:20s} raw={raw:>8d} z1={zr['size']:>8d} {zr['mbps']:>7.1f}MB/s "
              f"ok={len(rows):>2d} frontier={','.join(p['name'] for p in frontier)} "
              f"beat_both={beat or '-'} ({time.time()-t0:.0f}s)", flush=True)
        with open(os.path.join(OUT, "raw_results.json"), "w") as f:
            json.dump(results, f, indent=1)
    with open(os.path.join(OUT, "raw_results.json"), "w") as f:
        json.dump(results, f, indent=1)
    print("wrote", os.path.join(OUT, "raw_results.json"))


if __name__ == "__main__":
    main()
