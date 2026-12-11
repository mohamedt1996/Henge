#!/bin/bash
# fill_headers.sh SDK SOURCE.c [clang flags...]: copy each header the compile reports missing from the open-source trees.
S=$1; SRC=$2; shift 2
CC=/opt/unixnu-linux/llvm/bin/clang; X=/home/user/ext2/UniXNU/out/feeds/xnu-3199e8bc
FR=/home/user/ext2/UniXNU/out/droidvm/ipados-27.0.1-24A446/droidvm_ipados27/tree/.cache/fakeroot
for i in $(seq 1 60); do
  e=$($CC -target arm64e-apple-ios27.0 -isysroot $S -fblocks "$@" -fsyntax-only $SRC 2>&1 | grep -m1 -oE "'[^']+' file not found" | cut -d"'" -f2)
  [ -z "$e" ] && break
  c=$(find $X/libsyscall /home/user/ref/oss $FR -path "*/$e" -not -path "*/tests/*" -not -path "*xclave*" -not -path "*riverkit*" -not -path "*/kernel_sdkroot/*" 2>/dev/null | head -1)
  echo "$e <- ${c:-NONE}"; [ -z "$c" ] && break
  mkdir -p $S/usr/include/$(dirname $e); cp $c $S/usr/include/$e
done
