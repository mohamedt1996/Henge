#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Ports today's reims-vgpu (the reims-graphics device's library, rvg_graphics_device_*) and the
metal2vulkan it names to Android, at the commits build.sh pins.

Rust calls Android target_os = "android", not "linux", though its kernel, libc and Vulkan loader are
Linux's: every Linux cfg of the library and the runtime takes Android too, but the window crate's
(SDL3 and the window systems), which gets a stub of its own (window_android.rs): Henge draws the
scanout itself, and the device is made with no window.

usage: port.py REIMS_DIR METAL2VULKAN_DIR"""
import pathlib
import re
import sys

LINUX = 'target_os = "linux"'
BOTH = 'any(target_os = "linux", target_os = "android")'
HERE = pathlib.Path(__file__).resolve().parent


def widen(path: pathlib.Path) -> int:
    text = path.read_text()
    if LINUX not in text:
        return 0
    n = text.count(LINUX)
    # Leave cfgs that already name android alone (upstream's own Android lines).
    new = re.sub(r'target_os = "linux"(?!, target_os = "android")(?!\), target_os = "android")', BOTH, text)
    if new != text:
        path.write_text(new)
    return n


def main() -> None:
    reims, m2v = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
    total = 0
    roots = [m2v / 'crates' / c for c in ('metal2vulkan', 'metal2vulkan-runtime', 'metal2vulkan-air')]
    roots += [reims / 'crates' / c for c in ('reims-vgpu-vulkan', 'reims-vgpu', 'reims-vgpu-c', 'reims-vgpu-graphics', 'reims-vgpu-video')]
    for root in roots:
        if not root.exists():
            continue
        for f in list(root.rglob('*.rs')) + [root / 'Cargo.toml']:
            if f.exists() and 'video' not in f.parts:
                total += widen(f)

    # The window crate: no SDL3 or window system on Android; the stub stands for the native layer.
    win = reims / 'crates' / 'reims-vgpu-window'
    toml = win / 'Cargo.toml'
    t = toml.read_text()
    if 'target_os = "android"' not in t:
        t += ('\n# Henge\'s Android port: no window, so no SDL3; the Vulkan platform\'s clock.\n'
              '[target.\'cfg(target_os = "android")\'.dependencies]\nreims-vgpu-vulkan.workspace = true\n')
        toml.write_text(t)
    native = win / 'src' / 'native.rs'
    t = native.read_text()
    if 'mod android' not in t:
        t += ('\n#[cfg(target_os = "android")]\nmod android;\n#[cfg(target_os = "android")]\n'
              'pub(crate) use android::{Surface, close, cursor_changed, guest_mode_changed, host_screens, now, open, '
              'pointer_dropped};\n')
        native.write_text(t)
    (win / 'src' / 'native' / 'android.rs').write_text((HERE / 'window_android.rs').read_text())
    print(f'port: {total} Linux cfgs take Android too')


main()
