#!/usr/bin/env python3
"""Streaming latency/throughput bench: Echo's session layer vs zstd streaming.

Compares the ESP/2 session path (senc2/sdec2: fast / smart profiles, chdr4
lean headers; --chdr 3 selects the opt-in v5 header) against zstd streaming on deterministic message streams
(logs, telemetry, JSON, text) across message sizes (64 B .. 16 KiB) and
message counts (1 .. 1000).

Two layers, both pinned with taskset and annotated with /proc/loadavg:

  harness  bench/bench_stream.c, linked against the repo's session/echo
           sources and libzstd.so.1.  Measures per-message encode and
           full-decode latency (median/p95), first-byte latency (time to
           the first decoded output byte), throughput, wire bytes, header
           overhead and VmHWM for one configuration per process.
           zstd modes: "flush" (ZSTD_e_flush per message, low latency) and
           "stream" (ZSTD_e_continue, continuous streaming).
  cli      the real ./echo senc2/sdec2 and zstd CLI stdin streaming
           (--stream-size and plain stdin), measuring wall time, time to
           first output byte, output bytes and VmHWM (bench/bench_hwm.c).

Every Echo result is verified by a byte-exact round-trip; wire sizes are
checked to be stable across repetitions.

Usage:
  python3 bench/bench_stream.py --quick          # ~20 s smoke run
  python3 bench/bench_stream.py --json /tmp/stream.json   # default matrix
  python3 bench/bench_stream.py --sizes 64 256 1024 4096 16384 \
      --counts 1 10 100 1000 --zstd-levels all --no-cli \
      --json /tmp/stream_full.json               # full harness matrix
  python3 bench/bench_stream.py --no-harness --sizes 64 1024 \
      --counts 1 10 100 1000 --zstd-levels 1 19 --json /tmp/stream_cli.json
"""
import argparse
import csv
import hashlib
import json
import os
import platform
import random
import re
import shlex
import shutil
import statistics
import subprocess
import sys
import tempfile
import threading
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BENCH = os.path.join(ROOT, "bench")
HARNESS_SRC = os.path.join(BENCH, "bench_stream.c")
HWM_SRC = os.path.join(BENCH, "bench_hwm.c")
MONITOR = os.path.join(BENCH, "bench_monitor.py")
DEFAULT_CLASSES = ["logs", "telemetry", "json", "text"]
DEFAULT_SIZES = [64, 1024]
DEFAULT_COUNTS = [1, 100]
DEFAULT_ECHO_CODECS = ["echo-fast", "echo-smart"]
DEFAULT_ZSTD_LEVELS = [1, 19]
DEFAULT_ZSTD_MODES = ["flush", "stream"]
SEED = 12345

CSV_FIELDS = [
    "kind", "class", "msgsize", "count", "codec", "mode", "reps",
    "raw_bytes", "wire_bytes", "ratio", "header_bytes", "header_bytes_per_msg",
    "enc_ms_median", "enc_ms_p95", "dec_ms_median", "dec_ms_p95",
    "first_byte_ms", "first_output_msg",
    "enc_total_ms", "dec_total_ms", "enc_mb_s", "dec_mb_s",
    "enc_msgs_s", "dec_msgs_s",
    "enc_hwm_kib", "dec_hwm_kib", "roundtrip_ok", "size_stable",
    "load1_start", "load1_end", "load1_max", "core", "pinned",
]


# --------------------------------------------------------------------------
# Deterministic message-stream generators (prefix-consistent across sizes)
# --------------------------------------------------------------------------

def _gen_logs(n, rng):
    out = bytearray()
    ts = 1764000000.0
    levels = ["INFO", "INFO", "INFO", "DEBUG", "WARN", "ERROR"]
    svcs = ["http", "db", "cache", "sched", "disk", "auth", "net"]
    msgs = ["ok", "ok", "ok", "retry", "timeout", "slow query", "cache miss", "connected"]
    statuses = [200, 200, 200, 201, 204, 404, 500]
    while len(out) < n:
        ts += rng.uniform(0.001, 0.4)
        line = (f"{ts:.3f} {rng.choice(levels):5s} [{rng.choice(svcs)}] "
                f"req={rng.getrandbits(32):08x} dur={rng.uniform(1, 900):.1f}ms "
                f"status={rng.choice(statuses)} msg=\"{rng.choice(msgs)}\"\n")
        out += line.encode()
    return bytes(out[:n])


def _gen_telemetry(n, rng):
    out = bytearray()
    temp = [23.0 + rng.uniform(-2, 2) for _ in range(16)]
    hum = [42.0 + rng.uniform(-5, 5) for _ in range(16)]
    i = 0
    while len(out) < n:
        s = i % 16
        temp[s] += rng.uniform(-0.05, 0.05)
        hum[s] += rng.uniform(-0.1, 0.1)
        ok = 0 if rng.random() < 0.02 else 1
        line = f"sensor,{s},temp={temp[s]:.2f},hum={hum[s]:.2f},ok={ok}\n"
        out += line.encode()
        i += 1
    return bytes(out[:n])


def _gen_json(n, rng):
    out = bytearray()
    ts = 1764000000
    temp = 20.0
    hum = 40.0
    i = 0
    while len(out) < n:
        ts += rng.randint(1, 3)
        temp += rng.uniform(-0.3, 0.3)
        hum += rng.uniform(-0.5, 0.5)
        tags = rng.sample(["a", "b", "c", "d", "e"], rng.randint(0, 3))
        tagstr = ",".join(f'"{t}"' for t in tags)
        ok = "true" if rng.random() > 0.05 else "false"
        line = (f'{{"id":{i},"device":"dev-{rng.randrange(10000):04d}",'
                f'"ts":{ts},"temp":{temp:.2f},"hum":{hum:.1f},"ok":{ok},'
                f'"tags":[{tagstr}]}}\n')
        out += line.encode()
        i += 1
    return bytes(out[:n])


def _text_vocab():
    path = os.path.join(ROOT, "tests", "data", "text.txt")
    words = []
    try:
        with open(path, "r", errors="ignore") as f:
            for tok in re.findall(r"[A-Za-z][A-Za-z'-]{1,}", f.read()):
                words.append(tok.lower())
    except OSError:
        pass
    if not words:
        words = ("the quick brown fox jumps over lazy dog echo session stream "
                 "predictor model message frame latency throughput small data").split()
    uniq = sorted(set(words))
    return uniq[:4096]


def _gen_text(n, rng):
    words = _text_vocab()
    out = bytearray()
    while len(out) < n:
        nw = rng.randint(6, 16)
        sent = [rng.choice(words) for _ in range(nw)]
        sent[0] = sent[0].capitalize()
        line = " ".join(sent) + rng.choice([".", ".", ".", ",", ";", "?"]) + "\n"
        out += line.encode()
    return bytes(out[:n])


GENERATORS = {
    "logs": _gen_logs,
    "telemetry": _gen_telemetry,
    "json": _gen_json,
    "text": _gen_text,
}


def generate_stream(cls, nbytes, seed=SEED):
    rng = random.Random(seed ^ (hashlib.sha256(cls.encode()).digest()[0] << 8))
    return GENERATORS[cls](nbytes, rng)


# --------------------------------------------------------------------------
# Build helpers
# --------------------------------------------------------------------------

def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def build_harness(build_dir, echo_bin=None):
    """Compile bench/bench_stream.c against the repo sources (cached)."""
    os.makedirs(build_dir, exist_ok=True)
    src = os.path.join(ROOT, "src")
    sources = ["echo.c", "session.c", "proto.c", "numeric.c", "fb.c", "fastlz.c", "zfast.c"]
    hdr = ["echo.h", "session.h", "proto.h", "numeric.h", "fb.h", "fastlz.h", "zfast.h", "tables.h"]
    stamp_src = [HARNESS_SRC] + [os.path.join(src, s) for s in sources] + \
                [os.path.join(src, h) for h in hdr]
    stamp = hashlib.sha256()
    for p in stamp_src:
        try:
            stamp.update(open(p, "rb").read())
        except OSError:
            pass
    stamp.update(b"flags-v1")
    stamp_hex = stamp.hexdigest()
    stamp_path = os.path.join(build_dir, "stamp")
    out_bin = os.path.join(build_dir, "bench_stream")
    if os.path.exists(out_bin) and os.path.exists(stamp_path):
        try:
            if open(stamp_path).read().strip() == stamp_hex:
                return out_bin
        except OSError:
            pass
    cflags = ["-O3", "-mcpu=native", "-funroll-loops", "-std=c11", f"-I{src}"]
    objs = []
    for s in sources:
        obj = os.path.join(build_dir, s.replace(".c", ".o"))
        cmd = ["gcc"] + cflags
        if s == "echo.c":
            # Match the shipped echo.o build flags so wire bytes match ./echo.
            cmd += ["-DECHO_MIX_LAYOUT=58", "-DECHO_DROP=96"]
        cmd += ["-c", os.path.join(src, s), "-o", obj]
        subprocess.run(cmd, check=True)
        objs.append(obj)
    hobj = os.path.join(build_dir, "bench_stream.o")
    subprocess.run(["gcc"] + cflags + ["-c", HARNESS_SRC, "-o", hobj], check=True)
    objs.append(hobj)
    subprocess.run(["gcc", "-o", out_bin] + objs + ["-l:libzstd.so.1", "-lm"], check=True)
    with open(stamp_path, "w") as f:
        f.write(stamp_hex + "\n")
    return out_bin


def compile_hwm(tmpdir):
    if not os.path.exists(HWM_SRC):
        return None
    out = os.path.join(tmpdir, "echo_hwm.so")
    try:
        r = subprocess.run(["gcc", "-shared", "-fPIC", "-O2", "-o", out, HWM_SRC],
                           capture_output=True, timeout=60)
        if r.returncode == 0 and os.path.exists(out):
            return out
    except Exception:
        pass
    return None


def read_loadavg():
    try:
        with open("/proc/loadavg") as f:
            return float(f.read().split()[0])
    except OSError:
        return -1.0


def load_monitor():
    try:
        import importlib.util
        spec = importlib.util.spec_from_file_location("echo_bench_monitor", MONITOR)
        mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(mod)
        return mod
    except Exception:
        return None


def git_rev():
    try:
        rev = subprocess.run(["git", "-C", ROOT, "rev-parse", "--short=12", "HEAD"],
                             capture_output=True, text=True, timeout=10).stdout.strip()
        dirty = subprocess.run(["git", "-C", ROOT, "status", "--porcelain"],
                               capture_output=True, text=True, timeout=10).stdout.strip()
        return rev, bool(dirty)
    except Exception:
        return "", False


def zstd_version(zstd):
    try:
        r = subprocess.run([zstd, "--version"], capture_output=True, text=True, timeout=10)
        return (r.stdout or r.stderr).strip().splitlines()[0]
    except Exception:
        return ""


# --------------------------------------------------------------------------
# Harness runs
# --------------------------------------------------------------------------

def auto_reps(count):
    if count <= 1:
        return 10
    if count <= 10:
        return 5
    if count <= 100:
        return 2
    return 1


def run_harness(harness, core, pinned, source_file, cls, msgsize, count,
                codec, reps, zstd_mode, streams, chdr, sync, timeout):
    cmd = [harness, "--codec", codec, "--class", cls,
           "--source", source_file, "--msgsize", str(msgsize),
           "--count", str(count), "--reps", str(reps),
           "--streams", str(streams), "--chdr", str(chdr),
           "--sync", str(sync), "--zstd-mode", zstd_mode]
    if pinned:
        cmd = ["taskset", "-c", str(core)] + cmd
    r = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout)
    if r.returncode != 0:
        raise RuntimeError(f"harness failed ({codec} {cls} {msgsize}x{count}): "
                           f"rc={r.returncode} {r.stderr[-300:]}")
    line = r.stdout.strip().splitlines()[-1]
    row = json.loads(line)
    row["kind"] = "harness"
    row["mode"] = row.get("zstd_mode", "frames")
    row["core"] = core
    row["pinned"] = bool(pinned)
    row["enc_hwm_kib"] = row.get("vmhwm_kib", -1)
    row["dec_hwm_kib"] = row.get("vmhwm_kib", -1)
    row["load1_max"] = max(row.get("load1_start", -1), row.get("load1_end", -1))
    return row


# --------------------------------------------------------------------------
# CLI runs (senc2/sdec2 and zstd stdin streaming)
# --------------------------------------------------------------------------

def parse_hwm(stderr_bytes):
    m = re.search(rb"HWM (\d+) KiB", stderr_bytes)
    return int(m.group(1)) if m else -1


def run_cli(cmd, stdin_bytes, hwm_so, timeout):
    env = dict(os.environ)
    if hwm_so:
        env["LD_PRELOAD"] = hwm_so
    t0 = time.perf_counter()
    try:
        r = subprocess.run(cmd, input=stdin_bytes, capture_output=True,
                           env=env, timeout=timeout)
        dt = time.perf_counter() - t0
        rc = r.returncode
        out = r.stdout
        err = r.stderr
    except subprocess.TimeoutExpired:
        dt = time.perf_counter() - t0
        rc = -9
        out = b""
        err = b"timeout"
    return dt, out, err, parse_hwm(err), rc


def run_cli_first_byte(cmd, stdin_bytes, timeout):
    """Time from process start to the first stdout byte (writer thread feeds
    stdin so a streaming encoder cannot deadlock on a full pipe)."""
    t0 = time.perf_counter()
    try:
        p = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                             stderr=subprocess.DEVNULL)
    except OSError:
        return None, None, 0
    def writer():
        try:
            p.stdin.write(stdin_bytes)
            p.stdin.close()
        except Exception:
            pass
    th = threading.Thread(target=writer, daemon=True)
    th.start()
    first = p.stdout.read(1)
    t_first = time.perf_counter() - t0
    rest = p.stdout.read()
    try:
        p.wait(timeout=timeout)
    except subprocess.TimeoutExpired:
        p.kill()
        p.wait()
    th.join(timeout=1.0)
    t_total = time.perf_counter() - t0
    return t_first, t_total, len(first) + len(rest)


def cli_echo_args(echo, msgsize, codec, streams, chdr=2):
    args = [echo, "senc2", str(msgsize)]
    if codec == "echo-fast":
        args.append("fast")
    elif codec == "echo-fastrec":
        args.append("fastrec")
    elif codec == "echo-fastrec2":
        args.append("fastrec2")
    elif codec == "echo-smart":
        args.append("smart")
    elif codec == "echo-fast-smart":
        args += ["fast", "smart"]
    elif codec == "echo-max":
        pass
    else:
        raise ValueError(codec)
    if streams != 4:
        args += ["streams", str(streams)]
    args.append("chdr5" if chdr >= 3 else "chdr4")
    return args


def measure_cli(echo, zstd, hwm_so, core, pinned, blob, cls, msgsize, count,
                codec, zstd_level, zstd_mode, streams, reps, timeout, chdr=2):
    """Run one CLI configuration: encode + decode, wall time, VmHWM,
    first-byte latency, round-trip check."""
    rows = []
    prefix = ["taskset", "-c", str(core)] if pinned else []
    if codec.startswith("echo-"):
        enc_cmd = prefix + cli_echo_args(echo, msgsize, codec, streams, chdr)
        dec_cmd = prefix + [echo, "sdec2"]
        mode = "frames"
    else:
        lvl = zstd_level
        enc_cmd = prefix + [zstd, "-q", "-f", f"-{lvl}", "-c"]
        if zstd_mode == "streamsize":
            enc_cmd.append(f"--stream-size={len(blob)}")
        dec_cmd = prefix + [zstd, "-q", "-f", "-d", "-c"]
        mode = zstd_mode

    enc_walls, enc_hwms, enc_first = [], [], []
    wire = None
    ok = True
    for _ in range(reps):
        dt, out, err, hwm, rc = run_cli(enc_cmd, blob, hwm_so, timeout)
        if rc != 0:
            ok = False
            break
        enc_walls.append(dt)
        enc_hwms.append(hwm)
        if wire is None:
            wire = out
        elif out != wire:
            ok = False
        tf, tt, nout = run_cli_first_byte(enc_cmd, blob, timeout)
        if tf is not None:
            enc_first.append(tf)
    if not ok or wire is None:
        return None

    dec_walls, dec_hwms, dec_first = [], [], []
    dec_ok = True
    for _ in range(reps):
        dt, out, err, hwm, rc = run_cli(dec_cmd, wire, hwm_so, timeout)
        if rc != 0:
            dec_ok = False
            break
        dec_walls.append(dt)
        dec_hwms.append(hwm)
        if out != blob:
            dec_ok = False
            break
        tf, tt, nout = run_cli_first_byte(dec_cmd, wire, timeout)
        if tf is not None:
            dec_first.append(tf)
    if not dec_ok:
        return None

    raw = len(blob)
    enc_med = statistics.median(enc_walls)
    dec_med = statistics.median(dec_walls)
    load_a = read_loadavg()
    load_b = read_loadavg()
    row = {
        "kind": "cli",
        "class": cls,
        "msgsize": msgsize,
        "count": count,
        "codec": codec if codec.startswith("echo-") else f"zstd-{zstd_level}",
        "mode": mode,
        "reps": reps,
        "raw_bytes": raw,
        "wire_bytes": len(wire),
        "ratio": round(len(wire) / raw, 6) if raw else 0.0,
        "header_bytes": 0,
        "header_bytes_per_msg": 0.0,
        "enc_ms_median": 0.0,
        "enc_ms_p95": 0.0,
        "dec_ms_median": 0.0,
        "dec_ms_p95": 0.0,
        "first_byte_ms": round(statistics.median(enc_first) * 1e3, 6) if enc_first else 0.0,
        "first_output_msg": 0,
        "enc_total_ms": round(enc_med * 1e3, 6),
        "dec_total_ms": round(dec_med * 1e3, 6),
        "enc_mb_s": round(raw / enc_med / 1e6, 4) if enc_med > 0 else 0.0,
        "dec_mb_s": round(raw / dec_med / 1e6, 4) if dec_med > 0 else 0.0,
        "enc_msgs_s": round(count / enc_med, 2) if enc_med > 0 else 0.0,
        "dec_msgs_s": round(count / dec_med, 2) if dec_med > 0 else 0.0,
        "enc_hwm_kib": int(statistics.median(enc_hwms)) if enc_hwms else -1,
        "dec_hwm_kib": int(statistics.median(dec_hwms)) if dec_hwms else -1,
        "roundtrip_ok": True,
        "size_stable": True,
        "load1_start": round(load_a, 2),
        "load1_end": round(load_b, 2),
        "load1_max": round(max(load_a, load_b), 2),
        "core": core,
        "pinned": bool(pinned),
        "enc_first_byte_ms": round(statistics.median(enc_first) * 1e3, 6) if enc_first else 0.0,
        "dec_first_byte_ms": round(statistics.median(dec_first) * 1e3, 6) if dec_first else 0.0,
    }
    rows.append(row)
    return row


# --------------------------------------------------------------------------
# Reporting
# --------------------------------------------------------------------------

def fmt_row(r):
    return (f"{r['class']:<9} {r['msgsize']:>5} {r['count']:>4} "
            f"{r['codec']:<16} {r['mode']:<10} "
            f"{r['wire_bytes']:>8} {r['ratio']:>7.4f} "
            f"{r['enc_ms_median']:>8.3f} {r['enc_ms_p95']:>8.3f} "
            f"{r['dec_ms_median']:>8.3f} {r['dec_ms_p95']:>8.3f} "
            f"{r['first_byte_ms']:>8.3f} "
            f"{r['enc_mb_s']:>7.2f} {r['dec_mb_s']:>7.2f} "
            f"{r['enc_hwm_kib']:>7} {r['dec_hwm_kib']:>7} "
            f"{'ok' if r['roundtrip_ok'] else 'FAIL':>4}")


def print_table(rows):
    hdr = (f"{'class':<9} {'size':>5} {'cnt':>4} {'codec':<16} {'mode':<10} "
           f"{'wire':>8} {'ratio':>7} {'enc_med':>8} {'enc_p95':>8} "
           f"{'dec_med':>8} {'dec_p95':>8} {'firstB':>8} "
           f"{'encMB/s':>7} {'decMB/s':>7} {'encHWM':>7} {'decHWM':>7} {'ok':>4}")
    print(hdr)
    print("-" * len(hdr))
    for r in rows:
        print(fmt_row(r))


# --------------------------------------------------------------------------
# Main
# --------------------------------------------------------------------------

def main():
    ap = argparse.ArgumentParser(
        description="Echo session layer vs zstd streaming on small messages.",
        formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--classes", nargs="*", default=DEFAULT_CLASSES,
                    choices=sorted(GENERATORS))
    ap.add_argument("--sizes", nargs="*", type=int, default=DEFAULT_SIZES)
    ap.add_argument("--counts", nargs="*", type=int, default=DEFAULT_COUNTS)
    ap.add_argument("--echo-codecs", nargs="*", default=DEFAULT_ECHO_CODECS,
                    choices=["echo-fast", "echo-fastrec", "echo-fastrec2", "echo-smart", "echo-fast-smart", "echo-max"])
    ap.add_argument("--zstd-levels", nargs="*", default=None,
                    help="zstd levels (1..19) or 'all' (default 1 3 9 19)")
    ap.add_argument("--zstd-modes", nargs="*", default=DEFAULT_ZSTD_MODES,
                    choices=["flush", "stream"])
    ap.add_argument("--cli-zstd-modes", nargs="*", default=["streamsize", "stdin"],
                    choices=["streamsize", "stdin"])
    ap.add_argument("--reps", type=int, default=0,
                    help="harness reps per config (0 = auto by count)")
    ap.add_argument("--cli-reps", type=int, default=0,
                    help="CLI reps per config (0 = auto by count)")
    ap.add_argument("--streams", type=int, default=4)
    ap.add_argument("--chdr", type=int, default=2,
                    help="session header version: 2 = v4 lean, 3 = v5 opt-in")
    ap.add_argument("--echo-sync", type=int, default=0,
                    help="Echo session SYNC interval in frames (0 = never; first frame always SYNC)")
    ap.add_argument("--core", type=int, default=2)
    ap.add_argument("--no-pin", dest="pinned", action="store_false", default=True)
    ap.add_argument("--no-harness", dest="harness", action="store_false", default=True)
    ap.add_argument("--no-cli", dest="cli", action="store_false", default=True)
    ap.add_argument("--harness", dest="harness_bin", default="",
                    help="use an existing bench_stream binary (skip build)")
    ap.add_argument("--build-dir", default=os.path.join(tempfile.gettempdir(),
                                                        "echo_bench_stream_build"))
    ap.add_argument("--echo", default=os.path.join(ROOT, "echo"))
    ap.add_argument("--zstd", default="zstd")
    ap.add_argument("--json", default="")
    ap.add_argument("--csv", default="")
    ap.add_argument("--timeout", type=int, default=1800)
    ap.add_argument("--quick", action="store_true",
                    help="reduced matrix: logs+json, sizes 64/1024, counts 1/100, levels 1/19")
    args = ap.parse_args()

    if args.quick:
        args.classes = ["logs", "json"]
        args.sizes = [64, 1024]
        args.counts = [1, 100]
        args.zstd_levels = [1, 19]
        args.cli = False

    if args.zstd_levels is None:
        args.zstd_levels = DEFAULT_ZSTD_LEVELS
    elif args.zstd_levels == ["all"]:
        args.zstd_levels = list(range(1, 20))
    else:
        args.zstd_levels = [int(x) for x in args.zstd_levels]
    for lvl in args.zstd_levels:
        if lvl < 1 or lvl > 19:
            ap.error("--zstd-levels must be 1..19 (or 'all')")
    if args.sizes and min(args.sizes) <= 0:
        ap.error("--sizes must be positive")
    if args.counts and min(args.counts) <= 0:
        ap.error("--counts must be positive")

    echo_path = os.path.abspath(args.echo)
    if args.cli and not os.path.exists(echo_path):
        print(f"echo binary not found: {echo_path}", file=sys.stderr)
        return 2
    if args.cli and not shutil.which(args.zstd):
        print(f"zstd binary not found: {args.zstd}", file=sys.stderr)
        return 2
    if args.pinned and not shutil.which("taskset"):
        print("taskset not found; running unpinned", file=sys.stderr)
        args.pinned = False

    tmpdir = tempfile.mkdtemp(prefix="echo_stream_")
    hwm_so = compile_hwm(tmpdir) if args.cli else None
    harness = None
    if args.harness:
        if args.harness_bin:
            harness = os.path.abspath(args.harness_bin)
        else:
            print("[build] compiling bench_stream harness...", file=sys.stderr, flush=True)
            harness = build_harness(args.build_dir)

    max_bytes = max(args.sizes) * max(args.counts)
    streams = {}
    for cls in args.classes:
        print(f"[gen] {cls}: {max_bytes} bytes", file=sys.stderr, flush=True)
        blob = generate_stream(cls, max_bytes)
        path = os.path.join(tmpdir, f"stream_{cls}.bin")
        with open(path, "wb") as f:
            f.write(blob)
        streams[cls] = (path, blob)

    bm = load_monitor()
    load_start = read_loadavg()
    temp_start = bm.read_temp() if bm else None
    rows = []
    t_start = time.time()

    def build_meta():
        load_end = read_loadavg()
        temp_end = bm.read_temp() if bm else None
        rev, dirty = git_rev()
        max_load = max([r.get("load1_max", -1) for r in rows] + [load_start, load_end])
        return {
            "timestamp": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
            "hostname": platform.node(),
            "kernel": platform.release(),
            "nproc": os.cpu_count(),
            "core": args.core,
            "pinned": bool(args.pinned),
            "streams": args.streams,
            "chdr": args.chdr,
            "echo_sync": args.echo_sync,
            "classes": args.classes,
            "sizes": args.sizes,
            "counts": args.counts,
            "echo_codecs": args.echo_codecs,
            "zstd_levels": args.zstd_levels,
            "zstd_modes": args.zstd_modes,
            "cli_zstd_modes": args.cli_zstd_modes if args.cli else [],
            "echo": echo_path,
            "echo_sha256": sha256_file(echo_path) if os.path.exists(echo_path) else "",
            "zstd_version": zstd_version(args.zstd) if args.cli else "",
            "git_rev": rev,
            "git_dirty": dirty,
            "loadavg_start": round(load_start, 2),
            "loadavg_end": round(load_end, 2),
            "loadavg_max": round(max_load, 2),
            "contention": bool(max_load > 2.0),
            "temp_start_c": temp_start,
            "temp_end_c": temp_end,
            "elapsed_s": round(time.time() - t_start, 1),
            "command": shlex.join([sys.executable, os.path.abspath(__file__)] + sys.argv[1:]),
        }

    def write_outputs():
        meta = build_meta()
        if args.json:
            tmp = args.json + ".tmp"
            with open(tmp, "w") as f:
                json.dump({"meta": meta, "rows": rows}, f, indent=2)
            os.replace(tmp, args.json)
        if args.csv:
            tmp = args.csv + ".tmp"
            with open(tmp, "w", newline="") as f:
                w = csv.DictWriter(f, fieldnames=CSV_FIELDS, extrasaction="ignore")
                w.writeheader()
                for r in rows:
                    w.writerow(r)
            os.replace(tmp, args.csv)
        return meta

    for cls in args.classes:
        path, blob = streams[cls]
        for msgsize in args.sizes:
            for count in args.counts:
                raw_len = msgsize * count
                slice_blob = blob[:raw_len]
                reps = args.reps if args.reps > 0 else auto_reps(count)
                if args.harness:
                    for codec in args.echo_codecs:
                        print(f"[harness] {cls} {msgsize}x{count} {codec}", file=sys.stderr, flush=True)
                        rows.append(run_harness(harness, args.core, args.pinned, path,
                                                cls, msgsize, count, codec, reps,
                                                "flush", args.streams, args.chdr,
                                                args.echo_sync, args.timeout))
                        write_outputs()
                    for lvl in args.zstd_levels:
                        for zmode in args.zstd_modes:
                            print(f"[harness] {cls} {msgsize}x{count} zstd-{lvl} {zmode}",
                                  file=sys.stderr, flush=True)
                            rows.append(run_harness(harness, args.core, args.pinned, path,
                                                    cls, msgsize, count, f"zstd-{lvl}",
                                                    reps, zmode, args.streams, args.chdr,
                                                    0, args.timeout))
                            write_outputs()
                if args.cli:
                    cli_reps = args.cli_reps if args.cli_reps > 0 else (2 if count <= 100 else 1)
                    for codec in args.echo_codecs:
                        print(f"[cli] {cls} {msgsize}x{count} {codec}", file=sys.stderr, flush=True)
                        r = measure_cli(echo_path, args.zstd, hwm_so, args.core, args.pinned,
                                        slice_blob, cls, msgsize, count, codec, 0,
                                        "frames", args.streams, cli_reps, args.timeout,
                                        args.chdr)
                        if r:
                            rows.append(r)
                            write_outputs()
                    for lvl in args.zstd_levels:
                        for zmode in args.cli_zstd_modes:
                            print(f"[cli] {cls} {msgsize}x{count} zstd-{lvl} {zmode}",
                                  file=sys.stderr, flush=True)
                            r = measure_cli(echo_path, args.zstd, hwm_so, args.core, args.pinned,
                                            slice_blob, cls, msgsize, count, f"zstd-{lvl}",
                                            lvl, zmode, args.streams, cli_reps, args.timeout,
                                            args.chdr)
                            if r:
                                rows.append(r)
                                write_outputs()

    meta = write_outputs()
    print(f"core={meta['core']} pinned={meta['pinned']} "
          f"load1={meta['loadavg_start']:.2f}->{meta['loadavg_end']:.2f} "
          f"contention={'yes' if meta['contention'] else 'no'} "
          f"elapsed={meta['elapsed_s']}s")
    print_table(rows)
    if meta["contention"]:
        print(f"note: shared-host contention (max load1 {meta['loadavg_max']:.2f}); "
              "sizes are exact, wall times are medians under load", file=sys.stderr)
    shutil.rmtree(tmpdir, ignore_errors=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
