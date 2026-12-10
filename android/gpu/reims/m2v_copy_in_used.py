#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""metal2vulkan's copied host buffers: what the merges back cost, a line in the log every 10 s.
Run by android_port.py on the metal2vulkan checkout.

On a device without VK_EXT_external_memory_host (both Adreno drivers) every no-copy buffer and
IOSurface texture of the guest's without a dma-buf of its own is a copy of its pages (`copied.rs`,
m2v_no_host_import.py): compared with the pages at each commit and completion that reaches it. This
script once made a commit compare only the copies its commands use, which the runtime does itself
from eac9da3 (2026-11-07, `copied_copy_ins_unused`); what is left is the cost line of the merges.

usage: m2v_copy_in_used.py METAL2VULKAN_DIR"""
import pathlib
import sys

EDITS = {
    'crates/metal2vulkan-runtime/src/copied.rs': [
        # What the merges back cost (0.3.52): the other half of a copy's upkeep, which no line showed.
        ("""        let owed = self.owed.swap(false, Ordering::AcqRel);
        let (mut moved, mut dropped, mut read, mut read_back) = (0u64, 0u64, 0u64, 0u64);
""", """        let owed = self.owed.swap(false, Ordering::AcqRel);
        let (mut moved, mut dropped, mut read, mut read_back) = (0u64, 0u64, 0u64, 0u64);
        // Henge's Android port (m2v_copy_in_used.py): what the merges back cost, every 10 s.
        let henge_began = std::time::Instant::now();
        let mut henge_compared = 0u64;
"""),
        ("""            compared += 1;
            let Base {
                tags,
""", """            compared += 1;
            henge_compared += entry.length as u64;
            let Base {
                tags,
"""),
        ("""        counts.copied_merges(compared, skipped);
        counts.copied_bases(0, 0, read);
""", """        counts.copied_merges(compared, skipped);
        // Henge's Android port (m2v_copy_in_used.py): a line every 10 s of completions that compared
        // a copy: how many did, the bytes compared, the bytes the GPU changed that went back to the
        // pages (or were dropped), and the time, the reports to the pages' logs included.
        if compared > 0 {
            static START: std::sync::OnceLock<std::time::Instant> = std::sync::OnceLock::new();
            static TURNS: AtomicU64 = AtomicU64::new(0);
            static NANOS: AtomicU64 = AtomicU64::new(0);
            static COMPARED: AtomicU64 = AtomicU64::new(0);
            static WROTE: AtomicU64 = AtomicU64::new(0);
            static SAID: AtomicU64 = AtomicU64::new(0);
            let start = *START.get_or_init(std::time::Instant::now);
            TURNS.fetch_add(1, Ordering::Relaxed);
            NANOS.fetch_add(
                u64::try_from(henge_began.elapsed().as_nanos()).unwrap_or(u64::MAX),
                Ordering::Relaxed,
            );
            COMPARED.fetch_add(henge_compared, Ordering::Relaxed);
            WROTE.fetch_add(moved + dropped, Ordering::Relaxed);
            let now = start.elapsed().as_secs();
            let said = SAID.load(Ordering::Relaxed);
            if now >= said + 10
                && SAID
                    .compare_exchange(said, now, Ordering::Relaxed, Ordering::Relaxed)
                    .is_ok()
            {
                eprintln!(
                    "metal2vulkan: copied host buffers: {} completions compared {} MiB and wrote {} MiB \\
                     of the GPU's changes back to the Mac's pages, in {} ms",
                    TURNS.swap(0, Ordering::Relaxed),
                    COMPARED.swap(0, Ordering::Relaxed) >> 20,
                    WROTE.swap(0, Ordering::Relaxed) >> 20,
                    NANOS.swap(0, Ordering::Relaxed) / 1_000_000,
                );
            }
        }
        counts.copied_bases(0, 0, read);
"""),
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
                sys.exit(f'm2v_copy_in_used: {path}: {old.splitlines()[0].strip()!r} not found once; upstream changed')
            text = text.replace(old, new)
            changed += 1
        path.write_text(text)
    print(f'm2v_copy_in_used: {changed} edits applied')


if __name__ == '__main__':
    main()
