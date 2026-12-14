import math, collections
for name in ['telemetry.txt','tele2.txt','text.txt','binary.bin','random.bin']:
    d=open('/home/timmy/echo/'+name,'rb').read(); n=len(d)
    for k in [1,2,3,4]:
        cnt=collections.Counter(); ctxc=collections.Counter()
        for i in range(k,n):
            c=d[i-k:i]; s=d[i]
            cnt[(c,s)]+=1; ctxc[c]+=1
        H=0.0
        for (c,s),v in cnt.items():
            p=v/ctxc[c]
            H-= (v/n)*math.log2(p)
        print(f'{name:14s} order-{k}: {H:.4f} bits/B -> {n*H/8:9.1f} B  (#ctx={len(ctxc)})')
    print()
# line delta
for name in ['telemetry.txt','tele2.txt']:
    d=open('/home/timmy/echo/'+name,'rb').read()
    lines=d.split(b'\n')
    x=b''; 
    prev=None
    for L in lines:
        if prev is not None:
            m=max(len(L),len(prev))
            x+=bytes((L[i] if i<len(L) else 0)^(prev[i] if i<len(prev) else 0) for i in range(m))
        prev=L
    n=len(x); c=collections.Counter(x)
    H=-sum((v/n)*math.log2(v/n) for v in c.values())
    print(f'{name} line-xor n={n} H0={H:.4f} -> {n*H/8:.1f} B')
