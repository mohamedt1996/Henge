# iPadOS 27 guest: Linux build kit (work in progress)

This folder keeps the work that builds the **guest side** of iPadOS 27 for Henge on Linux, with no Mac. It does **not**
make Henge boot iPadOS yet: Henge still runs only the `vmapple` Mac machine. See "What Henge still needs" below.

Route: UniXNU's open-source XNU kernel with the DroidVM `ipados27` board (iPadOS 27.0.1, build 24A446, arm64e), the
board DroidVM runs as a Gunyah VM with virtio-gpu native context (host drm2kgsl, guest Turnip + metal2vulkan).

Nothing from Apple is in this folder. The IPSW, the kernelcache, the dyld cache and everything made from them (stub
libraries, generated headers) are produced on your own build machine from the restore image you download.

## Pinned inputs

| Input | Revision |
|---|---|
| Droid-VM/UniXNU (wip/hackintosh) | 8789b8d36e85a3fe543446b911ef338598319ebf |
| Droid-VM/UniXNU-droidvm | 283f251a9d14227f4e773e7b7396e81b1ee91df2 |
| Droid-VM/mesa (droidvm) | cecc0e96d7193c72356a31abb0cc589e4fc0415e + the 34 patches UniXNU pins |
| apple/metal-cpp | 8cdde68 ("metal-cpp for macOS27.0.1, iOS27.0.1"), Apache-2.0, for Metal enums |

## Layout

- `patches/UniXNU/linux-build.patch`: kernel driver builds arm64e for iOS 27 (`-mcpu=apple-a12+dit`), libcc_kext arch,
  Linux AEA decryption in `ipsw.py`, llvm-objcopy without Homebrew. `aea_decrypt.py` and `make-hiddriverkit-headers.sh`
  go in `scripts/linux/`. `VerifiedRoot-linux.patch` builds its host check library on Linux.
- `patches/UniXNU-droidvm/linux-build.patch`: llvm-objcopy without Homebrew in three board scripts.
- `patches/applebox/local-cache.patch`: applebox's fetch reads a local tarball cache first (GitHub `/archive/` URLs were
  refused here; `tools/gh_tarball.sh` rebuilds them byte for byte from a git clone, matching the pinned sha256).
- `tools/`: the stand-in iOS SDK and helpers.
  - `apfs_read.py`: read files out of an APFS image (decmpfs incl. LZFSE and LZBITMAP).
  - `aea_decrypt.py`: Apple Encrypted Archive profile 1 (HPKE P-256, AES-256-GCM), replaces macOS `aea`.
  - `dsc_stubs.py` + `build_stubs.py`: stub dylibs (real install names and exports) from the split dyld cache.
  - `dsc_objc.py`: ObjC runtime metadata from the dyld cache to JSON.
  - `gen_objc_headers.py`: ObjC framework headers from that metadata.
  - `metalcpp_enums.py`: Metal enums and option sets from metal-cpp.
  - `make_sdk_headers.sh`, `fill_headers.sh`, `add_header.sh`: C headers from Apple open source.
  - `guestenv.sh`: environment for guest builds; `bin/`: clang wrapper (ld64, chained fixups), ad-hoc `codesign`
    stand-in, `xcode-select`, `mig-cpp`, `gsed`.
- `sdk-headers/`: hand-written framework headers layered on top (Foundation core, Metal core, CoreGraphics, IOSurface,
  QuartzCore, CoreImage, CoreMotion, CoreVideo, CoreMedia, VideoToolbox, ImageIO, Security, xpc, compression,
  os/log, ...). Copy over the generated SDK root.

## Toolchain changes outside the repos

- `scripts/linux/setup-toolchain.py` from UniXNU, then: LLVM libLTO from the pinned LLVM commit and cctools-port ld64
  rebuilt with `--enable-lto-support` (the LTO RELEASE reference kernel needs it); llvm-objcopy built from the same LLVM.
- Ubuntu packages: flex cpio rsync tcsh unifdef mtools libbsd-dev llvm-dev libclang-dev device-tree-compiler,
  glslang-tools, glslc, spirv-tools; Python venv with meson, mako, pyyaml, packaging, ply.
- Network: updates.cdn-apple.com, wkms-public.apple.com, fcs-keys-pub-prod.cdn-apple.com (IPSW and AEA keys).

## What builds (2026-12-11)

- XNU development kernel, LTO release reference kernel, prelinked kernelcache (95 MB arm64e fileset).
- IPSW download and AEA decryption; policies, package, trust steps.
- Stand-in SDK: 4,653 stub libraries, headers.
- Debug shell (ownervisor, ownerctl, ownertest, applebox, dropbear, dropbearkey, zsh, debugserver, libimobiledevice),
  ipatool, lsdiag, gfxprobe: build and ad-hoc sign.
- Turnip (`build-turnip-darwin.py --target ios27`): 17 MB arm64e libvulkan_freedreno.dylib. GPU smoke shaders.

## Still blocked

- Metal bridge (metal2vulkan Rust runtime): belongs to the GPU runtime work; the AdrenoMetal plugin waits on it.
- toybox: its source host (landley.net) was not reachable from the build machine.
- metalcheck: needs Apple's Metal shader compiler.
- Data disk: the seed uses macOS hdiutil/newfs_apfs/diskutil; Linux APFS tools can't make an expanded-records volume
  or resize a container.
- `.app` CodeResources in the codesign stand-in.

## What Henge still needs

Henge boots the `vmapple` machine (PVG GPU, its own device set). Running this guest needs a second machine mode that
matches the DroidVM `ipados27` board: its device tree, virtio-mmio devices, virtio-gpu native context to the host's
KGSL, and the Gunyah memory sharing DroidVM uses. None of that is written yet, and nothing in this folder is built into
the APK.
