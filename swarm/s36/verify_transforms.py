#!/usr/bin/env python3
"""Pure-Python invertibility check for every surveyed transform (no CLI calls)."""
import os, json, struct
import survey as S

HERE = os.path.dirname(os.path.abspath(__file__))
CORPORA = ["source.txt", "text.txt", "binary.bin", "csv.txt",
           "english.txt", "logs.txt", "json.txt"]

res = {}
for label in CORPORA:
    path = os.path.join("/home/timmy/echo", label)
    if not os.path.exists(path): continue
    with open(path, "rb") as f: data = f.read()
    row = {}
    for name, enc, dec in S.TRANSFORMS:
        T, meta = enc(data)
        if T is None:
            row[name] = "inapplicable"
            continue
        back = dec(T, meta)
        row[name] = "exact" if back == data else "FAIL"
    res[label] = row
    print(label, row, flush=True)

with open(os.path.join(HERE, "verify_results.json"), "w") as f:
    json.dump(res, f, indent=2)
print("ALL DONE", flush=True)
