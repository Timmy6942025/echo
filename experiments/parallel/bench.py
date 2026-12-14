#!/usr/bin/env python3
"""Benchmark harness: parallel Echo (pthreads) vs zstd -1, 1 and 4 threads.

Runs every configuration on every 4-8 MB corpus, verifies byte-exact
round-trips, and writes results.json / bench.log for RESULTS.md.

Timing notes
------------
* Echo timings come from inside pecho (CLOCK_MONOTONIC wall and
  CLOCK_THREAD_CPUTIME_ID summed over workers).  The machine is shared with
  other workloads, so CPU time is the load-independent number; wall time is
  reported as observed.
* zstd timings are min-of-5 wall and min-of-5 child CPU time
  (resource.getrusage(RUSAGE_CHILDREN) deltas) to suppress scheduler noise.
"""
import json
import os
import resource
import subprocess
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
DATA = HERE / "data"
OUT = HERE / "out"
OUT.mkdir(exist_ok=True)
FILES = ["telemetry.txt", "tele2.txt", "text.txt", "binary.bin"]

WARM = 65536
# name, threads, blocks, mode, warm
CONFIGS = [
    ("serial",    1, 1, 0, 0),
    ("fresh2",    2, 2, 0, 0),
    ("fresh4",    4, 4, 0, 0),
    ("fresh4x8",  4, 8, 0, 0),
    ("warmbits4", 4, 4, 1, WARM),
    ("checkpoint4", 4, 4, 2, WARM),
]


def child_cpu():
    r = resource.getrusage(resource.RUSAGE_CHILDREN)
    return r.ru_utime + r.ru_stime


def run_zstd(args, repeats=5):
    walls, cpus = [], []
    for i in range(repeats):
        c0 = child_cpu()
        t0 = time.monotonic()
        r = subprocess.run(["zstd"] + args, stdout=subprocess.DEVNULL,
                           stderr=subprocess.DEVNULL)
        w = time.monotonic() - t0
        c = child_cpu() - c0
        if r.returncode != 0:
            raise RuntimeError(f"zstd failed: {args} rc={r.returncode}")
        walls.append(w)
        cpus.append(c)
    return {"wall_min": min(walls), "wall_all": walls,
            "cpu_min": min(cpus), "cpu_all": cpus}


def run_pecho(inp, out, threads, blocks, mode, warm):
    cmd = [str(HERE / "pecho"), str(inp), str(out), str(threads),
           str(blocks), str(mode), str(warm)]
    c0 = child_cpu()
    t0 = time.monotonic()
    r = subprocess.run(cmd, capture_output=True, text=True)
    wall = time.monotonic() - t0
    cpu = child_cpu() - c0
    if r.returncode != 0:
        raise RuntimeError(f"pecho failed: {cmd}\n{r.stdout}\n{r.stderr}")
    fields = {}
    for tok in r.stdout.strip().split():
        if "=" in tok:
            k, v = tok.split("=", 1)
            try:
                fields[k] = float(v) if "." in v else int(v)
            except ValueError:
                fields[k] = v
    fields["harness_wall"] = wall
    fields["harness_child_cpu"] = cpu
    return fields


def run_decode_only(container, inp, threads):
    cmd = [str(HERE / "pecho"), "-d", str(container), str(inp), str(threads)]
    c0 = child_cpu()
    r = subprocess.run(cmd, capture_output=True, text=True)
    cpu = child_cpu() - c0
    if r.returncode != 0:
        raise RuntimeError(f"pecho -d failed: {cmd}\n{r.stdout}\n{r.stderr}")
    fields = {}
    for tok in r.stdout.strip().split():
        if "=" in tok:
            k, v = tok.split("=", 1)
            try:
                fields[k] = float(v) if "." in v else int(v)
            except ValueError:
                fields[k] = v
    fields["child_cpu"] = cpu
    return fields


def main():
    results = {"warm": WARM, "files": {}, "configs": [c[0] for c in CONFIGS],
               "host": "Raspberry Pi 4B, 4x Cortex-A72, zstd 1.5.7"}
    log = open(HERE / "bench.log", "w")

    for name in FILES:
        inp = DATA / name
        size = inp.stat().st_size
        print(f"\n=== {name} ({size} bytes) ===", flush=True)
        log.write(f"=== {name} ({size} bytes) ===\n")
        rec = {"size": size, "echo": {}, "zstd": {}}

        # ---- zstd -1, single thread ----
        z1 = OUT / f"{name}.zst1"
        rec["zstd"]["t1"] = run_zstd(["-1", "-f", "-q", "-o", str(z1), str(inp)])
        rec["zstd"]["t1"]["compressed"] = z1.stat().st_size
        rec["zstd"]["t1"]["decode"] = run_zstd(
            ["-d", "-f", "-q", "-o", str(OUT / f"{name}.zst1.out"), str(z1)])
        assert (OUT / f"{name}.zst1.out").read_bytes() == inp.read_bytes()

        # ---- zstd -1 -T4 ----
        z4 = OUT / f"{name}.zst4"
        rec["zstd"]["t4"] = run_zstd(["-1", "-T4", "-f", "-q", "-o", str(z4), str(inp)])
        rec["zstd"]["t4"]["compressed"] = z4.stat().st_size
        rec["zstd"]["t4"]["decode"] = run_zstd(
            ["-d", "-T4", "-f", "-q", "-o", str(OUT / f"{name}.zst4.out"), str(z4)])
        assert (OUT / f"{name}.zst4.out").read_bytes() == inp.read_bytes()
        print(f"  zstd -1   t1: {z1.stat().st_size} B, "
              f"enc {rec['zstd']['t1']['wall_min']:.4f}s dec "
              f"{rec['zstd']['t1']['decode']['wall_min']:.4f}s", flush=True)
        print(f"  zstd -1  -T4: {z4.stat().st_size} B, "
              f"enc {rec['zstd']['t4']['wall_min']:.4f}s dec "
              f"{rec['zstd']['t4']['decode']['wall_min']:.4f}s", flush=True)

        # ---- parallel Echo ----
        for cname, threads, blocks, mode, warm in CONFIGS:
            out = OUT / f"{name}.p_{cname}"
            r = run_pecho(inp, out, threads, blocks, mode, warm)
            rec["echo"][cname] = r
            print(f"  echo {cname:12s} cont={r['container']} payload={r['payload']} "
                  f"enc_w={r['enc_wall']:.2f}s dec_w={r['dec_wall']:.2f}s "
                  f"ok={r['ok']}", flush=True)
            log.write(f"{name} {cname} {json.dumps(r)}\n")
            log.flush()
            results["files"][name] = rec
            with open(HERE / "results.json", "w") as f:
                json.dump(results, f, indent=2)

        # Cross-check: a container built with T=4 must reconstruct byte-exact
        # with T=1 too (thread count is intentionally absent from the header).
        for cname in ("fresh4", "warmbits4", "checkpoint4"):
            c = OUT / f"{name}.p_{cname}"
            x = run_decode_only(c, inp, 1)
            rec["echo"][cname]["cross_t1"] = x
            print(f"  cross-decode {cname:12s} T=1 ok={x['ok']}", flush=True)

        with open(HERE / "results.json", "w") as f:
            json.dump(results, f, indent=2)
    log.close()
    print("\nDone. results.json written.", flush=True)


if __name__ == "__main__":
    main()
