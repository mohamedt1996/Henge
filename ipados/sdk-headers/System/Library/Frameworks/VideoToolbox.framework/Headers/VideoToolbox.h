/* Hand-written open-source stand-in for the VideoToolbox C API (common core). Not Apple's header. */
#pragma once
#include <CoreMedia/CoreMedia.h>
#ifdef __cplusplus
extern "C" {
#endif
#define VT_EXPORT extern __attribute__((visibility("default")))
typedef CFTypeRef VTSessionRef;
typedef struct __attribute__((objc_bridge(id))) OpaqueVTCompressionSession *VTCompressionSessionRef;
typedef struct __attribute__((objc_bridge(id))) OpaqueVTDecompressionSession *VTDecompressionSessionRef;
typedef CF_OPTIONS(uint32_t, VTEncodeInfoFlags) { kVTEncodeInfo_Asynchronous = 1UL << 0, kVTEncodeInfo_FrameDropped = 1UL << 1 };
typedef CF_OPTIONS(uint32_t, VTDecodeFrameFlags) { kVTDecodeFrame_EnableAsynchronousDecompression = 1 << 0,
    kVTDecodeFrame_DoNotOutputFrame = 1 << 1, kVTDecodeFrame_1xRealTimePlayback = 1 << 2, kVTDecodeFrame_EnableTemporalProcessing = 1 << 3 };
typedef CF_OPTIONS(uint32_t, VTDecodeInfoFlags) { kVTDecodeInfo_Asynchronous = 1UL << 0, kVTDecodeInfo_FrameDropped = 1UL << 1,
    kVTDecodeInfo_ImageBufferModifiable = 1UL << 2 };
enum { kVTPropertyNotSupportedErr = -12900, kVTParameterErr = -12902, kVTInvalidSessionErr = -12903, kVTAllocationFailedErr = -12904,
       kVTVideoDecoderBadDataErr = -12909, kVTVideoDecoderUnsupportedDataFormatErr = -12910, kVTVideoDecoderMalfunctionErr = -12911,
       kVTVideoEncoderMalfunctionErr = -12912, kVTCouldNotFindVideoDecoderErr = -12906, kVTCouldNotFindVideoEncoderErr = -12908 };
typedef void (*VTCompressionOutputCallback)(void *outputCallbackRefCon, void *sourceFrameRefCon, OSStatus status,
                                            VTEncodeInfoFlags infoFlags, CMSampleBufferRef sampleBuffer);
typedef void (*VTDecompressionOutputCallback)(void *decompressionOutputRefCon, void *sourceFrameRefCon, OSStatus status,
    VTDecodeInfoFlags infoFlags, CVImageBufferRef imageBuffer, CMTime presentationTimeStamp, CMTime presentationDuration);
typedef struct { VTDecompressionOutputCallback decompressionOutputCallback; void *decompressionOutputRefCon; } VTDecompressionOutputCallbackRecord;
VT_EXPORT const CFStringRef kVTCompressionPropertyKey_AverageBitRate, kVTCompressionPropertyKey_DataRateLimits,
    kVTCompressionPropertyKey_MaxKeyFrameInterval, kVTCompressionPropertyKey_MaxKeyFrameIntervalDuration,
    kVTCompressionPropertyKey_RealTime, kVTCompressionPropertyKey_ProfileLevel, kVTCompressionPropertyKey_AllowFrameReordering,
    kVTCompressionPropertyKey_ExpectedFrameRate, kVTCompressionPropertyKey_UsingHardwareAcceleratedVideoEncoder,
    kVTCompressionPropertyKey_EncoderID, kVTEncodeFrameOptionKey_ForceKeyFrame,
    kVTVideoEncoderSpecification_EncoderID, kVTVideoEncoderSpecification_RequireHardwareAcceleratedVideoEncoder,
    kVTVideoEncoderSpecification_EnableHardwareAcceleratedVideoEncoder,
    kVTVideoDecoderSpecification_RequireHardwareAcceleratedVideoDecoder,
    kVTVideoDecoderSpecification_EnableHardwareAcceleratedVideoDecoder,
    kVTDecompressionPropertyKey_UsingHardwareAcceleratedVideoDecoder, kVTDecompressionPropertyKey_RealTime,
    kVTProfileLevel_H264_Baseline_AutoLevel, kVTProfileLevel_H264_Main_AutoLevel, kVTProfileLevel_H264_High_AutoLevel,
    kVTProfileLevel_HEVC_Main_AutoLevel, kVTProfileLevel_HEVC_Main10_AutoLevel;
VT_EXPORT OSStatus VTSessionSetProperty(VTSessionRef, CFStringRef propertyKey, CFTypeRef propertyValue);
VT_EXPORT OSStatus VTSessionCopyProperty(VTSessionRef, CFStringRef propertyKey, CFAllocatorRef, void *propertyValueOut);
VT_EXPORT OSStatus VTSessionSetProperties(VTSessionRef, CFDictionaryRef);
VT_EXPORT OSStatus VTSessionCopySupportedPropertyDictionary(VTSessionRef, CFDictionaryRef *out);
VT_EXPORT CFTypeID VTCompressionSessionGetTypeID(void), VTDecompressionSessionGetTypeID(void);
VT_EXPORT OSStatus VTCompressionSessionCreate(CFAllocatorRef, int32_t width, int32_t height, CMVideoCodecType codecType,
    CFDictionaryRef encoderSpecification, CFDictionaryRef sourceImageBufferAttributes, CFAllocatorRef compressedDataAllocator,
    VTCompressionOutputCallback outputCallback, void *outputCallbackRefCon, VTCompressionSessionRef *compressionSessionOut);
VT_EXPORT OSStatus VTCompressionSessionPrepareToEncodeFrames(VTCompressionSessionRef);
VT_EXPORT OSStatus VTCompressionSessionEncodeFrame(VTCompressionSessionRef, CVImageBufferRef imageBuffer, CMTime presentationTimeStamp,
    CMTime duration, CFDictionaryRef frameProperties, void *sourceFrameRefcon, VTEncodeInfoFlags *infoFlagsOut);
VT_EXPORT OSStatus VTCompressionSessionCompleteFrames(VTCompressionSessionRef, CMTime completeUntilPresentationTimeStamp);
VT_EXPORT void VTCompressionSessionInvalidate(VTCompressionSessionRef);
VT_EXPORT CVPixelBufferPoolRef VTCompressionSessionGetPixelBufferPool(VTCompressionSessionRef);
VT_EXPORT OSStatus VTDecompressionSessionCreate(CFAllocatorRef, CMVideoFormatDescriptionRef videoFormatDescription,
    CFDictionaryRef videoDecoderSpecification, CFDictionaryRef destinationImageBufferAttributes,
    const VTDecompressionOutputCallbackRecord *outputCallback, VTDecompressionSessionRef *decompressionSessionOut);
VT_EXPORT OSStatus VTDecompressionSessionDecodeFrame(VTDecompressionSessionRef, CMSampleBufferRef sampleBuffer,
    VTDecodeFrameFlags decodeFlags, void *sourceFrameRefCon, VTDecodeInfoFlags *infoFlagsOut);
VT_EXPORT OSStatus VTDecompressionSessionWaitForAsynchronousFrames(VTDecompressionSessionRef);
VT_EXPORT OSStatus VTDecompressionSessionFinishDelayedFrames(VTDecompressionSessionRef);
VT_EXPORT void VTDecompressionSessionInvalidate(VTDecompressionSessionRef);
VT_EXPORT Boolean VTDecompressionSessionCanAcceptFormatDescription(VTDecompressionSessionRef, CMFormatDescriptionRef);
VT_EXPORT Boolean VTIsHardwareDecodeSupported(CMVideoCodecType codecType);
VT_EXPORT OSStatus VTCopyVideoEncoderList(CFDictionaryRef options, CFArrayRef *listOfVideoEncodersOut);
#ifdef __cplusplus
}
#endif
