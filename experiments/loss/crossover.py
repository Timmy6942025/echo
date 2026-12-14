#!/usr/bin/env python3
"""Extra measured points between 1% and 5% frame loss to locate the crossover."""
import json
import random
import statistics
import sim

msgs = sim.load_msgs()
data = json.loads((sim.WORK / "results.json").read_text())
oh = data["overheads"]
extra = []
for p in (0.02, 0.03, 0.04):
    for name, mode, sync in (("robust_s25", 0, 25), ("session_s25", 2, 25)):
        c = sim.enc_echo(msgs, "cross_" + name + str(p), mode, sync, 0)
        for seed in sim.SEEDS:
            rng = random.Random(seed * 7919 + sum(map(ord, "drop")))
            ent, ev = sim.apply_pattern(c["entries"], "drop", p, rng, c["mode"])
            d, e, s = sim.dec_echo(ent, f"cross_{name}_{p}_{seed}", c["mode"])
            r = sim.analyze(c, d, e, ev, s, name, "drop", p, seed)
            extra.append(r)
    zc = sim.enc_zstd(msgs)
    for seed in sim.SEEDS:
        rng = random.Random(seed * 7919 + sum(map(ord, "drop")))
        ent, ev = sim.apply_pattern(zc["entries"], "drop", p, rng, "zstd")
        d, e, s = sim.dec_zstd(ent)
        extra.append(sim.analyze(zc, d, e, ev, s, "zstd", "drop", p, seed))
    print("rate", p, "done", flush=True)
data["results"].extend(extra)
(sim.WORK / "results.json").write_text(json.dumps(data, indent=2))
for p in (0.01, 0.02, 0.03, 0.04, 0.05):
    row = []
    for name in ("robust_s25", "session_s25", "zstd"):
        rs = [r for r in data["results"] if r["name"] == name and
              r["pattern"] == "drop" and r["p"] == p]
        wire = oh[name]["wire"] + (oh["zstd"]["dict_bytes"] if name == "zstd" else 0)
        eff = statistics.mean(r["delivered_correct_bytes"] for r in rs) / wire
        row.append(f"{name}={eff:.3f}")
    print(p * 100, "%", " ".join(row))
