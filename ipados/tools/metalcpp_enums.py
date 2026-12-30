#!/usr/bin/env python3
"""Turn metal-cpp's (Apple, Apache-2.0) C++ enums and constants into Objective-C/C declarations.

  metalcpp_enums.py METAL_CPP_DIR SUBDIR PREFIX OUT.h   e.g. ... Metal MTL out/MetalEnums.h

Writes NS_ENUM / NS_OPTIONS blocks with the framework prefix restored on every type and enumerator, and
FOUNDATION_EXPORT declarations for _X_CONST constants."""
import re
import sys
from pathlib import Path

root, sub, prefix, out = Path(sys.argv[1]), sys.argv[2], sys.argv[3], Path(sys.argv[4])
TYPES = {'NS::UInteger': 'NSUInteger', 'NS::Integer': 'NSInteger', 'std::uint8_t': 'uint8_t', 'std::uint16_t': 'uint16_t',
         'std::uint32_t': 'uint32_t', 'std::uint64_t': 'uint64_t', 'std::int8_t': 'int8_t', 'std::int16_t': 'int16_t',
         'std::int32_t': 'int32_t', 'std::int64_t': 'int64_t', 'uint8_t': 'uint8_t', 'uint16_t': 'uint16_t',
         'uint32_t': 'uint32_t', 'uint64_t': 'uint64_t', 'int32_t': 'int32_t', 'int64_t': 'int64_t', 'int': 'int',
         'NS::ErrorDomain': 'NSErrorDomain', 'NS::String*': 'NSString *', 'NS::ErrorUserInfoKey': 'NSErrorUserInfoKey',
         'NS::StringEncoding': 'NSStringEncoding'}
ENUM = re.compile(r'_(\w+?)_(ENUM|OPTIONS)\(\s*([\w:]+)\s*,\s*(\w+)\s*\)\s*\{(.*?)\};', re.S)
CONST = re.compile(r'_(\w+?)_CONST\(\s*([\w:*]+)\s*,\s*(\w+)\s*\);')
NS = re.compile(r'^\s*namespace\s+(\w+)', re.M)

enums, consts, names = [], [], {}
for f in sorted((root / sub).glob('*.hpp')):
    text = f.read_text()
    text = re.sub(r'//.*', '', text)
    spaces = [(m.start(), m.group(1)) for m in NS.finditer(text)]

    def space_at(pos):
        cur = prefix
        for p, n in spaces:
            if p < pos:
                cur = n
        return cur
    for m in ENUM.finditer(text):
        ns = space_at(m.start())
        kind, base, name, body = m.group(2), m.group(3), m.group(4), m.group(5)
        items = []
        for raw in body.split(','):
            raw = raw.strip()
            if not raw:
                continue
            k, _, v = raw.partition('=')
            k = k.strip()
            names[k] = ns + k
            items.append((ns + k, v.strip()))
        enums.append((ns, kind, TYPES.get(base, base if '::' not in base else None), ns + name, items))
    for m in CONST.finditer(text):
        ns = space_at(m.start())
        t, n = m.group(2), m.group(3)
        consts.append((t, ns + n, ns))

typenames = {e[3][len(e[0]):]: e[3] for e in enums}
seen_type = set()
lines = ['/* Generated from apple/metal-cpp (Apache-2.0) by metalcpp_enums.py. Not Apple\'s Objective-C header. */',
         '#pragma once', '#include <objcgen/_prelude.h>', '']


def fix(v, ns):
    v = re.sub(r'\b(?:NS::)?UIntegerMax\b', 'NSUIntegerMax', v)
    v = re.sub(r'\b(?:NS::)?IntegerMax\b', 'NSIntegerMax', v)
    v = re.sub(r'\b(MTL4?|CA|MTLFX)::(\w+)', lambda m: (m.group(1) + m.group(2)), v)
    v = re.sub(r'\b([A-Z]\w*)\b', lambda m: names.get(m.group(1), m.group(1)) if not m.group(1).startswith(
        (prefix, 'NS')) or m.group(1) in names else m.group(1), v)
    v = re.sub(r'\bstatic_cast<[^>]+>\(([^()]*)\)', r'(\1)', v)
    return v


emitted = set()
for ns, kind, base, name, items in enums:
    if name in seen_type or base is None:
        continue
    seen_type.add(name)
    macro = 'NS_OPTIONS' if kind == 'OPTIONS' else 'NS_ENUM'
    body = []
    for k, v in items:
        if k in emitted:
            continue
        emitted.add(k)
        body.append(f'    {k} = {fix(v, ns)},' if v else f'    {k},')
    lines.append(f'typedef {macro}({base}, {name}) {{')
    lines.extend(body)
    lines.append('};')
for t, n, ns in consts:
    ct = TYPES.get(t)
    if ct is None:
        tn = t.split('::')[-1]
        ct = typenames.get(tn) or (ns + tn)
        if ct not in seen_type:
            lines.insert(4, f'typedef NSString *{ct};')
            seen_type.add(ct)
    lines.append(f'FOUNDATION_EXPORT {ct} const {n};')
out.write_text('\n'.join(lines) + '\n')
print(f'{len(seen_type)} types, {len(emitted)} enumerators, {len(consts)} constants -> {out}')
