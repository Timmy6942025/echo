import struct

def enc(data):
    n = len(data); out = bytearray()
    for bit in range(7, -1, -1):
        acc = 0; cnt = 0
        for b in data:
            acc = (acc << 1) | ((b >> bit) & 1); cnt += 1
            if cnt == 8: out.append(acc); acc = 0; cnt = 0
        if cnt: out.append(acc << (8 - cnt))
    return bytes(out), struct.pack(">I", n)

def dec(t, m):
    n = struct.unpack(">I", m)[0]; out = bytearray(n); pos = 0
    for bit in range(7, -1, -1):
        for i in range(n):
            b = (t[pos >> 3] >> (7 - (pos & 7))) & 1
            out[i] |= b << bit
            pos += 1
    return bytes(out)

for n in [7, 8, 9, 103506]:
    d = bytes((i * 37 + 11) & 0xFF for i in range(n))
    t, m = enc(d); r = dec(t, m)
    diff = next((i for i, (a, b) in enumerate(zip(r, d)) if a != b), None)
    print(n, len(t), r == d, diff)
