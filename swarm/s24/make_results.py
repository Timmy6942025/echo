#!/usr/bin/env python3
"""Build RESULTS.md from the measured JSON artifacts in this directory."""
import json, os

HERE = os.path.dirname(os.path.abspath(__file__))
S = json.load(open(HERE + "/sizes.json"))
F = json.load(open(HERE + "/field_floor.json"))
G = json.load(open(HERE + "/general_entropy.json"))

ORDER = ["telemetry.txt", "tele2.txt", "logs.txt", "json.txt", "csv.txt",
         "text.txt", "source.txt", "english.txt", "binary.bin", "random.bin"]
ANALYTIC = set(F)

extra = {}
if os.path.exists(HERE + "/bestfloor.json"):
    extra = json.load(open(HERE + "/bestfloor.json"))

rows = []
for name in ORDER:
    s, f, g = S[name], F.get(name), G[name]
    if name == "random.bin":
        floor, method = 200000.0, "exact (uniform source, 8 bits/B)"
    elif f:
        floor, method = f["total_bytes"], "analytic field entropy (known generator)"
    else:
        cand = {
            "zstd-19": s["zstd19"], "zstd-22 --long=27": s["zstd22long"],
            "xz -9": s["xz9"], "best Echo": s["echo_best"],
        }
        cand.update(extra.get(name, {}))
        floor = min(cand.values())
        who = min(cand, key=cand.get)
        method = f"practical floor = best zero-model coder ({who})"
    e = s["echo_best"]
    ratio = e / floor
    verdict = "HEADROOM" if ratio >= 1.10 else "CAPPED"
    rows.append(dict(name=name, raw=s["raw"], zstd=s["zstd19"], echo=e,
                     prof=s["echo_best_profile"], floor=floor, ratio=ratio,
                     verdict=verdict, method=method,
                     fb=floor * 8 / s["raw"]))

L = []
A = L.append
A("# Shannon-entropy floors for the ten Echo corpora")
A("")
A("Agent 24 / s24. All measurements made in `s24/`; no core files were modified. ")
A("Raw sizes are exact byte counts. Every Echo number is the smallest of the ten ")
A("round-trip-verified profiles (`max fast lite auto autofast byte lz lzs numeric ")
A("raw`); each decode was compared byte-for-byte with the input.")
A("")
A("## Main result")
A("")
A("| Corpus | Raw B | zstd -19 B | Best Echo B (profile) | Floor B | Floor bits/B | Echo/floor | Verdict |")
A("|---|---:|---:|---:|---:|---:|---:|---|")
for r in rows:
    A(f"| {r['name']} | {r['raw']:,} | {r['zstd']:,} | {r['echo']:,} ({r['prof']}) "
      f"| {r['floor']:,.1f} | {r['fb']:.4f} | {r['ratio']:.3f}× | {r['verdict']} |")
A("")
A("Totals: raw {:,} B, zstd -19 {:,} B, best Echo {:,} B, floor {:.1f} B.".format(
    sum(r['raw'] for r in rows), sum(r['zstd'] for r in rows),
    sum(r['echo'] for r in rows), sum(r['floor'] for r in rows)))
A("")
A("`HEADROOM` = Echo is ≥10% above the floor; `CAPPED` = within 10% of it. ")
A("`Echo/floor` uses the unrounded analytic floors stored in `field_floor.json`; ")
A("for the other five corpora the floor is an integer byte count from a real coder.")
A("")
A("## How each floor was obtained")
A("")
A("**1. Five synthetic corpora — analytic, generator-derived.** `gen_data.py` and ")
A("`gen_data2.py` are in the repo, so the exact random experiment behind every byte ")
A("is known. Records were parsed into their generator fields; literal template ")
A("strings and fields that are deterministic functions of the record index (`i`, ")
A("`seq`, `id`, `ts`, `i mod 20`, `uptime`) carry **zero** bits. Each random field ")
A("contributes `n · H_emp(field)` bits, using the ML distribution of the tokens ")
A("actually emitted. Because the generator's fields are independent, the sum is ")
A("the Shannon entropy of the realisation and is attainable by a per-field ")
A("arithmetic coder with adaptively learned marginals (no model bytes on the wire). ")
A("It is a genuine lower bound for any general-purpose coder.")
A("")
A("| Corpus | Derivation | Floor B |")
A("|---|---|---:|")
notes = {
    "telemetry.txt": "5000 × (H(temp 2dp) + H(hum 2dp)); sensor index i mod 20 is deterministic",
    "tele2.txt": "4 message types, timestamp deltas randint(1,5), sensor name, metric subset+order, per-metric values, rssi/retry/code/attempt/clients",
    "logs.txt": "9000 × (timestamp delta, level, module, 32-bit req, duration, status, message)",
    "json.txt": "4000 × (device, temp, hum, ok, tags-array); id and ts deterministic",
    "csv.txt": "12000 × 8 columns of rounded Gaussian values; t deterministic",
}
for name in ["telemetry.txt", "tele2.txt", "logs.txt", "json.txt", "csv.txt"]:
    A(f"| {name} | {notes[name]} | {F[name]['total_bytes']:,.1f} |")
A("")
A("Cross-check: `telemetry.txt` = 11,708 B exactly reproduces the independent ")
A("value in SPEC.md §8.2 (8.899 + 9.834 bits/line × 5000 / 8).")
A("")
A("**2. `random.bin` — exact.** Seeded uniform bytes: H = 8.000 bits/B, floor = ")
A("200,000 B. Measured order-0 entropy is 7.999 bits/B (finite-sample noise); ")
A("no lossless system can beat 200,000 B. Echo's `auto`/`raw` modes emit 200,008 B ")
A("(8-byte header), i.e. 1.00004× the floor — capped to within the header.")
A("")
A("**3. Natural text, source, Markdown and ELF — estimated.** No generator is ")
A("known, so the entropy cannot be computed analytically. Three estimators were ")
A("computed and cross-checked against real coders:")
A("")
A("- **Static order-N empirical entropy** (`static_order_n`, N=0..4): a lower bound ")
A("  for the class of order-N static models. It is NOT a defensible floor at high ")
A("  N because singleton contexts are coded for free — e.g. `random.bin` scores ")
A("  2.2 B at order 4. Only N≤2 is free of severe overfit, and N=2 is very loose.")
A("- **Adaptive interpolated backoff** (order 4, escape mass 16, past-only counts) ")
A("  and **PPM-C** (escape = number of distinct bytes) give achievable sizes but ")
A("  are weaker than zstd/xz on these files; they are reported as diagnostics, not ")
A("  as the floor.")
A("- **LZ77 parse estimator** (greedy 64 KiB window, literal entropy + match cost): ")
A("  a loose *upper* estimate; its phrase overhead inflates it well above the ")
A("  achievable size, so it is used only as a sanity bound.")
A("")
A("For these four corpora the tightest *defensible* floor is therefore the ")
A("**smallest size achieved by any zero-model-bytes general-purpose coder we ")
A("tested** — a tight achievable estimate; the true Shannon floor is at or below ")
A("it. In every case an LZMA preset (`xz -9` for `english.txt` and `binary.bin`, ")
A("`xz -9e` for `text.txt` and `source.txt`) was the winner. These values are ")
A("upper estimates of the entropy, not rigorous lower bounds, and are flagged as such.")
A("")
A("## Estimator cross-check (bytes)")
A("")
A("| Corpus | H0 | Static O1 | Static O2 | Static O3 | Static O4* | Adaptive O4 | LZ est | xz -9 | zstd -19 |")
A("|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|")
for name in ORDER:
    g, s = G[name], S[name]
    A(f"| {name} | {g['static_order_0_bits']/8:,.0f} | {g['static_order_1_bits']/8:,.0f} "
      f"| {g['static_order_2_bits']/8:,.0f} | {g['static_order_3_bits']/8:,.0f} "
      f"| {g['static_order_4_bits']/8:,.0f} | {g['adaptive_order4_bits']/8:,.0f} "
      f"| {g['lz_est_bits']/8:,.0f} | {s['xz9']:,} | {s['zstd19']:,} |")
A("")
A("\\* Static O4 is shown for completeness but is overfit for the sparse corpora ")
A("(`english.txt` 6,957 B, `binary.bin` 26,541 B, `random.bin` 2 B); it must not ")
A("be read as a floor. PPM-C on a 20 KB `english.txt` prefix gave 14,085 B at ")
A("order 3 (5.63 bits/B), worse than `xz -9` (5.06 bits/B), confirming that the ")
A("simple byte models do not beat the practical floor.")
A("")
A("## Interpretation: headroom vs capped")
A("")
A("**Headroom (Echo can still get smaller):**")
for r in rows:
    if r["verdict"] == "HEADROOM":
        A(f"- `{r['name']}`: Echo {r['echo']:,} B vs floor {r['floor']:,.1f} B "
          f"= {r['ratio']:.2f}×; ~{r['echo']-r['floor']:,.0f} B of theoretical room.")
A("")
A("**Capped (Echo is at the floor to within measurement/practical error):**")
for r in rows:
    if r["verdict"] != "HEADROOM":
        A(f"- `{r['name']}`: Echo {r['echo']:,} B vs floor {r['floor']:,.1f} B "
          f"= {r['ratio']:.3f}×.")
A("")
A("The five generator-driven structured corpora have the most room: their random ")
A("payload is a handful of independent numeric/text fields, while Echo's generic ")
A("byte-level context mixer pays for template and value structure it cannot ")
A("address field-by-field (1.23×–2.13× above the analytic floor). `binary.bin` is ")
A("the only non-synthetic corpus with clear room: `xz -9` is 12.8% smaller than ")
A("Echo, so the generic predictor is leaving ~14 KB on the table. Prose, source, ")
A("Markdown and random data are effectively capped: Echo is within 0.1–3.2% of ")
A("the best size any coder we tested achieves, so a 2× improvement is not ")
A("available to any model we could identify.")
A("")
A("## Reproduction")
A("")
A("```sh")
A("cd /home/timmy/echo/swarm/s24")
A("python3 measure_sizes.py      # zstd/xz + all Echo profiles, byte-exact decode check -> sizes.json")
A("python3 field_floor.py        # analytic generator field entropies -> field_floor.json")
A("python3 general_entropy.py    # order-N, adaptive backoff, LZ estimates -> general_entropy.json")
A("# strongest-precision presets for the four natural corpora -> bestfloor.json:")
A("python3 -c \"import subprocess as s; p='/home/timmy/echo/text.txt'; "
  "print(len(s.check_output(['xz','-9e','-c',p])), "
  "len(s.check_output(['zstd','-q','--ultra','-22','--long=27','-c',p])))\"")
A("python3 make_results.py       # this file")
A("```")
A("")

open(HERE + "/RESULTS.md", "w").write("\n".join(L) + "\n")
print("wrote RESULTS.md")
for r in rows:
    print(f"{r['name']:15} zstd19={r['zstd']:8d} echo={r['echo']:8d} "
          f"floor={r['floor']:10.1f} ratio={r['ratio']:.3f} {r['verdict']}")
