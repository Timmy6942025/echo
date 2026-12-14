#!/usr/bin/env python3
"""Per-file automatic profile tuner for the Echo CLI.

Method
------
1. Read the first ``--sample-bytes`` (default 65536 = 64 KiB) of the input.
2. For every candidate profile, invoke the *existing* ``echo enc`` CLI on that
   sample (``--repeats`` times) and measure:
      * the compressed size (bytes, including Echo's 8-byte header), and
      * the wall-clock time of the CLI call (process start + file I/O + codec).
   The score is ``size * time`` (byte-seconds); the smallest score wins.
   Timing the CLI as a black box keeps every profile on an identical footing
   and avoids guessing at internal codec timings. The minimum over repeats is
   used because it is the least noisy estimator on a loaded machine.
3. Encode the *whole* file with the winning profile. (Both factors of the
   score scale linearly with input length, so a sample-based ranking is the
   same ranking one would get from a whole-file measurement.)
4. Optionally decode the result and verify it is byte-identical to the input.

Usage
-----
    python3 autotune.py INPUT OUTPUT [options]
    python3 autotune.py INPUT OUTPUT --json stats.json

Only files inside this swarm agent's directory are written by default; all
core Echo sources are left untouched.
"""

import argparse
import hashlib
import json
import os
import resource
import subprocess
import sys
import tempfile
import time

ECHO_CLI = os.environ.get("ECHO_CLI", "/home/timmy/echo/echo")
SAMPLE_BYTES = 64 * 1024
PROFILES = (
    "max", "fast", "lite", "byte", "lz", "lzs",
    "numeric", "raw", "auto", "autofast",
)


def _child_cpu():
    """CPU seconds used by terminated child processes (user + sys)."""
    r = resource.getrusage(resource.RUSAGE_CHILDREN)
    return r.ru_utime + r.ru_stime


def _run(argv):
    t0 = time.perf_counter()
    proc = subprocess.run(argv, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    dt = time.perf_counter() - t0
    if proc.returncode != 0:
        raise RuntimeError("%s failed (%d): %s" %
                           (" ".join(argv), proc.returncode,
                            proc.stderr.decode("utf-8", "replace").strip()))
    return dt, proc.stderr.decode("utf-8", "replace").strip()


def _run_timed(argv):
    """Return (wall_seconds, child_cpu_seconds, stderr) for one CLI call."""
    c0 = _child_cpu()
    wall, err = _run(argv)
    return wall, max(0.0, _child_cpu() - c0), err


def enc_once(src, dst, profile):
    """Return (compressed_size, wall_seconds, cli_stderr) for one CLI call."""
    dt, err = _run([ECHO_CLI, "enc", src, dst, profile])
    return os.path.getsize(dst), dt, err


def enc_best(src, dst, profile, repeats):
    """Return (size, best_time, all_times, last_stderr)."""
    times = []
    last_err = ""
    for _ in range(repeats):
        size, dt, last_err = enc_once(src, dst, profile)
        times.append(dt)
    return size, min(times), times, last_err


def tuner_profile_stats(sample_path, workdir, repeats, profiles):
    """Benchmark every candidate profile on the sample; return sorted stats."""
    stats = []
    for profile in profiles:
        dst = os.path.join(workdir, "sample.%s.enc" % profile)
        try:
            size, best, times, err = enc_best(sample_path, dst, profile, repeats)
        except (RuntimeError, OSError) as exc:
            print("  skip %-9s: %s" % (profile, exc), file=sys.stderr)
            continue
        stats.append({
            "profile": profile,
            "sample_size": size,
            "best_time_s": best,
            "score": size * best,
            "times_s": times,
            "cli": err,
        })
    stats.sort(key=lambda s: (s["score"], s["sample_size"],
                              profiles.index(s["profile"])))
    return stats


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def tune_file(input_path, output_path, sample_bytes=SAMPLE_BYTES,
              repeats=5, profiles=PROFILES, verify=True,
              encode_repeats=1, workdir=None):
    """Tune on a prefix sample, encode the whole file, verify round trip."""
    raw_size = os.path.getsize(input_path)
    raw_sha = sha256(input_path)

    def finish(result):
        result["raw_size"] = raw_size
        result["raw_sha256"] = raw_sha
        return result

    if workdir is None:
        temp = tempfile.TemporaryDirectory(prefix="echo_autotune_")
        workdir = temp.name
    else:
        temp = None
        os.makedirs(workdir, exist_ok=True)

    sample_path = os.path.join(workdir, "sample.bin")
    with open(input_path, "rb") as src, open(sample_path, "wb") as dst:
        dst.write(src.read(sample_bytes))
    sample_len = os.path.getsize(sample_path)

    stats = tuner_profile_stats(sample_path, workdir, repeats, profiles)
    if not stats:
        raise RuntimeError("no candidate profile succeeded on the sample")

    chosen = stats[0]["profile"]
    size, best, times, err = enc_best(input_path, output_path, chosen,
                                      encode_repeats)
    result = {
        "input": os.path.abspath(input_path),
        "output": os.path.abspath(output_path),
        "sample_bytes": sample_len,
        "repeats": repeats,
        "chosen_profile": chosen,
        "chosen_sample_size": stats[0]["sample_size"],
        "chosen_sample_time_s": stats[0]["best_time_s"],
        "chosen_sample_score": stats[0]["score"],
        "encoded_size": size,
        "encode_time_s": best,
        "encode_times_s": times,
        "encode_cli": err,
        "candidates": [{k: v for k, v in s.items() if k != "cli"}
                       for s in stats],
        "roundtrip_ok": None,
    }

    if verify:
        restored = os.path.join(workdir, "restored.bin")
        _run([ECHO_CLI, "dec", output_path, restored])
        result["roundtrip_ok"] = (sha256(restored) == raw_sha and
                                  os.path.getsize(restored) == raw_size)

    if temp is not None:
        temp.cleanup()
    return finish(result)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("input")
    ap.add_argument("output")
    ap.add_argument("--sample-bytes", type=int, default=SAMPLE_BYTES)
    ap.add_argument("--repeats", type=int, default=5,
                    help="CLI calls per profile on the sample (min is used)")
    ap.add_argument("--encode-repeats", type=int, default=1,
                    help="whole-file encodes of the winner (min is used)")
    ap.add_argument("--profiles", nargs="+", default=list(PROFILES))
    ap.add_argument("--no-verify", action="store_true")
    ap.add_argument("--json", metavar="FILE",
                    help="write full tuning statistics as JSON")
    args = ap.parse_args(argv)

    result = tune_file(args.input, args.output, args.sample_bytes,
                       args.repeats, tuple(args.profiles),
                       verify=not args.no_verify,
                       encode_repeats=args.encode_repeats)
    if args.json:
        with open(args.json, "w") as f:
            json.dump(result, f, indent=2)
    print("chosen=%-9s sample=%d enc=%d/%d (%.3f) time=%.4fs score=%.3f "
          "roundtrip=%s" %
          (result["chosen_profile"], result["sample_bytes"],
           result["encoded_size"], result["raw_size"],
           result["encoded_size"] / result["raw_size"] if result["raw_size"] else 0,
           result["encode_time_s"], result["chosen_sample_score"],
           result["roundtrip_ok"]))
    for s in result["candidates"]:
        print("  %-9s size=%7d time=%8.5fs score=%10.3f" %
              (s["profile"], s["sample_size"], s["best_time_s"], s["score"]))
    return 0 if (result["roundtrip_ok"] is not False) else 1


if __name__ == "__main__":
    sys.exit(main())
