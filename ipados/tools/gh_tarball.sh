#!/bin/bash
# gh_tarball.sh OWNER/REPO TAG OUT.tar.gz [PREFIX]: rebuild GitHub's /archive/refs/tags/TAG.tar.gz byte-for-byte from a git
# clone (git archive + gzip -n -6, which is how GitHub makes them), for hosts that serve git but not archive downloads.
set -euo pipefail
repo=$1 tag=$2 out=$(realpath -m "$3") prefix=${4:-$(basename "$repo")-${tag#v}/}
d=/home/user/src-git/$(echo "$repo" | tr / _)-$tag
if [ ! -d "$d/.git" ]; then
  mkdir -p /home/user/src-git; cd /home/user/src-git
  [ -z "$(find . -maxdepth 1 -name '*:*')" ] || { echo "colon entries in /home/user/src-git" >&2; exit 1; }
  GIT_LFS_SKIP_SMUDGE=1 git -c advice.detachedHead=false clone -q --depth 1 --branch "$tag" "https://github.com/$repo" "$d"
fi
mkdir -p "$(dirname "$out")"
git -C "$d" archive --format=tar --prefix="$prefix" HEAD | gzip -n -6 > "$out"
sha256sum "$out"
