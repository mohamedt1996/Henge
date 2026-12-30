import subprocess,sys,json
sys.path.insert(0,'/home/user'); KCF=sys.argv[1]; sys.argv=['x']
exec(open('/home/user/sym.py').read().split("if __name")[0])
j=json.loads(subprocess.run([sys.executable,'/home/user/droid-vm/unixnu/out/feeds/xnu-3199e8bc/tools/lldbmacros/kcdata.py',KCF],capture_output=True,text=True).stdout)['kcdata_stackshot']
for pid,t in j['task_snapshots'].items():
    s=t['task_snapshot']; print('==',pid,s['ts_p_comm'],{k:v for k,v in s.items() if 'time' in k or 'fault' in k or 'cow' in k or 'pagein' in k})
    for tid,h in t.get('thread_snapshots',{}).items():
        ts=h['thread_snapshot'] if 'thread_snapshot' in h else {}
        print(' ',tid,h.get('pth_name') or h.get('dispatch_queue_label'),hex(ts.get('ths_state',0)),'cpu',ts.get('ths_sys_time',0)+ts.get('ths_user_time',0), 'cont',sym(ts.get('ths_continuation',0)&(1<<64)-1))
        for f in h.get('kernel_stack_frames',[]) or []: print('     K',sym((f['lr'] if isinstance(f,dict) else f)&(1<<64)-1))
        for f in h.get('user_stack_frames',[]) or []: print('     U',hex(f['lr'] if isinstance(f,dict) else f))
    for w in t.get('thread_waitinfo',[]) or []: print('  wait',w)
    print([k for k in t])
