# 3D graphics for the iPadOS guest

The iPad's kernel has no driver for a virtual GPU, but Apple's cloudOS (the Private Cloud Compute VM, published for
research) runs the same system with one: AppleParavirtGPUIOGPUFamily, the device Henge already gives macOS. This folder
puts that driver into the iPadOS 27.0.1 (24A446) guest. Apple's files are downloaded from Apple by `fetch.py` and never
stored here or in a release.

| Piece | What it does |
|---|---|
| `fetch.py DIR` | downloads cloudOS 27.2's kernelcache and Metal driver from Apple, checks their digests |
| `kexts.py` | joins AppleParavirtIOSurface and AppleParavirtGPUIOGPUFamily to the kernel collection, after `fileset-add-kexts.py`; `kext-links.json` says where each of their 441 + 288 imports goes |
| `HengeParavirtNub.cpp/.json` | the AppleARMIODevice those two drivers start on, with the VM's interrupts |
| `DarwinBoot.patch` | makes `/arm-io/gfx` and `/arm-io/iosurface-mapper` from the VM's device tree |
| `UniXNU-droidvm.patch` | the firmware framebuffer's display stands back when the VM has a GPU |
| `plugin/` | the Metal shader compiler plugin, which Apple ships only inside cloudOS's shared cache; built here with any clang and ld64.lld |
| `addon.py` | packs the Metal driver and the plugin for `unixnu build payload --gpu-addon`, and their CDHashes for the trust cache |

The host half is `host/droidvm.c` (the windows at 0x30200000, two doorbells) and `android/pvg_reims.c`; the GPU itself is
reims-vgpu in the app (`android/gpu/REIMS.md`), as for macOS. `--gpu reims` turns it on; without it nothing changes.

## Order

1. `HengeParavirtNub.cpp` to UniXNU-droidvm's `package/`, `HengeParavirtNub.json` to its `ipados27/kexts/`; both patches.
   In `ipados27/board.toml`: `sheng-gpu-addon=1` (it shows the packed files in /System/Library/Extensions).
2. Build the kernel and its kexts (`../README.md`), then
   `kexts.py --scripts … --tree … --fileset kernel.macho --native … --record kernel.json --source DIR/kernelcache --output …`.
3. `plugin/build.py PLUGIN.dylib`, `addon.py --bundle DIR/AppleParavirtGPUMetalIOGPUFamily.bundle --plugin PLUGIN.dylib …`.
4. `build-droidvm-trust.py --owner TRUST.json`, then the payload with `--gpu-addon ADDON.bin`.

## State

Checked so far: every import resolves and every relocated pointer lands on what it named (kexts.py on 24A446's own
collection). Not booted yet.
