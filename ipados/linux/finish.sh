#!/bin/bash
# finish.sh: after the kernel: pairings, collection, kexts, payload, boot disk (the upstream driver's steps, on Linux)
set -e
U=/home/user/droid-vm/unixnu; B=/home/user/droid-vm/unixnu-droidvm/ipados27; W=$U/out/droidvm/ipados-27.0.1-24A446/droidvm_ipados27; T=$W/tree
export PATH=/opt/unixnu-linux/bin:/home/user/lz/bin:$PATH PYTHONHASHSEED=0 PYTHONDONTWRITEBYTECODE=1
if [ "$1" != payload ]; then
[ -f $W/kernel/kernel.map.json ] || /home/user/kbuild.sh prelink
cp /home/user/map.before-mac.json $W/kernel/kernel.map.json; python3 /home/user/macmerge.py $W/kernel/kernel.map.json /tmp/nat.nm > /home/user/logs/macmerge.log
cd $T; python3 scripts/apply-fileset-reviewed.py --tree $T --map $W/kernel/kernel.map.json --reviewed $B/fileset-reviewed.json
/home/user/kbuild.sh prelink
python3 scripts/link-droidvm-gpu-sources.py
eval "$(cat /home/user/kenv.sh)"
python3 scripts/build-droidvm-kexts.py --tree $T --target ios
S=(); for p in $B/fileset-sites/fileset-*-symbols.json; do S+=(--sites $p); done
N=$(python3 -c "import json;print(json.load(open('$W/kernel/kernel.json'))['native'])")
rm -f $W/kernel/kernel.kexts.macho
python3 scripts/fileset-add-kexts.py --tree $T --fileset $W/kernel/kernel.macho --native $N --manifest $T/build/droidvm-kexts/manifest.json --output $W/kernel/kernel.kexts.macho --report $W/kernel/kexts.json "${S[@]}"
mv $W/kernel/kernel.kexts.macho $W/kernel/kernel.macho
fi
cd $U; [ -e $T/drivers/DarwinBoot ] || ln -s $U/drivers/DarwinBoot $T/drivers/DarwinBoot
python3 /home/user/fixsub.py $W/kernel/kernel.macho
/home/user/kbuild.sh payload --unique-chip-id $(cat /home/user/chipid) --data-ramdisk $T/build/droidvm-data-24A446/data-12g.dbr --trust-cache $T/build/droidvm-trust-24A446/original.bundle
bash $B/../scripts/make-droidvm-disk.sh $W/payload/payload.img $W/package/Build/Out/AARCH64-DEBUG $W/payload/droidvm-disk.img
echo DISKDONE; ls -la $W/payload
