#!/usr/bin/env python3
"""Merge the macOS-derived names into the saved pairing. macmerge.py MAP NATIVE_SYMS(nm output)"""
import sys,json
from collections import Counter
mp,nmf=sys.argv[1:]
m=json.load(open(mp)); al=json.load(open('/home/user/macnames.json')); vo=json.load(open('/home/user/kextvote.json'))
S={}
for l in open(nmf):
    p=l.split()
    if len(p)==3: S.setdefault(p[2],set()).add((int(p[0],16),p[1]))
def nat(names,data=False):
    r={(hex(next(iter(S[n]))[0]),n) for n in names if len(S.get(n,()))==1}
    return min(r) if len({x for x,_ in r})==1 else None
F,D=m['functions'],m['data']; st=Counter(); log=[]
for a in set(al['names'])|set(vo):
    if a in al['data'] or a in D: continue
    v=vo.get(a); v=v if v and v[0] and v[2]*3<=v[1] else None
    n=al['names'].get(a); n=n if n and n[0] else None
    if a not in al['names'] and a not in F and int(a,16)<0xfffffe000acb0000: continue   # data
    strong=n and (n[1]!='length' or n[2]>0 or n[3]>=.8)
    if v and v[1]>=1: c,src=v[0],'mac-kext-calls'
    elif strong: c,src=n[0],'mac-order'
    elif v: c,src=v[0],'mac-got'
    elif n: c,src=n[0],'mac-order-weak'
    else: continue
    t=nat(c)
    if not t: st['no native '+src]+=1; log.append(('nonative',a,c[0])); continue
    o=F.get(a)
    if o:
        if o['native']==t[0]: st['same']+=1; continue
        if o['how']=='reviewed' or src=='mac-order-weak' or not(o['how']=='pure-leaf' or src=='mac-kext-calls' or src=='mac-order' and n[1] in('anchor','digest')): st['kept '+o['how']]+=1; log.append(('kept',a,o['name'],c[0],src)); continue
        log.append(('override',a,o['name'],o['how'],t[1],src))
        st['override '+o['how']]+=1
    else: st['new '+src]+=1
    F[a]={'native':t[0],'name':t[1],'addend':0,'how':src}
for a in set(al['data'])|set(vo):
    if a in F or a in al['names']: continue
    v=vo.get(a); d=al['data'].get(a)
    c=v[0] if v and v[0] and v[2]*3<=v[1] else d[0] if d and d[0] and d[1]*3>=d[2]*2 else None
    t=c and nat(c)
    if not t: continue
    if int(a,16)>=0xfffffe000acb0000 and [k for _,k in S[t[1]]][0] in 'tT': continue
    o=D.get(a)
    if o:
        if o['native']==t[0]: st['data same']+=1; continue
        if o['how']=='reviewed': log.append(('data kept',a,o['name'],t[1])); continue
        log.append(('data override',a,o['name'],o['how'],t[1],v,d)); st['data override']+=1
    else: st['data new']+=1
    D[a]={'native':t[0],'name':t[1],'how':'mac-users','sections':['?','?']}
for a,n in {'0xfffffe000b890900':'_vnop_searchfs_desc','0xfffffe000b890bc8':'_iftovt_tab','0xfffffe000b90a7e0':'_rsr_check_vnode','0xfffffe00070446a8':'_UUID_NULL'}.items():
    # named by hand from the import tables' alphabetical order and their neighbours
    D[a]={'native':nat([n])[0],'name':n,'how':'reviewed','sections':['?','?']}
for a,n in json.load(open('/home/user/hand.json')).items():
    # vtable slots beside known methods, or import-table order plus link order
    F[a]={'native':nat([n])[0],'name':n,'addend':0,'how':'reviewed'}
for k,v in sorted(st.items()): print(k,v)
for l in log: print(*l)
json.dump(m,open(mp,'w'),indent=1)
