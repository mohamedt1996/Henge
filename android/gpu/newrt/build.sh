#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# The driver test of the new GPU runtime (README.md): builds libhenge_m2v_probe.so from metal2vulkan's
# metal2vulkan-runtime at the commit reims-vgpu's master names, into android/gpu/newrt/out/<target>/.
#
#   android/gpu/newrt/build.sh            for the tablet: needs git, rustup, python3 and an NDK
#                                         (ANDROID_NDK_LATEST_HOME, ANDROID_NDK_HOME or ANDROID_NDK_ROOT)
#   NEWRT_HOST=1 android/gpu/newrt/build.sh   for this machine, for selftest.sh (lavapipe)
set -eu

M2V_REPO=https://github.com/steelbrain/metal2vulkan
M2V_REV=12dc61d746767e914573bec62ed0fdf4bcf17ffd # the rev reims-vgpu f4a6ae562 (master, 2026-12-10) names
TOOLCHAIN=nightly-2026-11-03                     # metal2vulkan's rust-toolchain.toml at that rev
API=29
HERE=$(cd "$(dirname "$0")" && pwd)
WORK=${NEWRT_WORK:-$HERE/work}
mkdir -p "$WORK"

dir=$WORK/metal2vulkan
if [ "$(git -C "$dir" rev-parse HEAD 2>/dev/null)" = "$M2V_REV" ]; then
    git -C "$dir" checkout -q -- . && git -C "$dir" clean -qfd
else
    rm -rf "$dir"
    git init -q "$dir"
    git -C "$dir" remote add origin "$M2V_REPO"
    git -C "$dir" sparse-checkout set --no-cone '/*' '!/crates/metal2vulkan-validation/' '!/crates/metal2vulkan-conformance/' \
        '!/crates/metal2vulkan-harness/' '!/crates/metal2vulkan-devtools/'
    git -C "$dir" fetch -q --depth 1 --filter=blob:none origin "$M2V_REV"
    git -C "$dir" checkout -q FETCH_HEAD
fi
python3 "$HERE/port.py" "$dir"

rm -rf "$WORK/probe"
cp -r "$HERE/probe" "$WORK/probe"
sed -i "s|M2V_DIR|$dir|" "$WORK/probe/Cargo.toml"
export HENGE_M2V_REV=$M2V_REV
export CARGO_TARGET_DIR="${CARGO_TARGET_DIR:-$WORK/target}"

if [ -n "${NEWRT_HOST:-}" ]; then
    rustup toolchain install "$TOOLCHAIN" --profile minimal --no-self-update
    (cd "$WORK/probe" && RUSTUP_TOOLCHAIN=$TOOLCHAIN cargo build --release)
    mkdir -p "$HERE/out/host"
    cp "$CARGO_TARGET_DIR/release/libhenge_m2v_probe.so" "$HERE/out/host/"
    echo "newrt: $HERE/out/host/libhenge_m2v_probe.so"
    exit 0
fi

TARGET=aarch64-linux-android
NDK=${ANDROID_NDK_LATEST_HOME:-${ANDROID_NDK_HOME:-${ANDROID_NDK_ROOT:-}}}
[ -n "$NDK" ] && [ -d "$NDK" ] || { echo "newrt: no Android NDK (set ANDROID_NDK_HOME)" >&2; exit 1; }
rustup toolchain install "$TOOLCHAIN" --profile minimal --target "$TARGET" --no-self-update
CLANG=$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin
export CC_aarch64_linux_android="$CLANG/$TARGET$API-clang"
export AR_aarch64_linux_android="$CLANG/llvm-ar"
export CARGO_TARGET_AARCH64_LINUX_ANDROID_LINKER="$CC_aarch64_linux_android"
export CARGO_TARGET_AARCH64_LINUX_ANDROID_RUSTFLAGS="-C target-feature=+v8.2a,+lse,+rcpc,+crc,+aes,+sha2"
(cd "$WORK/probe" && RUSTUP_TOOLCHAIN=$TOOLCHAIN cargo build --release --target "$TARGET")
mkdir -p "$HERE/out/$TARGET"
cp "$CARGO_TARGET_DIR/$TARGET/release/libhenge_m2v_probe.so" "$HERE/out/$TARGET/"
echo "newrt: $HERE/out/$TARGET/libhenge_m2v_probe.so"
