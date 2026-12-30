#!/usr/bin/env python3
"""addon.py --bundle APPLE.bundle --plugin PLUGIN.dylib --output ADDON.bin --trust TRUST.json [--wallpaper DIR]

The user's half of the iPad's 3D driver, for `unixnu build payload --gpu-addon`: Apple's Metal driver (fetch.py) with our shader
compiler plugin (plugin/build.py) in it. The kernel writes the files to /private/var/ngpu/addons on the Data volume at boot and
shows them in /System/Library/Extensions, where Metal looks (boot argument sheng-gpu-addon=1; the sealed system stays as it is).

TRUST.json has the CDHashes of both, for `build-droidvm-trust.py --owner`: the kernel runs only code its trust caches name.
--wallpaper adds wallpaper.py's folders. ADDON.bin holds Apple's files: never publish it."""
import argparse
import hashlib
import json
import struct
import zlib
from pathlib import Path

BUNDLE = 'AppleParavirtGPUMetalIOGPUFamily.bundle'
DRIVER = 'AppleParavirtGPUMetalIOGPUFamily'
PLUGIN = 'libAppleParavirtCompilerPluginIOGPUFamily.dylib'


def cdhash(data):
    """The CDHash the kernel takes: of the strongest CodeDirectory (SHA-256 here), its first 20 bytes."""
    at, best = 32, None
    for _ in range(struct.unpack_from('<I', data, 16)[0]):
        cmd, size, offset = struct.unpack_from('<III', data, at)
        if cmd == 0x1d:
            magic, _, count = struct.unpack_from('>III', data, offset)
            assert magic == 0xfade0cc0
            for i in range(count):
                cd = offset + struct.unpack_from('>II', data, offset + 12 + 8 * i)[1]
                magic, length = struct.unpack_from('>II', data, cd)
                if magic == 0xfade0c02 and data[cd + 37] == 2:
                    best = hashlib.sha256(data[cd:cd + length]).digest()[:20]
        at += size
    assert best, 'no SHA-256 signature'
    return best.hex()


def pad(b):
    return b + bytes(-len(b) % 8)


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ('bundle', 'plugin', 'output', 'trust'):
        a.add_argument('--' + name, type=Path, required=True)
    a.add_argument('--wallpaper', type=Path)
    a = a.parse_args()
    files = {str(p.relative_to(a.bundle)): p.read_bytes() for p in sorted(a.bundle.rglob('*')) if p.is_file()}
    assert {DRIVER, 'Info.plist'} <= files.keys(), f'{a.bundle} is not whole (fetch.py)'
    files[PLUGIN] = a.plugin.read_bytes()
    # The layout of UniXNU's scripts/make-gpu-addon.py ("NGPUADD2").
    out = b''
    whole = {f'addons/{BUNDLE}/{name}': body for name, body in files.items()}
    if a.wallpaper:
        extra = {p.relative_to(a.wallpaper).as_posix(): p.read_bytes() for p in sorted(a.wallpaper.rglob('*')) if p.is_file()}
        assert extra and all(n.startswith(('wallpaper/', 'wallpaper-floating/')) for n in extra), f'{a.wallpaper} is not wallpaper.py\'s'
        whole.update(extra)
    for name, body in whole.items():
        path = name.encode() + b'\0'
        packed = zlib.compress(body, 9)
        out += struct.pack('<IIQQ', len(path), 0o755 if name.endswith((f'/{DRIVER}', f'/{PLUGIN}')) else 0o644, len(body), len(packed)) + pad(path) + pad(packed)
    a.output.write_bytes(b'NGPUADD2' + struct.pack('<IIQ', len(whole), 0, 24 + len(out)) + out)
    hashes = sorted(cdhash(files[n]) for n in (DRIVER, PLUGIN))
    a.trust.write_text(json.dumps({'cdhashes': hashes}, indent=2) + '\n')
    print(f'{a.output}: {len(whole)} files, {24 + len(out)} bytes; trust {hashes}')


if __name__ == '__main__':
    main()
