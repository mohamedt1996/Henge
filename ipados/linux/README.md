# Building the iPadOS boot disk on Linux, and trying it without a tablet

What made iPadOS 27.0.1 (24A446) build on Linux and reach launchd in QEMU (2026-12-30). These are working scripts with
fixed paths: the workspace is `/home/user`, with UniXNU (`droid-vm/unixnu`, a34ad39) and UniXNU-droidvm
(`droid-vm/unixnu-droidvm`, 4b0e85e) in it. Nothing here comes from Apple's files; everything that does is downloaded
from Apple by the build and stays in the workspace.

## Order

1. Apply `UniXNU-*.patch`, `VerifiedRoot.patch`, `UniXNU-droidvm-*.patch`, and run upstream's `scripts/linux/setup-toolchain.py`.
2. Replace the toolchain's `clang` with `clang-wrapper.sh`, and its `iig` with `iig-wrapper.sh` (keep the original as `iig.real`).
   - Apple's kexts sign block descriptors. The kernel must be built with `-fptrauth-block-descriptor-pointers` too.
   - Upstream clang has no `__builtin_load_member_function_pointer`, and iig's fallback leaves the wrong signature on
     every `_Impl` pointer. The wrapper resigns it.
3. `kbuild.sh kernel`, then `unixnu ipsw fetch --os macos-27.0.1-26A434 KernelCache`.
4. `kextvote.py` once, then `full.sh`: pairing, kexts, payload, boot disk.

## Naming Apple's kernel functions

UniXNU pairs the iPad kernel's stripped functions with this kernel's by shape. Built with upstream clang, 761 functions the
kexts call stayed unnamed, and calling one panics. The macOS kernelcache for virtual machines is the same XNU version from
the same compiler and keeps its symbols, so it names them:

- `macalign.py` aligns both kernels' functions in link order, checked by the calls between them.
- `kextvote.py` compares what the same kext function calls in both caches, and their import tables.
- `vslot.py` names C++ methods by their vtable slot.
- `macmerge.py` merges those names and `hand.json` (54 found by the above or by import-table order) into `kernel.map.json`.

5 functions stay stubbed: four AppleImage4 v2 calls and one `IOService::CallPlatformFunction` overload.
`left.py` lists what is still stubbed, with candidates.

## The QEMU rig

`boot.sh SECONDS` (`FRESH=1` for a new Data store) boots the disk on QEMU's software CPU with Henge's device layout and
prints the console. `rig/samp.sh N` shows what the CPUs are doing, `gr.py` reads kernel memory, `dis.py` disassembles.
The firmware is edk2-gunyah with its serial console on the PL011 (`rig/edk2-rig-serial.patch`).
A boot spends minutes in `cs_native4k_prepare`, which hashes the whole dyld shared cache.

It does not test Gunyah, Henge's own device code, or speed.
