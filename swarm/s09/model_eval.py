import math
from collections import defaultdict
DATA = {n: open("/home/timmy/echo/"+n,"rb").read() for n in
        ["telemetry.txt","tele2.txt","logs.txt","json.txt","csv.txt"]}

def bits_binary(data, ctx_func, nctx, init0, init1, incr, maxc=65536, halve_every=0):
    # context per bit-position; counts[c][bitpos][0/1]
    C=[[[init0,init1] for _ in range(8)] for __ in range(nctx)]
    T=[[init0+init1]*8 for _ in range(nctx)]
    prev=0; bits=0.0; n=len(data)
    for i,b in enumerate(data):
        ctx=ctx_func(prev)
        cc=C[ctx]; tt=T[ctx]
        for j in range(7,-1,-1):
            bit=(b>>j)&1
            p=cc[j][bit]/tt[j]
            bits += -math.log2(p)
            cc[j][bit]+=incr; tt[j]+=incr
            if halve_every and (i+1)%halve_every==0:
                for k in range(8):
                    c0=(cc[k][0]+1)//2; c1=(cc[k][1]+1)//2
                    cc[k][0]=c0; cc[k][1]=c1; tt[k]=c0+c1
        prev=b
    return bits/8

def ctx_prev(p): return p
def ctx_prev_pos(p, pos): return ((p<<2)|(pos&3)) & 0x3ff

print("=== bit-level order-1 (context = prev byte), bits per bitpos model ===")
for init in [1,2,4,8,16]:
    for incr in [1,2,4,8]:
        s=bits_binary(DATA["telemetry.txt"], ctx_prev, 256, init, init, incr)
        print(f"init={init:3d} incr={incr}  size={s:9.1f} B")

print("\n=== bit-level, prev byte + position mod 4 ===")
for init in [1,2,4,8]:
    for incr in [1,2,4]:
        s=bits_binary(DATA["telemetry.txt"], lambda p:((p<<2))&0x3ff, 1024, init, init, incr)
        print(f"init={init:3d} incr={incr}  size={s:9.1f} B")
