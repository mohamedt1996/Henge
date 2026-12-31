# iPadOS machine (experimental)

Henge for Android can run a second system beside the Mac: DroidVM's iPadOS 27 board
(UniXNU-droidvm, `ipados27`, arm64e) on the tablet's Gunyah hypervisor. One system runs at a time.

## Where its files come from

Henge hosts no Apple files. Macs tab > iPadOS > Install iPadOS gets what it can by itself, into the app's own
`files/ipados/`:

| File | Where it comes from |
|---|---|
| `edk2-gunyah.fd` | the UEFI firmware, built in CI from [Droid-VM/edk2-gunyah](https://github.com/Droid-VM/edk2-gunyah) at 90c4d52 (BSD-2-Clause-Patent, licence beside it in the APK's assets) and copied from the APK |
| `os.img`, `systemos.img` | fetched on the tablet from Apple's iPadOS 27.0.1 (24A446) restore image on updates.cdn-apple.com, as below |
| `droidvm-disk.img` | **picked by the user**: UniXNU's boot disk (UniXNU.efi, DarwinBoot.efi, the kernel collection with Apple's kexts, the device tree, the trust bundle, a Data seed). It is made from Apple's files for one tablet (`--unique-chip-id`), so it can't be downloaded or shipped |
| `data-store.img` | the Data store; Henge makes it on first run (sparse, 16 GB, DroidVM's label) |

`hengevm-android --machine ipados --install-ipados DIR` (android/ipados_fetch.c), as the app, no root:

1. the restore image's zip directory is read with ranged requests (EOCD, zip64), which gives each member's bytes;
2. the member (`043-68950-668.dmg.aea` for os.img, `043-69086-713.dmg.aea` for systemos.img) is downloaded over
   8 connections, resumable (`.part` and `.part.map`);
3. its key is fetched the way Apple's own tools do: the archive's auth data names a key URL, which must be on
   `https://wkms-public.apple.com/`; that P-256 key opens (HPKE, RFC 9180) the wrapped key in the archive;
4. the archive is decrypted (AEA profile 1: HKDF-SHA256 key tree, AES-256-CTR, HMAC-SHA256 on every header and
   segment, LZFSE), checked against the expected SHA-256, and deleted. os.img first: about 18 GB free at the peak,
   16 GB when done.

The Data seed, the first piece of `droidvm-disk.img` that Henge makes itself, comes from os.img on the tablet:
`hengevm-android --machine ipados --build-ipados-data DIR --data-uuid UUID [--seed-gb 2]` (android/ipados_data.c)
writes `DIR/data-seed.dbr` and `DIR/seed.json`, what the board's build-droidvm-data-seed.py makes on a Mac:

1. os.img's APFS volume is read and its `/private/var` taken, without `staged_system_apps`, compressed files expanded
   (decmpfs types 1/3/4/7/8/9/11/12), owners, modes and times kept;
2. the runtime folders are added, Setup is marked done for 24A446 (seed-data-skip-setup.py's preferences), the
   board's preferences are set (seed-data-prefs.py), and SystemConfiguration gets an Ethernet service on en0, DHCP;
3. a 2 GB APFS container is written in one pass: one case-sensitive volume, OwnerData, with the given UUID, which
   must be the kernel's `CONFIG_XNU_OWNER_DATA_VOLUME_UUID` (the kernel mounts Data by it), and with APFS expanded
   records (incompatible feature 0x200, `newfs_apfs -x`), as the board's seed has. In iPadOS 27's APFS, `apfs_newfs`
   only sets that flag for a new volume; the records it allows (key type 15) are written later by APFS itself;
4. it is packed as DarwinBoot's DBRDISK1 (its nonzero pages only; about 1 MB).

Checked against os.img 24A446 with apfsprogs' apfsck (no problems with -cuw; it does not know feature 0x200, so the
check ran with that bit added to its mask), an independent reader (all 229 entries of `/private/var` match in
contents, owners, modes, flags and times) and DarwinBoot's packed_ramdisk.py. `--no-expanded-records` leaves the
feature out. Not yet: the Metal plugin the board adds with `--plugin`.

In the app, the iPadOS card has **Build the Data seed** once os.img is there: it asks for the kernel's Data volume
UUID (kept for next time), runs the engine as the app (no root, under a second), and shows what was built from
`seed.json`. **Save a copy of the Data seed…** writes `data-seed.dbr` wherever the user picks, for their own
`droidvm-disk.img` build (UniXNU's payload.py, `--packed-data-ramdisk`). It stays on the tablet otherwise; Henge
never uploads or ships it.

Files can still be picked by hand (any picked `.fd` is saved as the firmware; other files by their exact names).

## How it runs

`hengevm-android --machine ipados --ipados-dir DIR [--ram MB] [--cpus N] [--data-gb N]`, as root
(`host/droidvm.c`, `host/droidvm_shim.S`). Henge lays the VM out as DroidVM's crosvm does for a
pseudo-unprotected VM, so the payload boots unchanged:

- `0x80000000`, 4 MB, lent: the boot shim, the device tree at +2 MB.
- `0x80600000`: the RAM window. The firmware is written at its base; the window is shared after
  `GH_VM_START` through `/dev/gunyah_share`, the shim accepts each piece, points `/memory` at the
  window, and jumps to the firmware.
- The window is henge-reserve's memory (Settings > Gunyah memory), as the Mac's RAM is: Gunyah takes 2 MB pages, and an Android
  that has run a while gave 88 of 4090 MB in them. Sharing 4 KB pages stops the tablet (at about 56 MB of them), so a
  machine without enough 2 MB pages is refused before it starts. With less reserved than asked, iPadOS gets what is there.
- At most 4094 MB: `size-max` in the tree is one 32-bit cell, as in the Mac's VM.
- The tree has no `/reserved-memory`. The resource manager looks for memory it was given at each address named there and
  refuses the start without it (its source, `patch_resmem_nodes`); the tree named DroidVM's hand-over page at 0x80400000, which
  this VM never has. 0.3.143 and 0.3.144 ended there on the tablet: "RM rejected message 56000004. Error: 2", "No such device".
- 0.3.145 on the tablet: the VM started and the firmware printed its first line, then nothing: its virtio-gpu driver leaves
  the queue's size unsaid (0), which must mean the largest, as in crosvm and QEMU. Found by putting this file's devices, tree
  and the APK's firmware behind QEMU's memory map (`ipados/linux/rig/appvm/`), which stops at the same line; fixed, the
  same machine starts iPadOS's kernel and launchd. The other run of that log stopped in the shim (piece 11, error 6): Gunyah
  reads a request written with the MMU off through a stale cache line; see `accept` in `host/droidvm_shim.S`.
- Devices answered from MMIO exits: four 16550 COM ports and a PL011 (console, to the log), a PL031
  clock, ten virtio-mmio windows (SPI 7..16). Slots 0-3: `os.img`, `systemos.img`, the Data store
  (the first writable disk, which DarwinBoot names the Data store), the payload disk. Slot 4: the screen (virtio-gpu, 2D
  commands only, 2048x2732 unless `--screen WxH`). Slots 5 and 6: a touch screen and a keyboard (virtio-input).
- The screen is served on 127.0.0.1:5900 as the Mac's is (android/vnc.c), so the app's own screen shows it and sends its
  fingers. `tests/test_droidvm.c` drives these devices through their registers as the board's drivers do.
- Window 7 is the network: virtio-net on the NAT the Mac uses (`host/net_slirp.c`, 10.0.2.0/24, DHCP and DNS at 10.0.2.3), so
  iPadOS shares the tablet's connection. The boot disk's own driver brings it up as en0.
- DarwinBoot `--dynamic` builds the Apple device tree from these at boot.

Stop sends SIGTERM; the engine flushes the Data disk and ends the VM.

## Phases

1. Boot shim, VM, disks, serial console: written; no boot on a tablet recorded yet.
2. **Now:** screen (virtio-gpu 2D) and touch (virtio-input): written and tested without a VM; not yet seen on a tablet.
   There is no 3D, so the payload must be built to draw on the CPU.
3. Network: written and tested without a VM; not yet used on a tablet. Not yet: sound, the GPU's native context (DroidVM's drm2kgsl pool).

## Environment switches

- `HV_GUNYAH_MAX_SMALL_MB` (48): the most RAM in 4 KB pages that is still shared, as for the Mac.

Without a GPU, backboardd draws with CoreAnimation's software renderer, and its asynchronous layers fail an assertion there
(`push_surface: found != slist->end ()`): opening Files ended backboardd and SpringBoard with it. The boot disk's kernel starts
backboardd with `CA_DISABLE_ASYNCHRONOUS=1` (`droidvm-ca-async-off.patch`); the boot argument `droidvm-ca-async=1` leaves them on.

The system disks' driver took a disk offline for good when one read passed 1 second; a 6 second stall in the rig ended launchd.
`0007-patient-reads.patch` lets a read wait 60 seconds (`ipados/linux/rig/stall.sh` holds the reads to test it).

Another change is the boot argument `validation_disables=0x10` in `board.toml`: the kernel refuses stackshots. iPadOS's crash
reporter takes one when a watchdog ends a program, and during one other CPUs could still run kernel code, which panicked the guest
(`Assertion failed: not_in_kdp`). Crash reports then lack the stackshot. Why the CPUs are not held is not known.

`locationd`, the location service, is off (`droidvm-disable-jobs` in `package/DroidVMBootArgs27.c`). In the emulator its own queues
deadlock soon after it starts, and again after a restart, and an app that asks for its location permission (Weather, Maps) then waits
forever with an empty window. With the service off the app is told at once, and Maps draws. Why it deadlocks is not known. To turn it
on again, pass the list without `locationd` as a boot argument.
