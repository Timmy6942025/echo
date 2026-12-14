#!/usr/bin/env python3
"""Measure Echo variants on walk16 + main corpora, verify round trips.

Usage: python3 bench.py [variant]   (variant = basename prefix in variants/,
default: current echo.c/echo.h in this directory)
"""
import os, subprocess, sys, time, shutil

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
WORK = "/tmp/opencode/echo_exp_bench"
os.makedirs(WORK, exist_ok=True)

CORPORA = ["walk16.bin", "telemetry.txt", "tele2.txt", "json.txt", "text.txt"]
EXTRA = ["logs.txt", "csv.txt", "source.txt", "english.txt", "binary.bin",
         "random.bin", "numeric.bin", "segments.bin", "bitstream.bin"]
TARGET = "/home/timmy/echo/experiments"


def run(cmd, **kw):
    return subprocess.run(cmd, check=True, stdout=subprocess.PIPE,
                          stderr=subprocess.PIPE, **kw)


def build(variant):
    if variant:
        for f in ("echo.c", "echo.h"):
            src = os.path.join(HERE, "variants", f"{variant}_{f}")
            shutil.copyfile(src, os.path.join(HERE, f))
    run(["make", "-s", "clean"], cwd=HERE)
    run(["make", "-s"], cwd=HERE)
    return os.path.join(HERE, "echo_exp")


def main():
    args = sys.argv[1:]
    allc = "--all" in args
    variant = next((a for a in args if a != "--all"), "")
    corpus = CORPORA + (EXTRA if allc else [])
    exe = build(variant)
    print(f"=== variant {variant or 'current'} ===")
    print(f"{'file':16}{'raw':>9}{'echo':>9}{'zstd19':>9}{'vs zstd':>9}{'rt':>5}")
    print("-" * 60)
    tot_e = tot_z = 0
    for name in corpus:
        path = os.path.join(ROOT, name)
        if not os.path.exists(path):
            continue
        raw = os.path.getsize(path)
        enc = os.path.join(WORK, name + ".enc")
        dec = os.path.join(WORK, name + ".dec")
        zst = os.path.join(WORK, name + ".zst")
        run([exe, "enc", path, enc])
        e = os.path.getsize(enc)
        run([exe, "dec", enc, dec])
        with open(dec, "rb") as f, open(path, "rb") as g:
            ok = f.read() == g.read()
        if not ok:
            print(f"ROUND TRIP FAILED for {name}")
            sys.exit(1)
        if not os.path.exists(zst):
            run(["zstd", "-q", "-19", "-f", "-o", zst, path])
        z = os.path.getsize(zst)
        tot_e += e; tot_z += z
        print(f"{name:16}{raw:>9}{e:>9}{z:>9}{(z-e)/z*100:>8.1f}%{str(ok):>5}")
    print("-" * 60)
    print(f"{'TOTAL':16}{'':>9}{tot_e:>9}{tot_z:>9}{(tot_z-tot_e)/tot_z*100:>8.1f}%")


if __name__ == "__main__":
    main()
