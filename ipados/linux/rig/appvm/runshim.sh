#!/bin/bash
# run.sh RAM_MB [args]: the app's machine in the emulator; its log in dv.log
cd /home/user/qrig; export DV_DIR=/home/user/qrig/dir DV_MB=$1; shift; rm -f mon.sock
exec q8/build/qemu-system-aarch64 -M virt,virtualization=on,gic-version=3,its=off -cpu ${CPU:-max,pauth-impdef=on,sve=off,sme=off,lpa2=off} -accel tcg,thread=multi,tb-size=1024 -smp ${SMP:-4} -m 6144 \
 -nodefaults -display none -kernel /home/user/qrig/el2.bin -monitor unix:mon.sock,server,nowait -s "$@"
