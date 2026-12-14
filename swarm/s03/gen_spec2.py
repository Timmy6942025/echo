#!/usr/bin/env python3
import json
spec = []
base = ["-DORDER=3", "-DHASH=1", "-DHASHBITS=12", "-DRECIP=1", "-DSCANV=1",
        "-DLAST=1", "-DCFG_ID=61"]
for seed in (1, 2):
    for t in (512, 1024, 2048, 4096, 8192, 16384, 32768):
        n = f"t{t}_s{seed}"
        d = base + [f"-DSEED={seed}", f"-DMAXTOT={t}"]
        spec.append(dict(name=n, defs=d))
json.dump(spec, open("/home/timmy/echo/swarm/s03/spec2.json", "w"), indent=1)
print(len(spec), "configs")
