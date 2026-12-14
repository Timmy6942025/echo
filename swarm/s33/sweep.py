#!/usr/bin/env python3
"""Compiler-flag sweep for every Echo file codec.

Work is confined to this directory (a snapshot copy of the core).  The core
sources under /home/timmy/echo are only ever read, never modified.

Method
------
* Reference ("golden") encodings are produced by the project's stock flags
  (-O3 -march=native -funroll-loops -flto -std=c11).
* Every candidate build must reproduce every golden encoding byte-for-byte
  AND decode it back to the original bytes exactly.  Any mismatch disqualifies
  the flag set.
* For valid builds, each (corpus, codec) combination is timed with 5 repeats
  for encode and 5 repeats for decode.  MB/s = input bytes / wall seconds
  (encode) and original bytes / wall seconds (decode).  The median of the 5
  repeats is reported.

Usage: python3 sweep.py
"""
import hashlib
import json
import os
import statistics
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from build import build

# ---------------------------------------------------------------------------
# Configuration
# ---------------------------------------------------------------------------
CORPORA = ["telemetry.txt", "logs.txt", "json.txt", "binary.bin", "random.bin"]
CODECS = ["max", "fast", "lite", "numeric", "raw", "auto",
          "byte", "lz", "autofast", "lzs"]
REPEATS = 5

BASE = ["-O3", "-march=native", "-funroll-loops", "-flto", "-std=c11"]
FLAGSETS = [
    ("base",            BASE),
    ("O2",              ["-O2", "-std=c11"]),
    ("O3",              ["-O3", "-std=c11"]),
    ("Ofast",           ["-Ofast", "-std=c11"]),
    ("O3_unroll",       ["-O3", "-march=native", "-funroll-loops", "-std=c11"]),
    ("O3_lto",          ["-O3", "-march=native", "-flto", "-std=c11"]),
    ("O3_mcpunative",   ["-O3", "-mcpu=native", "-funroll-loops", "-flto", "-std=c11"]),
    ("O3_cortex_a72",   ["-O3", "-mcpu=cortex-a72", "-funroll-loops", "-flto", "-std=c11"]),
    ("O3_armv8_tune_a72", ["-O3", "-march=armv8-a+crc", "-mtune=cortex-a72",
                           "-funroll-loops", "-flto", "-std=c11"]),
    ("O3_tune_native",  ["-O3", "-mtune=native", "-funroll-loops", "-flto", "-std=c11"]),
    ("O3_noplt",        BASE + ["-fno-plt"]),
    ("O3_ofp",          BASE + ["-fomit-frame-pointer"]),
    ("O3_noplt_ofp",    BASE + ["-fno-plt", "-fomit-frame-pointer"]),
    ("Ofast_lto",       ["-Ofast", "-march=native", "-funroll-loops", "-flto", "-std=c11"]),
    ("pgo",             BASE),   # built specially below
]
PGO_TRAIN = [("telemetry.txt", "max"), ("telemetry.txt", "byte"),
             ("json.txt", "lz"), ("binary.bin", "auto"),
             ("logs.txt", "numeric"), ("random.bin", "raw")]

WORK = os.path.join(HERE, "sweep_work")
GOLD = os.path.join(WORK, "golden")
TMP = os.path.join(WORK, "tmp")
STATE_PATH = os.path.join(WORK, "state.json")
LOG_PATH = os.path.join(HERE, "sweep.log")
for d in (WORK, GOLD, TMP):
    os.makedirs(d, exist_ok=True)


def log(msg):
    line = "[%s] %s" % (time.strftime("%Y-%m-%d %H:%M:%S"), msg)
    with open(LOG_PATH, "a") as f:
        f.write(line + "\n")
        f.flush()
    print(line, flush=True)


def sha(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def load_state():
    if os.path.exists(STATE_PATH):
        with open(STATE_PATH) as f:
            return json.load(f)
    return {"golden": {}, "results": {}}


def save_state(st):
    tmp = STATE_PATH + ".tmp"
    with open(tmp, "w") as f:
        json.dump(st, f, indent=1)
    os.replace(tmp, STATE_PATH)


def run(cmd, timeout=1800):
    subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL,
                   stderr=subprocess.DEVNULL, timeout=timeout)


def make_golden(st, exe):
    for c in CORPORA:
        for codec in CODECS:
            key = c + "." + codec
            out = os.path.join(GOLD, key + ".enc")
            if key in st["golden"] and os.path.exists(out):
                continue
            run([exe, "enc", os.path.join(HERE, c), out, codec])
            st["golden"][key] = sha(out)
            save_state(st)
            log("golden %s %s" % (c, codec))
    return st


def build_flagset(name, flags):
    if name == "pgo":
        prof = os.path.join(WORK, "pgo_prof")
        os.makedirs(prof, exist_ok=True)
        # Use the SAME object paths for the generate and use builds: GCC keys
        # .gcda files by the object path, so a different directory name here
        # would silently leave the PGO build with no profile data at all.
        gen = build(name, flags, generate=prof)
        for c, codec in PGO_TRAIN:
            run([gen, "enc", os.path.join(HERE, c),
                 os.path.join(TMP, "train.enc"), codec])
            run([gen, "dec", os.path.join(TMP, "train.enc"),
                 os.path.join(TMP, "train.out")])
        ngcda = sum(len(fs) for _, _, fs in os.walk(prof))
        log("pgo training produced %d .gcda files" % ngcda)
        return build(name, flags, use=prof)
    return build(name, flags)


def verify(exe, st):
    """Return list of (corpus, codec, kind) mismatches."""
    bad = []
    for c in CORPORA:
        for codec in CODECS:
            key = c + "." + codec
            enc = os.path.join(TMP, key + ".enc")
            dec = os.path.join(TMP, key + ".out")
            run([exe, "enc", os.path.join(HERE, c), enc, codec])
            if sha(enc) != st["golden"][key]:
                bad.append((c, codec, "encoding"))
                continue
            run([exe, "dec", enc, dec])
            if sha(dec) != sha(os.path.join(HERE, c)):
                bad.append((c, codec, "roundtrip"))
    return bad


def timed(exe, args, outbytes):
    t0 = time.perf_counter()
    run([exe] + args)
    secs = time.perf_counter() - t0
    return outbytes / secs / 1e6 if secs > 0 else 0.0


def benchmark(exe):
    """median MB/s per (corpus, codec) for enc and dec."""
    data = {}
    for c in CORPORA:
        path = os.path.join(HERE, c)
        size = os.path.getsize(path)
        for codec in CODECS:
            key = c + "." + codec
            enc = os.path.join(TMP, key + ".bench.enc")
            dec = os.path.join(TMP, key + ".bench.out")
            es, ds = [], []
            for _ in range(REPEATS):
                es.append(timed(exe, ["enc", path, enc, codec], size))
            # decode the encoding produced by this same binary
            for _ in range(REPEATS):
                ds.append(timed(exe, ["dec", enc, dec], size))
            data[key] = {"enc": es, "dec": ds}
    return data


def fmt(v):
    return "%.3f" % v


def write_results(st):
    """Produce RESULTS.md from state."""
    res = st["results"]
    lines = []
    A = lines.append
    valid = [(n, r) for n, r in res.items() if r.get("valid")]
    invalid = [(n, r) for n, r in res.items() if not r.get("valid")]
    A("# Echo compiler-flag sweep — results\n")
    A("Measured on Raspberry Pi 4B (Cortex-A72, 4 cores, aarch64), "
      "GCC 14.2.0.  Other swarm agents were running concurrently, so wall "
      "times carry contention noise; each cell is the median of %d repeats "
      "and the machine load average is recorded per flag set.\n" % REPEATS)
    A("## Method\n")
    A("- **Corpora (%d):** %s.\n" % (len(CORPORA), ", ".join(CORPORA)))
    A("- **Codecs (%d):** %s (all file CLI profiles).\n" % (len(CODECS), ", ".join(CODECS)))
    A("- **Reference:** `-O3 -march=native -funroll-loops -flto -std=c11` "
      "(the project default).  Its encodings are the golden bitstreams.\n")
    A("- **Validity gate:** every candidate must produce a byte-identical "
      "encoding for all %d corpus/codec pairs and an exact round trip back "
      "to the source bytes; failures are excluded from the speed ranking.\n"
      % (len(CORPORA) * len(CODECS)))
    A("- **MB/s:** source bytes / wall-clock encode seconds; original bytes / "
      "wall-clock decode seconds.\n\n")

    A("## Flag sets\n")
    A("| ID | CFLAGS | Valid | Load avg |")
    A("|---|---|---|---|")
    for name, flags in FLAGSETS:
        r = res.get(name, {})
        cflags = " ".join(flags)
        if name == "pgo":
            cflags += " + -fprofile-generate/-fprofile-use"
        ok = "yes" if r.get("valid") else ("no" if r else "pending")
        A("| %s | `%s` | %s | %s |" %
          (name, cflags, ok, r.get("load", "-")))
    A("")

    if invalid:
        A("### Disqualified (output changed)\n")
        for n, r in invalid:
            A("- **%s**: %s" % (n, ", ".join("%s/%s (%s)" % b for b in r["bad"][:12])))
            if len(r["bad"]) > 12:
                A("  ... and %d more" % (len(r["bad"]) - 12))
        A("")

    if valid:
        # Per-flag-set corpus table: median across codecs of the per-cell medians.
        A("## Throughput by flag set (median over %d codecs)\n" % len(CODECS))
        A("Each cell is encode MB/s (decode MB/s in parentheses), median of "
          "%d repeats per corpus/codec.\n" % REPEATS)
        hdr = "| ID | " + " | ".join(CORPORA) + " | Overall enc | Overall dec |"
        A(hdr)
        A("|---|" + "---:|" * (len(CORPORA) + 2))
        for n, r in valid:
            d = r["data"]
            cells = []
            e_secs = d_secs = 0.0
            total_bytes = 0
            for c in CORPORA:
                ev = [statistics.median(d[c + "." + k]["enc"]) for k in CODECS]
                dv = [statistics.median(d[c + "." + k]["dec"]) for k in CODECS]
                size = os.path.getsize(os.path.join(HERE, c))
                # Display: median MB/s over codecs for this corpus.
                cells.append("%s (%s)" % (fmt(statistics.median(ev)),
                                          fmt(statistics.median(dv))))
                # Overall: total bytes / total time (mean seconds per codec).
                e_secs += statistics.mean([size / v / 1e6 for v in ev])
                d_secs += statistics.mean([size / v / 1e6 for v in dv])
                total_bytes += size
            A("| %s | %s | %s | %s |" %
              (n, " | ".join(cells),
               fmt(total_bytes / e_secs / 1e6),
               fmt(total_bytes / d_secs / 1e6)))
        A("")

        # Per-codec detail for winner and baseline.
        best = max(valid, key=lambda nr: sum(
            statistics.median(nr[1]["data"][c + "." + k]["enc"])
            for c in CORPORA for k in CODECS))
        A("## Per-codec detail: `%s` (fastest valid) vs `base`\n" % best[0])
        A("| Codec | Corpus | base enc | %s enc | base dec | %s dec |" %
          (best[0], best[0]))
        A("|---|---|---:|---:|---:|---:|")
        bd = dict(res)["base"]["data"]
        wd = best[1]["data"]
        for k in CODECS:
            for c in CORPORA:
                key = c + "." + k
                A("| %s | %s | %s | %s | %s | %s |" % (
                    k, c,
                    fmt(statistics.median(bd[key]["enc"])),
                    fmt(statistics.median(wd[key]["enc"])),
                    fmt(statistics.median(bd[key]["dec"])),
                    fmt(statistics.median(wd[key]["dec"]))))
        A("")
        A("## Recommendation\n")
        A("**CFLAGS:** `%s`\n" % " ".join(dict(FLAGSETS)[best[0]]))
        A("This is the fastest flag set that kept all %d encodings "
          "byte-identical and all %d round trips byte-exact.  Compare with "
          "the project default `%s`.\n" %
          (len(CORPORA) * len(CODECS), len(CORPORA) * len(CODECS),
           " ".join(BASE)))
        A("Raw per-cell timings (MB/s, 5 repeats each) are in "
          "`sweep_work/state.json`; the full build log is `sweep.log`.\n")

    with open(os.path.join(HERE, "RESULTS.md"), "w") as f:
        f.write("\n".join(lines))


def main():
    st = load_state()
    log("sweep start: %d flagsets, %d corpora, %d codecs, %d repeats" %
        (len(FLAGSETS), len(CORPORA), len(CODECS), REPEATS))
    base_exe = os.path.join(HERE, "build", "base", "echo")
    if not os.path.exists(base_exe):
        log("building reference binary")
        base_exe = build("base", BASE)
    make_golden(st, base_exe)

    for name, flags in FLAGSETS:
        if name in st["results"] and st["results"][name].get("done"):
            log("skip already measured %s" % name)
            continue
        log("build %s: %s" % (name, " ".join(flags)))
        try:
            exe = build_flagset(name, flags)
        except subprocess.CalledProcessError as e:
            st["results"][name] = {"valid": False, "done": True,
                                   "bad": [("build", "failed", str(e))]}
            save_state(st)
            log("BUILD FAILED %s" % name)
            continue
        try:
            bad = verify(exe, st)
        except subprocess.CalledProcessError as e:
            st["results"][name] = {"valid": False, "done": True,
                                   "bad": [("verify", "failed", str(e))]}
            save_state(st)
            log("VERIFY FAILED %s" % name)
            continue
        if bad:
            st["results"][name] = {"valid": False, "done": True, "bad": bad}
            save_state(st)
            write_results(st)
            log("INVALID %s: %d mismatches" % (name, len(bad)))
            continue
        load = open("/proc/loadavg").read().split()[0:3]
        log("benchmark %s (load %s)" % (name, " ".join(load)))
        data = benchmark(exe)
        st["results"][name] = {"valid": True, "done": True,
                               "data": data, "load": " ".join(load)}
        save_state(st)
        write_results(st)
        log("DONE %s valid" % name)
    write_results(st)
    log("sweep complete")


if __name__ == "__main__":
    main()
