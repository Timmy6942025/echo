import math
from collections import defaultdict
for name in ["telemetry.txt","tele2.txt","logs.txt","json.txt","csv.txt"]:
    d=open("/home/timmy/echo/"+name,"rb").read()
    print(name, len(d))
    for k in [1,2,3,4]:
        cnt=defaultdict(lambda:defaultdict(int)); tot=defaultdict(int)
        ctx=0
        for b in d:
            cnt[ctx][b]+=1; tot[ctx]+=1
            ctx=((ctx<<8)|b)&((1<<(8*k))-1)
        bits=sum(-f*math.log2(f/tot[c]) for c,td in cnt.items() for f in td.values())
        print(f"  order-{k} static: {bits/8:9.1f} B ({bits/len(d):.4f} bits/B), used contexts={len(cnt)}")
