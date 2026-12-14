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

random.seed(1)
ns=random.randint(2,20)
syms=random.sample(range(256),ns)
counts={s:random.randint(1,100) for s in syms}
lf,cum=build_freqs(counts)
seq=[random.choice(syms) for _ in range(200)]
x=XMIN; emitted=[]
states=[]
for s in seq:
    y,n=step(x,s,lf,cum)
    states.append((x,s,n,y))
    for j in range(n): emitted.append((y>>(8*j))&255)
    x=y
stream=list(reversed(emitted+[ (x>>(8*k))&255 for k in range(7,-1,-1)]))
print('lf',lf,'cum',cum)
# decode forward with oracle: find k from states in reverse
x2=0
for k in range(8): x2|=stream[k]<<(8*k)
rp=8
for i in range(len(seq)-1,-1,-1):
    x_true,s_true,n_true,y_true=states[i]
    print('i',i,'x2',hex(x2),'true x',hex(x_true),'true n',n_true,'rp',rp)
    found=[]
    for k in range(0,5):
        if rp+k>len(stream): break
        y=x2
        for j in range(k): y=(y<<8)|stream[rp+j]
        slot=y&255
        for s in lf:
            if cum[s]<=slot<cum[s]+(1<<lf[s]):
                xp=((y>>8)<<lf[s])+(slot-cum[s])
                if XMIN<=xp<X:
                    _,nc=step(xp,s,lf,cum)
                    found.append((k,s,hex(xp),nc))
                break
    print('  candidates',found[:6])
    if not found: break
    cand=[c for c in found if c[0]==c[3]]
    print('  valid',cand)
    if not cand: break
    k,s,_,_=cand[0]; x2=int(cand[0][2],16); rp+=k
