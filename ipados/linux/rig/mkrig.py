#!/usr/bin/env python3
"""The iPadOS machine under QEMU's software CPU: Henge's device tree (host/droidvm.c build_dtb) with QEMU virt's addresses,
and a stub that enters the firmware as Henge's shim does. usage: mkrig.py NCPU RAM_MB"""
import subprocess, sys
# mkrig.py CPUS MIB gpu: with Apple's virtual GPU (gpu/henge_pvg.c)
GPU='''gfx@b000000 { compatible="paravirtualizedgraphics,gpu"; reg=<0 0xb000000 0 0x10000>; interrupts=<0 200 1>; };
iosurface-mapper@b010000 { compatible="paravirtualizedgraphics,iosurface"; reg=<0 0xb010000 0 0x10000>; interrupts=<0 201 1>; };
''' if 'gpu' in __import__('sys').argv[3:] else ''
n, ram = int(sys.argv[1]), int(sys.argv[2])
base, size = 0x80600000, ram << 20
cells = lambda v: f'{v >> 32:#x} {v & 0xffffffff:#x}'
cpus = ''.join(f'cpu@{i} {{ device_type="cpu"; compatible="arm,armv8"; enable-method="psci"; reg=<{i}>; }};\n' for i in range(n))
wins = ''.join(f'virtio_mmio@{0xa000000 + 0x200*i:x} {{ compatible="virtio,mmio"; reg=<0 {0xa000000 + 0x200*i:#x} 0 0x200>; interrupts=<0 {16+i} 4>; dma-coherent; }};\n' for i in range(10))
open('rig.dts', 'w').write(f'''/dts-v1/;
/ {{ interrupt-parent=<&gic>; compatible="linux,dummy-virt"; #address-cells=<2>; #size-cells=<2>;
chosen {{ bootargs="panic=-1 console=ttyAMA0"; stdout-path="/pl011@9000000"; droidvm,smbios-processor-version="Qualcomm Snapdragon"; kaslr-seed=<0x12345678 0x9abcdef0>; rng-seed=<1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16>; }};
config {{ kernel-address=<{base:#x}>; kernel-size=<0x400000>; }};
memory {{ device_type="memory"; reg=<{cells(base)} {cells(size)}>; }};
reserved-memory {{ #address-cells=<2>; #size-cells=<2>; ranges; shim_handoff@80400000 {{ compatible="droidvm,shim-handoff"; reg=<0 0x80400000 0 0x200000>; no-map; }}; }};
cpus {{ #address-cells=<1>; #size-cells=<0>; {cpus} }};
gic: intc {{ compatible="arm,gic-v3"; #interrupt-cells=<3>; interrupt-controller; reg=<0 0x8000000 0 0x10000 0 0x80a0000 0 {0x20000*n:#x}>; #address-cells=<2>; #size-cells=<2>; }};
timer {{ compatible="arm,armv8-timer"; interrupts=<1 13 0xf08 1 14 0xf08 1 11 0xf08 1 10 0xf08>; always-on; }};
pl011@9000000 {{ compatible="arm,pl011","arm,sbsa-uart"; reg=<0 0x9000000 0 0x1000>; interrupts=<0 1 4>; current-speed=<115200>; }};
{wins}
{GPU}psci {{ compatible="arm,psci-0.2"; method="hvc"; }};
pclk: pclk {{ #clock-cells=<0>; compatible="fixed-clock"; clock-frequency=<24000000>; }};
rtc@9010000 {{ compatible="arm,pl031","arm,primecell"; arm,primecell-periphid=<0x41030>; reg=<0 0x9010000 0 0x1000>; interrupts=<0 2 4>; clocks=<&pclk>; clock-names="apb_pclk"; }};
}};
''')
subprocess.run(['dtc', '-q', '-I', 'dts', '-O', 'dtb', '-o', 'rig.dtb', 'rig.dts'], check=True)
open('stub.S', 'w').write('movz x0,#0x8020,lsl #16\nmov x1,xzr\nmov x2,xzr\nmov x3,xzr\nmovz x5,#0x8060,lsl #16\nbr x5\n')
subprocess.run('aarch64-linux-gnu-gcc -c stub.S -o stub.o && aarch64-linux-gnu-objcopy -O binary stub.o stub.bin', shell=True, check=True)
