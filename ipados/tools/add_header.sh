#!/bin/bash
# add_header.sh SDK HEADER: copy HEADER (as included, e.g. sys/proc_info.h) into SDK/usr/include from the open-source trees.
S=$1; e=$2
X=/home/user/ext2/UniXNU/out/feeds/xnu-3199e8bc
FR=/home/user/ext2/UniXNU/out/droidvm/ipados-27.0.1-24A446/droidvm_ipados27/tree/.cache/fakeroot
c=$(find $FR/usr/include $X/libsyscall /home/user/ref/oss $X/bsd $X/osfmk $X/libkern $FR -path "*/$e" -not -path "*/tests/*" -not -path "*xclave*" \
      -not -path "*riverkit*" -not -path "*/kernel_sdkroot/*" -not -path "*/System/Library/Frameworks/Kernel.framework/*" 2>/dev/null | head -1)
[ -n "$c" ] || { echo "$e <- NONE"; exit 1; }
mkdir -p "$S/usr/include/$(dirname "$e")"; cp "$c" "$S/usr/include/$e"; echo "$e <- $c"
