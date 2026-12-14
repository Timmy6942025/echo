#!/usr/bin/env python3
import json
spec = []
base = ["-DORDER=3", "-DHASH=1", "-DRECIP=1", "-DSCANV=1", "-DLAST=1",
        "-DMIX=1", "-DMAXTOT=8192", "-DCFG_ID=71"]
for seed in (0, 1, 2):
    for hb in (11, 12, 13):
        n = f"mix_s{seed}_b{hb}"
        d = base + [f"-DSEED={seed}", f"-DHASHBITS={hb}"]
        spec.append(dict(name=n, defs=d))
for t in (2048, 4096, 16384):
    n = f"mix_t{t}"
    spec.append(dict(name=n, defs=base + ["-DSEED=0", "-DHASHBITS=12", f"-DMAXTOT={t}"]))
json.dump(spec, open("/home/timmy/echo/swarm/s03/spec3.json", "w"), indent=1)
print(len(spec), "configs")
