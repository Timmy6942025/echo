import random
T=8; X=1<<48

def build_freqs(counts):
    # counts dict sym->int; power-of-two freqs summing to 1<<T
    syms=[s for s in counts if counts[s]>0]
    lf={s:0 for s in syms}; total=len(syms)
    while total < (1<<T):
        best=max(syms,key=lambda s:(counts[s]/(1<<lf[s]), -(1<<lf[s])))
        total+=1<<lf[best]; lf[best]+=1
    cum={}; a=0
    for s in sorted(syms):
        cum[s]=a; a+=1<<lf[s]
    return lf,cum

def enc(seq,lf,cum):
    x=X//256; out=[]
    for s in seq:
        f=1<<lf[s]; r=x&(f-1)
        y=((x>>lf[s])<<T)+cum[s]+r
        while y>=X:
            out.append(y&255); y>>=8
        x=y
    for k in range(7,-1,-1): out.append((x>>(8*k))&255)
    return list(reversed(out)),x

def dec(stream,lf,cum,n):
    x=0
    for k in range(8): x|=stream[k]<<(8*k)
    rp=8; seq=[]
    table={}
    for s in lf:
        for k in range(cum[s],cum[s]+(1<<lf[s])): table[k]=s
    for i in range(n):
        found=None
        for k in range(0,4):
            if rp+k>len(stream): break
            y=x
            for j in range(k): y=(y<<8)|stream[rp+j]
            slot=y&((1<<T)-1)
            if slot not in table: continue
            s=table[slot]; xp=((y>>T)<<lf[s])+(slot-cum[s])
            if (X//256)<=xp<X:
                found=(s,xp,k); break
        if found is None: return None,i
        s,x,k=found; seq.append(s); x=xp; rp+=k
    return seq,rp

random.seed(1)
for trial in range(200):
    ns=random.randint(2,20)
    syms=random.sample(range(256),ns)
    counts={s:random.randint(1,100) for s in syms}
    lf,cum=build_freqs(counts)
    seq=[random.choice(syms) for _ in range(200)]
    st,xf=enc(seq,lf,cum)
    d,used=dec(st,lf,cum,len(seq))
    if d!=seq:
        print("FAIL trial",trial,"used",used,"len",len(st)); break
else:
    print("ALL 200 TRIALS OK")

# debug small
seq=[2,0,1,2,1,0,2,0]
counts={0:7,1:5,2:3}
lf,cum=build_freqs(counts)
print("lf",lf,"cum",cum)
st,xf=enc(seq,lf,cum)
print("xf",hex(xf),"stream",st)
d,used=dec(st,lf,cum,len(seq))
print("dec",d,"used",used)
