#!/usr/bin/env python3
"""Kernel names seen from the kexts: a kext function with the same code in both caches calls/references the same kernel objects."""
import sys, json, struct
from collections import Counter, defaultdict
kit, ipad, mac, out = sys.argv[1:]
sys.path.insert(0,kit)
import kc_image, hashlib
from fileset_shape import checked_shape
from array import array
I=kc_image.Image
def load(p):
    raw=open(p,'rb').read(); top=I(raw); f=top.fixups()
    return raw,top,f,{n:I(raw,o) for n,(v,o) in top.entries.items()}
A,B=load(ipad),load(mac)
ka,kb=A[3]['com.apple.kernel'],B[3]['com.apple.kernel']
sym=kb.symbols()
ins=lambda k:(lambda m:(lambda x:any(b<=x<e for b,e in m)))(k.mapped())
ia,ib=ins(ka),ins(kb)
def funcs(img,fix,isk):
    memo={}; r=defaultdict(list); st=sorted(set(img.function_starts()))
    ex=[(s['va'],s['va']+s['filesize']) for s in img.segments if s['name'] in('__TEXT_EXEC','__TEXT')]
    for i,a in enumerate(st):
        e=next((e for b,e in ex if b<=a<e),None)
        if e is None: continue
        if i+1<len(st): e=min(e,st[i+1])
        if e-a<12 or e-a>65536: continue
        sh,pos,calls,refs=checked_shape(img.read(a,e-a),a)
        def via(x):
            if isk(x): return x
            if x in memo: return memo[x]
            r=x
            sec=img.section(x)
            if sec and 'stubs' in sec['name']:
                for q,y,k in kc_image.scan(img.read(x,16),x)[1]:
                    if y in fix: r=fix[y][0]
            memo[x]=r; return r
        t=[('c',pos[s-a],via(x)) for s,x,_ in calls if s-a in pos and not a<=x<e]
        for s,x,k in refs:
            if s-a not in pos: continue
            if isk(x): t.append(('d',pos[s-a],x))
            f=fix.get(x)
            if f and k=='ldst' and isk(f[0]): t.append(('p',pos[s-a],f[0]))
        r[hashlib.md5(array('I',sh)).digest()].append((a,t))
    return r
V=defaultdict(Counter); nk=0; ga=gb=0
for n in A[3]:
    if n=='com.apple.kernel' or n not in B[3]: continue
    try: x,y=funcs(A[3][n],A[2],ia),funcs(B[3][n],B[2],ib)
    except Exception as ex: print(n,ex); continue
    nk+=1
    sa={(q['segment'],q['name']):q for q in A[3][n].sections}; sb={(q['segment'],q['name']):q for q in B[3][n].sections}
    for q in sa.keys()&sb.keys():
        if 'got' not in q[1] or sa[q]['size']!=sb[q]['size']: continue
        ts=[(A[2].get(sa[q]['va']+o),B[2].get(sb[q]['va']+o)) for o in range(0,sa[q]['size'],8)]
        if any((e is None)!=(f is None) or e and (e[1:]!=f[1:] or ia(e[0])!=ib(f[0])) for e,f in ts): gb+=1; continue
        ga+=1
        for e,f in ts:
            if e and ia(e[0]): V[e[0]][f[0]]+=.5
    for d,l in x.items():
        m=y.get(d,[])
        if len(l)!=len(m): continue
        for (a,t),(b,u) in zip(l,m):
            ta={(k,p):v for k,p,v in t}; tb={(k,p):v for k,p,v in u}
            for k in ta.keys()&tb.keys():
                if ia(ta[k]) and ib(tb[k]): V[ta[k]][tb[k]]+=1 if len(l)==1 else .1
R={}
for a,c in V.items():
    (b,w),*rest=c.most_common(2); 
    R[hex(a)]=(sorted(sym.get(b,())),round(w,1),round(rest[0][1],1) if rest else 0)
print('got tables same',ga,'differ',gb); print(nk,'kexts; kernel objects',len(R),'named',sum(bool(v[0]) for v in R.values()),'contested',sum(v[2]*3>v[1] for v in R.values()))
json.dump(R,open(out,'w'))
