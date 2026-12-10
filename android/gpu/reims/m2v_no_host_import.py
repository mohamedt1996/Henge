#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""metal2vulkan on a Vulkan device without VK_EXT_external_memory_host (Qualcomm's Adreno driver):
host memory as copies, not a refusal. Run by android_port.py on the metal2vulkan checkout.

The runtime makes buffers and textures over the guest's pages ("no-copy" buffers, IOSurface
textures) by importing the pages as host memory through VK_EXT_external_memory_host. Qualcomm's
driver does not expose it, and the runtime's Importer refused to exist without it, so the first
IOSurface texture ended the app: "newTextureWithDescriptor:iosurface:plane:: ... Unsupported {
feature: HostMemory, needs: VK_EXT_external_memory_host }" (the tablet, 2026-11-09).

The runtime already has a second way to back such objects: a copy of the pages in device-visible
memory, compared with the pages on the CPU at each commit and completion (`copied.rs`, announced
`copied-host-pages`). From metal2vulkan v0.2.0 its Importer also stands without the extension
(`Importer::pointers` is then the refusal, and every no-copy object with no dma-buf of its own is a
copy), but only on a device whose dma-buf route is enabled. This patch:

  - keeps such an importer on a device with neither route, so there too no-copy objects are copies;
  - uses the dma-buf route without the extension only where the app says the driver's imports are
    coherent with the CPU's caches (M2V_DMABUF_INPLACE=1; Turnip's stock KGSL import is not, see
    android/gpu/turnip/), copies elsewhere;
  - use_host_ram, whose chunks are imports, declines without the extension.

Each edit must match exactly once, so a changed upstream stops the build instead of silently
building a runtime that still refuses.

usage: m2v_no_host_import.py METAL2VULKAN_DIR"""
import pathlib
import sys

EDITS = {
    'crates/metal2vulkan-runtime/src/host_memory.rs': [
        # The dma-buf route without the pointer's: only where the app says its imports are coherent.
        ('''        let dma_buf = dma_buf.then(|| ash::khr::external_memory_fd::DeviceFn::load(load));
        let page = match (&pointers, &dma_buf) {
''', '''        // Henge's Android port (m2v_no_host_import.py): without VK_EXT_external_memory_host, dma-bufs
        // of the pages are used in place only where the app says the driver's imports of them are
        // coherent with the CPU's caches (M2V_DMABUF_INPLACE=1, set by android/gpu/reims/host.c for
        // a Turnip whose KGSL imports are I/O-coherent). The runtime never flushes or invalidates
        // (`dma_buf.rs`, "The bytes"): Turnip's stock import on KGSL maps the pages for the GPU
        // without I/O coherence, so the GPU would read main memory while the Mac's writes still
        // sit in the CPU's caches. Elsewhere every no-copy object is a copy of its pages.
        let offered = dma_buf;
        let in_place = std::env::var_os("M2V_DMABUF_INPLACE").is_some_and(|v| v == "1");
        let dma_buf = offered && (pointers.is_ok() || in_place);
        if pointers.is_err() {
            eprintln!(
                "metal2vulkan: no VK_EXT_external_memory_host; dma-bufs of host pages: {}, images over them: {}",
                if dma_buf {
                    "imported (the Mac's pages are used in place)"
                } else if offered {
                    "the driver imports them, but not coherently with the CPU's caches as far as the app knows (copies)"
                } else {
                    "not offered by this driver (copies)"
                },
                dma_buf && dma_buf_images,
            );
        }
        let dma_buf = dma_buf.then(|| ash::khr::external_memory_fd::DeviceFn::load(load));
        let page = match (&pointers, &dma_buf) {
'''),
        # With neither route, an importer that imports nothing, not the refusal.
        ('''            (Err(refusal), None) => return Err(refusal.clone()),
        };
''', '''            // Henge's Android port: no route at all is copies of the pages, not a refusal.
            (Err(_), None) => {
                host_page().ok_or_else(|| Unsupported::not_implemented(Feature::HostMemory))?
            }
        };
'''),
    ],
    'crates/metal2vulkan-runtime/src/host_ram.rs': [
        ('''        if let (Err(refusal), None) = (importer.pointer_import(), &ram.dma_buf) {
            return Err(refusal);
        }
''', '''        // Henge's Android port (m2v_no_host_import.py): nor any chunk at all, whatever the RAM's
        // source: the Mac's RAM is the app's mapping, whose pages it never imports by chunks.
        importer.pointer_import()?;
'''),
    ],
}


def main() -> None:
    root = pathlib.Path(sys.argv[1])
    changed = 0
    for rel, edits in EDITS.items():
        path = root / rel
        text = path.read_text()
        for old, new in edits:
            if new in text:
                continue
            if text.count(old) != 1:
                sys.exit(f'm2v_no_host_import: {path}: {old.splitlines()[0].strip()!r} not found once; upstream changed')
            text = text.replace(old, new)
            changed += 1
        path.write_text(text)
    print(f'm2v_no_host_import: {changed} edits applied')


if __name__ == '__main__':
    main()
