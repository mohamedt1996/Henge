#!/usr/bin/env python3
"""usamp.py N: sample what runs in user space on each CPU (user frames named from the shared cache), without a stackshot"""
import socket,re,sys,time,collections
N=int(sys.argv[1]); sys.argv=['x']; sys.path.insert(0,'/home/user/droid-vm/unixnu-droidvm/tools/rig')
import dsc_sym,glob
C=dsc_sym.Cache('/home/user/'+__import__('subprocess').run("cd /home/user; find dsc -name dyld_shared_cache_arm64e -printf '%h'",shell=True,capture_output=True,text=True).stdout.strip())
s=socket.socket(socket.AF_UNIX); s.connect('/home/user/rig/mon.sock'); s.settimeout(3)
def rd():
    d=b''
    while not d.endswith(b'(qemu) '):
        try: r=s.recv(65536)
        except Exception: break
        if not r: break
        d+=r
    return d.decode(errors='replace')
def cmd(c): s.sendall(c.encode()+b'\n'); return rd()
rd(); T=[]
M=(1<<39)-1
for k in range(N):
    cmd('stop')
    for n in range(4):
        cmd(f'cpu {n}'); g=dict(re.findall(r'\b(PC|X\d\d|PSTATE)=([0-9a-f]+)',cmd('info registers')))
        if int(g['PSTATE'],16)&0xf: continue
        F=[int(g['PC'],16)]; fp=int(g['X29'],16)
        while fp and len(F)<60:
            m=re.findall(r': 0x([0-9a-f]{16}) 0x([0-9a-f]{16})',cmd(f'x/2gx {fp:#x}'))
            if not m: break
            fp,x=int(m[0][0],16),int(m[0][1],16)&M
            if x: F.append(x)
        T.append(F)
    cmd('cont'); time.sleep(.4)
# slide: the thread's first frame is start_wqthread
w=[f[-1] for f in T if f[-1]>0x180000000]
hdr=[a for a,p in C.images if p.endswith('/libsystem_pthread.dylib')][0]; syms=C.image(hdr)[2]
b=[a for a,nm in syms if nm=='_start_wqthread'][0]+8
c=collections.Counter(x-b for x in w if (x-b)%0x4000==0); S=c.most_common(1)[0][0]; print('slide',hex(S),c.most_common(3))
for f in T: print('--'); [print('  ',(C.symbolize(x-S) if x>0x180000000 else hex(x))[:130]) for x in f]
