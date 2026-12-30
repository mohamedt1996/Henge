#!/usr/bin/env python3
"""fetch.py DIR: Apple's virtual GPU driver, from Apple.

Its two halves are in the cloudOS 27.2 (24B115) image Apple serves for Private Cloud Compute research. Only the members needed
are downloaded (650 MB; 2.1 GB of disk while it runs, 45 MB after):

  DIR/kernelcache                                    kexts.py's --source
  DIR/AppleParavirtGPUMetalIOGPUFamily.bundle/       the Metal driver, addon.py's --bundle

Both are checked against the digests below. They are Apple's: they stay in the workspace, never in the repository or a release.
Needs python3-cryptography and liblzfse (the toolchain's, or --lzfse FILE)."""
import argparse
import ctypes
import hashlib
import os
import re
import shutil
import struct
import subprocess
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools'))
import aea_decrypt
import apfs_read

URL = ('https://updates.cdn-apple.com/private-cloud-compute/'
       'b89f64746b914cd641d7d6906c21fbd3a1e932953d7e09ac583c643503bb4056')
KERNEL = 'kernelcache.research.vresearch101'
SYSTEM = '141-09674-223.dmg.aea'
BUNDLE = 'AppleParavirtGPUMetalIOGPUFamily.bundle'
SHA256 = {'kernelcache': '96d359062522e3d625fdb149583a039e53854bd52da7c279533f31c3e9390f6c',
          BUNDLE + '/AppleParavirtGPUMetalIOGPUFamily': 'dff25b3b09f065bf24908459c8dffb6bb854d34ea1586292a26e3f316af247e9'}


def curl(first, count, out=None):
    command = ['curl', '-sSfL', '--retry', '8', '--retry-all-errors', '-r', f'{first}-{first + count - 1}', URL]
    if out:
        subprocess.run([*command, '-o', out], check=True)
        return None
    return subprocess.run(command, check=True, capture_output=True).stdout


def directory():
    """{name: (method, compressed, header offset)} of the remote zip."""
    head = subprocess.run(['curl', '-sSfIL', URL], check=True, capture_output=True, text=True).stdout
    size = int(re.findall(r'(?im)^content-length: (\d+)', head)[-1])
    tail = curl(size - 70000, 70000)
    count, length, start = struct.unpack_from('<HII', tail, tail.rindex(b'PK\5\6') + 10)
    z64 = tail.rfind(b'PK\6\6')
    if z64 >= 0:
        count, length, start = struct.unpack_from('<QQQ', tail, z64 + 32)
    d, at, out = curl(start, length), 0, {}
    for _ in range(count):
        method, packed, size, nl, xl, cl, offset = struct.unpack_from('<10xH8xIIHHH8xI', d, at)
        name, x = d[at + 46:at + 46 + nl].decode(), d[at + 46 + nl:at + 46 + nl + xl]
        while len(x) >= 4:
            tag, n = struct.unpack_from('<HH', x)
            if tag == 1:
                wide = list(struct.unpack_from('<%dQ' % (n // 8), x, 4))
                size = wide.pop(0) if size == 0xffffffff else size
                packed = wide.pop(0) if packed == 0xffffffff else packed
                offset = wide.pop(0) if offset == 0xffffffff else offset
            x = x[4 + n:]
        out[os.path.basename(name)] = (method, packed, offset)
        at += 46 + nl + xl + cl
    return out


def member(files, name, out):
    method, packed, offset = files[name]
    nl, xl = struct.unpack('<HH', curl(offset, 30)[26:30])
    print(f'{name}: {packed >> 20} MB', flush=True)
    curl(offset + 30 + nl + xl, packed, out)
    if method:
        raw = Path(str(out) + '.raw')
        inflate = zlib.decompressobj(-15)
        with open(out, 'rb') as f, open(raw, 'wb') as g:
            while block := f.read(1 << 24):
                g.write(inflate.decompress(block))
        raw.replace(out)


def lzfse(data, library):
    lib = ctypes.CDLL(library)
    lib.lzfse_decode_buffer.restype = ctypes.c_size_t
    lib.lzfse_decode_buffer.argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.c_char_p, ctypes.c_size_t, ctypes.c_void_p]
    out = ctypes.create_string_buffer(200 << 20)
    n = lib.lzfse_decode_buffer(out, len(out), data, len(data), None)
    return ctypes.string_at(out, n)


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument('dir', type=Path)
    a.add_argument('--lzfse', default='/opt/unixnu-linux/lib/liblzfse.so')
    a.add_argument('-j', '--jobs', type=int, default=os.cpu_count() or 4)
    a = a.parse_args()
    d = a.dir
    good = lambda: all((d / n).is_file() and hashlib.sha256((d / n).read_bytes()).hexdigest() == h for n, h in SHA256.items())
    if good():
        return print(f'{d}: already there')
    work = d / 'work'
    work.mkdir(parents=True, exist_ok=True)
    files = directory()
    member(files, KERNEL, work / 'kc.im4p')
    data = (work / 'kc.im4p').read_bytes()
    (d / 'kernelcache').write_bytes(lzfse(data[data.index(b'bvx'):], a.lzfse))
    member(files, SYSTEM, work / 'os.aea')
    aea = str(work / 'os.aea')  # the key is in the archive's own header
    aea_decrypt.decrypt(aea, str(work / 'os.dmg'), aea_decrypt.symmetric_key(aea, None), a.jobs)
    (work / 'os.aea').unlink()
    shutil.rmtree(d / BUNDLE, ignore_errors=True)
    apfs_read.Volume(apfs_read.Image(str(work / 'os.dmg')), 0).extract('System/Library/Extensions/' + BUNDLE, str(d))
    if not good():
        sys.exit(f'{d}: not the files this was written for (kept in {work} for a look)')
    shutil.rmtree(work)
    print(f'{d}: ok')


if __name__ == '__main__':
    main()
