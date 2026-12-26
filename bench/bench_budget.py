#!/usr/bin/env python3
"""Budget-selector replay: Echo vs zstd at matched speed budgets.

Portfolio (42 files): Canterbury 11 + Calgary 18 + Silesia 12 + the first
8 MiB of enwik8.  For every file the script measures exact sizes and
in-process single-thread encode/decode speeds for a curated Echo profile
portfolio and for zstd levels 1..22 (libzstd via ctypes), verifies every
roundtrip, and then replays each budget B (MB/s): the smallest profile
whose measured speed is >= B is selected (strict no-fallback: if no
profile meets the budget the cell is a loss).  A budget point is won when
Echo's selected size is strictly smaller than zstd's.

Speed convention: in-process codec time, excluding process startup and
file I/O.  Echo's CLI prints this as `time=...s (X MB/s)`; zstd is timed
around ZSTD_compressCCtx / ZSTD_decompressDCtx.  Wall times are noisy on
a shared box; use --reps and re-run when the box is idle.  Sizes are
deterministic and are the primary evidence.  CPU-time columns use
`ECHO_CPU_TIME=1` when the Echo binary supports it (the B5 lab selector
build); on master the script falls back to wall time for CPU fields.
When the CLI's 3-decimal `time=` rounds to 0.000 s (fast profiles on
small files), the script falls back to external wall time around the
process, which includes startup and is conservative.  `elzai:1048576`
is the shipped single-stream elza profile (one 1 GiB block, identical
to the B5 lab `elza` token).

Single-core comparison: by default the benchmark process is pinned to
one CPU with os.sched_setaffinity, so in-process zstd and Echo
subprocesses (including Echo's block-encoder workers) are confined to
one core.  Use --cpu N to choose a core or --cpu -1 to disable pinning.
Cache entries record the Echo binary hash, libzstd version and each
input's size/SHA-256; a changed binary, library or input invalidates the
affected cached measurements.  Use --offline to replay a recorded cache
without identity validation (combine with --no-echo --no-zstd for pure
replay).

Usage:
  python3 bench/bench_budget.py --corpora-root /path/to/corpora
  python3 bench/bench_budget.py --corpora-root corpora --mode decode \
      --budgets 1 2 5 10 50 200 600 --cache /tmp/budget_cache.json
"""
import argparse, ctypes, ctypes.util, hashlib, json, os, re, shutil, statistics
import subprocess, sys, tempfile, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CACHE_VERSION = 3
DEFAULT_BUDGETS = [1, 2, 5, 10, 50, 200, 600]
DEFAULT_ECHO = ["raw", "turbo", "lz", "lzsf", "lzs", "zfast", "zf4", "zfca",
                "elzaf:2048", "elzai:2048", "elzai:1048576", "auto", "ppmv2",
                "aurora", "zf5", "zf6", "zf7", "cmfast", "cmfast2", "aurora3", "aurora3f",
                "aurora3s", "aurora3s46", "aurora3s27", "aurora3s16", "aurora4", "aurora5", "aurora6", "aurora6x",
                "aurora6bcj", "zf5:1048576", "zf5:65536", "zf5bcj2", "zf5bcj", "fppm",
                "lzma2", "lzma2blk", "fastrec"]
SLOW_ECHO = {"auto", "ppmv2", "elzai:1048576", "elzai:2048", "max", "text",
             "nci", "bin", "long", "small", "ppm", "lzma2", "lzma2blk", "fastrec"}
DEFAULT_ZSTD = [1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17,
                18, 19, 20, 21, 22]
CORPORA = [("canterbury", 11), ("calgary", 18), ("silesia", 12)]


def discover_files(corpora_root, workdir):
    files = []
    for corpus, _n in CORPORA:
        d = os.path.join(corpora_root, corpus)
        if not os.path.isdir(d):
            sys.exit(f"missing corpus dir: {d}")
        for name in sorted(os.listdir(d)):
            p = os.path.join(d, name)
            if os.path.isfile(p) and os.path.getsize(p) > 0:
                files.append((corpus, name, p))
    enwik = os.path.join(corpora_root, "enwik", "enwik8")
    if not os.path.isfile(enwik):
        sys.exit(f"missing enwik8: {enwik}")
    slice_path = os.path.join(workdir, "enwik8_8m")
    if not os.path.isfile(slice_path) or os.path.getsize(slice_path) != 8 << 20:
        os.makedirs(workdir, exist_ok=True)
        with open(enwik, "rb") as src, open(slice_path, "wb") as dst:
            dst.write(src.read(8 << 20))
    files.append(("enwik8", "enwik8_8m", slice_path))
    if len(files) != 42:
        sys.exit(f"expected 42 files, found {len(files)}")
    return files


class Zstd:
    def __init__(self):
        lib = ctypes.util.find_library("zstd") or "libzstd.so.1"
        self.lib = ctypes.CDLL(lib)
        L = self.lib
        L.ZSTD_compressBound.argtypes = [ctypes.c_size_t]
        L.ZSTD_compressBound.restype = ctypes.c_size_t
        L.ZSTD_createCCtx.restype = ctypes.c_void_p
        L.ZSTD_freeCCtx.argtypes = [ctypes.c_void_p]
        L.ZSTD_createDCtx.restype = ctypes.c_void_p
        L.ZSTD_freeDCtx.argtypes = [ctypes.c_void_p]
        L.ZSTD_compressCCtx.argtypes = [ctypes.c_void_p, ctypes.c_void_p,
                                        ctypes.c_size_t, ctypes.c_void_p,
                                        ctypes.c_size_t, ctypes.c_int]
        L.ZSTD_compressCCtx.restype = ctypes.c_size_t
        L.ZSTD_decompressDCtx.argtypes = [ctypes.c_void_p, ctypes.c_void_p,
                                          ctypes.c_size_t, ctypes.c_void_p,
                                          ctypes.c_size_t]
        L.ZSTD_decompressDCtx.restype = ctypes.c_size_t
        L.ZSTD_isError.argtypes = [ctypes.c_size_t]
        L.ZSTD_isError.restype = ctypes.c_uint
        L.ZSTD_versionString.argtypes = []
        L.ZSTD_versionString.restype = ctypes.c_char_p
        self.cctx = L.ZSTD_createCCtx()
        self.dctx = L.ZSTD_createDCtx()

    def version(self):
        return self.lib.ZSTD_versionString().decode("ascii", "replace")

    def measure(self, raw, level, reps, timeout):
        L = self.lib
        n = len(raw)
        cap = L.ZSTD_compressBound(n)
        cbuf = ctypes.create_string_buffer(cap)
        dbuf = ctypes.create_string_buffer(n if n else 1)
        src = ctypes.create_string_buffer(raw, n)
        best_enc = best_enc_cpu = None
        csize = 0
        for _ in range(reps):
            t0 = time.perf_counter(); c0 = time.process_time()
            csize = L.ZSTD_compressCCtx(self.cctx, cbuf, cap, src, n, level)
            dt = time.perf_counter() - t0
            dc = time.process_time() - c0
            if L.ZSTD_isError(csize):
                return None
            if best_enc is None or dt < best_enc:
                best_enc = dt
            if best_enc_cpu is None or dc < best_enc_cpu:
                best_enc_cpu = dc
            if dt > timeout:
                break
        best_dec = best_dec_cpu = None
        for _ in range(reps):
            t0 = time.perf_counter(); c0 = time.process_time()
            dsize = L.ZSTD_decompressDCtx(self.dctx, dbuf, n, cbuf, csize)
            dt = time.perf_counter() - t0
            dc = time.process_time() - c0
            if L.ZSTD_isError(dsize) or dsize != n:
                return None
            if best_dec is None or dt < best_dec:
                best_dec = dt
            if best_dec_cpu is None or dc < best_dec_cpu:
                best_dec_cpu = dc
        ok = dbuf.raw[:n] == raw
        def mbs(sec):
            if sec is None or sec <= 0:
                return 1e9
            return n / sec / 1e6
        return dict(size=int(csize), enc_s=best_enc, dec_s=best_dec,
                    enc_cpu=best_enc_cpu, dec_cpu=best_dec_cpu,
                    enc_mbs=mbs(best_enc), dec_mbs=mbs(best_dec),
                    enc_cpu_mbs=mbs(best_enc_cpu), dec_cpu_mbs=mbs(best_dec_cpu),
                    ok=ok)


TIME_RE = re.compile(r"time=([0-9.]+)s \(([0-9.]+) MB/s\)")
WALL_RE = re.compile(r"wall=([0-9.]+)s")
CPU_RE = re.compile(r"cpu=([0-9.]+)s")


def echo_measure(echo, path, raw, profile, reps, timeout, workdir):
    tmp_enc = os.path.join(workdir, "tmp.echo")
    tmp_dec = os.path.join(workdir, "tmp.out")
    env = dict(os.environ)
    env["ECHO_CPU_TIME"] = "1"
    best_enc = best_enc_cpu = None
    best_dec = best_dec_cpu = None
    size = None
    for _ in range(reps):
        t0 = time.perf_counter()
        try:
            r = subprocess.run([echo, "enc", path, tmp_enc, profile],
                               stdout=subprocess.DEVNULL, stderr=subprocess.PIPE,
                               timeout=timeout, env=env)
        except subprocess.TimeoutExpired:
            return None
        ext_dt = time.perf_counter() - t0
        if r.returncode != 0:
            return None
        err = r.stderr.decode(errors="replace")
        m = TIME_RE.search(err)
        if not m:
            return None
        mw = WALL_RE.search(err)
        dt = float(mw.group(1)) if mw else float(m.group(1))
        if dt <= 0:
            dt = ext_dt
        best_enc = dt if best_enc is None else min(best_enc, dt)
        mc = CPU_RE.search(err)
        dc = float(mc.group(1)) if mc else dt
        best_enc_cpu = dc if best_enc_cpu is None else min(best_enc_cpu, dc)
        size = os.path.getsize(tmp_enc)
        if dt > timeout:
            break
    for _ in range(reps):
        t0 = time.perf_counter()
        try:
            r = subprocess.run([echo, "dec", tmp_enc, tmp_dec],
                               stdout=subprocess.DEVNULL, stderr=subprocess.PIPE,
                               timeout=timeout, env=env)
        except subprocess.TimeoutExpired:
            return None
        ext_dt = time.perf_counter() - t0
        if r.returncode != 0:
            return None
        err = r.stderr.decode(errors="replace")
        m = TIME_RE.search(err)
        if not m:
            return None
        mw = WALL_RE.search(err)
        dt = float(mw.group(1)) if mw else float(m.group(1))
        if dt <= 0:
            dt = ext_dt
        best_dec = dt if best_dec is None else min(best_dec, dt)
        mc = CPU_RE.search(err)
        dc = float(mc.group(1)) if mc else dt
        best_dec_cpu = dc if best_dec_cpu is None else min(best_dec_cpu, dc)
    with open(tmp_dec, "rb") as f:
        ok = f.read() == raw
    n = len(raw)
    def mbs(sec):
        if sec is None or sec <= 0:
            return 1e9
        return n / sec / 1e6
    return dict(size=size, enc_s=best_enc, dec_s=best_dec,
                enc_cpu=best_enc_cpu, dec_cpu=best_dec_cpu,
                enc_mbs=mbs(best_enc), dec_mbs=mbs(best_dec),
                enc_cpu_mbs=mbs(best_enc_cpu), dec_cpu_mbs=mbs(best_dec_cpu),
                ok=ok)


def file_identity(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return {"size": os.path.getsize(path), "sha256": h.hexdigest()}


def data_identity(raw):
    return {"size": len(raw), "sha256": hashlib.sha256(raw).hexdigest()}


def ensure_meta(cache):
    meta = cache.setdefault("meta", {})
    meta.setdefault("inputs", {})
    return meta


def drop_file_entries(cache, key):
    prefix = key + "|"
    for section in ("echo", "zstd"):
        for k in [k for k in cache.get(section, {}) if k.startswith(prefix)]:
            del cache[section][k]


def pin_cpu(cpu):
    if cpu is None:
        if hasattr(os, "sched_getaffinity"):
            try:
                cpu = min(os.sched_getaffinity(0))
            except OSError:
                cpu = -1
        else:
            cpu = -1
    if cpu is not None and cpu >= 0:
        if not hasattr(os, "sched_setaffinity"):
            sys.stderr.write("warning: sched_setaffinity unavailable; not pinning\n")
            return None
        try:
            os.sched_setaffinity(0, {cpu})
            sys.stderr.write(f"pinned benchmark to CPU {cpu}\n")
            return cpu
        except OSError as e:
            sys.stderr.write(f"warning: could not pin to CPU {cpu}: {e}\n")
            return None
    sys.stderr.write("benchmark not pinned to a single CPU\n")
    return None


def load_cache(path, offline=False):
    if path and os.path.exists(path):
        try:
            with open(path) as f:
                loaded = json.load(f)
            ver = loaded.get("version")
            if ver == CACHE_VERSION:
                loaded.setdefault("echo", {})
                loaded.setdefault("zstd", {})
                ensure_meta(loaded)
                return loaded
            if offline and ver == 2:
                loaded.setdefault("echo", {})
                loaded.setdefault("zstd", {})
                return loaded
            if ver == 2 and not offline:
                sys.stderr.write("cache is version 2 without identity metadata; "
                                 "ignoring it (use --offline to replay it)\n")
        except Exception:
            pass
    return {"version": CACHE_VERSION, "echo": {}, "zstd": {},
            "meta": {"inputs": {}}}


def save_cache(path, cache):
    if not path:
        return
    cache["version"] = CACHE_VERSION
    ensure_meta(cache)
    tmp = path + ".tmp"
    with open(tmp, "w") as f:
        json.dump(cache, f)
    os.replace(tmp, path)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--corpora-root", default=os.path.join(ROOT, "corpora"))
    ap.add_argument("--echo", default=os.path.join(ROOT, "echo"))
    ap.add_argument("--mode", choices=["decode", "encode", "both"],
                    default="decode")
    ap.add_argument("--budgets", nargs="*", type=float,
                    default=DEFAULT_BUDGETS)
    ap.add_argument("--echo-profiles", nargs="*", default=DEFAULT_ECHO)
    ap.add_argument("--zstd-levels", nargs="*", type=int, default=DEFAULT_ZSTD)
    ap.add_argument("--reps", type=int, default=3)
    ap.add_argument("--reps-large", type=int, default=1)
    ap.add_argument("--speed", choices=["wall", "cpu"], default="wall")
    ap.add_argument("--timeout", type=float, default=120.0,
                    help="per encode/decode timeout (s)")
    ap.add_argument("--skip-slow-over", type=float, default=2.0,
                    help="skip slow Echo profiles on files larger than this MB")
    ap.add_argument("--cache", default="/tmp/echo_budget_cache.json")
    ap.add_argument("--workdir", default="/tmp/echo_budget_work")
    ap.add_argument("--no-zstd", action="store_true")
    ap.add_argument("--no-echo", action="store_true")
    ap.add_argument("--json-out", default="")
    ap.add_argument("--limit", type=int, default=0,
                    help="only the first N files (testing)")
    ap.add_argument("--only", default="",
                    help="only files whose corpus/name contains this substring")
    ap.add_argument("--corpora", nargs="*", default=None,
                    help="only these corpora (canterbury calgary silesia enwik8)")
    ap.add_argument("--remeasure", action="store_true",
                    help="re-measure cached entries instead of reusing them")
    ap.add_argument("--offline", action="store_true",
                    help="reuse cache entries without validating binary/input identities")
    ap.add_argument("--cpu", type=int, default=None,
                    help="pin benchmark process and Echo children to this CPU; "
                         "-1 disables (default: first allowed CPU)")
    args = ap.parse_args()

    os.makedirs(args.workdir, exist_ok=True)
    files = discover_files(args.corpora_root, args.workdir)
    if args.corpora:
        files = [f for f in files if f[0] in args.corpora]
    if args.only:
        files = [f for f in files if args.only in f"{f[0]}/{f[1]}"]
    if args.limit:
        files = files[:args.limit]
    if not args.offline and args.cache and os.path.exists(args.cache):
        try:
            with open(args.cache) as f:
                ver = json.load(f).get("version")
        except Exception:
            ver = None
        if ver == 2:
            sys.exit(f"cache {args.cache} is schema v2 without identity metadata; "
                     f"use --offline to replay it or choose a new --cache path")
    cpu = pin_cpu(args.cpu)
    cache = load_cache(args.cache, offline=args.offline)
    meta = ensure_meta(cache)
    old_cpu = meta.get("cpu")
    if not args.offline and "cpu" in meta and old_cpu != cpu:
        if cache["echo"] or cache["zstd"]:
            sys.stderr.write(f"CPU pin state changed ({old_cpu} -> {cpu}); "
                             "clearing cached measurements\n")
        cache["echo"] = {}
        cache["zstd"] = {}
    meta["cpu"] = cpu
    zstd = None
    if not args.offline:
        if not args.no_echo or cache["echo"]:
            if os.path.exists(args.echo):
                echo_id = file_identity(args.echo)
                if meta.get("echo") != echo_id:
                    if cache["echo"]:
                        sys.stderr.write("Echo binary changed; clearing cached Echo measurements\n")
                    cache["echo"] = {}
                    meta["echo"] = echo_id
            elif cache["echo"]:
                sys.stderr.write("Echo binary missing; clearing cached Echo measurements\n")
                cache["echo"] = {}
                meta.pop("echo", None)
        if not args.no_zstd or cache["zstd"]:
            zstd = Zstd()
            zv = zstd.version()
            if meta.get("zstd") != zv:
                if cache["zstd"]:
                    sys.stderr.write(f"libzstd version changed ({meta.get('zstd')} -> {zv}); "
                                     "clearing cached zstd measurements\n")
                cache["zstd"] = {}
                meta["zstd"] = zv
        save_cache(args.cache, cache)
    if zstd is None and not args.no_zstd:
        zstd = Zstd()
    total = len(files)
    for fi, (corpus, name, path) in enumerate(files):
        raw = open(path, "rb").read()
        n = len(raw)
        reps = args.reps if n <= 2_000_000 else args.reps_large
        key = f"{corpus}/{name}"
        if not args.offline:
            iid = data_identity(raw)
            if meta["inputs"].get(key) != iid:
                if any(k.startswith(key + "|") for k in cache["echo"]) or \
                   any(k.startswith(key + "|") for k in cache["zstd"]):
                    sys.stderr.write(f"input changed: {key}; dropping cached measurements\n")
                drop_file_entries(cache, key)
                meta["inputs"][key] = iid
                save_cache(args.cache, cache)
        sys.stderr.write(f"[{fi+1}/{total}] {key} ({n} B)\n")
        if not args.no_echo:
            for prof in args.echo_profiles:
                ck = f"{key}|{prof}"
                if ck in cache["echo"] and not args.remeasure:
                    continue
                if prof in SLOW_ECHO and n > args.skip_slow_over * 1e6:
                    cache["echo"][ck] = None
                    continue
                prof_reps = 1 if prof in SLOW_ECHO else reps
                res = echo_measure(args.echo, path, raw, prof, prof_reps,
                                   args.timeout, args.workdir)
                cache["echo"][ck] = res
                save_cache(args.cache, cache)
                if res:
                    ek = "enc_mbs" if args.speed == "wall" else "enc_cpu_mbs"
                    dk = "dec_mbs" if args.speed == "wall" else "dec_cpu_mbs"
                    sys.stderr.write(f"  echo {prof:12} {res['size']:>10} B "
                                     f"enc {res[ek]:7.2f} dec {res[dk]:7.2f} "
                                     f"{'ok' if res['ok'] else 'RT_FAIL'}\n")
                else:
                    sys.stderr.write(f"  echo {prof:12} skipped/failed\n")
        if not args.no_zstd:
            for lvl in args.zstd_levels:
                ck = f"{key}|{lvl}"
                if ck in cache["zstd"] and not args.remeasure:
                    continue
                res = zstd.measure(raw, lvl, reps, args.timeout)
                cache["zstd"][ck] = res
                save_cache(args.cache, cache)
                if res:
                    ek = "enc_mbs" if args.speed == "wall" else "enc_cpu_mbs"
                    dk = "dec_mbs" if args.speed == "wall" else "dec_cpu_mbs"
                    sys.stderr.write(f"  zstd -{lvl:<2}       {res['size']:>10} B "
                                     f"enc {res[ek]:7.2f} dec {res[dk]:7.2f} "
                                     f"{'ok' if res['ok'] else 'RT_FAIL'}\n")
                else:
                    sys.stderr.write(f"  zstd -{lvl:<2}       skipped/failed\n")

    modes = ["decode", "encode"] if args.mode == "both" else [args.mode]
    report = {}
    for mode in modes:
        sp = ("dec_mbs" if mode == "decode" else "enc_mbs")
        if args.speed == "cpu":
            sp = "dec_cpu_mbs" if mode == "decode" else "enc_cpu_mbs"
        print(f"\n=== {mode}-speed budgets (MB/s, {args.speed} time) ===")
        print(f"{'B':>6} {'echo MB':>9} {'zstd MB':>9} {'wins':>6} {'%':>6} "
              f"{'echo chosen (top)':>28}")
        total_wins = total_pts = 0
        for B in args.budgets:
            ewins = 0
            esum = zsum = 0
            eok = zok = 0
            chosen = {}
            for corpus, name, path in files:
                key = f"{corpus}/{name}"
                best_e = None
                for prof in args.echo_profiles:
                    r = cache["echo"].get(f"{key}|{prof}")
                    if not r or not r.get("ok"):
                        continue
                    if r[sp] >= B and (best_e is None or r["size"] < best_e[0]):
                        best_e = (r["size"], prof)
                best_z = None
                for lvl in args.zstd_levels:
                    r = cache["zstd"].get(f"{key}|{lvl}")
                    if not r or not r.get("ok"):
                        continue
                    if r[sp] >= B and (best_z is None or r["size"] < best_z[0]):
                        best_z = (r["size"], lvl)
                if best_e is not None:
                    esum += best_e[0]
                    eok += 1
                    chosen[best_e[1]] = chosen.get(best_e[1], 0) + 1
                if best_z is not None:
                    zsum += best_z[0]
                    zok += 1
                if best_e is not None and best_z is not None and best_e[0] < best_z[0]:
                    ewins += 1
            total_wins += ewins
            total_pts += total
            top = ", ".join(f"{k}:{v}" for k, v in sorted(chosen.items(), key=lambda x: -x[1])[:3])
            print(f"{B:>6g} {esum/1e6:>9.2f} {zsum/1e6:>9.2f} "
                  f"{ewins:>3}/{total:<2} {100.0*ewins/total:>5.1f}%  {top}")
            report[f"{mode}:{B:g}"] = dict(echo_bytes=esum, zstd_bytes=zsum,
                                           wins=ewins, points=total,
                                           echo_served=eok, zstd_served=zok,
                                           chosen=chosen)
        print(f"overall {mode}: {total_wins}/{total_pts} = "
              f"{100.0*total_wins/total_pts:.1f}%")
        report[f"{mode}:overall"] = dict(wins=total_wins, points=total_pts,
                                         pct=100.0*total_wins/total_pts)
    if args.json_out:
        with open(args.json_out, "w") as f:
            json.dump(report, f, indent=2)


if __name__ == "__main__":
    main()
