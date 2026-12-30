import sys,json,bisect
exec(open('/home/user/left.py').read().split("for a in sorted(own):")[0])
native='/home/user/droid-vm/unixnu/out/droidvm/ipados-27.0.1-24A446/droidvm_ipados27/tree/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/mach.development.bcm2837.unstripped.noctf'
n=kc_image.Image(open(native,'rb').read()); nf=n.fixups(); ns=n.symbols()
byname={}
for a,l in ns.items():
    for x in l: byname.setdefault(x,a)
nrev={}
for s,f in nf.items(): nrev.setdefault(f[0],[]).append(s)
from collections import Counter
out={}
for a in sorted(own):
    c=Counter(); 
    for s in rev.get(a,[])[:200]:
        dv=fx[s][3]
        for d in list(range(-64,0,8))+list(range(8,72,8)):
            if s+d not in fx: continue
            x=m.get(hex(fx[s+d][0])); 
            if not x or x['how']=='pure-leaf' or not x['name'].startswith('__ZN'): continue
            y=byname.get(x['name'])
            for z in nrev.get(y,[])[:200]:
                f=nf.get(z-d)
                if f and f[3]==dv and dv: c[(ns.get(f[0]) or ['?'])[0]]+=1
    if c and c.most_common(1)[0][0].startswith('__ZN'): out[hex(a)]=c.most_common(1)[0][0]
    print(hex(a),c.most_common(3))
json.dump(out,open('/home/user/vslot.json','w'))
