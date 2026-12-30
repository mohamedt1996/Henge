#!/usr/bin/env python3
"""Order alignment of iPadOS's kernel functions with macOS's (same sources, compiler and link order), then names onto the board's kernel.
macalign.py KIT IPAD_KC MAC_KC NATIVE BOARD_MAP OUT.json"""
import sys, json, bisect
from collections import Counter, defaultdict
kit, ipad, mac, native, bmap, out = sys.argv[1:]
sys.path.insert(0, kit)
import fileset_match as fm, kc_image
I = kc_image.Image
def side(path, entry=None):
    raw = open(path,'rb').read(); top = I(raw)
    e = I(raw, top.entries[entry][1]) if entry else top
    return fm.Side(e, top.fixups(), e.mapped()), top
O, otop = side(ipad,'com.apple.kernel'); M,_ = side(mac,'com.apple.kernel'); N,_ = side(native)
os_, ms = [s for s in O.starts if s in O.functions], [s for s in M.starts if s in M.functions]
print(len(os_), len(ms), len(N.functions), 'mac symbols', len(M.symbol_names))
dg = lambda S,a: S.checked_functions[a]['digest']
ln = lambda S,a: S.functions[a]['length']
st = lambda S,a: frozenset(S.functions[a]['strings'].values())
def uniq(S, L, key):
    c=defaultdict(list)
    for i,a in enumerate(L):
        k=key(S,a)
        if k: c[k].append(i)
    return {k:v[0] for k,v in c.items() if len(v)==1}
pairs=[]
for key in (dg, st):
    a,b=uniq(O,os_,key),uniq(M,ms,key)
    pairs += [(a[k],b[k]) for k in a if k in b]
def lis(p):
    p=sorted(set(p)); tails=[];idx=[];prev=[-1]*len(p)
    for i,(x,y) in enumerate(p):
        j=bisect.bisect_left(tails,y)
        if j==len(tails): tails.append(y);idx.append(i)
        else: tails[j]=y;idx[j]=i
        prev[i]=idx[j-1] if j else -1
    r=[];i=idx[-1]
    while i>=0: r.append(p[i]);i=prev[i]
    r=r[::-1]; o=[r[0]]
    for q in r[1:]:
        if q[0]>o[-1][0] and q[1]>o[-1][1]: o.append(q)
    return o
chain=lis(pairs); print('anchors',len(set(pairs)),'in order',len(chain))
# LIS is over sorted-by-x with strictly rising y
cc={}
def bag(S,a):
    k=(id(S),a)
    if k not in cc:
        e=S.functions[a]['end']; _,_,sh=kc_image.scan(S.image.read(a,e-a),a)
        cc[k]=Counter(w&0xffc00000 if (w>>25)&0xf in(4,12,6,14) else w for w in sh)  # offsets of struct fields differ between devices
    return cc[k]
def sim(a,b):
    x,y=bag(O,a),bag(M,b); return sum((x&y).values())/max(sum(x.values()),sum(y.values()))
def score(i,j):
    a,b=os_[i],ms[j]
    if dg(O,a)==dg(M,b): return 10+min(ln(O,a),20)
    sa,sb=st(O,a),st(M,b)
    if sa and sb: 
        inter=len(sa&sb)
        return 9+inter if inter*2>=max(len(sa),len(sb)) else -9
    if bool(sa)!=bool(sb) and len(sa|sb)>1: return -9
    x,y=ln(O,a),ln(M,b)
    if min(x,y)*3<max(x,y): return -9
    q=sim(a,b); return 7*q if q>=.55 else -9
res={}; big=0
bounds=[(-1,-1)]+chain+[(len(os_),len(ms))]
for (a,b),(c,d) in zip(bounds,bounds[1:]):
    if a>=0: res[a]=(b, 'anchor')
    n,m=c-a-1,d-b-1
    if not n or not m: continue
    if n*m>3_000_000: big+=1; continue
    T=[[0]*(m+1) for _ in range(n+1)]; S=[[score(a+1+i,b+1+j) for j in range(m)] for i in range(n)]
    for i in range(n-1,-1,-1):
        for j in range(m-1,-1,-1): T[i][j]=max(T[i+1][j],T[i][j+1],T[i+1][j+1]+S[i][j])
    i=j=0
    while i<n and j<m:
        if S[i][j]>0 and T[i][j]==T[i+1][j+1]+S[i][j]:
            res[a+1+i]=(b+1+j,'digest' if S[i][j]>=10 and dg(O,os_[a+1+i])==dg(M,ms[b+1+j]) else 'strings' if S[i][j]>=8 else 'length'); i+=1;j+=1
        elif T[i+1][j]>=T[i][j+1]: i+=1
        else: j+=1
print('aligned',len(res),Counter(h for _,h in res.values()),'skipped gaps',big)
P={os_[i]:(ms[j],h) for i,(j,h) in res.items()}
# check by calls: callees of a pair agree
good,bad=Counter(),Counter()
for a,(b,h) in P.items():
    for (x,t),(y,u) in zip(O.functions[a]['calls'],M.functions[b]['calls']) if len(O.functions[a]['calls'])==len(M.functions[b]['calls']) else ():
        if t in P and u in M.functions:
            (good if P[t][0]==u else bad)[t]+=1
print('call votes agree',sum(good.values()),'disagree',sum(bad.values()))
drop=[a for a in P if bad[a]>good[a]]; print('dropped by votes',len(drop))
for a in drop: del P[a]
DV=defaultdict(Counter)
for a,(b,h) in P.items():
    x,y=O.checked_functions[a],M.checked_functions[b]
    if x['digest']!=y['digest']: continue
    yr=dict(y['refs'])
    for p,t in x['refs']:
        if p in yr and not O.in_exec(t) and O.in_mapped(t): DV[t][yr[p]]+=1
dnames={hex(t):(sorted(M.symbol_names.get(c.most_common(1)[0][0],())),c.most_common(1)[0][1],sum(c.values())) for t,c in DV.items()}
names={}
for a,(b,h) in P.items():
    nm=M.symbol_names.get(b,())
    names[a]=(sorted(nm),h,good[a],round(sim(a,b),2))
bm=json.load(open(bmap))['functions']
cmp=Counter(); ex=[]; new={}
for a,(nm,h,g,q) in names.items():
    t={N.named_functions[n] for n in nm if n in N.named_functions}
    k=hex(a); 
    if k in bm:
        if len(t)==1:
            same=int(bm[k]['native'],16) in t; cmp[(bm[k]['how'],h,same)]+=1
            if not same: ex.append((k,bm[k]['how'],bm[k]['name'],h,nm[:1],g,q))
    elif len(t)==1: new[k]=(hex(next(iter(t))),nm[0],h,g,q)
for k,v in sorted(cmp.items(),key=str): print(k,v)
print('new pairs',len(new)); print(*ex[:25],sep='\n')
kern=O.mapped; inside=lambda x:any(b<=x<e for b,e in kern)
fx=O.fixups; 
json.dump({'data':dnames,'names':{hex(a):v for a,v in names.items()},'new':new,'disagree':ex},open(out,'w'))
