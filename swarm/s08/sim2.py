import random
T=8; X=1<<48; XMIN=X//256

def build_freqs(counts):
    syms=[s for s in counts if counts[s]>0]
    lf={s:0 for s in syms}; total=len(syms)
    while total < (1<<T):
        best=max(syms,key=lambda s:(counts[s]/(1<<lf[s]), -(1<<lf[s])))
        total+=1<<lf[best]; lf[best]+=1
    cum={}; a=0
    for s in sorted(syms):
        cum[s]=a; a+=1<<lf[s]
    return lf,cum

def step(x,s,lf,cum):
    y=((x>>lf[s])<<T)+cum[s]+(x&((1<<lf[s])-1))
    n=0
    while y>=X: y>>=8; n+=1
    return y,n

def enc(seq,lf,cum):
    x=XMIN; out=[]
    for s in seq:
        y,n=step(x,s,lf,cum)
        for j in range(n): out.append((y<<(8*j))&255)  # wrong; fix below
        x=y
    return out,x

def enc2(seq,lf,cum):
    x=XMIN; out=[]
    for s in seq:
        f=1<<lf[s]; y=((x>>lf[s])<<T)+cum[s]+(x&(f-1))
        while y>=X:
            out.append(y&255); y>>=8
        x=y
    return list(reversed(out)),x  # reversed stream

def dec(stream,lf,cum,n):
    x=0
    for k in range(8): x|=stream[k]<<(8*k)
    rp=8; seq=[]
    table={}
    for s in lf:
        for k in range(cum[s],cum[s]+(1<<lf[s])): table[k]=s
    for i in range(n):
        found=None
        for k in range(0,5):
            if rp+k>len(stream): break
            y=x
            for j in range(k): y=(y<<8)|stream[rp+j]
            slot=y&((1<<T)-1)
            if slot not in table: continue
            s=table[slot]; xp=((y>>T)<<lf[s])+(slot-cum[s])
            if not (XMIN<=xp<X): continue
            _,nc=step(xp,s,lf,cum)
            if nc==k:
                found=(s,xp,k); break
        if found is None: return None,i
        s,x,k=found; seq.append(s); rp+=k
    return seq,rp

random.seed(1)
for trial in range(100):
    ns=random.randint(2,20)
    syms=random.sample(range(256),ns)
    counts={s:random.randint(1,100) for s in syms}
    lf,cum=build_freqs(counts)
    seq=[random.choice(syms) for _ in range(200)]
    st,xf=enc2(seq,lf,cum)
    d,used=dec(st,lf,cum,len(seq))
    if d!=seq:
        print("FAIL trial",trial,"used",used,"len",len(st)); break
else:
    print("ALL 100 TRIALS OK")
