#!/usr/bin/env python3
"""dis.py COLLECTION_ADDR BEFORE AFTER: disassemble from the final kernel"""
import sys,subprocess,os
AA_=(int(sys.argv[1],16),int(sys.argv[2]),int(sys.argv[3])); sys.argv=['x']
exec(open('/home/user/sym.py').read().split("if __name__")[0])
a,b,c=AA_
im=[top]+[kc_image.Image(raw,o) for v,o in top.entries.values()]
for i in im:
    try: d=i.read(a-b,b+c); break
    except ValueError: pass
import struct
s='.arch_extension pauth\n'
open('/tmp/d.bin','wb').write(d)
o=subprocess.run(['llvm-mc-18','-disassemble','-triple=arm64e-apple-ios','-mattr=+v8.5a,+pauth'],input='\n'.join(' '.join(hex(x) for x in d[j:j+4]) for j in range(0,len(d),4)),capture_output=True,text=True)
ls=[l.strip().replace('\t',' ') for l in o.stdout.splitlines() if l.strip() and not l.strip().startswith('.')]
import re
for j,l in enumerate(ls):
    p=a-b+4*j; w=struct.unpack_from('<I',d,4*j)[0]; x=''
    if w&0x7c000000==0x14000000: x=sym(p+kc_image.signed(w&0x3ffffff,26)*4)
    print('>' if p==a else ' ',hex(p),l,x)
print(o.stderr[:300])
