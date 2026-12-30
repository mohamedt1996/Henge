# us.py PROC...: a fresh stackshot of PROCs, user frames named from the shared cache
import sys,subprocess,json,re
P=sys.argv[1:]; sys.argv=['x']
sys.path.insert(0,'/home/user/droid-vm/unixnu-droidvm/tools/rig')
import dsc_sym
C=dsc_sym.Cache('/home/user/dsc/com.apple.dyld')
subprocess.run([sys.executable,'/home/user/ex.py','shot','-1','/tmp/all.kc'],check=True,capture_output=True)
j=json.loads(subprocess.run([sys.executable,'/home/user/droid-vm/unixnu/out/feeds/xnu-3199e8bc/tools/lldbmacros/kcdata.py','/tmp/all.kc'],capture_output=True,text=True).stdout)['kcdata_stackshot']
print({k:v for k,v in j.items() if 'shared' in k}, 'base',hex(C.base))
S=(j.get('shared_cache_dyld_load_info') or {}).get('imageSlidBaseAddress',C.base)-C.base
t=subprocess.run([sys.executable,'/home/user/kc.py','/tmp/all.kc'],capture_output=True,text=True).stdout
on=0
for l in t.splitlines():
    if l.startswith('=='): on=l.split()[2] in P
    if not on: continue
    m=re.match(r'\s+U (0x\w+)',l)
    if m:
        v=int(m[1],16)
        if v==0: continue
        if v>0x180000000: l='     U '+C.symbolize(v-S)
    print(l[:170])
