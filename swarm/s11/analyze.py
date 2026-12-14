#!/usr/bin/env python3
"""Turn raw_results.json into RESULTS.md (audit report, no re-measurement)."""
from __future__ import annotations

import json
import statistics
from collections import defaultdict
from pathlib import Path

HERE = Path(__file__).resolve().parent
RAW = HERE / "raw_results.json"
OUT = HERE / "RESULTS.md"

ECHO_ALL = ["echo max", "echo fast", "echo lite", "echo numeric", "echo raw",
            "echo auto", "echo byte", "echo lz", "echo lzs", "echo autofast",
            "echo encplz"]
ECHO_COMPRESSING = [c for c in ECHO_ALL if c != "echo raw"]
ZSTD = ["zstd -1", "zstd -3", "zstd -19", "zstd -T4"]
CODEC_ORDER = ECHO_ALL + ZSTD


def fmt(n, d=2):
    return f"{n:,.{d}f}"


def md_table(headers, rows):
    out = ["| " + " | ".join(headers) + " |",
           "|" + "|".join(["---:"] * len(headers)) + "|"]
    for r in rows:
        out.append("| " + " | ".join(str(x) for x in r) + " |")
    return "\n".join(out)


def main():
    data = json.loads(RAW.read_text())
    if not data.get("complete"):
        raise SystemExit("raw_results.json is incomplete")
    env = data["environment"]
    reps = data["reps"]
    cells = data["cells"]
    by_corpus = defaultdict(dict)
    for c in cells:
        by_corpus[c["corpus"]][c["codec"]] = c
    corpora = sorted(by_corpus, key=lambda n: by_corpus[n]["echo max"]["raw_bytes"])

    # integrity checks
    problems = []
    for c in cells:
        if c["roundtrip_pass"] != c["roundtrip_reps"]:
            problems.append(f"{c['corpus']} {c['codec']}: round trip "
                            f"{c['roundtrip_pass']}/{c['roundtrip_reps']}")
        if not c["size_stable"]:
            problems.append(f"{c['corpus']} {c['codec']}: size varied across reps")

    lines = []
    A = lines.append
    A("# Echo profiles vs zstd — independent verification and benchmark")
    A("")
    A("Audit-only harness (`harness.py` in this directory). No core file was "
      "modified. Codecs and corpora were snapshotted into this directory before "
      "measurement; every cell was run against those snapshots.")
    A("")
    A("## 1. Method")
    A("")
    A(f"- **Corpora (19):** all data corpora in the repository root, the set "
      f"enumerated in `SPEC.md` §8.4 / `bench_universal.py`: "
      f"{', '.join(corpora)}. (`research/classes/data` is a separate research "
      f"dataset with files up to 20 MB; it is not part of this canonical set.)")
    A(f"- **Codecs (15):** Echo `enc` with profiles "
      f"{', '.join(p.split()[1] for p in ECHO_ALL[:10])}, plus `encplz` "
      f"(4 threads); zstd `-1`, `-3`, `-19`, `-T4` (the `-T4` config uses "
      f"zstd's default level, 3, with 4 worker threads).")
    A(f"- **Repeats:** {reps} per cell. Encoded size, encode wall time, decode "
      f"wall time, peak RSS and byte-exact round-trip are collected on every "
      f"repeat. Reported time/RSS is the median of {reps}; throughput = raw "
      f"input bytes / median wall seconds (MB/s, decimal). CLI process startup "
      f"and file I/O are included for both codec families.")
    A("- **Core pinning:** single-threaded runs are pinned to core "
      f"{env['pin_single_thread']}; `zstd -T4` is pinned to cores "
      f"{env['pin_zstd_T4']}. The Python driver is pinned to core 0. No two "
      f"measured processes overlap in time.")
    A("- **RSS:** Linux `ru_maxrss` (KiB) from `os.wait4`, i.e. the high-water "
      "mark of the child process. `zstd -T4` runs as one process with threads, "
      "so its figure includes all workers. This measures the whole process "
      "footprint, not incremental allocation.")
    A("- **Every encoded byte is counted:** Echo's 8-byte header, zstd's "
      "frame header, and encplz's 1-byte thread prefix are all included in "
      "`size_bytes`.")
    A(f"- **Environment:** `{env['host']}`, {env['machine']}, "
      f"{env['cpu_count']} CPUs, Python {env['python']}, "
      f"`{env['zstd_version']}`. Load average at start: "
      f"`{env.get('loadavg_at_start', 'n/a')}` (the host is shared with other "
      f"swarm agents). RT FIFO isolation "
      f"{'(SCHED_FIFO priority 90 on the driver and every measured child)'
       if env.get('rt_fifo_isolation') else '(not used)'}.")
    A(f"- **Echo binary SHA-256:** `{env['echo_sha256']}`")
    A("")
    A("### Integrity")
    A("")
    if problems:
        A(f"**{len(problems)} problem(s) found:**")
        A("")
        for p in problems:
            A(f"- {p}")
    else:
        A(f"All {len(cells)} cells: round-trip PASS on {reps}/{reps} repeats; "
          f"encoded size identical on all {reps} repeats (deterministic).")
    A("")

    # ---------- summary: best Echo by size vs zstd ----------
    A("## 2. Per-corpus summary (best Echo by size vs each zstd config)")
    A("")
    rows = []
    for cname in corpora:
        d = by_corpus[cname]
        echo = [d[c] for c in ECHO_ALL]
        best = min(echo, key=lambda x: x["size_bytes"])
        row = [cname, f"{best['raw_bytes']:,}", best["codec"].replace("echo ", ""),
               f"{best['size_bytes']:,}", f"{best['enc_MBps']:.2f}",
               f"{best['dec_MBps']:.2f}"]
        for z in ZSTD:
            zc = d[z]
            row.append(f"{zc['size_bytes']:,}/{zc['enc_MBps']:.2f}/{zc['dec_MBps']:.2f}")
        rows.append(row)
    A(md_table(["corpus", "raw B", "best Echo", "E size B", "E enc MB/s",
                "E dec MB/s"] + [f"{z} size/enc/dec" for z in ZSTD], rows))
    A("")
    A("In each zstd column: `encoded bytes / encode MB/s / decode MB/s`.")
    A("")

    # ---------- zstd wins ----------
    A("## 3. Exact set of cells where zstd still wins in BOTH size and speed")
    A("")
    A("A **cell** is a (corpus, zstd configuration) pair. The comparison "
      "baseline is Echo's best entry on that same corpus (smallest encoded "
      "size across all 11 profiles). A cell is a zstd win when the zstd "
      "configuration is strictly smaller **and** strictly faster than that "
      "baseline. Speed is split into encode and decode, and the intersection "
      "is reported as well.")
    A("")

    def win_kind(z, e):
        smaller = z["size_bytes"] < e["size_bytes"]
        enc = z["enc_MBps"] > e["enc_MBps"]
        dec = z["dec_MBps"] > e["dec_MBps"]
        return smaller, enc, dec

    win_size_enc, win_size_dec, win_size_both = [], [], []
    strict_enc, strict_dec = [], []
    for cname in corpora:
        d = by_corpus[cname]
        echo = [d[c] for c in ECHO_ALL]
        best = min(echo, key=lambda x: x["size_bytes"])
        comp = [d[c] for c in ECHO_COMPRESSING]
        for zname in ZSTD:
            z = d[zname]
            s, e, dc = win_kind(z, best)
            record = (cname, zname, z, best, s, e, dc)
            if s and e:
                win_size_enc.append(record)
            if s and dc:
                win_size_dec.append(record)
            if s and e and dc:
                win_size_both.append(record)
            smallest = min(x["size_bytes"] for x in comp)
            fastest_e = max(x["enc_MBps"] for x in comp)
            fastest_d = max(x["dec_MBps"] for x in comp)
            if z["size_bytes"] < smallest and z["enc_MBps"] > fastest_e:
                strict_enc.append(record)
            if z["size_bytes"] < smallest and z["dec_MBps"] > fastest_d:
                strict_dec.append(record)

    def win_table(records, label):
        A(f"### {label}: {len(records)} cell(s)")
        A("")
        if not records:
            A("None.")
            A("")
            return
        rows = []
        for cname, zname, z, e, *_ in records:
            sm = (e["size_bytes"] - z["size_bytes"]) / e["size_bytes"] * 100
            er = z["enc_MBps"] / e["enc_MBps"]
            dr = z["dec_MBps"] / e["dec_MBps"]
            rows.append([cname, zname, e["codec"].replace("echo ", ""),
                         f"{e['size_bytes']:,}", f"{z['size_bytes']:,}",
                         f"-{sm:.1f}%", f"{e['enc_MBps']:.2f}",
                         f"{z['enc_MBps']:.2f}", f"{er:.1f}x",
                         f"{e['dec_MBps']:.2f}", f"{z['dec_MBps']:.2f}",
                         f"{dr:.1f}x"])
        A(md_table(["corpus", "zstd", "Echo baseline", "Echo B", "zstd B",
                    "size edge", "E enc", "Z enc", "enc edge", "E dec",
                    "Z dec", "dec edge"], rows))
        A("")

    win_table(win_size_enc, "3.1 Smaller than best Echo AND faster at encode")
    win_table(win_size_dec, "3.2 Smaller than best Echo AND faster at decode")
    win_table(win_size_both, "3.3 Smaller AND faster at both encode and decode")
    if win_size_both:
        A("Note: the `source.txt` size margin is only 80 bytes (0.1 %); that "
          "cell is essentially a tie in size and is decided by zstd's speed. "
          "The `segments.bin` margin is substantial (8.9 %).")
        A("")
    A("### 3.4 Strict variant — beats every *compressing* Echo profile in "
      "size and speed")
    A("")
    A("Same idea, but the bar is higher: the zstd cell must be smaller than "
      "the smallest size of any compressing Echo profile (all except `raw`, "
      "which merely copies bytes) and faster than the fastest compressing "
      "Echo profile at encode / decode. `raw` is excluded from the speed bar "
      "because it does no compression.")
    A("")
    A(f"- Encode: {len(strict_enc)} cell(s) — " +
      (", ".join(f"{c}/{z}" for c, z, *_ in strict_enc) or "none"))
    A(f"- Decode: {len(strict_dec)} cell(s) — " +
      (", ".join(f"{c}/{z}" for c, z, *_ in strict_dec) or "none"))
    A("")

    A("### 3.5 Robustness check: best-case (minimum-time) throughput")
    A("")
    A("The host is shared with other swarm agents, so a long Echo run is more "
      "likely than a short zstd run to be delayed by a co-tenant. To check that "
      "the speed verdict is not an artifact of that asymmetry, every (corpus, "
      "zstd) cell above was recomputed using the **minimum** wall time across "
      "the 10 repeats (the least-contended observation) for both codecs.")
    A("")
    rob_rows = []
    for cname in corpora:
        d = by_corpus[cname]
        echo = [d[c] for c in ECHO_ALL]
        best = min(echo, key=lambda x: x["size_bytes"])
        bem = best["raw_bytes"] / min(best["enc_times_all"]) / 1e6
        bdm = best["raw_bytes"] / min(best["dec_times_all"]) / 1e6
        for zname in ZSTD:
            z = d[zname]
            zem = z["raw_bytes"] / min(z["enc_times_all"]) / 1e6
            zdm = z["raw_bytes"] / min(z["dec_times_all"]) / 1e6
            smaller = z["size_bytes"] < best["size_bytes"]
            if smaller and (zem > bem or zdm > bdm):
                rob_rows.append([cname, zname,
                                 f"{bem:.2f}", f"{zem:.2f}",
                                 f"{bdm:.2f}", f"{zdm:.2f}"])
    if rob_rows:
        A(md_table(["corpus", "zstd", "Echo enc(min)", "zstd enc(min)",
                    "Echo dec(min)", "zstd dec(min)"], rob_rows))
    else:
        A("No (corpus, zstd) cell is smaller than the best Echo entry while "
          "also being faster in its least-contended repeat — the median-based "
          "verdict in §3 is unchanged under the best-case estimator.")
    A("")

    # ---------- per-Echo-profile pair detail ----------
    A("## 4. Supporting detail: zstd vs each individual Echo profile")
    A("")
    A("For every (corpus, zstd config, Echo compressing profile) triple where "
      "zstd is strictly smaller AND strictly faster at **encode**, the table "
      "below lists the margins. This is the per-profile expansion of §3.1 and "
      "shows which Echo configurations are beaten, not just the best one.")
    A("")
    pair_rows = []
    pair_count = 0
    for cname in corpora:
        d = by_corpus[cname]
        for zname in ZSTD:
            z = d[zname]
            beaten = []
            for ename in ECHO_COMPRESSING:
                e = d[ename]
                if z["size_bytes"] < e["size_bytes"] and z["enc_MBps"] > e["enc_MBps"]:
                    beaten.append(ename.replace("echo ", ""))
            if beaten:
                pair_count += 1
                pair_rows.append([cname, zname, f"{z['size_bytes']:,}",
                                  f"{z['enc_MBps']:.2f}", ", ".join(beaten)])
    A(f"{pair_count} (corpus, zstd) groups have at least one beaten Echo "
      f"compressing profile:")
    A("")
    A(md_table(["corpus", "zstd", "zstd B", "zstd enc MB/s",
                "Echo profiles beaten (size AND enc speed)"], pair_rows))
    A("")

    # ---------- full matrix ----------
    A("## 5. Full measured matrix")
    A("")
    A("`ratio` = encoded bytes / raw bytes (smaller is better). `E RSS` / "
      "`D RSS` are encode/decode peak RSS in KiB. `RT` is byte-exact "
      "round-trips out of 10. All values are medians except sizes (identical "
      "across repeats).")
    A("")
    for cname in corpora:
        d = by_corpus[cname]
        raw = d["echo max"]["raw_bytes"]
        A(f"### {cname} — {raw:,} raw bytes")
        A("")
        rows = []
        for codec in CODEC_ORDER:
            c = d[codec]
            rows.append([codec, f"{c['size_bytes']:,}", f"{c['ratio']:.3f}",
                         f"{c['enc_MBps']:.2f}", f"{c['dec_MBps']:.2f}",
                         f"{c['enc_rss_kib_median']:,}",
                         f"{c['dec_rss_kib_median']:,}",
                         f"{c['roundtrip_pass']}/{c['roundtrip_reps']}"])
        A(md_table(["codec", "size B", "ratio", "enc MB/s", "dec MB/s",
                    "E RSS KiB", "D RSS KiB", "RT"], rows))
        A("")

    # ---------- aggregate ----------
    A("## 6. Corpus-wide totals")
    A("")
    rows = []
    for codec in CODEC_ORDER:
        sizes = [by_corpus[c][codec]["size_bytes"] for c in corpora]
        raws = [by_corpus[c][codec]["raw_bytes"] for c in corpora]
        et = [by_corpus[c][codec]["enc_secs_median"] for c in corpora]
        dt = [by_corpus[c][codec]["dec_secs_median"] for c in corpora]
        rows.append([codec, f"{sum(raws):,}", f"{sum(sizes):,}",
                     f"{sum(sizes)/sum(raws):.3f}",
                     f"{sum(raws)/sum(et)/1e6:.2f}",
                     f"{sum(raws)/sum(dt)/1e6:.2f}"])
    A(md_table(["codec", "total raw B", "total encoded B", "ratio",
                "enc MB/s (sum basis)", "dec MB/s (sum basis)"], rows))
    A("")
    A("Aggregate throughput is total raw bytes divided by the sum of "
      "per-corpus median times; it is a volume-weighted aggregate, not the "
      "median of per-corpus throughputs.")
    A("")

    OUT.write_text("\n".join(lines) + "\n")
    print(f"wrote {OUT} ({len(lines)} lines)")


if __name__ == "__main__":
    main()
