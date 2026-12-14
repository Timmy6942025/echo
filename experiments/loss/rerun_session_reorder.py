#!/usr/bin/env python3
"""Re-run the two session reorder rows after a harness bug fix.

The first baseline build measured a flushed frame together with the frame that
unblocked it (wrong CRC/length in the metadata).  This rebuilds the harness
from the same pristine codec sources and replaces only the reorder rows.
"""
import json
import random
import sim

msgs = sim.load_msgs()
data = json.loads((sim.WORK / "results.json").read_text())
replace = {}
for name, mode, sync, dig in [("session_s25", 2, 25, 0),
                              ("session_s25_d20", 2, 25, 20)]:
    codec = sim.enc_echo(msgs, "fix_" + name, mode, sync, dig)
    for pattern, p in [("reorder", 0.01), ("reorder", 0.05)]:
        for seed in sim.SEEDS:
            rng = random.Random(seed * 7919 + sum(map(ord, pattern)))
            entries, events = sim.apply_pattern(codec["entries"], pattern, p,
                                                rng, codec["mode"])
            d, e, secs = sim.dec_echo(entries,
                                      f"fix_{name}_{pattern}_{p}_{seed}",
                                      codec["mode"])
            r = sim.analyze(codec, d, e, events, secs, name, pattern, p, seed)
            replace[(name, pattern, p, seed)] = r
    print("re-ran", name)

for i, r in enumerate(data["results"]):
    key = (r["name"], r["pattern"], r["p"], r["seed"])
    if key in replace:
        data["results"][i] = replace[key]
(sim.WORK / "results.json").write_text(json.dumps(data, indent=2))
print("updated", len(replace), "rows")
