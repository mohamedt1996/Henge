#!/usr/bin/env python3
"""A guest whose kernel has 4 KiB pages (Henge's iPadOS machine: UniXNU runs iPadOS on 4 KiB) with an arm64 GPU driver.

The driver's protocol counts 16 KiB pages, and the memory it names by one page number (the root page, a FIFO, a task's
root) is 16 KiB of contiguous memory there too. A task's own memory is not: its page tables must name 4 KiB pages.
ipados/linux/gpu/kexts.py makes the guest's driver write them so: tables of 4096 entries as before, each entry, the
table's own page numbers included, counting 4 KiB. This is the host's half: the leaf page's shift, 14 or 12, read from
HENGE_REIMS_LEAF_SHIFT when a device is made (before its IOSurface host device). The IOSurface mapper, whose kext asks the
kernel for its page size, works in the same page.

usage: reims_leaf_page.py REIMS_DIR"""
import pathlib
import re
import sys

RECORDS = '''
/// Henge's port (reims_leaf_page.py): the shift of the pages a task's page tables and the IOSurface mapper count.
static LEAF_SHIFT: core::sync::atomic::AtomicU32 = core::sync::atomic::AtomicU32::new(APV_PAGE_SHIFT);

/// The leaf page's shift.
pub fn leaf_shift() -> u32 {
    LEAF_SHIFT.load(core::sync::atomic::Ordering::Relaxed)
}

/// The leaf page's size.
pub fn leaf_size() -> u64 {
    1_u64.wrapping_shl(leaf_shift())
}

/// An address's offset in its leaf page.
pub fn leaf_mask() -> u64 {
    leaf_size().wrapping_sub(1)
}

/// Takes the leaf page's shift from HENGE_REIMS_LEAF_SHIFT: 12, or anything else for the protocol's own page.
pub fn read_leaf_shift() {
    let four = std::env::var("HENGE_REIMS_LEAF_SHIFT").is_ok_and(|v| v == "12");
    let shift = if four { 12 } else { APV_PAGE_SHIFT };
    LEAF_SHIFT.store(shift, core::sync::atomic::Ordering::Relaxed);
    log::info!("leaf pages of {} KiB", 1_u32.wrapping_shl(shift.wrapping_sub(10)));
}
'''
L = 'crate::guest::records::leaf_'


def main():
    core = pathlib.Path(sys.argv[1]) / 'crates/reims-vgpu-core/src'

    def edit(rel, change):
        path = core / rel
        text = path.read_text()
        if 'leaf_shift' in text or 'leaf_size' in text:
            return
        code, mark, tests = text.partition('#[cfg(test)]')
        new = change(code)
        if new == code:
            sys.exit(f'reims_leaf_page: {path}: nothing to change; upstream changed')
        path.write_text(new + mark + tests)

    def once(text, old, new, count=1):
        if text.count(old) != count:
            sys.exit(f'reims_leaf_page: {old!r}: {text.count(old)} times, not {count}; upstream changed')
        return text.replace(old, new)

    def pages(text):                                    # PAGE and PAGE_MASK in code, not in their definitions
        lines = []
        for line in text.split('\n'):
            if not re.search(r'\bconst PAGE|^use |^    Backend, |//', line):
                line = re.sub(r'\bPAGE_MASK\b', L + 'mask()', line)
                line = re.sub(r'\bPAGE\b', L + 'size()', line)
            lines.append(line)
        return '\n'.join(lines)

    def records(text):
        at = 'pub const APV_PAGE_MASK: u64 = APV_PAGE_SIZE.wrapping_sub(1);\n'
        return once(text, at, at + RECORDS)

    def table(text):
        head, mark, body = text.partition('impl Level {')
        for name, leaf in (('APV_PAGE_SHIFT', 'shift()'), ('APV_PAGE_MASK', 'mask()')):
            body = re.sub(rf'\b{name}\b', L + leaf, body)
        return head + mark + body                       # a table stays 16 KiB: INDEX_BITS, ENTRIES and its buffer

    def gpu_task(text):
        text = once(text, 'let offset = u64::from(page).wrapping_mul(PAGE);',
                    'let offset = u64::from(page).wrapping_mul(APV_PAGE_SIZE);')
        text = re.sub(r'(let (?:mut )?physical = u64::from\(\w+\)\.wrapping_shl\()APV_PAGE_SHIFT', rf'\1{L}shift()', text)
        return pages(text)

    def local(text):
        text = re.sub(r'(let (?:mut )?physical = )page_address\(page\)',
                      rf'\1u64::from(page).wrapping_shl({L}shift())', text)
        text = pages(text)
        return once(text, 'LocalTask, PAGE, PAGE_MASK, RaiseKind', 'LocalTask, RaiseKind')

    edit('guest/records.rs', records)
    edit('memory/page_table.rs', table)
    edit('gpu_task/memory.rs', gpu_task)
    edit('tasks/local/memory.rs', local)
    edit('gpu_task/handshake.rs', lambda t: once(t, 'entries.wrapping_shl(APV_PAGE_SHIFT)', f'entries.wrapping_shl({L}shift())'))
    edit('tasks/local/new.rs', lambda t: once(once(t, 'pages.wrapping_shl(APV_PAGE_SHIFT)', f'pages.wrapping_shl({L}shift())'),
                                              'use crate::guest::records::APV_PAGE_SHIFT;\n', ''))
    def iosurface(text):
        text = text.replace('crate::guest::records::APV_PAGE_SIZE', L + 'size()')
        return text.replace('crate::guest::records::APV_PAGE_SHIFT', L + 'shift()')
    for rel in ('iosurface/device.rs', 'iosurface/regs.rs', 'iosurface/descriptor.rs'):
        edit(rel, iosurface)
    edit('device.rs', lambda t: once(t, 'let mtl_caps = mtl_device.caps();',
                                     'let mtl_caps = mtl_device.caps();\n        crate::guest::records::read_leaf_shift();'))
    print('reims_leaf_page: the leaf page is a setting')


if __name__ == '__main__':
    main()
