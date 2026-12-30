#!/bin/bash
# gfinish.sh: finish.sh with the GPU: Apple's two kexts into the collection, the Metal driver in the payload's addon, its CDHashes trusted
set -e
U=/home/user/droid-vm/unixnu; B=/home/user/droid-vm/unixnu-droidvm/ipados27; W=$U/out/droidvm/ipados-27.0.1-24A446/droidvm_ipados27; T=$W/tree
G=/home/user/Henge/ipados/linux/gpu; A=/home/user/gpu/apple; I=$U/out/ipsw/24A446; D=$T/build/droidvm-data-24A446
export PATH=/opt/unixnu-linux/bin:/home/user/lz/bin:$PATH PYTHONHASHSEED=0 PYTHONDONTWRITEBYTECODE=1
if [ "$1" != payload ]; then
sed -i 's/^\/home\/user\/kbuild.sh payload.*/exit 0/;s/^bash .*make-droidvm-disk.*//' /home/user/finish.sh
/home/user/full.sh
cd $W/kernel; rm -f kernel.gpu.macho
python3 $G/kexts.py --scripts $B/scripts --tree $T --fileset kernel.macho --native $(python3 -c "import json;print(json.load(open('kernel.json'))['native'])") --record kernel.json --source $A/kernelcache --output kernel.gpu.macho
mv kernel.gpu.macho kernel.macho
fi
python3 $G/plugin/build.py /home/user/gpu/plugin.dylib
python3 $G/addon.py --bundle $A/AppleParavirtGPUMetalIOGPUFamily.bundle --plugin /home/user/gpu/plugin.dylib --wallpaper /home/user/gpu/wp --output /home/user/gpu/addon.bin --trust /home/user/gpu/trust.json
python3 $B/scripts/build-droidvm-trust.py --tree $T --ipsw $I --owner /home/user/gpu/trust.json --name gpu
mkdir -p $D; [ -s $D/data-12g.dbr ] || /home/user/qrig/idata $T/build/droidvm-root-images/os.img $D/data-12g.dbr 24A446 $(grep -oP 'DATA_VOLUME_UUID="\K[^"]+' $W/.config) 12
/home/user/kbuild.sh payload --unique-chip-id $(cat /home/user/chipid) --data-ramdisk $D/data-12g.dbr --trust-cache $T/build/droidvm-trust-24A446/gpu.bundle --gpu-addon /home/user/gpu/addon.bin
bash $B/../scripts/make-droidvm-disk.sh $W/payload/payload.img $W/package/Build/Out/AARCH64-DEBUG $W/payload/droidvm-disk.img
echo DISKDONE
