Henge runs Apple's systems on arm64 Android tablets: macOS, and now iPadOS 27.0.1. **Experimental pre-release. iPadOS has not reached its screen on a tablet yet, only in an emulator on a PC.**

### Fixed since v0.3.145
On a Xiaomi Pad 7, iPadOS's virtual machine now starts, but it stopped before iPadOS itself. Not yet tried on a tablet:
- **Silent after the firmware's first line**: Henge ignored the firmware's screen driver. The same stop was reproduced on a PC, where the fix lets iPadOS's kernel start.
- **The start stopping while memory is handed over** (seen without 3D): the machine's requests to Gunyah could be read from old cached data. Tested only against a stand-in for Gunyah.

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
