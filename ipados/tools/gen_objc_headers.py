#!/usr/bin/env python3
"""Write Objective-C interface headers from dsc_objc.py's metadata.

gen_objc_headers.py METADIR SDKROOT IMAGE_PATH...

Writes SDKROOT/usr/include/objcgen/<name>.h for each image asked for and every image they need for a
superclass or a category's class. Each header declares the image's exported classes, its categories
and the protocols it defines or adopts. Hand-written declarations come first, from objcgen/_prelude.h.
"""
import hashlib, json, os, re, sys

META, SDK = sys.argv[1], sys.argv[2]
OUT = os.path.join(SDK, 'usr/include/objcgen')

KNOWN_STRUCTS = {
    '_NSRange': 'NSRange', 'CGPoint': 'CGPoint', 'CGSize': 'CGSize', 'CGRect': 'CGRect', 'CGVector': 'CGVector',
    'CGAffineTransform': 'CGAffineTransform', '_NSZone': 'struct _NSZone', 'CFRange': 'CFRange', 'NSEdgeInsets': 'NSEdgeInsets',
    'UIEdgeInsets': 'UIEdgeInsets', 'NSDirectionalEdgeInsets': 'NSDirectionalEdgeInsets', 'UIOffset': 'UIOffset',
    'CATransform3D': 'CATransform3D', 'CMTime': 'CMTime', 'CMTimeRange': 'CMTimeRange',
    'MTLSize': 'MTLSize', 'MTLOrigin': 'MTLOrigin', 'MTLRegion': 'MTLRegion', 'MTLClearColor': 'MTLClearColor',
    'MTLViewport': 'MTLViewport', 'MTLScissorRect': 'MTLScissorRect', 'MTLSamplePosition': 'MTLSamplePosition',
    'MTLResourceID': 'MTLResourceID', 'MTLTextureSwizzleChannels': 'MTLTextureSwizzleChannels',
    'MTLSizeAndAlign': 'MTLSizeAndAlign', '_MTLPackedFloat3': 'MTLPackedFloat3', 'MTLRange': 'NSRange',
    'NSOperatingSystemVersion': 'NSOperatingSystemVersion', 'NSDecimal': 'NSDecimal',
    'NSFastEnumerationState': 'NSFastEnumerationState', 'NSHashTableCallBacks': 'NSHashTableCallBacks',
    'NSMapTableKeyCallBacks': 'NSMapTableKeyCallBacks', 'NSMapTableValueCallBacks': 'NSMapTableValueCallBacks',
    'NSSwappedFloat': 'NSSwappedFloat', 'NSSwappedDouble': 'NSSwappedDouble', '__va_list_tag': None,
}
# Opaque C types passed by pointer: struct name -> typedef the C headers declare.
REF_TYPEDEFS = {}
for n in ('CFString', 'CFArray', 'CFDictionary', 'CFData', 'CFNumber', 'CFBoolean', 'CFDate', 'CFURL', 'CFError',
          'CFSet', 'CFAttributedString', 'CFCharacterSet', 'CFLocale', 'CFTimeZone', 'CFBundle', 'CFUUID', 'CFAllocator',
          'CFRunLoop', 'CFRunLoopSource', 'CFRunLoopTimer', 'CFMachPort', 'CFReadStream', 'CFWriteStream', 'CFNull',
          'CFCalendar', 'CFType', 'CFNotificationCenter', 'CFSocket', 'CFMessagePort', 'CFBag', 'CFTree', 'CFBitVector'):
    REF_TYPEDEFS['__' + n] = n + 'Ref'
for n in ('CGImage', 'CGColor', 'CGColorSpace', 'CGContext', 'CGPath', 'CGFont', 'CGDataProvider', 'CGDataConsumer',
          'CGGradient', 'CGLayer', 'CGPattern', 'CGShading', 'CGFunction', 'CGPDFDocument', 'CGPDFPage', 'CGImageSource',
          'CGImageDestination', 'CGImageMetadata', 'CGColorConversionInfo'):
    REF_TYPEDEFS[n] = n + 'Ref'
REF_TYPEDEFS.update({'__IOSurface': 'IOSurfaceRef', '__CVBuffer': 'CVBufferRef', 'opaqueCMSampleBuffer': 'CMSampleBufferRef',
                     'opaqueCMFormatDescription': 'CMFormatDescriptionRef', 'OpaqueCMBlockBuffer': 'CMBlockBufferRef',
                     '__SecTrust': 'SecTrustRef', '__SecIdentity': 'SecIdentityRef', '__SecCertificate': 'SecCertificateRef',
                     '__SecKey': 'SecKeyRef', '__SecAccessControl': 'SecAccessControlRef', 'OpaqueVTCompressionSession': 'VTCompressionSessionRef',
                     'OpaqueVTDecompressionSession': 'VTDecompressionSessionRef', '__CVMetalTextureCache': 'CVMetalTextureCacheRef',
                     '__CVPixelBufferPool': 'CVPixelBufferPoolRef', 'CGSRegionObject': None, '__CTFont': 'CTFontRef',
                     '__CTLine': 'CTLineRef', '__CTFrame': 'CTFrameRef', '__CTFramesetter': 'CTFramesetterRef',
                     '__CTRun': 'CTRunRef', '__CTFontDescriptor': 'CTFontDescriptorRef', 'dispatch_queue_s': None})

VARIADIC = re.compile(r'(?:^|:)(?:[a-zA-Z]*(?:Format|Objects|ObjectsAndKeys|Arguments|Values))(?::|:$)')
VARIADIC_SELS = {'stringWithFormat:', 'initWithFormat:', 'appendFormat:', 'localizedStringWithFormat:',
                 'stringByAppendingFormat:', 'arrayWithObjects:', 'initWithObjects:', 'setWithObjects:',
                 'orderedSetWithObjects:', 'dictionaryWithObjectsAndKeys:', 'initWithObjectsAndKeys:',
                 'raise:format:', 'predicateWithFormat:', 'deferredLocalizedIntentsStringWithFormat:',
                 'exceptionWithName:reason:userInfo:', 'initWithFormat:locale:', 'stringWithFormat:locale:',
                 'expressionWithFormat:', 'handleFailureInMethod:object:file:lineNumber:description:',
                 'handleFailureInFunction:file:lineNumber:description:', 'stringWithValidatedFormat:validFormatSpecifiers:error:',
                 'initWithValidatedFormat:validFormatSpecifiers:error:', 'alertControllerWithTitle:message:preferredStyle:',
                 'initWithTitle:message:delegate:cancelButtonTitle:otherButtonTitles:',
                 'initWithTitle:delegate:cancelButtonTitle:destructiveButtonTitle:otherButtonTitles:'}
VARIADIC_SELS -= {'exceptionWithName:reason:userInfo:', 'alertControllerWithTitle:message:preferredStyle:'}

GENERIC = {'NSArray': ['ObjectType'], 'NSMutableArray': ['ObjectType'], 'NSDictionary': ['KeyType', 'ObjectType'],
           'NSMutableDictionary': ['KeyType', 'ObjectType'], 'NSSet': ['ObjectType'], 'NSMutableSet': ['ObjectType'],
           'NSCountedSet': ['ObjectType'], 'NSOrderedSet': ['ObjectType'], 'NSMutableOrderedSet': ['ObjectType'],
           'NSEnumerator': ['ObjectType'], 'NSCache': ['KeyType', 'ObjectType'], 'NSHashTable': ['ObjectType'],
           'NSMapTable': ['KeyType', 'ObjectType'], 'NSDirectoryEnumerator': ['ObjectType']}
# (class family, selector) -> (return type, [parameter types]); None keeps the encoded type.
GOV = {
    ('NSArray', 'objectAtIndex:'): ('ObjectType', None), ('NSArray', 'objectAtIndexedSubscript:'): ('ObjectType', None),
    ('NSArray', 'firstObject'): ('ObjectType', None), ('NSArray', 'lastObject'): ('ObjectType', None),
    ('NSArray', 'containsObject:'): (None, ['ObjectType']), ('NSArray', 'indexOfObject:'): (None, ['ObjectType']),
    ('NSArray', 'arrayByAddingObject:'): ('NSArray<ObjectType> *', ['ObjectType']),
    ('NSArray', 'arrayByAddingObjectsFromArray:'): ('NSArray<ObjectType> *', None),
    ('NSArray', 'objectEnumerator'): ('NSEnumerator<ObjectType> *', None),
    ('NSArray', 'reverseObjectEnumerator'): ('NSEnumerator<ObjectType> *', None),
    ('NSArray', 'subarrayWithRange:'): ('NSArray<ObjectType> *', None),
    ('NSArray', 'sortedArrayUsingComparator:'): ('NSArray<ObjectType> *', None),
    ('NSArray', 'sortedArrayUsingSelector:'): ('NSArray<ObjectType> *', None),
    ('NSArray', 'sortedArrayUsingDescriptors:'): ('NSArray<ObjectType> *', None),
    ('NSArray', 'filteredArrayUsingPredicate:'): ('NSArray<ObjectType> *', None),
    ('NSArray', 'objectsAtIndexes:'): ('NSArray<ObjectType> *', None),
    ('NSMutableArray', 'addObject:'): (None, ['ObjectType']), ('NSMutableArray', 'removeObject:'): (None, ['ObjectType']),
    ('NSMutableArray', 'insertObject:atIndex:'): (None, ['ObjectType', None]),
    ('NSMutableArray', 'replaceObjectAtIndex:withObject:'): (None, [None, 'ObjectType']),
    ('NSMutableArray', 'setObject:atIndexedSubscript:'): (None, ['ObjectType', None]),
    ('NSMutableArray', 'addObjectsFromArray:'): (None, ['NSArray<ObjectType> *']),
    ('NSDictionary', 'objectForKey:'): ('ObjectType', ['KeyType']),
    ('NSDictionary', 'objectForKeyedSubscript:'): ('ObjectType', ['KeyType']),
    ('NSDictionary', 'valueForKey:'): ('ObjectType', None),
    ('NSDictionary', 'allKeys'): ('NSArray<KeyType> *', None), ('NSDictionary', 'allValues'): ('NSArray<ObjectType> *', None),
    ('NSDictionary', 'keyEnumerator'): ('NSEnumerator<KeyType> *', None),
    ('NSDictionary', 'objectEnumerator'): ('NSEnumerator<ObjectType> *', None),
    ('NSDictionary', 'allKeysForObject:'): ('NSArray<KeyType> *', ['ObjectType']),
    ('NSDictionary', 'keysSortedByValueUsingSelector:'): ('NSArray<KeyType> *', None),
    ('NSMutableDictionary', 'setObject:forKey:'): (None, ['ObjectType', 'KeyType']),
    ('NSMutableDictionary', 'setObject:forKeyedSubscript:'): (None, ['ObjectType', 'KeyType']),
    ('NSMutableDictionary', 'removeObjectForKey:'): (None, ['KeyType']),
    ('NSMutableDictionary', 'addEntriesFromDictionary:'): (None, ['NSDictionary<KeyType, ObjectType> *']),
    ('NSSet', 'anyObject'): ('ObjectType', None), ('NSSet', 'member:'): ('ObjectType', ['ObjectType']),
    ('NSSet', 'allObjects'): ('NSArray<ObjectType> *', None), ('NSSet', 'containsObject:'): (None, ['ObjectType']),
    ('NSSet', 'objectEnumerator'): ('NSEnumerator<ObjectType> *', None),
    ('NSMutableSet', 'addObject:'): (None, ['ObjectType']), ('NSMutableSet', 'removeObject:'): (None, ['ObjectType']),
    ('NSOrderedSet', 'objectAtIndex:'): ('ObjectType', None), ('NSOrderedSet', 'firstObject'): ('ObjectType', None),
    ('NSOrderedSet', 'lastObject'): ('ObjectType', None), ('NSOrderedSet', 'array'): ('NSArray<ObjectType> *', None),
    ('NSMutableOrderedSet', 'addObject:'): (None, ['ObjectType']),
    ('NSEnumerator', 'nextObject'): ('ObjectType', None), ('NSEnumerator', 'allObjects'): ('NSArray<ObjectType> *', None),
    ('NSCache', 'objectForKey:'): ('ObjectType', ['KeyType']), ('NSCache', 'setObject:forKey:'): (None, ['ObjectType', 'KeyType']),
    ('NSMapTable', 'objectForKey:'): ('ObjectType', ['KeyType']),
    ('NSMapTable', 'setObject:forKey:'): (None, ['ObjectType', 'KeyType']),
    ('NSHashTable', 'addObject:'): (None, ['ObjectType']), ('NSHashTable', 'allObjects'): ('NSArray<ObjectType> *', None),
}
FAMILY = {'NSMutableArray': 'NSArray', 'NSMutableDictionary': 'NSDictionary', 'NSMutableSet': 'NSSet',
          'NSCountedSet': 'NSSet', 'NSMutableOrderedSet': 'NSOrderedSet', 'NSDirectoryEnumerator': 'NSEnumerator'}
SKIP_CLASSES = {'NSObject', 'Protocol', 'Object'}
# Exported implementation classes the SDK hides behind a protocol of the same name: the public headers declare only the
# protocol, and code (Mesa's WSI) typedefs the bare name.
SKIP_CLASSES |= {'CAMetalDrawable', 'MTLCaptureScope'}
SKIP_PROTOCOLS = {'NSObject'}
C_KEYWORDS = {'id'}


def c_struct_tags():
    tags = set()
    pat = re.compile(rb'\b(?:struct|union)\s+([A-Za-z_]\w*)\s*\{')
    for root in (os.path.join(SDK, 'usr/include'), os.path.join(SDK, 'System/Library/Frameworks')):
        for d, _, files in os.walk(root):
            if '/objcgen' in d:
                continue
            for f in files:
                if f.endswith('.h'):
                    try:
                        tags.update(m.decode() for m in pat.findall(open(os.path.join(d, f), 'rb').read()))
                    except OSError:
                        pass
    return tags


C_TAGS = c_struct_tags()


ANON_BODIES = {   # typedefs of anonymous structs, by their encoded fields
    'qqq': 'NSOperatingSystemVersion', 'b8b4b1b1b18[8S]': 'NSDecimal', 'Q^@^Q[5Q]': 'NSFastEnumerationState',
    'qiIq': 'CMTime', '{?=qiIq}{?=qiIq}': 'CMTimeRange', 'QQQ': 'MTLSize', 'dddd': 'MTLClearColor',
    'dddddd': 'MTLViewport', 'Q': 'MTLResourceID', 'CCCC': 'MTLTextureSwizzleChannels',
    'ff': 'MTLSamplePosition', 'QQ': 'MTLSizeAndAlign', '{?=QQQ}{?=QQQ}': 'MTLRegion', 'QQQQ': 'MTLScissorRect',
    'ddd': 'CMAcceleration', 'ddddddddd': 'CMRotationMatrix',
}


class Unparsable(Exception):
    pass


class Types:
    def __init__(self, gen):
        self.gen = gen

    def parse(self, s, i, ctx):
        """Return (C type, index after) for the type at s[i]."""
        const = False
        while i < len(s) and s[i] in 'rnNoORVA':
            const = const or s[i] == 'r'
            i += 1
        if i >= len(s):
            raise Unparsable(s)
        c = s[i]
        if const and c in '*^':
            t, j = self.parse(s, i, ctx)
            if t in ('char *', 'void *') or (t.endswith(' *') and not t.endswith('**') and '<' not in t
                                              and not t.startswith(('struct ', 'id', 'Class')) and t[:-2] in
                                              ('char', 'unsigned char', 'short', 'unsigned short', 'int', 'unsigned int',
                                               'long', 'unsigned long', 'float', 'double', 'BOOL', 'void')):
                return 'const ' + t, j
            if t.startswith('struct ') and t.endswith(' *'):
                return 'const ' + t, j
            return t, j
        simple = {'c': 'char', 'C': 'unsigned char', 's': 'short', 'S': 'unsigned short', 'i': 'int', 'I': 'unsigned int',
                  'l': 'int', 'L': 'unsigned int', 'q': 'long', 'Q': 'unsigned long', 'f': 'float', 'd': 'double',
                  'D': 'long double', 'B': 'BOOL', 'v': 'void', '*': 'char *', '#': 'Class', ':': 'SEL', '?': 'void *'}
        if c in simple:
            return simple[c], i + 1
        if c == '@':
            if s[i + 1:i + 2] == '?':
                j = i + 2
                if s[j:j + 1] == '<':           # extended block signature
                    depth, j = 1, j + 1
                    while depth:
                        depth += {'<': 1, '>': -1}.get(s[j], 0)
                        j += 1
                return 'id', j
            if s[i + 1:i + 2] == '"':
                j = s.index('"', i + 2)
                name = s[i + 2:j]
                return self.objtype(name, ctx), j + 1
            return 'id', i + 1
        if c == '^':
            if s[i + 1:i + 2] == '?':
                return 'void *', i + 2
            if s[i + 1:i + 2] == '{':
                name, j, body = self.agg(s, i + 1, '{', '}')
                base = name.split('<')[0]
                if base in REF_TYPEDEFS and REF_TYPEDEFS[base]:
                    return REF_TYPEDEFS[base], j
                if name == '?' or not body and base not in KNOWN_STRUCTS:
                    if name not in ('?',) and re.fullmatch(r'[A-Za-z_]\w*', name):
                        self.gen.opaque.add(name)
                        return f'struct {name} *', j
                    return 'void *', j
                t, j2 = self.parse(s, i + 1, ctx)
                return t + ' *', j2
            t, j = self.parse(s, i + 1, ctx)
            if t.endswith('*'):
                return t + '*', j
            return t + ' *', j
        if c == '{':
            name, j, body = self.agg(s, i, '{', '}')
            return self.struct_type(name, body, ctx, 'struct'), j
        if c == '(':
            name, j, body = self.agg(s, i, '(', ')')
            return self.struct_type(name, body, ctx, 'union'), j
        if c == '[':
            j = i + 1
            while s[j].isdigit():
                j += 1
            t, j = self.parse(s, j, ctx)
            return t + ' *', j + 1                # arrays decay as parameters
        raise Unparsable(s)

    def objtype(self, name, ctx):
        if name.startswith('<'):
            protos = re.findall(r'<([^>]+)>', name)
            for p in protos:
                ctx['protos'].add(p)
            return 'id<' + ', '.join(protos) + '>'
        m = re.match(r'([^<]*)(.*)', name)
        cls, rest = m.group(1), m.group(2)
        if not re.fullmatch(r'[A-Za-z_]\w*', cls or ''):
            return 'id'
        ctx['classes'].add(cls)
        protos = re.findall(r'<([^>]+)>', rest)
        for p in protos:
            ctx['protos'].add(p)
        return cls + ('<' + ', '.join(protos) + '>' if protos else '') + ' *'

    def agg(self, s, i, open_, close):
        depth, j = 0, i
        while True:
            ch = s[j]
            if ch == '"':
                j = s.index('"', j + 1)
            elif ch in '{(':
                depth += 1
            elif ch in '})':
                depth -= 1
                if depth == 0:
                    break
            j += 1
        inner = s[i + 1:j]
        if '=' in inner:
            name, body = inner.split('=', 1)
        else:
            name, body = inner, ''
        return name, j + 1, body

    def struct_type(self, name, body, ctx, kind):
        base = name.split('<')[0]
        if base in KNOWN_STRUCTS:
            if KNOWN_STRUCTS[base] is None:
                raise Unparsable(name)
            return KNOWN_STRUCTS[base]
        if base in C_TAGS:
            return f'{kind} {base}'
        if not body:
            raise Unparsable(name)               # incomplete struct by value
        fields = self.fields(body, ctx)
        if base == '?' and body in ANON_BODIES:
            return ANON_BODIES[body]
        if base == '?' or not re.fullmatch(r'[A-Za-z_]\w*', base):
            base = 'objcgen_anon_' + hashlib.sha1(body.encode()).hexdigest()[:10]
        self.gen.structs.setdefault((kind, base), fields)
        return f'{kind} {base}'

    def fields(self, body, ctx):
        out, i, n = [], 0, 0
        while i < len(body):
            fname = None
            if body[i] == '"':
                j = body.index('"', i + 1)
                fname = body[i + 1:j]
                i = j + 1
            if body[i] == 'b':
                j = i + 1
                while j < len(body) and body[j].isdigit():
                    j += 1
                bt = 'unsigned int' if int(body[i + 1:j] or 0) <= 32 else 'unsigned long long'
                out.append(f'{bt} {fname or f"f{n}"} : {body[i + 1:j]}')
                i = j
            elif body[i] == '[':
                j = i + 1
                while body[j].isdigit():
                    j += 1
                count = body[i + 1:j]
                t, j = self.parse(body, j, ctx)
                out.append(f'{t} {fname or f"f{n}"}[{count}]')
                i = j + 1
            else:
                t, i = self.parse(body, i, ctx)
                out.append(f'{t} {fname or f"f{n}"}')
            n += 1
        return out

    def method(self, types, nargs, ctx):
        i = 0
        ret, i = self.parse(types, i, ctx)
        while i < len(types) and types[i].isdigit():
            i += 1
        args = []
        while i < len(types):
            t, i = self.parse(types, i, ctx)
            while i < len(types) and (types[i].isdigit() or types[i] == '-'):
                i += 1
            args.append(t)
        if len(args) != nargs + 2:
            raise Unparsable(types)
        return ret, args[2:]


PREPOSITIONS = re.compile(r'(?<=[a-zA-Z0-9])(?:Of|At|With|For|By|From|In|Using|To|Matching|Separated|Containing|Passing|'
                          r'Including|Excluding|Sorted|Filtered|Into|On|Without|Like|After|Before|And)(?=[A-Z]|$)')
GUESS = [
    (re.compile(r'^components$'), None),
    (re.compile(r'^(string|substring)$|String$'), ('NSString *', 'NSString')),
    (re.compile(r'(Array|Keys|Paths|Names|Components)$|^(array|keys|paths|names)$'), ('NSArray *', 'NSArray')),
    (re.compile(r'^(path|name|identifier|extension)$|(Path|Name|Identifier|Extension|Component)$'), ('NSString *', 'NSString')),
    (re.compile(r'Dictionary$|^dictionary$'), ('NSDictionary *', 'NSDictionary')),
    (re.compile(r'^data$|Data$'), ('NSData *', 'NSData')),
    (re.compile(r'^URL$|URL$'), ('NSURL *', 'NSURL')),
    (re.compile(r'^date$|Date$'), ('NSDate *', 'NSDate')),
]


def guess_return(sel, ctx):
    """Class names are not encoded for method returns; guess common Foundation shapes from the selector's head noun."""
    first = sel.split(':')[0]
    if sel.startswith('componentsSeparatedBy'):
        ctx['classes'].add('NSArray')
        ctx['classes'].add('NSString')
        return 'NSArray<NSString *> *'
    head = PREPOSITIONS.split(first, 1)[0]
    for pat, res in GUESS:
        if pat.search(head):
            if not res:
                return None
            ctx['classes'].add(res[1])
            return res[0]
    return None


# Anonymous structs with one layout but several public names: the selector part or property name decides.
CTX_STRUCT = {'MTLSize': [('origin', 'MTLOrigin')],
              'CMAcceleration': [('rotation', 'CMRotationRate'), ('magnetic', 'CMMagneticField')],
              'MTLClearColor': [('quaternion', 'CMQuaternion')]}


SEL_RET = {'description': 'NSString *', 'debugDescription': 'NSString *', 'stringValue': 'NSString *',
           'localizedDescription': 'NSString *', 'allKeys': 'NSArray *', 'allValues': 'NSArray *',
           'absoluteString': 'NSString *', 'lastPathComponent': 'NSString *', 'pathExtension': 'NSString *'}


def ctx_struct(t, word):
    for key, new in CTX_STRUCT.get(t, ()):
        if key in word.lower():
            return new
    return t


def prop_types(props, ctx, types):
    """getter name -> type and setter selector -> type, from property attribute strings."""
    getters, setters = {}, {}
    for name, attrs in props:
        if not attrs or not attrs.startswith('T'):
            continue
        enc = attrs[1:]
        try:
            t, end = types.parse(enc, 0, ctx)
        except (Unparsable, ValueError, IndexError):
            continue
        rest = enc[end:].split(',')
        getter = name
        setter = 'set' + name[:1].upper() + name[1:] + ':'
        for a in rest:
            if a.startswith('G'):
                getter = a[1:]
            elif a.startswith('S'):
                setter = a[1:]
        getters[getter] = t
        setters[setter] = t
    return getters, setters


class Gen:
    def __init__(self):
        self.meta = {}
        self.class_owner = {}
        self.proto_def = {}
        self.names = {}
        for d, _, files in os.walk(META):
            for f in files:
                if f.endswith('.objc.json'):
                    p = os.path.join(d, f)
                    image = '/' + os.path.relpath(p, META)[:-len('.objc.json')]
                    self.meta[image] = p
        self.loaded = {}
        self.stack = []

    def load(self, image):
        if image not in self.loaded:
            self.loaded[image] = json.load(open(self.meta[image]))
        return self.loaded[image]

    def index(self):
        cache = os.path.join(META, 'gen_index.json')
        if os.path.exists(cache):
            d = json.load(open(cache))
            self.class_owner, self.proto_def, self.supers = d['classes'], d['protocols'], d['supers']
            return
        self.supers = {}
        for image, path in self.meta.items():
            r = json.load(open(path))
            for k in r['classes']:
                if k['exported'] or k['name'] not in self.class_owner:
                    if k['exported']:
                        self.class_owner[k['name']] = image
                    self.supers.setdefault(k['name'], [image, k['super']])
            for p in r['protocols']:
                self.proto_def.setdefault(p['name'], image)
        json.dump({'classes': self.class_owner, 'protocols': self.proto_def, 'supers': self.supers}, open(cache, 'w'))

    def header_name(self, image):
        base = os.path.basename(image)
        base = re.sub(r'\.dylib$', '', base)
        base = re.sub(r'[^A-Za-z0-9_]', '_', base)
        if image.startswith('/System/Library/PrivateFrameworks/'):
            base = 'Private_' + base
        return base

    def generate(self, image, done):
        if image in done:
            return
        done.add(image)
        r = self.load(image)
        self.stack.append(image)
        for dep in self.deps(image, r):
            self.generate(dep, done)
        self.stack.pop()
        self.structs = {}
        self.opaque = set()
        types = Types(self)
        ctx = {'classes': set(), 'protos': set()}
        imports = set()
        body = []
        classes = {k['name']: k for k in r['classes']}
        want = [k for k in r['classes'] if k['exported'] and k['name'] not in SKIP_CLASSES
                and self.class_owner.get(self.root_super(k['name'], image)[1] or '', image) not in self.stack
                and re.fullmatch(r'[A-Za-z]\w*', k['name'])]
        emitted = set()
        needed_protos = set()
        raw_classes = {c['name']: c for c in r['classes']}

        def need_super(sup, from_image):
            if not sup or sup in SKIP_CLASSES:
                return
            owner = self.class_owner.get(sup)
            if owner and owner != image:
                imports.add(owner)
                self.generate(owner, done)
            elif sup in classes and sup not in emitted:
                emit_class(classes[sup])

        def methods_block(k, cls, extra_inst=(), extra_class=(), generic=None, emit_props=True):
            lines = []
            if emit_props:
                pseen = set()
                for pkey, cls_side in (('props', False), ('class_props', True)):
                    for pname, attrs in k.get(pkey, []):
                        if not attrs or not attrs.startswith('T') or not re.fullmatch(r'[A-Za-z]\w*', pname):
                            continue
                        if (cls_side, pname) in pseen or pname in ('hash', 'superclass', 'description', 'debugDescription'):
                            continue
                        pseen.add((cls_side, pname))
                        try:
                            pt, end = types.parse(attrs[1:], 0, ctx)
                        except (Unparsable, ValueError, IndexError):
                            continue
                        rest = attrs[1:][end:].split(',')
                        pt = ctx_struct(pt, pname)
                        if re.search(r'\b(id|\w+ \*) ?\*', pt) or pt.startswith(('id<', 'Class')) and '*' in pt:
                            continue
                        if pt == 'id':
                            gp_ = GOV.get((FAMILY.get(cls, cls), pname)) if cls else None
                            pt = (gp_[0] if gp_ and generic and gp_[0] else None) or guess_return(pname, ctx) or 'id'
                        opts = ['nonatomic'] + (['class'] if cls_side else [])
                        if 'R' in rest:
                            opts.append('readonly')
                        if pt.endswith('*') or pt == 'id' or pt.startswith('id<'):
                            opts.append('copy' if 'C' in rest else ('weak' if 'W' in rest else 'strong' if '&' in rest else 'assign'))
                        for a in rest:
                            if a.startswith('G') and re.fullmatch(r'[A-Za-z_]\w*', a[1:]):
                                opts.append('getter=' + a[1:])
                            elif a.startswith('S') and re.fullmatch(r'[A-Za-z_]\w*:', a[1:]):
                                opts.append('setter=' + a[1:])
                        lines.append(f'@property ({", ".join(opts)}) {pt} {pname};'.replace('* ' + pname, '*' + pname))
            seen = set()
            pctx = ctx
            g_i, s_i = prop_types(k.get('props', []), pctx, types)
            g_c, s_c = prop_types(k.get('class_props', []), pctx, types)
            fam = FAMILY.get(cls, cls)
            for prefix, ms, getters, setters in (('+', k.get('class_methods', []), g_c, s_c),
                                                  ('-', k.get('methods', []), g_i, s_i)):
                for sel, enc in ms:
                    if not sel or sel.startswith(('_', '.')) or (prefix, sel) in seen or not enc:
                        continue
                    if prefix == '+' and sel in ('alloc', 'allocWithZone:', 'new', 'class', 'load', 'initialize'):
                        continue
                    nargs = sel.count(':')
                    try:
                        ret, args = types.method(enc, nargs, pctx)
                    except (Unparsable, ValueError, IndexError):
                        continue
                    if sel in getters and nargs == 0:
                        ret = getters[sel]
                    if sel in setters and nargs == 1:
                        args = [setters[sel]]
                    if ret == 'id' and sel.startswith('init') and prefix == '-':
                        ret = 'instancetype'
                    elif ret == 'id' and prefix == '+' and cls and self.factory(cls, sel):
                        ret = 'instancetype'
                    if ret == 'id' and sel not in getters:
                        ret = guess_return(sel, pctx) or ret
                    ov = GOV.get((fam, sel)) or GOV.get((cls, sel))
                    if ov and generic:
                        for t in [ov[0]] + list(ov[1] or []):
                            m = re.match(r'(NS\w+)<', t or '')
                            if m:
                                pctx['classes'].add(m.group(1))
                        if ov[0]:
                            ret = ov[0]
                        if ov[1]:
                            args = [a if o is None else o for a, o in zip(args, ov[1])]
                    # Typed element arrays (MTLRenderPassColorAttachmentDescriptorArray) hand out their element class.
                    if cls and cls.endswith('Array') and cls[:-5] in self.class_owner:
                        elem = cls[:-5] + ' *'
                        if sel == 'objectAtIndexedSubscript:' and ret == 'id':
                            ret = elem
                            pctx['classes'].add(cls[:-5])
                        elif sel == 'setObject:atIndexedSubscript:' and args and args[0] == 'id':
                            args = [elem] + args[1:]
                            pctx['classes'].add(cls[:-5])
                    # {?=QQQ} is both MTLSize and MTLOrigin: the selector part or getter name says which.
                    parts_l = sel.split(':')
                    ret = ctx_struct(ret, parts_l[0])
                    if ret == 'id' and sel in SEL_RET:
                        ret = SEL_RET[sel]
                    if 'LongLong' in parts_l[0]:
                        ret = {'unsigned long': 'unsigned long long', 'long': 'long long'}.get(ret, ret)
                    args = [{'unsigned long': 'unsigned long long', 'long': 'long long'}.get(a, a)
                            if 'LongLong' in (parts_l[n] if n < len(parts_l) else '') else a for n, a in enumerate(args)]
                    args = [ctx_struct(a, parts_l[n] if n < len(parts_l) else '') for n, a in enumerate(args)]
                    seen.add((prefix, sel))
                    parts = sel.split(':')
                    if nargs == 0:
                        decl = f'{prefix} ({ret}){sel}'
                    else:
                        decl = f'{prefix} ({ret})' + ' '.join(f'{parts[n]}:({args[n]})a{n}' for n in range(nargs))
                    if sel in VARIADIC_SELS:
                        decl += ', ...'
                    lines.append(decl + ';')
            return lines

        def emit_proto(name):
            if name in SKIP_PROTOCOLS or name in emitted_protos:
                return
            emitted_protos.add(name)
            owner = self.proto_def.get(name)
            if not owner:
                return
            pr = next((p for p in self.load(owner)['protocols'] if p['name'] == name), None)
            if not pr:
                return
            for parent in pr['protocols']:
                emit_proto(parent)
            out = [f'#ifndef OBJCGEN_PROTOCOL_{name}', f'#define OBJCGEN_PROTOCOL_{name} 1']
            parents = [p for p in pr['protocols'] if p]
            out.append(f'@protocol {name}' + (' <' + ', '.join(parents) + '>' if parents else ''))
            m = pr['methods']
            req = methods_block({'methods': m['inst'], 'class_methods': m['class'], 'props': pr['props'],
                                 'class_props': pr.get('class_props', [])}, None)
            opt = methods_block({'methods': m['opt_inst'], 'class_methods': m['opt_class'], 'props': pr['props'],
                                 'class_props': pr.get('class_props', [])}, None, emit_props=False)
            out += req
            if opt:
                out += ['@optional'] + opt
            out += ['@end', '#endif', '']
            proto_text.extend(out)

        def emit_class(k):
            name = k['name']
            if name in emitted:
                return
            emitted.add(name)
            need_super(k['super'], image)
            for p in k['protocols']:
                needed_protos.add(p)
            gp = GENERIC.get(name)
            gdecl = '<' + ', '.join(('__covariant ' + t) for t in gp) + '>' if gp else ''
            protos = [p for p in k['protocols'] if p]
            sup = k['super']
            if sup and gp and GENERIC.get(sup):
                sup += '<' + ', '.join(gp[-len(GENERIC[sup]):]) + '>'
            head = f'@interface {name}{gdecl} : {sup}' if sup else f'@interface {name}{gdecl}'
            if protos:
                head += ' <' + ', '.join(protos) + '>'
            body.append(head)
            # Class clusters keep their public initializers on a private placeholder (NSPlaceholderString): hoist its init*.
            ph = raw_classes.get('NSPlaceholder' + name[2:]) if name.startswith('NS') else None
            if ph:
                have = {m[0] for m in k.get('methods', [])}
                k = dict(k, methods=list(k.get('methods', [])) + [m for m in ph.get('methods', [])
                                                                 if m[0].startswith('init') and m[0] not in have])
            # Concrete private subclasses (MTLTextureDescriptorInternal) carry the public accessors: hoist them.
            for impl in (name + 'Internal', '_' + name, name + 'Impl'):
                ik = raw_classes.get(impl)
                if ik and ik.get('super') == name and not ik.get('exported'):
                    have = {m[0] for m in k.get('methods', [])}
                    k = dict(k, methods=list(k.get('methods', [])) + [m for m in ik.get('methods', [])
                                                                     if not m[0].startswith('_') and m[0] not in have])
            body.extend(methods_block(k, name, generic=gp))
            body.append('@end\n')

        emitted_protos = set()
        proto_text = []
        for k in want:
            emit_class(k)
        cat_body, cat_imports = [], set()
        for c in r['categories']:
            cls = c['class']
            if not cls or not re.fullmatch(r'[A-Za-z]\w*', cls):
                continue
            owner = self.class_owner.get(cls)
            if cls not in classes and cls != 'NSObject' and not owner:
                continue
            if owner and owner != image:
                cat_imports.add(owner)
            for p in c['protocols']:
                needed_protos.add(p)
            gp = GENERIC.get(cls)
            gdecl = '<' + ', '.join(gp) + '>' if gp else ''
            catname = re.sub(r'\W', '_', c['name'] or 'anon')
            protos = [p for p in c['protocols'] if p]
            head = f'@interface {cls}{gdecl} (objcgen_{catname})'
            if protos:
                head += ' <' + ', '.join(protos) + '>'
            ms = methods_block(c, cls, generic=gp)
            if not ms and not protos:
                continue
            cat_body += [head] + ms + ['@end\n']
        for p in r['protocols']:
            needed_protos.add(p['name'])
        for p in sorted(needed_protos):
            emit_proto(p)
        # Protocols named in this image's types under its own prefix (MTLCommandQueue in Metal) are its API even when
        # their metadata lives elsewhere: define them here too (guarded, so another header may also carry them).
        prefixes = {m.group(0) for k in want for m in [re.match(r'^[A-Z]{2,}\d?(?=[A-Z][a-z])', k['name'])] if m}
        if image not in getattr(self, 'roots', ()):
            prefixes = set()
        prefixes.discard('NS')
        while True:
            more = sorted(p for p in ctx['protos'] if p not in emitted_protos and any(p.startswith(x) for x in prefixes)
                          and not p.endswith(('SPI', 'Private', 'Internal')))
            if not more:
                break
            for p in more:
                needed_protos.add(p)
                emit_proto(p)
        # Classes named only in types need a forward declaration; protocols a forward declaration too.
        hdr = [f'/* Generated by gen_objc_headers.py from the ObjC metadata of {image}. */', '#pragma once',
               '#import <objcgen/_prelude.h>']
        for imp in sorted(imports):
            hdr.append(f'#import <objcgen/{self.header_name(imp)}.h>')
        fwd = sorted(c for c in ctx['classes'] if c not in SKIP_CLASSES)
        plain = [c for c in fwd if c not in GENERIC]
        if plain:
            hdr.append('@class ' + ', '.join(plain) + ';')
        for c in fwd:
            if c in GENERIC:
                hdr.append('@class %s<%s>;' % (c, ', '.join(GENERIC[c])))
        fp = sorted(p for p in ctx['protos'] | needed_protos if re.fullmatch(r'[A-Za-z_]\w*', p) and p not in SKIP_PROTOCOLS)
        if fp:
            hdr.append('@protocol ' + ', '.join(fp) + ';')
        for name in sorted(self.opaque):
            hdr.append(f'struct {name};')
        for (kind, name), fields in self.structs.items():
            hdr += [f'#ifndef OBJCGEN_{kind.upper()}_{name}', f'#define OBJCGEN_{kind.upper()}_{name} 1',
                    f'{kind} {name} {{ ' + ' '.join(f + ';' for f in fields) + ' };', '#endif']
        os.makedirs(OUT, exist_ok=True)
        hn = self.header_name(image)
        with open(os.path.join(OUT, hn + '.h'), 'w') as f:
            f.write('\n'.join(hdr) + '\n\n' + '\n'.join(proto_text) + '\n' + '\n'.join(body) + '\n')
        with open(os.path.join(OUT, hn + '+Categories.h'), 'w') as f:
            f.write('#pragma once\n#import <objcgen/%s.h>\n' % hn
                    + ''.join('#import <objcgen/%s.h>\n' % self.header_name(o) for o in sorted(cat_imports))
                    + '\n' + '\n'.join(cat_body) + '\n')
        with open(os.path.join(OUT, hn + '+All.h'), 'w') as f:
            f.write('#pragma once\n#import <objcgen/%s.h>\n#import <objcgen/%s+Categories.h>\n' % (hn, hn)
                    + ''.join('#import <objcgen/%s+All.h>\n' % self.header_name(o)
                              for o in sorted(imports | cat_imports)))
        for o in sorted(cat_imports):
            self.generate(o, done)

    def root_super(self, name, image):
        """Walk superclasses; return (image, first superclass owned by an image that is generating, or None)."""
        seen = set()
        while name and name not in seen:
            seen.add(name)
            sup = (self.supers.get(name) or [None, None])[1]
            if sup and self.class_owner.get(sup, image) in self.stack:
                return image, sup
            name = sup
        return image, None

    def deps(self, image, r):
        out = []
        for k in r['classes']:
            if k['exported'] and self.root_super(k['name'], image)[1] is None:
                o = self.class_owner.get(k['super'] or '')
                if o and o != image:
                    out.append(o)
        return sorted(set(out))

    @staticmethod
    def factory(cls, sel):
        stem = re.sub(r'^[A-Z]+(?=[A-Z][a-z])', '', cls)
        if stem == cls:
            stem = re.sub(r'^(NS|UI|CA|CI|CG|CM|CV|AV|MTL|MK|SK|GK|LS|FB|BS)(?=[A-Z])', '', cls)
        words = re.findall(r'[A-Z]+(?![a-z])|[A-Z][a-z0-9]*', stem)
        low = sel.lower()
        for n in range(len(words)):
            if low.startswith(''.join(words[n:]).lower()):
                return True
        return low.startswith(('shared', 'default', 'standard', 'main', 'current', 'new'))


def main():
    g = Gen()
    g.index()
    g.roots = set(sys.argv[3:])
    done = set()
    for image in sys.argv[3:]:
        g.generate(image, done)
    print(f'{len(done)} headers in {OUT}')


if __name__ == '__main__':
    main()
