/* Hand-written open-source stand-in: Metal's C functions, inline makers and block types. Not Apple's header. */
#pragma once
#import <Foundation/Foundation.h>
NS_ASSUME_NONNULL_BEGIN
@protocol MTLDevice, MTLCommandBuffer, MTLLibrary, MTLFunction, MTLRenderPipelineState, MTLComputePipelineState, MTLDrawable;
#define MTL_EXTERN extern __attribute__((visibility("default")))
#define MTL_INLINE static inline
#define MTL_EXPORT __attribute__((visibility("default")))
#define API_AVAILABLE_IOS_MTL(...)
MTL_EXTERN id<MTLDevice> _Nullable MTLCreateSystemDefaultDevice(void) NS_RETURNS_RETAINED;
MTL_EXTERN NSArray<id<MTLDevice>> *MTLCopyAllDevices(void) NS_RETURNS_RETAINED;
typedef void (^MTLDeviceNotificationHandler)(id<MTLDevice> device, NSString *notifyName);
MTL_EXTERN NSArray<id<MTLDevice>> *MTLCopyAllDevicesWithObserver(id _Nullable __autoreleasing *_Nonnull observer,
                                                                 MTLDeviceNotificationHandler handler) NS_RETURNS_RETAINED;
MTL_EXTERN void MTLRemoveDeviceObserver(id observer);
typedef void (^MTLCommandBufferHandler)(id<MTLCommandBuffer>);
typedef void (^MTLDrawablePresentedHandler)(id<MTLDrawable>);
typedef void (^MTLNewLibraryCompletionHandler)(id<MTLLibrary> _Nullable library, NSError *_Nullable error);
typedef void (^MTLNewRenderPipelineStateCompletionHandler)(id<MTLRenderPipelineState> _Nullable state, NSError *_Nullable error);
typedef void (^MTLNewComputePipelineStateCompletionHandler)(id<MTLComputePipelineState> _Nullable state, NSError *_Nullable error);
typedef double CFTimeInterval_MTL;
typedef struct { uint32_t threadgroupsPerGrid[3]; } MTLDispatchThreadgroupsIndirectArguments;
typedef struct { uint32_t vertexCount, instanceCount, vertexStart, baseInstance; } MTLDrawPrimitivesIndirectArguments;
typedef struct { uint32_t indexCount, instanceCount, indexStart; int32_t baseVertex; uint32_t baseInstance; } MTLDrawIndexedPrimitivesIndirectArguments;
typedef struct { uint32_t patchCount, instanceCount, patchStart, baseInstance; } MTLDrawPatchIndirectArguments;
typedef struct { uint16_t edgeTessellationFactor[3]; uint16_t insideTessellationFactor; } MTLTriangleTessellationFactorsHalf;
typedef struct { uint16_t edgeTessellationFactor[4]; uint16_t insideTessellationFactor[2]; } MTLQuadTessellationFactorsHalf;
typedef uint64_t MTLGPUAddress;
typedef double MTLTimestamp_;
MTL_INLINE MTLOrigin MTLOriginMake(NSUInteger x, NSUInteger y, NSUInteger z) { MTLOrigin o = {x, y, z}; return o; }
MTL_INLINE MTLSize MTLSizeMake(NSUInteger w, NSUInteger h, NSUInteger d) { MTLSize s = {w, h, d}; return s; }
MTL_INLINE MTLRegion MTLRegionMake1D(NSUInteger x, NSUInteger w) { MTLRegion r = {{x, 0, 0}, {w, 1, 1}}; return r; }
MTL_INLINE MTLRegion MTLRegionMake2D(NSUInteger x, NSUInteger y, NSUInteger w, NSUInteger h) {
    MTLRegion r = {{x, y, 0}, {w, h, 1}}; return r; }
MTL_INLINE MTLRegion MTLRegionMake3D(NSUInteger x, NSUInteger y, NSUInteger z, NSUInteger w, NSUInteger h, NSUInteger d) {
    MTLRegion r = {{x, y, z}, {w, h, d}}; return r; }
MTL_INLINE MTLClearColor MTLClearColorMake(double r, double g, double b, double a) { MTLClearColor c = {r, g, b, a}; return c; }
MTL_INLINE MTLSamplePosition MTLSamplePositionMake(float x, float y) { MTLSamplePosition p = {x, y}; return p; }
MTL_INLINE MTLTextureSwizzleChannels MTLTextureSwizzleChannelsMake(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    MTLTextureSwizzleChannels s = {r, g, b, a}; return s; }
#define MTLTextureSwizzleChannelsDefault MTLTextureSwizzleChannelsMake(2, 3, 4, 5)
#define MTLResourceCPUCacheModeShift 0
#define MTLResourceStorageModeShift 4
#define MTLResourceHazardTrackingModeShift 8
NS_ASSUME_NONNULL_END
