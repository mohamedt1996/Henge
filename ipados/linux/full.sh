#!/bin/bash
# full.sh: after a kernel rebuild: fresh pairing + macOS names + finish (boot disk)
set -e
K=/home/user/droid-vm/unixnu; W=$K/out/droidvm/ipados-27.0.1-24A446/droidvm_ipados27; N=$W/tree/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/mach.development.bcm2837.unstripped.noctf
cp $W/kernel/kernel.map.json /home/user/map.before-mac.json
llvm-nm --defined-only $N > /tmp/nat.nm
python3 /home/user/macalign.py $K/kits/XnuPrelink $K/out/ipsw/24A446/kernelcache.decompressed $K/out/ipsw/26A434/kernelcache.decompressed $N /home/user/map.before-mac.json /home/user/macnames.json > /home/user/logs/macalign.log
/home/user/finish.sh
