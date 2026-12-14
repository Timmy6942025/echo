#!/usr/bin/env python3
"""Agent 40: fastlz parameter sweep (lazy x candidates x insLimit).

Measures compressed size and compression throughput on the ten standard
corpora, compares against zstd -1, verifies every round trip, computes the
size/speed Pareto frontier, and writes RESULTS.md.

Usage: python3 sweep.py [REPS] [--reuse] [--fresh]
  REPS      number of timed compressions per (config, corpus) [default 5]
  --reuse   reuse bench_one binary instead of rebuilding
  --fresh   ignore checkpoint and start over
Progress is checkpointed to checkpoint.json after each corpus so an
interrupted run resumes where it stopped.
"""
import csv
import itertools
import json
import os
import re
import statistics
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
CORE = "/home/timmy/echo"
BIN = os.path.join(HERE, "bench_one")
CORPORA = [
    "telemetry.txt", "tele2.txt", "logs.txt", "json.txt", "csv.txt",
    "text.txt", "source.txt", "english.txt", "binary.bin", "random.bin",
]
LAZY = (0, 1, 2)
CANDS = (1, 2, 4, 8)
INS = (4, 16, 32, 256)
CONFIGS = list(itertools.product(LAZY, CANDS, INS))

REPS = 5
if len(sys.argv) > 1 and not sys.argv[1].startswith("--"):
    REPS = int(sys.argv[1])
REUSE = "--reuse" in sys.argv
FRESH = "--fresh" in sys.argv
CKPT = os.path.join(HERE, "checkpoint.json")


def build():
    if REUSE and os.path.exists(BIN):
        return
    cmd = ["gcc", "-O3", "-march=native", "-funroll-loops", "-flto",
           "-std=c11", "-Wall", "-Wextra", "-o", BIN,
           os.path.join(HERE, "bench_one.c"), os.path.join(HERE, "fastlz.c")]
    subprocess.run(cmd, check=True)
    print("built", BIN, flush=True)


def parse_bench(p):
    if p.returncode != 0:
        raise RuntimeError("bench failed: " + p.stderr.strip())
    m = re.search(r"clen=(\d+).*?med_ms=([0-9.]+).*?min_ms=([0-9.]+)"
                  r".*?mbps=([0-9.]+).*?min_mbps=([0-9.]+).*?verify=OK", p.stdout)
    if not m:
        raise RuntimeError("bad bench output: " + p.stdout + p.stderr)
    return (int(m.group(1)), float(m.group(2)), float(m.group(3)),
            float(m.group(4)), float(m.group(5)))


def bench_one(corpus, cfg):
    lazy, cand, ins = cfg
    path = os.path.join(CORE, corpus)
    p = subprocess.run([BIN, path, "1", str(lazy), str(cand), str(ins)],
                       capture_output=True, text=True)
    return parse_bench(p)


def zstd_baseline():
    out = os.path.join(HERE, "zstd_tmp.zst")
    empty = os.path.join(HERE, "empty.tmp")
    open(empty, "wb").close()
    runs = 9

    def run(src):
        t0 = time.perf_counter()
        subprocess.run(["zstd", "-1", "-q", "-f", "-o", out, src],
                       capture_output=True, check=True)
        return (time.perf_counter() - t0) * 1000.0

    overheads = [run(empty) for _ in range(runs)]
    overhead = statistics.median(overheads)
    result = {}
    for c in CORPORA:
        path = os.path.join(CORE, c)
        times = [run(path) for _ in range(runs)]
        size = os.path.getsize(out)
        med = statistics.median(times)
        net = max(med - overhead, 0.05)
        raw = os.path.getsize(path)
        result[c] = {"size": size, "ms": med, "overhead_ms": overhead,
                     "mbps": raw / net / 1000.0, "raw": raw}
    os.remove(empty)
    if os.path.exists(out):
        os.remove(out)
    return result


def checkpoint(results, checks, done, zstd, reps):
    tmp = CKPT + ".tmp"
    with open(tmp, "w") as f:
        json.dump({"reps": reps, "done": done, "checks": checks,
                   "zstd": zstd,
                   "results": {f"{c[0]}-{c[1]}-{c[2]}": results[c]
                               for c in CONFIGS}}, f, indent=1)
    os.replace(tmp, CKPT)


def sweep(results, checks, done, zstd, reps):
    # results[cfg][corpus] = {"size": int, "med_ms": float, "min_ms": float,
    #                         "mbps": float, "min_mbps": float}
    for ci, corpus in enumerate(CORPORA):
        if corpus in done:
            continue
        t_start = time.perf_counter()
        # rotate config order every rep so load drift does not favour a config
        order = CONFIGS[ci % len(CONFIGS):] + CONFIGS[:ci % len(CONFIGS)]
        for rep in range(REPS):
            rot = order[(rep * 7) % len(order):] + order[:(rep * 7) % len(order)]
            for cfg in rot:
                size, med_ms, min_ms, mbps, min_mbps = bench_one(corpus, cfg)
                rec = {"size": size, "med_ms": med_ms, "min_ms": min_ms,
                       "mbps": mbps, "min_mbps": min_mbps}
                results[cfg].setdefault(corpus, []).append(rec)
                checks += 1
            print(f"  [{ci+1}/{len(CORPORA)}] {corpus:14} rep {rep+1}/{REPS} "
                  f"({time.perf_counter()-t_start:.1f}s)", flush=True)
        # collapse reps (median of medians; min for least-contended estimate)
        for cfg in CONFIGS:
            rs = results[cfg][corpus]
            results[cfg][corpus] = {
                "size": rs[0]["size"],
                "med_ms": statistics.median(r["med_ms"] for r in rs),
                "min_ms": min(r["min_ms"] for r in rs),
                "mbps": statistics.median(r["mbps"] for r in rs),
                "min_mbps": max(r["min_mbps"] for r in rs),
            }
        done.append(corpus)
        checkpoint(results, checks, done, zstd, reps)
        print(f"  checkpoint: {len(done)}/{len(CORPORA)} corpora, "
              f"{checks} round trips", flush=True)
    return results, checks


def aggregate(results, zstd):
    raw_total = sum(zstd[c]["raw"] for c in CORPORA)
    zstd_size = sum(zstd[c]["size"] for c in CORPORA)
    agg = {}
    for cfg in CONFIGS:
        rs = results[cfg]
        size = sum(rs[c]["size"] for c in CORPORA)
        t_med = sum(rs[c]["med_ms"] for c in CORPORA) / 1000.0
        t_min = sum(rs[c]["min_ms"] for c in CORPORA) / 1000.0
        agg[cfg] = {
            "size": size,
            "ratio_zstd": size / zstd_size,
            "mbps": raw_total / t_med / 1e6,
            "min_mbps": raw_total / t_min / 1e6,
        }
    z_bytes = sum(zstd[c]["raw"] for c in CORPORA)
    z_time = sum(zstd[c]["ms"] - zstd[c]["overhead_ms"] for c in CORPORA) / 1000.0
    zstd_agg = {"size": zstd_size, "mbps": z_bytes / z_time / 1e6}
    return agg, zstd_agg, raw_total


def pareto(agg):
    """cfg is on frontier if no cfg has <= size AND >= speed (one strict)."""
    cfg_list = list(CONFIGS)
    front = []
    for a in cfg_list:
        dominated = False
        for b in cfg_list:
            if a == b:
                continue
            if (agg[b]["size"] <= agg[a]["size"] and
                    agg[b]["mbps"] >= agg[a]["mbps"] and
                    (agg[b]["size"] < agg[a]["size"] or
                     agg[b]["mbps"] > agg[a]["mbps"])):
                dominated = True
                break
        if not dominated:
            front.append(a)
    front.sort(key=lambda c: agg[c]["size"])
    return front


def fmt(x, d=1):
    return f"{x:.{d}f}"


def write_results(results, zstd, agg, zstd_agg, raw_total, checks, front):
    path = os.path.join(HERE, "RESULTS.md")
    lines = []
    a = lines.append
    a("# Agent 40 — fastlz `lazy` × `candidates` × `insLimit` sweep")
    a("")
    a("All work was done under `swarm/s40/`; the core sources were never modified. "
      "`fastlz.c`/`fastlz.h` were copied verbatim from `/home/timmy/echo` into "
      "`swarm/s40/` and compiled there.")
    a("")
    a("## Method")
    a("")
    a(f"- Build: `gcc -O3 -march=native -funroll-loops -flto -std=c11 "
      f"-Wall -Wextra` (same flags as the core Makefile).")
    a(f"- Params held fixed (fastlz defaults): `hashBits=15`, `minMatch=4`, "
      f"`reps=4`, `litCtx=1`, `hashBytes=4`, `maxMatch=2048`, `ofExact=0`, "
      f"`nearRep=0`.")
    a(f"- Swept: `lazy ∈ {{0,1,2}}`, `candidates ∈ {{1,2,4,8}}`, "
      f"`insLimit ∈ {{4,16,32,256}}` → {len(CONFIGS)} configurations.")
    a(f"- Corpora: the ten standard corpora from `bench_all.py`, "
      f"{raw_total:,} bytes total (see baseline table).")
    a(f"- Timing: {REPS} timed compressions per (config, corpus), interleaved "
      f"round-robin with rotating order to average out machine load drift. "
      f"Reported MB/s is `raw_bytes / median(compress_seconds)`; "
      f"`min_mbps` uses the least-contended (minimum-time) run.")
    a("- Every compression was followed by a decompression and byte-for-byte "
      f"`memcmp` against the original: **{checks:,} / {checks:,} round trips "
      f"verified OK**.")
    a("- `zstd -1` baseline uses the zstd 1.5.7 CLI, 9 runs per corpus, "
      "median wall time minus median empty-file invocation overhead "
      "(process startup). zstd MB/s is approximate but measured the same "
      "way for all corpora.")
    a("- Aggregate speed = total raw bytes / sum of per-corpus median compress "
      "times (so large corpora are weighted by their size).")
    a("")
    a("## zstd -1 baseline")
    a("")
    a("| corpus | raw B | zstd-1 B | ratio | zstd-1 MB/s |")
    a("|---|---:|---:|---:|---:|")
    for c in CORPORA:
        z = zstd[c]
        a(f"| {c} | {z['raw']:,} | {z['size']:,} | "
          f"{z['size']/z['raw']:.4f} | {z['mbps']:.1f} |")
    a(f"| **TOTAL** | **{raw_total:,}** | **{zstd_agg['size']:,}** | "
      f"**{zstd_agg['size']/raw_total:.4f}** | **{zstd_agg['mbps']:.1f}** |")
    a("")
    a("## Compressed size by corpus (bytes)")
    a("")
    a("| lazy | cand | ins | " + " | ".join(c.replace('.txt', '').replace('.bin', '')
                                              for c in CORPORA) + " | total | vs zstd |")
    a("|---:|---:|---:|" + "|".join("---:" for _ in CORPORA) + "|---:|---:|")
    for cfg in CONFIGS:
        r = results[cfg]
        cells = " | ".join(f"{r[c]['size']:,}" for c in CORPORA)
        ag = agg[cfg]
        a(f"| {cfg[0]} | {cfg[1]} | {cfg[2]} | {cells} | {ag['size']:,} | "
          f"{ag['ratio_zstd']:.3f}x |")
    a("")
    a("## Compression throughput by corpus (MB/s, median)")
    a("")
    a("| lazy | cand | ins | " + " | ".join(c.replace('.txt', '').replace('.bin', '')
                                              for c in CORPORA)
      + " | aggregate | min-time agg |")
    a("|---:|---:|---:|" + "|".join("---:" for _ in CORPORA) + "|---:|---:|")
    for cfg in CONFIGS:
        r = results[cfg]
        cells = " | ".join(f"{r[c]['mbps']:.1f}" for c in CORPORA)
        ag = agg[cfg]
        a(f"| {cfg[0]} | {cfg[1]} | {cfg[2]} | {cells} | {ag['mbps']:.1f} | "
          f"{ag['min_mbps']:.1f} |")
    a("")
    a("## Size ↔ speed Pareto frontier (aggregate across all ten corpora)")
    a("")
    a("A configuration is on the frontier when no other configuration is both "
      "no larger and no slower (with at least one strict improvement).")
    a("")
    a("| lazy | cand | ins | total B | vs zstd | MB/s | min-time MB/s |")
    a("|---:|---:|---:|---:|---:|---:|---:|")
    for cfg in front:
        ag = agg[cfg]
        a(f"| {cfg[0]} | {cfg[1]} | {cfg[2]} | {ag['size']:,} | "
          f"{ag['ratio_zstd']:.3f}x | {ag['mbps']:.1f} | {ag['min_mbps']:.1f} |")
    a("")
    a(f"Reference zstd -1: {zstd_agg['size']:,} B, {zstd_agg['mbps']:.1f} MB/s "
      f"(aggregate).")
    a("")
    a("## Findings")
    a("")
    best_size = min(CONFIGS, key=lambda c: agg[c]["size"])
    best_speed = max(CONFIGS, key=lambda c: agg[c]["mbps"])
    a(f"- Smallest aggregate: `lazy={best_size[0]}, C={best_size[1]}, "
      f"ins={best_size[2]}` at {agg[best_size]['size']:,} B "
      f"({agg[best_size]['ratio_zstd']:.3f}× zstd-1), "
      f"{agg[best_size]['mbps']:.1f} MB/s.")
    a(f"- Fastest aggregate: `lazy={best_speed[0]}, C={best_speed[1]}, "
      f"ins={best_speed[2]}` at {agg[best_speed]['mbps']:.1f} MB/s, "
      f"{agg[best_speed]['size']:,} B ({agg[best_speed]['ratio_zstd']:.3f}× zstd-1).")
    a(f"- Frontier has {len(front)} of {len(CONFIGS)} configurations "
      f"({100*len(front)/len(CONFIGS):.0f}%).")
    a("")
    a("## Reproduce")
    a("")
    a("```sh")
    a("cd /home/timmy/echo/swarm/s40")
    a(f"python3 sweep.py {REPS}     # rebuilds bench_one and re-runs everything")
    a("```")
    a("")
    with open(path, "w") as f:
        f.write("\n".join(lines))
    print("wrote", path, flush=True)


def write_csv(results, zstd, agg):
    path = os.path.join(HERE, "sweep.csv")
    cols = ["lazy", "candidates", "insLimit"]
    for c in CORPORA:
        cols += [c + "_size", c + "_mbps"]
    cols += ["total_size", "ratio_zstd", "aggregate_mbps", "min_time_agg_mbps"]
    with open(path, "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(cols)
        for cfg in CONFIGS:
            r, ag = results[cfg], agg[cfg]
            row = list(cfg)
            for c in CORPORA:
                row += [r[c]["size"], f"{r[c]['mbps']:.3f}"]
            row += [ag["size"], f"{ag['ratio_zstd']:.4f}",
                    f"{ag['mbps']:.3f}", f"{ag['min_mbps']:.3f}"]
            w.writerow(row)
    print("wrote", path, flush=True)


def main():
    build()
    results = {cfg: {} for cfg in CONFIGS}
    checks = 0
    done = []
    zstd = None
    if not FRESH and os.path.exists(CKPT):
        try:
            with open(CKPT) as f:
                cp = json.load(f)
            if cp.get("reps") == REPS:
                zstd = cp["zstd"]
                done = cp["done"]
                checks = cp["checks"]
                for cfg in CONFIGS:
                    key = f"{cfg[0]}-{cfg[1]}-{cfg[2]}"
                    if key in cp["results"]:
                        results[cfg] = cp["results"][key]
                print(f"resuming: {len(done)} corpora done, {checks} checks",
                      flush=True)
            else:
                print("checkpoint REPS mismatch; starting fresh", flush=True)
        except Exception as e:
            print("bad checkpoint, starting fresh:", e, flush=True)
    if zstd is None:
        print("measuring zstd -1 baseline ...", flush=True)
        zstd = zstd_baseline()
    print("sweeping ...", flush=True)
    results, checks = sweep(results, checks, done, zstd, REPS)
    agg, zstd_agg, raw_total = aggregate(results, zstd)
    front = pareto(agg)
    with open(os.path.join(HERE, "results.json"), "w") as f:
        json.dump({"reps": REPS, "results": {f"{c[0]}-{c[1]}-{c[2]}": results[c]
                                             for c in CONFIGS},
                   "zstd": zstd, "agg": {f"{c[0]}-{c[1]}-{c[2]}": agg[c]
                                         for c in CONFIGS},
                   "zstd_agg": zstd_agg, "raw_total": raw_total,
                   "roundtrips": checks, "pareto": front}, f, indent=1)
    write_csv(results, zstd, agg)
    write_results(results, zstd, agg, zstd_agg, raw_total, checks, front)
    print("DONE", flush=True)


if __name__ == "__main__":
    main()
