import math
names=["telemetry.txt","tele2.txt","logs.txt","json.txt","csv.txt"]
data={n:open("/home/timmy/echo/"+n,"rb").read() for n in names}

def size(d, init, incr, halve=0, maxc=65535):
    C=[[init]*256 for _ in range(256)]; T=[init*256]*256
    bits=0.0; n=len(d)
    for i,b in enumerate(d):
        ctx=b if False else 0
    # proper loop
    prev=0
    for i,b in enumerate(d):
        c=prev
        p=C[c][b]/T[c]
        bits += -math.log2(p)
        nv=C[c][b]+incr
        if halve and (i+1)%halve==0:
            for s in range(256):
                C[c][s]=(C[c][s]+1)//2
            T[c]=sum(C[c])
        if nv>maxc:
            # scale context
            for s in range(256): C[c][s]//=2
            T[c]=sum(C[c]); nv=C[c][b]+incr
        C[c][b]=nv; T[c]+=incr
        prev=b
    return bits/8

for incr in [1,4,16,32,64,128,256,512,1024]:
    row=[size(data[n],1,incr) for n in names]
    print(f"incr={incr:5d} | " + " ".join(f"{v:10.0f}" for v in row))
print()
for halve in [4096,1024,256,64,16]:
    row=[size(data[n],1,4,halve) for n in names]
    print(f"halve every {halve:5d} incr=4 | " + " ".join(f"{v:10.0f}" for v in row))
