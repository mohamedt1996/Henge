#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Graphics: rgfx. The device's region (BAR 2) in memory Henge gives it, not a memfd of the library's.

On Gunyah the Mac's memory and BAR 2 must be pages the hypervisor can share with the VM: Henge's
reserved memory (2 MB pages, android/henge-reserve). Henge names a descriptor of it and an offset in
HENGE_RGFX_REGION_FD ("fd:offset"); the region is a shared mapping of those bytes, registered in the
backing table as the library's memfd would be. Without the variable the library makes its own.
"""
import pathlib, sys

p = pathlib.Path(sys.argv[1]) / 'crates/reims-vgpu-vulkan/src/os/linux/vm.rs'
s = p.read_text()
old = '''            let backing = Backing {
                file: memfd(length).ok()?,
                offset: 0,
            };
            let first = file(None, length, &backing, VmProt::READ | VmProt::WRITE).ok()?;'''
new = '''            let henge = henge_region_fd();
            let given = henge.is_some();
            let backing = match henge {
                Some((file, offset)) => Backing { file, offset },
                None => Backing {
                    file: memfd(length).ok()?,
                    offset: 0,
                },
            };
            let first = file(None, length, &backing, VmProt::READ | VmProt::WRITE).ok()?;
            if given {
                // Henge's memory holds what it held: the region starts zeroed, as a memfd does.
                // SAFETY: the mapping just made, `length` bytes, read and write.
                unsafe { std::ptr::write_bytes(ptr(first).cast::<u8>(), 0, length.to_usize()) };
            }'''
if 'henge_region_fd' not in s:
    assert s.count(old) == 1, 'region_fd: RegionMemory::new changed'
    s = s.replace(old, new)
    s += '''
/// Henge's memory for the region (android/gpu/rgfx/region_fd.py): HENGE_RGFX_REGION_FD, "fd:offset",
/// a descriptor of its reserved memory, duplicated, and the region's first byte in it.
/// Once: the first region the process makes is the device's (the pool, which takes the same memory type, is off).
fn henge_region_fd() -> Option<(Arc<OwnedFd>, u64)> {
    static TAKEN: std::sync::atomic::AtomicBool = std::sync::atomic::AtomicBool::new(false);
    let v = std::env::var("HENGE_RGFX_REGION_FD").ok()?;
    if TAKEN.swap(true, std::sync::atomic::Ordering::AcqRel) {
        return None;
    }
    let (fd, offset) = v.split_once(':')?;
    let fd: i32 = fd.trim().parse().ok()?;
    let offset: u64 = offset.trim().parse().ok()?;
    // SAFETY: a descriptor Henge keeps open; the duplicate is ours.
    let raw = unsafe { libc::fcntl(fd, libc::F_DUPFD_CLOEXEC, 0) };
    if raw < 0 {
        eprintln!("reims-vgpu: HENGE_RGFX_REGION_FD {v}: {}", std::io::Error::last_os_error());
        return None;
    }
    // SAFETY: a descriptor just made, owned from here on.
    Some((Arc::new(unsafe { OwnedFd::from_raw_fd(raw) }), offset))
}
'''
    p.write_text(s)
print('region_fd: the region takes HENGE_RGFX_REGION_FD')
