#!/usr/bin/env python3
"""Agent 47 -- extended Echo portability / determinism audit.

Matrix: 6 clang builds x 11 profiles x all corpora+fuzz inputs.

Phase 1 (encode): every (build, profile, input) is encoded twice in two
independent OS processes. SHA-256 of the complete encoded file is compared
cross-process and cross-build.

Phase 2 (decode): for every (profile, input) the canonical stream (from the
O0 build) is decoded with all six builds, and each build's own stream is
decoded with that same build. Every decoded file must be byte-identical to
the original input -- this is the byte-exact cross-build decode check.

Both phases append JSONL records atomically, so an interrupted run can be
resumed with --resume without repeating completed work.
"""
import argparse
import hashlib
import json
import os
import shlex
import shutil
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path

ROOT = Path(__file__).resolve().parent
BUILDS = ["O0", "O2", "O3", "Os", "Ofast", "ffast"]
PROFILES = ["max", "fast", "lite", "numeric", "raw", "auto",
            "byte", "lz", "lzs", "autofast", "plz"]
WORK = ROOT / "audit_work"
ENC_DIR = WORK / "enc"
DEC_DIR = WORK / "dec"
FAIL = ROOT / "failures"
ENCODES = WORK / "encodes.jsonl"
DECODES = WORK / "decodes.jsonl"
for d in (WORK, ENC_DIR, DEC_DIR, FAIL):
    d.mkdir(parents=True, exist_ok=True)

TIMEOUT = 600


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def exe(build):
    return str(ROOT / f"echo_{build}")


def encode_cmd(build, profile, inp, out):
    if profile == "plz":
        return [exe(build), "encplz", str(inp), str(out), "4"]
    return [exe(build), "enc", str(inp), str(out), profile]


def decode_cmd(dec_build, profile, enc, out):
    if profile == "plz":
        return [exe(dec_build), "decplz", str(enc), str(out)]
    return [exe(dec_build), "dec", str(enc), str(out)]


def append(path, rec):
    with open(path, "a") as f:
        f.write(json.dumps(rec, sort_keys=True) + "\n")
        f.flush()
        os.fsync(f.fileno())


def load_jsonl(path, keyfn):
    seen = {}
    if not path.exists():
        return seen
    with open(path) as f:
        for line in f:
            line = line.strip()
            if not line:
                continue
            try:
                r = json.loads(line)
                seen[keyfn(r)] = r
            except json.JSONDecodeError:
                continue
    return seen


def run_cmd(cmd, timeout=TIMEOUT):
    t0 = time.time()
    try:
        p = subprocess.run(cmd, stdout=subprocess.DEVNULL,
                           stderr=subprocess.PIPE, timeout=timeout)
        return p.returncode, p.stderr.decode("utf-8", "replace")[-400:], \
            round(time.time() - t0, 3)
    except subprocess.TimeoutExpired:
        return -99, "TIMEOUT", round(time.time() - t0, 3)


def do_encode(task, resume_keys):
    build, profile, inp, tag = task
    key = f"{build}|{profile}|{inp.name}|{tag}"
    if key in resume_keys:
        return None
    out = ENC_DIR / f"{build}_{profile}_{inp.name}_{tag}.enc"
    out.unlink(missing_ok=True)
    cmd = encode_cmd(build, profile, inp, out)
    rc, err, secs = run_cmd(cmd)
    rec = {"key": key, "build": build, "profile": profile,
           "input": inp.name, "tag": tag, "cmd": shlex.join(cmd),
           "rc": rc, "stderr": err, "secs": secs,
           "size": None, "hash": None}
    if rc == 0 and out.exists():
        rec["size"] = out.stat().st_size
        rec["hash"] = sha256(out)
    append(ENCODES, rec)
    # Keep p1 (needed by decode phase); p2 is only needed for hashing.
    if tag == "p2":
        out.unlink(missing_ok=True)
    return rec


def do_decode(task, resume_keys, input_hash):
    profile, inp, src, dec = task
    key = f"{profile}|{inp.name}|{src}->{dec}"
    if key in resume_keys:
        return None
    enc = ENC_DIR / f"{src}_{profile}_{inp.name}_p1.enc"
    out = DEC_DIR / f"{dec}_{src}_{profile}_{inp.name}.dec"
    out.unlink(missing_ok=True)
    rec = {"key": key, "profile": profile, "input": inp.name,
           "src_build": src, "dec_build": dec,
           "enc_hash": sha256(enc) if enc.exists() else None,
           "input_hash": input_hash, "cmd": None,
           "rc": None, "stderr": "", "secs": 0.0,
           "dec_hash": None, "size": None}
    if not enc.exists():
        rec["rc"] = -98
        rec["stderr"] = "MISSING SOURCE ENCODED STREAM"
        append(DECODES, rec)
        return rec
    cmd = decode_cmd(dec, profile, enc, out)
    rec["cmd"] = shlex.join(cmd)
    rc, err, secs = run_cmd(cmd)
    rec["rc"], rec["stderr"], rec["secs"] = rc, err, secs
    if rc == 0 and out.exists():
        rec["size"] = out.stat().st_size
        rec["dec_hash"] = sha256(out)
    if rec["dec_hash"] != input_hash:
        # retain artifacts for investigation
        bad = FAIL / f"DEC_{dec}_from_{src}_{profile}_{inp.name}.dec"
        if out.exists():
            shutil.copyfile(out, bad)
        badenc = FAIL / f"ENC_{src}_{profile}_{inp.name}_p1.enc"
        if enc.exists() and not badenc.exists():
            shutil.copyfile(enc, badenc)
    out.unlink(missing_ok=True)
    append(DECODES, rec)
    return rec


def phase(label, tasks, fn, jobs):
    done = 0
    t0 = time.time()
    results = []
    with ThreadPoolExecutor(max_workers=jobs) as ex:
        futs = {ex.submit(fn, t): t for t in tasks}
        for fut in as_completed(futs):
            r = fut.result()
            if r is not None:
                results.append(r)
            done += 1
            if done % 200 == 0:
                print(f"  {label}: {done}/{len(tasks)} ({time.time()-t0:.1f}s)",
                      flush=True)
    print(f"  {label}: {done}/{len(tasks)} done in {time.time()-t0:.1f}s",
          flush=True)
    return results


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--resume", action="store_true",
                    help="skip tasks already recorded in the JSONL logs")
    ap.add_argument("--encode-only", action="store_true")
    ap.add_argument("--decode-only", action="store_true")
    args = ap.parse_args()

    inputs = sorted(p for p in (ROOT / "inputs").iterdir() if p.is_file())
    missing = [b for b in BUILDS if not (ROOT / f"echo_{b}").exists()]
    if missing:
        print("MISSING BINARIES:", missing, file=sys.stderr)
        return 2
    print(f"inputs={len(inputs)} builds={len(BUILDS)} profiles={len(PROFILES)} "
          f"jobs={args.jobs} resume={args.resume}", flush=True)

    # manifest of input hashes (also used by the report)
    manifest = {}
    for inp in inputs:
        manifest[inp.name] = {"size": inp.stat().st_size, "hash": sha256(inp)}
    with open(WORK / "inputs.json", "w") as f:
        json.dump(manifest, f, indent=1, sort_keys=True)

    if not args.decode_only:
        enc_keys = load_jsonl(ENCODES, lambda r: r["key"]) if args.resume else {}
        tasks = [(b, p, i, t) for b in BUILDS for p in PROFILES
                 for i in inputs for t in ("p1", "p2")]
        print(f"PHASE 1 encode: {len(tasks)} invocations "
              f"({len(enc_keys)} already recorded)", flush=True)
        phase("encode", tasks,
              lambda t: do_encode(t, enc_keys), args.jobs)

    if not args.encode_only:
        dec_keys = load_jsonl(DECODES, lambda r: r["key"]) if args.resume else {}
        tasks = []
        for p in PROFILES:
            for inp in inputs:
                # canonical stream decoded by every build
                for d in BUILDS:
                    tasks.append((p, inp, "O0", d))
                # each build decodes its own stream
                for b in BUILDS:
                    if b != "O0":
                        tasks.append((p, inp, b, b))
        print(f"PHASE 2 decode: {len(tasks)} invocations "
              f"({len(dec_keys)} already recorded)", flush=True)
        phase("decode", tasks,
              lambda t: do_decode(t, dec_keys, manifest[t[1].name]),
              args.jobs)

    print("AUDIT PHASES COMPLETE", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
