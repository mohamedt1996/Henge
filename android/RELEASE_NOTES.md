Henge runs Apple's systems on arm64 Android tablets: macOS, and now iPadOS 27.0.1. **Experimental pre-release. iPadOS has not started on a tablet yet, only in an emulator on a PC.**

### Fixed since v0.3.144
On a Xiaomi Pad 7, 3D now comes up for iPadOS, but the virtual machine was still refused. Not yet tried on a tablet:
- **"starting the VM: No such device"**: the machine's description named a memory area it doesn't have, which Gunyah's own source says it refuses. The area is gone. If the start is refused again, the log says where the fault lies.
- **Tablet resets**: iPadOS's processors now give way to Android regularly, as the Mac's do.

iPadOS still needs the memory reserved for Gunyah: turn on Reserve at boot (Settings, Gunyah memory) and restart the tablet first.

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
