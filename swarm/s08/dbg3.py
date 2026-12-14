T=8; X=1<<48; XMIN=X//256
lf={0:7,1:6,2:6}; cum={0:0,1:128,2:192}
seq=[2,0,1,2,1,0,2,0]

def step_full(x,s):
    y=((x>>lf[s])<<T)+cum[s]+(x&((1<<lf[s])-1)); bs=[]
    while y>=X: bs.append(y&255); y>>=8
    return y,bs

x=XMIN; out=[]; states=[]
for s in seq:
    st=states.append((x,s))
    x,bs=step_full(x,s); out+=bs
    print('enc s',s,'pre',hex(states[-1][0]),'post',hex(x),'bs',bs)
tail=[(x>>(8*k))&255 for k in range(7,-1,-1)]
stream=list(reversed(out+tail))
print('stream',[hex(b) for b in stream])
x2=0
for k in range(8): x2|=stream[k]<<(8*k)
rp=8; table={}
for s in lf:
    for k in range(cum[s],cum[s]+(1<<lf[s])): table[k]=s
for i in range(len(seq)-1,-1,-1):
    print('DEC i',i,'x2',hex(x2),'rp',rp,'truepre',hex(states[i][0]),'truesym',states[i][1])
    cands=[]
    for k in range(0,5):
        if rp+k>len(stream): break
        y=x2
        for j in range(k): y=(y<<8)|stream[rp+j]
        slot=y&255
        if slot not in table: continue
        s=table[slot]; xp=((y>>8)<<lf[s])+(slot-cum[s])
        _,bs=step_full(xp,s)
        print('  k',k,'s',s,'xp',hex(xp),'bs',bs,'expected',stream[rp:rp+k][::-1])
        if XMIN<=xp<X and bs==stream[rp:rp+k][::-1]: cands.append((k,s,xp))
    print('  cands',cands)
    if not cands: break
    k,s,x2=cands[0]; rp+=k
