import struct,sys
d=open(sys.argv[1],'rb').read(); U=lambda o:struct.unpack_from('<I',d,o)[0]; Q=lambda o:struct.unpack_from('<Q',d,o)[0]
def hdr(h,v):
    print(f'header {h:#x} cpusub {U(h+8):#x} type {U(h+12)} ncmds {U(h+16)} size {U(h+20):#x} flags {U(h+24):#x}')
    o=h+32; segs=[]; ent=None; files=[]
    for i in range(U(h+16)):
        c,l=U(o),U(o+4)
        if l&7: print('len',l,'cmd',hex(c))
        if c==0x19:
            s=(d[o+8:o+24].rstrip(b'\0').decode(),Q(o+24),Q(o+32),Q(o+40),Q(o+48),U(o+60),U(o+56)); 
            if v: print('  %-18s va %x sz %x off %x fsz %x prot %d max %d'%s)
            if s[2]: segs.append(s)
        elif c==5: ent=Q(o+272); print('entry',hex(ent),'flavor',U(o+8),U(o+12),'len',l)
        elif c==0x80000035: files.append((d[o+U(o+24):o+l].split(b'\0')[0].decode(),Q(o+8),Q(o+16)))
        o+=l
    print('end ok',o==h+32+U(h+20)); 
    for a in segs:
        for b in segs:
            if a[1]<b[1] and b[1]<a[1]+a[2]: print('OVERLAP',a,b)
        if a[4]>a[2] or a[3]+a[4]>len(d): print('BADFILE',a)
    lo=min(s[1] for s in segs); hi=max(s[1]+s[2] for s in segs); print(f'base {lo:#x} end {hi:#x} span {(hi-lo)>>20} MB nseg {len(segs)}')
    return segs,ent,files
S,e,F=hdr(0,1); print(len(F),'fileset entries')
for n,va,o in F:
    if not any(s[3]<=o<s[3]+s[4] and va==s[1]+o-s[3] for s in S): print('header not covered',n,hex(va),hex(o))
    if n=='com.apple.kernel':
        m,e2,_=hdr(o,1); print('entry same',e==e2)
        for c in m:
            if not any(c[1]>=s[1] and c[1]+c[2]<=s[1]+s[2] and not(c[5]&~s[5]) and (c[4]==0 or (c[1]-s[1]+c[4]<=s[4] and c[3]==s[3]+c[1]-s[1])) for s in S): print('SEG NOT COVERED',c)
