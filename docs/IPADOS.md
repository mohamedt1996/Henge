# iPadOS machine (experimental)

Henge for Android can run a second system beside the Mac: DroidVM's iPadOS 27 board
(UniXNU-droidvm, `ipados27`, arm64e) on the tablet's Gunyah hypervisor. One system runs at a time.

## What the user supplies

Henge ships no Apple files. The user builds DroidVM's iPadOS board themselves and picks its files in
the app (Macs tab > iPadOS > Install iPadOS). They are copied to the app's own `files/ipados/`:

| File | What it is |
|---|---|
| `edk2-gunyah.fd` | the UEFI firmware (any picked `.fd` is saved under this name) |
| `droidvm-disk.img` | the FAT payload disk: UniXNU.efi, DarwinBoot.efi, the kernel |
| `os.img`, `systemos.img` | the read-only system disks |
| `data-store.img` | the Data store; Henge makes it on first run (sparse, 16 GB, DroidVM's label) |

## How it runs

`hengevm-android --machine ipados --ipados-dir DIR [--ram MB] [--cpus N] [--data-gb N]`, as root
(`host/droidvm.c`, `host/droidvm_shim.S`). Henge lays the VM out as DroidVM's crosvm does for a
pseudo-unprotected VM, so the payload boots unchanged:

- `0x80000000`, 4 MB, lent: the boot shim, the device tree at +2 MB.
- `0x80600000`: the RAM window. The firmware is written at its base; the window is shared after
  `GH_VM_START` through `/dev/gunyah_share`, the shim accepts each piece, points `/memory` at the
  window, and jumps to the firmware.
- Devices answered from MMIO exits: four 16550 COM ports and a PL011 (console, to the log), a PL031
  clock, ten virtio-mmio windows (SPI 7..16). Slots 0-3: `os.img`, `systemos.img`, the Data store
  (the first writable disk, which DarwinBoot names the Data store), the payload disk.
- DarwinBoot `--dynamic` builds the Apple device tree from these at boot.

Stop sends SIGTERM; the engine flushes the Data disk and ends the VM.

## Phases

1. **Now:** boot shim, VM, disks, serial console. The boot shows in the log; no screen yet.
2. Display (virtio-gpu, the firmware's GOP and DarwinBoot's framebuffer), touch (virtio-input).
3. Network, sound, the GPU's native context (DroidVM's drm2kgsl pool).

## Environment switches

- `HV_DROIDVM_SIZE_ONE_CELL=1`: `size-max` in one cell (as the Mac's VM) if the resource manager
  refuses DroidVM's two-cell form.
