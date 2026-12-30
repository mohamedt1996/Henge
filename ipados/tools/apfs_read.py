#!/usr/bin/env python3
"""Read-only APFS reader for unencrypted images (sealed or not): list volumes, list a directory, extract files.

  apfs_read.py IMAGE volumes
  apfs_read.py IMAGE ls VOLINDEX PATH
  apfs_read.py IMAGE get VOLINDEX PATH OUTDIR        (a file or a directory, recursively; regular files and symlinks)

Scans whole leaves of the file-system tree instead of searching by key, so hashed and unhashed names both work.
"""
import os
import struct
import sys
import zlib

OBJ_PHYSICAL = 0x40000000
BTNODE_ROOT, BTNODE_LEAF, BTNODE_FIXED = 1, 2, 4
T_INODE, T_XATTR, T_EXTENT, T_DREC = 3, 4, 8, 9
ROOT_DIR = 2


class Image:
    def __init__(self, path):
        self.f = open(path, 'rb')
        sb = self.read_at(0, 4096)
        if sb[32:36] != b'NXSB':
            raise SystemExit('not an APFS container')
        self.bs = struct.unpack_from('<I', sb, 36)[0]
        sb = self.latest_nx(sb)
        self.nx = sb
        self.omap = self.omap_tree(struct.unpack_from('<Q', sb, 160)[0])
        maxfs = struct.unpack_from('<I', sb, 180)[0]
        self.fs_oids = [o for o in struct.unpack_from(f'<{min(maxfs, 100)}Q', sb, 184) if o]

    def read_at(self, off, n):
        self.f.seek(off)
        return self.f.read(n)

    def block(self, paddr):
        return self.read_at(paddr * self.bs, self.bs)

    def latest_nx(self, sb):
        base, count = struct.unpack_from('<Q', sb, 112)[0], struct.unpack_from('<I', sb, 104)[0] & 0x7fffffff
        best, best_xid = sb, struct.unpack_from('<Q', sb, 16)[0]
        for i in range(count):
            b = self.block(base + i)
            if b[32:36] == b'NXSB' and struct.unpack_from('<I', b, 24)[0] & 0xffff == 1:
                xid = struct.unpack_from('<Q', b, 16)[0]
                if xid > best_xid:
                    best, best_xid = b, xid
        return best

    # B-trees ---------------------------------------------------------------------------------------------------------
    def node_entries(self, node):
        flags, level, nkeys = struct.unpack_from('<HHI', node, 32)
        toff, tlen = struct.unpack_from('<HH', node, 40)
        keys_start = 56 + toff + tlen
        vals_end = self.bs - (40 if flags & BTNODE_ROOT else 0)
        out = []
        for i in range(nkeys):
            if flags & BTNODE_FIXED:
                ko, vo = struct.unpack_from('<HH', node, 56 + toff + 4 * i)
                kl, vl = None, None
            else:
                ko, kl, vo, vl = struct.unpack_from('<HHHH', node, 56 + toff + 8 * i)
            key = node[keys_start + ko: keys_start + ko + (kl if kl is not None else 16)]
            val = node[vals_end - vo: vals_end - vo + (vl if vl is not None else 16)] if vo != 0xffff else b''
            out.append((key, val))
        return flags, level, out

    def walk(self, root_paddr, resolve=None, fixed_child=8):
        """Yield (key, value) of every leaf record. resolve maps a virtual child oid to a physical address."""
        stack = [root_paddr]
        while stack:
            node = self.block(stack.pop())
            flags, level, entries = self.node_entries(node)
            if flags & BTNODE_LEAF:
                yield from entries
            else:
                for key, val in reversed(entries):
                    child = struct.unpack_from('<Q', val, 0)[0]
                    stack.append(resolve(child) if resolve else child)

    def omap_tree(self, omap_paddr):
        omap = self.block(omap_paddr)
        tree = struct.unpack_from('<Q', omap, 48)[0]
        table = {}
        for key, val in self.walk(tree):
            oid, xid = struct.unpack_from('<QQ', key, 0)
            flags, size, paddr = struct.unpack_from('<IIQ', val, 0)
            if oid not in table or table[oid][0] < xid:
                table[oid] = (xid, paddr)
        return {oid: p for oid, (x, p) in table.items()}


class Volume:
    def __init__(self, img, index):
        self.img = img
        sb = img.block(img.omap[img.fs_oids[index]])
        if sb[32:36] != b'APSB':
            raise SystemExit('not a volume superblock')
        self.sb = sb
        self.incompat = struct.unpack_from('<Q', sb, 56)[0]
        self.name = sb[704:960].split(b'\0')[0].decode(errors='replace')
        self.omap = img.omap_tree(struct.unpack_from('<Q', sb, 128)[0])
        self.root_type = struct.unpack_from('<I', sb, 116)[0]
        self.root_oid = struct.unpack_from('<Q', sb, 136)[0]
        self.fext_oid = struct.unpack_from('<Q', sb, 1032)[0] if self.incompat & 0x20 else 0
        self.hashed = bool(self.incompat & 0x9)
        self.crypto = struct.unpack_from('<Q', sb, 264)[0] & 1 == 0   # APFS_FS_UNENCRYPTED is bit 0
        self._load()

    def _load(self):
        self.children = {}     # parent -> {name: (id, type)}
        self.inodes = {}       # id -> (mode, size, private_id, xattr names, raw)
        self.extents = {}      # private id -> [(logical, length, phys)]
        self.xattrs = {}       # id -> {name: value}
        physical = self.root_type & OBJ_PHYSICAL
        # In these sealed volumes an index node's child oid is stored relative to the tree's root oid.
        base = self.root_oid if self.incompat & 0x20 and not physical else 0
        resolve = None if physical else (lambda oid: self.omap[oid + base] if oid + base in self.omap else self.omap[oid])
        root = self.root_oid if physical else self.omap[self.root_oid]
        for key, val in self.img.walk(root, resolve):
            idt = struct.unpack_from('<Q', key, 0)[0]
            oid, typ = idt & 0x0fffffffffffffff, idt >> 60
            if typ == T_DREC:
                if self.hashed:
                    nlh = struct.unpack_from('<I', key, 8)[0]
                    name = key[12:12 + (nlh & 0x3ff)].rstrip(b'\0')
                else:
                    nl = struct.unpack_from('<H', key, 8)[0]
                    name = key[10:10 + nl].rstrip(b'\0')
                fid, _, dflags = struct.unpack_from('<QQH', val, 0)
                self.children.setdefault(oid, {})[name.decode(errors='replace')] = (fid, dflags & 0xf)
            elif typ == T_INODE:
                private_id = struct.unpack_from('<Q', val, 8)[0]
                mode = struct.unpack_from('<H', val, 80)[0]
                size = 0
                xf = val[92:]
                if len(xf) >= 4:
                    n, used = struct.unpack_from('<HH', xf, 0)
                    data = 4 + 4 * n
                    for i in range(n):
                        t, fl, sz = struct.unpack_from('<BBH', xf, 4 + 4 * i)
                        if t == 8:   # INO_EXT_TYPE_DSTREAM
                            size = struct.unpack_from('<Q', xf, data)[0]
                        data += (sz + 7) & ~7
                self.inodes[oid] = (mode, size, private_id)
            elif typ == T_EXTENT:
                logical = struct.unpack_from('<Q', key, 8)[0]
                ln, phys = struct.unpack_from('<QQ', val, 0)
                self.extents.setdefault(oid, []).append((logical, ln & 0x00ffffffffffffff, phys))
            elif typ == T_XATTR:
                nl = struct.unpack_from('<H', key, 8)[0]
                name = key[10:10 + nl].rstrip(b'\0').decode(errors='replace')
                flags, dlen = struct.unpack_from('<HH', val, 0)
                self.xattrs.setdefault(oid, {})[name] = (flags, val[4:4 + dlen])
        if self.fext_oid:
            for key, val in self.img.walk(self.fext_oid):
                pid, logical = struct.unpack_from('<QQ', key, 0)
                ln, phys = struct.unpack_from('<QQ', val, 0)
                self.extents.setdefault(pid, []).append((logical, ln & 0x00ffffffffffffff, phys))

    def lookup(self, path):
        node = ROOT_DIR
        for part in [p for p in path.split('/') if p]:
            entry = self.children.get(node, {}).get(part)
            if entry is None:
                raise FileNotFoundError(path)
            node = entry[0]
        return node

    def read_file(self, oid, out):
        mode, size, pid = self.inodes[oid]
        xa = self.xattrs.get(oid, {})
        if 'com.apple.decmpfs' in xa:
            data = self.decmpfs(oid, xa)
            out.write(data)
            return
        written = 0
        for logical, ln, phys in sorted(self.extents.get(pid, [])):
            if logical > written:
                out.write(b'\0' * (logical - written))
                written = logical
            take = min(ln, size - written)
            remaining = take
            pos = phys * self.img.bs
            while remaining > 0:
                chunk = self.img.read_at(pos, min(remaining, 1 << 24)) if phys else b'\0' * min(remaining, 1 << 24)
                out.write(chunk)
                pos += len(chunk)
                remaining -= len(chunk)
            written += take
        if written < size:
            out.write(b'\0' * (size - written))

    def stream(self, oid):
        """A file's data stream (or a resource fork's, by its xattr dstream)."""
        import io
        buf = io.BytesIO()
        mode, size, pid = self.inodes[oid]
        for logical, ln, phys in sorted(self.extents.get(pid, [])):
            buf.seek(logical)
            buf.write(self.img.read_at(phys * self.img.bs, ln))
        return buf.getvalue()[:size]

    def xattr_data(self, oid, name):
        flags, data = self.xattrs[oid][name]
        if flags & 2:   # XATTR_DATA_EMBEDDED
            return data
        xid, size = struct.unpack_from('<QQ', data, 0)
        out = bytearray()
        for logical, ln, phys in sorted(self.extents.get(xid, [])):
            out += self.img.read_at(phys * self.img.bs, ln)
        return bytes(out[:size])

    def decmpfs(self, oid, xa):
        return self._decmpfs(oid)

    def _decmpfs(self, oid):
        hdr = self.xattr_data(oid, 'com.apple.decmpfs')
        magic, ctype, usize = struct.unpack_from('<4sIQ', hdr, 0)
        if ctype in (1, 9):        # stored, inline
            return hdr[16:][-usize:] if usize else b''
        if ctype in (3,):          # zlib, inline
            body = hdr[16:]
            return body[1:] if body[:1] == b'\xff' else zlib.decompress(body)
        if ctype in (7, 11):       # lzvn / lzfse inline is rare; resource fork variants below
            raise NotImplementedError(f'decmpfs type {ctype}')
        if ctype in (4, 8, 12, 14):    # zlib / lzvn / lzfse / lzbitmap in the resource fork
            fork = self.xattr_data(oid, 'com.apple.ResourceFork')
            if ctype == 4:
                start = struct.unpack_from('>I', fork, 0)[0]
                count = struct.unpack_from('<I', fork, start + 4)[0]
                out = bytearray()
                for i in range(count):
                    off, ln = struct.unpack_from('<II', fork, start + 8 + 8 * i)
                    blk = fork[start + 4 + off: start + 4 + off + ln]
                    out += blk[1:] if blk[:1] == b'\xff' else zlib.decompress(blk)
                return bytes(out[:usize])
            # lzvn/lzfse: table of u32 offsets at the start
            first = struct.unpack_from('<I', fork, 0)[0]
            offs = struct.unpack_from(f'<{first // 4}I', fork, 0)
            sys.path.insert(0, os.path.dirname(__file__))
            import aea_decrypt
            lz = aea_decrypt.Lzfse()
            out = bytearray()
            for a, b in zip(offs, offs[1:]):
                blk = fork[a:b]
                want = min(65536, usize - len(out))
                if blk[:1] == b'\x06':
                    out += blk[1:1 + want]
                elif ctype == 12:
                    out += lz.decode(blk, want)
                elif ctype == 14:
                    out += zbm_decode(blk, want)
                else:
                    raise NotImplementedError('lzvn')
            return bytes(out[:usize])
        raise NotImplementedError(f'decmpfs type {ctype}')

    def extract(self, path, outdir):
        oid = self.lookup(path)
        self._extract(oid, os.path.join(outdir, os.path.basename(path.rstrip('/')) or 'root'))

    def _extract(self, oid, dest):
        mode = self.inodes[oid][0]
        kind = mode & 0o170000
        if kind == 0o040000:
            os.makedirs(dest, exist_ok=True)
            for name, (cid, _) in sorted(self.children.get(oid, {}).items()):
                self._extract(cid, os.path.join(dest, name))
        elif kind == 0o120000:
            import io
            b = io.BytesIO()
            self.read_file(oid, b)
            target = b.getvalue().rstrip(b'\0').decode()
            if os.path.lexists(dest):
                os.unlink(dest)
            os.symlink(target, dest)
        elif kind == 0o100000:
            try:
                with open(dest, 'wb') as out:
                    self.read_file(oid, out)
            except NotImplementedError as error:
                os.unlink(dest)
                print(f'skipped {dest}: {error}', file=sys.stderr)


def main():
    img = Image(sys.argv[1])
    cmd = sys.argv[2]
    if cmd == 'volumes':
        for i in range(len(img.fs_oids)):
            sb = img.block(img.omap[img.fs_oids[i]])
            name = sb[704:960].split(b'\0')[0].decode(errors='replace')
            incompat = struct.unpack_from('<Q', sb, 56)[0]
            role = struct.unpack_from('<H', sb, 964)[0]
            print(i, name, f'incompat={incompat:#x}', f'role={role:#x}')
        return
    vol = Volume(img, int(sys.argv[3]))
    if cmd == 'ls':
        oid = vol.lookup(sys.argv[4])
        for name, (cid, t) in sorted(vol.children.get(oid, {}).items()):
            mode, size, _ = vol.inodes.get(cid, (0, 0, 0))
            print(f'{mode:06o} {size:>12} {name}')
    elif cmd == 'get':
        vol.extract(sys.argv[4], sys.argv[5])



_zbm = None
def zbm_decode(blk, want):
    """Decode one LZBITMAP chunk with libzbitmap (MIT, blacktop/lzfse-cgo)."""
    global _zbm
    import ctypes
    if _zbm is None:
        _zbm = ctypes.CDLL('/opt/unixnu-linux/lib/libzbitmap.so')
        _zbm.zbm_decompress.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_char_p, ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]
    if blk[:4] != b'ZBM\x09':
        if blk[:1] in (b'\xff', b'\x06'):
            return blk[1:1 + want]
        raise ValueError(f'unknown LZBITMAP chunk start {blk[:4].hex()}')
    dst = ctypes.create_string_buffer(want + 16)
    n = ctypes.c_size_t()
    rc = _zbm.zbm_decompress(dst, want + 16, blk, len(blk), ctypes.byref(n))
    if rc != 0 or n.value != want:
        raise ValueError(f'LZBITMAP decode failed rc={rc} got={n.value} want={want}')
    return dst.raw[:want]


if __name__ == '__main__':
    main()

