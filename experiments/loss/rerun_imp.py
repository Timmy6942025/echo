#!/usr/bin/env python3
"""Re-run only the 'imp' rows after the in-order-SYNC buffer fix."""
import json
import random
import sim

msgs = sim.load_msgs()
data = json.loads((sim.WORK / "improvements.json").read_text())
patterns = [("dup", 0.01), ("dup", 0.05), ("reorder", 0.01),
            ("reorder", 0.05), ("drop", 0.01), ("drop", 0.05),
            ("corrupt", 0.01), ("corrupt", 0.05)]
replace = {}
for name, mode, sync in [("robust_s25", 0, 25), ("robust_s50", 0, 50),
                         ("session_s25", 2, 25)]:
    codec = sim.enc_echo(msgs, "fiximp_" + name, mode, sync,
                         20 if mode == 2 else 0, tool=sim.TOOL_IMP)
    for pattern, p in patterns:
        for seed in sim.SEEDS:
            rng = random.Random(seed * 7919 + sum(map(ord, pattern)))
            ent, events = sim.apply_pattern(codec["entries"], pattern, p, rng,
                                            codec["mode"])
            d, e, secs = sim.dec_echo(ent, f"fiximp_{name}_{pattern}_{p}_{seed}",
                                      codec["mode"], tool=sim.TOOL_IMP)
            replace[(name, pattern, p, seed)] = sim.analyze(
                codec, d, e, events, secs, name, pattern, p, seed, variant="imp")
    print("re-ran", name)
n = 0
for i, r in enumerate(data["results"]):
    if r.get("variant") == "imp":
        key = (r["name"], r["pattern"], r["p"], r["seed"])
        if key in replace:
            data["results"][i] = replace[key]
            n += 1
(sim.WORK / "improvements.json").write_text(json.dumps(data, indent=2))
print("updated", n, "rows")
