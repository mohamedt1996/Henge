/* Hand-written open-source stand-in for the ImageIO C API (common core). Not Apple's header. */
#ifndef IMAGEIO_STANDIN_H
#define IMAGEIO_STANDIN_H
#include <CoreGraphics/CoreGraphics.h>
#ifdef __cplusplus
extern "C" {
#endif
#define IMAGEIO_EXTERN extern __attribute__((visibility("default")))
typedef CF_ENUM(int32_t, CGImageSourceStatus) {
    kCGImageStatusUnexpectedEOF = -5, kCGImageStatusInvalidData = -4, kCGImageStatusUnknownType = -3,
    kCGImageStatusReadingHeader = -2, kCGImageStatusIncomplete = -1, kCGImageStatusComplete = 0 };
typedef struct __attribute__((objc_bridge(id))) CGImageMetadata *CGImageMetadataRef;
IMAGEIO_EXTERN const CFStringRef kCGImageSourceTypeIdentifierHint, kCGImageSourceShouldCache, kCGImageSourceShouldCacheImmediately,
    kCGImageSourceShouldAllowFloat, kCGImageSourceCreateThumbnailFromImageIfAbsent, kCGImageSourceCreateThumbnailFromImageAlways,
    kCGImageSourceThumbnailMaxPixelSize, kCGImageSourceCreateThumbnailWithTransform;
IMAGEIO_EXTERN const CFStringRef kCGImageDestinationLossyCompressionQuality, kCGImageDestinationBackgroundColor;
IMAGEIO_EXTERN const CFStringRef kCGImagePropertyPixelWidth, kCGImagePropertyPixelHeight, kCGImagePropertyDepth,
    kCGImagePropertyOrientation, kCGImagePropertyDPIWidth, kCGImagePropertyDPIHeight, kCGImagePropertyHasAlpha,
    kCGImagePropertyColorModel, kCGImagePropertyProfileName, kCGImagePropertyFileSize, kCGImagePropertyIsFloat,
    kCGImagePropertyIsIndexed, kCGImagePropertyPNGDictionary, kCGImagePropertyExifDictionary, kCGImagePropertyTIFFDictionary,
    kCGImagePropertyGIFDictionary, kCGImagePropertyJFIFDictionary;
IMAGEIO_EXTERN CFTypeID CGImageSourceGetTypeID(void), CGImageDestinationGetTypeID(void);
IMAGEIO_EXTERN CFArrayRef CGImageSourceCopyTypeIdentifiers(void), CGImageDestinationCopyTypeIdentifiers(void);
IMAGEIO_EXTERN CGImageSourceRef CGImageSourceCreateWithURL(CFURLRef, CFDictionaryRef);
IMAGEIO_EXTERN CGImageSourceRef CGImageSourceCreateWithData(CFDataRef, CFDictionaryRef);
IMAGEIO_EXTERN CGImageSourceRef CGImageSourceCreateWithDataProvider(CGDataProviderRef, CFDictionaryRef);
IMAGEIO_EXTERN CGImageSourceRef CGImageSourceCreateIncremental(CFDictionaryRef);
IMAGEIO_EXTERN void CGImageSourceUpdateData(CGImageSourceRef, CFDataRef, bool);
IMAGEIO_EXTERN CFStringRef CGImageSourceGetType(CGImageSourceRef);
IMAGEIO_EXTERN size_t CGImageSourceGetCount(CGImageSourceRef);
IMAGEIO_EXTERN size_t CGImageSourceGetPrimaryImageIndex(CGImageSourceRef);
IMAGEIO_EXTERN CFDictionaryRef CGImageSourceCopyProperties(CGImageSourceRef, CFDictionaryRef);
IMAGEIO_EXTERN CFDictionaryRef CGImageSourceCopyPropertiesAtIndex(CGImageSourceRef, size_t, CFDictionaryRef);
IMAGEIO_EXTERN CGImageMetadataRef CGImageSourceCopyMetadataAtIndex(CGImageSourceRef, size_t, CFDictionaryRef);
IMAGEIO_EXTERN CGImageRef CGImageSourceCreateImageAtIndex(CGImageSourceRef, size_t, CFDictionaryRef);
IMAGEIO_EXTERN CGImageRef CGImageSourceCreateThumbnailAtIndex(CGImageSourceRef, size_t, CFDictionaryRef);
IMAGEIO_EXTERN CGImageSourceStatus CGImageSourceGetStatus(CGImageSourceRef);
IMAGEIO_EXTERN CGImageSourceStatus CGImageSourceGetStatusAtIndex(CGImageSourceRef, size_t);
IMAGEIO_EXTERN CGImageDestinationRef CGImageDestinationCreateWithURL(CFURLRef, CFStringRef, size_t, CFDictionaryRef);
IMAGEIO_EXTERN CGImageDestinationRef CGImageDestinationCreateWithData(CFMutableDataRef, CFStringRef, size_t, CFDictionaryRef);
IMAGEIO_EXTERN void CGImageDestinationSetProperties(CGImageDestinationRef, CFDictionaryRef);
IMAGEIO_EXTERN void CGImageDestinationAddImage(CGImageDestinationRef, CGImageRef, CFDictionaryRef);
IMAGEIO_EXTERN void CGImageDestinationAddImageFromSource(CGImageDestinationRef, CGImageSourceRef, size_t, CFDictionaryRef);
IMAGEIO_EXTERN bool CGImageDestinationFinalize(CGImageDestinationRef);
#ifdef __cplusplus
}
#endif
#endif
