#!/usr/bin/env python3
"""Core-pinned, thermally logged benchmark matrix.

Measures exact compressed sizes, wall-time medians over repeated runs, and
true peak RSS (VmHWM via bench/bench_hwm.c) for Echo profiles and zstd levels
on a chosen set of files.  Every command is pinned to one CPU with taskset,
wrapped in bench_monitor.py for SoC temperature / frequency / throttle
logging, and annotated with /proc/loadavg so contention on the shared Pi is
visible in the results.

Defaults are deliberately modest (tests/data files, zfast + auto, zstd -1/-19,
3 reps, 16 MB file cap) so the matrix can run alongside sibling threads.
Use --files / --corpora / --profiles / --zstd-levels / --reps to widen it.

Examples:
  python3 bench/bench_matrix.py
  python3 bench/bench_matrix.py --files tests/data/text.txt --profiles zfast auto --zstd-levels 1 19 --reps 5 --core 2
  python3 bench/bench_matrix.py --corpora canterbury --profiles zfast auto --zstd-levels 1 19 --reps 3 --csv /tmp/matrix.csv --json /tmp/matrix.json
  python3 bench/bench_matrix.py --no-monitor --reps 1 --list
"""
import argparse
import csv
import hashlib
import importlib.util
import json
import os
import platform
import re
import shlex
import shutil
import statistics
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BENCH = os.path.join(ROOT, "bench")
MONITOR = os.path.join(BENCH, "bench_monitor.py")
HWM_SRC = os.path.join(BENCH, "bench_hwm.c")
DEFAULT_FILES = [
    "tests/data/text.txt",
    "tests/data/json.txt",
    "tests/data/telemetry.txt",
    "tests/data/binary.bin",
]
CORPUS_DIRS = {
    "tests-data": "tests/data",
    "canterbury": "corpora/canterbury",
    "calgary": "corpora/calgary",
    "silesia": "corpora/silesia",
    "enwik8": "corpora/enwik",
}
CSV_FIELDS = [
    "file", "raw_bytes", "codec", "size_bytes", "ratio",
    "enc_wall_median_s", "enc_mb_s", "enc_hwm_kib",
    "dec_wall_median_s", "dec_mb_s", "dec_hwm_kib",
    "reps", "roundtrip_ok", "size_stable", "core", "pinned",
    "load1_start", "load1_end", "load1_max",
    "temp_c_max", "freq_mhz_min", "freq_mhz_max", "throttle",
    "enc_cmd", "dec_cmd",
]


def load_monitor_module():
    spec = importlib.util.spec_from_file_location("echo_bench_monitor", MONITOR)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def read_loadavg():
    try:
        with open("/proc/loadavg") as f:
            return float(f.read().split()[0])
    except OSError:
        return -1.0


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        while True:
            chunk = f.read(1 << 20)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def files_equal(a, b):
    try:
        if os.path.getsize(a) != os.path.getsize(b):
            return False
    except OSError:
        return False
    with open(a, "rb") as fa, open(b, "rb") as fb:
        while True:
            ca = fa.read(1 << 20)
            cb = fb.read(1 << 20)
            if ca != cb:
                return False
            if not ca:
                return True


def compile_hwm(tmpdir):
    if not os.path.exists(HWM_SRC):
        return None
    out = os.path.join(tmpdir, "echo_hwm.so")
    try:
        r = subprocess.run(
            ["gcc", "-shared", "-fPIC", "-O2", "-o", out, HWM_SRC],
            capture_output=True, timeout=60,
        )
        if r.returncode == 0 and os.path.exists(out):
            return out
    except Exception:
        pass
    return None


def git_rev():
    try:
        rev = subprocess.run(
            ["git", "-C", ROOT, "rev-parse", "--short=12", "HEAD"],
            capture_output=True, text=True, timeout=10,
        ).stdout.strip()
        dirty = subprocess.run(
            ["git", "-C", ROOT, "status", "--porcelain"],
            capture_output=True, text=True, timeout=10,
        ).stdout.strip()
        return rev, bool(dirty)
    except Exception:
        return "", False


def zstd_version(zstd):
    try:
        r = subprocess.run([zstd, "--version"], capture_output=True, text=True, timeout=10)
        return (r.stdout or r.stderr).strip().splitlines()[0]
    except Exception:
        return ""


def discover_files(args):
    files = []
    if args.files:
        files.extend(os.path.abspath(f) for f in args.files)
    corpora = args.corpora
    if not args.files and not corpora:
        files.extend(os.path.join(ROOT, f) for f in DEFAULT_FILES)
    for c in corpora or []:
        d = os.path.join(ROOT, CORPUS_DIRS.get(c, c))
        if not os.path.isdir(d):
            print(f"warning: corpus dir {d} missing; skipped", file=sys.stderr)
            continue
        for name in sorted(os.listdir(d)):
            p = os.path.join(d, name)
            if os.path.isfile(p) and os.path.getsize(p) > 0:
                files.append(p)
    seen = set()
    out = []
    for f in files:
        if f in seen:
            continue
        seen.add(f)
        if not os.path.isfile(f):
            print(f"warning: file {f} missing; skipped", file=sys.stderr)
            continue
        if args.max_size and os.path.getsize(f) > args.max_size * 1e6:
            print(f"note: skipping {f} ({os.path.getsize(f)} B > {args.max_size} MB cap)", file=sys.stderr)
            continue
        out.append(f)
    return out


def build_codecs(args):
    codecs = []
    for prof in args.profiles:
        codecs.append(("echo", prof))
    for lvl in args.zstd_levels:
        codecs.append(("zstd", str(lvl)))
    return codecs


def codec_label(kind, spec):
    return f"echo {spec}" if kind == "echo" else f"zstd -{spec}"


def encode_cmd(kind, spec, inp, out, args):
    if kind == "echo":
        cmd = [args.echo, "enc", inp, out, spec]
    else:
        lvl = int(spec)
        cmd = [args.zstd, "-q", "-f", "-T1"]
        if lvl > 19:
            cmd.append("--ultra")
        cmd += [f"-{lvl}", "-o", out, inp]
    return cmd


def decode_cmd(kind, spec, enc, out, args):
    if kind == "echo":
        return [args.echo, "dec", enc, out]
    return [args.zstd, "-q", "-f", "-d", "-o", out, enc]


def run_once(cmd, args, hwm_so, bm):
    """Run one pinned command; return wall seconds, VmHWM KiB, rc, stderr."""
    full = list(cmd)
    if args.pinned:
        full = ["taskset", "-c", str(args.core)] + full
    env = dict(os.environ)
    if hwm_so:
        env["LD_PRELOAD"] = hwm_so
    t0 = time.perf_counter()
    try:
        r = subprocess.run(full, capture_output=True, env=env, timeout=args.timeout)
        dt = time.perf_counter() - t0
        rc = r.returncode
        err = r.stderr
    except subprocess.TimeoutExpired:
        dt = time.perf_counter() - t0
        rc = -9
        err = b"timeout"
    m = re.search(rb"HWM (\d+) KiB", err)
    hwm = int(m.group(1)) if m else -1
    return dt, hwm, rc, err


def thermal_sample(bm):
    t = bm.read_temp()
    f = bm.read_freq()
    return t, f


def measure_row(file_path, kind, spec, args, hwm_so, bm, tmpdir):
    raw_bytes = os.path.getsize(file_path)
    label = codec_label(kind, spec)
    enc_path = os.path.join(tmpdir, "enc.bin")
    dec_path = os.path.join(tmpdir, "dec.bin")
    ecmd = encode_cmd(kind, spec, file_path, enc_path, args)
    dcmd = decode_cmd(kind, spec, enc_path, dec_path, args)
    pinned_prefix = ["taskset", "-c", str(args.core)] if args.pinned else []
    enc_cmd_str = shlex.join(pinned_prefix + ecmd)
    dec_cmd_str = shlex.join(pinned_prefix + dcmd)

    row = {k: "" for k in CSV_FIELDS}
    row.update({
        "file": os.path.relpath(file_path, ROOT) if file_path.startswith(ROOT) else file_path,
        "raw_bytes": raw_bytes,
        "codec": label,
        "size_bytes": -1,
        "ratio": 0.0,
        "enc_wall_median_s": 0.0,
        "enc_mb_s": 0.0,
        "enc_hwm_kib": -1,
        "dec_wall_median_s": 0.0,
        "dec_mb_s": 0.0,
        "dec_hwm_kib": -1,
        "reps": args.reps,
        "roundtrip_ok": False,
        "size_stable": False,
        "core": args.core,
        "pinned": bool(args.pinned),
        "load1_start": -1,
        "load1_end": -1,
        "load1_max": -1,
        "enc_cmd": enc_cmd_str,
        "dec_cmd": dec_cmd_str,
    })
    loads = []
    temps = []
    freqs = []
    throttle_seen = 0
    throttle_known = False

    def sample_env():
        nonlocal throttle_seen, throttle_known
        loads.append(read_loadavg())
        t, f = thermal_sample(bm)
        if t is not None:
            temps.append(t)
        if f:
            freqs.extend(f)
        th = bm.read_throttled()
        if th is not None:
            throttle_known = True
            throttle_seen |= th

    sample_env()
    enc_walls, enc_hwms, sizes = [], [], []
    enc_ok = True
    for _ in range(args.reps):
        dt, hwm, rc, err = run_once(ecmd, args, hwm_so, bm)
        sample_env()
        if rc != 0:
            enc_ok = False
            print(f"  encode failed ({label}, {row['file']}): rc={rc} {err[-200:]!r}", file=sys.stderr)
            break
        enc_walls.append(dt)
        enc_hwms.append(hwm)
        sizes.append(os.path.getsize(enc_path))

    if not enc_ok or not enc_walls:
        row["roundtrip_ok"] = False
        row["size_stable"] = False
        row["load1_start"] = loads[0] if loads else -1
        row["load1_end"] = loads[-1] if loads else -1
        row["load1_max"] = max(loads) if loads else -1
        return row

    size_bytes = sizes[0]
    size_stable = all(s == size_bytes for s in sizes)
    dec_walls, dec_hwms = [], []
    dec_ok = True
    for i in range(args.reps):
        dt, hwm, rc, err = run_once(dcmd, args, hwm_so, bm)
        sample_env()
        if rc != 0:
            dec_ok = False
            print(f"  decode failed ({label}, {row['file']}): rc={rc} {err[-200:]!r}", file=sys.stderr)
            break
        dec_walls.append(dt)
        dec_hwms.append(hwm)
        if i == 0 and not files_equal(file_path, dec_path):
            dec_ok = False
            print(f"  roundtrip mismatch ({label}, {row['file']})", file=sys.stderr)
            break

    enc_med = statistics.median(enc_walls)
    dec_med = statistics.median(dec_walls) if dec_walls else 0.0
    row.update({
        "size_bytes": size_bytes,
        "ratio": round(size_bytes / raw_bytes, 6) if raw_bytes else 0.0,
        "enc_wall_median_s": round(enc_med, 6),
        "enc_mb_s": round(raw_bytes / enc_med / 1e6, 3) if enc_med > 0 else 0.0,
        "enc_hwm_kib": int(statistics.median(enc_hwms)) if enc_hwms else -1,
        "dec_wall_median_s": round(dec_med, 6),
        "dec_mb_s": round(raw_bytes / dec_med / 1e6, 3) if dec_med > 0 else 0.0,
        "dec_hwm_kib": int(statistics.median(dec_hwms)) if dec_hwms else -1,
        "roundtrip_ok": bool(enc_ok and dec_ok),
        "size_stable": bool(size_stable),
        "load1_start": round(loads[0], 2) if loads else -1,
        "load1_end": round(loads[-1], 2) if loads else -1,
        "load1_max": round(max(loads), 2) if loads else -1,
        "temp_c_max": round(max(temps), 1) if temps else "",
        "freq_mhz_min": round(min(freqs), 0) if freqs else "",
        "freq_mhz_max": round(max(freqs), 0) if freqs else "",
        "throttle": (f"0x{throttle_seen:x}" if throttle_known else ""),
    })
    return row


def print_table(rows, meta):
    print(f"core={meta['core']} pinned={meta['pinned']} reps={meta['reps']} "
          f"load1={meta['loadavg_start']:.2f}->{meta['loadavg_end']:.2f} "
          f"contention={'yes' if meta['contention'] else 'no'}")
    hdr = f"{'file':<28} {'codec':<16} {'size(B)':>10} {'ratio':>7} " \
          f"{'enc(s)':>8} {'encMB/s':>8} {'dec(s)':>8} {'decMB/s':>8} " \
          f"{'encHWM':>8} {'decHWM':>8} {'ok':>3}"
    print(hdr)
    print("-" * len(hdr))
    for r in rows:
        print(f"{r['file']:<28} {r['codec']:<16} {str(r['size_bytes']):>10} "
              f"{r['ratio']:>7.4f} {r['enc_wall_median_s']:>8.3f} {r['enc_mb_s']:>8.2f} "
              f"{r['dec_wall_median_s']:>8.3f} {r['dec_mb_s']:>8.2f} "
              f"{str(r['enc_hwm_kib']):>8} {str(r['dec_hwm_kib']):>8} "
              f"{'yes' if r['roundtrip_ok'] else 'NO':>3}")


def run_child(args):
    bm = load_monitor_module()
    files = discover_files(args)
    codecs = build_codecs(args)
    if not files:
        print("no input files selected", file=sys.stderr)
        return 2
    if args.list:
        for f in files:
            print(f)
        for kind, spec in codecs:
            print(codec_label(kind, spec))
        return 0

    echo_path = os.path.abspath(args.echo)
    if not os.path.exists(echo_path):
        print(f"echo binary not found: {echo_path}", file=sys.stderr)
        return 2
    args.echo = echo_path
    if args.zstd_levels and not shutil.which(args.zstd):
        print(f"zstd binary not found: {args.zstd}", file=sys.stderr)
        return 2
    if args.pinned and not shutil.which("taskset"):
        print("taskset not found; running unpinned", file=sys.stderr)
        args.pinned = False

    tmpdir = tempfile.mkdtemp(prefix="echo_matrix_")
    hwm_so = compile_hwm(tmpdir)
    if not hwm_so:
        print("warning: could not build bench_hwm.c; VmHWM will be -1", file=sys.stderr)

    rev, dirty = git_rev()
    load_start = read_loadavg()
    t_start, f_start = thermal_sample(bm)
    rows = []
    try:
        for file_path in files:
            for kind, spec in codecs:
                print(f"[matrix] {os.path.relpath(file_path, ROOT)} :: {codec_label(kind, spec)}",
                      file=sys.stderr, flush=True)
                rows.append(measure_row(file_path, kind, spec, args, hwm_so, bm, tmpdir))
    finally:
        shutil.rmtree(tmpdir, ignore_errors=True)

    load_end = read_loadavg()
    t_end, f_end = thermal_sample(bm)
    max_load = max([r["load1_max"] for r in rows if isinstance(r.get("load1_max"), (int, float))] + [load_start, load_end])
    meta = {
        "timestamp": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "hostname": platform.node(),
        "kernel": platform.release(),
        "nproc": os.cpu_count(),
        "core": args.core,
        "pinned": bool(args.pinned),
        "reps": args.reps,
        "echo": args.echo,
        "echo_sha256": sha256_file(args.echo),
        "zstd_version": zstd_version(args.zstd) if args.zstd_levels else "",
        "git_rev": rev,
        "git_dirty": dirty,
        "loadavg_start": round(load_start, 2),
        "loadavg_end": round(load_end, 2),
        "loadavg_max": round(max_load, 2),
        "contention": bool(max_load > 2.0),
        "temp_start_c": t_start,
        "temp_end_c": t_end,
        "freq_start_mhz": f_start,
        "freq_end_mhz": f_end,
        "files": [os.path.relpath(f, ROOT) if f.startswith(ROOT) else f for f in files],
        "codecs": [codec_label(k, s) for k, s in codecs],
        "command": shlex.join([sys.executable, os.path.abspath(__file__)] + sys.argv[1:]),
    }
    if args.csv:
        with open(args.csv, "w", newline="") as f:
            w = csv.DictWriter(f, fieldnames=CSV_FIELDS)
            w.writeheader()
            for r in rows:
                w.writerow(r)
    if args.json:
        with open(args.json, "w") as f:
            json.dump({"meta": meta, "rows": rows}, f, indent=2)
    print_table(rows, meta)
    if meta["contention"]:
        print(f"note: shared-host contention (max load1 {meta['loadavg_max']:.2f}); "
              "sizes are exact, wall times are medians under load", file=sys.stderr)
    return 0


def run_parent(args):
    """Re-exec under bench_monitor.py and fold its thermal summary into JSON."""
    fd, log_path = tempfile.mkstemp(prefix="echo_matrix_monitor_", suffix=".log")
    os.close(fd)
    env = dict(os.environ)
    env["ECHO_MATRIX_MONITORED"] = "1"
    cmd = [sys.executable, MONITOR, sys.executable, os.path.abspath(__file__)] + sys.argv[1:]
    try:
        with open(log_path, "wb") as logf:
            r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=logf, env=env)
        with open(log_path, "rb") as logf:
            raw = logf.read()
        text = raw.decode(errors="replace")
        sys.stdout.buffer.write(r.stdout)
        sys.stdout.flush()
        if text:
            sys.stderr.write(text)
        monitor_lines = [ln for ln in text.splitlines() if ln.startswith("monitor:")]
        if args.json and os.path.exists(args.json):
            try:
                with open(args.json) as f:
                    data = json.load(f)
                data["meta"]["monitor"] = monitor_lines
                with open(args.json, "w") as f:
                    json.dump(data, f, indent=2)
            except Exception as exc:
                print(f"warning: could not fold monitor summary into JSON: {exc}", file=sys.stderr)
        return r.returncode
    finally:
        try:
            os.unlink(log_path)
        except OSError:
            pass


def main():
    ap = argparse.ArgumentParser(
        description="Core-pinned benchmark matrix with thermal logging, exact sizes, wall medians and VmHWM.",
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    ap.add_argument("--files", nargs="*", default=[], help="input files")
    ap.add_argument("--corpora", nargs="*", default=[],
                    help="corpus names (tests-data canterbury calgary silesia enwik8) or dirs")
    ap.add_argument("--profiles", nargs="*", default=["zfast", "auto"], help="echo profiles")
    ap.add_argument("--zstd-levels", nargs="*", type=int, default=[1, 19], help="zstd levels")
    ap.add_argument("--reps", type=int, default=3, help="repetitions per encode/decode (median)")
    ap.add_argument("--core", type=int, default=2, help="CPU core for taskset pinning")
    ap.add_argument("--no-pin", dest="pinned", action="store_false", default=True,
                    help="do not pin with taskset")
    ap.add_argument("--csv", default="", help="write CSV rows to this path")
    ap.add_argument("--json", default="", help="write JSON metadata + rows to this path")
    ap.add_argument("--monitor", dest="monitor", action="store_true", default=True,
                    help="wrap the run in bench_monitor.py (default)")
    ap.add_argument("--no-monitor", dest="monitor", action="store_false",
                    help="skip the outer bench_monitor.py wrapper")
    ap.add_argument("--timeout", type=int, default=600, help="per-command timeout in seconds")
    ap.add_argument("--max-size", type=float, default=16.0,
                    help="skip files larger than this many MB (0 = no cap)")
    ap.add_argument("--echo", default=os.path.join(ROOT, "echo"), help="echo binary")
    ap.add_argument("--zstd", default="zstd", help="zstd binary")
    ap.add_argument("--list", action="store_true", help="list selected files and codecs, then exit")
    args = ap.parse_args()
    if args.reps < 1:
        ap.error("--reps must be >= 1")
    if args.core < 0:
        ap.error("--core must be >= 0")

    if args.monitor and os.environ.get("ECHO_MATRIX_MONITORED") != "1" and not args.list:
        return run_parent(args)
    return run_child(args)


if __name__ == "__main__":
    sys.exit(main())
