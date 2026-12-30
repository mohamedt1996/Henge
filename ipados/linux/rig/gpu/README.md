# The emulator rig with the 3D GPU

QEMU 8.2.2 (10.0.2 stops on an assertion in its Arm translator) with Henge's own GPU code in it, and the app's half as a
second program that writes each second's newest frame to `frame.ppm`. Software Vulkan (lavapipe) stands in for the
tablet's GPU, so this checks what is drawn, not how fast. The scripts hold the paths of the machine they were written on.

1. `qemu.patch` and `henge_pvg.c` (hw/misc; the patch's last line is `include/hw/misc/henge_pvg.h`) on QEMU 8.2.2.
   `pvg_stub.c` compiles `android/pvg_reims.c` for it into `pvg_reims.o`.
2. reims-vgpu as `android/gpu/reims/build.sh` ports it, then `hostwin.py` (an x86-64 host, no window), then `relib.sh`,
   which also builds the app's half from `app.c`.
3. `../mkrig.py 4 5112 gpu` for the device tree; `gjoin.sh` joins the kexts and makes the disk; `gboot.sh SECONDS` boots.

A first boot shows nothing for 30 to 40 minutes: SpringBoard waits for iPadOS to register its apps. Keep the Data store,
and do not reboot before that ends, or it starts again. A stackshot (`../us.py`, `../ex.py shot`) can panic the guest.
