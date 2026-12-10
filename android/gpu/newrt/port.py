#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Henge's driver test of the new GPU runtime (android/gpu/newrt): what build.sh changes in metal2vulkan's checkout.

    port.py METAL2VULKAN_DIR

1. The workspace lists crates the sparse checkout left out: only the three the runtime needs stay.
2. The runtime's floor check (floor::check) is the crate's own; the test runs it on an instance of its own, made
   without the window extensions (Android gives the app no window here, and Turnip opened directly lists none), so
   floor.rs gets a public twin, `henge_check`. Each edit is anchored on the pinned text and stops the build if that
   text changed. Idempotent.
"""
import re
import sys

root = sys.argv[1]


def edit(path, old, new, marker):
    p = f"{root}/{path}"
    s = open(p).read()
    if marker in s:
        return
    if s.count(old) != 1:
        sys.exit(f"newrt port: {path}: the anchor is not there exactly once; the pin moved?")
    open(p, "w").write(s.replace(old, new, 1))


ws = f"{root}/Cargo.toml"
s = open(ws).read()
s2 = re.sub(r'members\s*=\s*\[[^\]]*\]',
            'members = ["crates/metal2vulkan", "crates/metal2vulkan-runtime", "crates/metal2vulkan-air"]', s, count=1)
if s2 == s and "crates/metal2vulkan-validation" in s:
    sys.exit("newrt port: Cargo.toml: no members list")
open(ws, "w").write(s2)

edit("crates/metal2vulkan-runtime/src/floor.rs",
     "pub(crate) unsafe fn check(\n",
     "/// Henge (android/gpu/newrt/port.py): [`check`] on a consumer's own instance, for its driver test.\n"
     "///\n/// # Safety\n///\n/// As [`check`]: the instance was created at [`VERSION`] and listed `physical`.\n"
     "pub unsafe fn henge_check(\n    entry: &ash::Entry,\n    instance: &ash::Instance,\n    physical: vk::PhysicalDevice,\n"
     ") -> Result<Capabilities, BelowFloor> {\n    // SAFETY: the caller's contract.\n    unsafe { check(entry, instance, physical) }\n}\n\n"
     "pub(crate) unsafe fn check(\n",
     "pub unsafe fn henge_check(")
print("newrt port: done")
