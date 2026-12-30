/* Hand-written open-source stand-in for the CoreVideo C API (common core). Not Apple's header. */
#pragma once
#include <objcgen/_prelude.h>
#include <CoreFoundation/CoreFoundation.h>
#include <IOSurface/IOSurfaceRef.h>
#ifdef __cplusplus
extern "C" {
#endif
#define CV_EXPORT extern __attribute__((visibility("default")))
#define CV_INLINE static inline
typedef int32_t CVReturn;
enum { kCVReturnSuccess = 0, kCVReturnFirst = -6660, kCVReturnError = -6660, kCVReturnInvalidArgument = -6661,
       kCVReturnAllocationFailed = -6662, kCVReturnUnsupported = -6663, kCVReturnInvalidPixelFormat = -6680,
       kCVReturnInvalidSize = -6681, kCVReturnInvalidPixelBufferAttributes = -6682, kCVReturnPixelBufferNotOpenGLCompatible = -6683,
       kCVReturnPixelBufferNotMetalCompatible = -6684, kCVReturnWouldExceedAllocationThreshold = -6689,
       kCVReturnPoolAllocationFailed = -6690, kCVReturnInvalidPoolAttributes = -6691, kCVReturnRetry = -6692 };
typedef CF_OPTIONS(uint64_t, CVPixelBufferLockFlags) { kCVPixelBufferLock_ReadOnly = 0x00000001 };
enum {
    kCVPixelFormatType_1Monochrome = 0x00000001, kCVPixelFormatType_16BE555 = 0x00000010, kCVPixelFormatType_24RGB = 0x00000018,
    kCVPixelFormatType_32ARGB = 0x00000020, kCVPixelFormatType_32BGRA = 'BGRA', kCVPixelFormatType_32ABGR = 'ABGR',
    kCVPixelFormatType_32RGBA = 'RGBA', kCVPixelFormatType_64RGBAHalf = 'RGhA', kCVPixelFormatType_128RGBAFloat = 'RGfA',
    kCVPixelFormatType_OneComponent8 = 'L008', kCVPixelFormatType_OneComponent16Half = 'L00h',
    kCVPixelFormatType_OneComponent32Float = 'L00f', kCVPixelFormatType_TwoComponent8 = '2C08',
    kCVPixelFormatType_422YpCbCr8 = '2vuy', kCVPixelFormatType_422YpCbCr8_yuvs = 'yuvs',
    kCVPixelFormatType_420YpCbCr8Planar = 'y420', kCVPixelFormatType_420YpCbCr8PlanarFullRange = 'f420',
    kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange = '420v', kCVPixelFormatType_420YpCbCr8BiPlanarFullRange = '420f',
    kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange = 'x420', kCVPixelFormatType_420YpCbCr10BiPlanarFullRange = 'xf20',
    kCVPixelFormatType_30RGBLEPackedWideGamut = 'w30r', kCVPixelFormatType_ARGB2101010LEPacked = 'l10r',
    kCVPixelFormatType_DepthFloat32 = 'fdep', kCVPixelFormatType_DisparityFloat16 = 'hdis' };
CV_EXPORT const CFStringRef kCVPixelBufferPixelFormatTypeKey, kCVPixelBufferWidthKey, kCVPixelBufferHeightKey,
    kCVPixelBufferBytesPerRowAlignmentKey, kCVPixelBufferIOSurfacePropertiesKey, kCVPixelBufferMetalCompatibilityKey,
    kCVPixelBufferOpenGLESCompatibilityKey, kCVPixelBufferCGImageCompatibilityKey, kCVPixelBufferCGBitmapContextCompatibilityKey,
    kCVPixelBufferExtendedPixelsLeftKey, kCVPixelBufferExtendedPixelsTopKey, kCVPixelBufferExtendedPixelsRightKey,
    kCVPixelBufferExtendedPixelsBottomKey, kCVPixelBufferPlaneAlignmentKey, kCVPixelBufferPoolMinimumBufferCountKey,
    kCVImageBufferColorPrimariesKey, kCVImageBufferTransferFunctionKey, kCVImageBufferYCbCrMatrixKey,
    kCVImageBufferYCbCrMatrix_ITU_R_709_2, kCVImageBufferYCbCrMatrix_ITU_R_601_4, kCVImageBufferColorPrimaries_ITU_R_709_2,
    kCVImageBufferTransferFunction_ITU_R_709_2, kCVMetalTextureUsage;
CV_EXPORT CFTypeID CVPixelBufferGetTypeID(void);
CV_EXPORT CVBufferRef CVBufferRetain(CVBufferRef);
CV_EXPORT void CVBufferRelease(CVBufferRef);
CV_EXPORT CFTypeRef CVBufferCopyAttachment(CVBufferRef, CFStringRef, void *attachmentMode);
CV_EXPORT void CVBufferSetAttachment(CVBufferRef, CFStringRef, CFTypeRef, uint32_t attachmentMode);
CV_EXPORT CVPixelBufferRef CVPixelBufferRetain(CVPixelBufferRef);
CV_EXPORT void CVPixelBufferRelease(CVPixelBufferRef);
typedef void (*CVPixelBufferReleaseBytesCallback)(void *releaseRefCon, const void *baseAddress);
CV_EXPORT CVReturn CVPixelBufferCreate(CFAllocatorRef, size_t width, size_t height, OSType pixelFormatType,
                                       CFDictionaryRef pixelBufferAttributes, CVPixelBufferRef *pixelBufferOut);
CV_EXPORT CVReturn CVPixelBufferCreateWithBytes(CFAllocatorRef, size_t width, size_t height, OSType pixelFormatType, void *baseAddress,
    size_t bytesPerRow, CVPixelBufferReleaseBytesCallback releaseCallback, void *releaseRefCon, CFDictionaryRef pixelBufferAttributes,
    CVPixelBufferRef *pixelBufferOut);
CV_EXPORT CVReturn CVPixelBufferCreateWithIOSurface(CFAllocatorRef, IOSurfaceRef surface, CFDictionaryRef pixelBufferAttributes,
                                                    CVPixelBufferRef *pixelBufferOut);
CV_EXPORT CVReturn CVPixelBufferLockBaseAddress(CVPixelBufferRef, CVPixelBufferLockFlags);
CV_EXPORT CVReturn CVPixelBufferUnlockBaseAddress(CVPixelBufferRef, CVPixelBufferLockFlags);
CV_EXPORT size_t CVPixelBufferGetWidth(CVPixelBufferRef), CVPixelBufferGetHeight(CVPixelBufferRef),
    CVPixelBufferGetBytesPerRow(CVPixelBufferRef), CVPixelBufferGetDataSize(CVPixelBufferRef), CVPixelBufferGetPlaneCount(CVPixelBufferRef);
CV_EXPORT OSType CVPixelBufferGetPixelFormatType(CVPixelBufferRef);
CV_EXPORT void *CVPixelBufferGetBaseAddress(CVPixelBufferRef);
CV_EXPORT Boolean CVPixelBufferIsPlanar(CVPixelBufferRef);
CV_EXPORT size_t CVPixelBufferGetWidthOfPlane(CVPixelBufferRef, size_t), CVPixelBufferGetHeightOfPlane(CVPixelBufferRef, size_t),
    CVPixelBufferGetBytesPerRowOfPlane(CVPixelBufferRef, size_t);
CV_EXPORT void *CVPixelBufferGetBaseAddressOfPlane(CVPixelBufferRef, size_t);
CV_EXPORT IOSurfaceRef CVPixelBufferGetIOSurface(CVPixelBufferRef);
CV_EXPORT CVReturn CVPixelBufferPoolCreate(CFAllocatorRef, CFDictionaryRef poolAttributes, CFDictionaryRef pixelBufferAttributes,
                                           CVPixelBufferPoolRef *poolOut);
CV_EXPORT CVReturn CVPixelBufferPoolCreatePixelBuffer(CFAllocatorRef, CVPixelBufferPoolRef, CVPixelBufferRef *pixelBufferOut);
CV_EXPORT void CVPixelBufferPoolRelease(CVPixelBufferPoolRef);
#if defined(__OBJC__)
@protocol MTLDevice, MTLTexture;
CV_EXPORT CVReturn CVMetalTextureCacheCreate(CFAllocatorRef, CFDictionaryRef cacheAttributes, id<MTLDevice> metalDevice,
                                             CFDictionaryRef textureAttributes, CVMetalTextureCacheRef *cacheOut);
CV_EXPORT CVReturn CVMetalTextureCacheCreateTextureFromImage(CFAllocatorRef, CVMetalTextureCacheRef textureCache,
    CVImageBufferRef sourceImage, CFDictionaryRef textureAttributes, NSUInteger pixelFormat, size_t width, size_t height,
    size_t planeIndex, CVMetalTextureRef *textureOut);
CV_EXPORT id<MTLTexture> CVMetalTextureGetTexture(CVMetalTextureRef);
CV_EXPORT void CVMetalTextureCacheFlush(CVMetalTextureCacheRef, uint64_t options);
#endif
#ifdef __cplusplus
}
#endif
