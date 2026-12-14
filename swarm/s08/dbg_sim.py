T=8; X=1<<48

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

seq=[2,0,1,2,1,0,2,0]
counts={0:7,1:5,2:3}
lf,cum=build_freqs(counts)
print('lf',lf,'cum',cum)
x=X//256; out=[]
for i,s in enumerate(seq):
    f=1<<lf[s]; y=((x>>lf[s])<<T)+cum[s]+(x&(f-1))
    n=0
    while y>=X:
        out.append(y&255); y>>=8; n+=1
    print(i,'sym',s,'lf',lf[s],'emit',n,'x_after',hex(y))
    x=y
print('emitted',out,'final',hex(x))
