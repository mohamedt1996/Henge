import socket,re,sys
sys.path.insert(0,'/home/user'); a0=sys.argv; sys.argv=['x']
exec(open('/home/user/sym.py').read().split("if __name__")[0])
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
rd(); cmd('stop')
import subprocess
out=''
for n in range(4):
    cmd(f'cpu {n}'); r=cmd('info registers')
    g=dict(re.findall(r'\b(PC|X\d\d|SP)=([0-9a-f]+)',r)); pc,fp,lr=(int(g[k],16) for k in('PC','X29','X30'))
    st=lambda a: a|0xfffffff000000000 if a>>63 or a&0xf00000000==0 and (a&0xffffffff00000000)>>36 else a
    FR=[pc,lr]; 
    while fp>>40==0xffffff and len(FR)<40:
        m=re.findall(r': 0x([0-9a-f]{16}) 0x([0-9a-f]{16})',cmd(f'x/2gx {fp:#x}')); m=m[0] if m else ()
        if len(m)<2: break
        fp,x=int(m[0],16),int(m[1],16); FR.append(x)
    out+=f'cpu {n}\n'+''.join('   '+hex(a)+' '+sym((a&0xfffffffff)|0xfffffff000000000)+'\n' for a in FR)
cmd('cont')
sys.stdout.write(subprocess.run(['c++filt','-_'],input=out,capture_output=True,text=True).stdout)
