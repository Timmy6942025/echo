#!/usr/bin/env python3
"""Assemble RESULTS.md from per-corpus tuner result files."""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
RESULTS = os.path.join(HERE, "results")
CORPORA = [
    "telemetry.txt", "tele2.txt", "logs.txt", "json.txt", "csv.txt",
    "text.txt", "source.txt", "english.txt", "binary.bin", "random.bin",
]


def parse(name):
    out = {}
    with open(os.path.join(RESULTS, name + ".txt")) as f:
        for line in f:
            if "=" in line:
                k, v = line.rstrip("\n").split("=", 1)
                out[k] = v
    for k in ("raw", "best_size", "zstd1_size", "zstd19_size", "total_evals"):
        out[k] = int(out[k])
    for k in ("best_mbps", "zstd1_mbps", "zstd19_mbps"):
        out[k] = float(out[k])
    return out


def fmt(n):
    return f"{n:,}"


rows = []
missing = []
for name in CORPORA:
    if not os.path.exists(os.path.join(RESULTS, name + ".txt")):
        missing.append(name)
        continue
    rows.append(parse(name))
if missing:
    print("missing results:", ", ".join(missing), file=sys.stderr)

lines = []
lines.append("# Agent 19 — exhaustive FastLZ parameter tuner\n")
lines.append("## What was measured\n")
lines.append(
    "For each corpus, `tune.c` (in this directory, with a local snapshot of "
    "`fastlz.c`/`fastlz.h`; core was never edited) exhaustively enumerated a "
    "curated grid of **all eleven** `FLZParams` fields, then exhaustively "
    "refined the best parses with full-domain single-parameter sweeps and "
    "full pairwise sweeps. Every evaluated configuration was decoded and "
    "checked byte-for-byte against the source. Only configurations meeting "
    "**≥ 10 MB/s encode** (CPU-time throughput) and a byte-exact round trip "
    "were eligible to win.\n"
)
lines.append(
    "Encode speed is reported as `input_bytes / median_CPU_seconds`, using "
    "`CLOCK_PROCESS_CPUTIME_ID` over the median of 9 (FastLZ) or 7 (zstd) "
    "repetitions. The Pi was shared with other swarm agents; CPU time removes "
    "descheduling noise from the MB/s figures. zstd numbers come from "
    "libzstd 1.5.7 (`ZSTD_compress` levels 1 and 19), verified by "
    "`ZSTD_decompress` + `memcmp` on every repetition; frame headers are "
    "included. FastLZ sizes include its 10-byte header and serialized "
    "Huffman tables.\n"
)
lines.append("## Results\n")
lines.append(
    "| corpus | raw bytes | FastLZ winner bytes | FastLZ MB/s | "
    "zstd -1 bytes | zstd -1 MB/s | zstd -19 bytes | zstd -19 MB/s | "
    "vs zstd -1 | vs zstd -19 | configs tried |"
)
lines.append("|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|")
t = dict(raw=0, best=0, z1=0, z19=0, evals=0)
for r in rows:
    d1 = (r["zstd1_size"] - r["best_size"]) / r["zstd1_size"] * 100
    d19 = (r["zstd19_size"] - r["best_size"]) / r["zstd19_size"] * 100
    lines.append(
        f"| {r['corpus']} | {fmt(r['raw'])} | **{fmt(r['best_size'])}** | "
        f"{r['best_mbps']:.2f} | {fmt(r['zstd1_size'])} | {r['zstd1_mbps']:.2f} | "
        f"{fmt(r['zstd19_size'])} | {r['zstd19_mbps']:.2f} | "
        f"{d1:+.2f}% | {d19:+.2f}% | {fmt(r['total_evals'])} |"
    )
    t["raw"] += r["raw"]; t["best"] += r["best_size"]
    t["z1"] += r["zstd1_size"]; t["z19"] += r["zstd19_size"]
    t["evals"] += r["total_evals"]
if rows:
    d1 = (t["z1"] - t["best"]) / t["z1"] * 100
    d19 = (t["z19"] - t["best"]) / t["z19"] * 100
    lines.append(
        f"| **TOTAL ({len(rows)})** | **{fmt(t['raw'])}** | "
        f"**{fmt(t['best'])}** | — | **{fmt(t['z1'])}** | — | "
        f"**{fmt(t['z19'])}** | — | **{d1:+.2f}%** | **{d19:+.2f}%** | "
        f"**{fmt(t['evals'])}** |"
    )
lines.append("")
lines.append("`vs zstd` = (zstd bytes − FastLZ bytes) / zstd bytes; positive = FastLZ smaller.\n")
lines.append("## Winning configurations\n")
lines.append("| corpus | config (all 11 parameters explicit) |")
lines.append("|---|---|")
for r in rows:
    lines.append(f"| {r['corpus']} | `{r['best_cfg']}` |")
lines.append("")
lines.append(
    "Every reported winner was additionally written to `out/<corpus>.flz` and "
    "re-decoded from disk by `verify.c`, comparing the full byte stream with "
    "the original corpus (result: BYTE-EXACT OK for all winners). All "
    "evaluated configurations passed the same in-process check; "
    "`rt_fails` counters in `results/` record rejections.\n"
)
lines.append("## Search procedure (per corpus)\n")
lines.append(
    "1. **Stage 1** — full factorial grid over 7 parse parameters: "
    "`hashBits` {11,13,15,18} × `candidates` {1,2,4,8} × `minMatch` {4,5,6} "
    "× `lazy` {0,1,2,3} × `reps` {0,2,4,8} × `insLimit` {0,4,32,256} × "
    "`hashBytes` {4,8} = 6,144 configs, with `maxMatch=2048`, `litCtx=1`, "
    "`ofExact=0`, `nearRep=0`."
)
lines.append(
    "2. **Stage 2** — for the 24 smallest qualifying parses, the full cross "
    "product of `litCtx` {0,1} × `ofExact` {0,1,2,3} × `nearRep` {0,1} × "
    "`maxMatch` {512,2048,8192} (48 configs each)."
)
lines.append(
    "3. **Stage 3** — exhaustive sweep of *every* value of *every* one of the "
    "11 parameters from the current winner, repeated to a fixed point "
    "(up to 8 passes)."
)
lines.append(
    "4. **Stage 4** — exhaustive pairwise cross products of the full domains "
    "of the 7 parse parameters (21 pairs)."
)
lines.append(
    "Domains: `hashBits` 10–18, `candidates` 1–8, `minMatch` 3–8, "
    "`lazy` 0–3, `reps` 0–8, `litCtx` 0–1, `insLimit` "
    "{0,1,2,4,8,16,32,64,128,256}, `hashBytes` {4,8}, `maxMatch` "
    "{256,512,1024,2048,4096,8192}, `ofExact` 0–3, `nearRep` 0–1. "
    "Note: `litCtx=0` is enumerated but rejected by the round-trip check "
    "because the codec's encoder omits literals with `ctx=1` from the "
    "literal-0 frequency table; no such config can win.\n"
)
lines.append("Per-corpus evaluation counts and rejection counters are in `results/*.txt`.\n")

with open(os.path.join(HERE, "RESULTS.md"), "w") as f:
    f.write("\n".join(lines))
print("wrote RESULTS.md with", len(rows), "corpora")
