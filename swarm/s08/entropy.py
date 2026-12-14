import math, sys, collections
for name in ['telemetry.txt','tele2.txt','text.txt','binary.bin','random.bin']:
    d=open('/home/timmy/echo/'+name,'rb').read()
    n=len(d)
    c0=collections.Counter(d)
    h0=-sum((v/n)*math.log2(v/n) for v in c0.values())
    c1=collections.Counter(zip(d,d[1:]))
    # conditional entropy H(X_t | X_{t-1})
    ctx=collections.Counter(d[:-1])
    h1=0.0
    for (a,b),v in c1.items():
        p=v/ctx[a]
        h1-= (v/n)*math.log2(p)
    print(f'{name:14s} n={n:7d} H0={h0:.4f} bits/B -> {n*h0/8:9.1f} B  H1={h1:.4f} bits/B -> {n*h1/8:9.1f} B  zstd-1={__import__("subprocess").check_output(["zstd","-1","-q","-c","/home/timmy/echo/"+name]).__len__()}')
