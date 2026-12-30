#!/bin/bash
# Lay out an iPhoneOS-style header tree from open-source parts:
#   xnu's exported headers (the UniXNU fakeroot), Apple's open-source Libc, libpthread, libplatform, libmalloc,
#   libdispatch, objc4, libclosure, CommonCrypto, dyld, Libinfo, Libm, cctools' mach-o headers, and libc++ from LLVM.
# make_sdk_headers.sh SDKROOT
set -euo pipefail
SDK=$1
OSS=/home/user/ref/oss
FAKEROOT=/home/user/ext2/UniXNU/out/droidvm/ipados-27.0.1-24A446/droidvm_ipados27/tree/.cache/fakeroot
INC=$SDK/usr/include
mkdir -p "$INC"

cp -a "$FAKEROOT/usr/include/." "$INC/"                       # xnu: sys, mach, machine, net*, os/base.h, Availability
# Libc, with its own install script (unifdef for iphoneos)
rm -rf /tmp/libc-dst /tmp/libc-derived; mkdir -p /tmp/libc-dst /tmp/libc-derived
(cd $OSS/Libc && env SRCROOT=$PWD DSTROOT=/tmp/libc-dst DERIVED_FILES_DIR=/tmp/libc-derived ARCHS=arm64e CURRENT_ARCH=arm64e \
    VARIANT_PLATFORM_NAME=iphoneos PLATFORM_NAME=iphoneos DEPLOYMENT_LOCATION=YES SDK_INSTALL_HEADERS_ROOT= \
    bash xcodescripts/headers.sh >/tmp/libc-hdr.log 2>&1)
cp -a /tmp/libc-dst/usr/include/. "$INC/"

# libpthread: top level and pthread/
mkdir -p "$INC/pthread" "$INC/sys/_pthread"
cp $OSS/libpthread/include/pthread/{pthread.h,pthread_impl.h,pthread_spis.h,sched.h,qos.h,spawn.h,stack_np.h,introspection.h} "$INC/pthread/"
cp $OSS/libpthread/include/pthread/{pthread.h,pthread_impl.h,pthread_spis.h,sched.h} "$INC/"
cp $OSS/libpthread/include/sys/qos.h "$INC/sys/"
cp $OSS/libpthread/include/sys/_pthread/*.h "$INC/sys/_pthread/"

# libplatform, libmalloc
mkdir -p "$INC/libkern" "$INC/os" "$INC/malloc"
cp $OSS/libplatform/include/libkern/*.h "$INC/libkern/"
cp $OSS/libplatform/include/os/{lock.h,os_sync_wait_on_address.h} "$INC/os/"
cp $OSS/libplatform/include/{setjmp.h,ucontext.h} "$INC/"
cp $OSS/libmalloc/include/malloc/{_malloc.h,_malloc_type.h,_platform.h,_ptrcheck.h,malloc.h} "$INC/malloc/"

# libdispatch
mkdir -p "$INC/dispatch"
cp $OSS/libdispatch/dispatch/{base.h,block.h,data.h,dispatch.h,group.h,introspection.h,io.h,object.h,once.h,queue.h,semaphore.h,source.h,time.h,workloop.h} "$INC/dispatch/"
cp $OSS/libdispatch/os/{object.h,clock.h,workgroup.h,workgroup_base.h,workgroup_interval.h,workgroup_object.h,workgroup_parallel.h} "$INC/os/"

# objc4 public runtime headers
mkdir -p "$INC/objc"
for h in NSObjCRuntime.h NSObject.h Object.h Protocol.h hashtable.h hashtable2.h message.h objc-api.h objc-auto.h \
         objc-exception.h objc-load.h objc-runtime.h objc-sync.h objc.h runtime.h objc-class.h; do
    cp $OSS/objc4/runtime/$h "$INC/objc/"
done

# Blocks, CommonCrypto, dyld
cp $OSS/libclosure/Block.h "$INC/"
mkdir -p "$INC/CommonCrypto"
cp $OSS/CommonCrypto/include/{CommonCrypto.h,CommonCryptoError.h,CommonCryptor.h,CommonDigest.h,CommonHMAC.h,CommonKeyDerivation.h,CommonRandom.h,CommonSymmetricKeywrap.h} "$INC/CommonCrypto/"
cp $OSS/dyld/include/dlfcn.h "$INC/"
mkdir -p "$INC/mach-o"
cp /home/user/build/cctools-port/cctools/include/mach-o/*.h "$INC/mach-o/" 2>/dev/null || true
cp $OSS/dyld/include/mach-o/{dyld.h,dyld_images.h,fixup-chains.h,utils.h,function-variant-macros.h} "$INC/mach-o/"

# Libinfo
cp $OSS/Libinfo/lookup.subproj/{grp.h,netdb.h,pwd.h,ifaddrs.h} "$INC/" 2>/dev/null || true
for h in $OSS/Libinfo/*/{ifaddrs.h,bootparams.h,aliasdb.h,printerdb.h,membership.h,ntsid.h}; do [ -f "$h" ] && cp "$h" "$INC/"; done

# Libm
cp $OSS/Libm/Source/ARM/math.h "$INC/math.h" 2>/dev/null || cp $OSS/Libm/Source/math.h "$INC/math.h"

# zlib (the generic zlib.h/zconf.h)
cp /usr/include/zlib.h /usr/include/zconf.h "$INC/"

echo "headers in $INC: $(find "$INC" -type f | wc -l)"
