Henge runs Apple's systems on arm64 Android tablets: macOS, and now iPadOS 27.0.1. **Experimental pre-release. iPadOS has not reached its screen on a tablet yet, only in an emulator on a PC.**

### Fixed since v0.3.146
For iPadOS on a Xiaomi Pad 7. Not yet tried on a tablet:
- **Henge ended by Android for want of memory**: reserved memory that iPadOS does not use goes back to Android while it runs, and Android's idle apps are closed first.
- **A first start that could not finish**: iPadOS kept ending the service that sets up its apps when memory was short. It now waits until less memory is free. The first start still takes several minutes behind the Apple logo.
- **Speed**: iPadOS's processors use the tablet's fast cores, and disk reads no longer hold up its other devices. In 3D, whole-screen pictures are meant to be used in place instead of copied.
- **3D**: the start-up screen shows until iPadOS draws its first frame, where 0.3.146 stayed black.
- **"Henge isn't responding"**: the app no longer waits for the GPU on its screen's thread. If it stalls, the log says where.

iPadOS needs the memory reserved for Gunyah: turn on Reserve at boot (Settings, Gunyah memory) and restart the tablet first.

### Downloads
- **Henge-android-<version>.apk**: the app. Android 10 or later, arm64.
- **hengevm-android-arm64-<version>.tar.gz**: the engine alone, for Termux or `adb shell`.

### New since v0.3.66: iPadOS (experimental)
- **iPadOS 27.0.1** has its own card in the app, which fetches iPadOS from Apple. In the PC emulator it reaches the Home Screen, and Files and Settings open.
- **3D graphics** for iPadOS (iPad card, Graphics: "3D (test)"). In the PC emulator the lock screen with its 3D wallpaper, the Home Screen, Files and Settings draw through the GPU. The default is still CPU drawing.
- **Internet** for iPadOS, on the same network path as the Mac. Henge's own device for it has passed only its unit test.

### What iPadOS needs
- Memory reserved for it: Settings, Gunyah memory, Reserve at boot, then a restart. At most 4 GB.
- A rooted tablet with Gunyah and the `gunyah-modules` Magisk module. The target is the Xiaomi Pad 7; nothing is known about others.
- A boot disk (`droidvm-disk.img`), which is **not in this release** because it holds Apple's code. Build your own: `ipados/linux/README.md`, and `ipados/linux/gpu/README.md` for 3D.

### Known limits
- iPadOS: Home Screen widgets are blank white, and Weather shows only its sky in the emulator, which has no internet. Boot disks built before this version leave Weather and Maps empty. Real speed is unknown. There is no sound.
- macOS: what works and what doesn't is in `android/README.md`. It needs about 45 GB free, about 8 GB of RAM in the device, and hours to install.
- Signed with a debug key.

Details: `docs/IPADOS.md`.
