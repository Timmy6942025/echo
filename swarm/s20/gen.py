#!/usr/bin/env python3
"""Generate [u32 LE len][bytes] corpora for the s20 wire-overhead experiment."""
import os, random, struct

def write(path, msgs):
    with open(path, 'wb') as f:
        for m in msgs:
            f.write(struct.pack('<I', len(m)))
            f.write(m)
    print(f"{path}: {len(msgs)} msgs, {sum(map(len,msgs))} raw bytes, "
          f"avg {sum(map(len,msgs))/max(1,len(msgs)):.1f}")

def lines(path, limit):
    if not os.path.exists(path): return []
    with open(path,'rb') as f:
        return [l.rstrip(b'\n')+b'\n' for l in f if l.strip()][:limit]

random.seed(7)
# 1) canonical tiny IoT stream (same generator as core bench_messages.py)
gen = [f"sensor-{i%25:02d}|t={20+random.random()*10:.2f}|h={30+random.random()*60:.2f}|id={i}|ok=1\n".encode()
       for i in range(5000)]
write('corpus/tiny_iot.bin', gen)

# 2) tiny size sweep 1..256 B, mixed entropy
mixed=[]
sizes=[1,2,4,8,16,24,32,48,64,96,128,192,256]
for s in sizes:
    for k in range(120):
        if k%3==0:
            m=(b"sensor-%02d|t=%.2f|id=%d|ok=1\n"%(k%25,20+random.random()*10,k))[:s]
        elif k%3==1:
            m=(b"abcdefghijklmnopqrstuvwxyz0123456789"*20)[:s]
        else:
            m=bytes(random.getrandbits(8) for _ in range(s))
        mixed.append(m)
write('corpus/tiny_mixed.bin', mixed)

# 3) medium 512..4096 B: packed real log/JSON lines, plus random blocks
med=[]
for i in range(500):
    src=lines('/home/timmy/echo/logs.txt',9000) if i%2==0 else lines('/home/timmy/echo/json.txt',4000)
    if not src: break
    n=[512,768,1024,2048,4096][i%5]
    blob=b''.join(random.choice(src) for _ in range(n//70+2))[:n]
    med.append(blob)
for i in range(100):
    med.append(bytes(random.getrandbits(8) for _ in range(1024)))
write('corpus/medium.bin', med)

# 4) real tiny corpora
for name,path,n in [('telemetry','/home/timmy/echo/telemetry.txt',5000),
                    ('logs','/home/timmy/echo/logs.txt',5000),
                    ('json','/home/timmy/echo/json.txt',4000)]:
    ls=lines(path,n)
    if ls: write(f'corpus/{name}.bin',ls)
