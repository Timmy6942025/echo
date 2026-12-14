#!/usr/bin/env python3
"""Agent 21 — CLI-level latency crossover (both codecs spawned as processes).
Incremental output so partial results survive interruption.
"""
import os, statistics, subprocess, tempfile, time, json
ECHO = "/home/timmy/echo/echo"
ZSTD = "/usr/bin/zstd"
SIZES = [1, 16, 64, 256, 1024]
ITERS = int(os.environ.get("ITERS", "10"))
ECHO_PROFILES = ["max", "auto", "byte", "lz", "raw"]
ZSTD_CONFIGS = [["-1"], ["-3"], ["-19"], ["-1", "-T4"]]
d = tempfile.mkdtemp(prefix="s21_lat_", dir="/tmp")
infile = os.path.join(d, "in"); outfile = os.path.join(d, "out")

def bench(cmd):
    ts = []
    for _ in range(ITERS):
        t0 = time.perf_counter()
        r = subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        ts.append(time.perf_counter() - t0)
        if r.returncode != 0: return None
    return statistics.median(ts) * 1e6

def main():
    print(f"iterations={ITERS}", flush=True)
    rows = []
    for n in SIZES:
        with open(infile, "wb") as f:
            f.write(bytes(((i * 37 + 11) & 0xFF) for i in range(n)))
        e = {p: bench([ECHO, "enc", infile, outfile, p]) for p in ECHO_PROFILES}
        z = {"".join(c): bench([ZSTD, "-q", "-f", "-o", outfile, infile] + c)
             for c in ZSTD_CONFIGS}
        f = lambda v: f"{v:9.1f}" if v is not None else f"{'ERR':>9}"
        print(f"{n:6} " + " ".join(f"{'e_'+p:>9}" for p in ECHO_PROFILES)
              + " " + " ".join(f"{'z'+''.join(c):>9}" for c in ZSTD_CONFIGS), flush=True)
        print(f"{n:6} " + " ".join(f(e[p]) for p in ECHO_PROFILES)
              + " " + " ".join(f(z["".join(c)]) for c in ZSTD_CONFIGS), flush=True)
        rows.append({"size": n, "echo": e, "zstd": z})
    print()
    for p in ECHO_PROFILES:
        wins = [r["size"] for r in rows if r["echo"][p] is not None and
                r["echo"][p] < min(v for v in r["zstd"].values() if v is not None)]
        print(f"echo:{p:5} beats every zstd config at sizes: {wins}", flush=True)
    with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "cli_latency.json"), "w") as f:
        json.dump(rows, f, indent=2)

if __name__ == "__main__":
    main()
