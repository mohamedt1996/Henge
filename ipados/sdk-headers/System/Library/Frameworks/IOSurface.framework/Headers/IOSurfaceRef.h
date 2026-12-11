/* Hand-written open-source stand-in for the IOSurface C API. Not Apple's header. */
#pragma once
#include <objcgen/_prelude.h>
#include <CoreFoundation/CoreFoundation.h>
#include <mach/mach.h>
#ifdef __cplusplus
extern "C" {
#endif
#define IOSFC_EXTERN extern __attribute__((visibility("default")))
typedef uint32_t IOSurfaceID;
typedef CF_OPTIONS(uint32_t, IOSurfaceLockOptions) { kIOSurfaceLockReadOnly = 0x00000001, kIOSurfaceLockAvoidSync = 0x00000002 };
typedef CF_OPTIONS(uint32_t, IOSurfacePurgeabilityState) {
    kIOSurfacePurgeableNonVolatile = 0, kIOSurfacePurgeableVolatile = 1, kIOSurfacePurgeableEmpty = 2, kIOSurfacePurgeableKeepCurrent = 3 };
enum { kIOSurfaceDefaultCache = 0, kIOSurfaceInhibitCache = 1, kIOSurfaceWriteThruCache = 2, kIOSurfaceCopybackCache = 3,
       kIOSurfaceWriteCombineCache = 4, kIOSurfaceCopybackInnerCache = 5 };
enum { kIOSurfaceMapCacheShift = 8, kIOSurfaceMapDefaultCache = 0 << 8, kIOSurfaceMapInhibitCache = 1 << 8,
       kIOSurfaceMapWriteThruCache = 2 << 8, kIOSurfaceMapCopybackCache = 3 << 8, kIOSurfaceMapWriteCombineCache = 4 << 8,
       kIOSurfaceMapCopybackInnerCache = 5 << 8 };
typedef CF_ENUM(uint32_t, IOSurfaceComponentName) { kIOSurfaceComponentNameUnknown = 0, kIOSurfaceComponentNameAlpha = 1,
    kIOSurfaceComponentNameRed = 2, kIOSurfaceComponentNameGreen = 3, kIOSurfaceComponentNameBlue = 4,
    kIOSurfaceComponentNameLuma = 5, kIOSurfaceComponentNameChromaRed = 6, kIOSurfaceComponentNameChromaBlue = 7 };
IOSFC_EXTERN const CFStringRef kIOSurfaceAllocSize, kIOSurfaceWidth, kIOSurfaceHeight, kIOSurfaceBytesPerRow,
    kIOSurfaceBytesPerElement, kIOSurfaceElementWidth, kIOSurfaceElementHeight, kIOSurfaceOffset, kIOSurfacePlaneInfo,
    kIOSurfacePlaneWidth, kIOSurfacePlaneHeight, kIOSurfacePlaneBytesPerRow, kIOSurfacePlaneOffset, kIOSurfacePlaneSize,
    kIOSurfacePlaneBase, kIOSurfacePlaneBitsPerElement, kIOSurfacePlaneBytesPerElement, kIOSurfacePlaneElementWidth,
    kIOSurfacePlaneElementHeight, kIOSurfaceCacheMode, kIOSurfaceIsGlobal, kIOSurfacePixelFormat, kIOSurfacePixelSizeCastingAllowed,
    kIOSurfacePlaneComponentBitDepths, kIOSurfacePlaneComponentBitOffsets, kIOSurfaceName, kIOSurfaceColorSpace,
    kIOSurfaceICCProfile, kIOSurfaceYCbCrMatrix;
IOSFC_EXTERN CFTypeID IOSurfaceGetTypeID(void);
IOSFC_EXTERN IOSurfaceRef _Nullable IOSurfaceCreate(CFDictionaryRef properties);
IOSFC_EXTERN IOSurfaceRef _Nullable IOSurfaceLookup(IOSurfaceID csid);
IOSFC_EXTERN IOSurfaceID IOSurfaceGetID(IOSurfaceRef buffer);
IOSFC_EXTERN kern_return_t IOSurfaceLock(IOSurfaceRef buffer, IOSurfaceLockOptions options, uint32_t *_Nullable seed);
IOSFC_EXTERN kern_return_t IOSurfaceUnlock(IOSurfaceRef buffer, IOSurfaceLockOptions options, uint32_t *_Nullable seed);
IOSFC_EXTERN size_t IOSurfaceGetAllocSize(IOSurfaceRef), IOSurfaceGetWidth(IOSurfaceRef), IOSurfaceGetHeight(IOSurfaceRef),
    IOSurfaceGetBytesPerElement(IOSurfaceRef), IOSurfaceGetBytesPerRow(IOSurfaceRef), IOSurfaceGetElementWidth(IOSurfaceRef),
    IOSurfaceGetElementHeight(IOSurfaceRef), IOSurfaceGetPlaneCount(IOSurfaceRef);
IOSFC_EXTERN void *IOSurfaceGetBaseAddress(IOSurfaceRef);
IOSFC_EXTERN OSType IOSurfaceGetPixelFormat(IOSurfaceRef);
IOSFC_EXTERN uint32_t IOSurfaceGetSeed(IOSurfaceRef);
IOSFC_EXTERN uint32_t IOSurfaceGetCacheMode(IOSurfaceRef);
IOSFC_EXTERN size_t IOSurfaceGetWidthOfPlane(IOSurfaceRef, size_t), IOSurfaceGetHeightOfPlane(IOSurfaceRef, size_t),
    IOSurfaceGetBytesPerElementOfPlane(IOSurfaceRef, size_t), IOSurfaceGetBytesPerRowOfPlane(IOSurfaceRef, size_t),
    IOSurfaceGetElementWidthOfPlane(IOSurfaceRef, size_t), IOSurfaceGetElementHeightOfPlane(IOSurfaceRef, size_t);
IOSFC_EXTERN void *IOSurfaceGetBaseAddressOfPlane(IOSurfaceRef, size_t);
IOSFC_EXTERN void IOSurfaceSetValue(IOSurfaceRef, CFStringRef, CFTypeRef);
IOSFC_EXTERN CFTypeRef _Nullable IOSurfaceCopyValue(IOSurfaceRef, CFStringRef);
IOSFC_EXTERN void IOSurfaceRemoveValue(IOSurfaceRef, CFStringRef);
IOSFC_EXTERN void IOSurfaceSetValues(IOSurfaceRef, CFDictionaryRef);
IOSFC_EXTERN CFDictionaryRef _Nullable IOSurfaceCopyAllValues(IOSurfaceRef);
IOSFC_EXTERN void IOSurfaceRemoveAllValues(IOSurfaceRef);
IOSFC_EXTERN mach_port_t IOSurfaceCreateMachPort(IOSurfaceRef);
IOSFC_EXTERN IOSurfaceRef _Nullable IOSurfaceLookupFromMachPort(mach_port_t);
IOSFC_EXTERN size_t IOSurfaceGetPropertyMaximum(CFStringRef), IOSurfaceGetPropertyAlignment(CFStringRef);
IOSFC_EXTERN size_t IOSurfaceAlignProperty(CFStringRef, size_t);
IOSFC_EXTERN void IOSurfaceIncrementUseCount(IOSurfaceRef), IOSurfaceDecrementUseCount(IOSurfaceRef);
IOSFC_EXTERN int32_t IOSurfaceGetUseCount(IOSurfaceRef);
IOSFC_EXTERN Boolean IOSurfaceIsInUse(IOSurfaceRef);
IOSFC_EXTERN Boolean IOSurfaceAllowsPixelSizeCasting(IOSurfaceRef);
IOSFC_EXTERN kern_return_t IOSurfaceSetPurgeable(IOSurfaceRef, uint32_t, uint32_t *_Nullable);
#ifdef __cplusplus
}
#endif
