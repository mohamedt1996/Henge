#!/usr/bin/env python3
"""One disk's root policy, as build-droidvm-root-policies.py makes it; the raw image is a hard link when the .dmg already is the raw disk.
usage: policy1.py TREE PROFILE OS|SystemOS DMG"""
import sys, json, os, ctypes, importlib.util, tomllib, uuid, hashlib
from pathlib import Path
tree, prof, name, dmg = Path(sys.argv[1]).resolve(), tomllib.loads(Path(sys.argv[2]).read_text()), sys.argv[3], Path(sys.argv[4])
def load(n, p):
    s = importlib.util.spec_from_file_location(n, p); m = importlib.util.module_from_spec(s); s.loader.exec_module(m); return m
P = load('pol', tree/'scripts/build-droidvm-root-policies.py'); M = load('man', tree/'kits/VerifiedRoot/tools/manifest.py')
sys.path.insert(0, str(tree/'scripts'))
from unixnu import udif
host = tree/'build/verified-root-host'; n = ctypes.CDLL(str(host/'verified-root.dylib'))
n.vr_host_open.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p, ctypes.c_uint64, ctypes.POINTER(P.View)]
n.vr_host_block.argtypes = [ctypes.POINTER(P.View), ctypes.c_uint64, ctypes.c_void_p, ctypes.c_size_t]
pre = name.lower(); pin = prof['root'][pre+'_image_sha256']; images = tree/'build/droidvm-root-images'; images.mkdir(parents=True, exist_ok=True)
raw = images/(pre+'.img')
if udif.Image(dmg).chunks is None and not raw.exists():
    h = hashlib.sha256()
    with dmg.open('rb') as f:
        while b := f.read(8 << 20): h.update(b)
    assert h.hexdigest() == pin, 'digest'
    os.link(dmg, raw); raw.with_suffix('.json').write_text(json.dumps({'source': str(dmg), 'size': dmg.stat().st_size, 'sha256': pin}, indent=2)+'\n')
size = P.raw_image(udif, dmg, raw, pin)
P.policy(M, n, raw, size, uuid.UUID(prof['root'][pre+'_volume_uuid']), host/'keys', tree/f"build/verified-root-{prof['ipsw']['build']}"/name)
