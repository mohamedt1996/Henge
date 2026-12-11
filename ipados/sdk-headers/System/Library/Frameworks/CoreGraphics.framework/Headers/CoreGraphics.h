/* Hand-written open-source stand-in for the CoreGraphics C API (common core). Not Apple's header. */
#ifndef CG_STANDIN_COREGRAPHICS_H
#define CG_STANDIN_COREGRAPHICS_H
#include <objcgen/_prelude.h>
#include <CoreFoundation/CoreFoundation.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
#define CG_EXTERN extern __attribute__((visibility("default")))
#define CG_INLINE static inline
#define CG_AVAILABLE_STARTING(...)
#define CG_AVAILABLE_BUT_DEPRECATED(...)
typedef int32_t CGError;
enum { kCGErrorSuccess = 0, kCGErrorFailure = 1000, kCGErrorIllegalArgument = 1001 };
typedef CF_ENUM(uint32_t, CGImageAlphaInfo) {
    kCGImageAlphaNone, kCGImageAlphaPremultipliedLast, kCGImageAlphaPremultipliedFirst, kCGImageAlphaLast,
    kCGImageAlphaFirst, kCGImageAlphaNoneSkipLast, kCGImageAlphaNoneSkipFirst, kCGImageAlphaOnly };
typedef CF_ENUM(uint32_t, CGImageByteOrderInfo) {
    kCGImageByteOrderMask = 0x7000, kCGImageByteOrderDefault = 0, kCGImageByteOrder16Little = 1 << 12,
    kCGImageByteOrder32Little = 2 << 12, kCGImageByteOrder16Big = 3 << 12, kCGImageByteOrder32Big = 4 << 12 };
typedef CF_OPTIONS(uint32_t, CGBitmapInfo) {
    kCGBitmapAlphaInfoMask = 0x1F, kCGBitmapFloatInfoMask = 0xF00, kCGBitmapFloatComponents = 1 << 8,
    kCGBitmapByteOrderMask = 0x7000, kCGBitmapByteOrderDefault = 0, kCGBitmapByteOrder16Little = 1 << 12,
    kCGBitmapByteOrder32Little = 2 << 12, kCGBitmapByteOrder16Big = 3 << 12, kCGBitmapByteOrder32Big = 4 << 12 };
typedef CF_ENUM(uint32_t, CGImagePixelFormatInfo) { kCGImagePixelFormatMask = 0xF0000, kCGImagePixelFormatPacked = 0 << 16,
    kCGImagePixelFormatRGB555 = 1 << 16, kCGImagePixelFormatRGB565 = 2 << 16, kCGImagePixelFormatRGB101010 = 3 << 16,
    kCGImagePixelFormatRGBCIF10 = 4 << 16 };
#define kCGBitmapByteOrder16Host kCGBitmapByteOrder16Little
#define kCGBitmapByteOrder32Host kCGBitmapByteOrder32Little
typedef CF_ENUM(int32_t, CGColorRenderingIntent) {
    kCGRenderingIntentDefault, kCGRenderingIntentAbsoluteColorimetric, kCGRenderingIntentRelativeColorimetric,
    kCGRenderingIntentPerceptual, kCGRenderingIntentSaturation };
typedef CF_ENUM(int32_t, CGInterpolationQuality) {
    kCGInterpolationDefault = 0, kCGInterpolationNone = 1, kCGInterpolationLow = 2, kCGInterpolationMedium = 4,
    kCGInterpolationHigh = 3 };
typedef CF_ENUM(int32_t, CGBlendMode) {
    kCGBlendModeNormal, kCGBlendModeMultiply, kCGBlendModeScreen, kCGBlendModeOverlay, kCGBlendModeDarken,
    kCGBlendModeLighten, kCGBlendModeColorDodge, kCGBlendModeColorBurn, kCGBlendModeSoftLight, kCGBlendModeHardLight,
    kCGBlendModeDifference, kCGBlendModeExclusion, kCGBlendModeHue, kCGBlendModeSaturation, kCGBlendModeColor,
    kCGBlendModeLuminosity, kCGBlendModeClear, kCGBlendModeCopy, kCGBlendModeSourceIn, kCGBlendModeSourceOut,
    kCGBlendModeSourceAtop, kCGBlendModeDestinationOver, kCGBlendModeDestinationIn, kCGBlendModeDestinationOut,
    kCGBlendModeDestinationAtop, kCGBlendModeXOR, kCGBlendModePlusDarker, kCGBlendModePlusLighter };
typedef CF_ENUM(int32_t, CGLineCap) { kCGLineCapButt, kCGLineCapRound, kCGLineCapSquare };
typedef CF_ENUM(int32_t, CGLineJoin) { kCGLineJoinMiter, kCGLineJoinRound, kCGLineJoinBevel };
typedef CF_ENUM(int32_t, CGPathDrawingMode) { kCGPathFill, kCGPathEOFill, kCGPathStroke, kCGPathFillStroke, kCGPathEOFillStroke };
typedef CF_ENUM(int32_t, CGColorSpaceModel) {
    kCGColorSpaceModelUnknown = -1, kCGColorSpaceModelMonochrome, kCGColorSpaceModelRGB, kCGColorSpaceModelCMYK,
    kCGColorSpaceModelLab, kCGColorSpaceModelDeviceN, kCGColorSpaceModelIndexed, kCGColorSpaceModelPattern,
    kCGColorSpaceModelXYZ };
typedef CF_ENUM(uint32_t, CGRectEdge) { CGRectMinXEdge, CGRectMinYEdge, CGRectMaxXEdge, CGRectMaxYEdge };

/* geometry */
CG_EXTERN const CGPoint CGPointZero;
CG_EXTERN const CGSize CGSizeZero;
CG_EXTERN const CGRect CGRectZero, CGRectNull, CGRectInfinite;
CG_EXTERN const CGAffineTransform CGAffineTransformIdentity;
CG_INLINE CGPoint CGPointMake(CGFloat x, CGFloat y) { CGPoint p = {x, y}; return p; }
CG_INLINE CGSize CGSizeMake(CGFloat w, CGFloat h) { CGSize s = {w, h}; return s; }
CG_INLINE CGVector CGVectorMake(CGFloat dx, CGFloat dy) { CGVector v = {dx, dy}; return v; }
CG_INLINE CGRect CGRectMake(CGFloat x, CGFloat y, CGFloat w, CGFloat h) { CGRect r = {{x, y}, {w, h}}; return r; }
CG_INLINE bool __CGPointEqualToPoint(CGPoint a, CGPoint b) { return a.x == b.x && a.y == b.y; }
#define CGPointEqualToPoint __CGPointEqualToPoint
CG_INLINE bool __CGSizeEqualToSize(CGSize a, CGSize b) { return a.width == b.width && a.height == b.height; }
#define CGSizeEqualToSize __CGSizeEqualToSize
CG_EXTERN CGFloat CGRectGetMinX(CGRect), CGRectGetMidX(CGRect), CGRectGetMaxX(CGRect);
CG_EXTERN CGFloat CGRectGetMinY(CGRect), CGRectGetMidY(CGRect), CGRectGetMaxY(CGRect);
CG_EXTERN CGFloat CGRectGetWidth(CGRect), CGRectGetHeight(CGRect);
CG_EXTERN bool CGRectEqualToRect(CGRect, CGRect), CGRectIsEmpty(CGRect), CGRectIsNull(CGRect), CGRectIsInfinite(CGRect);
CG_EXTERN bool CGRectContainsPoint(CGRect, CGPoint), CGRectContainsRect(CGRect, CGRect), CGRectIntersectsRect(CGRect, CGRect);
CG_EXTERN CGRect CGRectStandardize(CGRect), CGRectInset(CGRect, CGFloat, CGFloat), CGRectOffset(CGRect, CGFloat, CGFloat);
CG_EXTERN CGRect CGRectIntegral(CGRect), CGRectUnion(CGRect, CGRect), CGRectIntersection(CGRect, CGRect);
CG_EXTERN void CGRectDivide(CGRect, CGRect *, CGRect *, CGFloat, CGRectEdge);
CG_EXTERN CGAffineTransform CGAffineTransformMake(CGFloat, CGFloat, CGFloat, CGFloat, CGFloat, CGFloat);
CG_EXTERN CGAffineTransform CGAffineTransformMakeTranslation(CGFloat, CGFloat), CGAffineTransformMakeScale(CGFloat, CGFloat);
CG_EXTERN CGAffineTransform CGAffineTransformMakeRotation(CGFloat);
CG_EXTERN CGAffineTransform CGAffineTransformTranslate(CGAffineTransform, CGFloat, CGFloat);
CG_EXTERN CGAffineTransform CGAffineTransformScale(CGAffineTransform, CGFloat, CGFloat);
CG_EXTERN CGAffineTransform CGAffineTransformRotate(CGAffineTransform, CGFloat);
CG_EXTERN CGAffineTransform CGAffineTransformInvert(CGAffineTransform);
CG_EXTERN CGAffineTransform CGAffineTransformConcat(CGAffineTransform, CGAffineTransform);
CG_EXTERN bool CGAffineTransformIsIdentity(CGAffineTransform), CGAffineTransformEqualToTransform(CGAffineTransform, CGAffineTransform);
CG_EXTERN CGPoint CGPointApplyAffineTransform(CGPoint, CGAffineTransform);
CG_EXTERN CGSize CGSizeApplyAffineTransform(CGSize, CGAffineTransform);
CG_EXTERN CGRect CGRectApplyAffineTransform(CGRect, CGAffineTransform);
CG_EXTERN CFDictionaryRef CGRectCreateDictionaryRepresentation(CGRect);
CG_EXTERN bool CGRectMakeWithDictionaryRepresentation(CFDictionaryRef, CGRect *);

/* color spaces and colors */
CG_EXTERN const CFStringRef kCGColorSpaceSRGB, kCGColorSpaceDisplayP3, kCGColorSpaceLinearSRGB, kCGColorSpaceExtendedSRGB,
    kCGColorSpaceExtendedLinearSRGB, kCGColorSpaceGenericGrayGamma2_2, kCGColorSpaceLinearGray, kCGColorSpaceITUR_709,
    kCGColorSpaceITUR_2020, kCGColorSpaceGenericRGBLinear;
CG_EXTERN CGColorSpaceRef CGColorSpaceCreateDeviceRGB(void), CGColorSpaceCreateDeviceGray(void), CGColorSpaceCreateDeviceCMYK(void);
CG_EXTERN CGColorSpaceRef CGColorSpaceCreateWithName(CFStringRef);
CG_EXTERN CGColorSpaceRef CGColorSpaceRetain(CGColorSpaceRef);
CG_EXTERN void CGColorSpaceRelease(CGColorSpaceRef);
CG_EXTERN size_t CGColorSpaceGetNumberOfComponents(CGColorSpaceRef);
CG_EXTERN CGColorSpaceModel CGColorSpaceGetModel(CGColorSpaceRef);
CG_EXTERN CFStringRef CGColorSpaceCopyName(CGColorSpaceRef);
CG_EXTERN CFTypeID CGColorSpaceGetTypeID(void);
CG_EXTERN CGColorRef CGColorCreate(CGColorSpaceRef, const CGFloat *);
CG_EXTERN CGColorRef CGColorCreateSRGB(CGFloat, CGFloat, CGFloat, CGFloat), CGColorCreateGenericRGB(CGFloat, CGFloat, CGFloat, CGFloat);
CG_EXTERN CGColorRef CGColorCreateGenericGray(CGFloat, CGFloat);
CG_EXTERN CGColorRef CGColorRetain(CGColorRef);
CG_EXTERN void CGColorRelease(CGColorRef);
CG_EXTERN const CGFloat *CGColorGetComponents(CGColorRef);
CG_EXTERN size_t CGColorGetNumberOfComponents(CGColorRef);
CG_EXTERN CGFloat CGColorGetAlpha(CGColorRef);
CG_EXTERN CGColorSpaceRef CGColorGetColorSpace(CGColorRef);

/* data providers */
typedef void (*CGDataProviderReleaseDataCallback)(void *info, const void *data, size_t size);
CG_EXTERN CGDataProviderRef CGDataProviderCreateWithData(void *, const void *, size_t, CGDataProviderReleaseDataCallback);
CG_EXTERN CGDataProviderRef CGDataProviderCreateWithCFData(CFDataRef);
CG_EXTERN CGDataProviderRef CGDataProviderCreateWithURL(CFURLRef);
CG_EXTERN CGDataProviderRef CGDataProviderRetain(CGDataProviderRef);
CG_EXTERN void CGDataProviderRelease(CGDataProviderRef);
CG_EXTERN CFDataRef CGDataProviderCopyData(CGDataProviderRef);

/* images */
CG_EXTERN CGImageRef CGImageCreate(size_t width, size_t height, size_t bitsPerComponent, size_t bitsPerPixel, size_t bytesPerRow,
    CGColorSpaceRef space, CGBitmapInfo bitmapInfo, CGDataProviderRef provider, const CGFloat *decode, bool shouldInterpolate,
    CGColorRenderingIntent intent);
CG_EXTERN CGImageRef CGImageCreateWithImageInRect(CGImageRef, CGRect);
CG_EXTERN CGImageRef CGImageCreateCopy(CGImageRef);
CG_EXTERN CGImageRef CGImageRetain(CGImageRef);
CG_EXTERN void CGImageRelease(CGImageRef);
CG_EXTERN size_t CGImageGetWidth(CGImageRef), CGImageGetHeight(CGImageRef), CGImageGetBitsPerComponent(CGImageRef),
    CGImageGetBitsPerPixel(CGImageRef), CGImageGetBytesPerRow(CGImageRef);
CG_EXTERN CGColorSpaceRef CGImageGetColorSpace(CGImageRef);
CG_EXTERN CGImageAlphaInfo CGImageGetAlphaInfo(CGImageRef);
CG_EXTERN CGBitmapInfo CGImageGetBitmapInfo(CGImageRef);
CG_EXTERN CGDataProviderRef CGImageGetDataProvider(CGImageRef);
CG_EXTERN CFStringRef CGImageGetUTType(CGImageRef);
CG_EXTERN CFTypeID CGImageGetTypeID(void);

/* contexts */
typedef void (*CGBitmapContextReleaseDataCallback)(void *releaseInfo, void *data);
CG_EXTERN CGContextRef CGBitmapContextCreate(void *data, size_t width, size_t height, size_t bitsPerComponent, size_t bytesPerRow,
    CGColorSpaceRef space, uint32_t bitmapInfo);
CG_EXTERN CGContextRef CGBitmapContextCreateWithData(void *data, size_t width, size_t height, size_t bitsPerComponent,
    size_t bytesPerRow, CGColorSpaceRef space, uint32_t bitmapInfo, CGBitmapContextReleaseDataCallback releaseCallback,
    void *releaseInfo);
CG_EXTERN void *CGBitmapContextGetData(CGContextRef);
CG_EXTERN size_t CGBitmapContextGetWidth(CGContextRef), CGBitmapContextGetHeight(CGContextRef), CGBitmapContextGetBytesPerRow(CGContextRef),
    CGBitmapContextGetBitsPerComponent(CGContextRef), CGBitmapContextGetBitsPerPixel(CGContextRef);
CG_EXTERN CGImageRef CGBitmapContextCreateImage(CGContextRef);
CG_EXTERN CGContextRef CGContextRetain(CGContextRef);
CG_EXTERN void CGContextRelease(CGContextRef);
CG_EXTERN void CGContextSaveGState(CGContextRef), CGContextRestoreGState(CGContextRef), CGContextFlush(CGContextRef);
CG_EXTERN void CGContextScaleCTM(CGContextRef, CGFloat, CGFloat), CGContextTranslateCTM(CGContextRef, CGFloat, CGFloat),
    CGContextRotateCTM(CGContextRef, CGFloat), CGContextConcatCTM(CGContextRef, CGAffineTransform);
CG_EXTERN CGAffineTransform CGContextGetCTM(CGContextRef);
CG_EXTERN void CGContextSetLineWidth(CGContextRef, CGFloat), CGContextSetLineCap(CGContextRef, CGLineCap),
    CGContextSetLineJoin(CGContextRef, CGLineJoin), CGContextSetAlpha(CGContextRef, CGFloat),
    CGContextSetBlendMode(CGContextRef, CGBlendMode), CGContextSetInterpolationQuality(CGContextRef, CGInterpolationQuality),
    CGContextSetShouldAntialias(CGContextRef, bool), CGContextSetAllowsAntialiasing(CGContextRef, bool);
CG_EXTERN void CGContextSetRGBFillColor(CGContextRef, CGFloat, CGFloat, CGFloat, CGFloat),
    CGContextSetRGBStrokeColor(CGContextRef, CGFloat, CGFloat, CGFloat, CGFloat),
    CGContextSetGrayFillColor(CGContextRef, CGFloat, CGFloat), CGContextSetFillColorWithColor(CGContextRef, CGColorRef),
    CGContextSetStrokeColorWithColor(CGContextRef, CGColorRef);
CG_EXTERN void CGContextBeginPath(CGContextRef), CGContextClosePath(CGContextRef), CGContextMoveToPoint(CGContextRef, CGFloat, CGFloat),
    CGContextAddLineToPoint(CGContextRef, CGFloat, CGFloat), CGContextAddRect(CGContextRef, CGRect),
    CGContextAddEllipseInRect(CGContextRef, CGRect), CGContextAddPath(CGContextRef, CGPathRef),
    CGContextAddArc(CGContextRef, CGFloat, CGFloat, CGFloat, CGFloat, CGFloat, int),
    CGContextAddCurveToPoint(CGContextRef, CGFloat, CGFloat, CGFloat, CGFloat, CGFloat, CGFloat);
CG_EXTERN void CGContextFillPath(CGContextRef), CGContextEOFillPath(CGContextRef), CGContextStrokePath(CGContextRef),
    CGContextDrawPath(CGContextRef, CGPathDrawingMode), CGContextClip(CGContextRef), CGContextClipToRect(CGContextRef, CGRect);
CG_EXTERN void CGContextFillRect(CGContextRef, CGRect), CGContextStrokeRect(CGContextRef, CGRect), CGContextClearRect(CGContextRef, CGRect),
    CGContextFillEllipseInRect(CGContextRef, CGRect), CGContextStrokeRectWithWidth(CGContextRef, CGRect, CGFloat);
CG_EXTERN void CGContextDrawImage(CGContextRef, CGRect, CGImageRef);
CG_EXTERN void CGContextDrawLinearGradient(CGContextRef, CGGradientRef, CGPoint, CGPoint, uint32_t);
CG_EXTERN CGGradientRef CGGradientCreateWithColorComponents(CGColorSpaceRef, const CGFloat *, const CGFloat *, size_t);
CG_EXTERN void CGGradientRelease(CGGradientRef);
CG_EXTERN CFTypeID CGContextGetTypeID(void);

/* paths */
CG_EXTERN CGMutablePathRef CGPathCreateMutable(void);
CG_EXTERN CGPathRef CGPathCreateWithRect(CGRect, const CGAffineTransform *), CGPathCreateWithEllipseInRect(CGRect, const CGAffineTransform *);
CG_EXTERN CGPathRef CGPathCreateWithRoundedRect(CGRect, CGFloat, CGFloat, const CGAffineTransform *);
CG_EXTERN CGPathRef CGPathCreateCopy(CGPathRef);
CG_EXTERN CGPathRef CGPathRetain(CGPathRef);
CG_EXTERN void CGPathRelease(CGPathRef);
CG_EXTERN void CGPathMoveToPoint(CGMutablePathRef, const CGAffineTransform *, CGFloat, CGFloat),
    CGPathAddLineToPoint(CGMutablePathRef, const CGAffineTransform *, CGFloat, CGFloat),
    CGPathAddRect(CGMutablePathRef, const CGAffineTransform *, CGRect),
    CGPathAddEllipseInRect(CGMutablePathRef, const CGAffineTransform *, CGRect),
    CGPathAddQuadCurveToPoint(CGMutablePathRef, const CGAffineTransform *, CGFloat, CGFloat, CGFloat, CGFloat),
    CGPathAddCurveToPoint(CGMutablePathRef, const CGAffineTransform *, CGFloat, CGFloat, CGFloat, CGFloat, CGFloat, CGFloat),
    CGPathAddArc(CGMutablePathRef, const CGAffineTransform *, CGFloat, CGFloat, CGFloat, CGFloat, CGFloat, bool),
    CGPathCloseSubpath(CGMutablePathRef);
CG_EXTERN CGRect CGPathGetBoundingBox(CGPathRef);
CG_EXTERN bool CGPathIsEmpty(CGPathRef);
#ifdef __cplusplus
}
#endif

/* Colour-space names harvested from the CoreGraphics stub exports. */
CG_EXTERN const CFStringRef kCGColorSpaceACESCGLinear;
CG_EXTERN const CFStringRef kCGColorSpaceAdobeRGB1998;
CG_EXTERN const CFStringRef kCGColorSpaceAttachment_CICP_data;
CG_EXTERN const CFStringRef kCGColorSpaceCoreMedia709;
CG_EXTERN const CFStringRef kCGColorSpaceDCIP3;
CG_EXTERN const CFStringRef kCGColorSpaceDisplayP3_709OETF;
CG_EXTERN const CFStringRef kCGColorSpaceDisplayP3_HLG;
CG_EXTERN const CFStringRef kCGColorSpaceDisplayP3_PQ;
CG_EXTERN const CFStringRef kCGColorSpaceDisplayP3_PQ_EOTF;
CG_EXTERN const CFStringRef kCGColorSpaceExtendedDisplayP3;
CG_EXTERN const CFStringRef kCGColorSpaceExtendedGray;
CG_EXTERN const CFStringRef kCGColorSpaceExtendedITUR_2020;
CG_EXTERN const CFStringRef kCGColorSpaceExtendedLinearDisplayP3;
CG_EXTERN const CFStringRef kCGColorSpaceExtendedLinearGray;
CG_EXTERN const CFStringRef kCGColorSpaceExtendedLinearITUR_2020;
CG_EXTERN const CFStringRef kCGColorSpaceExtendedRange;
CG_EXTERN const CFStringRef kCGColorSpaceGenericCMYK;
CG_EXTERN const CFStringRef kCGColorSpaceGenericGray;
CG_EXTERN const CFStringRef kCGColorSpaceGenericLab;
CG_EXTERN const CFStringRef kCGColorSpaceGenericRGB;
CG_EXTERN const CFStringRef kCGColorSpaceGenericXYZ;
CG_EXTERN const CFStringRef kCGColorSpaceITUR_2020_HLG;
CG_EXTERN const CFStringRef kCGColorSpaceITUR_2020_PQ;
CG_EXTERN const CFStringRef kCGColorSpaceITUR_2020_PQ_EOTF;
CG_EXTERN const CFStringRef kCGColorSpaceITUR_2020_sRGBGamma;
CG_EXTERN const CFStringRef kCGColorSpaceITUR_2100_HLG;
CG_EXTERN const CFStringRef kCGColorSpaceITUR_2100_PQ;
CG_EXTERN const CFStringRef kCGColorSpaceITUR_709_HLG;
CG_EXTERN const CFStringRef kCGColorSpaceITUR_709_PQ;
CG_EXTERN const CFStringRef kCGColorSpaceLinearDisplayP3;
CG_EXTERN const CFStringRef kCGColorSpaceLinearITUR_2020;
CG_EXTERN const CFStringRef kCGColorSpacePerceptualStandardRGB;
CG_EXTERN const CFStringRef kCGColorSpaceROMMRGB;
CG_EXTERN const CFStringRef kCGColorSpaceUncalibratedCMYK;
CG_EXTERN const CFStringRef kCGColorSpaceUncalibratedGray;
CG_EXTERN const CFStringRef kCGColorSpaceUncalibratedRGB;
CG_EXTERN const CFStringRef kCGColorSpaceUserCMYK;
CG_EXTERN const CFStringRef kCGColorSpaceUserGray;
CG_EXTERN const CFStringRef kCGColorSpaceUserRGB;
CG_EXTERN const CFStringRef kCGColorSpace_Attachment_ICC_Data;
#endif
