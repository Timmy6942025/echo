#!/usr/bin/env python3
"""Shared measurement helpers for the niche experiment.

All numbers are produced by actually running the commands. Peak RSS comes
from os.wait4 (ru_maxrss, KiB), exactly as in experiments/harness. Wall time
includes process startup and file I/O and is charged equally to both codecs.
"""
from __future__ import annotations

import os
import statistics
import subprocess
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent
WORK = ROOT / "work"
WORK.mkdir(exist_ok=True)
SNAPSHOT = ROOT.parent / "harness" / "snapshot" / "corpora"
ECHO = ROOT / "src" / "echo"
ZSTD = "zstd"


def run_timed(cmd):
    t0 = time.perf_counter()
    p = subprocess.Popen([str(c) for c in cmd],
                         stdout=subprocess.DEVNULL,
                         stderr=subprocess.DEVNULL)
    _pid, status, ru = os.wait4(p.pid, 0)
    wall = time.perf_counter() - t0
    return wall, int(ru.ru_maxrss), os.waitstatus_to_exitcode(status)


RSSWRAP = ROOT / "rsswrap"


def measure_rss(cmd, reps=3):
    """Per-process peak RSS via a tiny launcher (same method as harness)."""
    vals, rcs = [], []
    for _ in range(reps):
        p = subprocess.run([str(RSSWRAP)] + [str(c) for c in cmd],
                           stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        rc_s, rss_s = p.stdout.decode().split()
        rcs.append(int(rc_s))
        vals.append(int(rss_s))
    assert all(r == 0 for r in rcs), rcs
    return statistics.median(vals)


def measure(cmd_fn, out_file, reps=3):
    out_file = Path(out_file)
    out_file.unlink(missing_ok=True)
    walls, rss = [], []
    rc = 0
    for _ in range(reps):
        out_file.unlink(missing_ok=True)
        cmd = cmd_fn(out_file)
        w, r, rc = run_timed(cmd)
        if rc != 0:
            raise RuntimeError(f"rc={rc}: {cmd}")
        walls.append(w)
        rss.append(r)
    return {
        "s": statistics.median(walls),
        "times": walls,
        "rss": statistics.median(rss),
        "rss_all": rss,
        "size": out_file.stat().st_size,
    }


def roundtrip(corpus, dec_cmd, dec_file):
    dec_file = Path(dec_file)
    dec_file.unlink(missing_ok=True)
    rc = subprocess.run([str(c) for c in dec_cmd],
                        stdout=subprocess.DEVNULL,
                        stderr=subprocess.DEVNULL).returncode
    return rc == 0 and dec_file.exists() and dec_file.read_bytes() == Path(corpus).read_bytes()


def echo_enc(corpus, out, profile):
    return [ECHO, "enc", corpus, out, profile]


def echo_dec(encfile, out):
    return [ECHO, "dec", encfile, out]


def zstd_enc(corpus, out, flags, dictfile=None):
    cmd = [ZSTD, "-q", "-f", "-o", out, corpus] + flags
    if dictfile:
        cmd += ["-D", dictfile]
    return cmd


def zstd_dec(encfile, out, dictfile=None):
    cmd = [ZSTD, "-q", "-d", "-f", "-o", out, encfile]
    if dictfile:
        cmd += ["-D", dictfile]
    return cmd


def train_dict(corpus, size, tag):
    corpus = Path(corpus)
    sdir = WORK / f"samples_{tag}"
    sdir.mkdir(exist_ok=True)
    for f in sdir.iterdir():
        f.unlink()
    data = corpus.read_bytes()
    lines = []
    try:
        data.decode("utf-8")
        lines = [ln + b"\n" for ln in data.splitlines() if ln]
    except UnicodeDecodeError:
        pass
    if len(lines) >= 20:
        samples = lines[:1000]
    else:
        samples = [data[i:i + 2048] for i in range(0, len(data), 2048)][:1000]
    samples = [s for s in samples if s]
    for i, s in enumerate(samples):
        (sdir / f"s{i:05d}").write_bytes(s)
    dpath = WORK / f"dict_{tag}_{size}"
    dpath.unlink(missing_ok=True)
    if len(samples) >= 8:
        w, r, rc = run_timed([ZSTD, "--train", "-r", "-q", f"--maxdict={size}",
                              "-o", dpath, sdir])
        assert rc == 0, f"dict train failed {tag}"
    return dpath, len(samples)
