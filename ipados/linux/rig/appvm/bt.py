import subprocess,re,struct,sys,os
def mon(*c): return subprocess.run(['python3','m.py',*c],capture_output=True,text=True).stdout
mon('stop'); r=mon('info registers'); g=lambda n:int(re.search(n+r'=([0-9a-f]{16})',r).group(1),16)
mon('memsave 0x83de0000 0x20000 "/tmp/st.bin"','memsave 0x13d000000 0x2f00000 "/tmp/hi.bin"')
st=open('/tmp/st.bin','rb').read(); hi=open('/tmp/hi.bin','rb').read(); B=0x13d000000
mods=[(m.start()+B,m.group(1).decode()) for m in re.finditer(rb'/DEBUG/([\w]+)\.dll',hi)]
def who(a):
    n=[m for m in mods if m[0]>a]; return min(n)[1] if n else '?'
print('pc',hex(g('PC')),who(g('PC')),'x30',hex(g('X30')))
fp=g('X29')
while 0x83de0000<=fp<0x83dffff0:
    f,l=struct.unpack_from('<QQ',st,fp-0x83de0000); print(hex(fp),hex(l),who(l)); 
    if f<=fp: break
    fp=f
mon('cont')
