#!/usr/bin/env python3
"""Baseline sizes / round trips for the corpora with known gaps."""
import hashlib
import json
from pathlib import Path

import measure as M

CORPORA = ["segments.bin", "source.txt", "random.bin"]
PROFILES = ["max", "fast", "lite", "numeric", "raw", "auto"]
ZSETS = {
    "-1": ["-1"],
    "-3": ["-3"],
    "-19": ["-19"],
    "-19l27": ["-19", "--long=27"],
}

out = {}
for name in CORPORA:
    corpus = M.SNAPSHOT / name
    tag = hashlib.sha1(name.encode()).hexdigest()[:10]
    rec = {"raw": corpus.stat().st_size, "echo": {}, "zstd": {}}
    for prof in PROFILES:
        ef = M.WORK / f"base_{tag}_e_{prof}.bin"
        df = M.WORK / f"base_{tag}_e_{prof}.dec"
        e = M.measure(lambda o: M.echo_enc(corpus, o, prof), ef, 3)
        ok = M.roundtrip(corpus, M.echo_dec(ef, df), df)
        rec["echo"][prof] = {k: e[k] for k in ("size", "s", "rss")} | {"rt": ok}
        print(f"{name:14s} echo:{prof:8s} {e['size']:8d} B  rt={ok}  {e['s']:.3f}s  rss={e['rss']}", flush=True)
    dictpath, nsamp = M.train_dict(corpus, 1024, tag)
    rec["dict_bytes"] = dictpath.stat().st_size if dictpath.exists() else 0
    rec["samples"] = nsamp
    for label, flags in ZSETS.items():
        zf = M.WORK / f"base_{tag}_z_{label}.zst"
        df = M.WORK / f"base_{tag}_z_{label}.dec"
        e = M.measure(lambda o: M.zstd_enc(corpus, o, flags), zf, 2)
        ok = M.roundtrip(corpus, M.zstd_dec(zf, df), df)
        rec["zstd"][label] = {"size": e["size"], "rt": ok, "s": e["s"], "rss": e["rss"]}
    zf = M.WORK / f"base_{tag}_z_d19dict.zst"
    df = M.WORK / f"base_{tag}_z_d19dict.dec"
    e = M.measure(lambda o: M.zstd_enc(corpus, o, ["-19"], dictpath), zf, 2)
    ok = M.roundtrip(corpus, M.zstd_dec(zf, df, dictpath), df)
    rec["zstd"]["-19+dict1K"] = {"size": e["size"] + rec["dict_bytes"],
                                 "frame": e["size"], "rt": ok,
                                 "s": e["s"], "rss": e["rss"]}
    print(f"{name:14s} zstd -19 {rec['zstd']['-19']['size']} B  +dict1K {rec['zstd']['-19+dict1K']['size']} B", flush=True)
    out[name] = rec

(M.ROOT / "work" / "baseline.json").write_text(json.dumps(out, indent=2))
print("wrote work/baseline.json")
