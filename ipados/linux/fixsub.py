# the kernel member's cpusubtype as Apple's ld64 writes it for arm64e kernels (kernel ptrauth ABI bit), equal to the collection's: DarwinBoot compares them
import struct,sys
p=sys.argv[1]; f=open(p,'r+b'); d=f.read(0x20000); U=lambda o:struct.unpack_from('<I',d,o)[0]
o=32
for i in range(U(16)):
    if U(o)==0x80000035 and d[o+U(o+24):].startswith(b'com.apple.kernel\0'):
        h=struct.unpack_from('<Q',d,o+16)[0]; f.seek(h+8); old=f.read(4); f.seek(h+8); f.write(d[8:12]); print('cpusubtype',old.hex(),'->',d[8:12].hex())
    o+=U(o+4)
