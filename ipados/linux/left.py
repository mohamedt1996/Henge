import json,sys
W='/home/user/droid-vm/unixnu/out/droidvm/ipados-27.0.1-24A446/droidvm_ipados27'
sys.path.insert(0,'/home/user/droid-vm/unixnu/kits/XnuPrelink'); import kc_image
k=json.load(open(W+'/kernel/kernel.json')); m=json.load(open(W+'/kernel/kernel.map.json'))['functions']; al=json.load(open('macnames.json'))['names']; vo=json.load(open('kextvote.json'))
r=open('/home/user/droid-vm/unixnu/out/ipsw/24A446/kernelcache.decompressed','rb').read();t=kc_image.Image(r);fx=t.fixups(); K=kc_image.Image(r,t.entries['com.apple.kernel'][1])
rev={}
for s,f in fx.items(): rev.setdefault(f[0],[]).append(s)
ks=sorted(int(a,16) for a in m); import bisect
own={}
for o,q in k['stubbed'].items():
    for a,c in q.items(): own.setdefault(int(a,16)-0x1f000000000,[]).append((o.split('.')[-1],c))
st=sorted(set(K.function_starts()))
nm=lambda a:(m.get(hex(a)) or {}).get('name','?')
for a in sorted(own):
    i=bisect.bisect(ks,a)
    sz=st[bisect.bisect(st,a)]-a if a in st else -1
    got=[]
    for s in rev.get(a,[])[:3]:
        got.append([nm(fx[s+d][0]) if s+d in fx else None for d in(-8,8)])
    print(hex(a),'size',sz,'mac',(al.get(hex(a)) or vo.get(hex(a)) or ['-'])[0][:1],'|',nm(ks[i-1]),'..',nm(ks[i]),'|',own[a][:4],got)
print('CAND')
N=[]
for l in open('/tmp/nat.nm'):
    p=l.split()
    if len(p)==3 and p[1] in 'tTsS' and not p[2].startswith(('ltmp','l_')) and int(p[0],16)>=0xfffffff0072d4000: N.append((int(p[0],16),p[2]))
N.sort(); pos={n:i for i,(a,n) in enumerate(N)}
import subprocess
for a in sorted(own):
    i=bisect.bisect(ks,a); lo,hi=nm(ks[i-1]),nm(ks[i]); sz=st[bisect.bisect(st,a)]-a
    g=[nm(fx[s+d][0]) if s+d in fx else None for s in rev.get(a,[])[:1] for d in(-8,8)]
    if lo in pos and hi in pos and 0<pos[hi]-pos[lo]<60:
        c=[f'{n}({N[pos[n]+1][0]-x})' for x,n in N[pos[lo]+1:pos[hi]]]
    else:
        c=['near '+lo]+[f'{n}({N[pos[n]+1][0]-x})' for x,n in N[pos[lo]+1:pos[lo]+9]] if lo in pos else ['?']
    print(hex(a),sz,g,c)
