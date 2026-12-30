# 3D graphics for the iPadOS guest

The iPad's kernel has no driver for a virtual GPU, but Apple's cloudOS (the Private Cloud Compute VM, published for
research) runs the same system with one: AppleParavirtGPUIOGPUFamily, the device Henge already gives macOS. This folder
puts that driver into the iPadOS 27.0.1 (24A446) guest. Apple's files are downloaded from Apple by `fetch.py` and never
stored here or in a release.

| Piece | What it does |
|---|---|
| `fetch.py DIR` | downloads cloudOS 27.2's kernelcache and Metal driver from Apple, checks their digests |
| `kexts.py` | joins AppleParavirtIOSurface and AppleParavirtGPUIOGPUFamily to the kernel collection, after `fileset-add-kexts.py`; `kext-links.json` says where each of their imports goes, and which instructions change |
| `HengeParavirtNub.cpp/.json` | the AppleARMIODevice those two drivers start on, with the VM's interrupts |
| `DarwinBoot.patch` | makes `/arm-io/gfx` and `/arm-io/iosurface-mapper` from the VM's device tree |
| `UniXNU-droidvm.patch` | the firmware framebuffer's display stands back when the VM has a GPU |
| `plugin/` | the Metal shader compiler plugin, which Apple ships only inside cloudOS's shared cache; built here with any clang and ld64.lld |
| `wallpaper.py` | iPadOS's still wallpaper 7570 with PNG images: its own are HEIC, and the VM has no HEVC decoder. The default wallpaper is another, a scene drawn with Metal |
| `addon.py` | packs the Metal driver and the plugin for `unixnu build payload --gpu-addon`, and their CDHashes for the trust cache |

The host half is `host/droidvm.c` (the windows at 0x30200000, two doorbells) and `android/pvg_reims.c`; the GPU itself is
reims-vgpu in the app (`android/gpu/REIMS.md`), as for macOS. `--gpu reims` turns it on; without it nothing changes.

## Order

1. `HengeParavirtNub.cpp` to UniXNU-droidvm's `package/`, `HengeParavirtNub.json` to its `ipados27/kexts/`; both patches.
   In `ipados27/board.toml`: `sheng-gpu-addon=1` (it shows the packed files in /System/Library/Extensions).
2. Build the kernel and its kexts (`../README.md`), then
   `kexts.py --scripts … --tree … --fileset kernel.macho --native … --record kernel.json --source DIR/kernelcache --output …`.
3. `plugin/build.py PLUGIN.dylib`, `7z x -oROOT os.img 'Library/Wallpaper/*'`, `wallpaper.py ROOT WALLPAPER`,
   `addon.py --bundle DIR/AppleParavirtGPUMetalIOGPUFamily.bundle --plugin PLUGIN.dylib --wallpaper WALLPAPER …`.
4. `build-droidvm-trust.py --owner TRUST.json`, then the payload with `--gpu-addon ADDON.bin`.

## What changes in Apple's driver

- **Imports**: each call and data reference goes to the iPad collection's own function or symbol.
- **Fields** (68 instructions): two base classes are 8 bytes smaller on the iPad (IOGPU, IOMobileFramebufferLegacy),
  so inline accesses to their later fields move by -8.
- **Pages** (22 instructions): UniXNU's kernel has 4 KiB pages where cloudOS has 16. The driver tells the GPU about memory
  by page number, so here the numbers count 4 KiB. A table still has 4096 entries and now covers a quarter of the memory,
  so a task's tables have three levels, not two. Buffers named by a single page number are allocated in one piece.
  The host reads the same layout: `leaf_shift` in `android/gpu/reims_link.h`, set for this machine only
  (`android/gpu/reims/reims_leaf_page.py`).

## State

In the emulator (QEMU, `../rig/`, software Vulkan) iPadOS draws all of its screen through the driver: the lock screen with its 3D
wallpaper (a Metal scene), the wallpaper gallery, unlocking and the Home Screen. Mesa's lavapipe 26.2.4 crashes on push descriptors
there (`handle_push_descriptor_set` copies the previous set over the new layout's immutable samplers); the emulator's engine was
built without them. Not run on a tablet yet.
