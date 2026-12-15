#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Graphics: rgfx. Today's reims-vgpu (its own PCI GPU, rvg_graphics_device_*) for the tablet, as
# libhenge_rgfx.so in android/gpu/rgfx/out/: its own library, because its symbols clash with the
# older libreims_vgpu.a that libhengegpu.so links (android/gpu/reims).
#
#   android/gpu/rgfx/build.sh      needs git, rustup, python3 and an NDK
#                                  (ANDROID_NDK_LATEST_HOME, ANDROID_NDK_HOME or ANDROID_NDK_ROOT)
set -eu

REIMS_REPO=https://github.com/steelbrain/reims-vgpu
REIMS_REV=d06718de7bf23fa45668bd84c056a1ec6045c893
M2V_REPO=https://github.com/steelbrain/metal2vulkan
M2V_REV=be289d6d80ebe0f837402283ef1805ba4ab09677 # the commit that reims-vgpu rev names
API=29
TARGET=aarch64-linux-android

HERE=$(cd "$(dirname "$0")" && pwd)
WORK=${RGFX_WORK:-$HERE/work}
OUT=$HERE/out
NDK=${ANDROID_NDK_LATEST_HOME:-${ANDROID_NDK_HOME:-${ANDROID_NDK_ROOT:-}}}
[ -n "$NDK" ] && [ -d "$NDK" ] || { echo "rgfx: no Android NDK (set ANDROID_NDK_HOME)" >&2; exit 1; }

fetch() { # repo rev dir sparse-paths...
    repo=$1 rev=$2 dir=$3; shift 3
    if [ "$(git -C "$dir" rev-parse HEAD 2>/dev/null)" = "$rev" ]; then
        git -C "$dir" checkout -q -- . && git -C "$dir" clean -qfd
        return
    fi
    rm -rf "$dir"
    git init -q "$dir"
    git -C "$dir" remote add origin "$repo"
    git -C "$dir" sparse-checkout set --no-cone "$@"
    git -C "$dir" fetch -q --depth 1 --filter=blob:none origin "$rev"
    git -C "$dir" checkout -q FETCH_HEAD
}
mkdir -p "$WORK"
fetch "$REIMS_REPO" "$REIMS_REV" "$WORK/reims-vgpu" '/*' '!/tests/suite/' '!/vendor/' '!/assets/'
fetch "$M2V_REPO" "$M2V_REV" "$WORK/metal2vulkan" '/*' '!/crates/metal2vulkan-validation/' '!/crates/metal2vulkan-conformance/' \
    '!/crates/metal2vulkan-harness/' '!/crates/metal2vulkan-devtools/'

python3 "$HERE/port.py" "$WORK/reims-vgpu" "$WORK/metal2vulkan"
python3 "$HERE/region_fd.py" "$WORK/reims-vgpu"

cat >> "$WORK/reims-vgpu/Cargo.toml" <<EOT

# Henge's Android build: metal2vulkan ported by port.py.
[patch."$M2V_REPO"]
metal2vulkan = { path = "$WORK/metal2vulkan/crates/metal2vulkan" }
metal2vulkan-runtime = { path = "$WORK/metal2vulkan/crates/metal2vulkan-runtime" }
metal2vulkan-air = { path = "$WORK/metal2vulkan/crates/metal2vulkan-air" }
EOT
python3 - "$WORK/metal2vulkan/Cargo.toml" <<'EOT'
import re, sys
p = sys.argv[1]
s = open(p).read()
s = re.sub(r'members\s*=\s*\[[^\]]*\]', 'members = ["crates/metal2vulkan", "crates/metal2vulkan-runtime", "crates/metal2vulkan-air"]', s, count=1)
open(p, 'w').write(s)
EOT

TOOLCHAIN=$(sed -n 's/^channel *= *"\(.*\)"/\1/p' "$WORK/reims-vgpu/rust-toolchain.toml")
rustup toolchain install "$TOOLCHAIN" --profile minimal --target "$TARGET" --no-self-update
CLANG=$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin
export CC_aarch64_linux_android="$CLANG/$TARGET$API-clang"
export AR_aarch64_linux_android="$CLANG/llvm-ar"
export CARGO_TARGET_AARCH64_LINUX_ANDROID_LINKER="$CC_aarch64_linux_android"
export CARGO_TARGET_DIR="${CARGO_TARGET_DIR:-$WORK/target}"
# LSE atomics as on Apple's CPUs; the tablet's cores are ARMv9. The library's own name inside it.
export CARGO_TARGET_AARCH64_LINUX_ANDROID_RUSTFLAGS="-C target-feature=+v8.2a,+lse,+rcpc,+crc,+aes,+sha2 -C link-arg=-Wl,-soname,libhenge_rgfx.so"

cd "$WORK/reims-vgpu"
RUSTUP_TOOLCHAIN=$TOOLCHAIN cargo build --release --target "$TARGET" -p reims-vgpu-c --no-default-features --features vulkan

mkdir -p "$OUT/include"
cp "$CARGO_TARGET_DIR/$TARGET/release/libreims_vgpu_c.so" "$OUT/libhenge_rgfx.so"
"$CLANG/llvm-strip" "$OUT/libhenge_rgfx.so"
cp crates/reims-vgpu-c/include/reims_vgpu.h "$OUT/include/"
echo "rgfx: $OUT/libhenge_rgfx.so ($(stat -c %s "$OUT/libhenge_rgfx.so") bytes)"
"$CLANG/llvm-readelf" -d "$OUT/libhenge_rgfx.so" | grep -E 'NEEDED|SONAME' || true
