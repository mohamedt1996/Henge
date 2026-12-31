# The app's own machine in the emulator

`host/droidvm.c` (its devices, disks and device tree) and the APK's `edk2-gunyah.fd` behind QEMU 8.2's memory map: everything
the tablet runs but Gunyah and the 3D GPU. The other rig uses QEMU's devices, so it cannot see a fault in Henge's.

- `mk.sh` builds `droidvm.c` as an object (`dv.o`); `henge_dv.c` goes in QEMU's `hw/misc/` (its meson.build:
  `system_ss.add(files('henge_dv.c'), declare_dependency(link_args: ['dv.o', '-lfdt']))`).
- In `hw/arm/virt.c`: the GIC at 0x3fff0000, its redistributors at 0x3ff70000 (0x80000), the PCIe windows moved off them, and
  after `create_rtc` a call of `henge_dv_create` with the RAM at 0x80000000, `DV_MB`, the CPU count and SPIs 0 to 31.
- `run.sh RAM_MB`: `DV_DIR` holds the app's iPadOS files. `runshim.sh`: the boot shim too, with `el2.S` answering as the
  resource manager does (the second request refused once). The screen is written to `f.raw` every 10 s.
- `bt.py`: which firmware driver CPU 0 is in.
- `patch.py` (started beside `run.sh`, with the other rig's symbol scripts): without it launchd hangs on QEMU's CPU, a fault of
  the emulator's alone. `shot.py`: `f.raw` as a picture. 188ba43 reached the Apple logo here (4 CPUs, 3 GB, about 6 minutes).
