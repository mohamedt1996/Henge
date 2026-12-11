#!/usr/bin/env python3
"""Dump the Objective-C metadata of images in a split dyld shared cache as JSON.

dsc_objc.py CACHE_DIR dump IMAGE_PATH [OUT.json]
dsc_objc.py CACHE_DIR dumpall OUTDIR [--only SUBSTR]...

Per image: classes (exported ones), categories, protocols; each with methods (selector, type encoding;
protocols with extended encodings), adopted protocols and properties (name, attribute string).
"""
import json, os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from dsc_stubs import Cache, MachO, LC_SEGMENT_64

MASK34 = (1 << 34) - 1


class ObjC:
    def __init__(self, cache):
        self.c = cache
        h = cache.main
        self.base = struct.unpack_from('<Q', h, 224)[0]           # sharedRegionStart
        oo, osz = struct.unpack_from('<QQ', h, 0x1d0) if False else (None, None)
        # objcOptsOffset sits after imagesOffset/imagesCount/cacheSubType in the header
        off = 0x1c0 + 4 + 4 + 4 + 4                              # imagesOffset, imagesCount, cacheSubType, pad
        self.objc_opt_off = struct.unpack_from('<Q', h, off)[0]
        hdr = cache.read(self.base + self.objc_opt_off, 64)
        ver, flags = struct.unpack_from('<II', hdr, 0)
        self.relsel = self.base + struct.unpack_from('<q', hdr, 48)[0]
        # image index (as list-of-lists entries carry it) -> mach header address
        hro = self.base + struct.unpack_from('<Q', hdr, 8)[0]
        cnt, ent = struct.unpack('<II', cache.read(hro, 8))
        self.hdr_by_index = []
        for i in range(cnt):
            e = hro + 8 + i * ent
            self.hdr_by_index.append(e + struct.unpack('<q', cache.read(e, 8))[0])
        self.only_mh = None      # when set, list-of-lists entries from other images are skipped
        self.str_cache = {}

    def ptr(self, vm):
        raw = struct.unpack('<Q', self.c.read(vm, 8))[0]
        if raw == 0:
            return 0
        return self.base + (raw & MASK34)

    def u32(self, vm):
        return struct.unpack('<I', self.c.read(vm, 4))[0]

    def i32(self, vm):
        return struct.unpack('<i', self.c.read(vm, 4))[0]

    def cstr(self, vm):
        if not vm:
            return None
        s = self.str_cache.get(vm)
        if s is None:
            b = self.c.read(vm, 512)
            n = b.find(b'\0')
            while n < 0 and len(b) < 65536:
                nb = self.c.read(vm, len(b) * 2)
                if len(nb) <= len(b):
                    break
                b = nb
                n = b.find(b'\0')
            if n < 0:
                n = len(b)
            s = b[:n].decode('utf-8', 'replace')
            self.str_cache[vm] = s
        return s

    def lists(self, vm):
        """A list pointer with bit 0 set is a list of lists (the cache builder's merged categories)."""
        if not vm:
            return []
        if not vm & 1:
            return [vm]
        vm &= ~1
        ent, count = struct.unpack('<II', self.c.read(vm, 8))
        out = []
        for i in range(count):
            e = vm + 8 + i * (ent or 8)
            raw = struct.unpack('<Q', self.c.read(e, 8))[0]
            index = raw & 0xffff
            off = raw >> 16
            if off & (1 << 47):
                off -= 1 << 48
            if self.only_mh is not None and index < len(self.hdr_by_index) and self.hdr_by_index[index] != self.only_mh:
                continue
            out.append(e + off)
        return out

    def methods(self, vm):
        out = []
        for l in self.lists(vm):
            out += self._methods(l)
        return out

    def _methods(self, vm):
        if not vm:
            return []
        flags_ent, count = struct.unpack('<II', self.c.read(vm, 8))
        out = []
        if count > 20000:
            raise ValueError(f'bad method list at {vm:#x}')
        if flags_ent & 0x80000000:          # small (relative) method list
            ent = flags_ent & 0xfffc
            direct = bool(flags_ent & 0x40000000)
            for i in range(count):
                e = vm + 8 + i * ent
                no, to = struct.unpack('<ii', self.c.read(e, 8))
                if direct:
                    sel = self.cstr(self.relsel + no)
                else:
                    sel = self.cstr(self.ptr(e + no))
                # flag 0x20000000: types are offsets from the same base as the selectors
                types = (self.cstr(self.relsel + to) if flags_ent & 0x20000000 else self.cstr(e + 4 + to)) if to else ''
                out.append([sel, types])
        else:
            ent = flags_ent & 0xfffc or 24
            for i in range(count):
                e = vm + 8 + i * ent
                out.append([self.cstr(self.ptr(e)), self.cstr(self.ptr(e + 8))])
        return out

    def props(self, vm):
        out = []
        for l in self.lists(vm):
            out += self._props(l)
        return out

    def _props(self, vm):
        if not vm:
            return []
        ent, count = struct.unpack('<II', self.c.read(vm, 8))
        ent = ent or 16
        if count > 20000:
            raise ValueError('bad property list')
        return [[self.cstr(self.ptr(vm + 8 + i * ent)), self.cstr(self.ptr(vm + 16 + i * ent))] for i in range(count)]

    def protolist(self, vm):
        out = []
        for l in self.lists(vm):
            out += self._protolist(l)
        return out

    def _protolist(self, vm):
        if not vm:
            return []
        count = struct.unpack('<Q', self.c.read(vm, 8))[0]
        if count > 5000:
            raise ValueError('bad protocol list')
        return [self.ptr(vm + 8 + 8 * i) for i in range(count)]

    def protocol(self, vm):
        f = [self.ptr(vm + 8 * i) for i in range(8)]
        name = self.cstr(f[1])
        size, flags = struct.unpack('<II', self.c.read(vm + 64, 8))
        ext = self.ptr(vm + 72) if size >= 80 else 0
        groups = {}
        allm = []
        for key, lp in (('inst', f[3]), ('class', f[4]), ('opt_inst', f[5]), ('opt_class', f[6])):
            ms = self.methods(lp)
            groups[key] = ms
            allm += ms
        # extended method types: one per method, in that order
        if ext:
            for i, m in enumerate(allm):
                t = self.cstr(self.ptr(ext + 8 * i))
                if t:
                    m[1] = t
        classprops = self.props(self.ptr(vm + 88)) if size >= 96 else []
        return {'name': name, 'protocols': [self.cstr(self.ptr(p + 8)) for p in self.protolist(f[2])],
                'methods': groups, 'props': self.props(f[7]), 'class_props': classprops}

    def class_ro(self, cls):
        data = self.ptr(cls + 32) & ~7
        return data

    def klass(self, cls):
        ro = self.class_ro(cls)
        flags = self.u32(ro)
        name = self.cstr(self.ptr(ro + 24))
        sup = self.ptr(cls + 8)
        supname = None
        if sup:
            supname = self.cstr(self.ptr(self.class_ro(sup) + 24))
        meta = self.ptr(cls)
        mro = self.class_ro(meta)
        return {'name': name, 'super': supname, 'flags': flags,
                'methods': self.methods(self.ptr(ro + 32)), 'class_methods': self.methods(self.ptr(mro + 32)),
                'protocols': [self.cstr(self.ptr(p + 8)) for p in self.protolist(self.ptr(ro + 40))],
                'props': self.props(self.ptr(ro + 64)), 'class_props': self.props(self.ptr(mro + 64))}

    def category(self, cat):
        f = [self.ptr(cat + 8 * i) for i in range(7)]
        cls = f[1]
        clsname = self.cstr(self.ptr(self.class_ro(cls) + 24)) if cls else None
        return {'name': self.cstr(f[0]), 'class': clsname, 'methods': self.methods(f[2]),
                'class_methods': self.methods(f[3]),
                'protocols': [self.cstr(self.ptr(p + 8)) for p in self.protolist(f[4])],
                'props': self.props(f[5]), 'class_props': self.props(f[6])}


def sections(m, addr):
    hdr = m.cache.read(addr, 32)
    ncmds, sizecmds = struct.unpack_from('<II', hdr, 16)
    lc = m.cache.read(addr + 32, sizecmds)
    out = {}
    i = 0
    for _ in range(ncmds):
        cmd, size = struct.unpack_from('<II', lc, i)
        if cmd == LC_SEGMENT_64:
            nsects = struct.unpack_from('<I', lc, i + 64)[0]
            for s in range(nsects):
                so = i + 72 + 80 * s
                sect = lc[so:so + 16].rstrip(b'\0').decode()
                a, sz = struct.unpack_from('<QQ', lc, so + 32)
                out[sect] = (a, sz)
        i += size
    return out


def dump(cache, oc, path, addr):
    m = MachO(cache, addr)
    oc.only_mh = addr
    secs = sections(m, addr)
    exported = set()
    for n, fl in m.exports():
        if n.startswith('_OBJC_CLASS_$_'):
            exported.add(n[len('_OBJC_CLASS_$_'):])
    res = {'image': path, 'install_name': m.id[0] if m.id else path, 'deps': m.deps,
           'exported_classes': sorted(exported), 'classes': [], 'categories': [], 'protocols': []}
    if '__objc_classlist' in secs:
        a, sz = secs['__objc_classlist']
        for i in range(sz // 8):
            try:
                k = oc.klass(oc.ptr(a + 8 * i))
            except Exception as e:
                continue
            k['exported'] = k['name'] in exported
            res['classes'].append(k)
    if '__objc_catlist' in secs:
        a, sz = secs['__objc_catlist']
        for i in range(sz // 8):
            try:
                res['categories'].append(oc.category(oc.ptr(a + 8 * i)))
            except Exception:
                continue
    if '__objc_protolist' in secs:
        a, sz = secs['__objc_protolist']
        for i in range(sz // 8):
            try:
                res['protocols'].append(oc.protocol(oc.ptr(a + 8 * i)))
            except Exception:
                continue
    return res


def main():
    cache = Cache(sys.argv[1])
    oc = ObjC(cache)
    cmd = sys.argv[2]
    paths = dict(cache.images)
    if cmd == 'dump':
        r = dump(cache, oc, sys.argv[3], paths[sys.argv[3]])
        out = json.dumps(r, indent=1)
        if len(sys.argv) > 4:
            open(sys.argv[4], 'w').write(out)
        else:
            print(out)
    elif cmd == 'dumpall':
        outdir = sys.argv[3]
        only = [sys.argv[i + 1] for i, a in enumerate(sys.argv) if a == '--only']
        n = 0
        import signal
        def alarm(*_):
            raise TimeoutError('too slow')
        signal.signal(signal.SIGALRM, alarm)
        for p, a in cache.images:
            if only and not any(o in p for o in only):
                continue
            try:
                signal.alarm(60)
                r = dump(cache, oc, p, a)
                signal.alarm(0)
            except Exception as e:
                signal.alarm(0)
                print(f'{p}: {e}', file=sys.stderr)
                continue
            if not (r['classes'] or r['categories'] or r['protocols']):
                continue
            dst = os.path.join(outdir, p.lstrip('/') + '.objc.json')
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            json.dump(r, open(dst, 'w'))
            n += 1
        print(f'{n} images with ObjC metadata written to {outdir}')


if __name__ == '__main__':
    main()
