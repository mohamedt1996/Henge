#!/bin/bash
# run.sh DISK [extra qemu args]: the iPadOS machine on QEMU's software CPU; console in serial.log, monitor on mon.sock
cd /home/user/rig; D=$1; shift
I=/home/user/droid-vm/unixnu/out/droidvm/ipados-27.0.1-24A446/droidvm_ipados27/tree/build/droidvm-root-images
b() { echo -drive if=none,id=$1,file=$2,format=raw,$3 -device virtio-blk-device,drive=$1,bus=virtio-mmio-bus.$4; }
export HENGE_PVG=/dev/shm/guest.ram HV_GPU_REIMS=/home/user/rig/gpu.reims HV_REIMS_MODE=${MODE:-2048x2732}
exec /home/user/qrig/qemu8/build/qemu-system-aarch64 -M virt,gic-version=3 -cpu max,pauth-impdef=on,sve=off,sme=off,lpa2=off,cntfrq=19200000 -accel tcg,thread=multi,tb-size=1024 \
 -machine memory-backend=ram -object memory-backend-file,id=ram,size=6144M,mem-path=/dev/shm/guest.ram,share=on -smp 4 -m 6144 -global virtio-mmio.force-legacy=false -nodefaults -display none \
 -kernel stub.bin -device loader,file=rig.dtb,addr=0x80200000,force-raw=on -device loader,file=edk2-gunyah.fd,addr=0x80600000,force-raw=on \
 $(b os $I/os.img readonly=on 0) $(b sys $I/systemos.img readonly=on 1) $(b data store.img cache=unsafe 2) $(b esp $D readonly=on 3) \
 -device virtio-gpu-device,bus=virtio-mmio-bus.4,xres=2048,yres=2732 -device virtio-multitouch-device,bus=virtio-mmio-bus.5 -device virtio-keyboard-device,bus=virtio-mmio-bus.6 \
 -serial file:serial.log -monitor unix:mon.sock,server,nowait -qmp unix:qmp.sock,server,nowait "$@"
