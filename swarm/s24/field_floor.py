#!/usr/bin/env python3
"""Analytic / field-aware Shannon floor for the five synthetic corpora.

The generators (gen_data.py, gen_data2.py) are in the repo, so the exact
random experiment behind each byte is known.  The floor of a record is the
sum of the entropies of its random fields; constant strings, record indices
(i, seq, id, ts) and other deterministic functions of the record index carry
zero information.  For each field we use the EMPIRICAL distribution of the
tokens actually present in the file (the ML fit is the optimum code for that
realisation, so n*H_emp is the tightest achievable code length for it).

Outputs field_floor.json with per-field bit counts and the total.
"""
import json, math, os, re
from collections import Counter

ROOT = "/home/timmy/echo"
HERE = os.path.dirname(os.path.abspath(__file__))


def H_counter(c):
    n = sum(c.values())
    return -sum((v / n) * math.log2(v / n) for v in c.values())


def bits_of(tokens):
    """Total bits to code a list of tokens with an optimal static model."""
    return len(tokens) * H_counter(Counter(tokens))


def report(name, fields, note=""):
    """fields: dict field_name -> bits."""
    total = sum(fields.values())
    print(f"\n=== {name} ===")
    for k, v in sorted(fields.items(), key=lambda kv: -kv[1]):
        print(f"  {k:28} {v:12.1f} bits  ({v/8:10.1f} B)")
    print(f"  {'TOTAL':28} {total:12.1f} bits  ({total/8:10.1f} B)  "
          f"{total/8/len(open(ROOT+'/'+name,'rb').read())*8:.4f} bits/B")
    return {"total_bits": total, "total_bytes": total / 8,
            "fields_bits": fields, "note": note}


out = {}

# ------------------------------------------------------------------ telemetry
lines = open(ROOT + "/telemetry.txt", "r").read().splitlines()
assert len(lines) == 5000
temps, hums = [], []
for ln in lines:
    m = re.fullmatch(r"sensor,\d+,temp=([-\d.]+),hum=([-\d.]+),ok=1", ln)
    assert m, ln
    temps.append(m.group(1)); hums.append(m.group(2))
out["telemetry.txt"] = report("telemetry.txt", {
    "temp field (5000 values)": bits_of(temps),
    "hum field (5000 values)": bits_of(hums),
    "sensor index i%20 (deterministic)": 0.0,
    "literal template + ok=1": 0.0,
}, "5000 records; sensor index is i mod 20 -> 0 bits; "
   "temp and hum are independent uniform-rounded fields")

# ---------------------------------------------------------------------- tele2
lines = open(ROOT + "/tele2.txt", "r").read().splitlines()
ts = []           # absolute timestamps (integer)
kinds = []        # A/B/C/D
sensors = []      # sensor names, all types
metric_seq = []   # ordered metric-name sequence for type A
mvals = {}        # metric name -> list of value tokens
rssi, retry, code, attempt, clients = [], [], [], [], []
for i, ln in enumerate(lines):
    m = re.match(r"ts=(\d+)[, ](.*)", ln)
    assert m, ln
    ts.append(int(m.group(1)))
    body = m.group(2)
    if "heartbeat" in body:
        kinds.append("D")
        mm = re.search(r"clients=(\d+)", body); clients.append(mm.group(1))
    elif " ERR " in body:
        kinds.append("C")
        mm = re.search(r"(\S+) ERR timeout code=(\d+) attempt=(\d+)", body)
        sensors.append(mm.group(1)); code.append(mm.group(2)); attempt.append(mm.group(3))
    elif " EVT " in body:
        kinds.append("B")
        mm = re.search(r"(\S+) EVT link_up rssi=(-?\d+) retry=(\d+)", body)
        sensors.append(mm.group(1)); rssi.append(mm.group(2)); retry.append(mm.group(3))
    else:
        kinds.append("A")
        parts = body.split(",")
        sensors.append(parts[0])
        seq_fields = parts[1:-1]          # drop seq=<i>
        names = [p.split("=", 1)[0] for p in seq_fields]
        metric_seq.append(",".join(names))
        for p in seq_fields:
            k, v = p.split("=", 1)
            mvals.setdefault(k, []).append(v)

fields = {
    "record type (4 kinds)": bits_of(kinds),
    "timestamp deltas (5999)": bits_of([str(ts[i] - ts[i-1]) for i in range(1, len(ts))]),
    "sensor name (all records)": bits_of(sensors),
    "metric subset+order (type A)": bits_of(metric_seq),
    "rssi value": bits_of(rssi),
    "retry value": bits_of(retry),
    "error code": bits_of(code),
    "attempt value": bits_of(attempt),
    "clients value": bits_of(clients),
}
for k, v in mvals.items():
    fields[f"metric value: {k}"] = bits_of(v)
out["tele2.txt"] = report("tele2.txt", fields,
    "6000 records; 4 message types; timestamp increments randint(1,5) on every line")

# ----------------------------------------------------------------------- logs
lines = open(ROOT + "/logs.txt", "r").read().splitlines()
pat = re.compile(r"^(\d+\.\d{3}) (INFO |WARN |ERROR|DEBUG) \[(\w+)\] "
                 r"req=([0-9a-f]{8}) dur=([\d.]+)ms status=(\d+) "
                 r'msg="([^"]*)"$')
fields_l = {"timestamp delta": [], "level": [], "module": [], "req id": [],
            "duration": [], "status": [], "message": []}
prev_ms = None
for ln in lines:
    m = pat.fullmatch(ln)
    assert m, ln
    whole, sec = m.group(1).split(".")
    ms = int(whole) * 1000 + int(sec)
    if prev_ms is not None:
        fields_l["timestamp delta"].append(str(ms - prev_ms))
    prev_ms = ms
    fields_l["level"].append(m.group(2))
    fields_l["module"].append(m.group(3))
    fields_l["req id"].append(m.group(4))
    fields_l["duration"].append(m.group(5))
    fields_l["status"].append(m.group(6))
    fields_l["message"].append(m.group(7))
out["logs.txt"] = report("logs.txt",
    {k: bits_of(v) for k, v in fields_l.items()},
    "9000 records; req id is 32 random bits; timestamp delta ~ uniform(1,400) ms")

# ----------------------------------------------------------------------- json
lines = open(ROOT + "/json.txt", "r").read().splitlines()
pat = re.compile(r'^\{"id":(\d+),"device":"dev-(\d{4})","ts":(\d+),'
                 r'"temp":(-?[\d.]+),"hum":([\d.]+),"ok":(true|false),'
                 r'"tags":(\[[^\]]*\])\}$')
fj = {"device": [], "temp": [], "hum": [], "ok": [], "tags": []}
for ln in lines:
    m = pat.fullmatch(ln)
    assert m, ln
    fj["device"].append(m.group(2))
    fj["temp"].append(m.group(4))
    fj["hum"].append(m.group(5))
    fj["ok"].append(m.group(6))
    fj["tags"].append(m.group(7))
out["json.txt"] = report("json.txt",
    {k: bits_of(v) for k, v in fj.items()},
    "4000 records; id and ts are deterministic functions of the record index")

# ------------------------------------------------------------------------ csv
lines = open(ROOT + "/csv.txt", "r").read().splitlines()
assert lines[0] == "t,a0,a1,a2,a3,a4,a5,a6,a7"
cols = [[] for _ in range(8)]
for ln in lines[1:]:
    parts = ln.split(",")
    assert len(parts) == 9
    for k in range(8):
        cols[k].append(parts[k + 1])
out["csv.txt"] = report("csv.txt",
    {f"column a{k}": bits_of(cols[k]) for k in range(8)},
    "12000 records x 8 columns; t=1764000000+i deterministic; "
    "independent Gaussian noise rounded to 3 decimals")

with open(HERE + "/field_floor.json", "w") as f:
    json.dump(out, f, indent=2)
print("\nwrote field_floor.json")
