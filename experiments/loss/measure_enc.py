#!/usr/bin/env python3
"""Re-measure encode CPU time for every codec configuration used in the study."""
import json
import sim

msgs = sim.load_msgs()
out = {}
for name, mode, sync, dig in [
    ("robust_s0", 0, 0, 0), ("robust_s5", 0, 5, 0), ("robust_s10", 0, 10, 0),
    ("robust_s25", 0, 25, 0), ("robust_s50", 0, 50, 0), ("robust_s100", 0, 100, 0),
    ("session_s0", 2, 0, 0), ("session_s25", 2, 25, 0),
    ("session_s25_d20", 2, 25, 20),
]:
    c = sim.enc_echo(msgs, "etime_" + name, mode, sync, dig)
    out[name] = c["enc_secs"]
    print(name, c["enc_secs"])
zc = sim.enc_zstd(msgs)
out["zstd"] = zc["enc_secs"]
print("zstd", zc["enc_secs"])
(sim.WORK / "encode_times.json").write_text(json.dumps(out, indent=2))
