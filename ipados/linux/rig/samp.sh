#!/bin/bash
# samp.sh N: distinct non-idle CPU stacks over N samples
cd /home/user; for i in $(seq $1); do python3 rig/bt.py > /tmp/bt$i; sleep .3; done; N=$1 python3 - <<'P'
import re,os
seen={}
for i in range(1,int(os.environ['N'])+1):
    for b in open(f'/tmp/bt{i}').read().split('cpu ')[1:]:
        if re.search('Idle|cpu_idle|machine_idle|idle_thread',b): continue
        k=re.sub(r'\+0x\w+|0x\w+','','\n'.join(b.split('\n')[3:]))
        seen.setdefault(k,[0,b])[0]+=1
for n,b in sorted(seen.values(),key=lambda x:-x[0])[:6]: print(n,'x cpu',re.sub(r'0xfffffff\w+ ','',b)[:2300])
P
