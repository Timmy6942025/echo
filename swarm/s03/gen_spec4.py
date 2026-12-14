#!/usr/bin/env python3
import json
spec = []
base = ["-DORDER=3", "-DHASH=1", "-DRECIP=1", "-DSCANV=1", "-DLAST=1",
        "-DMAXTOT=8192", "-DCFG_ID=73"]
def add(name, extra):
    spec.append(dict(name=name, defs=base + extra))
for cm in (1, 2):
    for seed in (1, 2):
        for hb in (11, 12, 13):
            add(f"cm{cm}_s{seed}_b{hb}", [f"-DCTXMAP={cm}", f"-DSEED={seed}", f"-DHASHBITS={hb}"])
    add(f"cm{cm}_mix", [f"-DCTXMAP={cm}", "-DSEED=1", "-DHASHBITS=12", "-DMIX=1"])
    add(f"cm{cm}_h0o3", [f"-DCTXMAP={cm}", "-DSEED=1", "-DHASH=0", "-DHASHBITS=12"])
    add(f"cm{cm}_h0o4", [f"-DCTXMAP={cm}", "-DSEED=1", "-DHASH=0", "-DORDER=4", "-DHASHBITS=12"])
json.dump(spec, open("/home/timmy/echo/swarm/s03/spec4.json", "w"), indent=1)
print(len(spec), "configs")
