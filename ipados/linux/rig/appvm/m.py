import socket,sys,time,re
s=socket.socket(socket.AF_UNIX); s.connect('/home/user/qrig/mon.sock'); time.sleep(.2); s.recv(9999)
for c in sys.argv[1:]:
    s.send((c+'\n').encode()); time.sleep(.5); print(re.sub(r'.*\x1b\[K','',s.recv(400000).decode(errors='replace')).replace('\r',''))
