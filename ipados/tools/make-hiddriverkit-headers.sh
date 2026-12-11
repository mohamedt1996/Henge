#!/bin/bash
# Linux stand-in for the macOS SDK's Kernel.framework HIDDriverKit headers: the pinned IOHIDFamily's .iig files run through
# iig-port, with xnu's own iig flags (iokit/DriverKit/Makefile), into the fakeroot's Kernel.framework.
set -euo pipefail
TREE=$1
H=$TREE/.cache/fakeroot/System/Library/Frameworks/Kernel.framework/Versions/A/Headers
FAM=$TREE/refer/IOHIDFamily
X=$TREE/.cache/xnu-work
OBJ=$TREE/build/xnu/ios-obj
OUT=$H/HIDDriverKit
WORK=$(mktemp -d)
mkdir -p "$OUT" "$WORK/inc/HIDDriverKit"
cp "$FAM"/IOHIDFamily/IOHIDDeviceTypes.h "$WORK/inc/HIDDriverKit/"
cp "$FAM"/IOHIDFamily/IOHIDDeviceTypes.h "$OUT/"
for iig in "$FAM"/HIDDriverKit/*.iig; do
  name=$(basename "$iig" .iig)
  cp "$iig" "$OUT/$name.iig"
  /opt/unixnu-linux/XcodeDefault.xctoolchain/usr/bin/iig --def "$iig" --header "$OUT/$name.h" --impl "$WORK/$name.iig.cpp" \
    --framework-name HIDDriverKit -- -I"$X/iokit" -I"$X/osfmk" -I"$X/bsd" -I"$OBJ/bsd" -I"$WORK/inc" \
    -isysroot "$TREE/.cache/fakeroot" -I"$OBJ/EXPORT_HDRS/bsd" -I"$OBJ/EXPORT_HDRS/osfmk" -I"$OBJ/EXPORT_HDRS/iokit" -I"$OBJ/EXPORT_HDRS/libkern" -I"$X/libkern" -I"$X/EXTERNAL_HEADERS" -I"$TREE/.cache/fakeroot/usr/include" -x c++ -std=gnu++2b -D__IIG=1 -DXNU_PLATFORM_DriverKit=1 --target=arm64e-apple-driverkit25.0 -DDRIVERKIT_PRIVATE=1 -DPRIVATE_WIFI_ONLY=1
  echo "generated HIDDriverKit/$name.h"
done
rm -rf "$WORK"
