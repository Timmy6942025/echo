#!/usr/bin/env python3
import json
spec = []
base = ["-DRECIP=1", "-DSCANV=1", "-DLAST=1"]
for order in (3, 4, 5):
    for h in (0, 2, 3):
        for hb in (11, 12, 13):
            for seed in (1, 2):
                n = f"o{order}_h{h}_b{hb}_s{seed}"
                d = base + [f"-DORDER={order}", f"-DHASH={h}", f"-DHASHBITS={hb}",
                            f"-DSEED={seed}", "-DMAXTOT=8192", "-DCFG_ID=60"]
                spec.append(dict(name=n, defs=d))
json.dump(spec, open("/home/timmy/echo/swarm/s03/spec1.json", "w"), indent=1)
print(len(spec), "configs")
