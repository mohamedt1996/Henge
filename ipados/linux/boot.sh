#!/bin/bash
# boot.sh SECONDS: start the rig on the current boot disk (a fresh Data store with FRESH=1) and show the console
cd /home/user/rig; [ -S mon.sock ] && python3 mon.py quit >/dev/null 2>&1; sleep 1; rm -f mon.sock; mv -f serial.log serial.prev 2>/dev/null
[ -n "$FRESH" ] && { rm -f store.img; truncate -s 16G store.img; printf 'DroidVMDataStore\1\0\0\0' | dd of=store.img conv=notrunc 2>/dev/null; }
setsid nohup ./run.sh /home/user/droid-vm/unixnu/out/droidvm/ipados-27.0.1-24A446/droidvm_ipados27/payload/droidvm-disk.img > qemu.log 2>&1 &
( cd /home/user; python3 rig/patch.py > /tmp/patch.log 2>&1 ) &
sleep $1; tr -d '\0' < serial.log | strings | grep -v '^\[0' | grep -n '' | tail -${2:-60} | cut -c1-230
