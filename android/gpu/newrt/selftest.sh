#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# The driver test's self-test on this machine: builds the probe for the host and runs it on lavapipe, which meets
# the new runtime's floor (metal2vulkan's own CI runs it there), so the report must say PASSES.
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
NEWRT_HOST=1 "$HERE/build.sh"
cc -O1 -o "$HERE/out/host/selftest" "$HERE/selftest.c" -ldl
ICD=${LVP_ICD:-$(ls /usr/share/vulkan/icd.d/lvp_icd*.json /opt/lavapipe/lvp_icd.json 2>/dev/null | head -n1)}
[ -n "$ICD" ] || { echo "newrt selftest: no lavapipe ICD" >&2; exit 1; }
VK_ICD_FILENAMES=$ICD VK_DRIVER_FILES=$ICD "$HERE/out/host/selftest" "$HERE/out/host/libhenge_m2v_probe.so" | tee "$HERE/out/host/selftest.txt"
grep -q PASSES "$HERE/out/host/selftest.txt"
