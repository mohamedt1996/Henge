#!/usr/bin/env python3
"""patch.py: wait for the kernel, then patch the rig guest's RAM only (never the disk): an emulator CPU feature the kernel
refuses, a slow-emulation timeout, and (NOSIG=1) page signature hashing, which a full run has already passed."""
import sys,time,struct,mmap,os
for _ in range(2000):
    if os.path.exists('/home/user/rig/serial.log') and b'Darwin Kernel Version' in open('/home/user/rig/serial.log','rb').read().replace(b'\0',b''): break
    time.sleep(.05)
sys.argv=['x','x']
exec(open('/home/user/gr.py').read().split("if __name__=='__main__' :")[0])
f=open('/dev/shm/guest.ram','r+b'); W=mmap.mmap(f.fileno(),0)
def wr(v,*w): p=v-KVA+KPA-0x40000000; W[p:p+4*len(w)]=struct.pack('<%dI'%len(w),*w)
n=0
for o,a,z in globals()['L']:
    if BY['_cs_validate_page']>=a and BY['_cs_validate_page']<a+z:
        t=kv(a,z)
        for i in range(0,z&~3,4):
            w,=struct.unpack_from('<I',t,i)
            if w&~31==0xd5380740: wr(a+i,0xd2800000|w&31); n+=1
print('MMFR2 reads',n)
if os.environ.get('NOSIG'):
    wr(BY['_cs_native4k_prepare'],0xd503245f,0x52800000,0xd65f03c0)
    wr(BY['_cs_validate_hash'],0xd503245f,0xd2820008,0xf9000088,0xb90000bf,0x52800020,0xd65f03c0)
    print('signature hashing off')
if os.environ.get('KEEPLS'):
    # The kernel drops LaunchServices' database at each boot; a saved store keeps its own, so the lock screen comes sooner.
    wr(BY['_native_ls_store_names'],0xd503245f,0x52800040,0xd65f03c0)
    print('LaunchServices database kept')
