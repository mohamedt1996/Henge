#!/usr/bin/env python3
"""build.py OUT.dylib [--clang clang] [--lld ld64.lld]: the shader compiler plugin (plugin.c) for iPadOS, arm64e, on Linux.

Any clang and LLVM's ld64.lld do (Ubuntu: clang lld). ld64.lld knows arm64 but not arm64e, so the dylib is linked for arm64 and
then made arm64e here: the CPU subtype, and the pointers dyld fills in, whose encoding differs. The code needs no change: it holds
no signed pointer, and dyld gives an arm64e image a plain pointer where the slot asks for one. The ad hoc signature is made anew.
Prints the CDHash, which the kernel's trust cache has to hold (addon.py)."""
import argparse
import hashlib
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

NAME = 'libAppleParavirtCompilerPluginIOGPUFamily.dylib'
INSTALL = '/System/Library/Extensions/AppleParavirtGPUMetalIOGPUFamily.bundle/' + NAME
SYSTEM = """--- !tapi-tbd
tbd-version: 4
targets: [ arm64-ios ]
install-name: '/usr/lib/libSystem.B.dylib'
exports:
  - targets: [ arm64-ios ]
    symbols: [ _malloc, _calloc, _free, _memcpy, dyld_stub_binder ]
...
"""


def commands(d):
    at = 32
    for _ in range(struct.unpack_from('<I', d, 16)[0]):
        cmd, size = struct.unpack_from('<II', d, at)
        yield cmd, at
        at += size


def linkedit(d, want):
    return next(struct.unpack_from('<II', d, at + 8) for cmd, at in commands(d) if cmd == want)


def to_arm64e(d):
    """CPU subtype, and every chained pointer from DYLD_CHAINED_PTR_64(_OFFSET) to DYLD_CHAINED_PTR_ARM64E_USERLAND24."""
    struct.pack_into('<I', d, 8, 0x80000002)
    fix = linkedit(d, 0x80000034)[0]
    starts = fix + struct.unpack_from('<I', d, fix + 4)[0]
    slots = 0
    for i in range(struct.unpack_from('<I', d, starts)[0]):
        off = struct.unpack_from('<I', d, starts + 4 + 4 * i)[0]
        if not off:
            continue
        seg = starts + off
        page, form, base = struct.unpack_from('<HHQ', d, seg + 4)
        assert form in (2, 6), form
        struct.pack_into('<H', d, seg + 6, 12)
        for p, first in enumerate(struct.unpack_from('<%dH' % struct.unpack_from('<H', d, seg + 20)[0], d, seg + 22)):
            at = base + p * page + first
            while first != 0xffff:
                v = struct.unpack_from('<Q', d, at)[0]
                assert v >> 63, 'a pointer into the plugin itself: plugin.c must have none'
                step = (v >> 51 & 0xfff) * 4
                assert step % 8 == 0 and not v >> 24 & 0xff
                struct.pack_into('<Q', d, at, v & 0xffffff | step // 8 << 51 | 1 << 62)
                slots += 1
                if not step:
                    break
                at += step
    return slots


def sign(d):
    """The linker's ad hoc CodeDirectory, its page hashes made again. Returns the CDHash."""
    blob = linkedit(d, 0x1d)[0]
    cd = blob + struct.unpack_from('>I', d, blob + 16)[0]
    assert struct.unpack_from('>I', d, cd)[0] == 0xfade0c02
    size, _, _, hashes, _, _, n, limit = struct.unpack_from('>8I', d, cd + 4)
    assert d[cd + 36] == 32 and d[cd + 37] == 2
    struct.pack_into('>I', d, cd + 12, 2)  # adhoc
    page = 1 << d[cd + 39]
    for i in range(n):
        d[cd + hashes + 32 * i:cd + hashes + 32 * i + 32] = hashlib.sha256(d[i * page:min(limit, (i + 1) * page)]).digest()
    return hashlib.sha256(d[cd:cd + size]).digest()[:20]


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument('out', type=Path)
    a.add_argument('--clang', default='clang')
    a.add_argument('--lld', default=shutil.which('ld64.lld') or shutil.which('ld64.lld-18') or 'ld64.lld')
    a = a.parse_args()
    with tempfile.TemporaryDirectory() as t:
        t = Path(t)
        (t / 'libSystem.tbd').write_text(SYSTEM)
        subprocess.run([a.clang, '--target=arm64-apple-ios26.1', '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-ffreestanding',
                        '-fno-stack-protector', '-fvisibility=hidden', '-c', Path(__file__).with_name('plugin.c'), '-o', t / 'p.o'], check=True)
        subprocess.run([a.lld, '-arch', 'arm64', '-platform_version', 'ios', '26.1', '26.1', '-dylib', '-undefined', 'dynamic_lookup',
                        '-fixup_chains', '-no_encryption', '-adhoc_codesign', '-install_name', INSTALL, '-o', t / NAME, t / 'p.o',
                        t / 'libSystem.tbd'], check=True)
        d = bytearray((t / NAME).read_bytes())
    slots = to_arm64e(d)
    cdhash = sign(d)
    a.out.write_bytes(d)
    a.out.chmod(0o755)
    print(f'{a.out}: {len(d)} bytes, {slots} imports, CDHash {cdhash.hex()}')


if __name__ == '__main__':
    sys.exit(main())
