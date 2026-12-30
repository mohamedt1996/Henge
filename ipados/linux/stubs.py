import sys,json
from collections import Counter
W,out=sys.argv[1:]
k=json.load(open(W+'/kernel/kernel.json')); n=json.load(open('/home/user/macnames.json')); m=json.load(open(W+'/kernel/kernel.map.json'))
print({x:k[x] for x in('collection_base','collection_slide','native_link_address','missing_address_space')})
st=Counter()
for d in k['stubbed'].values():
    for a,c in d.items(): st[int(a,16)]+=c
mi=Counter()
for d in k['missing'].values():
    for a,c in d.items(): mi[int(a,16)]+=c
allf={int(x,16) for x in n['names']}|{int(x,16) for x in m['functions']}
best=max(((sum((a+d) in allf for a in st),d) for d in (0,0xfffffe0000000000-0xfffffff000000000,)),key=lambda t:t[0]); 
if best[0]<50:
    c=Counter()
    s=sorted(st)[:40]
    for f in allf:
        for a in s: c[f-a]+=1
    d=c.most_common(1)[0][1] and c.most_common(1)[0][0]; best=(sum((a+d) in allf for a in st),d)
print('stubs',len(st),'refs',sum(st.values()),'missing',len(mi),'delta',hex(best[1]),best[0])
d=best[1]; c=Counter(); un=Counter()
for a,cn in st.items():
    h=hex(a+d)
    if h in n['new']: c['new '+n['new'][h][2]+(' votes' if n['new'][h][3] else '')]+=1
    elif h in n['names']:
        nm=n['names'][h][0]; c['named, not in native' if nm else 'aligned, no symbol']+=1
        if nm: un[nm[0]]+=cn
    else: c['not aligned']+=1
print(c); json.dump(un,open(out,'w'))
print(un.most_common(150))
