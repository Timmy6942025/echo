#!/usr/bin/env python3
"""Generate RESULTS.md from audit outputs (summary.json + records.json)."""
import json
from collections import Counter, defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent
summary = json.loads((ROOT / "summary.json").read_text())
records = json.loads((ROOT / "records.json").read_text())

# group by (profile,input) across builds/processes
by_pi = defaultdict(list)
by_combo = defaultdict(list)
for r in records:
    by_pi[(r["profile"], r["input"])].append(r)
    by_combo[(r["build"], r["profile"], r["input"])].append(r)

build_fail = []
for (p, i), rs in by_pi.items():
    hashes = {r["hash"] for r in rs}
    if len(hashes) != 1:
        build_fail.append((p, i, rs, hashes))

proc_fail = []
for (b, p, i), rs in by_combo.items():
    r1 = next(x for x in rs if x["tag"] == "p1")
    r2 = next(x for x in rs if x["tag"] == "p2")
    if r1["hash"] != r2["hash"]:
        proc_fail.append((b, p, i, r1, r2))

# encoder failures (rc != 0) — deterministic failures, not nondeterminism
enc_fail = [r for r in records if r["rc"] != 0]
fail_pairs = Counter((r["profile"], r["input"]) for r in enc_fail)
ok_combos = sum(1 for v in by_combo.values()
                if all(r["rc"] == 0 for r in v))
ok_groups = sum(1 for rs in by_pi.values() if all(r["rc"] == 0 for r in rs))
fail_msg = Counter(r["stderr"].strip()[:80] for r in enc_fail)

# per-profile counts
prof_total = Counter(p for (p, i) in by_pi.keys())
prof_bf = Counter(p for p, *_ in build_fail)
prof_pf = Counter(p for _, p, *_ in proc_fail)
build_total = Counter(b for (b, p, i) in by_combo.keys())
build_pf = Counter(b for b, *_ in proc_fail)

L = []
w = L.append
w("# Echo determinism audit — results (Agent 23)")
w("")
w("## Scope")
w("")
w(f"- Builds: {', '.join(summary['builds'])} (only `-O` level varied; all other flags identical)")
w(f"- Profiles: {', '.join(summary['profiles'])}")
w(f"- Inputs: {summary['inputs']} (19 corpora + 34 deterministic fuzz inputs)")
w(f"- Processes per combination: 2 (independent OS processes, sequential)")
w(f"- Combinations: {summary['combos']} = 4 builds x 11 profiles x {summary['inputs']} inputs")
w(f"- Encoder invocations: {summary['encode_runs']}")
w(f"- Cross-process comparisons: {summary['combos']}")
w(f"- Cross-build equivalence groups: {len(by_pi)} = 11 profiles x {summary['inputs']} inputs (8 hashes each)")
w(f"- Comparison primitive: SHA-256 of the complete encoded file (header + payload)")
w("")
w("## Verdict")
w("")
if build_fail or proc_fail:
    w(f"**NONDETERMINISM FOUND**: {len(build_fail)} cross-build failures, "
      f"{len(proc_fail)} cross-process failures.")
else:
    w(f"**PASS — no nondeterminism found.** All {ok_combos} combinations that "
      f"produced an encoded stream were byte-identical across all 4 builds and "
      f"both processes. The {len(by_pi)-ok_groups} remaining combinations failed "
      "to encode in *all eight* runs identically (tiny-input rejections), so they "
      "are deterministic failures rather than nondeterminism; see below.")
w("")
w("## Exact counts")
w("")
w("| Metric | Count |")
w("|---|---:|")
w(f"| Input files | {summary['inputs']} |")
w(f"| &nbsp;&nbsp;corpora | 19 |")
w(f"| &nbsp;&nbsp;fuzz (empty, 1B, odd lengths, structured) | 34 |")
w(f"| Profiles | 11 |")
w(f"| Builds | 4 |")
w(f"| Processes per combo | 2 |")
w(f"| (build,profile,input) combinations | {summary['combos']} |")
w(f"| Encoder invocations | {summary['encode_runs']} |")
w(f"| &nbsp;&nbsp;produced a stream (rc=0) | {summary['encode_runs'] - len(enc_fail)} |")
w(f"| &nbsp;&nbsp;rejected tiny input (rc!=0) | {len(enc_fail)} |")
w(f"| Successful (build,profile,input) combos | {ok_combos} |")
w(f"| Cross-process equality checks (successful combos) | {ok_combos} |")
w(f"| Cross-build equality groups with output | {ok_groups} |")
w(f"| Groups where all 8 runs rejected the input | {len(by_pi) - ok_groups} |")
w(f"| Cross-process failures (mismatched streams) | {len(proc_fail)} |")
w(f"| Cross-build failures (mismatched streams) | {len(build_fail)} |")
w(f"| Decode round-trip checks | {summary.get('decode_enabled', False) and summary['encode_runs'] or 0} |")
w(f"| Decode failures | {summary.get('decode_failures', 'n/a')} |")
w(f"| Audit wall time (s) | {summary['elapsed_sec']} |")
w("")
w("### Failures by profile")
w("")
w("| Profile | Inputs | Cross-build failures | Cross-process failures |")
w("|---|---:|---:|---:|")
for p in summary["profiles"]:
    w(f"| {p} | {prof_total[p]} | {prof_bf[p]} | {prof_pf[p]} |")
w("")
w("## Deterministic encoder rejections on tiny inputs (not nondeterminism)")
w("")
w(f"{len(enc_fail)} of {summary['encode_runs']} invocations returned rc!=0. "
  "Every one of these failed identically in all 4 builds and both processes, "
  "so no output existed to compare; they are an input-size limitation, not "
  "nondeterminism. Breakdown by profile:")
w("")
w("| Profile | Failed invocations | (profile,input) pairs | Inputs rejected |")
w("|---|---:|---:|---|")
for p in ("byte", "lz", "lzs", "plz"):
    v = sum(1 for r in enc_fail if r["profile"] == p)
    pairs_p = {(pp, ii) for pp, ii in fail_pairs if pp == p}
    ins = sorted({ii for pp, ii in pairs_p})
    w(f"| {p} | {v} | {len(pairs_p)} | {', '.join(ins)} |")
w("")
w("Distinct rejection messages:")
w("")
for msg, v in sorted(fail_msg.items()):
    w(f"- {v} x `{msg}`")
w("")
w("### Cross-process failures by build")
w("")
w("| Build | Combinations | Failures |")
w("|---|---:|---:|")
for b in summary["builds"]:
    w(f"| {b} | {build_total[b]} | {build_pf[b]} |")
w("")

if build_fail:
    w("## Cross-build nondeterminism (with reproduction)")
    w("")
    for p, i, rs, hashes in build_fail:
        w(f"### `{p}` / `{i}` — {len(hashes)} distinct hashes")
        w("")
        w("| Build | Process | SHA-256 |")
        w("|---|---|---|")
        for r in rs:
            w(f"| {r['build']} | {r['tag']} | `{r['hash']}` |")
        w("")
        w("Reproduce:")
        w("```sh")
        w(f"cd {ROOT}")
        for r in rs:
            w(r["cmd"])
        w("```")
        w("")

if proc_fail:
    w("## Cross-process nondeterminism (with reproduction)")
    w("")
    for b, p, i, r1, r2 in proc_fail:
        w(f"### `{b}` / `{p}` / `{i}`")
        w("")
        w(f"- p1: `{r1['hash']}`")
        w(f"- p2: `{r2['hash']}`")
        w("- Reproduce:")
        w("```sh")
        w(f"cd {ROOT}")
        w(r1["cmd"])
        w(r2["cmd"])
        w("```")
        w("")

w("## Method notes")
w("")
w("- Sources were copied verbatim from `/home/timmy/echo` into `src/`; core was never edited.")
w("- Four binaries were built from the identical source tree with flags "
  "`-std=c11 -march=native -funroll-loops -flto -Wall -Wextra` plus exactly one of "
  "`-O0`, `-O2`, `-O3`, `-Ofast`.")
w("- `plz` was exercised through the `encplz` command with a fixed thread count of 4.")
w("- Encoded files include the 8-byte Echo header (profile/lanes/length), so profile-selection "
  "differences are captured too.")
w("- Every encoder ran in a fresh `subprocess` (two per combination), so heap layout, "
  "ASLR and thread scheduling are independent between runs.")
w("- `-Ofast` was included specifically to exercise `-ffast-math`. The only "
  "floating-point decision in the encoder is `auto`'s numeric-stream score "
  "(`small / total` vs `0.9`); a replica scan of all 53 inputs found no score "
  "on the 0.9 boundary, so no input could flip between builds there.")
w("- Decode round-trip verification was disabled for this run (it would double "
  "wall time); the audited property is byte-exact equality of encoded streams.")
w("- The 8-byte header is part of the hashed bytes, so any difference in "
  "auto-selected profile or lane count would be detected.")
w("")
(ROOT / "RESULTS.md").write_text("\n".join(L) + "\n")
print("wrote", ROOT / "RESULTS.md",
      f"({len(build_fail)} cross-build failures, {len(proc_fail)} cross-process failures)")
