#!/usr/bin/env python3
"""ex.py ps | ls DIR | cat FILE | get FILE OUT: the guest's file mailbox, through guest RAM"""
import sys,time,struct,mmap
A=sys.argv; sys.argv=['x','x']
exec(open('/home/user/gr.py').read().split("if __name__=='__main__' :")[0])
fw=open('/dev/shm/guest.ram','r+b'); W=mmap.mmap(fw.fileno(),0)
def off(v): return v-KVA+KPA-0x40000000
B=off(BY['_droidvm_export_box'])
def req(kind,path='',offset=0,length=0,tmo=60):
    r,=struct.unpack('<I',W[B:B+4])
    # struct: request, done, kind, status, offset, length, total, path
    W[B+8:B+12]=struct.pack('<I',kind); W[B+16:B+40]=struct.pack('<QQQ',offset,length,0); W[B+40:B+552]=path.encode().ljust(512,b'\0')
    W[B:B+4]=struct.pack('<I',r+1); t=time.time()
    while struct.unpack('<I',W[B+4:B+8])[0]!=r+1:
        if time.time()-t>tmo: raise SystemExit('no answer')
        time.sleep(.02)
    st,=struct.unpack('<i',W[B+12:B+16]); o,l,tot=struct.unpack('<QQQ',W[B+16:B+40]); p=q(BY['_droidvm_export_data_pa'])
    return st,W[p-0x40000000:p-0x40000000+l],tot
def full(kind,path):
    d=b''
    while True:
        s,x,t=req(kind,path,len(d))
        if s: raise SystemExit(f'errno {s}')
        d+=x
        if kind!=0 and kind!=9 or len(d)>=t or not x: return d
if __name__=='__main__':
    c=A[1]
    if c=='ps': print(full(2,'').decode())
    elif c=='ls': print(full(1,A[2]).decode())
    elif c=='tree': print(full(6,A[2]).decode())
    elif c=='cat': sys.stdout.write(full(0,A[2]).decode(errors='replace'))
    elif c=='reg': print(full(9,A[2] if len(A)>2 else '').decode(errors='replace'))
    elif c=='shot':
        d=b''
        while True:
            st,x,t=req(7,A[2],len(d),0,300)
            if st: raise SystemExit(f'errno {st}')
            d+=x
            if len(d)>=t or not x: break
        open(A[3],'wb').write(d); print(len(d))
    elif c=='get': open(A[3],'wb').write(full(0,A[2]))
