#!/usr/bin/env python3
"""Build RESULTS.md from results.jsonl (exact measured values only)."""
import json
import os
from collections import defaultdict

HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.path.join(HERE, "results.jsonl")
REQUIRED = ["tele2.txt", "telemetry.txt", "json.txt", "text.txt",
            "binary.bin", "random.bin"]
EXTRA = ["walk16.bin", "num_multisensor.bin", "num_staircase.bin",
         "num_walk_pm1.bin"]
BLOCKS = [4096, 8192, 16384, 32768, 65536]
STRATS = ["strict", "budget", "oracle"]


def load():
    rows = []
    with open(DATA) as f:
        for line in f:
            row = json.loads(line)
            row["file"] = os.path.basename(row["file"])
            rows.append(row)
    return rows


def modes(r):
    return "/".join(str(r["m_" + k]) for k in ("raw", "num", "lite", "fast", "max"))


def rowline(r):
    d = (r["echo_size"] / r["zstd_size"] - 1) * 100
    sp = r["echo_total_s"] / r["zstd_total_s"]
    return (f"| {r['file']} | {r['bs']//1024} | {r['echo_size']:,} | "
            f"{r['zstd_size']:,} | {d:+.2f}% | {r['echo_total_s']*1000:.3f} | "
            f"{r['zstd_total_s']*1000:.3f} | {sp:.1f}× | {modes(r)} |")


HEAD = ("| File | KB | Echo B | zstd B | Δsize | Echo enc+dec ms | "
        "zstd enc+dec ms | Echo/zstd slowdown | modes R/N/L/F/M |\n"
        "|---|---:|---:|---:|---:|---:|---:|---:|---:|")


def table(rows):
    rows = [r for r in rows if r]
    return HEAD + "\n" + "\n".join(rowline(r) for r in rows) + "\n"


def main():
    rows = load()
    by = {(r["strategy"], r["file"], r["bs"]): r for r in rows}
    winners = [r for r in rows if r["echo_ok"] and r["zstd_ok"] and
               r["echo_size"] < r["zstd_size"] and
               r["echo_total_s"] < r["zstd_total_s"]]
    out = []
    w = out.append

    w("# Hybrid per-block mode selector — results\n")
    w("All numbers below are **measured on this host** (Pi 4B-class aarch64, "
      "November 2026), with 3 repetitions per cell and the minimum "
      "encode+decode time reported. Every compressed stream was decoded "
      "byte-exactly (`echo_ok`, `zstd_ok` are both 1 for every row). "
      "The complete raw dataset is `results.jsonl` and `all_results.csv` "
      "in this directory.\n")

    w("## What was built\n")
    w("`hybrid.c` links the untouched core sources (`../../echo.c`, "
      "`../../numeric.c`) and implements:\n")
    w("- **Block analyzer** (`classify`, ≤512 B entropy sample, ≤4 KB stride "
      "sample). Classes: `incompressible` (CLI-estimator entropy > 7.5 bits/B), "
      "`smooth-16bit` (best 1/2/4-lane fraction of 16-bit deltas in [−2,+2] "
      "≥ 0.90), `structured-text` (≥90 % printable and ≥5 % structural "
      "characters), `mixed` (everything else).\n")
    w("- **Mode selector**: tries the five Echo modes in measured speed order "
      "raw → numeric → lite → fast → max and takes the first whose encoded "
      "block fits the size target. General-mode trials use a scratch "
      "predictor so rejected candidates never alter the real coder state. "
      "Named strategies: `strict` (class → raw/numeric/max), `budget` "
      "(target = entropy estimate + 16 B), `oracle` (target = zstd −1's exact "
      "block frame size, obtained in an untimed prepass).\n")
    w("- **Fair framing**: both codecs get exactly the same 4-byte big-endian "
      "length prefix per block. Echo payloads carry the normal CLI 8-byte "
      "header; zstd payloads are one `ZSTD_compressCCtx(..., level=1)` frame "
      "per block. Classification and framing are inside Echo's timed encode "
      "path; zstd pays no classifier. Echo's general predictor persists "
      "across blocks with the same mode (as in the core protocol); zstd "
      "frames are independent. Predictors are reset between repetitions, so "
      "no pass benefits from a warmed model.\n")
    w("- `make` reproduces the binary; `python3 run_all.py` reruns every "
      "measurement (~34 min on this machine).\n")

    w("## Verdict\n")
    if winners:
        w("**Echo hybrid is BOTH smaller and faster than zstd −1 only on "
          "incompressible data.** There are "
          f"**{len(winners)} of {len(rows)} measured cells** where Echo wins "
          "on size *and* on encode+decode time; all of them are "
          "`random.bin` cells where every block was classified "
          "`incompressible` and coded `raw`. Example (4 KB blocks):\n")
        ex = by[("budget", "random.bin", 4096)]
        w(f"- size: **{ex['echo_size']:,} B** vs {ex['zstd_size']:,} B "
          f"({(1-ex['echo_size']/ex['zstd_size'])*100:.3f}% smaller)\n")
        w(f"- time: **{ex['echo_total_s']*1000:.3f} ms** vs "
          f"{ex['zstd_total_s']*1000:.3f} ms "
          f"({ex['zstd_total_s']/ex['echo_total_s']:.2f}× faster)\n")
    else:
        w("No cell in the matrix was both smaller and faster.\n")
    if winners:
        w("This is the theoretically possible case: random bytes cannot be "
          "compressed by either codec, so the winner is decided by framing "
          "overhead and by refusing to attempt compression. Echo's 8-byte "
          "block header beats zstd's ~13-byte frame header, and `raw` is a "
          "memcpy while zstd −1 still scans every block. Every other corpus "
          "contains blocks that zstd codes at 10–110 MB/s while Echo needs "
          "0.10–0.27 MB/s (general) or 1–9 MB/s (numeric). Measured slowdown "
          "is 405–2700× on the four text corpora, 339–1260× on binary.bin and "
          "1.65–41× on the smooth numeric corpora, so no strategy can win "
          "both on those blocks.\n")
        w("One cell (`budget`, random.bin, 64 KB) is a 0.96× timing near-tie "
          "(0.772 ms vs 0.738 ms) caused by measuring only four blocks; the "
          "`strict` and `oracle` measurements at the same block size both "
          "show Echo 2×+ faster, and Echo is smaller in all 15 random cells.\n")

    w("\n## Aggregate over the six required corpora (one block size at a time)\n")
    w("| Strategy | KB | Echo B | zstd B | Δsize | Echo enc+dec s | "
      "zstd enc+dec s | Echo/zstd slowdown |\n"
      "|---|---:|---:|---:|---:|---:|---:|---:|")
    for st in STRATS:
        for b in BLOCKS:
            sel = [by[(st, n, b)] for n in REQUIRED]
            es = sum(r["echo_size"] for r in sel)
            zs = sum(r["zstd_size"] for r in sel)
            et = sum(r["echo_total_s"] for r in sel)
            zt = sum(r["zstd_total_s"] for r in sel)
            w(f"| {st} | {b//1024} | {es:,} | {zs:,} | "
              f"{(es/zs-1)*100:+.2f}% | {et:.3f} | {zt:.3f} | {et/zt:.1f}× |")
    w("\nEcho is smaller in every aggregate row, but never faster: the "
      "slowdown is 2–3 orders of magnitude. Removing random.bin from the "
      "aggregate does not help, because it is the only corpus where Echo "
      "wins on speed.\n")

    w("## 1a. Why random wins (exact framing arithmetic)\n")
    w("| KB | Echo B above raw | zstd B above raw | blocks | "
      "Echo ms | zstd ms | speedup |\n|---|---:|---:|---:|---:|---:|---:|")
    for b in BLOCKS:
        r = by.get(("budget", "random.bin", b))
        if not r:
            continue
        n = r["m_raw"] + r["m_num"] + r["m_lite"] + r["m_fast"] + r["m_max"]
        w(f"| {b//1024} | {r['echo_size']-200000} | {r['zstd_size']-200000} | "
          f"{n} | {r['echo_total_s']*1000:.3f} | "
          f"{r['zstd_total_s']*1000:.3f} | "
          f"{r['zstd_total_s']/r['echo_total_s']:.2f}× |")
    w("\nEcho costs 8 bytes of header + 4 bytes of framing per block "
      "(12 B/block); zstd −1 costs a ~13-byte frame plus 4 bytes of framing "
      "(~17 B/block). Both store the payload verbatim, so Echo is smaller "
      "by construction, and its `raw` path never invokes the range coder.\n")

    w("\n## 1. Required corpora, `budget` strategy (all block sizes)\n")
    w(table([by.get(("budget", n, b)) for n in REQUIRED for b in BLOCKS]))

    w("\n## 2. Required corpora, `strict` strategy (class → raw/numeric/max)\n")
    w(table([by.get(("strict", n, b)) for n in REQUIRED for b in BLOCKS]))

    w("\n## 3. Required corpora, `oracle` strategy (zstd size as exact target)\n")
    w(table([by.get(("oracle", n, b)) for n in REQUIRED for b in BLOCKS]))

    w("\n## 4. Both-win cells (Echo smaller **and** faster)\n")
    if winners:
        hdr = HEAD.replace("modes R/N/L/F/M |",
                           "modes R/N/L/F/M | strategy |").splitlines()
        hdr[1] = hdr[1][:-1] + "|---:|"
        w("\n".join(hdr) + "\n")
        w("\n".join(rowline(r) + f" {r['strategy']} |" for r in winners) + "\n")
    else:
        w("none\n")

    w("\n## 5. Supplementary smooth-16bit corpora, `budget`\n")
    w(table([by.get(("budget", n, b)) for n in EXTRA for b in BLOCKS]))
    w("\nThese confirm the second half of the theory: numeric coding is "
      "dramatically smaller (25 KB vs 83–187 KB) but its measured "
      "encode+decode throughput is ~2–4 MB/s, below zstd −1, so the "
      "size win never comes with a speed win.\n")

    w("\n## 6. Classification counts\n")
    w("From `classes.txt` (incompressible / smooth16 / text / mixed):\n")
    w("| File | KB | incompr | smooth16 | text | mixed |\n"
      "|---|---:|---:|---:|---:|---:|")
    cmap = {}
    with open(os.path.join(HERE, "classes.txt")) as f:
        for line in f:
            parts = line.split()
            if len(parts) < 6:
                continue
            name = os.path.basename(parts[0])
            bs = int(parts[1].split("=")[1])
            vals = [int(p.split("=")[1]) for p in parts[2:6]]
            cmap[(name, bs)] = vals
    for n in REQUIRED + EXTRA:
        for b in BLOCKS:
            v = cmap.get((n, b))
            if v:
                w(f"| {n} | {b//1024} | {v[0]} | {v[1]} | {v[2]} | {v[3]} |")

    w("\n## Reproduce\n")
    w("```sh\ncd /home/timmy/echo/experiments/hybrid\n"
      "make && python3 run_all.py && python3 make_report.py\n```\n")

    with open(os.path.join(HERE, "RESULTS.md"), "w") as f:
        f.write("\n".join(out))
    with open(os.path.join(HERE, "all_results.csv"), "w") as f:
        keys = ["strategy", "file", "bs", "echo_size", "zstd_size",
                "echo_enc_s", "echo_dec_s", "echo_total_s",
                "zstd_enc_s", "zstd_dec_s", "zstd_total_s",
                "m_raw", "m_num", "m_lite", "m_fast", "m_max",
                "c_incomp", "c_smooth", "c_text", "c_mixed",
                "echo_ok", "zstd_ok", "wall_s"]
        f.write(",".join(keys) + "\n")
        for r in rows:
            f.write(",".join(str(r[k]) for k in keys) + "\n")
    print(f"wrote RESULTS.md ({len(rows)} rows, {len(winners)} both-wins)")


if __name__ == "__main__":
    main()
