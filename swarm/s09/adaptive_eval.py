import math
from collections import defaultdict

def adaptive_bits(data, init, incr, ctx_func, nctx, nsym=256, decay=None):
    counts = [[init]*nsym for _ in range(nctx)]
    totals = [init*nsym]*nctx
    ctx = 0
    bits = 0.0
    for b in data:
        c = ctx_func(ctx)
        p = counts[c][b]/totals[c]
        bits += -math.log2(p)
        if decay is not None:
            # halve counts periodically
            for i in range(nsym):
                counts[c][i] = (counts[c][i]+1)//2
            totals[c] = sum(counts[c])
        counts[c][b] += incr
        totals[c] += incr
        ctx = b
    return bits/8, bits/len(data)/8

data = open("/home/timmy/echo/telemetry.txt","rb").read()
print("telemetry bytes", len(data), "target 32447 B =", 32447*8/len(data),"bits/B")
for init in [1,2,4,8,16,32,64]:
    for incr in [1,2,4]:
        bs, bp = adaptive_bits(data, init, incr, lambda p:p, 256)
        print(f"init={init:3d} incr={incr}  size={bs:9.1f} B  bits/B={bp:.4f}")

# with escape/order0 mixing: p = (c1+alpha*p0)/(tot+alpha)
print("\n--- order1 + order0 mix ---")
def mix_bits(data, init, incr, alpha):
    c1=[[init]*256 for _ in range(256)]; t1=[init*256]*256
    c0=[init]*256; t0=init*256
    prev=0; bits=0.0
    for b in data:
        p1=c1[prev][b]/t1[prev]
        p0=c0[b]/t0
        p=(c1[prev][b]+alpha*p0)/(t1[prev]+alpha)
        bits += -math.log2(p)
        c1[prev][b]+=incr; t1[prev]+=incr
        c0[b]+=incr; t0+=incr
        prev=b
    return bits/8
for alpha in [0,16,64,256,1024]:
    print(f"alpha={alpha:5d} size={mix_bits(data,1,1,alpha):9.1f} B")
