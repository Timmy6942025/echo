#!/usr/bin/env python3
"""Order-N / adaptive / LZ entropy estimates for all ten corpora."""
import json, os, time
from entropy_methods import (static_order_n, adaptive_bits,
                             cv_adaptive_bits, lz_estimate_bits,
                             empirical_entropy)

ROOT = "/home/timmy/echo"
HERE = os.path.dirname(os.path.abspath(__file__))
CORPORA = ["telemetry.txt", "tele2.txt", "logs.txt", "json.txt", "csv.txt",
           "text.txt", "source.txt", "english.txt", "binary.bin", "random.bin"]

out = {}
for name in CORPORA:
    t0 = time.time()
    data = open(ROOT + "/" + name, "rb").read()
    n = len(data)
    rec = {"bytes": n, "H0_bits_per_byte": empirical_entropy(data)}
    for order in range(0, 5):
        rec[f"static_order_{order}_bits"] = static_order_n(data, order)
    rec["adaptive_order4_bits"] = adaptive_bits(data, 4)
    rec["cv_adaptive_order4_bits"] = cv_adaptive_bits(data, 4)
    lz, nl, nm = lz_estimate_bits(data)
    rec["lz_est_bits"] = lz
    rec["lz_literals"] = nl
    rec["lz_matches"] = nm
    out[name] = rec
    print(f"{name:15} n={n:7d} H0={rec['H0_bits_per_byte']:.4f} "
          f"O4static={rec['static_order_4_bits']/8:9.1f}B "
          f"adapt={rec['adaptive_order4_bits']/8:9.1f}B "
          f"cv={rec['cv_adaptive_order4_bits']/8:9.1f}B "
          f"LZ={lz/8:9.1f}B  [{time.time()-t0:.1f}s]", flush=True)

with open(HERE + "/general_entropy.json", "w") as f:
    json.dump(out, f, indent=2)
print("wrote general_entropy.json")
