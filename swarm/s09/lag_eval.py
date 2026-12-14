from collections import defaultdict
import math
names=["telemetry.txt","tele2.txt","logs.txt","json.txt","csv.txt"]
data={n:open("/home/timmy/echo/"+n,"rb").read() for n in names}

def adaptive_size(d, lag, init, incr):
    C=[[init]*256 for _ in range(256)]; T=[init*256]*256
    bits=0.0
    for i,b in enumerate(d):
        ctx=d[i-lag] if i>=lag else 0
        p=C[ctx][b]/T[ctx]
        bits += -math.log2(p)
        C[ctx][b]+=incr; T[ctx]+=incr
    return bits/8

print("lag  init incr | " + " ".join(f"{n[:9]:>10}" for n in names))
for lag in [1,2,3,4,5,8,12,16,35]:
    for init in [1]:
        for incr in [1,2,4]:
            row=[adaptive_size(data[n],lag,init,incr) for n in names]
            print(f"{lag:3d}  {init:4d} {incr:3d} | " + " ".join(f"{v:10.0f}" for v in row))
