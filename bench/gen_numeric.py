#!/usr/bin/env python3
"""Generate reproducible smooth 16-bit numeric telemetry corpora."""
import math
import random
import struct

N = 200000


def write(name, vals):
    with open("tests/data/" + name, "wb") as f:
        f.write(b"".join(struct.pack("<H", v & 0xFFFF) for v in vals))


random.seed(13)
v = 30000
a = []
for _ in range(N):
    v = (v + random.choice((-1, 1))) & 0xFFFF
    a.append(v)
write("num_walk_pm1.bin", a)

v = 30000
a = []
for _ in range(N):
    v = (v + random.choice((-2, -1, 1, 2))) & 0xFFFF
    a.append(v)
write("num_walk_pm2.bin", a)

a = [int(30000 + 15000 * math.sin(i / 5000) + random.uniform(-50, 50))
     for i in range(N)]
write("num_sine_noise.bin", a)

v = 30000
a = []
for i in range(N):
    if i % 7 == 0:
        v = (v + random.choice((-1, 1))) & 0xFFFF
    a.append(v)
write("num_staircase.bin", a)

# A realistic mixed sensor stream: 4 sensors interleaved, each a +/-1 walk.
vs = [10000, 20000, 30000, 40000]
a = []
for i in range(N):
    k = i % 4
    vs[k] = (vs[k] + random.choice((-1, 1))) & 0xFFFF
    a.append(vs[k])
write("num_multisensor.bin", a)

print("wrote 5 numeric corpora, 400,000 bytes each")
