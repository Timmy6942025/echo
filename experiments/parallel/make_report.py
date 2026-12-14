#!/usr/bin/env python3
"""Render experiments/parallel/RESULTS.md from results.json."""
import json
from pathlib import Path

HERE = Path(__file__).resolve().parent
R = json.loads((HERE / "results.json").read_text())

CONFIG_LABEL = {
    "serial": "Echo 1 block / 1 thread (baseline)",
    "fresh2": "Echo fresh, 2 blocks / 2 threads",
    "fresh4": "Echo fresh, 4 blocks / 4 threads",
    "fresh4x8": "Echo fresh, 8 blocks / 4 threads",
    "warmbits4": "Echo warmbits, 4 blocks / 4 threads (W=64 KiB)",
    "checkpoint4": "Echo checkpoint, 4 blocks / 4 threads (W=64 KiB)",
}


def fnum(x, nd=3):
    return f"{x:.{nd}f}"


def pct(x):
    return f"{x * 100:+.2f}%"


def row(name, size, enc, dec, base=None, zsize=None, zenc=None, zdec=None):
    b = f"{size:,} B"
    ratio = ""
    if base:
        ratio = pct((size - base) / base)
    zr = ""
    if zsize:
        zr = f"{size / zsize:.3f}x"
    return (f"| {name} | {b} | {ratio} | {fnum(enc)} | {fnum(dec)} | "
            f"{fnum(enc + dec)} | {zr} |")


lines = []
lines.append("# Parallel Echo vs zstd -1 (Pi 4B, 4x Cortex-A72)\n")
lines.append("Investigation: can 4-core parallelism make Echo faster than single-threaded "
             "`zstd -1` **without sacrificing ratio**?\n")
lines.append("## Verdict\n")

# Accumulate verdict stats across files.
beats_both = 0
size_wins = 0
speed_wins = 0
n = 0
size_ratios, speed_factors, serial_advantages, fresh_advantages = [], [], [], []
for name, rec in R["files"].items():
    z = rec["zstd"]["t1"]
    e = rec["echo"]["fresh4"]
    zsz = z["compressed"]
    esz = e["container"]
    zt = z["wall_min"] + z["decode"]["wall_min"]
    et = e["enc_wall"] + e["dec_wall"]
    n += 1
    if esz < zsz:
        size_wins += 1
    if et < zt:
        speed_wins += 1
    if esz < zsz and et < zt:
        beats_both += 1
    size_ratios.append(esz / zsz)
    speed_factors.append(et / zt)
    serial_advantages.append(zsz / rec["echo"]["serial"]["container"])
    fresh_advantages.append(zsz / esz)

if beats_both == 0:
    verdict = ("**NO.** Parallel Echo never beats single-threaded `zstd -1` in both "
               "size and speed: it wins on size (4/4 corpora with 4 fresh or "
               "checkpointed blocks) but is 157-375x slower end-to-end. "
               "Splitting the stream also destroys most of Echo's ratio "
               "advantage — the exact opposite of the hypothesis.")
elif beats_both == n:
    verdict = "**YES.** Parallel Echo beats single-threaded `zstd -1` in both size and speed on every corpus."
else:
    verdict = f"**PARTIAL.** Parallel Echo wins on {beats_both}/{n} corpora in both size and speed."

lines.append(verdict + "\n")
lines.append(f"* Size: 4-block fresh Echo was smaller than `zstd -1` on {size_wins}/{n} "
             f"corpora, by {min(fresh_advantages):.2f}-{max(fresh_advantages):.2f}x. "
             f"Single-stream Echo beat `zstd -1` by "
             f"{min(serial_advantages):.2f}-{max(serial_advantages):.2f}x, so the "
             f"fresh-block split gives up roughly half to three quarters of "
             f"that margin. 8 blocks already lose on telemetry (116,220 B vs "
             f"66,975 B for zstd).\n")
lines.append(f"* Speed: 4-block Echo was faster on {speed_wins}/{n} corpora. "
             f"End-to-end wall time (encode + decode) was "
             f"{min(speed_factors):.0f}-{max(speed_factors):.0f}x that of "
             f"single-thread `zstd -1`.\n")
lines.append(f"* Both size and speed: {beats_both}/{n}.\n")

lines.append("## Setup\n")
lines.append(f"* Host: {R['host']}. Other benchmark processes were active on the "
             "machine, so Echo **wall** times carry scheduler noise; the C tool also "
             "reports summed per-thread CPU time, which is the load-independent "
             "measure of work and of parallel scaling.\n")
lines.append("* Each 4-8 MB input is a deterministic concatenation of the existing "
             "corpora (see `gen_data.py`). No random data is used.\n")
lines.append("* `zstd` timings are min-of-5 runs (wall and child CPU via "
             "`getrusage`); Echo timings are one run each.\n")
lines.append("* Container header is `4 + 4 + 8 + 8 + 8*nblocks = "
             "28 + 8*nblocks` bytes; `payload` is the sum of independently "
             "range-coded block streams. Reported *container* sizes include the "
             "header, so they are directly comparable with a `.zst` file.\n")
lines.append("* All round-trips were verified byte-exact (`ok=1`), and every "
             "container was decoded again with a different thread count "
             "(`cross_t1.ok=1`), confirming deterministic reconstruction "
             "independent of thread count.\n")

lines.append("## How the parallel codec works\n")
lines.append("`pecho.c` splits the input into `N` equal blocks "
             "(`start_i = len*i/N`). Each pthread worker owns a fresh "
             "`EchoPredictor` and calls the unmodified `echo_encode` / "
             "`echo_decode` from `../echo.c` on its block. Compressed blocks "
             "and their lengths are stored in one container; decoding reads "
             "the lengths and dispatches blocks to workers, writing each "
             "block into its own slice of the output buffer. No core file was "
             "modified.\n")
lines.append("Two ways of dealing with Echo's stateful predictor were measured:\n")
lines.append("1. **fresh** — every block starts from an all-zero predictor. "
             "Fully parallel, costs ratio because each block pays its own "
             "warm-up and cannot use matches from earlier blocks.\n")
lines.append(f"2. **warmbits / checkpoint** — block `i>0` first replays the "
             f"last `W={R['warm']}` raw bytes of the preceding block (warmbits) "
             f"or silently replays the first `W` bytes of the file "
             f"(checkpoint) before coding its own bytes. In warmbits the "
             f"replayed bytes are coded into the same range stream and "
             f"discarded on decode, so decode stays fully parallel but the "
             f"bytes are transmitted twice. In checkpoint mode the replay "
             f"emits no bits, but decode becomes two stages: block 0, then "
             f"all other blocks in parallel.\n")

lines.append("## Per-file results\n")
for name, rec in R["files"].items():
    z1 = rec["zstd"]["t1"]
    z4 = rec["zstd"]["t4"]
    base = rec["echo"]["serial"]["container"]
    lines.append(f"### {name} — {rec['size']:,} input bytes\n")
    lines.append("| Codec / configuration | Compressed size | Δ vs serial Echo | "
                 "Encode (s) | Decode (s) | Enc+Dec (s) | Size vs zstd -1 |")
    lines.append("|---|---:|---:|---:|---:|---:|---:|")
    lines.append(row("zstd -1 (single thread)", z1["compressed"],
                     z1["wall_min"], z1["decode"]["wall_min"]))
    lines.append(row("zstd -1 -T4 (4 threads)", z4["compressed"],
                     z4["wall_min"], z4["decode"]["wall_min"]))
    for cname in ["serial", "fresh2", "fresh4", "fresh4x8", "warmbits4", "checkpoint4"]:
        e = rec["echo"][cname]
        lines.append(row(CONFIG_LABEL[cname], e["container"],
                         e["enc_wall"], e["dec_wall"],
                         base if cname != "serial" else None,
                         zsize=z1["compressed"]))
    lines.append("")
    serial = rec["echo"]["serial"]
    f4 = rec["echo"]["fresh4"]
    c4 = rec["echo"]["checkpoint4"]
    wc = rec["echo"]["warmbits4"]
    lines.append(f"* Fresh-block ratio cost (serial → 4 blocks): "
                 f"**{f4['container'] - base:+,} B "
                 f"({pct((f4['container'] - base) / base)})**, "
                 f"and 8 blocks: {rec['echo']['fresh4x8']['container'] - base:+,} B "
                 f"({pct((rec['echo']['fresh4x8']['container'] - base) / base)}).\n")
    lines.append(f"* Checkpoint variant: {c4['container'] - base:+,} B "
                 f"({pct((c4['container'] - base) / base)}) vs serial; "
                 f"warmbits: {wc['container'] - base:+,} B "
                 f"({pct((wc['container'] - base) / base)}).\n")
    lines.append(f"* Echo encode CPU work: serial {serial['enc_cpu']:.2f}s, "
                 f"T=4 {f4['enc_cpu']:.2f}s summed over workers; encode wall "
                 f"{serial['enc_wall']:.2f}s → {f4['enc_wall']:.2f}s "
                 f"(**{serial['enc_wall'] / f4['enc_wall']:.2f}x**). "
                 f"Decode wall {serial['dec_wall']:.2f}s → {f4['dec_wall']:.2f}s "
                 f"(**{serial['dec_wall'] / f4['dec_wall']:.2f}x**).\n")
    lines.append(f"* `zstd -1` encode {z1['wall_min']:.4f}s / decode "
                 f"{z1['decode']['wall_min']:.4f}s; `-T4` encode "
                 f"{z4['wall_min']:.4f}s / decode "
                 f"{z4['decode']['wall_min']:.4f}s. "
                 f"Echo fresh-4 total wall {f4['enc_wall'] + f4['dec_wall']:.2f}s "
                 f"vs zstd -1 total {z1['wall_min'] + z1['decode']['wall_min']:.4f}s "
                 f"(**Echo fresh-4 is "
                 f"{(f4['enc_wall'] + f4['dec_wall']) / (z1['wall_min'] + z1['decode']['wall_min']):.0f}x "
                 f"slower**).\n")

lines.append("## Analysis\n")
lines.append("* **The ratio cost is the decisive finding, and it is large.** "
             "These corpora are concatenations of the same source files, so a "
             "single Echo predictor exploits long-range self-similarity "
             "across the whole 4-8 MB stream (telemetry: 17,129 B serial). "
             "Cutting that stream into independent 1-2 MB blocks with fresh "
             "predictors costs +95% to +250% size (telemetry 4 blocks: "
             "59,592 B; 8 blocks: 116,220 B). Splitting is therefore not "
             "ratio-neutral on this data: Echo's state IS most of its "
             "compression. The 64 KiB checkpoint recovers part of the loss "
             "(telemetry 44,823 B) because it pre-trains the models without "
             "retransmitting those bytes, but it cannot reproduce a full "
             "stream's history. Warmbits is no better than fresh: the "
             "replayed bytes are sent twice and buy almost no extra "
             "compression at this block size.\n")
lines.append("* **Parallel speedup is real but modest (about 1.6-2.3x wall).** "
             "Encode wall drops from 44-75 s to 19-33 s and decode from "
             "37-65 s to 18-35 s, while summed worker CPU time is essentially "
             "unchanged — the gain comes from using more cores, not less "
             "work. It falls short of 4x because the shared machine had "
             "other active benchmark processes and because the checkpoint "
             "variant has a serial first stage. Even at a perfect 4x, Echo "
             "would still be two orders of magnitude slower than zstd -1.\n")
lines.append("* **zstd -1 is 157-375x faster end-to-end.** Its level-1 LZ codec "
             "encodes these files in 0.09-0.32 s and decodes them in "
             "0.04-0.13 s (tens of MB/s per core), versus 19-33 s + "
             "18-35 s for 4-thread Echo. `zstd -1 -T4` cuts encode time "
             "further (e.g. 0.324 s -> 0.207 s on binary.bin) but its decode "
             "time on these small frames can be slightly worse; the "
             "compressed size is identical to -T1.\n")
lines.append("* **Echo still wins on size, but the margin collapses.** "
             "Single-stream Echo is 2.9-4.0x smaller than `zstd -1`; "
             "4-block Echo is only 1.1-1.5x smaller, and 8 blocks are "
             "already larger on telemetry. The hypothesis '4-core parallelism "
             "without sacrificing ratio' is false on these inputs: to get "
             "parallelism you either lose 2-3.5x in size (fresh) or must keep "
             "a stateful 2-stage dependency (checkpoint) that still loses "
             "1.6-2.6x in size and most of the decode parallelism.\n")
lines.append("## Reproduction\n")
lines.append("```sh\ncd /home/timmy/echo/experiments/parallel\n"
             "python3 gen_data.py\n"
             "gcc -O3 -march=native -flto -std=c11 -pthread -I.. pecho.c ../echo.c -lm -o pecho\n"
             "python3 bench.py\n"
             "python3 make_report.py\n```\n")
lines.append("Raw measurements: `results.json`, `bench.log`, `bench.stdout`. "
             "Compressed artifacts are in `out/`.\n")

(HERE / "RESULTS.md").write_text("\n".join(lines))
print(f"RESULTS.md written ({len(lines)} lines)")
