/* Hand-written base for the generated Objective-C headers: macros and value types the metadata
   cannot describe. Names follow Apple's public API so code written against the SDK compiles. */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdarg.h>
#include <limits.h>
#include <float.h>
#include <Availability.h>
#include <TargetConditionals.h>
#include <CoreFoundation/CoreFoundation.h>
#include <os/lock.h>
#include <pthread.h>
#include <sys/time.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <mach/mach.h>
#include <dispatch/dispatch.h>
#ifdef __OBJC__
#import <objc/objc.h>
#import <objc/runtime.h>
#import <objc/message.h>
#import <objc/NSObjCRuntime.h>
#import <objc/NSObject.h>
#endif

#ifndef API_AVAILABLE
#define API_AVAILABLE(...)
#define API_UNAVAILABLE(...)
#define API_DEPRECATED(...)
#define API_DEPRECATED_WITH_REPLACEMENT(...)
#endif
#define NS_ASSUME_NONNULL_BEGIN _Pragma("clang assume_nonnull begin")
#define NS_ASSUME_NONNULL_END _Pragma("clang assume_nonnull end")
#define NS_HEADER_AUDIT_BEGIN(...) NS_ASSUME_NONNULL_BEGIN
#define NS_HEADER_AUDIT_END(...) NS_ASSUME_NONNULL_END
#define FOUNDATION_EXPORT extern __attribute__((visibility("default")))
#define FOUNDATION_EXTERN FOUNDATION_EXPORT
#define FOUNDATION_STATIC_INLINE static __inline__
#define NS_INLINE static __inline__ __attribute__((always_inline))
#define NS_ROOT_CLASS __attribute__((objc_root_class))
#define NS_REQUIRES_SUPER __attribute__((objc_requires_super))
#define NS_REQUIRES_NIL_TERMINATION __attribute__((sentinel(0, 1)))
#define NS_FORMAT_FUNCTION(F, A) __attribute__((format(__NSString__, F, A)))
#define NS_FORMAT_ARGUMENT(A) __attribute__((format_arg(A)))
#define NS_RETURNS_RETAINED __attribute__((ns_returns_retained))
#define NS_RETURNS_NOT_RETAINED __attribute__((ns_returns_not_retained))
#define NS_RETURNS_INNER_POINTER __attribute__((objc_returns_inner_pointer))
#define NS_AUTOMATED_REFCOUNT_UNAVAILABLE __attribute__((unavailable))
#define NS_UNAVAILABLE __attribute__((unavailable))
#define NS_NOESCAPE __attribute__((noescape))
#define NS_NO_TAIL_CALL __attribute__((not_tail_called))
#define NS_SWIFT_NAME(N)
#define NS_SWIFT_UNAVAILABLE(M)
#define NS_SWIFT_SENDABLE
#define NS_SWIFT_UI_ACTOR
#define NS_SWIFT_NONISOLATED
#define NS_REFINED_FOR_SWIFT
#define NS_SWIFT_NOTHROW
#define NS_SWIFT_ASYNC(...)
#define NS_TYPED_ENUM __attribute__((swift_wrapper(enum)))
#define NS_TYPED_EXTENSIBLE_ENUM __attribute__((swift_wrapper(struct)))
#define NS_STRING_ENUM NS_TYPED_ENUM
#define NS_EXTENSIBLE_STRING_ENUM NS_TYPED_EXTENSIBLE_ENUM
#define NS_ENUM(T, N) enum N : T N; enum N : T
#define NS_OPTIONS(T, N) enum N : T N; enum N : T
#define NS_CLOSED_ENUM(T, N) enum N : T N; enum N : T
#define NS_ERROR_ENUM(D, N) enum N : NSInteger N; enum N : NSInteger
#define NS_VALID_UNTIL_END_OF_SCOPE __attribute__((objc_precise_lifetime))
#define NS_DIRECT __attribute__((objc_direct))
#define NS_DIRECT_MEMBERS __attribute__((objc_direct_members))
#define NS_UNAVAILABLE_DESIGNATED
#ifndef NS_DESIGNATED_INITIALIZER
#define NS_DESIGNATED_INITIALIZER __attribute__((objc_designated_initializer))
#endif
#define NSNotFound ((NSInteger)LONG_MAX)
#define NS_BLOCKS_AVAILABLE 1

/* Core value types. */
typedef double CGFloat;
#define CGFLOAT_DEFINED 1
#define CGFLOAT_IS_DOUBLE 1
#define CGFLOAT_MAX DBL_MAX
#define CGFLOAT_MIN DBL_MIN
struct CGPoint { CGFloat x, y; };
typedef struct CGPoint CGPoint;
struct CGSize { CGFloat width, height; };
typedef struct CGSize CGSize;
struct CGVector { CGFloat dx, dy; };
typedef struct CGVector CGVector;
struct CGRect { CGPoint origin; CGSize size; };
typedef struct CGRect CGRect;
struct CGAffineTransform { CGFloat a, b, c, d, tx, ty; };
typedef struct CGAffineTransform CGAffineTransform;
typedef struct __attribute__((objc_bridge(id))) CGImage *CGImageRef;
typedef struct __attribute__((objc_bridge(id))) CGColor *CGColorRef;
typedef struct __attribute__((objc_bridge(id))) CGColorSpace *CGColorSpaceRef;
typedef struct CGContext *CGContextRef;
typedef const struct __attribute__((objc_bridge(id))) CGPath *CGPathRef;
typedef struct __attribute__((objc_bridge(id))) CGPath *CGMutablePathRef;
typedef struct __attribute__((objc_bridge(id))) CGFont *CGFontRef;
typedef struct __attribute__((objc_bridge(id))) CGDataProvider *CGDataProviderRef;
typedef struct __attribute__((objc_bridge(id))) CGGradient *CGGradientRef;
typedef struct CGLayer *CGLayerRef;
typedef struct __attribute__((objc_bridge(id))) CGImageSource *CGImageSourceRef;
typedef struct __attribute__((objc_bridge(id))) CGImageDestination *CGImageDestinationRef;
typedef struct __attribute__((objc_bridge(id))) __IOSurface *IOSurfaceRef;
typedef struct __attribute__((objc_bridge(id))) __CVBuffer *CVBufferRef;
typedef CVBufferRef CVImageBufferRef, CVPixelBufferRef, CVMetalTextureRef;
typedef struct __CVPixelBufferPool *CVPixelBufferPoolRef;
typedef struct __CVMetalTextureCache *CVMetalTextureCacheRef;
typedef struct __attribute__((objc_bridge(id))) opaqueCMSampleBuffer *CMSampleBufferRef;
typedef const struct __attribute__((objc_bridge(id))) opaqueCMFormatDescription *CMFormatDescriptionRef;
typedef struct __attribute__((objc_bridge(id))) OpaqueCMBlockBuffer *CMBlockBufferRef;
typedef struct __attribute__((objc_bridge(id))) __SecTrust *SecTrustRef;
typedef struct __attribute__((objc_bridge(id))) __SecIdentity *SecIdentityRef;
typedef struct __attribute__((objc_bridge(id))) __SecCertificate *SecCertificateRef;
typedef struct __attribute__((objc_bridge(id))) __SecKey *SecKeyRef;
typedef struct __attribute__((objc_bridge(id))) __SecAccessControl *SecAccessControlRef;
typedef struct OpaqueVTCompressionSession *VTCompressionSessionRef;
typedef struct OpaqueVTDecompressionSession *VTDecompressionSessionRef;
typedef const struct __attribute__((objc_bridge(id))) __CTFont *CTFontRef;
typedef const struct __attribute__((objc_bridge(id))) __CTLine *CTLineRef;
typedef const struct __attribute__((objc_bridge(id))) __CTFrame *CTFrameRef;
typedef const struct __attribute__((objc_bridge(id))) __CTFramesetter *CTFramesetterRef;
typedef const struct __attribute__((objc_bridge(id))) __CTRun *CTRunRef;
typedef const struct __attribute__((objc_bridge(id))) __CTFontDescriptor *CTFontDescriptorRef;

typedef struct _NSRange { NSUInteger location, length; } NSRange;
typedef NSRange *NSRangePointer;
NS_INLINE NSRange NSMakeRange(NSUInteger loc, NSUInteger len) { NSRange r = { loc, len }; return r; }
NS_INLINE NSUInteger NSMaxRange(NSRange r) { return r.location + r.length; }
NS_INLINE bool NSLocationInRange(NSUInteger loc, NSRange r) { return loc - r.location < r.length; }
NS_INLINE bool NSEqualRanges(NSRange a, NSRange b) { return a.location == b.location && a.length == b.length; }
typedef struct NSEdgeInsets { CGFloat top, left, bottom, right; } NSEdgeInsets;
typedef struct UIEdgeInsets { CGFloat top, left, bottom, right; } UIEdgeInsets;
typedef struct NSDirectionalEdgeInsets { CGFloat top, leading, bottom, trailing; } NSDirectionalEdgeInsets;
typedef struct UIOffset { CGFloat horizontal, vertical; } UIOffset;
typedef struct CATransform3D { CGFloat m11, m12, m13, m14, m21, m22, m23, m24, m31, m32, m33, m34, m41, m42, m43, m44; } CATransform3D;
typedef int64_t CMTimeValue;
typedef int32_t CMTimeScale;
typedef uint32_t CMTimeFlags;
typedef int64_t CMTimeEpoch;
typedef struct { CMTimeValue value; CMTimeScale timescale; CMTimeFlags flags; CMTimeEpoch epoch; } CMTime;
typedef struct { CMTime start, duration; } CMTimeRange;
typedef struct { double x, y, z; } CMAcceleration;
typedef struct { double x, y, z; } CMRotationRate;
typedef struct { double x, y, z; } CMMagneticField;
typedef struct { double x, y, z, w; } CMQuaternion;
typedef struct { double m11, m12, m13, m21, m22, m23, m31, m32, m33; } CMRotationMatrix;

typedef struct { NSInteger majorVersion, minorVersion, patchVersion; } NSOperatingSystemVersion;
typedef struct { signed int _exponent:8; unsigned int _length:4; unsigned int _isNegative:1; unsigned int _isCompact:1;
                 unsigned int _reserved:18; unsigned short _mantissa[8]; } NSDecimal;
typedef struct { unsigned long state; __unsafe_unretained id *itemsPtr; unsigned long *mutationsPtr; unsigned long extra[5]; } NSFastEnumerationState;
typedef struct { unsigned int v; } NSSwappedFloat;
typedef struct { unsigned long long v; } NSSwappedDouble;
typedef struct { NSUInteger (*hash)(void *, const void *); BOOL (*isEqual)(void *, const void *, const void *);
                 void (*retain)(void *, const void *); void (*release)(void *, void *);
                 void *(*describe)(void *, const void *); } NSHashTableCallBacks;
typedef struct { NSUInteger (*hash)(void *, const void *); BOOL (*isEqual)(void *, const void *, const void *);
                 void (*retain)(void *, const void *); void (*release)(void *, void *);
                 void *(*describe)(void *, const void *); const void *notAKeyMarker; } NSMapTableKeyCallBacks;
typedef struct { void (*retain)(void *, const void *); void (*release)(void *, void *);
                 void *(*describe)(void *, const void *); } NSMapTableValueCallBacks;
typedef struct _NSZone NSZone;

/* Metal value types (layout from metal-cpp). */
typedef struct { NSUInteger width, height, depth; } MTLSize;
typedef struct { NSUInteger x, y, z; } MTLOrigin;
typedef struct { MTLOrigin origin; MTLSize size; } MTLRegion;
typedef struct { double red, green, blue, alpha; } MTLClearColor;
typedef struct { double originX, originY, width, height, znear, zfar; } MTLViewport;
typedef struct { NSUInteger x, y, width, height; } MTLScissorRect;
typedef struct { float x, y; } MTLSamplePosition;
typedef struct { uint64_t _impl; } MTLResourceID;
typedef struct { uint8_t red, green, blue, alpha; } MTLTextureSwizzleChannels;
typedef struct { NSUInteger size, align; } MTLSizeAndAlign;
typedef struct { union { struct { float x, y, z; }; float elements[3]; }; } MTLPackedFloat3;

typedef double NSTimeInterval;
#define NSTimeIntervalSince1970 978307200.0
