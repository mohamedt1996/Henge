#!/bin/bash
# relib.sh: rebuild the engine and the rig's app
set -e
W=/home/user/qrig/reims-work; cd $W/reims-vgpu
CARGO_TARGET_DIR=$W/target RUSTUP_TOOLCHAIN=nightly-2026-11-03-x86_64-unknown-linux-gnu cargo build --release --target x86_64-unknown-linux-gnu -p reims-vgpu-c --no-default-features --features vulkan 2>&1 | grep -E "^error|^warning: unused|-->|Finished" | head -30
cp $W/target/x86_64-unknown-linux-gnu/release/libreims_vgpu*.a /home/user/qrig/reims-out/lib/libreims_vgpu.a
cd /home/user/qrig; gcc -O1 -I/home/user/Henge/android/gpu/reims -I/home/user/Henge/android/gpu -Ireims-out/include app.c /home/user/Henge/android/gpu/reims/host.c noturnip.c reims-out/lib/libreims_vgpu.a -lm -lpthread -ldl -lgcc_s -o app.new && mv app.new app
