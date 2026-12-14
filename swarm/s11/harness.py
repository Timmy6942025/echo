#!/usr/bin/env python3
"""Independent verification + benchmark harness for Echo profiles vs zstd.

Audit role only: measures, never modifies, the codecs or corpora. Core files
are read once and snapshotted into ./corpora and ./echo before measurement.

Measured for every (corpus, codec) cell:
  * encoded size in bytes (every overhead byte counted: Echo 8-byte header,
    zstd frame header, encplz 1-byte thread prefix)
  * encode wall time -> throughput in MB/s (median of N reps)
  * decode wall time -> throughput in MB/s (median of N reps)
  * peak RSS in KiB for both encode and decode (os.wait4 / ru_maxrss)
  * byte-exact round-trip status for every repeat

Every single-threaded run is pinned to one fixed core; zstd -T4 is pinned to
all four cores. The harness process itself is pinned to core 0 and codecs are
pinned to core 1 (single-thread), so the Python driver does not compete with
the process it is timing.

Usage:
    python3 harness.py                 # 10 reps, 19 corpora, 15 codec configs
    python3 harness.py --reps 3 --quick  # smoke test on 2 corpora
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

HERE = Path(__file__).resolve().parent
ECHO = HERE / "echo"
CORPORA_DIR = HERE / "corpora"
WORK = HERE / "work"
RESULTS = HERE / "raw_results.json"
LOG = HERE / "run.log"
ZSTD = "zstd"

# The 19 corpora enumerated in SPEC.md §8.4 and bench_universal.py — i.e. every
# data corpus in the repository root. research/classes/data is a separate
# research dataset (up to 20 MB) and is not part of this canonical corpus set.
CORPORA = [
    "telemetry.txt", "tele2.txt", "logs.txt", "json.txt", "csv.txt",
    "text.txt", "source.txt", "english.txt", "binary.bin", "random.bin",
    "numeric.bin", "bitstream.bin", "segments.bin", "walk16.bin",
    "num_multisensor.bin", "num_sine_noise.bin", "num_staircase.bin",
    "num_walk_pm1.bin", "num_walk_pm2.bin",
]

ECHO_PROFILES = [
    "max", "fast", "lite", "numeric", "raw", "auto", "byte", "lz", "lzs",
    "autofast",
]

# (name, encode argv, decode argv, pin spec)
# {IN} {OUT} are replaced with the input corpus and encoded file paths.
# Decode always reads the encoded file and writes a restored file.
CODECS: list[tuple[str, list[str], list[str], str]] = []
for _p in ECHO_PROFILES:
    CODECS.append((f"echo {_p}", [str(ECHO), "enc", "{IN}", "{OUT}", _p],
                   [str(ECHO), "dec", "{OUT}", "{DEC}"], "1"))
CODECS.append(("echo encplz", [str(ECHO), "encplz", "{IN}", "{OUT}", "4"],
               [str(ECHO), "decplz", "{OUT}", "{DEC}"], "1"))
for _label, _args in [("zstd -1", ["-1"]), ("zstd -3", ["-3"]),
                      ("zstd -19", ["-19"]), ("zstd -T4", ["-T4"])]:
    CODECS.append((_label,
                   [ZSTD, "-q", *_args, "-f", "-o", "{OUT}", "{IN}"],
                   [ZSTD, "-q", "-d", "-f", "-o", "{DEC}", "{OUT}"],
                   "0-3" if "-T4" in _args else "1"))

PIN_SINGLE = "1"
PIN_T4 = "0-3"


def log(msg: str) -> None:
    line = f"{time.strftime('%H:%M:%S')} {msg}"
    print(line, flush=True)
    with LOG.open("a") as f:
        f.write(line + "\n")


def run_once(cmd: list[str], pin: str, err_file: Path):
    """Return (wall_seconds, peak_rss_kib, returncode, stderr).

    A fresh runner.py process handles each run: its wait4 ru_maxrss therefore
    belongs to exactly one codec process. Linux's ru_maxrss from wait4 is a
    cumulative high-water mark for all children reaped by the same process;
    measuring from the long-lived driver would contaminate every cell after
    the first big one (the trap documented in SPEC.md §8.4).
    """
    err_file.unlink(missing_ok=True)
    result_file = WORK / "last_result.json"
    result_file.unlink(missing_ok=True)
    subprocess.run([sys.executable, str(HERE / "runner.py"), pin,
                    str(err_file), str(result_file), *cmd],
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                   check=True)
    res = json.loads(result_file.read_text())
    err = err_file.read_bytes()[:512] if res["rc"] != 0 else b""
    return res["wall"], res["rss"], res["rc"], err


def subst(argv: list[str], infile: Path, outfile: Path, decfile: Path) -> list[str]:
    m = {"{IN}": str(infile), "{OUT}": str(outfile), "{DEC}": str(decfile)}
    return [m.get(a, a) for a in argv]


def measure_cell(name, enc_argv, dec_argv, pin, corpus: Path, reps: int) -> dict:
    raw = corpus.stat().st_size
    enc_file = WORK / "enc.bin"
    dec_file = WORK / "dec.bin"
    err_file = WORK / "last_err.txt"
    enc_walls, dec_walls, enc_rss, dec_rss, sizes = [], [], [], [], []
    rts = []
    last_err = b""
    for rep in range(reps):
        enc_file.unlink(missing_ok=True)
        w, r, rc, e = run_once(subst(enc_argv, corpus, enc_file, dec_file),
                               pin, err_file)
        if rc != 0:
            raise RuntimeError(f"{name} encode failed rc={rc}: {e!r}")
        enc_walls.append(w)
        enc_rss.append(r)
        sizes.append(enc_file.stat().st_size)
        last_err = e

        dec_file.unlink(missing_ok=True)
        w, r, rc, e = run_once(subst(dec_argv, corpus, enc_file, dec_file),
                               pin, err_file)
        if rc != 0:
            raise RuntimeError(f"{name} decode failed rc={rc}: {e!r}")
        dec_walls.append(w)
        dec_rss.append(r)
        rts.append(dec_file.exists() and dec_file.read_bytes() == corpus.read_bytes())

    em = statistics.median(enc_walls)
    dm = statistics.median(dec_walls)
    return {
        "codec": name,
        "corpus": corpus.name,
        "raw_bytes": raw,
        "size_bytes": sizes[-1],
        "sizes_all_reps": sizes,
        "size_stable": len(set(sizes)) == 1,
        "ratio": sizes[-1] / raw,
        "enc_secs_median": em,
        "dec_secs_median": dm,
        "enc_MBps": raw / em / 1e6,
        "dec_MBps": raw / dm / 1e6,
        "enc_rss_kib_median": int(statistics.median(enc_rss)),
        "dec_rss_kib_median": int(statistics.median(dec_rss)),
        "enc_rss_all": enc_rss,
        "dec_rss_all": dec_rss,
        "enc_times_all": enc_walls,
        "dec_times_all": dec_walls,
        "roundtrip_pass": sum(rts),
        "roundtrip_reps": reps,
        "pin": pin,
    }


def fingerprint() -> dict:
    def sha(p: Path) -> str:
        h = hashlib.sha256()
        h.update(p.read_bytes())
        return h.hexdigest()
    zver = subprocess.run([ZSTD, "--version"], capture_output=True,
                          text=True).stdout.strip()
    return {
        "host": platform.node(),
        "machine": platform.machine(),
        "python": sys.version.split()[0],
        "date_local": time.strftime("%Y-%m-%d %H:%M:%S %Z"),
        "cpu_count": os.cpu_count(),
        "loadavg_at_start": Path("/proc/loadavg").read_text().strip(),
        "rt_fifo_isolation": os.environ.get("ECHO_AUDIT_RT", "0") == "1",
        "echo_sha256": sha(ECHO),
        "corpus_sha256": {c.name: sha(c) for c in sorted(CORPORA_DIR.glob("*"))},
        "zstd_version": zver,
        "pin_single_thread": PIN_SINGLE,
        "pin_zstd_T4": PIN_T4,
    }


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--reps", type=int, default=10)
    ap.add_argument("--quick", action="store_true")
    ap.add_argument("--resume", action="store_true",
                    help="reuse cells from an earlier run with the same reps")
    args = ap.parse_args()

    # Keep the audit driver off the core used by single-threaded codecs.
    try:
        os.sched_setaffinity(0, {0})
    except (AttributeError, OSError):
        pass

    WORK.mkdir(parents=True, exist_ok=True)
    corpora = [CORPORA_DIR / n for n in CORPORA]
    if args.quick:
        corpora = [CORPORA_DIR / "telemetry.txt", CORPORA_DIR / "random.bin"]
    missing = [str(c) for c in corpora if not c.exists()]
    if missing:
        raise SystemExit("missing corpora: " + ", ".join(missing))

    out = {
        "environment": fingerprint(),
        "reps": args.reps,
        "definition": "CLI-level wall time incl. process startup; MB/s = raw "
                      "input bytes / median wall seconds; RSS = ru_maxrss KiB; "
                      "all encoded bytes (headers included) counted.",
        "cells": [],
    }
    if args.resume and RESULTS.exists():
        try:
            old = json.loads(RESULTS.read_text())
            if old.get("reps") == args.reps:
                valid = {(c["corpus"], c["codec"]) for c in old["cells"]
                         if c.get("roundtrip_reps") == args.reps
                         and c.get("enc_times_all")}
                out["cells"] = [c for c in old["cells"]
                                if (c["corpus"], c["codec"]) in valid]
                log(f"RESUME: kept {len(out['cells'])} prior cells")
        except (ValueError, KeyError):
            pass

    done = {(c["corpus"], c["codec"]) for c in out["cells"]}
    log(f"START reps={args.reps} corpora={len(corpora)} codecs={len(CODECS)} "
        f"remaining={len(corpora) * len(CODECS) - len(done)}")
    for ci, corpus in enumerate(corpora, 1):
        for mi, (name, ecmd, dcmd, pin) in enumerate(CODECS, 1):
            if (corpus.name, name) in done:
                continue
            cell = measure_cell(name, ecmd, dcmd, pin, corpus, args.reps)
            out["cells"].append(cell)
            log(f"[{ci}/{len(corpora)}][{mi}/{len(CODECS)}] "
                f"{corpus.name:22s} {name:13s} "
                f"size={cell['size_bytes']:>8d} "
                f"enc={cell['enc_MBps']:7.2f} dec={cell['dec_MBps']:7.2f} MB/s "
                f"rss={cell['enc_rss_kib_median']:>7d}KiB "
                f"rt={cell['roundtrip_pass']}/{args.reps}")
            RESULTS.write_text(json.dumps(out, indent=1))

    out["complete"] = True
    RESULTS.write_text(json.dumps(out, indent=1))
    log(f"DONE -> {RESULTS}")


if __name__ == "__main__":
    main()
