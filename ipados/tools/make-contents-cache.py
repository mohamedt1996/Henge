#!/usr/bin/env python3
"""Write a GitHub-contents-API-shaped JSON listing for a directory of a local git checkout (file:// download URLs)."""
import json, subprocess, sys
from pathlib import Path
repo, subdir, out = Path(sys.argv[1]), sys.argv[2], Path(sys.argv[3])
entries = []
for line in subprocess.run(['git', '-C', repo, 'ls-tree', 'HEAD', subdir + '/'], capture_output=True, text=True, check=True).stdout.splitlines():
    meta, path = line.split('\t', 1)
    mode, kind, sha = meta.split()
    name = path.rsplit('/', 1)[-1]
    entries.append({'name': name, 'path': path, 'sha': sha, 'type': 'file' if kind == 'blob' else 'dir',
                    'download_url': (repo.resolve() / path).as_uri() if kind == 'blob' else None})
out.write_text(json.dumps(entries, indent=1))
print(out, len(entries))
