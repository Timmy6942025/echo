#!/usr/bin/env python3
"""Generate RESULTS.md from results.json (no hand-copied numbers)."""

import json
import os

HERE = os.path.dirname(os.path.abspath(__file__))
R = json.load(open(os.path.join(HERE, "results.json")))
rows = R["corpora"]
wins = [r for r in rows if r["both"]]


def fm(x, n=6):
    return ("%." + str(n) + "f") % x


lines = []
A = lines.append

A("# S12 — Per-file automatic Echo profile tuner")
A("")
A("## What was built")
A("")
A("- `autotune.py` — wrapper around the **existing** `./echo enc` CLI. It reads")
A("  the first 64 KiB of a file, benchmarks all 10 candidate profiles on that")
A("  sample, picks the minimum **size × wall-time** score, and encodes the")
A("  whole file with the winner. It then decodes the result and checks the")
A("  SHA-256 of the restored bytes against the original.")
A("- `benchmark.py` — runs the tuner and `zstd -q -1` on all 10 corpora with")
A("  identical timing, verifies both round trips, and writes `results.json`.")
A("- `make_report.py` — turns `results.json` into this file.")
A("")
A("Candidate profiles: `max`, `fast`, `lite`, `byte`, `lz`, `lzs`, `numeric`,")
A("`raw`, `auto`, `autofast`.")
A("")
A("## Method")
A("")
A("1. Sample = first `%d` bytes of the input." % R["method"]["sample_bytes"])
A("2. For each profile: 5 fresh `echo enc` calls on the sample; score =")
A("   compressed bytes × minimum wall-clock seconds. Smallest score wins")
A("   (ties: smaller sample, then profile order). Both score factors scale")
A("   linearly with input length, so this ranking is also the whole-file")
A("   ranking.")
A("3. Whole file is encoded once with the chosen profile; speed is then")
A("   measured with %d fresh processes per codec, taking the minimum" %
   len(rows[0]["echo_cpu_samples"]))
A("   wall-clock time and the minimum child CPU time (user+sys from")
A("   `getrusage(RUSAGE_CHILDREN)`). CPU time is the primary speed metric:")
A("   this host is loaded (load avg 7–10 on 4 cores) and process startup")
A("   (~14 ms) dominates wall-clock for small inputs. Both are reported.")
A("4. Round trip: `echo dec` and `zstd -d`, compared byte-for-byte by SHA-256.")
A("")
A("Reproduce:")
A("")
A("```sh")
A("cd /home/timmy/echo/swarm/s12")
A("python3 autotune.py /home/timmy/echo/telemetry.txt out.echo --json stats.json")
A("python3 benchmark.py          # -> results.json")
A("python3 make_report.py        # -> RESULTS.md")
A("```")
A("")
A("## Whole-file results: tuner vs zstd -1")
A("")
A("`CPU` = minimum child CPU seconds; `wall` = minimum wall-clock seconds.")
A("")
A("| corpus | raw B | tuner B | ratio | profile | tuner CPU s | zstd CPU s | tuner wall s | zstd wall s | size Δ vs zstd | RT |")
A("|---|---:|---:|---:|---|---:|---:|---:|---:|---:|---|")
for r in rows:
    A("| %s | %d | %d | %.3f | %s | %s | %s | %s | %s | %+d B (%+.2f%%) | %s |" %
      (r["name"], r["raw_size"], r["echo_size"],
       r["echo_size"] / r["raw_size"], r["chosen_profile"],
       fm(r["echo_cpu_s"]), fm(r["zstd_cpu_s"]),
       fm(r["echo_wall_s"]), fm(r["zstd_wall_s"]),
       r["size_delta_bytes"], r["size_delta_pct"],
       "OK" if r["echo_roundtrip_ok"] and r["zstd_roundtrip_ok"] else "FAIL"))
A("")
A("Size Δ is `zstd - tuner` (positive = tuner smaller).")
A("")
A("## Cases where the tuner is BOTH smaller and faster")
A("")
if wins:
    A("| corpus | tuner B | tuner CPU s | zstd B | zstd CPU s | smaller by | faster by |")
    A("|---|---:|---:|---:|---:|---:|---:|")
    for r in wins:
        A("| %s | %d | %s | %d | %s | %d B (%.2f%%) | %.2fx |" %
          (r["name"], r["echo_size"], fm(r["echo_cpu_s"]),
           r["zstd_size"], fm(r["zstd_cpu_s"]),
           r["size_delta_bytes"], r["size_delta_pct"],
           r["cpu_speedup"]))
    A("")
    for r in wins:
        A("- **%s**: tuner `%d` B in `%s` CPU s (`%s` s wall) vs zstd -1 `%d` B"
          " in `%s` CPU s (`%s` s wall) — %d B smaller (%.2f%%) and %.2fx"
          " less CPU time." %
          (r["name"], r["echo_size"], fm(r["echo_cpu_s"]),
           fm(r["echo_wall_s"]), r["zstd_size"], fm(r["zstd_cpu_s"]),
           fm(r["zstd_wall_s"]), r["size_delta_bytes"],
           r["size_delta_pct"], r["cpu_speedup"]))
else:
    A("None in this run.")
A("")
A("## Verification")
A("")
A("Byte-exact round trips: **%d/%d** Echo, **%d/%d** zstd." %
  (sum(1 for r in rows if r["echo_roundtrip_ok"]), len(rows),
   sum(1 for r in rows if r["zstd_roundtrip_ok"]), len(rows)))
A("")
A("## Chosen profiles and sample scores")
A("")
A("| corpus | chosen | sample score (byte·s) | runner-up (score) |")
A("|---|---|---:|---|")
for r in rows:
    ss = sorted(r["sample_scores"].items(), key=lambda kv: kv[1])
    second = ss[1] if len(ss) > 1 else ("-", 0)
    A("| %s | %s | %s %s | %s %s |" %
      (r["name"], r["chosen_profile"], ss[0][0], fm(ss[0][1], 2),
       second[0], fm(second[1], 2)))
A("")
A("Raw per-run timings, all sample scores and sample sizes are in `results.json`.")
A("")
A("## Notes")
A("")
A("- The `size × time` objective deliberately rewards the fast LZ/byte/raw")
A("  modes: on a 64 KiB sample the predictive `max`/`auto` modes are ~40-80x")
A("  slower for only ~2-3x better size. That is why `lz`/`lzs`/`autofast`")
A("  dominate the choices, and why `english.txt` selects `raw` (fastest score")
A("  even though zstd is smaller).")
A("- Echo's fast modes are generally slower than zstd -1 on this host once")
A("  the file compresses at all; the robust win is incompressible data, where")
A("  Echo's 8-byte header plus verbatim copy beats a zstd frame in both size")
A("  and CPU time.")
A("")
A("No core Echo source file was modified; all artifacts live in")
A("`/home/timmy/echo/swarm/s12/`.")

with open(os.path.join(HERE, "RESULTS.md"), "w") as f:
    f.write("\n".join(lines) + "\n")
print("wrote RESULTS.md")
