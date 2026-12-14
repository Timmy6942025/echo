#!/usr/bin/env python3
"""Final consolidated measurements for all six niche dimensions.

Every number is produced by running the commands in this directory. The
output JSON is the sole source for RESULTS.md.
"""
import json
import statistics
import subprocess
import time
from pathlib import Path

import measure as M
import segwrap as S

D = M.ROOT / "work"
out = {}

# ---- 1. segments.bin: rank-remap wrapper ------------------------------------
data = (M.SNAPSHOT / "segments.bin").read_bytes()
B = 96
ranks, side = S.remap(data, B)
rf, ef, df = D / "final_seg_ranks.bin", D / "final_seg_echo.bin", D / "final_seg.dec"
rf.write_bytes(ranks)
t0 = time.perf_counter()
subprocess.run([M.ECHO, "enc", rf, ef, "fast"], check=True,
               stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
enc_wall = time.perf_counter() - t0
estream = ef.read_bytes()
blob = S.MAGIC + __import__("struct").pack("<HII", B, (len(data)+B-1)//B,
                                           len(estream)) + estream + side
(D / "final_seg.ech1").write_bytes(blob)
t0 = time.perf_counter()
S.wrap_decode(blob, df)
dec_wall = time.perf_counter() - t0
bseg = json.loads((D / "baseline.json").read_text())["segments.bin"]
out["segments"] = {
    "raw": len(data),
    "echo_base_fast": bseg["echo"]["fast"]["size"],
    "echo_base_max": bseg["echo"]["max"]["size"],
    "zstd19": bseg["zstd"]["-19"]["size"],
    "zstd19_dict1K_total": bseg["zstd"]["-19+dict1K"]["size"],
    "wrapper_block": B, "wrapper_echo_stream_bytes": len(estream),
    "wrapper_side_bytes": len(side), "wrapper_container_header_bytes": 14,
    "wrapper_total_bytes": len(blob),
    "wrapper_encode_wall_s": enc_wall, "wrapper_decode_wall_s": dec_wall,
    "roundtrip_exact": df.read_bytes() == data,
    "echo_subprocess_rss_kib": M.measure_rss([M.ECHO, "enc", rf, ef, "fast"], 3),
}

# ---- 2. source.txt: text-tuned model profile -------------------------------
corpus = M.SNAPSHOT / "source.txt"
textecho = M.ROOT / "variants/text_vmax32/echo"
assert textecho.exists(), "run text_sweep first"
ef2, df2 = D / "final_source.bin", D / "final_source.dec"
e = M.measure(lambda o: [textecho, "enc", corpus, o, "max"], ef2, 3)
ok = M.roundtrip(corpus, [textecho, "dec", ef2, df2], df2)
base_e = M.measure(lambda o: [M.ECHO, "enc", corpus, o, "max"],
                   D / "final_source_base.bin", 3)
zf = D / "final_source.zst"
z = M.measure(lambda o: [M.ZSTD, "-q", "-f", "-o", o, corpus, "-19"], zf, 3)
out["source"] = {
    "raw": corpus.stat().st_size, "echo_base": base_e["size"],
    "echo_text_profile": e["size"], "zstd19": z["size"],
    "delta_vs_zstd": z["size"] - e["size"],
    "roundtrip_exact": ok,
    "profile_cfg": json.loads((M.ROOT / "work/text_sweep.json").read_text())["text_vmax32"]["cfg"],
    "text_profile_other_corpora": {
        k: json.loads((M.ROOT / "work/text_sweep.json").read_text())["text_vmax32"][k]["size"]
        for k in ("telemetry.txt", "tele2.txt", "text.txt")},
}

# ---- 3. random.bin: raw mode ----------------------------------------------
corpus = M.SNAPSHOT / "random.bin"
rows = {}
for prof in ("max", "raw", "auto"):
    f, d = D / f"final_rand_{prof}.bin", D / f"final_rand_{prof}.dec"
    e = M.measure(lambda o, p=prof: [M.ECHO, "enc", corpus, o, p], f, 2)
    rows[prof] = {"size": e["size"],
                  "rt": M.roundtrip(corpus, [M.ECHO, "dec", f, d], d)}
zf = D / "final_rand.zst"
z = M.measure(lambda o: [M.ZSTD, "-q", "-f", "-o", o, corpus, "-19"], zf, 2)
out["random"] = {"raw": corpus.stat().st_size, "echo": rows, "zstd19": z["size"]}

# ---- 4. tiny 64 B encode latency (interleaved) ----------------------------
out["tiny64"] = json.loads((D / "tiny_interleaved.json").read_text())

# ---- 5. decode throughput ceiling ----------------------------------------
nom = {}
nomdec = {}
nom_exe = M.ROOT / "variants/nomodels/echo"
for cn in ("telemetry.txt", "segments.bin", "random.bin"):
    c = M.SNAPSHOT / cn
    f, d = D / f"final_nom_{cn}.bin", D / f"final_nom_{cn}.dec"
    e = M.measure(lambda o: [nom_exe, "enc", c, o, "max"], f, 2)
    dd = M.measure(lambda o: [nom_exe, "dec", f, o], d, 2)
    nom[cn] = {"size": e["size"],
               "rt": M.roundtrip(c, [nom_exe, "dec", f, d], d)}
    nomdec[cn] = c.stat().st_size / dd["s"] / 1e6
    print(f"nomodels {cn}: dec={nomdec[cn]:.3f} MB/s size={e['size']}", flush=True)
out["decode"] = {
    "decceil_microbench": (D / "decceil.log").read_text().strip(),
    "nomodels": nom,
    "nomodels_decode_mbs": nomdec,
    "zstd_decode_mbs_BENCH": {
        "min_19corp": 8.881, "median_19corp": 15.222,
        "example_telemetry": 6.578, "example_segments": 17.563},
}

# ---- 6. RSS ---------------------------------------------------------------
out["rss"] = {
    "main": json.loads((D / "rss.json").read_text()),
    "lean": json.loads((D / "rss_lean.json").read_text()),
}

(D / "final.json").write_text(json.dumps(out, indent=2))
print(json.dumps(out, indent=2))
print("wrote work/final.json")
