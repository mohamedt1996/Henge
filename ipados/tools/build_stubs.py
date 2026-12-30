#!/usr/bin/env python3
"""Assemble and link the stand-ins dsc_stubs.py wrote into Mach-O stub dylibs.

build_stubs.py SRCDIR SDKROOT [-j N]

Each stub keeps the real install name and versions, defines the image's own
exports, and re-exports the same libraries the real image re-exports, so a
program linked against SDKROOT binds to the real system libraries at run time.
"""
import concurrent.futures as cf, json, os, subprocess, sys

CLANG = os.environ.get('STUB_CC', '/opt/unixnu-linux/llvm/bin/clang')
LD = os.environ.get('STUB_LD', '/opt/unixnu-linux/CommandLineTools/usr/bin/ld')
TARGET = 'arm64e-apple-ios27.0'
LIBSYSTEM = '/usr/lib/libSystem.B.dylib'


def build(src, root, info, path, boot=None):
    s = os.path.join(src, path.lstrip('/')) + '.s'
    out = os.path.join(root, path.lstrip('/'))
    os.makedirs(os.path.dirname(out), exist_ok=True)
    obj = out + '.o'
    r = subprocess.run([CLANG, '-target', TARGET, '-c', s, '-o', obj], capture_output=True, text=True)
    if r.returncode:
        return path, 'asm: ' + r.stderr[-400:]
    cmd = [LD, '-dylib', '-arch', 'arm64e', '-platform_version', 'ios', '27.0', '27.0',
           '-install_name', info['install_name'], '-current_version', info['current'],
           '-compatibility_version', info['compat'], '-syslibroot', root,
           '-no_uuid', obj, '-o', out]
    if path != LIBSYSTEM:
        cmd.append(os.path.join(root, LIBSYSTEM.lstrip('/')) if not boot else boot)
    for r_ in info['reexports']:
        child = os.path.join(root, r_.lstrip('/'))
        if os.path.exists(child):
            cmd += ['-reexport_library', child]
    r = subprocess.run(cmd, capture_output=True, text=True)
    os.unlink(obj)
    if r.returncode:
        return path, 'ld: ' + r.stderr[-400:]
    return path, None


def main():
    src, root = sys.argv[1], sys.argv[2]
    jobs = int(sys.argv[sys.argv.index('-j') + 1]) if '-j' in sys.argv else os.cpu_count()
    infos = {}
    for d, _, files in os.walk(src):
        for f in files:
            if f.endswith('.json'):
                p = os.path.join(d, f)
                info = json.load(open(p))
                infos['/' + os.path.relpath(p, src)[:-5]] = info
    # Real path and install name can differ (symlinked framework layouts); map both.
    by_name = {i['install_name']: p for p, i in infos.items()}
    for i in infos.values():
        i['reexports'] = [r for r in i['reexports'] if r in infos or r in by_name]
        i['reexports'] = [r if r in infos else by_name[r] for r in i['reexports']]
    level = {}
    def depth(p, seen=()):
        if p in level:
            return level[p]
        if p in seen:
            return 0
        level[p] = 0
        d = 1 + max([depth(r, seen + (p,)) for r in infos[p]['reexports']], default=-1)
        level[p] = d
        return d
    for p in infos:
        depth(p)
    # Every dylib must link libSystem, and libSystem re-exports libraries that
    # are stand-ins too: link them all against an empty libSystem first.
    boot = os.path.join(root, '.boot', 'libSystem.B.dylib')
    os.makedirs(os.path.dirname(boot), exist_ok=True)
    bs = boot + '.s'
    open(bs, 'w').write('\t.text\n')
    lsys = infos[LIBSYSTEM]
    subprocess.run([CLANG, '-target', TARGET, '-c', bs, '-o', boot + '.o'], check=True)
    # ld64 lets only libsystem_kernel link nothing, so it seeds the chain.
    kern = os.path.join(root, '.boot', 'libsystem_kernel.dylib')
    subprocess.run([LD, '-dylib', '-arch', 'arm64e', '-platform_version', 'ios', '27.0', '27.0',
                    '-install_name', '/usr/lib/system/libsystem_kernel.dylib', boot + '.o', '-o', kern], check=True)
    subprocess.run([LD, '-dylib', '-arch', 'arm64e', '-platform_version', 'ios', '27.0', '27.0', kern,
                    '-install_name', LIBSYSTEM, '-current_version', lsys['current'],
                    '-compatibility_version', lsys['compat'], boot + '.o', '-o', boot], check=True)
    level[LIBSYSTEM] = max(level.values()) + 1
    failed = []
    for lv in range(max(level.values()) + 1):
        wave = [p for p in infos if level[p] == lv]
        with cf.ThreadPoolExecutor(jobs) as ex:
            for path, err in ex.map(lambda p: build(src, root, infos[p], p, boot), wave):
                if err:
                    failed.append((path, err))
        print(f'level {lv}: {len(wave)} images', file=sys.stderr)
    for path, err in failed[:20]:
        print(f'FAILED {path}: {err}', file=sys.stderr)
    print(f'{len(infos) - len(failed)} built, {len(failed)} failed')


if __name__ == '__main__':
    main()
