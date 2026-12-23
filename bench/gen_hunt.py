#!/usr/bin/env python3
"""Generate the A6 hunt workloads (docs/HUNT.md, twentieth-twenty-third hunts).

Pure stdlib, deterministic.  Usage:
    python3 bench/gen_hunt.py [outdir]     # default: /tmp/hunt

Classes:
  ts32_* / ts64_*   regular-interval binary timestamps (columnar time series)
  tsrec8_*          fixed 8-byte telemetry records: u32 timestamp + fields
  tsrec16_*         16-byte telemetry records: u32 timestamp + 6 int16 sensors
  telemetry_* / sensor_frame12 / logrec16  composite telemetry and log records
  i16_ramp / i32_ramp100 / f32_linear / f64_linear   counters and ramps
  f32_* / f64_* / grid16_* / pcm16_* / pc_f32 / adc12_*  negative classes
"""
import array
import math
import os
import random
import struct
import sys

OUT = sys.argv[1] if len(sys.argv) > 1 else "/tmp/hunt"
os.makedirs(OUT, exist_ok=True)
LE = sys.byteorder == "little"


def write_arr(name, typecode, vals):
    a = array.array(typecode, vals)
    if not LE and a.itemsize > 1:
        a.byteswap()
    b = a.tobytes()
    open(os.path.join(OUT, name), "wb").write(b)
    print(f"{name:28} {len(b):9d}")


def write_bytes(name, b):
    open(os.path.join(OUT, name), "wb").write(b)
    print(f"{name:28} {len(b):9d}")


def gaps(rng, n, pct):
    out = []
    for _ in range(n):
        if rng.random() < pct:
            out.append(rng.randint(2, 5))
        else:
            out.append(1)
    return out


def walk(rng, n, every=1, start=30000):
    v = start
    out = []
    for i in range(n):
        if i % every == 0:
            v += 1 if rng.random() < 0.5 else -1
        out.append(v)
    return out


rng = random.Random(7)
N = 256 * 1024
N2 = 128 * 1024

# --- timestamp columns -------------------------------------------------
write_arr("ts32_1hz.bin", "I", [1700000000 + i for i in range(N)])
d = gaps(rng, N, 0.05)
ts = 1700000000
out = []
for x in d:
    ts += x
    out.append(ts)
write_arr("ts32_gaps.bin", "I", out)
d = gaps(rng, N, 0.01)
ts = 1700000000
out = []
for x in d:
    ts += x
    out.append(ts)
write_arr("ts32_gaps1.bin", "I", out)
d = gaps(rng, N, 0.10)
ts = 1700000000
out = []
for x in d:
    ts += x
    out.append(ts)
write_arr("ts32_gaps10.bin", "I", out)
ts = 1700000000
out = []
for _ in range(N):
    r = rng.random()
    ts += 0 if r < 0.02 else (2 if r > 0.98 else 1)
    out.append(ts)
write_arr("ts32_drift.bin", "I", out)
base = 1700000000000
write_arr("ts32_ms.bin", "I", [(base + i * 1000) & 0xFFFFFFFF for i in range(N)])
write_arr("ts32_ms_jit1.bin", "I",
          [(base + i * 1000 + rng.randint(-1, 1)) & 0xFFFFFFFF for i in range(N)])
out = []
for i in range(N):
    r = rng.random()
    j = -1 if r < 0.25 else (1 if r > 0.75 else 0)
    out.append((base + i * 1000 + j) & 0xFFFFFFFF)
write_arr("ts32_ms_jit05.bin", "I", out)
write_arr("ts32_10hz_ms.bin", "I", [(base + i * 100) & 0xFFFFFFFF for i in range(N)])
write_arr("ts32_100hz_ms.bin", "I", [(base + i * 10) & 0xFFFFFFFF for i in range(N)])
write_arr("ts32_1khz_us.bin", "I", [(1700000000000000 + i * 1000) & 0xFFFFFFFF for i in range(N)])
write_arr("ts64_1hz.bin", "Q",
          [1700000000_000000000 + i * 1_000_000_000 for i in range(N2)])
d = gaps(rng, N2, 0.05)
ts = 1700000000_000000000
out = []
for x in d:
    ts += x * 1_000_000_000
    out.append(ts)
write_arr("ts64_gaps.bin", "Q", out)

# --- 8-byte telemetry records -----------------------------------------
def rec8(name, ts_list, w1, w2):
    b = bytearray()
    for i in range(len(ts_list)):
        b += struct.pack("<Ihh", ts_list[i] & 0xFFFFFFFF, w1[i], w2[i])
    write_bytes(name, bytes(b))

ts1 = [1700000000 + i for i in range(N2)]
rec8("tsrec8_sensors.bin", ts1, walk(rng, N2), walk(rng, N2))
rec8("tsrec8_sensors_slow.bin", ts1, walk(rng, N2, 4), walk(rng, N2, 4))
d = gaps(rng, N2, 0.05)
ts = 1700000000
tsg = []
for x in d:
    ts += x
    tsg.append(ts)
rec8("tsrec8_sensors_gaps.bin", tsg, walk(rng, N2), walk(rng, N2))
# ts + seq (two u32)
b = bytearray()
for i in range(N2):
    b += struct.pack("<II", ts1[i], i)
write_bytes("tsrec8.bin", bytes(b))
b = bytearray()
for i in range(N2):
    b += struct.pack("<II", tsg[i], i)
write_bytes("tsrec8_gaps.bin", bytes(b))
# ts + temp walk + status (u16, 1% ones)
b = bytearray()
tw = walk(rng, N2)
for i in range(N2):
    st = 1 if rng.random() < 0.01 else 0
    b += struct.pack("<IhH", ts1[i], tw[i], st)
write_bytes("tsrec8_ts_temp_status.bin", bytes(b))
# 16-byte records: ts + 6 slow int16 sensors
ws = [walk(rng, N2, 4, 30000 - 2000 * k) for k in range(6)]
b = bytearray()
for i in range(N2):
    b += struct.pack("<Ihhhhhh", ts1[i], ws[0][i], ws[1][i], ws[2][i],
                     ws[3][i], ws[4][i], ws[5][i])
write_bytes("tsrec16_6sensors.bin", bytes(b))

# --- counters / ramps --------------------------------------------------
write_arr("i16_ramp.bin", "h", [((i + 32768) & 0xFFFF) - 32768 for i in range(512 * 1024)])
write_arr("i32_ramp100.bin", "i", [(1700000000 + i * 100) & 0x7FFFFFFF
                                   for i in range(N)])
write_arr("f32_linear.bin", "f", [20.0 + 0.001 * i for i in range(N)])
write_arr("f64_linear.bin", "d", [20.0 + 0.001 * i for i in range(N2)])

# --- negative classes --------------------------------------------------
write_arr("f32_sine.bin", "f",
          [100.0 * math.sin(i / 5000.0) + rng.gauss(0, 0.01) for i in range(N)])
w = 20.0
out = []
for _ in range(N):
    w += rng.gauss(0, 0.001)
    out.append(w)
write_arr("f32_walk.bin", "f", out)
out = []
for y in range(512):
    for x in range(512):
        out.append(50.0 + 20.0 * math.sin(x / 40.0) + 15.0 * math.cos(y / 55.0)
                   + rng.gauss(0, 0.002))
write_arr("f32_grid.bin", "f", out)
write_arr("f64_sine.bin", "d",
          [100.0 * math.sin(i / 2500.0) + rng.gauss(0, 0.01) for i in range(N2)])
out = []
for y in range(512):
    for x in range(512):
        out.append(int(round(30000 + 2000 * math.sin(x / 40.0)
                             + 1500 * math.cos(y / 55.0) + rng.gauss(0, 2))))
write_arr("grid16_terrain.bin", "H", out)
out = []
for i in range(512 * 1024):
    t = i / 44100.0
    out.append(int(max(-32768, min(32767,
               round(16000 * math.sin(2 * math.pi * 440 * t) + rng.gauss(0, 20))))))
write_arr("pcm16_audio.bin", "h", out)
out = []
for _ in range(85 * 1024):
    u = rng.random() * 100
    v = rng.random() * 100
    z = 10 * math.sin(u / 10) + 8 * math.cos(v / 12) + rng.gauss(0, 0.01)
    out.extend((u, v, z))
write_arr("pc_f32.bin", "f", out)


def pack_bits(vals, bits):
    out = bytearray()
    acc = 0
    nb = 0
    for v in vals:
        acc |= int(v) << nb
        nb += bits
        while nb >= 8:
            out.append(acc & 0xFF)
            acc >>= 8
            nb -= 8
    if nb:
        out.append(acc & 0xFF)
    return bytes(out)


N3 = 512 * 1024
v = [max(0, min(4095, int(round(2048 + 500 * math.sin(i / 5000.0)
                                 + rng.gauss(0, 1.5))))) for i in range(N3)]
write_bytes("adc12_sine.bin", pack_bits(v, 12))
v = []
x = 2048
for _ in range(N3):
    x += 1 if rng.random() < 0.5 else -1
    v.append(max(0, min(4095, x)))
write_bytes("adc12_walk.bin", pack_bits(v, 12))
v = []
x = 2048
for _ in range(N3):
    if rng.random() < 0.02:
        x += 1 if rng.random() < 0.5 else -1
    v.append(x)
write_bytes("adc12_slow.bin", pack_bits(v, 12))

# --- composite telemetry / log records (fresh RNG so earlier files stay) ---
rng2 = random.Random(23)
N4 = 64 * 1024


def gaps2(n, pct):
    out = []
    for _ in range(n):
        out.append(rng2.randint(2, 5) if rng2.random() < pct else 1)
    return out


def walk2(n, every=1, start=30000):
    v = start
    out = []
    for i in range(n):
        if i % every == 0:
            v += 1 if rng2.random() < 0.5 else -1
        out.append(v)
    return out


d = gaps2(N4, 0.01)
ts = 1700000000
ts4 = []
for x in d:
    ts += x
    ts4.append(ts)
temp4 = walk2(N4, 4, 30000)
hum4 = walk2(N4, 4, 20000)
press4 = []
v = 100000
for i in range(N4):
    if i % 4 == 0:
        v += 1 if rng2.random() < 0.5 else -1
    press4.append(v)
batt4 = walk2(N4, 16, 4000)
status4 = [1 if rng2.random() < 0.005 else 0 for _ in range(N4)]
b = bytearray()
for i in range(N4):
    b += struct.pack("<IhhihH", ts4[i], temp4[i], hum4[i], press4[i],
                     batt4[i], status4[i])
write_bytes("telemetry_frame16.bin", bytes(b))
b = bytearray()
b += array.array("I", ts4).tobytes()
b += array.array("h", temp4).tobytes()
b += array.array("h", hum4).tobytes()
b += array.array("i", press4).tobytes()
b += array.array("h", batt4).tobytes()
b += array.array("H", status4).tobytes()
write_bytes("telemetry_col.bin", bytes(b))
b = bytearray()
for i in range(N4):
    b += struct.pack("<IhhhH", ts4[i], temp4[i], hum4[i], batt4[i], status4[i])
write_bytes("sensor_frame12.bin", bytes(b))
b = bytearray()
for i in range(N4):
    b += struct.pack("<IIHHI", 1700000000 + i, i, rng2.randint(1, 4),
                     i % 8, 0xDEADBEEF)
write_bytes("logrec16.bin", bytes(b))
