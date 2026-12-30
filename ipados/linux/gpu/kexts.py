#!/usr/bin/env python3
"""gpu/kexts.py --scripts DIR --tree TREE --fileset IN --native KERNEL --record REC --source KC --output OUT

Apple's virtual GPU driver into the iPadOS 27.0.1 (24A446) collection. The iPad's own kernelcache has none, so the two kexts,
AppleParavirtIOSurface and AppleParavirtGPUIOGPUFamily, come from cloudOS 27.2 (24B115, kernelcache.research.vresearch101),
whose IOSurface, IOMobileGraphicsFamily and IOAVFamily have the same class tables as the iPad's. kext-links.json
says where each pointer out of them goes: to a kernel symbol of UniXNU, or to an address in the iPad's kept kexts.

Two base classes are 8 bytes smaller on the iPad (IOGPU, IOMobileFramebufferLegacy), so inline accesses to IOGPU's own
fields and to the framebuffer's last ones move by -8 ("fields"; which move is what the two builds of the two base
families' own code show). Everything else is relocation: the segments keep their offset in a 4 KiB page, so only adrp
immediates and chained pointers change.

UniXNU's kernel has 4 KiB pages and the GPU kext counts 16 KiB ones ("pages"): its page tables name 4 KiB pages here
(tables of 4096 entries still), and each buffer it names to the host by one page number is contiguous memory. The host's
half is android/gpu/reims/reims_leaf_page.py. The IOSurface kext asks the kernel for its page size.

SOURCE is the decompressed kernelcache, fetched from Apple at build time (gpu/fetch.py). Runs after fileset-add-kexts.py.
"""
import argparse
import hashlib
import importlib.util
import json
import plistlib
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
KEXTS = ('com.apple.iokit.AppleParavirtIOSurface', 'com.apple.driver.AppleParavirtGPUIOGPUFamily')
SEGMENTS = ('__TEXT', '__TEXT_EXEC', '__DATA', '__DATA_CONST')
MASK64 = (1 << 64) - 1
PAGE = 0x4000
LC_SEGMENT_64, LC_SYMTAB, LC_DYSYMTAB, LC_FUNCTION_STARTS = 0x19, 0x2, 0xb, 0x26


def adrp(word, old, new, move):
    """The adrp at OLD, at NEW, for its target moved by MOVE(target page)."""
    pages = (word >> 5 & 0x7ffff) << 2 | word >> 29 & 3
    pages -= (pages >> 20) << 21
    target = move((old & ~0xfff) + (pages << 12))
    delta = (target - (new & ~0xfff)) >> 12
    if not -(1 << 20) <= delta < 1 << 20:
        raise SystemExit(f'adrp at {old:#x} out of range')
    return word & 0x9f00001f | (delta & 3) << 29 | (delta >> 2 & 0x7ffff) << 5


def refield(word, old, new, at):
    """A load/store (unsigned offset) or movz whose immediate is OLD, with NEW."""
    if word & 0x7f800000 == 0x52800000:                 # movz
        if word >> 5 & 0xffff != old:
            raise SystemExit(f'{at:#x}: not movz #{old:#x}')
        return word & ~(0xffff << 5) | new << 5
    if word & 0x3b000000 != 0x39000000:
        raise SystemExit(f'{at:#x}: not a load or store')
    size = 4 if word & 0x04800000 == 0x04800000 else word >> 30
    if (word >> 10 & 0xfff) << size != old or new & ((1 << size) - 1):
        raise SystemExit(f'{at:#x}: its offset is not {old:#x}')
    return word & ~(0xfff << 10) | (new >> size) << 10


def port(add, out, Image, source, targets, fields, words):
    """The two kexts of SOURCE into the collection OUT. TARGETS: address outside the kexts there -> address in OUT. WORDS:
    address there -> (instruction, its replacement)."""
    root = Image(source)
    images = {name: Image(source, root.entries[name][1]) for name in KEXTS}
    places = []                                         # (old va, end, new va)
    for name in KEXTS:
        for s in images[name].segments:
            if s['name'] in SEGMENTS:
                skew = s['va'] % 0x1000
                places.append((s['va'], s['va'] + s['size'], out.allocate(s['name'], skew + s['size'], 0) + skew))

    def place(va, end=False):
        for low, high, new in places:
            if low <= va < high or end and va == high:
                return new + va - low
        return None

    def page(target):                                   # of the kext being placed: the two share pages in the source
        for low, high, new in mine:
            if low & ~0xfff <= target < high:
                return (new & ~0xfff) + target - (low & ~0xfff)
        raise SystemExit(f'adrp to {target:#x}, outside the kexts')

    for name in KEXTS:
        mine = [(s['va'], s['va'] + s['size'], place(s['va'])) for s in images[name].segments if s['name'] in SEGMENTS]
        for s in images[name].segments:
            if s['name'] not in SEGMENTS:
                continue
            blob = bytearray(source[s['fileoff']:s['fileoff'] + s['filesize']]).ljust(s['size'], b'\0')
            if s['name'] == '__TEXT_EXEC':
                for i in range(0, len(blob) & ~3, 4):
                    word, = struct.unpack_from('<I', blob, i)
                    va = s['va'] + i
                    if word & 0x9f000000 == 0x90000000:
                        struct.pack_into('<I', blob, i, adrp(word, va, place(va), page))
                    elif va in fields:
                        struct.pack_into('<I', blob, i, refield(word, *fields.pop(va), va))
                    elif va in words:
                        old, new = words.pop(va)
                        if word != old:
                            raise SystemExit(f'{va:#x}: {word:#010x}, not {old:#010x}')
                        struct.pack_into('<I', blob, i, new)
            at = out.offset(place(s['va']), len(blob))
            out.data[at:at + len(blob)] = blob
    if fields or words:
        raise SystemExit(f'patches in neither kext: {[hex(f) for f in (*fields, *words)]}')

    sites = []
    for site, (target, auth, key, diversity, address_diversity) in root.fixups().items():
        new = place(site)
        if new is None:
            continue
        to = place(target, True) if place(target) is None and target not in targets else place(target)
        to = targets.get(target) if to is None else to
        if to is None:
            raise SystemExit(f'pointer at {site:#x} to {target:#x}: no link')
        sites.append((new, to, auth, diversity or 0, address_diversity or 0, key or 0))
    out.add_sites(sites)

    linkedit = out.segments['__LINKEDIT']
    _, info = out.prelink_info()
    raw = next(s for s in root.segments if s['name'] == '__PRELINK_INFO')
    theirs = plistlib.loads(source[raw['fileoff']:raw['fileoff'] + raw['filesize']].split(b'\0', 1)[0])
    entries = {e['CFBundleIdentifier']: e for e in theirs['_PrelinkInfoDictionary']}
    present = {e['CFBundleIdentifier'] for e in info['_PrelinkInfoDictionary']}
    for name in KEXTS:
        image, entry = images[name], dict(entries[name])
        if name in present:
            raise SystemExit(f'{name}: already in the collection')
        lost = [library for library in entry['OSBundleLibraries'] if library not in present]
        if lost:
            raise SystemExit(f'{name}: libraries not in the collection: {lost}')
        header = place(root.entries[name][0])
        base = out.offset(header)
        for command, offset, _ in image.commands:
            at = base + offset - image.at
            if command == LC_SEGMENT_64:
                segment = out.data[at + 8:at + 24].rstrip(b'\0').decode()
                if segment == '__LINKEDIT':
                    struct.pack_into('<4Q', out.data, at + 24, linkedit['va'], linkedit['size'], linkedit['fileoff'],
                                     linkedit['filesize'])
                    continue
                va, size = struct.unpack_from('<QQ', out.data, at + 24)
                struct.pack_into('<4Q', out.data, at + 24, place(va), size, out.offset(place(va)), size)
                for i in range(struct.unpack_from('<I', out.data, at + 64)[0]):
                    section = at + 72 + 80 * i
                    va, size, offset = struct.unpack_from('<QQI', out.data, section + 32)
                    struct.pack_into('<Q', out.data, section + 32, place(va, True))
                    if offset:
                        struct.pack_into('<I', out.data, section + 48, out.offset(place(va, True)))
            elif command == LC_SYMTAB:                  # no symbols, and nothing in the source's link edit
                struct.pack_into('<4I', out.data, at + 8, linkedit['fileoff'], 0, linkedit['fileoff'], 0)
            elif command == LC_DYSYMTAB:
                out.data[at + 8:at + 80] = bytes(72)
            elif command == LC_FUNCTION_STARTS:
                struct.pack_into('<II', out.data, at + 8, linkedit['fileoff'], 0)
        kmod = place(entry['_PrelinkKmodInfo'] & MASK64)
        struct.pack_into('<Q', out.data, out.offset(kmod + add.KMOD_ADDRESS, 8), header)
        out.add_entry_command(name, header, base)
        entry.update({'_PrelinkExecutableLoadAddr': add.to_signed(header), '_PrelinkExecutableSourceAddr': add.to_signed(header),
                      '_PrelinkKmodInfo': add.to_signed(kmod)})
        info['_PrelinkInfoDictionary'].append(entry)
        present.add(name)
        print(f'{name}: header {header:#x}, kmod_info {kmod:#x}')
    out.set_prelink_info(info)
    return len(sites)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--scripts', type=Path, required=True, help="UniXNU-droidvm's ipados27/scripts (fileset-add-kexts.py)")
    p.add_argument('--tree', type=Path, required=True, help='the UniXNU tree (kits/XnuPrelink)')
    p.add_argument('--fileset', type=Path, required=True)
    p.add_argument('--native', type=Path, required=True, help='the unstripped native kernel in the collection')
    p.add_argument('--record', type=Path, required=True, help="XnuPrelink's record of the collection (kernel.json)")
    p.add_argument('--source', type=Path, required=True)
    p.add_argument('--links', type=Path, default=HERE / 'kext-links.json')
    p.add_argument('--output', type=Path, required=True)
    args = p.parse_args()
    sys.path[:0] = [str(args.tree / 'kits/XnuPrelink'), str(args.scripts)]
    from kc_image import Image
    spec = importlib.util.spec_from_file_location('fileset_add_kexts', args.scripts / 'fileset-add-kexts.py')
    add = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(add)

    links, record = json.loads(args.links.read_text()), json.loads(args.record.read_text())
    source = args.source.read_bytes()
    if hashlib.sha256(source).hexdigest() != links['source_sha256']:
        raise SystemExit(f'{args.source}: not the kernelcache the links are for')
    if record['inputs']['kernelcache_sha256'] != links['ipad_sha256']:
        raise SystemExit('the collection is not made from the kernelcache the links are for')
    slide = int(record['collection_slide'], 16)

    out = add.Collection(args.fileset.read_bytes(), Image)
    native = Image(args.native.read_bytes())
    moved = {s['name']: out.kernel_segments[s['name']]['va'] - s['va']
             for s in native.segments if s['name'] in out.kernel_segments}
    symbols = {}
    for address, names in native.symbols().items():
        s = next((s for s in native.segments if s['size'] and s['va'] <= address < s['va'] + s['size']), None)
        if s and s['name'] in moved:
            for name in names:
                symbols.setdefault(name, set()).add(address + moved[s['name']])
    targets, missing = {}, []
    for at, name in links['kernel'].items():
        found = symbols.get(name, ())
        if len(found) == 1:
            targets[int(at, 16)] = next(iter(found))
        else:
            missing.append(f'{name} ({len(found)})')
    if missing:
        raise SystemExit('kernel symbols not found once: ' + ', '.join(missing))
    kept = [(s['va'], s['va'] + s['size']) for name, (_, offset) in out.root.entries.items() if name != 'com.apple.kernel'
            for s in Image(bytes(out.data), offset).segments if s['size'] and s['name'] != '__LINKEDIT']
    for at, address in links['apple'].items():
        target = int(address, 16) + slide & MASK64
        if not any(low <= target < high for low, high in kept):
            raise SystemExit(f'{address}: in no kept kext of the collection')
        targets[int(at, 16)] = target

    count = port(add, out, Image, source, targets, {int(at, 16): (old, new) for at, old, new in links['fields']},
                 {int(at, 16): (int(old, 16), int(new, 16)) for at, old, new, _ in links['pages']})
    args.output.write_bytes(bytes(out.data))
    print(f'{count} pointers, {len(links["fields"])} field accesses moved, {len(links["pages"])} page patches')


if __name__ == '__main__':
    main()
