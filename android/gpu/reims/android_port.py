#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Ports reims-vgpu and metal2vulkan (checked out at the commits build.sh pins) to Android.

Rust calls Android target_os = "android", not "linux", though its kernel, libc calls and Vulkan
loader are Linux's. So every Linux-only cfg of the library and the runtime also takes Android,
except what Android has no use for here: SDL3's window (the app draws through a frame target; the
window crate gets a stub, window_android.rs) and the video devices' VA-API and NVIDIA backends.

usage: android_port.py REIMS_DIR METAL2VULKAN_DIR"""
import pathlib
import re
import sys

LINUX = 'target_os = "linux"'
BOTH = 'any(target_os = "linux", target_os = "android")'
HERE = pathlib.Path(__file__).resolve().parent


def widen(path: pathlib.Path) -> int:
    text = path.read_text()
    if LINUX not in text or BOTH in text:
        return 0
    n = text.count(LINUX)
    path.write_text(text.replace(LINUX, BOTH))
    return n


def main() -> None:
    reims, m2v = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
    total = 0
    # Every source of the runtime and of the library's core, Vulkan platform, API and C API...
    roots = [m2v / 'crates' / c for c in ('metal2vulkan', 'metal2vulkan-runtime', 'metal2vulkan-air')]
    roots += [reims / 'crates' / c for c in ('reims-vgpu-core', 'reims-vgpu-vulkan', 'reims-vgpu', 'reims-vgpu-c')]
    for root in roots:
        for f in root.rglob('*.rs'):
            # ...but the video devices' backend choice, whose Linux backends Android does not build.
            if 'video' in f.parts:
                continue
            total += widen(f)
    # Linux-only dependencies the runtime and the Vulkan platform need on Android too.
    for toml in [m2v / 'crates' / 'metal2vulkan-runtime' / 'Cargo.toml', m2v / 'crates' / 'metal2vulkan' / 'Cargo.toml',
                 reims / 'crates' / 'reims-vgpu-vulkan' / 'Cargo.toml']:
        if toml.exists():
            total += widen(toml)

    # reims-vgpu's own Linux dependencies but the video backends (VA-API, NVIDIA): from 2026-11 its
    # graphics device's Vulkan side and hardware video (`graphics::vulkan`) use them on Android too.
    toml = reims / 'crates' / 'reims-vgpu' / 'Cargo.toml'
    t = toml.read_text()
    if 'reims-vgpu-video-vulkan.workspace = true' in t and 'target_os = "android"' not in t:
        t += ('\n# Henge\'s Android port: the Vulkan platform and its video, without the Linux video backends.\n'
              '[target.\'cfg(target_os = "android")\'.dependencies]\nreims-vgpu-vulkan.workspace = true\n'
              'reims-vgpu-video-vulkan.workspace = true\nmetal2vulkan-runtime.workspace = true\nash.workspace = true\n')
        toml.write_text(t)

    # The window crate: the Vulkan platform on Android too (its clock), without SDL3, and the stub.
    win = reims / 'crates' / 'reims-vgpu-window'
    toml = win / 'Cargo.toml'
    t = toml.read_text()
    if "target_os = \"android\"" not in t:
        t += '\n# Henge\'s Android port: no window, so no SDL3; the Vulkan platform\'s clock.\n' \
             '[target.\'cfg(target_os = "android")\'.dependencies]\nreims-vgpu-vulkan.workspace = true\n'
        toml.write_text(t)
    native = win / 'src' / 'native.rs'
    t = native.read_text()
    if 'mod android' not in t:
        t += ('\n#[cfg(target_os = "android")]\nmod android;\n#[cfg(target_os = "android")]\npub use android::FrameSink;\n'
              '#[cfg(target_os = "android")]\npub(crate) use android::{Surface, close, cursor_changed, guest_mode_changed, host_screens, now, open};\n')
        native.write_text(t)
    (win / 'src' / 'native' / 'android.rs').write_text((HERE / 'window_android.rs').read_text())
    # The window's frame sink on the Vulkan platform implements the stub's trait as Linux's.
    sink = reims / 'crates' / 'reims-vgpu' / 'src' / 'window' / 'vulkan.rs'
    total += widen(sink)
    # The shader cache ($HOME/.cache/reims-vgpu-vulkan, HOME being the folder the app gives host.c) may hold
    # 25 GiB by default, on a tablet whose storage the Mac's disk already fills: 4 GiB here. The whole
    # constant is matched so a changed upstream stops the build instead of silently keeping 25 GiB.
    platform = reims / 'crates' / 'reims-vgpu-vulkan' / 'src' / 'platform.rs'
    t = platform.read_text()
    old = 'const SHADER_CACHE_CAPACITY: u64 = rt::DEFAULT_CAPACITY;'
    new = 'const SHADER_CACHE_CAPACITY: u64 = 4 << 30; // Henge\'s Android port: 4 GiB, not 25'
    if new not in t:
        if t.count(old) != 1:
            sys.exit(f'android_port: {platform}: SHADER_CACHE_CAPACITY not found once; upstream changed')
        platform.write_text(t.replace(old, new))
    # No window on Android, so none of the window system's extensions. The probe for them opens the
    # system's Vulkan loader, which lists VK_KHR_surface and the rest; asked of a driver opened without
    # that loader (Turnip, through its hardware module), which has none of them, the instance was refused:
    # "MTLCreateSystemDefaultDevice(): the Vulkan runtime refused it: Vulkan failure -7"
    # (VK_ERROR_EXTENSION_NOT_PRESENT), the app's death at the first start on Turnip (the tablet, 2026-11-10).
    t = platform.read_text()
    old = '        crate::os::add_window_extensions(&mut options);\n'
    new = ('        // Henge\'s Android port: no window, so no window-system extensions (android_port.py).\n'
           '        #[cfg(not(target_os = "android"))]\n'
           '        crate::os::add_window_extensions(&mut options);\n')
    if new not in t:
        if t.count(old) != 1:
            sys.exit(f'android_port: {platform}: add_window_extensions not called once; upstream changed')
        platform.write_text(t.replace(old, new))
    # The IOSurface mapper's ring: the library maps ring size x 16 bytes and dies unless that is whole
    # 16 KiB pages (docs/testing.md 6.23). On the tablet macOS wrote a size that is not
    # ("reims-vgpu: fatal: memory.map.mapping_length_unaligned", the app's first death past device
    # creation). The mapping is of guest RAM, so it is rounded up to whole pages: the ring's own index
    # math keeps the guest's size, and a mapping past the end of RAM is refused, not fatal, as before.
    regs = reims / 'crates' / 'reims-vgpu-core' / 'src' / 'iosurface' / 'regs.rs'
    t = regs.read_text()
    anchor = '        let (length, overflow) = ring_size.overflowing_mul(RING_COMMAND_SIZE);\n'
    rounding = (
        '        // Henge\'s Android port: whole guest pages, not host death, for a ring of another size.\n'
        '        let length = {\n'
        '            let page = crate::guest::records::APV_PAGE_SIZE;\n'
        '            let rounded = length.div_ceil(page).saturating_mul(page);\n'
        '            if rounded != length {\n'
        '                log::warn!(\n'
        '                    "ring size {ring_size} ({length} bytes) is not whole guest pages; mapping {rounded} bytes"\n'
        '                );\n'
        '            }\n'
        '            rounded\n'
        '        };\n'
    )
    if rounding not in t:
        if t.count(anchor) != 1:
            sys.exit(f'android_port: {regs}: the ring-size write not found once; upstream changed')
        # After the overflow check that follows the anchor: its `return;` and closing brace.
        at = t.index(anchor)
        end = t.index('            return;\n        }\n', at) + len('            return;\n        }\n')
        t = t[:end] + rounding + t[end:]
        regs.write_text(t)
    # Every mapping the library makes funnels through MemoryMap::new_range_mapping (the device root's
    # pages, the FIFO rings, the IOSurface ring and descriptor tables, the GPU tasks' roots;
    # new_contiguous_mapping calls it too). It dies unless the total length is whole guest pages
    # (fatal_unless!(total_length % APV_PAGE_SIZE == 0, MappingLengthUnaligned)). APV_PAGE_SIZE is a
    # compile-time 16 KiB on arm64, not the host's page: macOS maps on 16 KiB guest pages, but this
    # host's are 4 KiB, so a length that is whole 4 KiB host pages yet not whole 16 KiB guest pages
    # (an IOSurface ring of ring_size x 16 bytes is the one the tablet hit) reaches here and ends the
    # app. The host VM (os/linux/vm.rs) already rounds every length to its own 4 KiB pages in
    # allocate_anywhere, protect_max, remap and deallocate, so this guard is stricter than the host
    # needs. The ring site's own rounding above covers one caller; this rounds at the funnel so every
    # caller is covered. The length is rounded up to a whole guest page, the tail backed by the
    # allocation's own zeros; the caller's ranges still tile the requested length, so the coverage
    # check compares against that, and the Mapping spans the rounded length so its teardown frees it
    # all. A mapping past the end of RAM is still refused (None), not fatal, as before.
    mapf = reims / 'crates' / 'reims-vgpu-core' / 'src' / 'memory' / 'map.rs'
    t = mapf.read_text()
    assert_anchor = (
        '        let vm = self.platform.vm();\n'
        '        // A total length of 0 passes the assert.\n'
        '        crate::fatal_unless!(\n'
        '            total_length % const { NonZeroU64::new(APV_PAGE_SIZE).unwrap() } == 0,\n'
        '            DeathKind::MappingLengthUnaligned\n'
        '        );\n'
    )
    round_up = (
        '        let vm = self.platform.vm();\n'
        '        // Henge\'s Android port: macOS maps on 16 KiB guest pages, but this host\'s are\n'
        '        // 4 KiB, so a length that is whole host pages yet not whole guest pages (an\n'
        '        // IOSurface ring of ring_size x 16 bytes, a descriptor table, a task root) reaches\n'
        '        // this, the one path every mapping funnels through, and upstream makes it host\n'
        '        // death. The length is rounded up to a whole guest page instead; the host VM rounds\n'
        '        // every length to its own 4 KiB pages regardless, so this only lifts core\'s\n'
        '        // stricter guard, and the caller\'s index math keeps the guest\'s logical length.\n'
        '        let requested = total_length;\n'
        '        let total_length = requested.div_ceil(APV_PAGE_SIZE).saturating_mul(APV_PAGE_SIZE);\n'
        '        if total_length != requested {\n'
        '            log::warn!(\n'
        '                "mapping length {requested} is not whole guest pages; mapping {total_length} bytes"\n'
        '            );\n'
        '        }\n'
        '        // Now whole guest pages by construction (0 stays 0); the guard still holds.\n'
        '        crate::fatal_unless!(\n'
        '            total_length % const { NonZeroU64::new(APV_PAGE_SIZE).unwrap() } == 0,\n'
        '            DeathKind::MappingLengthUnaligned\n'
        '        );\n'
    )
    cover_anchor = '        if mapped != total_length {\n'
    cover_new = (
        '        // Henge\'s Android port: the caller\'s ranges tile the requested length; the\n'
        '        // rounding up to a whole guest page above is backed by the allocation\'s zeros.\n'
        '        if mapped != requested {\n'
    )
    if round_up not in t:
        if t.count(assert_anchor) != 1:
            sys.exit(f'android_port: {mapf}: the map-length assert not found once; upstream changed')
        t = t.replace(assert_anchor, round_up)
    if cover_new not in t:
        if t.count(cover_anchor) != 1:
            sys.exit(f'android_port: {mapf}: the mapping-coverage check not found once; upstream changed')
        t = t.replace(cover_anchor, cover_new)
    mapf.write_text(t)
    # The IOSurface mapper device sizes its descriptor table, its page mappings and the features it
    # offers by the HOST's page size (sysconf), which equals the guest's on every host the library
    # supports (Apple silicon: 16 KiB both; x86-64 Linux: 4 KiB both). Android arm64 is 4 KiB host
    # pages under a 16 KiB-page macOS guest: the 4 KiB table mapping died in the memory map
    # ("memory.map.mapping_length_unaligned", the tablet, 2026-11-09, right after the mapper wrote its
    # descriptor table base), and the guest was offered v1 descriptors. The device's pages are the
    # guest's: APV_PAGE_SIZE and APV_PAGE_SHIFT, whole host pages either way.
    device = reims / 'crates' / 'reims-vgpu-core' / 'src' / 'iosurface' / 'device.rs'
    descriptor = reims / 'crates' / 'reims-vgpu-core' / 'src' / 'iosurface' / 'descriptor.rs'
    for path, edits in [
        (device, [
            ('        let page = platform.vm().page_size();\n        let table_len = page /',
             '        let page = crate::guest::records::APV_PAGE_SIZE; // Henge: the guest\'s page\n        let table_len = page /'),
            ('    pub(super) fn page_size(&self) -> u64 {\n        self.platform.vm().page_size()\n    }',
             '    pub(super) fn page_size(&self) -> u64 {\n        crate::guest::records::APV_PAGE_SIZE // Henge\'s Android port: the guest\'s page, not the host\'s\n    }'),
            ('    pub(super) fn page_shift(&self) -> u32 {\n        self.platform.vm().page_shift()\n    }',
             '    pub(super) fn page_shift(&self) -> u32 {\n        crate::guest::records::APV_PAGE_SHIFT // Henge\'s Android port: the guest\'s page, not the host\'s\n    }'),
        ]),
        (descriptor, [
            ('    let page = p.vm().page_size();\n    spec.client_address_ranges',
             '    let _ = p; // Henge\'s Android port: the guest\'s page, not the host\'s\n    let page = crate::guest::records::APV_PAGE_SIZE;\n    spec.client_address_ranges'),
        ]),
    ]:
        t = path.read_text()
        for old, new in edits:
            if new in t:
                continue
            if t.count(old) != 1:
                sys.exit(f'android_port: {path}: {old.splitlines()[0].strip()!r} not found once; upstream changed')
            t = t.replace(old, new)
        path.write_text(t)
    # metal2vulkan on a device without VK_EXT_external_memory_host (Qualcomm's driver): host memory as
    # copies, not a refusal that ends the app at the first IOSurface texture (m2v_no_host_import.py).
    import subprocess
    subprocess.run([sys.executable, '-I', str(HERE / 'm2v_no_host_import.py'), str(m2v)], check=True)
    # Dma-bufs of host pages the runtime cannot check (Android refuses an app the fstatfs its check
    # makes) are told by the kernel's name for them, and an answer that still fails is a copy of the
    # pages, said in the log, not the app's death (m2v_dma_buf_checks.py).
    subprocess.run([sys.executable, '-I', str(HERE / 'm2v_dma_buf_checks.py'), str(m2v)], check=True)
    # An experiment the app asks for (Settings > Framebuffer in place): the textures the GPU writes over the
    # Mac's pages in place too, not shadows copied in and back at every frame (m2v_render_in_place.py).
    subprocess.run([sys.executable, '-I', str(HERE / 'm2v_render_in_place.py'), str(m2v)], check=True)
    # Framebuffer fetch on a device with neither ordered form (Qualcomm): input attachments without the
    # order flags, best effort (m2v_unordered_fetch.py), instead of refusing WindowServer's pipelines.
    subprocess.run([sys.executable, '-I', str(HERE / 'm2v_unordered_fetch.py'), str(m2v)], check=True)
    # reims-vgpu: what this device lacks is an error the guest sees (Metal's NSError, nil), not the
    # app's death (reims_lenient.py).
    subprocess.run([sys.executable, '-I', str(HERE / 'reims_lenient.py'), str(reims)], check=True)
    # The iPadOS machine's kernel has 4 KiB pages: a task's leaf pages are a setting (reims_leaf_page.py).
    subprocess.run([sys.executable, '-I', str(HERE / 'reims_leaf_page.py'), str(reims)], check=True)
    # A compute pipeline the engine cannot build costs its info, not a GPU restart (reims_info_lenient.py).
    subprocess.run([sys.executable, '-I', str(HERE / 'reims_info_lenient.py'), str(reims)], check=True)
    # Why a view of guest pages is refused (the ring, the root page), said at warn level (reims_view_why.py).
    subprocess.run([sys.executable, '-I', str(HERE / 'reims_view_why.py'), str(reims)], check=True)
    # Why a no-copy buffer over a GPU task's pages is refused: the hole, said (reims_hole_why.py).
    subprocess.run([sys.executable, '-I', str(HERE / 'reims_hole_why.py'), str(reims)], check=True)
    # A protection the kernel refuses leaves the view, not a mapping over a gap (reims_protect_kept.py).
    subprocess.run([sys.executable, '-I', str(HERE / 'reims_protect_kept.py'), str(reims)], check=True)
    # reims-vgpu's dma-buf answers of 2026-11-15, backported: udmabuf's limits read once a second, and
    # each source's latest answers kept (reims_dma_buf_kept.py). Only where the revision lacks them.
    if 'fn host_limits()' not in (reims / 'crates/reims-vgpu-vulkan/src/os/linux/dma_buf.rs').read_text():
        subprocess.run([sys.executable, '-I', str(HERE / 'reims_dma_buf_kept.py'), str(reims)], check=True)
    # The shader primer: pipeline records kept across runs and warmed on the next device. reims-vgpu
    # does this itself from 2026-11 (records.rs); there its warm pass's driver-cache budget is cut from
    # 4 GiB to 256 MiB, the tablet's RAM holding Turnip's cache. Older revisions take reims_primer.py.
    records = reims / 'crates/reims-vgpu-vulkan/src/records.rs'
    if records.exists():
        text = records.read_text()
        old = 'pub(crate) const WARM_BUDGET: u64 = 4 << 30;'
        new = 'pub(crate) const WARM_BUDGET: u64 = 256 << 20; // Henge\'s Android port: 256 MiB, not 4 GiB'
        if new not in text:
            if text.count(old) != 1:
                sys.exit(f'android_port: {records}: WARM_BUDGET not found once; upstream changed')
            records.write_text(text.replace(old, new))
    else:
        subprocess.run([sys.executable, '-I', str(HERE / 'reims_primer.py'), str(reims)], check=True)
    # A Vulkan driver of the app's own (Turnip), opened directly as the ICD (m2v_icd_library.py).
    subprocess.run([sys.executable, '-I', str(HERE / 'm2v_icd_library.py'), str(m2v)], check=True)
    # A commit compares the copied host buffers its commands use, not every one (m2v_copy_in_used.py).
    subprocess.run([sys.executable, '-I', str(HERE / 'm2v_copy_in_used.py'), str(m2v)], check=True)
    # The process's mappings are asked of the kernel for a no-copy object's pages alone, not read from
    # /proc/self/maps, on a kernel without PROCMAP_QUERY (m2v_map_asks.py).
    subprocess.run([sys.executable, '-I', str(HERE / 'm2v_map_asks.py'), str(m2v)], check=True)
    # iPadOS's own compiler writes metallibs without an extended header (m2v_no_extended_header.py).
    subprocess.run([sys.executable, '-I', str(HERE / 'm2v_no_extended_header.py'), str(m2v)], check=True)
    # iOS binds buffers at 4-byte offsets whatever their type's alignment (m2v_ios_alignment.py).
    subprocess.run([sys.executable, '-I', str(HERE / 'm2v_ios_alignment.py'), str(m2v)], check=True)
    # A shader cache folder that cannot be made or written costs speed, not the app (m2v_cache_optional.py).
    subprocess.run([sys.executable, '-I', str(HERE / 'm2v_cache_optional.py'), str(m2v)], check=True)
    print(f'android_port: {total} Linux-only places now take Android')


if __name__ == '__main__':
    main()
