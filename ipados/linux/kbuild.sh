#!/bin/bash
# kbuild.sh STEP...: one unixnu build step with the build's environment
cd /home/user/droid-vm/unixnu; export PATH=/home/user/lz/bin:$PATH PYTHONHASHSEED=0 PYTHONDONTWRITEBYTECODE=1
exec ./unixnu build -D ../unixnu-droidvm/ipados27 --os ipados-27.0.1-24A446 -j4 "$@"
