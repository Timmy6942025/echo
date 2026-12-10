#!/usr/bin/env python3
"""Deterministic corpus generators for the Echo-vs-zstd 2x study.

All generators are seeded; every corpus is reproducible with
    python3 generate.py <class> <outfile> [bytes]

Classes:
  smooth1     single 16-bit ADC channel, small signed deltas (LE int16)
  smooth16    16 correlated sensors, interleaved 16-bit LE samples
  smoothf32   same physical signal quantised as float32
  bitpack     packed telemetry records (24-bit ts delta, 4-bit chan, 12-bit ADC...)
  eventlog    tab-separated event log with strong field-level dependencies
  tinydelim   semicolon-delimited records over a 4-symbol alphabet, order-3 grammar
  pnwhiten    smooth 16-bit telemetry XORed with a 16-bit LFSR whitening sequence
  lfsr16      16-bit LFSR bytes (short period control)
  lcg32       32-bit LCG, full 4-byte state output per step
  longperiod  10 MiB-period pseudo-random byte pattern (window test)
"""
import math
import random
import struct
import sys

MASK32 = 0xFFFFFFFF


def smooth1(out, nbytes):
    """One ADC channel. Sample = previous + step, step in {-1,0,+1}; clamped."""
    rng = random.Random(1001)
    nsamp = nbytes // 2
    val = 12000
    buf = bytearray()
    for _ in range(nsamp):
        val += rng.choice((-1, 0, 0, 1))
        if val < 100:
            val = 100
        if val > 24000:
            val = 24000
        buf += struct.pack("<H", val)
    open(out, "wb").write(bytes(buf[:nbytes]))


def smooth16(out, nbytes):
    """16 sensors: shared slow drift + per-sensor slow drift + 1-LSB noise."""
    rng = random.Random(1002)
    nsamp = max(1, nbytes // 32)
    common = 8000.0
    own = [3000.0 + i * 400 for i in range(16)]
    phase = [rng.random() * 6.283 for _ in range(16)]
    buf = bytearray()
    for t in range(nsamp):
        common += rng.gauss(0, 0.7)
        for s in range(16):
            own[s] += rng.gauss(0, 0.5)
            v = int(common + own[s] + 200 * math.sin(t / 5000.0 + phase[s])
                    + rng.gauss(0, 0.8))
            buf += struct.pack("<H", max(0, min(65535, v)))
    open(out, "wb").write(bytes(buf[:nbytes]))


def smoothf32(out, nbytes):
    """The smooth1 physical signal, transmitted as binary32."""
    rng = random.Random(1003)
    nsamp = max(1, nbytes // 4)
    val = 12000.0
    buf = bytearray()
    for _ in range(nsamp):
        val += rng.choice((-1.0, 0.0, 0.0, 1.0))
        buf += struct.pack("<f", val)
    open(out, "wb").write(bytes(buf[:nbytes]))


def bitpack(out, nbytes):
    """8-byte packed records:

    bits 0..23  timestamp delta from previous record (mostly 1000 +/- jitter)
    bits 24..27 channel (0..15, sticky: changes every ~256 records)
    bits 28..30 flags (derived from channel + ADC)
    bit  31     parity of ADC
    bits 32..43 12-bit ADC value (smooth random walk per channel)
    bits 44..51 8-bit sequence counter (mod 256)
    bits 52..63 12-bit CRC-ish checksum (linear function of fields)
    """
    rng = random.Random(1004)
    nrec = max(1, nbytes // 8)
    adc = [rng.randint(0, 4095) for _ in range(16)]
    chan = 0
    buf = bytearray()
    for i in range(nrec):
        if i % 256 == 0:
            chan = rng.randrange(16)
        adc[chan] = max(0, min(4095, adc[chan] + rng.choice((-2, -1, 0, 0, 1, 2))))
        ts = 1000 + rng.choice((-2, -1, 0, 0, 1, 2))
        flags = (chan ^ (adc[chan] >> 8)) & 7
        v = adc[chan]
        crc = (ts ^ (chan << 7) ^ (v << 3) ^ i) & 0xFFF
        word = (ts & 0xFFFFFF) | (chan << 24) | (flags << 28) | \
               ((v & 1) << 31) | ((v & 0xFFF) << 32) | \
               ((i & 0xFF) << 44) | (crc << 52)
        buf += struct.pack("<Q", word)
    open(out, "wb").write(bytes(buf[:nbytes]))


def eventlog(out, nbytes):
    """Tab-separated log. Event kind determines every following field."""
    rng = random.Random(1005)
    kinds = [
        ("INFO", "thermal", "temp", "nominal", 40.0),
        ("INFO", "power", "vbus", "stable", 12.0),
        ("WARN", "thermal", "temp", "high", 78.0),
        ("WARN", "power", "vbus", "sag", 10.5),
        ("ERR", "radio", "link", "retry", 3.0),
        ("ERR", "thermal", "temp", "overtemp", 95.0),
        ("DEBUG", "radio", "snr", "ok", 22.0),
        ("DEBUG", "power", "current", "idle", 0.4),
    ]
    weights = (30, 25, 8, 7, 5, 2, 15, 8)
    state = [k[4] for k in kinds]
    buf = bytearray()
    t = 0
    while len(buf) < nbytes:
        ki = rng.choices(range(len(kinds)), weights=weights)[0]
        sev, comp, sensor, msg, base = kinds[ki]
        state[ki] += rng.gauss(0, 0.15)
        line = (f"2026-11-28T12:{(t // 3600) % 60:02d}:{(t // 60) % 60:02d}.{t % 60:02d}Z\t"
                f"{sev}\tnode={rng.randrange(4)}\tcomp={comp}\t{sensor}={state[ki]:.2f}\t"
                f"status={msg}\tseq={t}\n")
        buf += line.encode()
        t += 1
    open(out, "wb").write(bytes(buf[:nbytes]))


def tinydelim(out, nbytes):
    """Records of 8 symbols from alphabet {A,B,C,D} separated by ';' and '\n'.
    Symbol at position k is an order-3 deterministic map of the previous 3
    symbols *within the record*; the per-record seed is a 12-bit counter that
    is also written (as 2 base64-ish chars), making the byte stream unique.
    """
    rng = random.Random(1006)
    table = [[rng.randrange(4) for _ in range(4)] for _ in range(4)]
    buf = bytearray()
    seed = 0
    while len(buf) < nbytes:
        a = b = seed & 3
        c = (seed >> 2) & 3
        rec = bytearray()
        for _ in range(8):
            x = table[a][b ^ c]
            rec += b"ABCD"[x:x + 1]
            a, b, c = b, c, x
        rec += f";{seed & 0xFFF:03X}\n".encode()
        buf += rec
        seed = (seed * 17 + 11) & 0xFFF
    open(out, "wb").write(bytes(buf[:nbytes]))


def lfsr_step(x, taps=(32, 30, 26, 23)):
    """Galois/Fibonacci-style 32-bit maximal LFSR (taps for period 2^32-1)."""
    bit = 0
    for t in taps:
        bit ^= (x >> (32 - t)) & 1
    return ((x << 1) & MASK32) | bit


def pnwhiten(out, nbytes):
    """Smooth ADC readings whitened with a 16-bit LFSR (radio-style scrambler)."""
    rng = random.Random(1007)
    nsamp = max(1, nbytes // 2)
    val = 12000
    x = 0xACE1
    buf = bytearray()
    for _ in range(nsamp):
        val += rng.choice((-1, 0, 0, 1))
        val = max(100, min(24000, val))
        x = ((x << 1) ^ 0xB400) & 0xFFFF if (x & 0x8000) else (x << 1) & 0xFFFF
        key = x & 0xFF
        lo = (val & 0xFF) ^ key
        hi = (val >> 8) ^ ((x >> 8) & 0xFF)
        buf += bytes((lo, hi))
    open(out, "wb").write(bytes(buf[:nbytes]))


def lfsr16(out, nbytes):
    x = 0xACE1
    buf = bytearray()
    for _ in range(nbytes):
        x = ((x << 1) ^ 0xB400) & 0xFFFF if (x & 0x8000) else (x << 1) & 0xFFFF
        buf.append(x & 0xFF)
    open(out, "wb").write(bytes(buf[:nbytes]))


def lcg32(out, nbytes):
    x = 12345
    buf = bytearray()
    while len(buf) < nbytes:
        x = (1103515245 * x + 12345) & MASK32
        buf += struct.pack("<I", x)
    open(out, "wb").write(bytes(buf[:nbytes]))


def longperiod(out, nbytes):
    """32-bit LFSR bytes: period 2^32-1 steps of 4 emitted bytes ~17 GB.
    Clock is slowed so the byte stream repeats only every ~10 MiB here:
    emit one byte from a 24-bit LFSR whose state advances 8 times per output.
    That gives a 2^24-1 byte period (~16.8 MiB), beyond zstd's 8 MiB window.
    """
    x = 0xB4CD12
    buf = bytearray()
    for _ in range(nbytes):
        for _k in range(8):
            bit = 0
            for t in (24, 23, 18, 17):
                bit ^= (x >> (24 - t)) & 1
            x = ((x << 1) & 0xFFFFFF) | bit
        buf.append(x & 0xFF)
    open(out, "wb").write(bytes(buf[:nbytes]))


def dual_lfsr(out, nbytes):
    """Two independent PN scramblers time-division multiplexed in 256-step
    blocks: a 16-bit maximal LFSR (period 65535) and a 15-bit maximal LFSR
    (period 32767). Each step emits both bytes of the current state. The
    joint byte stream has period lcm(65535,32767)*512 bytes ~1.1 TB, far
    beyond any zstd window, while every byte is predictable from the two or
    three immediately preceding bytes of its own channel.
    """
    xa, xb = 0xACE1, 1
    buf = bytearray()
    ch = 0
    while len(buf) < nbytes:
        for _ in range(256):
            if ch == 0:
                xa = ((xa << 1) ^ 0xB400) & 0xFFFF if (xa & 0x8000) else (xa << 1) & 0xFFFF
                buf += bytes((xa & 0xFF, xa >> 8))
            else:
                fb = ((xb >> 14) & 1) ^ (xb & 1)
                xb = ((xb << 1) & 0x7FFF) | fb
                buf += bytes((xb & 0xFF, xb >> 8))
            if len(buf) >= nbytes:
                break
        ch ^= 1
    open(out, "wb").write(bytes(buf[:nbytes]))


def crc16(buf):
    c = 0xFFFF
    for b in buf:
        c ^= b << 8
        for _ in range(8):
            c = ((c << 1) & 0xFFFF) ^ (0x1021 if c & 0x8000 else 0)
    return c


def crclog(out, nbytes):
    """Realistic log records with an integrity field: a 4-digit sequence
    number followed by CRC-16 of the four ASCII digits, in hex. The CRC
    looks uniform (zstd must literal-code it) but is a deterministic
    function of the sequence number printed immediately before it.
    """
    buf = bytearray()
    seq = 0
    while len(buf) < nbytes:
        s = f"{seq % 10000:04d}"
        c = crc16(s.encode())
        buf += f"seq={s} crc={c:04X}\n".encode()
        seq += 1
    open(out, "wb").write(bytes(buf[:nbytes]))


GENERATORS = {
    "smooth1": smooth1, "smooth16": smooth16, "smoothf32": smoothf32,
    "bitpack": bitpack, "eventlog": eventlog, "tinydelim": tinydelim,
    "pnwhiten": pnwhiten, "lfsr16": lfsr16, "lcg32": lcg32,
    "longperiod": longperiod, "dual_lfsr": dual_lfsr, "crclog": crclog,
}

if __name__ == "__main__":
    if len(sys.argv) not in (3, 4):
        print(__doc__)
        sys.exit(1)
    name, out = sys.argv[1], sys.argv[2]
    nbytes = int(sys.argv[3]) if len(sys.argv) == 4 else 2_000_000
    GENERATORS[name](out, nbytes)
