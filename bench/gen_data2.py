#!/usr/bin/env python3
"""Generate independent, more realistic benchmark corpora.

These are deliberately *not* the corpus Echo was tuned on: the goal is to
check whether the telemetry advantage is real or an artifact of one
synthetic template.
"""
import json
import math
import random

random.seed(20261127)

# ---------------------------------------------------------------- tele2
# MQTT-ish telemetry with several message types, jitter, timestamps,
# occasional faults and missing fields.
sensors = [f"sensor-{i:03d}" for i in range(40)]
metrics = ["temp", "hum", "pressure", "vbat", "rssi", "co2", "pm25"]
with open("tests/data/tele2.txt", "w") as f:
    t = 1764000000
    for i in range(6000):
        t += random.randint(1, 5)
        kind = random.random()
        if kind < 0.72:
            parts = [f"ts={t}", sensors[random.randrange(len(sensors))]]
            for m in random.sample(metrics, random.randint(2, 4)):
                if m == "rssi":
                    parts.append(f"{m}={random.randint(-110, -40)}")
                elif m in ("co2", "pm25"):
                    parts.append(f"{m}={random.randint(380, 1200)}")
                else:
                    parts.append(f"{m}={random.uniform(0, 100):.2f}")
            parts.append(f"seq={i}")
            f.write(",".join(parts) + "\n")
        elif kind < 0.88:
            f.write(f"ts={t} {sensors[random.randrange(len(sensors))]} "
                    f"EVT link_up rssi={random.randint(-110, -40)} "
                    f"retry={random.randint(0, 3)}\n")
        elif kind < 0.97:
            f.write(f"ts={t} {sensors[random.randrange(len(sensors))]} "
                    f"ERR timeout code={random.choice([408, 500, 503, 504])} "
                    f"attempt={random.randint(1, 5)}\n")
        else:
            f.write(f"ts={t} gateway heartbeat uptime={t - 1764000000} "
                    f"clients={random.randint(0, 40)}\n")

# ---------------------------------------------------------------- logs
levels = ["INFO", "WARN", "ERROR", "DEBUG"]
mods = ["http", "db", "cache", "auth", "sched", "net", "disk"]
with open("tests/data/logs.txt", "w") as f:
    t = 1764000000.0
    for i in range(9000):
        t += random.uniform(0.001, 0.4)
        lvl = random.choices(levels, weights=[70, 15, 10, 5])[0]
        mod = random.choice(mods)
        req = f"{random.getrandbits(32):08x}"
        dur = random.uniform(0.1, 900)
        f.write(f"{t:.3f} {lvl:5} [{mod}] req={req} "
                f"dur={dur:.1f}ms status={random.choice([200,200,200,201,204,400,404,500])} "
                f"msg=\"{random.choice(['ok','retry','timeout','cache hit','cache miss','slow query'])}\"\n")

# ---------------------------------------------------------------- json
with open("tests/data/json.txt", "w") as f:
    for i in range(4000):
        rec = {
            "id": i,
            "device": f"dev-{random.randrange(500):04d}",
            "ts": 1764000000 + i,
            "temp": round(random.uniform(-10, 40), 2),
            "hum": round(random.uniform(10, 95), 1),
            "ok": random.random() > 0.03,
            "tags": random.sample(["a", "b", "c", "d", "e"], random.randint(0, 3)),
        }
        f.write(json.dumps(rec, separators=(",", ":")) + "\n")

# ---------------------------------------------------------------- csv
with open("tests/data/csv.txt", "w") as f:
    f.write("t,a0,a1,a2,a3,a4,a5,a6,a7\n")
    for i in range(12000):
        vals = []
        for k in range(8):
            v = 50 + 20 * math.sin(i / (17.0 + k * 5) + k) + random.gauss(0, 0.8)
            vals.append(f"{v:.3f}")
        f.write(f"{1764000000 + i}," + ",".join(vals) + "\n")

# ---------------------------------------------------------------- text
# Real prose: concatenate documentation text files found on the system.
import glob
chunks = []
for pat in ("/usr/share/doc/*/copyright", "/usr/share/doc/*/README*",
            "/usr/share/common-licenses/*"):
    for path in sorted(glob.glob(pat)):
        try:
            with open(path, "rb") as fh:
                data = fh.read()
            if len(data) > 2000:
                chunks.append(data)
        except OSError:
            pass
blob = b"\n".join(chunks)
with open("tests/data/text.txt", "wb") as f:
    f.write(blob[:400000])

for name in ("tests/data/tele2.txt", "tests/data/logs.txt",
             "tests/data/json.txt", "tests/data/csv.txt",
             "tests/data/text.txt"):
    import os
    print(f"{name}: {os.path.getsize(name)} bytes")
