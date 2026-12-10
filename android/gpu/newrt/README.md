# The new GPU runtime: driver test

reims-vgpu's master no longer has Apple's paravirtual GPU protocol (deleted in c723ef179) and now runs on
metal2vulkan's `metal2vulkan-runtime`, which refuses any Vulkan device below its floor
(`crates/metal2vulkan-runtime/src/floor.rs`: Vulkan 1.3 and a list of extensions and features). Before
Henge moves to it (the reims-graphics PCI device, booted by Ambrosia), this checks which of the tablet's
drivers meet that floor.

- `probe/`: `libhenge_m2v_probe.so`, a cdylib on metal2vulkan-runtime. `henge_m2v_probe(gipa, out, len)`
  opens Vulkan (the system loader when `gipa` is NULL, else that driver's vkGetInstanceProcAddr), runs the
  runtime's own floor check on every GPU and writes a report. Answers 1 if a GPU passes, 0 if none, -1 if
  Vulkan did not open.
- `port.py`: trims metal2vulkan's workspace to the crates it needs and adds `floor::henge_check`, a public
  twin of the crate-private `floor::check`.
- `build.sh`: builds it at the metal2vulkan commit reims-vgpu's master pins (NDK for the tablet,
  `NEWRT_HOST=1` for this machine).
- `selftest.sh`: builds it for the host and runs it on lavapipe, which passes.
- `probe_jni.c`: `GpuView.nativeNewRuntimeProbe`, in libhengegpu. Device check ("Check this tablet") runs
  it on the system driver, the stock Turnip and Henge's Turnip; a driver that takes the app down is
  skipped on the next check, until the next install.

The floor lists `VK_KHR_surface` and `VK_KHR_swapchain`; the report marks them as window-only, since Henge
draws through its own renderer.
