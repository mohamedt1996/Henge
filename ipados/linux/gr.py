#!/usr/bin/env python3
"""gr.py: read the rig guest's RAM. gr.py procs | gr.py SYMBOL [LEN] | gr.py msg (kernel message buffer)"""
import sys,re,struct,mmap
sys.argv,ARGV=['x'],sys.argv
exec(open('/home/user/sym.py').read().split("if __name__")[0])
BY={n:a for a,n in S}
ram=open('/dev/shm/guest.ram','rb'); RAM=mmap.mmap(ram.fileno(),0,prot=mmap.PROT_READ)
log=open('/home/user/rig/serial.log','rb').read().replace(b'\0',b''); mo=re.findall(rb'ARM64 va=0x([0-9A-F]+) pa=0x([0-9A-F]+)',log)[-1]
KVA,KPA=int(mo[0],16),int(mo[1],16)
def pa(p,n): return RAM[p-0x40000000:p-0x40000000+n]
def kv(v,n): return pa(v-KVA+KPA,n)
def q(v): return struct.unpack('<Q',kv(v,8))[0]
if __name__=='__main__' :
    c=ARGV[1]
    if c=='procs':
        print('passes',struct.unpack('<I',kv(BY['_boot_process_passes'],4))[0])
        r=kv(BY['_boot_process_rows'],1200)
        for i in range(10): print(r[i*120:i*120+120].split(b'\0')[0].decode(errors='replace'))
    else:
        n=int(ARGV[2],0) if len(ARGV)>2 else 8; d=kv(BY.get('_'+c) or BY[c],n); print(d.hex(' ',8))
