#!/usr/bin/env python3
"""Read a split dyld shared cache and write link stand-ins for its images.

dsc_stubs.py CACHE_DIR list                 list image paths
dsc_stubs.py CACHE_DIR exports PATH         print one image's exported names
dsc_stubs.py CACHE_DIR emit OUTDIR [--only SUBSTR]...
    For every image, write OUTDIR/<image path>.s (one global label per export,
    re-exports flattened) and OUTDIR/<image path>.json (install name, versions).
"""
import json, mmap, os, struct, sys

LC_SEGMENT_64 = 0x19
LC_ID_DYLIB = 0xD
LC_DYLD_INFO_ONLY = 0x80000022
LC_DYLD_EXPORTS_TRIE = 0x80000033
LC_REEXPORT_DYLIB = 0x8000001F
LC_LOAD_DYLIB = 0xC
LC_LOAD_WEAK_DYLIB = 0x80000018
LC_LOAD_UPWARD_DYLIB = 0x80000023


class Cache:
    def __init__(self, cachedir, name='dyld_shared_cache_arm64e'):
        self.maps = []          # (vmaddr, size, mm, fileoff)
        self.files = []
        for fn in sorted(os.listdir(cachedir)):
            if not fn.startswith(name) or fn.endswith(('.atlas', '.map', '.symbols')):
                continue
            f = open(os.path.join(cachedir, fn), 'rb')
            if os.fstat(f.fileno()).st_size == 0:
                continue
            mm = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
            self.files.append((fn, mm))
            mo, mc = struct.unpack_from('<II', mm, 16)
            for i in range(mc):
                addr, size, off, _, _ = struct.unpack_from('<QQQII', mm, mo + 32 * i)
                self.maps.append((addr, size, mm, off))
            if fn == name:
                self.main = mm
        self.maps.sort(key=lambda m: m[0])
        mm = self.main
        mo = struct.unpack_from('<I', mm, 16)[0]
        if mo >= 0x1c8:
            io, ic = struct.unpack_from('<II', mm, 0x1c0)
        else:
            io, ic = struct.unpack_from('<II', mm, 24)
        self.images = []
        for i in range(ic):
            addr, _, _, poff, _ = struct.unpack_from('<QQQII', mm, io + 32 * i)
            path = mm[poff:mm.find(b'\0', poff)].decode()
            self.images.append((path, addr))

    def read(self, vm, n):
        for addr, size, mm, off in self.maps:
            if addr <= vm < addr + size:
                o = off + vm - addr
                return mm[o:o + n]
        raise KeyError(hex(vm))

    def image(self, path):
        for p, a in self.images:
            if p == path:
                return MachO(self, a)
        raise KeyError(path)


def uleb(b, i):
    r = s = 0
    while True:
        c = b[i]; i += 1
        r |= (c & 0x7f) << s; s += 7
        if c < 0x80:
            return r, i


class MachO:
    def __init__(self, cache, addr):
        self.cache = cache
        hdr = cache.read(addr, 32)
        magic, cpu, sub, ftype, ncmds, sizecmds = struct.unpack_from('<IiiIII', hdr)
        assert magic == 0xFEEDFACF, hex(magic)
        self.cpu, self.sub = cpu, sub
        lc = cache.read(addr + 32, sizecmds)
        self.segs, self.deps, self.reexports = {}, [], []
        self.id = None
        self.trie = None
        i = 0
        for _ in range(ncmds):
            cmd, size = struct.unpack_from('<II', lc, i)
            if cmd == LC_SEGMENT_64:
                name = lc[i + 8:i + 24].rstrip(b'\0').decode()
                vm, vs, fo, fs = struct.unpack_from('<QQQQ', lc, i + 24)
                self.segs[name] = (vm, vs, fo, fs)
            elif cmd in (LC_ID_DYLIB, LC_LOAD_DYLIB, LC_LOAD_WEAK_DYLIB, LC_REEXPORT_DYLIB, LC_LOAD_UPWARD_DYLIB):
                no, ts, cur, compat = struct.unpack_from('<IIII', lc, i + 8)
                nm = lc[i + no:lc.find(b'\0', i + no)].decode()
                if cmd == LC_ID_DYLIB:
                    self.id = (nm, cur, compat)
                else:
                    self.deps.append(nm)
                    if cmd == LC_REEXPORT_DYLIB:
                        self.reexports.append(nm)
            elif cmd == LC_DYLD_EXPORTS_TRIE:
                self.trie = struct.unpack_from('<II', lc, i + 8)
            elif cmd == LC_DYLD_INFO_ONLY and self.trie is None:
                off, sz = struct.unpack_from('<II', lc, i + 40)
                if sz:
                    self.trie = (off, sz)
            i += size

    def exports(self):
        """Yield (name, flags) for every exported name; re-exports included."""
        if not self.trie:
            return
        off, size = self.trie
        vm, _, fo, _ = self.segs['__LINKEDIT']
        data = self.cache.read(vm + off - fo, size)
        stack = [(0, b'')]
        seen = set()
        while stack:
            node, prefix = stack.pop()
            if node in seen:
                continue
            seen.add(node)
            tsize, i = uleb(data, node)
            if tsize:
                flags, _ = uleb(data, i)
                yield prefix.decode('utf-8', 'replace'), flags
            i += tsize
            count = data[i]; i += 1
            for _ in range(count):
                e = data.index(b'\0', i)
                edge = data[i:e]; i = e + 1
                child, i = uleb(data, i)
                stack.append((child, prefix + edge))


def ver(v):
    return f'{v >> 16}.{(v >> 8) & 0xff}.{v & 0xff}'


def emit(cache, outdir, only):
    done = 0
    for path, addr in cache.images:
        if only and not any(o in path for o in only):
            continue
        m = MachO(cache, addr)
        if not m.id:
            continue
        names = {}
        for name, flags in m.exports():
            if name.startswith('$ld$'):
                continue
            names[name] = flags
        dst = os.path.join(outdir, path.lstrip('/'))
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        with open(dst + '.s', 'w') as f:
            f.write('\t.section __TEXT,__text,regular,pure_instructions\n')
            tls = []
            for name in sorted(names):
                flags = names[name]
                if flags & 3 == 1:
                    tls.append(name)
                    continue
                q = '"' + name.replace('\\', '\\\\').replace('"', '\\"') + '"'
                f.write(f'\t.globl {q}\n')
                if flags & 4:
                    f.write(f'\t.weak_definition {q}\n')
                f.write(f'\t.p2align 2\n{q}:\n\tbrk #1\n')
            if tls:
                f.write('\t.text\n\t.p2align 2\n__tlv_bootstrap:\n\tbrk #1\n')
            for name in tls:
                q = '"' + name + '"'
                f.write('\t.section __DATA,__thread_vars,thread_local_variables\n')
                f.write(f'\t.globl {q}\n{q}:\n\t.quad __tlv_bootstrap\n\t.quad 0\n\t.quad "{name}$tlv$init"\n')
                f.write(f'\t.tbss "{name}$tlv$init",8,3\n')
        json.dump({'install_name': m.id[0], 'current': ver(m.id[1]), 'compat': ver(m.id[2]),
                   'reexports': m.reexports, 'deps': m.deps, 'exports': len(names)},
                  open(dst + '.json', 'w'))
        done += 1
    print(f'{done} images written to {outdir}')


def main():
    cache = Cache(sys.argv[1])
    cmd = sys.argv[2]
    if cmd == 'list':
        for p, _ in cache.images:
            print(p)
    elif cmd == 'exports':
        m = cache.image(sys.argv[3])
        print('id', m.id, 'reexports', m.reexports, file=sys.stderr)
        for n, fl in sorted(m.exports()):
            print(f'{fl:#x} {n}')
    elif cmd == 'emit':
        only = [sys.argv[i + 1] for i, a in enumerate(sys.argv) if a == '--only']
        emit(cache, sys.argv[3], only)


if __name__ == '__main__':
    main()
