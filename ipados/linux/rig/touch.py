"""touch.py X0 Y0 X1 Y1 [MS [HOLD]]: a finger on the guest's touch screen, in 0..1 of its size (equal points: a tap);
HOLD: seconds it rests before it lifts (0.3; the unlock swipe needs 0, a flick that lifts while it moves)"""
import socket,json,sys,time
x0,y0,x1,y1=map(float,sys.argv[1:5]); ms=int(sys.argv[5]) if len(sys.argv)>5 else 400
s=socket.socket(socket.AF_UNIX); s.connect('/home/user/rig/qmp.sock'); f=s.makefile('rw')
def c(e,**a):
    f.write(json.dumps({'execute':e,'arguments':a})+'\n'); f.flush()
    while True:
        r=json.loads(f.readline())
        if 'return' in r or 'error' in r: return r
f.readline(); c('qmp_capabilities')
def m(t,x=None,y=None,i=1):
    e=[]
    if t!='data': e.append({'type':'mtt','data':{'type':t,'slot':0,'tracking-id':i,'axis':'x','value':0}})
    if x is not None:
        for ax,v in(('x',x),('y',y)): e.append({'type':'mtt','data':{'type':'data','slot':0,'tracking-id':i,'axis':ax,'value':int(v*32767)}})
    return c('input-send-event',events=e)
print(m('begin',x0,y0)); n=max(2,min(6,ms//60),ms//100)
for k in range(1,n+1): m('update',x0+(x1-x0)*k/n,y0+(y1-y0)*k/n); time.sleep(ms/n/1000)
time.sleep(float(sys.argv[6]) if len(sys.argv)>6 else .3); print(m('end',i=-1))
