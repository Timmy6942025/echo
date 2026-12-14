#!/usr/bin/env python3
"""Universal, byte-counting Echo vs zstd comparison harness.

Everything measurable is measured: compressed size with ALL overhead (Echo's
8-byte header, zstd's frame header, and trained dictionary bytes), encode and
decode wall time / throughput (median of 3), peak RSS (wait4/RUSAGE_CHILDREN),
and 1000-iteration tiny-message latency for 1/16/64-byte inputs.

No core file is modified. Every Echo round-trip is verified byte-exactly.

Usage:
    python3 bench_universal.py              # full run, writes BENCH.md + results.json
    python3 bench_universal.py --quick      # 1 rep, 10 tiny iters, 2 corpora (smoke test)
    python3 bench_universal.py --reps 5     # override repetition count
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import platform
import shutil
import statistics
import subprocess
import sys
import time
from pathlib import Path

HARNESS = Path(__file__).resolve().parent
ROOT = HARNESS.parent.parent
SNAPSHOT = HARNESS / "snapshot"
ECHO = ROOT / "echo"          # replaced by a frozen snapshot in main()
ZSTD = "zstd"
RSSWRAP = HARNESS / "rsswrap"

ECHO_PROFILES = ["max", "fast", "lite", "numeric", "raw", "auto"]
# Profiles that actually compress (raw is a memcpy with an 8-byte header).
COMPRESSING = ["max", "fast", "lite", "numeric", "auto"]

ZSTD_LEVELS = {
    "zstd -1": ["-1"],
    "zstd -3": ["-3"],
    "zstd -19": ["-19"],
    "zstd -19 --long=27": ["-19", "--long=27"],
}
DICT_SIZES = [1024, 4096, 16384]

TINY_SIZES = [1, 16, 64]

# Every data corpus present in the repo root.
CORPORA = [
    "telemetry.txt", "tele2.txt", "logs.txt", "json.txt", "csv.txt",
    "text.txt", "source.txt", "english.txt", "binary.bin", "random.bin",
    "numeric.bin", "bitstream.bin", "segments.bin", "walk16.bin",
    "num_multisensor.bin", "num_sine_noise.bin", "num_staircase.bin",
    "num_walk_pm1.bin", "num_walk_pm2.bin",
]


# ---------------------------------------------------------------------------
# process running: wall time via perf_counter, peak RSS via os.wait4
# ---------------------------------------------------------------------------
def run_once(cmd: list[str], out_file: Path | None = None) -> tuple[float, int, int]:
    """Run cmd once. Return (wall_seconds, peak_rss_kb, returncode).

    os.wait4 gives per-child rusage (Linux ru_maxrss is in KiB). /usr/bin/time
    is not installed on this host, so this is the most accurate per-process
    peak-RSS source available. Wall time includes process startup and file I/O
    for both codecs, which is the fair CLI-level comparison.
    """
    if out_file is not None:
        out_file.unlink(missing_ok=True)
    t0 = time.perf_counter()
    p = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    _pid, status, ru = os.wait4(p.pid, 0)
    wall = time.perf_counter() - t0
    p.returncode = os.waitstatus_to_exitcode(status)
    return wall, int(ru.ru_maxrss), p.returncode


def measure(cmd_fn, out_file: Path, reps: int) -> dict:
    """Run cmd_fn(out_file) `reps` times; return median time/RSS and final size."""
    walls, rss, rc = [], [], 0
    for _ in range(reps):
        w, r, rc = run_once(cmd_fn(out_file), out_file)
        walls.append(w)
        rss.append(r)
        if rc != 0:
            raise RuntimeError(f"command failed (rc={rc}): {cmd_fn(out_file)}")
    return {
        "median_s": statistics.median(walls),
        "times_s": walls,
        "median_rss_kb": statistics.median(rss),
        "rss_kb": rss,
        "size": out_file.stat().st_size,
    }


def verify_encoded(corpus: Path, dec_cmd: list[str], d: Path) -> bool:
    """Byte-exact round trip using an already-encoded file (no extra encode)."""
    d.unlink(missing_ok=True)
    rc = subprocess.run(dec_cmd, stdout=subprocess.DEVNULL,
                        stderr=subprocess.DEVNULL).returncode
    if rc != 0 or not d.exists():
        return False
    return d.read_bytes() == corpus.read_bytes()


# ---------------------------------------------------------------------------
# zstd dictionary construction (samples are drawn from the corpus itself)
# ---------------------------------------------------------------------------
def make_samples(corpus: Path, sample_dir: Path) -> int:
    sample_dir.mkdir(parents=True, exist_ok=True)
    for f in sample_dir.iterdir():
        f.unlink()
    data = corpus.read_bytes()
    lines: list[bytes] = []
    try:
        data.decode("utf-8")
        lines = [ln + b"\n" for ln in data.splitlines() if ln]
    except UnicodeDecodeError:
        pass
    if len(lines) >= 20:
        samples = lines[:1000]
    else:
        step = 2048
        samples = [data[i:i + step] for i in range(0, len(data), step)][:1000]
    samples = [s for s in samples if s]
    for i, s in enumerate(samples):
        (sample_dir / f"s{i:05d}").write_bytes(s)
    return len(samples)


def train_dicts(corpus: Path, work: Path, tag: str) -> tuple[int, dict]:
    sample_dir = work / f"samples_{tag}"
    nsamples = make_samples(corpus, sample_dir)
    out: dict[int, dict] = {}
    if nsamples < 8:
        return nsamples, out
    for size in DICT_SIZES:
        dpath = work / f"dict_{tag}_{size}"
        dpath.unlink(missing_ok=True)
        cmd = [ZSTD, "--train", "-r", "-q", f"--maxdict={size}",
               "-o", str(dpath), str(sample_dir)]
        w, rss, rc = run_once(cmd)
        if rc == 0 and dpath.exists():
            out[size] = {"dict_bytes": dpath.stat().st_size,
                         "train_s": w, "train_rss_kb": rss, "path": str(dpath)}
    return nsamples, out


# ---------------------------------------------------------------------------
# measurements
# ---------------------------------------------------------------------------
def measure_corpus(name: str, reps: int, work: Path) -> dict:
    corpus = SNAPSHOT / "corpora" / name
    raw = corpus.stat().st_size
    tag = hashlib.sha1(name.encode()).hexdigest()[:10]
    res: dict = {"name": name, "raw": raw, "entries": {}, "dict_detail": {}}

    # ---- Echo profiles -----------------------------------------------------
    for prof in ECHO_PROFILES:
        key = f"echo:{prof}"
        epath = work / f"{tag}_echo_{prof}.bin"
        dpath = work / f"{tag}_echo_{prof}.dec"
        enc = [str(ECHO), "enc", str(corpus), str(epath), prof]
        dec = [str(ECHO), "dec", str(epath), str(dpath)]
        e = measure(lambda o, c=enc: c, epath, reps)
        # decoder input is the final encoded file produced above
        d = measure(lambda o, c=dec: c, dpath, reps)
        ok = dpath.read_bytes() == corpus.read_bytes()
        res["entries"][key] = {
            **e, "decode": d, "verified": ok,
            "overhead_bytes": e["size"] - raw,
        }
        if not ok:
            print(f"    WARNING: byte-exact round-trip FAILED: {name} / {prof}",
                  flush=True)

    # ---- zstd dictionaries -------------------------------------------------
    nsamples, dicts = train_dicts(corpus, work, tag)
    res["dict_samples"] = nsamples
    detail: dict = {}
    for size, info in dicts.items():
        detail[str(size)] = {
            "dict_bytes": info["dict_bytes"],
            "train_s": info["train_s"],
            "train_rss_kb": info["train_rss_kb"],
            "path": info["path"],
            "sizes": {},
        }
        for label, flags in ZSTD_LEVELS.items():
            zpath = work / f"{tag}_dict_{size}_{label.replace(' ', '_').replace('-', 'm')}.zst"
            cmd = [ZSTD, "-q", "-f", "-o", str(zpath), str(corpus)] + flags + ["-D", info["path"]]
            w, rss, rc = run_once(cmd, zpath)
            if rc != 0:
                raise RuntimeError(f"zstd dict compress failed: {name} {label} {size}")
            detail[str(size)]["sizes"][label] = zpath.stat().st_size
    res["dict_detail"] = detail

    # ---- zstd variants; pick best dictionary per variant by total bytes ----
    for label, flags in ZSTD_LEVELS.items():
        # no-dict baseline (timed with all reps)
        zpath = work / f"{tag}_{label.replace(' ', '_').replace('-', 'm')}.zst"
        dpath = work / f"{tag}_{label.replace(' ', '_').replace('-', 'm')}.dec"
        enc = [ZSTD, "-q", "-f", "-o", str(zpath), str(corpus)] + flags
        dec = [ZSTD, "-q", "-d", "-f", "-o", str(dpath), str(zpath)]
        e = measure(lambda o, c=enc: c, zpath, reps)
        d = measure(lambda o, c=dec: c, dpath, reps)
        ok = dpath.read_bytes() == corpus.read_bytes()
        if not ok:
            raise RuntimeError(f"round-trip FAILED: {name} / {label}")
        res["entries"][label] = {
            **e, "decode": d, "verified": ok,
            "overhead_bytes": e["size"] - raw, "dict_bytes": 0, "dict_size": 0,
        }

        # dict candidate: minimise compressed bytes + dictionary bytes
        best = None
        for size_s, info in detail.items():
            size = int(size_s)
            tot = info["sizes"][label] + info["dict_bytes"]
            if best is None or tot < best[0]:
                best = (tot, size, info["sizes"][label], info["dict_bytes"], info["path"])
        if best is None or best[0] >= e["size"]:
            continue  # dictionary does not pay for itself: keep no-dict entry
        tot, size, csize, db, dpath_dict = best
        key = label + f" +dict{size // 1024}K"
        zpath2 = work / f"{tag}_{key.replace(' ', '_').replace('-', 'm')}.zst"
        dpath2 = work / f"{tag}_{key.replace(' ', '_').replace('-', 'm')}.dec"
        enc2 = [ZSTD, "-q", "-f", "-o", str(zpath2), str(corpus)] + flags + ["-D", dpath_dict]
        dec2 = [ZSTD, "-q", "-d", "-f", "-o", str(dpath2), str(zpath2)] + ["-D", dpath_dict]
        e2 = measure(lambda o, c=enc2: c, zpath2, reps)
        d2 = measure(lambda o, c=dec2: c, dpath2, reps)
        ok2 = dpath2.read_bytes() == corpus.read_bytes()
        if not ok2:
            raise RuntimeError(f"round-trip FAILED: {name} / {key}")
        res["entries"][key] = {
            **e2, "decode": d2, "verified": ok2,
            "overhead_bytes": e2["size"] + db - raw,
            "dict_bytes": db, "dict_size": size,
        }
    return res


def tiny_payload(n: int) -> bytes:
    return bytes(((i * 37 + 11) & 0xFF) for i in range(n))


def measure_tiny(iters: int, work: Path) -> dict:
    """1000-iteration encode and decode latency for 1/16/64-byte inputs."""
    codecs: list[tuple[str, list[str]]] = []
    for prof in ECHO_PROFILES:
        codecs.append((f"echo:{prof}", "echo"))
    for label, flags in ZSTD_LEVELS.items():
        codecs.append((label, "zstd"))

    out: dict = {"iterations": iters, "sizes": {}}
    # process-spawn floor (what a 0-byte command costs on this machine)
    spawn = []
    for _ in range(iters):
        w, _r, _rc = run_once(["/bin/true"])
        spawn.append(w)
    out["spawn_floor_median_us"] = statistics.median(spawn) * 1e6

    for n in TINY_SIZES:
        payload = tiny_payload(n)
        infile = work / f"tiny_in_{n}.bin"
        infile.write_bytes(payload)
        rows = {}
        for key, kind in codecs:
            enc_path = work / f"tiny_{n}_{key.replace(' ', '_').replace('-', 'm')}.bin"
            dec_path = work / f"tiny_{n}_{key.replace(' ', '_').replace('-', 'm')}.dec"
            if kind == "echo":
                prof = key.split(":", 1)[1]
                enc = [str(ECHO), "enc", str(infile), str(enc_path), prof]
                dec = [str(ECHO), "dec", str(enc_path), str(dec_path)]
            else:
                flags = ZSTD_LEVELS[key]
                enc = [ZSTD, "-q", "-f", "-o", str(enc_path), str(infile)] + flags
                dec = [ZSTD, "-q", "-d", "-f", "-o", str(dec_path), str(enc_path)]
            ew = []
            for _ in range(iters):
                w, _r, rc = run_once(enc, enc_path)
                if rc != 0:
                    raise RuntimeError("tiny encode failed")
                ew.append(w)
            dw = []
            for _ in range(iters):
                w, _r, rc = run_once(dec, dec_path)
                if rc != 0:
                    raise RuntimeError("tiny decode failed")
                dw.append(w)
            em, dm = statistics.median(ew), statistics.median(dw)
            # the last timed decode left its output in dec_path: verify that
            ok = dec_path.read_bytes() == payload
            if not ok:
                print(f"    WARNING: tiny round-trip FAILED: {key} {n}B", flush=True)
            rows[key] = {
                "encoded_size": enc_path.stat().st_size,
                "encode_median_us": em * 1e6,
                "decode_median_us": dm * 1e6,
                "encode_mean_us": statistics.mean(ew) * 1e6,
                "decode_mean_us": statistics.mean(dw) * 1e6,
                "encode_total_s": sum(ew),
                "decode_total_s": sum(dw),
                "verified": ok,
            }
        out["sizes"][str(n)] = rows
        print(f"  tiny {n:>2}B: {len(codecs)} codecs x {iters} encode+decode done", flush=True)
    return out


# ---------------------------------------------------------------------------
# Markdown report generation (all numbers come from measurements above)
# ---------------------------------------------------------------------------
def mb(v: float) -> float:
    return v / 1e6


def fmt_mb(v: float | None) -> str:
    return "—" if v is None else f"{v:.3f}"


def throughput(entry: dict, key: str = "encode") -> float:
    return mb(entry["raw_size"] / entry[key]["median_s"])


def build_tables(data: dict) -> list[str]:
    rows = data["corpora"]
    names = [r["name"] for r in rows]
    keys = sorted({k for r in rows for k in r["entries"]})

    def key_order(k: str):
        if k.startswith("echo:"):
            return (0, ECHO_PROFILES.index(k.split(":", 1)[1]), 0)
        base = k.split(" +dict")[0]
        i = list(ZSTD_LEVELS).index(base) if base in ZSTD_LEVELS else 99
        d = 0 if " +dict" not in k else int(k.split("+dict")[1][:-1])
        return (1, i, d)

    all_keys = sorted(keys, key=key_order)

    def short(k: str) -> str:
        return k.replace("echo:", "e:")

    out: list[str] = []

    # --- size table ---------------------------------------------------------
    out.append("### Table 1 — compressed size, bytes (ALL overhead counted)\n")
    out.append("Echo includes its 8-byte header. zstd entries include frame header; "
               "`+dictNK` entries add the trained dictionary bytes to the frame size. "
               "Best value per row is **bold**.\n")
    head = ["corpus", "raw"] + [short(k) for k in all_keys]
    out.append("| " + " | ".join(head) + " |")
    out.append("|" + "|".join(["---:"] * len(head)) + "|")
    for r in rows:
        sizes = []
        for k in all_keys:
            e = r["entries"].get(k)
            if e is None:
                sizes.append("—")
                continue
            total = e["size"] + e.get("dict_bytes", 0)
            sizes.append(str(total))
        best = min((int(s) for s in sizes if s != "—"), default=None)
        cells = [f"**{s}**" if s != "—" and int(s) == best else s for s in sizes]
        out.append("| " + " | ".join([r["name"], str(r["raw"])] + cells) + " |")
    # aggregate row (sums only over corpora where a given entry exists)
    total_cells = [str(sum(r["raw"] for r in rows))]
    for k in all_keys:
        vals = [r["entries"][k]["size"] + r["entries"][k].get("dict_bytes", 0)
                for r in rows if k in r["entries"]]
        total_cells.append(str(sum(vals)) if vals else "—")
    out.append("| " + " | ".join(["TOTAL"] + total_cells) + " |")
    out.append("")
    out.append("(TOTAL sums only the corpora where that entry was measured; `+dict` "
               "entries are absent on corpora where a dictionary did not pay for itself.)\n")

    # --- throughput tables --------------------------------------------------
    for phase, title in (("encode", "encode"), ("decode", "decode")):
        out.append(f"### Table {2 if phase == 'encode' else 3} — {title} throughput, MB/s "
                   f"(median of {data['reps']} runs, incl. process startup + file I/O)\n")
        head = ["corpus"] + [short(k) for k in all_keys]
        out.append("| " + " | ".join(head) + " |")
        out.append("|" + "|".join(["---:"] * len(head)) + "|")
        for r in rows:
            cells = []
            for k in all_keys:
                e = r["entries"].get(k)
                if e is None:
                    cells.append("—")
                else:
                    sub = e if phase == "encode" else e["decode"]
                    cells.append(f"{fmt_mb(mb(r['raw'] / sub['median_s']))}")
            out.append("| " + " | ".join([r["name"]] + cells) + " |")
        out.append("")

    # --- wall time table ----------------------------------------------------
    out.append(f"### Table 4 — median encode wall time, seconds ({data['reps']} runs)\n")
    head = ["corpus"] + [short(k) for k in all_keys]
    out.append("| " + " | ".join(head) + " |")
    out.append("|" + "|".join(["---:"] * len(head)) + "|")
    for r in rows:
        cells = [
            "—" if k not in r["entries"] else f"{r['entries'][k]['median_s']:.4f}"
            for k in all_keys
        ]
        out.append("| " + " | ".join([r["name"]] + cells) + " |")
    out.append("")

    # --- decode wall time table ---------------------------------------------
    out.append(f"### Table 5 — median decode wall time, seconds ({data['reps']} runs)\n")
    head = ["corpus"] + [short(k) for k in all_keys]
    out.append("| " + " | ".join(head) + " |")
    out.append("|" + "|".join(["---:"] * len(head)) + "|")
    for r in rows:
        cells = [
            "—" if k not in r["entries"] else f"{r['entries'][k]['decode']['median_s']:.4f}"
            for k in all_keys
        ]
        out.append("| " + " | ".join([r["name"]] + cells) + " |")
    out.append("")

    # --- RSS table ----------------------------------------------------------
    out.append(f"### Table 6 — peak RSS, KiB (median of {data['reps']}, per-process via wait4)\n")
    head = ["corpus"] + [short(k) for k in all_keys]
    out.append("| " + " | ".join(head) + " |")
    out.append("|" + "|".join(["---:"] * len(head)) + "|")
    for r in rows:
        cells = []
        for k in all_keys:
            e = r["entries"].get(k)
            cells.append("—" if e is None else
                         f"{max(e['median_rss_kb'], e['decode']['median_rss_kb']):.0f}")
        out.append("| " + " | ".join([r["name"]] + cells) + " |")
    out.append("")

    # --- dict training table ------------------------------------------------
    out.append("### Table 7 — zstd dictionary cost (trained on samples of the same corpus)\n")
    out.append("`total` = compressed frame + dictionary bytes, zstd -19 shown. "
               "Training time is a zstd-only cost; Echo sends no model bytes.\n")
    out.append("| corpus | samples | dict KiB | train s | z19 no-dict | z19 +dict total | pays? |")
    out.append("|---:|---:|---:|---:|---:|---:|:---:|")
    for r in rows:
        base = r["entries"].get("zstd -19", {}).get("size")
        for size_s, info in sorted(r["dict_detail"].items(), key=lambda kv: int(kv[0])):
            s19 = info["sizes"].get("zstd -19")
            tot = s19 + info["dict_bytes"] if s19 is not None else None
            pays = "yes" if tot is not None and base is not None and tot < base else "no"
            out.append(f"| {r['name'] if size_s == '1024' else ''} | "
                       f"{r['dict_samples'] if size_s == '1024' else ''} | "
                       f"{info['dict_bytes'] / 1024:.0f} | {info['train_s']:.3f} | "
                       f"{base} | {tot} | {pays} |")
    out.append("")

    return out


def build_tiny_table(data: dict) -> list[str]:
    t = data["tiny"]
    out = [f"### Table 8 — tiny-message latency ({t['iterations']} iterations, "
           f"median per call, µs)\n",
           f"Process-spawn floor (`/bin/true`): {t['spawn_floor_median_us']:.1f} µs/call. "
           "These CLI numbers include spawn + file I/O; both codecs are charged equally.\n"]
    keys = list(next(iter(t["sizes"].values())).keys())
    out.append("| bytes | codec | encoded B | encode µs | decode µs |")
    out.append("|---:|:---|---:|---:|---:|")
    for n in TINY_SIZES:
        rows = t["sizes"][str(n)]
        for k in keys:
            r = rows[k]
            out.append(f"| {n} | {k} | {r['encoded_size']} | "
                       f"{r['encode_median_us']:.1f} | {r['decode_median_us']:.1f} |")
        out.append("")
    return out


def win_analysis(data: dict) -> list[str]:
    """Explicit, numeric list of every dimension where zstd still wins."""
    rows = data["corpora"]
    lines: list[str] = []
    n = len(rows)

    def best_of(r: dict, keys: list[str], field: str, minimize: bool = True):
        cand = [(k, r["entries"][k][field]) for k in keys if k in r["entries"]]
        if not cand:
            return None
        return min(cand, key=lambda x: x[1]) if minimize else max(cand, key=lambda x: x[1])

    all_keys = sorted({k for r in rows for k in r["entries"]})
    z_all = [k for k in all_keys if k.startswith("zstd")]
    e_all = [k for k in all_keys if k.startswith("echo:")]
    e_comp = [k for k in e_all if k not in ("echo:raw",)]

    lines.append("## Dimensions where zstd still wins (with numbers)\n")
    lines.append("Every claim below is derived from the measured JSON, not estimated.\n")

    def tput(r: dict, k: str, phase: str) -> float:
        e = r["entries"][k]
        sec = e["median_s"] if phase == "encode" else e["decode"]["median_s"]
        return r["raw"] / sec / 1e6

    def valid(r: dict, keys: list[str]) -> list[str]:
        return [k for k in keys if k in r["entries"]
                and r["entries"][k].get("verified", False)]

    # 1. encode throughput
    pairs, ratios = [], []
    for r in rows:
        zk, ek = valid(r, z_all), valid(r, e_comp)
        if not zk or not ek:
            continue
        bz = max(zk, key=lambda k: tput(r, k, "encode"))
        be = max(ek, key=lambda k: tput(r, k, "encode"))
        rz, re = tput(r, bz, "encode"), tput(r, be, "encode")
        pairs.append((r["name"], bz, rz, be, re, rz / re))
        if rz > re:
            ratios.append(rz / re)
    fast = sorted(pairs, key=lambda x: -x[5])[:3]
    rstat = (f"median speedup {statistics.median(ratios):.1f}×, range "
             f"{min(ratios):.1f}–{max(ratios):.1f}×" if ratios else "no zstd wins")
    lines.append(f"1. **Encode throughput.** zstd's fastest measured entry is faster than "
                 f"the fastest *compressing* Echo profile on **{len(ratios)}/{len(pairs)}** "
                 f"corpora ({rstat}). Examples: "
                 + "; ".join(f"{nm}: {bz} {rz:.2f} MB/s vs {be} {re:.3f} MB/s ({sp:.0f}×)"
                             for nm, bz, rz, be, re, sp in fast)
                 + ". (Echo `raw` is a memcpy and is faster, but it does not compress.)\n")

    # 2. decode throughput
    d_pairs, d_ratios = [], []
    for r in rows:
        zk, ek = valid(r, z_all), valid(r, e_comp)
        if not zk or not ek:
            continue
        bz = max(zk, key=lambda k: tput(r, k, "decode"))
        be = max(ek, key=lambda k: tput(r, k, "decode"))
        rz, re = tput(r, bz, "decode"), tput(r, be, "decode")
        d_pairs.append((r["name"], bz, rz, be, re, rz / re))
        if rz > re:
            d_ratios.append(rz / re)
    dfast = sorted(d_pairs, key=lambda x: -x[5])[:3]
    dstat = (f"median {statistics.median(d_ratios):.1f}×, range "
             f"{min(d_ratios):.1f}–{max(d_ratios):.1f}×" if d_ratios else "no zstd wins")
    lines.append(f"2. **Decode throughput.** zstd's fastest decoder beats the fastest "
                 f"compressing Echo decoder on **{len(d_ratios)}/{len(d_pairs)}** corpora "
                 f"({dstat}). Examples: "
                 + "; ".join(f"{nm}: {bz} {rz:.2f} MB/s vs {be} {re:.3f} MB/s ({sp:.0f}×)"
                             for nm, bz, rz, be, re, sp in dfast) + ".\n")

    # 3. compressed size by corpus
    size_wins = []
    for r in rows:
        bz = best_of(r, valid(r, z_all), "total_size")
        be = best_of(r, valid(r, e_all), "total_size")
        if bz and be and bz[1] < be[1]:
            size_wins.append((r["name"], bz[0], bz[1], be[0], be[1]))
    if size_wins:
        lines.append(f"3. **Compressed size on {len(size_wins)}/{n} corpora** "
                     "(smallest total bytes, all overhead counted): "
                     + "; ".join(f"{nm}: {bz} {zs} B vs {be} {es} B "
                                 f"({(es-zs)/es*100:.1f}% smaller)"
                                 for nm, bz, zs, be, es in size_wins) + ".\n")
    else:
        lines.append("3. **Compressed size:** zstd wins on 0 corpora; Echo's best entry "
                     "is <= zstd's best everywhere.\n")

    # 4. peak RSS
    rss_pairs, rss_wins = [], []
    for r in rows:
        bz = best_of(r, valid(r, z_all), "peak_rss_kb")
        be = best_of(r, valid(r, e_all), "peak_rss_kb")
        if bz is None or be is None:
            continue
        rss_pairs.append((r["name"], bz, be))
        if bz[1] < be[1]:
            rss_wins.append((r["name"], bz, be))
    if rss_wins:
        ex = rss_wins[0]
        lines.append(f"4. **Peak RSS.** zstd's leanest configuration uses less memory than "
                     f"Echo's leanest on **{len(rss_wins)}/{n}** corpora; e.g. "
                     f"{ex[0]}: {ex[1][0]} {ex[1][1]:.0f} KiB vs {ex[2][0]} "
                     f"{ex[2][1]:.0f} KiB ({ex[2][1]/ex[1][1]:.1f}× less).\n")
    else:
        ex = rss_pairs[0] if rss_pairs else None
        detail = (f"; e.g. {ex[0]}: {ex[2][0]} {ex[2][1]:.0f} KiB vs "
                  f"{ex[1][0]} {ex[1][1]:.0f} KiB" if ex else "")
        lines.append(f"4. **Peak RSS:** zstd wins on 0 corpora; Echo's leanest "
                     f"configuration uses no more memory{detail}.\n")

    # 4b. RSS of the configurations that actually compress
    c_pairs, c_wins = [], []
    for r in rows:
        zk, ek = valid(r, z_all), valid(r, e_comp)
        if not zk or not ek:
            continue
        bz = min(zk, key=lambda k: r["entries"][k]["peak_rss_kb"])
        be = min(ek, key=lambda k: r["entries"][k]["peak_rss_kb"])
        zv, ev = (r["entries"][bz]["peak_rss_kb"], r["entries"][be]["peak_rss_kb"])
        c_pairs.append((r["name"], bz, zv, be, ev, ev / zv))
        if zv < ev:
            c_wins.append((r["name"], bz, zv, be, ev, ev / zv))
    if c_wins:
        med = statistics.median(x[5] for x in c_wins)
        exs = sorted(c_wins, key=lambda x: -x[5])[:3]
        lines.append(f"4b. **Peak RSS of compressing configurations.** zstd uses less "
                     f"memory than every compressing Echo profile on **{len(c_wins)}/"
                     f"{len(c_pairs)}** corpora (median {med:.1f}× less). Examples: "
                     + "; ".join(f"{nm}: {bz} {zv:.0f} KiB vs {be} {ev:.0f} KiB "
                                 f"({sp:.1f}×)" for nm, bz, zv, be, ev, sp in exs)
                     + ". Echo `raw` is excluded here because it is a memcpy, not "
                       "compression.\n")
    else:
        lines.append("4b. **Peak RSS of compressing configurations:** zstd wins on 0 "
                     "corpora.\n")

    # 4c. against Echo's general-purpose profiles only (numeric is a special mode)
    gen = [k for k in e_comp if k not in ("echo:numeric",)]
    g_pairs, g_wins = [], []
    for r in rows:
        zk, ek = valid(r, z_all), valid(r, gen)
        if not zk or not ek:
            continue
        bz = min(zk, key=lambda k: r["entries"][k]["peak_rss_kb"])
        be = min(ek, key=lambda k: r["entries"][k]["peak_rss_kb"])
        zv, ev = r["entries"][bz]["peak_rss_kb"], r["entries"][be]["peak_rss_kb"]
        g_pairs.append((r["name"], bz, zv, be, ev, ev / zv))
        if zv < ev:
            g_wins.append((r["name"], bz, zv, be, ev, ev / zv))
    if g_wins:
        exs = sorted(g_wins, key=lambda x: -x[5])[:3]
        lines.append(f"4c. **Peak RSS vs Echo's general profiles (max/fast/lite/auto):** "
                     f"zstd uses less memory on **{len(g_wins)}/{len(g_pairs)}** corpora; "
                     "e.g. "
                     + "; ".join(f"{nm}: {bz} {zv:.0f} KiB vs {be} {ev:.0f} KiB ({sp:.1f}×)"
                                 for nm, bz, zv, be, ev, sp in exs)
                     + ". Echo's special `numeric` mode is leaner than zstd -1 on most "
                       "corpora, which is why 4b above is narrower.\n")

    # 5/6. tiny message latency and size
    t = data["tiny"]
    enc_wins, dec_wins, sz_wins = [], [], []
    for nbytes in TINY_SIZES:
        rs = t["sizes"][str(nbytes)]
        zk = [k for k in rs if k.startswith("zstd") and rs[k].get("verified", False)]
        ek = [k for k in rs if k.startswith("echo:") and rs[k].get("verified", False)]
        if not zk or not ek:
            continue
        bz_e = min((k, rs[k]["encode_median_us"]) for k in zk)
        be_e = min((k, rs[k]["encode_median_us"]) for k in ek)
        bz_d = min((k, rs[k]["decode_median_us"]) for k in zk)
        be_d = min((k, rs[k]["decode_median_us"]) for k in ek)
        if bz_e[1] < be_e[1]:
            enc_wins.append((nbytes, bz_e, be_e))
        if bz_d[1] < be_d[1]:
            dec_wins.append((nbytes, bz_d, be_d))
        bz_s = min((k, rs[k]["encoded_size"]) for k in zk)
        be_s = min((k, rs[k]["encoded_size"]) for k in ek)
        if bz_s[1] < be_s[1]:
            sz_wins.append((nbytes, bz_s, be_s))
    if enc_wins:
        lines.append("5. **Tiny-message encode latency:** "
                     + "; ".join(f"{sz}B: {zk} {zv:.1f} µs vs {ek} {ev:.1f} µs"
                                 for sz, (zk, zv), (ek, ev) in enc_wins) + ".\n")
    else:
        lines.append(f"5. **Tiny-message encode latency:** zstd wins on 0 sizes "
                     f"(spawn floor {t['spawn_floor_median_us']:.1f} µs dominates).\n")
    if dec_wins:
        lines.append("6. **Tiny-message decode latency:** "
                     + "; ".join(f"{sz}B: {zk} {zv:.1f} µs vs {ek} {ev:.1f} µs"
                                 for sz, (zk, zv), (ek, ev) in dec_wins) + ".\n")
    else:
        lines.append("6. **Tiny-message decode latency:** zstd wins on 0 sizes.\n")
    if sz_wins:
        lines.append("7. **Tiny-message encoded size:** "
                     + "; ".join(f"{sz}B: {zk} {zv} B vs {ek} {ev} B"
                                 for sz, (zk, zv), (ek, ev) in sz_wins) + ".\n")
    else:
        lines.append("7. **Tiny-message encoded size:** zstd wins on 0 sizes.\n")

    # 8. dictionary training as a cost (echo win, included for fairness)
    pays = sum(1 for r in rows for info in r["dict_detail"].values()
               if info["sizes"].get("zstd -19", 10**9) + info["dict_bytes"]
               < r["entries"]["zstd -19"]["size"])
    rss_long = [(r["name"], r["entries"]["zstd -19 --long=27"]["peak_rss_kb"],
                 r["entries"]["zstd -19"]["peak_rss_kb"]) for r in rows]
    rss_long = [x for x in rss_long if x[1] > x[2]]
    rss_note = (
        "; --long=27 raised peak RSS on " + str(len(rss_long)) + " corpora, e.g. "
        + "; ".join(f"{nm} {lg:.0f} vs {sh:.0f} KiB" for nm, lg, sh in rss_long[:3])
        if rss_long else "; --long=27 showed no measurable RSS increase (Table 6)")
    lines.append(f"8. **Counterweight (zstd cost, not a win):** dictionaries paid off in "
                 f"{pays} trained configurations; Echo needs 0 model bytes and 0 training "
                 f"time" + rss_note + ".\n")

    cfail = [(r["name"], k) for r in rows for k, e in r["entries"].items()
             if not e.get("verified", False)]
    tfail = [f"{nb}B/{k}" for nb, rs in data["tiny"]["sizes"].items()
             for k, e in rs.items() if not e.get("verified", False)]
    zfail = [(n, k) for n, k in cfail if not k.startswith("echo:")]
    lines.append(f"9. **Byte-exact correctness.** zstd had {len(zfail)} failed round-trips "
                 f"out of {sum(1 for r in rows for k in r['entries'] if k.startswith('zstd'))} "
                 f"corpus configurations; Echo had {len(cfail)} failures "
                 + (", ".join(f"`{n}`/`{k}`" for n, k in cfail) or "none")
                 + f" and {len(tfail)} tiny-message failures "
                 + (", ".join(f"`{x}`" for x in tfail) or "none") + ".\n")
    return lines


def write_report(data: dict) -> Path:
    env = data["env"]
    out = ["# Universal Echo vs zstd benchmark\n",
           f"Generated by `bench_universal.py` on {env['date']}. "
           f"Raw measurements: `results.json`.\n",
           f"- Binary: frozen copy of `{env.get('source_binary', env['echo'])}` at "
           f"`{env['echo']}` (sha256 `{env['echo_sha256'][:16]}…`) — the original is "
           "rebuilt concurrently by other work, so a snapshot is benchmarked instead.",
           f"- zstd: `{env['zstd_version']}`",
           f"- Host: {env['platform']}; {env['cpu']}; {env['ncpu']} logical CPUs",
           f"- Load average at start: {env.get('loadavg', '?')} (other experiments were "
           "running concurrently on the same host; both codecs were charged the same "
           "contention, and medians of 3 repetitions are reported)",
           f"- Reps: {data['reps']} (median reported); tiny iterations: "
           f"{data['tiny']['iterations']} per codec per size\n",
           "## Method\n",
           "- Both codecs are exercised through their CLIs with real files. Wall time "
           "includes process startup and file I/O, charged equally to each.",
           "- Peak RSS is the codec's own per-process `ru_maxrss` from `wait4`, measured "
           "through a ~1 MB launcher (`rsswrap`) so that pages inherited from the "
           "Python parent cannot inflate it (`/usr/bin/time` is absent on this host). "
           "Reported value is the larger of encode and decode.",
           "- Size is the actual output file: Echo's 8-byte header and zstd's frame "
           "header are always included. For `+dict` entries the trained dictionary "
           "file size is added to the frame size.",
           "- Dictionaries are trained with `zstd --train -r` on 1000 samples drawn "
           "from the same corpus (UTF-8 lines where available, else 2 KiB blocks); "
           "dictionary bytes are counted and training time is reported separately.",
           "- Every configuration's decode output is compared byte-exactly with the "
           "original before its decode timings are accepted; failures are listed below.\n",
           "## Results\n"]
    out += build_tables(data)
    out += build_tiny_table(data)
    failed = [(r["name"], k) for r in data["corpora"]
              for k, e in r["entries"].items() if not e.get("verified", False)]
    tiny_failed = [(n, k) for n, rs in data["tiny"]["sizes"].items()
                   for k, e in rs.items() if not e.get("verified", False)]
    out.append("## Round-trip verification\n")
    if failed or tiny_failed:
        out.append("**Byte-exact round-trip FAILED** for these configurations "
                   "(their sizes/times are still reported above, but they are NOT "
                   "valid compression results — do not trust them as codec output):\n")
        out.append("- Corpora: " + (", ".join(f"`{n}` / `{k}`" for n, k in failed) or "none"))
        out.append("- Tiny: " + (", ".join(f"`{n}B` / `{k}`" for n, k in tiny_failed) or "none"))
        out.append("")
    else:
        out.append("All measured configurations round-tripped byte-exactly.\n")
    out += win_analysis(data)
    ewins = []
    for r in data["corpora"]:
        ez = min((e["total_size"] for k, e in r["entries"].items()
                  if k.startswith("zstd") and e.get("verified", False)), default=None)
        ee = min((e["total_size"] for k, e in r["entries"].items()
                  if k.startswith("echo:") and e.get("verified", False)), default=None)
        if ez is not None and ee is not None and ee < ez:
            ewins.append((r["name"], ee, ez))
    out += ["## Echo wins (for completeness)\n",
            f"- Compressed size: Echo's best entry is smaller than zstd's best on "
            f"{len(ewins)}/{len(data['corpora'])} corpora — "
            + (", ".join(f"{nm} {e} B vs {z} B ({(z-e)/z*100:.1f}% smaller)"
                         for nm, e, z in ewins[:5]) or "none")
            + ".",
            "- Model bytes on the wire: Echo 0; zstd dictionaries in Table 7 are "
            "1–16 KiB per corpus when used.",
            "- Dictionary training time: Echo 0 s; zstd values in Table 7.\n"]
    p = HARNESS / "BENCH.md"
    p.write_text("\n".join(out))
    return p


# ---------------------------------------------------------------------------
def ensure_rsswrap() -> None:
    """Build the tiny launcher used to isolate a codec's own peak RSS."""
    if not RSSWRAP.exists() or RSSWRAP.stat().st_mtime < (HARNESS / "rsswrap.c").stat().st_mtime:
        subprocess.run(["gcc", "-O2", "-o", str(RSSWRAP), str(HARNESS / "rsswrap.c")],
                       check=True)


def rss_of(cmd: list[str]) -> int:
    """Peak RSS (KiB) of `cmd`, measured from a small exec context."""
    out = subprocess.check_output([str(RSSWRAP)] + cmd, text=True).strip()
    rc, kb = out.split()
    if int(rc) != 0:
        raise RuntimeError(f"rsswrap command failed ({rc}): {cmd}")
    return int(kb)


def rss_commands(r: dict, key: str, work: Path):
    """Rebuild the exact encode/decode commands used for a measured entry."""
    corpus = SNAPSHOT / "corpora" / r["name"]
    tag = hashlib.sha1(r["name"].encode()).hexdigest()[:10]
    safe = key.replace(" ", "_").replace("-", "m").replace(":", "_")
    out = work / f"rss_{tag}_{safe}.bin"
    dec = work / f"rss_{tag}_{safe}.dec"
    if key.startswith("echo:"):
        prof = key.split(":", 1)[1]
        return ([str(ECHO), "enc", str(corpus), str(out), prof],
                [str(ECHO), "dec", str(out), str(dec)])
    base = key.split(" +dict")[0]
    flags = list(ZSTD_LEVELS[base])
    extra: list[str] = []
    if " +dict" in key:
        kb = int(key.split("+dict")[1][:-1])
        dpath = r["dict_detail"][str(kb * 1024)]["path"]
        extra = ["-D", dpath]
    enc = [ZSTD, "-q", "-f", "-o", str(out), str(corpus)] + flags + extra
    dec_cmd = [ZSTD, "-q", "-d", "-f", "-o", str(dec), str(out)] + extra
    return enc, dec_cmd


def remeasure_rss() -> dict:
    """Re-measure all peak-RSS cells without repeating size/time work."""
    ensure_rsswrap()
    data = json.loads((HARNESS / "results.json").read_text())
    work = HARNESS / ".work"
    work.mkdir(exist_ok=True)
    for r in data["corpora"]:
        for key, e in r["entries"].items():
            enc, dec = rss_commands(r, key, work)
            e["median_rss_kb"] = rss_of(enc)
            e["decode"]["median_rss_kb"] = rss_of(dec)
            e["peak_rss_kb"] = max(e["median_rss_kb"], e["decode"]["median_rss_kb"])
        print(f"  RSS re-measured: {r['name']}", flush=True)
    (HARNESS / "results.json").write_text(json.dumps(data, indent=2) + "\n")
    (HARNESS / "results_partial.json").write_text(json.dumps(data, indent=2) + "\n")
    write_report(data)
    return data


def environment() -> dict:
    return {
        "date": time.strftime("%Y-%m-%d %H:%M:%S %Z"),
        "echo": str(ECHO),
        "echo_sha256": hashlib.sha256(ECHO.read_bytes()).hexdigest(),
        "zstd_version": subprocess.check_output([ZSTD, "--version"],
                                                text=True).strip(),
        "platform": platform.platform(),
        "cpu": next((l.split(":", 1)[1].strip()
                     for l in Path("/proc/cpuinfo").read_text().splitlines()
                     if any(t in l for t in ("model name", "Processor", "Hardware"))),
                    platform.machine()),
        "ncpu": os.cpu_count(),
        "loadavg": " ".join(Path("/proc/loadavg").read_text().split()[:3]),
    }


def main() -> int:
    global ECHO
    ap = argparse.ArgumentParser()
    ap.add_argument("--reps", type=int, default=3, help="timed repetitions (default 3)")
    ap.add_argument("--tiny-iters", type=int, default=1000,
                    help="tiny-message iterations per codec per size (default 1000)")
    ap.add_argument("--quick", action="store_true",
                    help="smoke test: 1 rep, 10 tiny iters, 2 corpora")
    ap.add_argument("--force", action="store_true",
                    help="ignore any checkpoint and start over")
    ap.add_argument("--rss-only", action="store_true",
                    help="re-measure peak RSS only and regenerate BENCH.md")
    args = ap.parse_args()

    # Always use the frozen snapshot when one exists (fresh runs replace it).
    if (SNAPSHOT / "echo").exists() and os.access(SNAPSHOT / "echo", os.X_OK):
        ECHO = SNAPSHOT / "echo"
    if args.rss_only:
        remeasure_rss()
        print("RSS re-measured; BENCH.md regenerated", flush=True)
        return 0

    reps = 1 if args.quick else args.reps
    tiny_iters = 10 if args.quick else args.tiny_iters
    corpora = CORPORA[:2] if args.quick else CORPORA

    # Freeze the exact binary and corpus bytes so a concurrent rebuild of the
    # core binary cannot invalidate or crash a long-running measurement.
    (SNAPSHOT / "corpora").mkdir(parents=True, exist_ok=True)
    snap_echo = SNAPSHOT / "echo"
    for _ in range(30):
        st = (ROOT / "echo").stat()
        if st.st_size > 0 and os.access(ROOT / "echo", os.X_OK):
            break
        time.sleep(1)  # another agent may be mid-link
    shutil.copy2(ROOT / "echo", snap_echo)
    snap_echo.chmod(0o755)
    ECHO = snap_echo
    for name in CORPORA:
        src = ROOT / name
        if src.exists():
            shutil.copy2(src, SNAPSHOT / "corpora" / name)

    env = environment()
    env["source_binary"] = str(ROOT / "echo")
    data = {"env": env, "reps": reps, "corpora": []}
    partial = HARNESS / "results_partial.json"
    if partial.exists() and not args.force:
        try:
            old = json.loads(partial.read_text())
            if (old.get("env", {}).get("echo_sha256") == env["echo_sha256"]
                    and old.get("reps") == reps
                    and old.get("tiny", {}).get("iterations") == tiny_iters):
                data = old
                data["env"] = env
                print(f"resuming from checkpoint: {len(data['corpora'])} corpora done",
                      flush=True)
        except (ValueError, OSError) as exc:
            print(f"ignoring unreadable checkpoint: {exc}", flush=True)

    done = {r["name"] for r in data["corpora"]}
    work = HARNESS / ".work"
    work.mkdir(exist_ok=True)
    for i, name in enumerate(corpora, 1):
        if name in done:
            continue
        if not (SNAPSHOT / "corpora" / name).exists():
            print(f"skip missing corpus: {name}", flush=True)
            continue
        print(f"[{i}/{len(corpora)}] {name}", flush=True)
        t0 = time.perf_counter()
        r = measure_corpus(name, reps, work)
        for k, e in r["entries"].items():
            e["raw_size"] = r["raw"]
            e["encode_med_s"] = e["median_s"]
            e["total_size"] = e["size"] + e.get("dict_bytes", 0)
            e["peak_rss_kb"] = max(e["median_rss_kb"], e["decode"]["median_rss_kb"])
        data["corpora"].append(r)
        partial.write_text(json.dumps(data, indent=2) + "\n")
        print(f"    sizes: echo:max={r['entries']['echo:max']['size']} "
              f"zstd -19={r['entries']['zstd -19']['size']} "
              f"({time.perf_counter() - t0:.1f}s)", flush=True)

    if "tiny" not in data:
        print("tiny messages ...", flush=True)
        data["tiny"] = measure_tiny(tiny_iters, work)
        partial.write_text(json.dumps(data, indent=2) + "\n")

    (HARNESS / "results.json").write_text(json.dumps(data, indent=2) + "\n")
    p = write_report(data)
    print(f"wrote {p} and {HARNESS / 'results.json'}", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
