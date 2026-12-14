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

def step_full(x,s,lf,cum):
    f=1<<lf[s]; y=((x>>lf[s])<<T)+cum[s]+(x&(f-1))
    bs=[]
    while y>=X:
        bs.append(y&255); y>>=8
    return y,bs

def enc(seq,lf,cum):
    x=XMIN; out=[]
    for s in seq:
        x,bs=step_full(x,s,lf,cum); out+=bs
    tail=[(x>>(8*k))&255 for k in range(7,-1,-1)]
    return list(reversed(out+tail)),x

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
            _,bs=step_full(xp,s,lf,cum)
            if len(bs)==k and bs==stream[rp:rp+k][::-1]:
                # emitted bytes b0..b(k-1); reversed stream has b(k-1)..b0
                found=(s,xp,k); break
        if found is None: return None,i
        s,x,k=found; seq.append(s); rp+=k
    return seq,rp

random.seed(2)
for trial in range(50):
    ns=random.randint(2,20)
    syms=random.sample(range(256),ns)
    counts={s:random.randint(1,100) for s in syms}
    lf,cum=build_freqs(counts)
    seq=[random.choice(syms) for _ in range(200)]
    st,xf=enc(seq,lf,cum)
    d,used=dec(st,lf,cum,len(seq))
    if d!=seq:
        print("FAIL",trial,"used",used,"len",len(st)); break
else:
    print("ALL OK")
