/* Hand-written open-source stand-in for the CoreMedia C API (common core). Not Apple's header. */
#pragma once
#include <objcgen/_prelude.h>
#include <CoreFoundation/CoreFoundation.h>
#include <CoreVideo/CoreVideo.h>
#ifdef __cplusplus
extern "C" {
#endif
#define CM_EXPORT extern __attribute__((visibility("default")))
#define CM_INLINE static inline
typedef CFIndex CMItemCount;
typedef CFIndex CMItemIndex;
typedef FourCharCode CMVideoCodecType;
typedef FourCharCode CMMediaType;
typedef uint32_t CMBlockBufferFlags;
typedef CMFormatDescriptionRef CMVideoFormatDescriptionRef;
typedef CMFormatDescriptionRef CMAudioFormatDescriptionRef;
typedef struct { int32_t width, height; } CMVideoDimensions;
typedef struct { CMTime duration, presentationTimeStamp, decodeTimeStamp; } CMSampleTimingInfo;
typedef struct { uint32_t version; void *(*AllocateBlock)(void *refCon, size_t sizeInBytes);
                 void (*FreeBlock)(void *refCon, void *doomedMemoryBlock, size_t sizeInBytes); void *refCon; } CMBlockBufferCustomBlockSource;
enum { kCMTimeFlags_Valid = 1UL << 0, kCMTimeFlags_HasBeenRounded = 1UL << 1, kCMTimeFlags_PositiveInfinity = 1UL << 2,
       kCMTimeFlags_NegativeInfinity = 1UL << 3, kCMTimeFlags_Indefinite = 1UL << 4 };
enum { kCMVideoCodecType_H263 = 'h263', kCMVideoCodecType_JPEG = 'jpeg', kCMVideoCodecType_MPEG4Video = 'mp4v',
       kCMVideoCodecType_H264 = 'avc1', kCMVideoCodecType_HEVC = 'hvc1', kCMVideoCodecType_HEVCWithAlpha = 'muxa',
       kCMVideoCodecType_VP9 = 'vp09', kCMVideoCodecType_AV1 = 'av01' };
enum { kCMMediaType_Video = 'vide', kCMMediaType_Audio = 'soun' };
enum { kCMBlockBufferAssureMemoryNowFlag = 1L << 0, kCMBlockBufferAlwaysCopyDataFlag = 1L << 1,
       kCMBlockBufferDontOptimizeDepthFlag = 1L << 2, kCMBlockBufferPermitEmptyReferenceFlag = 1L << 3 };
enum { kCMBlockBufferNoErr = 0 };
CM_EXPORT const CMTime kCMTimeInvalid, kCMTimeIndefinite, kCMTimePositiveInfinity, kCMTimeNegativeInfinity, kCMTimeZero;
CM_EXPORT const CFStringRef kCMSampleAttachmentKey_NotSync, kCMSampleAttachmentKey_DependsOnOthers,
    kCMSampleAttachmentKey_DisplayImmediately, kCMSampleAttachmentKey_DoNotDisplay;
CM_EXPORT CMTime CMTimeMake(int64_t value, int32_t timescale);
CM_EXPORT CMTime CMTimeMakeWithSeconds(double seconds, int32_t preferredTimescale);
CM_EXPORT double CMTimeGetSeconds(CMTime);
CM_EXPORT CMTime CMTimeAdd(CMTime, CMTime), CMTimeSubtract(CMTime, CMTime);
CM_EXPORT int32_t CMTimeCompare(CMTime, CMTime);
CM_EXPORT CFDictionaryRef CMTimeCopyAsDictionary(CMTime, CFAllocatorRef);
CM_EXPORT OSStatus CMBlockBufferCreateWithMemoryBlock(CFAllocatorRef structureAllocator, void *memoryBlock, size_t blockLength,
    CFAllocatorRef blockAllocator, const CMBlockBufferCustomBlockSource *customBlockSource, size_t offsetToData, size_t dataLength,
    CMBlockBufferFlags flags, CMBlockBufferRef *blockBufferOut);
CM_EXPORT OSStatus CMBlockBufferCopyDataBytes(CMBlockBufferRef, size_t offsetToData, size_t dataLength, void *destination);
CM_EXPORT OSStatus CMBlockBufferReplaceDataBytes(const void *sourceBytes, CMBlockBufferRef, size_t offsetIntoDestination, size_t dataLength);
CM_EXPORT size_t CMBlockBufferGetDataLength(CMBlockBufferRef);
CM_EXPORT OSStatus CMBlockBufferGetDataPointer(CMBlockBufferRef, size_t offset, size_t *lengthAtOffsetOut, size_t *totalLengthOut,
                                               char **dataPointerOut);
CM_EXPORT OSStatus CMSampleBufferCreateReady(CFAllocatorRef, CMBlockBufferRef dataBuffer, CMFormatDescriptionRef formatDescription,
    CMItemCount numSamples, CMItemCount numSampleTimingEntries, const CMSampleTimingInfo *sampleTimingArray,
    CMItemCount numSampleSizeEntries, const size_t *sampleSizeArray, CMSampleBufferRef *sampleBufferOut);
CM_EXPORT CMBlockBufferRef CMSampleBufferGetDataBuffer(CMSampleBufferRef);
CM_EXPORT CVImageBufferRef CMSampleBufferGetImageBuffer(CMSampleBufferRef);
CM_EXPORT CMFormatDescriptionRef CMSampleBufferGetFormatDescription(CMSampleBufferRef);
CM_EXPORT CMTime CMSampleBufferGetPresentationTimeStamp(CMSampleBufferRef), CMSampleBufferGetDecodeTimeStamp(CMSampleBufferRef),
    CMSampleBufferGetDuration(CMSampleBufferRef);
CM_EXPORT CMItemCount CMSampleBufferGetNumSamples(CMSampleBufferRef);
CM_EXPORT size_t CMSampleBufferGetTotalSampleSize(CMSampleBufferRef);
CM_EXPORT CFArrayRef CMSampleBufferGetSampleAttachmentsArray(CMSampleBufferRef, Boolean createIfNecessary);
CM_EXPORT Boolean CMSampleBufferIsValid(CMSampleBufferRef), CMSampleBufferDataIsReady(CMSampleBufferRef);
CM_EXPORT CMMediaType CMFormatDescriptionGetMediaType(CMFormatDescriptionRef);
CM_EXPORT FourCharCode CMFormatDescriptionGetMediaSubType(CMFormatDescriptionRef);
CM_EXPORT CFDictionaryRef CMFormatDescriptionGetExtensions(CMFormatDescriptionRef);
CM_EXPORT CMVideoDimensions CMVideoFormatDescriptionGetDimensions(CMVideoFormatDescriptionRef);
CM_EXPORT OSStatus CMVideoFormatDescriptionCreate(CFAllocatorRef, CMVideoCodecType codecType, int32_t width, int32_t height,
                                                  CFDictionaryRef extensions, CMVideoFormatDescriptionRef *formatDescriptionOut);
CM_EXPORT OSStatus CMVideoFormatDescriptionCreateForImageBuffer(CFAllocatorRef, CVImageBufferRef, CMVideoFormatDescriptionRef *out);
CM_EXPORT OSStatus CMVideoFormatDescriptionCreateFromH264ParameterSets(CFAllocatorRef, size_t parameterSetCount,
    const uint8_t *const *parameterSetPointers, const size_t *parameterSetSizes, int NALUnitHeaderLength,
    CMFormatDescriptionRef *formatDescriptionOut);
CM_EXPORT OSStatus CMVideoFormatDescriptionCreateFromHEVCParameterSets(CFAllocatorRef, size_t parameterSetCount,
    const uint8_t *const *parameterSetPointers, const size_t *parameterSetSizes, int NALUnitHeaderLength, CFDictionaryRef extensions,
    CMFormatDescriptionRef *formatDescriptionOut);
CM_EXPORT OSStatus CMVideoFormatDescriptionGetH264ParameterSetAtIndex(CMFormatDescriptionRef, size_t parameterSetIndex,
    const uint8_t **parameterSetPointerOut, size_t *parameterSetSizeOut, size_t *parameterSetCountOut, int *NALUnitHeaderLengthOut);
CM_EXPORT OSStatus CMVideoFormatDescriptionGetHEVCParameterSetAtIndex(CMFormatDescriptionRef, size_t parameterSetIndex,
    const uint8_t **parameterSetPointerOut, size_t *parameterSetSizeOut, size_t *parameterSetCountOut, int *NALUnitHeaderLengthOut);
#ifdef __cplusplus
}
#endif
