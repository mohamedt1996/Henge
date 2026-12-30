#!/usr/bin/env python3
"""sym.py [ADDR…] or console text on stdin: symbols for collection addresses"""
import sys,json,re,bisect
W='/home/user/droid-vm/unixnu/out/droidvm/ipados-27.0.1-24A446/droidvm_ipados27'
k=json.load(open(W+'/kernel/kernel.json'))['statistics']['segment_layout']
L=[(int(v['old'],16),int(v['new'],16),int(v['size'],16)) for v in k.values()]
S=[]
for l in open('/tmp/nat.nm'):
    p=l.split()
    if len(p)==3 and not p[2].startswith(('ltmp','l_')):
        a=int(p[0],16)
        for o,n,z in L:
            if o<=a<o+z: S.append((a-o+n,p[2])); break
S.sort(); K=[a for a,_ in S]
hi=max(n+z for o,n,z in L); 
sys.path.insert(0,'/home/user/droid-vm/unixnu/kits/XnuPrelink'); import kc_image
raw=open(W+'/kernel/kernel.macho','rb').read(); top=kc_image.Image(raw)
R=[]
for n,(v,o) in top.entries.items():
    if n=='com.apple.kernel': continue
    for s in kc_image.Image(raw,o).segments:
        if s['name']!='__LINKEDIT' and s['size']: R.append((s['va'],s['size'],n,s['name']))
def sym(a):
    for v,z,n,s in R:
        if v<=a<v+z: return f'{n}:{s}+{a-v:#x} (cache {a:#x})'
    if any(n<=a<n+z for o,n,z in L):
        i=bisect.bisect_right(K,a)-1
        if i>=0: return f'{S[i][1]}+{a-S[i][0]:#x}'
    return '?'
if __name__=='__main__':
    if len(sys.argv)>1:
        for a in sys.argv[1:]: a=int(a,16); print(hex(a),sym(a))
    else:
        for l in sys.stdin:
            m=re.findall(r'0xf{4,}[0-9a-f]+',l); print(l.rstrip()[:200],*[sym(int(x,16)) for x in m if sym(int(x,16))!='?'],sep='  ')
