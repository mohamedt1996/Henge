import json,subprocess,sys,time
K='/home/user/droid-vm/unixnu/out/feeds/xnu-3199e8bc/tools/lldbmacros/kcdata.py'
def take():
    subprocess.run([sys.executable,'/home/user/ex.py','shot','-1','/tmp/all.kc'],check=True,capture_output=True)
    return json.loads(subprocess.run([sys.executable,K,'/tmp/all.kc'],capture_output=True,text=True,check=True).stdout)['kcdata_stackshot']
def acc(j):
    r={}
    for p,t in j['task_snapshots'].items():
        s=t['task_snapshot']; us=sy=0
        for h in t.get('thread_snapshots',{}).values():
            x=h.get('thread_snapshot',{}); us+=x.get('ths_user_time',0); sy+=x.get('ths_sys_time',0)
        r[p,s['ts_p_comm']]=(us/1e9+s['ts_user_time_in_terminated_thre']/1e9,sy/1e9+s['ts_system_time_in_terminated_th']/1e9,s['ts_faults'],s['ts_pageins'],len(t.get('thread_snapshots',{})))
    return r
j=take(); x=acc(j); t0=j.get('mach_absolute_time'); w=time.time(); time.sleep(float(sys.argv[1])); j=take(); y=acc(j)
print('guest s',(j.get('mach_absolute_time')-t0)/1e9,'host s',round(time.time()-w,1),'procs',len(y))
for k in sorted(y,key=lambda k:-(sum(y[k][:2])-sum(x.get(k,(0,0))[:2])))[:18]:
    o=x.get(k,(0,0,0,0,0)); print(k,'user +%.2f sys +%.2f'%(y[k][0]-o[0],y[k][1]-o[1]),'faults +%d pageins +%d'%(y[k][2]-o[2],y[k][3]-o[3]),'total %.1f/%.1f'%y[k][:2])
