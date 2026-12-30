#!/bin/bash
# shotw.sh N SECS: watch the guest screen; stop when the picture changes
cd /home/user; h=$(md5sum <rig/s.ppm)
for i in $(seq $1); do sleep $2; python3 rig/mon.py 'screendump /home/user/rig/s.ppm' >/dev/null; sleep 1
 n=$(md5sum <rig/s.ppm); echo "$(date +%T) procs $(python3 ex.py ps|wc -l) $([ "$n" = "$h" ] && echo same || echo CHANGED)"; [ "$n" = "$h" ] || break; done
python3 -c "
from PIL import Image;i=Image.open('/home/user/rig/s.ppm');i.thumbnail((1100,1100));i.save('/home/user/rig/s.png')"
python3 ex.py ls /private/var/mobile/Library/Logs/CrashReporter
