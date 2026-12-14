import math
from collections import defaultdict

def order_entropy(data, order):
    counts = defaultdict(lambda: defaultdict(int))
    tot = defaultdict(int)
    if order == 0:
        for b in data:
            counts[0][b] += 1; tot[0] += 1
    else:
        prev = 0
        for b in data:
            counts[prev][b] += 1; tot[prev] += 1
            prev = b
    bits = 0.0
    for c, td in counts.items():
        t = tot[c]
        for f in td.values():
            p = f / t
            bits += -f * math.log2(p)
    return bits / len(data)

corpora = ["telemetry.txt","tele2.txt","logs.txt","json.txt","csv.txt",
           "text.txt","source.txt","english.txt","binary.bin","random.bin"]
print(f"{'corpus':16}{'bytes':>9}{'H0':>9}{'H1':>9}{'H2':>9}")
for name in corpora:
    data = open("/home/timmy/echo/"+name,"rb").read()
    h0 = order_entropy(data,0)
    h1 = order_entropy(data,1)
    counts = defaultdict(lambda: defaultdict(int)); tot=defaultdict(int)
    p=0
    for b in data:
        c=(p<<8)|b
        counts[c][b]+=1; tot[c]+=1
        p=b
    h2=0.0
    for c,td in counts.items():
        t=tot[c]
        for f in td.values():
            h2 += -f*math.log2(f/t)
    h2/=len(data)
    print(f"{name:16}{len(data):>9}{h0:>9.4f}{h1:>9.4f}{h2:>9.4f}")
    print(f"  order-1 static size = {h1*len(data)/8:,.0f} B ; order-2 static = {h2*len(data)/8:,.0f} B")
