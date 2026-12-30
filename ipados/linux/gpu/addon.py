#!/usr/bin/env python3
"""addon.py --bundle APPLE.bundle --plugin PLUGIN.dylib --output ADDON.bin --trust TRUST.json

The user's half of the iPad's 3D driver, for `unixnu build payload --gpu-addon`: Apple's Metal driver (fetch.py) with our shader
compiler plugin (plugin/build.py) in it. The kernel writes the files to /private/var/ngpu/addons on the Data volume at boot and
shows them in /System/Library/Extensions, where Metal looks (boot argument sheng-gpu-addon=1; the sealed system stays as it is).

TRUST.json has the CDHashes of both, for `build-droidvm-trust.py --owner`: the kernel runs only code its trust caches name.
ADDON.bin holds Apple's file: never publish it."""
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
    a = a.parse_args()
    files = {str(p.relative_to(a.bundle)): p.read_bytes() for p in sorted(a.bundle.rglob('*')) if p.is_file()}
    assert {DRIVER, 'Info.plist'} <= files.keys(), f'{a.bundle} is not whole (fetch.py)'
    files[PLUGIN] = a.plugin.read_bytes()
    # The layout of UniXNU's scripts/make-gpu-addon.py ("NGPUADD2").
    out = b''
    for name, body in files.items():
        path = f'addons/{BUNDLE}/{name}'.encode() + b'\0'
        packed = zlib.compress(body, 9)
        out += struct.pack('<IIQQ', len(path), 0o755 if name in (DRIVER, PLUGIN) else 0o644, len(body), len(packed)) + pad(path) + pad(packed)
    a.output.write_bytes(b'NGPUADD2' + struct.pack('<IIQ', len(files), 0, 24 + len(out)) + out)
    hashes = sorted(cdhash(files[n]) for n in (DRIVER, PLUGIN))
    a.trust.write_text(json.dumps({'cdhashes': hashes}, indent=2) + '\n')
    print(f'{a.output}: {len(files)} files, {24 + len(out)} bytes; trust {hashes}')


if __name__ == '__main__':
    main()
