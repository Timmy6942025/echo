#!/usr/bin/env python3
"""Compare the per-file Echo profile tuner against zstd -1 on 10 corpora.

For every corpus:
  * run the tuner (64 KiB sample, all candidate profiles, size*wall-time
    score), then encode the whole file with the winner;
  * compress the same file with ``zstd -q -1``;
  * time both sides identically: ``REPEATS`` fresh CLI processes, taking the
    minimum wall-clock time and the minimum child CPU time (user+sys from
    getrusage). CPU time is the primary speed metric because this host is
    heavily loaded and wall-clock is dominated by ~15 ms process startup;
  * verify byte-exact round trips for both codecs;
  * record everything in results.json and print a comparison table.
"""

import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from autotune import (ECHO_CLI, PROFILES, SAMPLE_BYTES, _run, _run_timed,
                      sha256, tune_file)

CORPORA = [
    ("telemetry.txt", "synthetic sensor CSV (tuned corpus)"),
    ("tele2.txt", "MQTT-style telemetry, mixed records"),
    ("logs.txt", "application logs"),
    ("json.txt", "JSON records"),
    ("csv.txt", "dense numeric CSV"),
    ("text.txt", "real prose from /usr/share/doc"),
    ("source.txt", "C/Python source tree"),
    ("english.txt", "docs with markup and URLs"),
    ("binary.bin", "ARM64 ELF executable"),
    ("random.bin", "uniform random bytes"),
]
DATA = "/home/timmy/echo"
HERE = os.path.dirname(os.path.abspath(__file__))
WORK = os.path.join(HERE, "work")
REPEATS = 11


def bench_commands(cmds, dst, repeats=REPEATS):
    walls, cpus = [], []
    for _ in range(repeats):
        wall, cpu, _err = _run_timed(cmds)
        walls.append(wall)
        cpus.append(cpu)
    return {
        "size": os.path.getsize(dst),
        "wall_s": min(walls),
        "cpu_s": min(cpus),
        "wall_samples": walls,
        "cpu_samples": cpus,
    }


def main():
    os.makedirs(WORK, exist_ok=True)
    results = {
        "method": {
            "sample_bytes": SAMPLE_BYTES,
            "candidate_profiles": list(PROFILES),
            "tuner_score": "compressed_bytes * min wall_seconds on 64 KiB sample (5 repeats)",
            "whole_file_timing": "min of %d fresh CLI processes: wall clock and child CPU (user+sys)" % REPEATS,
            "speed_metric": "child CPU seconds (stable under load); wall clock also reported",
            "echo_cli": ECHO_CLI,
            "zstd": "zstd -q -1",
        },
        "corpora": [],
    }

    hdr = ("%-14s %9s %9s %7s %-9s %9s %9s %9s %9s %s" %
           ("corpus", "raw", "echo", "ratio", "profile",
            "echo CPU", "zstd CPU", "echo B", "zstd B", "RT"))
    print(hdr)
    print("-" * len(hdr))

    for name, desc in CORPORA:
        src = os.path.join(DATA, name)
        if not os.path.exists(src):
            print("missing:", src, file=sys.stderr)
            continue
        out = os.path.join(WORK, name + ".echo")
        zout = os.path.join(WORK, name + ".zst")
        print("running %s ..." % name, file=sys.stderr, flush=True)

        t = tune_file(src, out, repeats=5, encode_repeats=1,
                      workdir=os.path.join(WORK, name + ".tmp"))
        profile = t["chosen_profile"]
        e = bench_commands([ECHO_CLI, "enc", src, out, profile], out)
        z = bench_commands(["zstd", "-q", "-1", "-f", "-o", zout, src], zout)

        restored = zout + ".restored"
        _run(["zstd", "-q", "-d", "-f", "-o", restored, zout])
        z_rt = sha256(restored) == sha256(src)

        raw = t["raw_size"]
        row = {
            "name": name,
            "description": desc,
            "raw_size": raw,
            "chosen_profile": profile,
            "echo_size": e["size"],
            "echo_cpu_s": e["cpu_s"],
            "echo_wall_s": e["wall_s"],
            "echo_cpu_samples": e["cpu_samples"],
            "echo_wall_samples": e["wall_samples"],
            "echo_roundtrip_ok": t["roundtrip_ok"],
            "sample_total_s": sum(sum(c["times_s"]) for c in t["candidates"]),
            "sample_bytes": t["sample_bytes"],
            "sample_scores": {c["profile"]: c["score"]
                              for c in t["candidates"]},
            "sample_sizes": {c["profile"]: c["sample_size"]
                             for c in t["candidates"]},
            "zstd_size": z["size"],
            "zstd_cpu_s": z["cpu_s"],
            "zstd_wall_s": z["wall_s"],
            "zstd_cpu_samples": z["cpu_samples"],
            "zstd_wall_samples": z["wall_samples"],
            "zstd_roundtrip_ok": z_rt,
        }
        row["smaller"] = row["echo_size"] < row["zstd_size"]
        row["faster"] = row["echo_cpu_s"] < row["zstd_cpu_s"]
        row["faster_wall"] = row["echo_wall_s"] < row["zstd_wall_s"]
        row["both"] = row["smaller"] and row["faster"]
        row["size_delta_bytes"] = row["zstd_size"] - row["echo_size"]
        row["size_delta_pct"] = 100.0 * row["size_delta_bytes"] / row["zstd_size"]
        row["cpu_speedup"] = row["zstd_cpu_s"] / row["echo_cpu_s"]
        results["corpora"].append(row)

        print("%-14s %9d %9d %7.3f %-9s %9.5f %9.5f %9d %9d %s" %
              (name, raw, row["echo_size"], row["echo_size"] / raw,
               profile, row["echo_cpu_s"], row["zstd_cpu_s"],
               row["echo_size"], row["zstd_size"],
               "OK" if row["echo_roundtrip_ok"] and z_rt else "FAIL"))

    out_json = os.path.join(HERE, "results.json")
    with open(out_json, "w") as f:
        json.dump(results, f, indent=2)
    print("\nwrote", out_json)

    wins = [r for r in results["corpora"] if r["both"]]
    print("\nBoth smaller AND faster than zstd -1 (CPU time): %d case(s)" %
          len(wins))
    for r in wins:
        print("  %-14s echo=%d B / %.6f CPU-s (%.6f wall-s)   "
              "zstd=%d B / %.6f CPU-s (%.6f wall-s)   "
              "-%d B (%.2f%%), %.2fx faster" %
              (r["name"], r["echo_size"], r["echo_cpu_s"], r["echo_wall_s"],
               r["zstd_size"], r["zstd_cpu_s"], r["zstd_wall_s"],
               r["size_delta_bytes"], r["size_delta_pct"],
               r["cpu_speedup"]))
    print("\nRound trips: %d/%d echo OK, %d/%d zstd OK" %
          (sum(1 for r in results["corpora"] if r["echo_roundtrip_ok"]),
           len(results["corpora"]),
           sum(1 for r in results["corpora"] if r["zstd_roundtrip_ok"]),
           len(results["corpora"])))


if __name__ == "__main__":
    main()
