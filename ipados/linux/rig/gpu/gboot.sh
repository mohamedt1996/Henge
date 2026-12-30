#!/bin/bash
# gboot.sh SECONDS: boot.sh with the app's GPU beside it (app.log, frame.ppm)
mkdir -p /home/user/rig/app /home/user/rig/app; [ -s /home/user/rig/app.pid ] && kill "$(cat /home/user/rig/app.pid)" 2>/dev/null; rm -f /home/user/rig/gpu.reims
cd /home/user/rig; [ -S mon.sock ] && python3 mon.py quit >/dev/null 2>&1; sleep 1
VK_ICD_FILENAMES=/opt/lavapipe/lvp_icd.json HOME=/home/user/rig/app setsid nohup /home/user/qrig/app /home/user/rig/gpu.reims /home/user/rig/app > app.log 2>&1 & echo $! > app.pid
exec /home/user/boot.sh "$@"
