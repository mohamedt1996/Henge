#!/bin/sh
# Ambrosia (github.com/steelbrain/ambrosia), the open boot firmware Settings > Boot firmware: Ambrosia boots the Mac
# through, in place of AVPBooter and iBoot. Builds its image and a configuration bundle that puts the kernel's log on
# the serial console (the engine's log), into the APK's assets:
#   android/ambrosia/build.sh [assets dir]   (default android/apk/app/src/main/assets/ambrosia)
# Needs rustup (the toolchain Ambrosia pins comes with its first build), git and make. AMBROSIA_REV pins the commit.
set -eu
AMBROSIA_REV=${AMBROSIA_REV:-0257e58decd26a654de72ebbe368501761654b9a} # 2026-12-11
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=${1:-$root/android/apk/app/src/main/assets/ambrosia}
work=${AMBROSIA_WORK:-$here/work}
mkdir -p "$work" "$out"
if [ ! -d "$work/src/.git" ]; then
    git init -q "$work/src"
    git -C "$work/src" remote add origin https://github.com/steelbrain/ambrosia
fi
if [ "$(git -C "$work/src" rev-parse -q --verify HEAD 2>/dev/null || true)" != "$AMBROSIA_REV" ]; then
    git -C "$work/src" fetch -q --depth 1 origin "$AMBROSIA_REV"
    git -C "$work/src" checkout -q --force FETCH_HEAD
fi
cd "$work/src"
# Henge keeps Apple's paravirtual display (the arm-io nodes gfx and iosurface-mapper), which Ambrosia takes out of the
# device tree: macOS then drives it with Apple's own driver, as on Apple's boot, through Henge's GPU device at
# 0x30200000 (below 1 GB, so Gunyah hands its accesses to Henge too), its work in the Mac's own RAM.
git checkout -q -- crates/ambrosia/src/tree.rs
sed -i 's/for name in \["gfx", "iosurface-mapper", other_clock\] {/for name in [other_clock] {/' crates/ambrosia/src/tree.rs
grep -q 'for name in \[other_clock\] {' crates/ambrosia/src/tree.rs || { echo "ambrosia: tree.rs changed: Apple's display not kept" >&2; exit 1; }
make image
cargo build -q --release -p ambrosia-bundle
cp "$here/verbose.plist" "$work/config.plist"
target/release/ambrosia-bundle create --config "$work/config.plist" --output "$work/verbose.cpio"
cp target/ambrosia.bin "$out/ambrosia.bin"
cp "$work/verbose.cpio" "$out/verbose.cpio"
echo "ambrosia $AMBROSIA_REV: $(wc -c < "$out/ambrosia.bin") bytes, bundle $(wc -c < "$out/verbose.cpio") bytes -> $out"

# 0.3.138, Settings > GPU device: Today's runtime: today's reims-vgpu's driver module for Ambrosia
# (firmware/ambrosia/ReimsGraphicsModule.c, GPL-2.0-or-later OR LGPL-3.0-or-later), which finds the reims-graphics
# PCI device, places its BARs in the PCIe window and sets a mode; Ambrosia then draws its console on it and hands the
# framebuffer to the kernel. rgfx.cpio: verbose.plist's boot arguments with Graphics > Driver. No kexts yet.
# A failure here leaves rgfx.cpio out (the app then boots with verbose.cpio and says so).
REIMS_REV=${REIMS_REV:-d06718de7bf23fa45668bd84c056a1ec6045c893} # android/gpu/rgfx/build.sh's
(
    set -eu
    r="$work/reims"
    if [ ! -d "$r/.git" ]; then
        git init -q "$r"
        git -C "$r" remote add origin https://github.com/steelbrain/reims-vgpu
        git -C "$r" sparse-checkout set firmware/ambrosia crates/reims-vgpu-graphics/include
    fi
    if [ "$(git -C "$r" rev-parse -q --verify HEAD 2>/dev/null || true)" != "$REIMS_REV" ]; then
        git -C "$r" fetch -q --depth 1 --filter=blob:none origin "$REIMS_REV"
        git -C "$r" checkout -q --force FETCH_HEAD
    fi
    LD=ld.lld
    command -v ld.lld >/dev/null 2>&1 || LD=$(ls /usr/bin/ld.lld-* 2>/dev/null | sort -V | tail -n 1)
    [ -n "$LD" ] || { echo "ambrosia: no ld.lld for the GPU module" >&2; exit 1; }
    make -s -C "$r/firmware/ambrosia" LD="$LD" BUILD="$work/rgfx-build" "$work/rgfx-build/ReimsGraphics.elf"
    boot=$(sed -n 's:.*<string>\(.*\)</string>.*:\1:p' "$here/verbose.plist" | head -n 1)
    cat > "$work/rgfx.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0">
<dict>
  <key>BootArgs</key>
  <string>$boot</string>
  <key>Graphics</key>
  <dict>
    <key>Driver</key>
    <string>Drivers/ReimsGraphics.elf</string>
  </dict>
</dict>
</plist>
PLIST
    target/release/ambrosia-bundle create --config "$work/rgfx.plist" --driver "$work/rgfx-build/ReimsGraphics.elf" \
        --output "$work/rgfx.cpio"
    cp "$work/rgfx.cpio" "$out/rgfx.cpio"
    echo "ambrosia: today's runtime's GPU module, reims-vgpu $REIMS_REV: bundle $(wc -c < "$out/rgfx.cpio") bytes -> $out"
) || { rm -f "$out/rgfx.cpio"; echo "ambrosia: today's runtime's GPU module did not build; rgfx.cpio left out" >&2; }
