import socket,sys,time
s=socket.socket(socket.AF_UNIX); s.connect('/home/user/rig/mon.sock'); s.settimeout(3)
def rd():
    d=b''
    try:
        while not d.endswith(b'(qemu) '):
            r=s.recv(65536)
            if not r: break
            d+=r
    except Exception: pass
    return d.decode(errors='replace')
rd()
for c in sys.argv[1:]:
    s.sendall(c.encode()+b'\n'); print(rd()); time.sleep(.2)
