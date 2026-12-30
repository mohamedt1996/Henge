#!/bin/bash
# gjoin.sh: only the kext join (on kernel.nogpu.macho), then payload and disk
set -e
U=/home/user/droid-vm/unixnu; B=/home/user/droid-vm/unixnu-droidvm/ipados27; W=$U/out/droidvm/ipados-27.0.1-24A446/droidvm_ipados27
cd $W/kernel; rm -f kernel.gpu.macho
python3 /home/user/Henge/ipados/linux/gpu/kexts.py --scripts $B/scripts --tree $W/tree --fileset kernel.nogpu.macho --native $(python3 -c "import json;print(json.load(open('kernel.json'))['native'])") --record kernel.json --source /home/user/gpu/apple/kernelcache --output kernel.gpu.macho
mv kernel.gpu.macho kernel.macho
/home/user/gfinish.sh payload
