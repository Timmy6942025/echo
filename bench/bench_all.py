#!/usr/bin/env python3
"""Full Echo benchmark: ratio and throughput against zstd -19 and xz -9.

Usage: python3 bench_all.py [--quick]
"""
import os
import subprocess
import sys
import time

CORPORA = [
    ("tests/data/telemetry.txt", "synthetic sensor CSV (tuned corpus)"),
    ("tests/data/tele2.txt", "MQTT-style telemetry, mixed records"),
    ("tests/data/logs.txt", "application logs"),
    ("tests/data/json.txt", "JSON records"),
    ("tests/data/csv.txt", "dense numeric CSV"),
    ("tests/data/text.txt", "real prose from /usr/share/doc"),
    ("tests/data/source.txt", "C/Python source tree"),
    ("tests/data/english.txt", "docs with markup and URLs"),
    ("tests/data/binary.bin", "ARM64 ELF executable"),
    ("tests/data/random.bin", "uniform random bytes"),
]

TMP = "/tmp/echo_bench"
os.makedirs(TMP, exist_ok=True)


def size_of(cmd, out):
    t0 = time.perf_counter()
    with open(out, "wb") as f:
        subprocess.run(cmd, stdout=f, stderr=subprocess.DEVNULL, check=True)
    return os.path.getsize(out), time.perf_counter() - t0


def main():
    quick = "--quick" in sys.argv
    rows = []
    print(f"{'dataset':15}{'raw':>9}{'echo':>9}{'ratio':>7}"
          f"{'zstd19':>9}{'ratio':>7}{'xz9':>9}{'ratio':>7}"
          f"{'vs zstd':>9}{'MB/s':>7}")
    print("-" * 88)
    totals = [0, 0, 0, 0]
    for name, _desc in CORPORA:
        if not os.path.exists(name):
            continue
        raw = os.path.getsize(name)
        e_out = os.path.join(TMP, "e.bin")
        z_out = os.path.join(TMP, "z.bin")
        x_out = os.path.join(TMP, "x.bin")

        t0 = time.perf_counter()
        subprocess.run(["./echo", "enc", name, e_out],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                       check=True)
        e_secs = time.perf_counter() - t0
        e = os.path.getsize(e_out)

        z, z_secs = size_of(["zstd", "-q", "-19", "-f", "-o", z_out, name], z_out)
        x, _ = size_of(["xz", "-9", "-c", name], x_out)

        totals[0] += raw
        totals[1] += e
        totals[2] += z
        totals[3] += x
        rows.append((name, raw, e, z, x, e_secs))
        print(f"{name:15}{raw:>9}{e:>9}{e/raw:>7.3f}"
              f"{z:>9}{z/raw:>7.3f}{x:>9}{x/raw:>7.3f}"
              f"{(z-e)/z*100:>8.1f}%{raw/e_secs/1e6:>7.2f}")

    raw, e, z, x = totals
    print("-" * 88)
    print(f"{'TOTAL':15}{raw:>9}{e:>9}{e/raw:>7.3f}"
          f"{z:>9}{z/raw:>7.3f}{x:>9}{x/raw:>7.3f}"
          f"{(z-e)/z*100:>8.1f}%")

    # Target-domain subtotal: machine-generated structured records only.
    tgt = [r for r in rows if os.path.basename(r[0]) in
           ("tests/data/telemetry.txt", "tele2.txt", "logs.txt", "json.txt", "csv.txt")]
    tr = sum(r[1] for r in tgt)
    te = sum(r[2] for r in tgt)
    tz = sum(r[3] for r in tgt)
    tx = sum(r[4] for r in tgt)
    print(f"{'target domain':15}{tr:>9}{te:>9}{te/tr:>7.3f}"
          f"{tz:>9}{tz/tr:>7.3f}{tx:>9}{tx/tr:>7.3f}"
          f"{(tz-te)/tz*100:>8.1f}%")


if __name__ == "__main__":
    main()
