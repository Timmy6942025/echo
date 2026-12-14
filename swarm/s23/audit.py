#!/usr/bin/env python3
"""Audit byte-exact determinism of every Echo profile.

Matrix: 4 builds (-O0,-O2,-O3,-Ofast) x 11 profiles x all inputs
        x 2 independent processes = byte-for-byte comparison.

For each (build, profile, input) we run the encoder twice in two distinct
OS processes and compare SHA-256 of the encoded files (cross-process).
Then for each (profile, input) we compare all 8 hashes (4 builds x 2 procs)
for cross-build equality. Any mismatch is a determinism failure.

Optional --decode also decodes each captured stream and checks round-trip.
"""
import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path

ROOT = Path(__file__).resolve().parent
BUILDS = ["O0", "O2", "O3", "Ofast"]
PROFILES = ["max", "fast", "lite", "numeric", "raw", "auto",
            "byte", "lz", "lzs", "autofast", "plz"]
TMP = ROOT / "outputs" / "tmp"
FAIL = ROOT / "outputs" / "failures"
TMP.mkdir(parents=True, exist_ok=True)
FAIL.mkdir(parents=True, exist_ok=True)


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def encode_cmd(build, profile, inp, out):
    exe = str(ROOT / f"echo_{build}")
    if profile == "plz":
        return [exe, "encplz", str(inp), str(out), "4"]
    return [exe, "enc", str(inp), str(out), profile]


def decode_cmd(build, profile, enc, out):
    exe = str(ROOT / f"echo_{build}")
    if profile == "plz":
        return [exe, "decplz", str(enc), str(out)]
    return [exe, "dec", str(enc), str(out)]


def run_one(build, profile, inp, tag, decode):
    out = TMP / f"{build}_{profile}_{inp.name}_{tag}.enc"
    cmd = encode_cmd(build, profile, inp, out)
    rec = {"build": build, "profile": profile, "input": inp.name,
           "tag": tag, "cmd": " ".join(cmd)}
    t0 = time.time()
    try:
        r = subprocess.run(cmd, stdout=subprocess.DEVNULL,
                           stderr=subprocess.PIPE, timeout=300)
        rec["rc"] = r.returncode
        rec["stderr"] = r.stderr.decode("utf-8", "replace")[-500:]
    except subprocess.TimeoutExpired:
        rec["rc"] = -99
        rec["stderr"] = "TIMEOUT"
    rec["secs"] = round(time.time() - t0, 3)
    if rec["rc"] == 0 and out.exists():
        rec["size"] = out.stat().st_size
        rec["hash"] = sha256(out)
    else:
        rec["size"] = None
        rec["hash"] = None
    if decode and rec["hash"] is not None:
        dout = TMP / f"{build}_{profile}_{inp.name}_{tag}.dec"
        dcmd = decode_cmd(build, profile, out, dout)
        try:
            dr = subprocess.run(dcmd, stdout=subprocess.DEVNULL,
                                stderr=subprocess.PIPE, timeout=300)
            rec["dec_rc"] = dr.returncode
            if dr.returncode == 0 and dout.exists():
                rec["dec_ok"] = (sha256(dout) == sha256(inp))
            else:
                rec["dec_ok"] = False
                rec["dec_stderr"] = dr.stderr.decode("utf-8", "replace")[-300:]
            dout.unlink(missing_ok=True)
        except subprocess.TimeoutExpired:
            rec["dec_rc"] = -99
            rec["dec_ok"] = False
    return rec, out


def worker(task, decode):
    build, profile, inp = task
    rec1, out1 = run_one(build, profile, inp, "p1", decode)
    rec2, out2 = run_one(build, profile, inp, "p2", decode)
    return rec1, rec2, out1, out2


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--decode", action="store_true",
                    help="also verify decode round-trip for every stream")
    ap.add_argument("--jobs", type=int, default=2,
                    help="parallel workers (default 2)")
    args = ap.parse_args()

    inputs = sorted(p for p in (ROOT / "inputs").iterdir() if p.is_file())
    tasks = [(b, p, i) for b in BUILDS for p in PROFILES for i in inputs]
    print(f"inputs={len(inputs)} builds={len(BUILDS)} profiles={len(PROFILES)} "
          f"combos={len(tasks)} encode-runs={2*len(tasks)} jobs={args.jobs} "
          f"decode={args.decode}", flush=True)

    records = []
    keep = []  # outputs to retain for failing combos
    t0 = time.time()
    done = 0
    with ThreadPoolExecutor(max_workers=args.jobs) as ex:
        futs = {ex.submit(worker, t, args.decode): t for t in tasks}
        for fut in as_completed(futs):
            r1, r2, o1, o2 = fut.result()
            records.extend([r1, r2])
            done += 1
            if done % 100 == 0:
                print(f"  {done}/{len(tasks)} combos "
                      f"({time.time()-t0:.1f}s)", flush=True)
            # keep outputs for now; we prune after analysis
            keep.append((r1, o1))
            keep.append((r2, o2))

    with open(ROOT / "records.json", "w") as f:
        json.dump(records, f, indent=1)

    # ---- analysis ----
    by_combo = {}
    for r in records:
        by_combo.setdefault((r["build"], r["profile"], r["input"]), []).append(r)

    proc_fail = []   # cross-process mismatches
    build_fail = []  # cross-build mismatches (includes cross-proc)
    dec_fail = []
    for (b, p, i), rs in by_combo.items():
        r1 = next(x for x in rs if x["tag"] == "p1")
        r2 = next(x for x in rs if x["tag"] == "p2")
        same_proc = (r1["hash"] == r2["hash"])
        if not same_proc:
            proc_fail.append((b, p, i, r1, r2))
        if args.decode:
            for r in rs:
                if r.get("dec_ok") is not True:
                    dec_fail.append((b, p, i, r))

    # group by (profile, input) across builds and processes
    by_pi = {}
    for (b, p, i), rs in by_combo.items():
        by_pi.setdefault((p, i), []).extend(rs)
    for (p, i), rs in by_pi.items():
        hashes = {r["hash"] for r in rs}
        if len(hashes) != 1:
            build_fail.append((p, i, rs, hashes))

    # ---- retain artifacts only for failures ----
    fail_keys = set()
    for b, p, i, *_ in proc_fail:
        fail_keys.add((b, p, i))
    for p, i, rs, _ in build_fail:
        for r in rs:
            fail_keys.add((r["build"], r["profile"], r["input"]))
    for r, out in keep:
        key = (r["build"], r["profile"], r["input"])
        if key in fail_keys and out.exists():
            dst = FAIL / f"{r['build']}_{r['profile']}_{r['input']}_{r['tag']}.enc"
            shutil.copyfile(out, dst)
        if out.exists():
            out.unlink()

    summary = {
        "inputs": len(inputs),
        "builds": BUILDS,
        "profiles": PROFILES,
        "combos": len(tasks),
        "encode_runs": 2 * len(tasks),
        "decode_enabled": args.decode,
        "cross_process_failures": len(proc_fail),
        "cross_build_failures": len(build_fail),
        "decode_failures": len(dec_fail),
        "elapsed_sec": round(time.time() - t0, 1),
    }
    with open(ROOT / "summary.json", "w") as f:
        json.dump(summary, f, indent=2)

    print("\n=== SUMMARY ===")
    print(json.dumps(summary, indent=2))
    if proc_fail:
        print(f"\nCROSS-PROCESS FAILURES ({len(proc_fail)}):")
        for b, p, i, r1, r2 in proc_fail[:40]:
            print(f"  {b:6s} {p:9s} {i:28s} p1={r1['hash']} p2={r2['hash']}")
    if build_fail:
        print(f"\nCROSS-BUILD FAILURES ({len(build_fail)}):")
        for p, i, rs, hashes in build_fail[:40]:
            print(f"  {p:9s} {i:28s} distinct_hashes={len(hashes)}")
            for h in hashes:
                owners = [f"{r['build']}/{r['tag']}" for r in rs if r["hash"] == h]
                print(f"    {h}  <- {', '.join(owners)}")
    if dec_fail:
        print(f"\nDECODE FAILURES ({len(dec_fail)}):")
        for b, p, i, r in dec_fail[:40]:
            print(f"  {b:6s} {p:9s} {i:28s} tag={r['tag']} dec_ok={r.get('dec_ok')} "
                  f"dec_rc={r.get('dec_rc')} {r.get('dec_stderr','')[:80]}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
