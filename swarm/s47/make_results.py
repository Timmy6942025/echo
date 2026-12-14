#!/usr/bin/env python3
"""Generate RESULTS.md from the s47 audit JSONL logs.

Run only after audit.py has finished both phases.
"""
import hashlib
import json
from collections import Counter, defaultdict
from datetime import datetime
from pathlib import Path

ROOT = Path(__file__).resolve().parent
BUILDS = ["O0", "O2", "O3", "Os", "Ofast", "ffast"]
PROFILES = ["max", "fast", "lite", "numeric", "raw", "auto",
            "byte", "lz", "lzs", "autofast", "plz"]
WORK = ROOT / "audit_work"


def read_jsonl(path):
    out = {}
    if not path.exists():
        return out
    with open(path) as f:
        for line in f:
            line = line.strip()
            if line:
                try:
                    r = json.loads(line)
                    out[r["key"]] = r      # last write wins (resume-safe)
                except (json.JSONDecodeError, KeyError):
                    pass
    return out


manifest = json.loads((WORK / "inputs.json").read_text())
enc = read_jsonl(WORK / "encodes.jsonl")
dec = read_jsonl(WORK / "decodes.jsonl")

inputs = sorted(manifest)
n_corpora = sum(1 for n in inputs if not n.startswith("fuzz_"))
n_fuzz = len(inputs) - n_corpora

# ---------- encode analysis ----------
by_combo = defaultdict(dict)
by_pi = defaultdict(list)
for r in enc.values():
    by_combo[(r["build"], r["profile"], r["input"])][r["tag"]] = r
    by_pi[(r["profile"], r["input"])].append(r)

proc_fail = []
enc_errors = []
for (b, p, i), rs in sorted(by_combo.items()):
    r1, r2 = rs.get("p1"), rs.get("p2")
    if r1 is None or r2 is None or r1["hash"] is None or r2["hash"] is None \
            or r1["hash"] != r2["hash"]:
        proc_fail.append((b, p, i, r1, r2))
for r in enc.values():
    if r["rc"] != 0 or r["hash"] is None:
        enc_errors.append(r)

build_fail = []
for (p, i), rs in sorted(by_pi.items()):
    hashes = {r["hash"] for r in rs}
    if len(hashes) != 1:
        build_fail.append((p, i, rs, hashes))

# ---------- decode analysis ----------
dec_fail = []
cross_dec_fail = []
by_pi_dec = defaultdict(list)
for r in dec.values():
    by_pi_dec[(r["profile"], r["input"])].append(r)
    if (r["rc"] != 0 or r["dec_hash"] is None or
            r["dec_hash"] != r["input_hash"]):
        dec_fail.append(r)
for (p, i), rs in sorted(by_pi_dec.items()):
    canonical = [r for r in rs if r["src_build"] == "O0"]
    hashes = {r["dec_hash"] for r in canonical}
    if len(hashes) != 1 or hashes != {manifest[i]["hash"]}:
        cross_dec_fail.append((p, i, canonical, hashes))

# ---------- counts ----------
prof_pf = Counter(p for _, p, *_ in proc_fail)
prof_bf = Counter(p for p, *_ in build_fail)
prof_df = Counter(r["profile"] for r in dec_fail)
prof_cdf = Counter(p for p, *_ in cross_dec_fail)
build_pf = Counter(b for b, *_ in proc_fail)

total_enc_sec = sum(r.get("secs", 0) for r in enc.values())
total_dec_sec = sum(r.get("secs", 0) for r in dec.values())
files = [WORK / "inputs.json", WORK / "encodes.jsonl", WORK / "decodes.jsonl"]
start = min(f.stat().st_ctime for f in files if f.exists())
end = max(f.stat().st_mtime for f in files if f.exists())
wall = end - start

L = []
w = L.append
w("# Agent 47 — clang portability / determinism audit")
w("")
w("## Scope")
w("")
w("- Compiler: `clang-18` (the only clang on this host).")
w("- Six builds from one verbatim source snapshot; only the optimization flags differ:")
w("  `O0` = `-O0`, `O2` = `-O2`, `O3` = `-O3`, `Os` = `-Os`, "
  "`Ofast` = `-Ofast`, `ffast` = `-O2 -ffast-math`.")
w("- Common flags for every object and link: "
  "`-std=c11 -march=native -funroll-loops -Wall -Wextra`; "
  "`fb.c` additionally uses `-DORDER=3 -DHASHBITS=12 -DSEED=2 -DMAXTOT=8192 "
  "-DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=44`. Link: `-lm -lpthread`.")
w(f"- Profiles ({len(PROFILES)}): " + ", ".join(f"`{p}`" for p in PROFILES) + ".")
w(f"- Inputs ({len(inputs)}): {n_corpora} corpora + {n_fuzz} deterministic fuzz files.")
w("- Encoder: two independent OS processes per (build, profile, input); "
  "SHA-256 of the entire encoded file, including the 8-byte header.")
w("- Decoder: canonical O0 stream decoded by all six builds, plus each build "
  "decoding its own stream. Every decoded file must equal the original bytes.")
w("- `plz` uses `encplz`/`decplz` with a fixed thread count of 4.")
w("")
w("## Verdict")
w("")
if proc_fail or build_fail or dec_fail or cross_dec_fail or enc_errors:
    w(f"**NONDETERMINISM / FAILURE FOUND**: {len(proc_fail)} cross-process "
      f"mismatches, {len(build_fail)} cross-build encode mismatches, "
      f"{len(cross_dec_fail)} cross-build decode mismatches, "
      f"{len(dec_fail)} decode byte errors, {len(enc_errors)} encode errors.")
else:
    w("**PASS**: every profile emitted byte-identical streams in all six clang "
      "builds and in both processes, and every build decoded every stream "
      "byte-exactly back to the original input. No nondeterminism found.")
w("")
w("## Exact counts")
w("")
w("| Metric | Count |")
w("|---|---:|")
w(f"| Input files | {len(inputs)} |")
w(f"| &nbsp;&nbsp;corpora | {n_corpora} |")
w(f"| &nbsp;&nbsp;fuzz | {n_fuzz} |")
w(f"| Profiles | {len(PROFILES)} |")
w(f"| Builds | {len(BUILDS)} |")
w(f"| (build,profile,input) combinations | {len(by_combo)} |")
w(f"| Encoder invocations | {len(enc)} |")
w(f"| Cross-process equality checks | {len(by_combo)} |")
w(f"| Cross-build encode groups | {len(by_pi)} |")
w(f"| Cross-process encode failures | {len(proc_fail)} |")
w(f"| Cross-build encode failures | {len(build_fail)} |")
w(f"| Encode errors (rc != 0 / no output) | {len(enc_errors)} |")
w(f"| Decoder invocations | {len(dec)} |")
w(f"| Decode byte-exactness checks | {len(dec)} |")
w(f"| Cross-build decode groups | {len(by_pi_dec)} |")
w(f"| Decode byte failures | {len(dec_fail)} |")
w(f"| Cross-build decode mismatches | {len(cross_dec_fail)} |")
w(f"| Aggregate encoder process-seconds | {total_enc_sec:.1f} |")
w(f"| Aggregate decoder process-seconds | {total_dec_sec:.1f} |")
w(f"| Audit wall time (s, from file timestamps) | {wall:.1f} |")
w("")
w("### Failures by profile")
w("")
w("| Profile | Inputs | enc cross-proc | enc cross-build | dec byte | dec cross-build |")
w("|---|---:|---:|---:|---:|---:|")
for p in PROFILES:
    n = sum(1 for (pp, _) in by_pi if pp == p)
    w(f"| {p} | {n} | {prof_pf[p]} | {prof_bf[p]} | {prof_df[p]} | {prof_cdf[p]} |")
w("")
w("### Cross-process encode failures by build")
w("")
w("| Build | Combinations | Failures |")
w("|---|---:|---:|")
for b in BUILDS:
    n = sum(1 for (bb, _, _) in by_combo if bb == b)
    w(f"| {b} | {n} | {build_pf[b]} |")
w("")


def reprocmds(recs):
    out = []
    for r in recs:
        if r and r.get("cmd"):
            out.append(r["cmd"])
    return out


if build_fail:
    w("## Cross-build encode nondeterminism (with reproduction)")
    w("")
    for p, i, rs, hashes in build_fail:
        w(f"### `{p}` / `{i}` — {len(hashes)} distinct hashes")
        w("")
        w("| Build | Process | SHA-256 |")
        w("|---|---|---|")
        recs = sorted(rs.values(), key=lambda r: (r["build"], r["tag"]))
        for r in recs:
            w(f"| {r['build']} | {r['tag']} | `{r['hash']}` |")
        w("")
        w("Reproduce:")
        w("```sh")
        w(f"cd {ROOT}")
        for cmd in reprocmds(recs):
            w(cmd)
        w("```")
        w("")

if proc_fail:
    w("## Cross-process encode nondeterminism (with reproduction)")
    w("")
    for b, p, i, r1, r2 in proc_fail:
        w(f"### `{b}` / `{p}` / `{i}`")
        w("")
        w(f"- p1: `{r1['hash'] if r1 else None}`")
        w(f"- p2: `{r2['hash'] if r2 else None}`")
        w("- Reproduce:")
        w("```sh")
        w(f"cd {ROOT}")
        for cmd in reprocmds([r1, r2]):
            w(cmd)
        w("```")
        w("")

if cross_dec_fail or dec_fail:
    w("## Decode nondeterminism / byte errors (with reproduction)")
    w("")
    badkeys = {(r["profile"], r["input"]) for r in dec_fail}
    for p, i, canonical, hashes in cross_dec_fail:
        w(f"### `{p}` / `{i}` — canonical stream decoded across builds")
        w("")
        w(f"- original SHA-256: `{manifest[i]['hash']}`")
        w(f"- distinct decoded hashes: {len(hashes)}")
        w("")
        w("| Decoder build | SHA-256 | rc |")
        w("|---|---|---|")
        for r in canonical:
            w(f"| {r['dec_build']} | `{r['dec_hash']}` | {r['rc']} |")
        w("")
        w("Reproduce:")
        w("```sh")
        w(f"cd {ROOT}")
        for cmd in reprocmds(canonical):
            w(cmd)
        w("```")
        w("")
    others = [r for r in dec_fail if (r["profile"], r["input"]) not in
              {(p, i) for p, i, *_ in cross_dec_fail}]
    for r in others:
        w(f"### `{r['profile']}` / `{r['input']}` / "
          f"`{r['src_build']}->{r['dec_build']}`")
        w("")
        w(f"- expected `{r['input_hash']}`, got `{r['dec_hash']}`, rc={r['rc']}")
        w(f"- Reproduce: `{r['cmd']}`")
        w("")

if enc_errors:
    w("## Encoder errors")
    w("")
    for r in enc_errors:
        w(f"- `{r['build']}` / `{r['profile']}` / `{r['input']}` / {r['tag']}: "
          f"rc={r['rc']} — `{r['cmd']}`")
    w("")

w("## Method notes")
w("")
w("- Sources were copied verbatim from `/home/timmy/echo` into this directory; "
  "core was never modified. `SOURCE_SHA256.txt` records the snapshot hashes.")
w("- `audit.py` is checkpointed: every result is appended with `fsync`, so an "
  "interrupted run resumes with `--resume` without repeating work.")
w("- Every encoder/decoder ran in a fresh `subprocess`; ASLR, heap layout "
  "and thread scheduling are independent between invocations.")
w("- Encoded artifacts for failures are retained in `failures/`; all others "
  "are deleted after hashing to bound disk usage.")
w("")
w("Generated by `python3 make_results.py` from `audit_work/*.jsonl`.")
w(f"Snapshot time: {datetime.now().isoformat(timespec='seconds')}.")

(ROOT / "RESULTS.md").write_text("\n".join(L) + "\n")
print("wrote RESULTS.md")
print(f"combos={len(by_combo)} enc={len(enc)} dec={len(dec)} "
      f"proc_fail={len(proc_fail)} build_fail={len(build_fail)} "
      f"dec_fail={len(dec_fail)} cross_dec_fail={len(cross_dec_fail)} "
      f"enc_errors={len(enc_errors)}")
