#if defined(__APPLE__)
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOSurface/IOSurface.h>
#endif

#include "shim/metal.h"

#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#if defined(__APPLE__)

/**
 * Internal Metal device state holding MTLDevice, command queue, and cached UTF-8 name.
 */
typedef struct MetalShimDevice {
    id<MTLDevice> device;
    id<MTLCommandQueue> queue;
    char nameBuf[128];
} MetalShimDevice;

/**
 * Internal Metal buffer state holding an MTLBuffer and its byte size.
 */
typedef struct MetalShimBuffer {
    id<MTLBuffer> buffer;
    bytes sizeBytes;
} MetalShimBuffer;

/**
 * Internal Metal texture state holding an MTLTexture and its dimensions.
 */
typedef struct MetalShimTexture {
    id<MTLTexture> texture;
    u32 width;
    u32 height;
    u32 pixelFormat;
} MetalShimTexture;

/**
 * Internal Metal compute pipeline state.
 */
typedef struct MetalShimCompute {
    id<MTLComputePipelineState> pipeline;
} MetalShimCompute;

static MTLPixelFormat MetalShim_toMtlFormat(u32 fmt)
{
    switch (fmt) {
        case 0u:  return MTLPixelFormatRGBA8Unorm;
        case 1u:  return MTLPixelFormatRGBA8Unorm_sRGB;
        case 2u:  return MTLPixelFormatRGBA16Float;
        case 3u:  return MTLPixelFormatRGBA32Float;
        case 4u:  return MTLPixelFormatRG16Float;
        case 5u:  return MTLPixelFormatR16Unorm;
        case 6u:  return MTLPixelFormatR32Float;
        case 7u:  return MTLPixelFormatR32Uint;
        case 8u:  return MTLPixelFormatDepth32Float;
        case 9u:  return MTLPixelFormatDepth32Float_Stencil8;
        case 10u: return MTLPixelFormatR8Unorm;
        default:  return MTLPixelFormatRGBA8Unorm;
    }
}

bool metal_is_available(void)
{
#if defined(VEX_SOFTWARE_ONLY) || defined(VEX_FORCE_VULKAN)
    return false;
#else
    @autoreleasepool {
        id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
        if (dev == nil) {
            return false;
        }
        [dev release];
        return true;
    }
#endif
}

u64 metal_device_create(void)
{
#if defined(VEX_SOFTWARE_ONLY) || defined(VEX_FORCE_VULKAN)
    return 0u;
#else
    @autoreleasepool {
        id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
        if (dev == nil) {
            return 0u;
        }
        id<MTLCommandQueue> queue = [dev newCommandQueue];
        if (queue == nil) {
            [dev release];
            return 0u;
        }
        MetalShimDevice *st = (MetalShimDevice*) calloc(1u, sizeof(MetalShimDevice));
        if (st == NULL) {
            [queue release];
            [dev release];
            return 0u;
        }
        (*st).device = dev;
        (*st).queue = queue;
        const char *utf8 = [[dev name] UTF8String];
        if (utf8 != NULL) {
            strncpy((*st).nameBuf, utf8, sizeof((*st).nameBuf) - 1u);
            (*st).nameBuf[sizeof((*st).nameBuf) - 1u] = '\0';
        } else {
            strncpy((*st).nameBuf, "Metal", sizeof((*st).nameBuf) - 1u);
        }
        return (u64) (uintptr_t) st;
    }
#endif
}

fn metal_device_destroy(u64 devHandle)
{
    if (devHandle == 0u) {
        return;
    }
    @autoreleasepool {
        MetalShimDevice *st = (MetalShimDevice*) (uintptr_t) devHandle;
        if ((*st).queue != nil) {
            [(*st).queue release];
            (*st).queue = nil;
        }
        if ((*st).device != nil) {
            [(*st).device release];
            (*st).device = nil;
        }
        free(st);
    }
}

string metal_device_name(u64 devHandle)
{
    if (devHandle == 0u) {
        return VEX_STR_LIT("none");
    }
    MetalShimDevice *st = (MetalShimDevice*) (uintptr_t) devHandle;
    return vex_str_from_cstr((*st).nameBuf);
}

u64 metal_device_max_buffer_bytes(u64 devHandle)
{
    if (devHandle == 0u) {
        return 0u;
    }
    MetalShimDevice *st = (MetalShimDevice*) (uintptr_t) devHandle;
    return (u64) [(*st).device maxBufferLength];
}

bool metal_device_has_unified_memory(u64 devHandle)
{
    if (devHandle == 0u) {
        return false;
    }
    MetalShimDevice *st = (MetalShimDevice*) (uintptr_t) devHandle;
    return [(*st).device hasUnifiedMemory] ? true : false;
}

bool metal_device_wait_idle(u64 devHandle)
{
    if (devHandle == 0u) {
        return false;
    }
    @autoreleasepool {
        MetalShimDevice *st = (MetalShimDevice*) (uintptr_t) devHandle;
        id<MTLCommandBuffer> cb = [(*st).queue commandBuffer];
        if (cb == nil) {
            return false;
        }
        [cb commit];
        [cb waitUntilCompleted];
        return [cb status] == MTLCommandBufferStatusCompleted;
    }
}

u64 metal_buffer_alloc(u64 devHandle, bytes sizeBytes)
{
    if (devHandle == 0u || sizeBytes == 0u) {
        return 0u;
    }
    @autoreleasepool {
        MetalShimDevice *dev = (MetalShimDevice*) (uintptr_t) devHandle;
        id<MTLBuffer> buf = [(*dev).device newBufferWithLength:(NSUInteger) sizeBytes
                                                       options:MTLResourceStorageModeShared];
        if (buf == nil) {
            return 0u;
        }
        MetalShimBuffer *st = (MetalShimBuffer*) calloc(1u, sizeof(MetalShimBuffer));
        if (st == NULL) {
            [buf release];
            return 0u;
        }
        (*st).buffer = buf;
        (*st).sizeBytes = sizeBytes;
        return (u64) (uintptr_t) st;
    }
}

fn metal_buffer_free(u64 bufHandle)
{
    if (bufHandle == 0u) {
        return;
    }
    @autoreleasepool {
        MetalShimBuffer *st = (MetalShimBuffer*) (uintptr_t) bufHandle;
        if ((*st).buffer != nil) {
            [(*st).buffer release];
            (*st).buffer = nil;
        }
        free(st);
    }
}

bytes metal_buffer_size(u64 bufHandle)
{
    if (bufHandle == 0u) {
        return 0u;
    }
    MetalShimBuffer *st = (MetalShimBuffer*) (uintptr_t) bufHandle;
    return (*st).sizeBytes;
}

bool metal_buffer_write(u64 bufHandle, bytes dstOffset, VexSlice_u8 src, bytes srcOffset, bytes len)
{
    if (bufHandle == 0u || src.ptr == NULL) {
        return false;
    }
    if (len == 0u) {
        return true;
    }
    MetalShimBuffer *st = (MetalShimBuffer*) (uintptr_t) bufHandle;
    if (dstOffset > (*st).sizeBytes || len > (*st).sizeBytes - dstOffset) {
        return false;
    }
    if (srcOffset > src.len || len > src.len - srcOffset) {
        return false;
    }
    u8 *dstPtr = (u8*) [(*st).buffer contents];
    if (dstPtr == NULL) {
        return false;
    }
    memcpy(dstPtr + dstOffset, src.ptr + srcOffset, len);
    return true;
}

bool metal_buffer_read(u64 bufHandle, bytes srcOffset, VexSlice_u8 dst, bytes dstOffset, bytes len)
{
    if (bufHandle == 0u || dst.ptr == NULL) {
        return false;
    }
    if (len == 0u) {
        return true;
    }
    MetalShimBuffer *st = (MetalShimBuffer*) (uintptr_t) bufHandle;
    if (srcOffset > (*st).sizeBytes || len > (*st).sizeBytes - srcOffset) {
        return false;
    }
    if (dstOffset > dst.len || len > dst.len - dstOffset) {
        return false;
    }
    const u8 *srcPtr = (const u8*) [(*st).buffer contents];
    if (srcPtr == NULL) {
        return false;
    }
    memcpy(dst.ptr + dstOffset, srcPtr + srcOffset, len);
    return true;
}

u64 metal_texture_alloc(u64 devHandle, u32 width, u32 height, u32 pixelFormat)
{
    if (devHandle == 0u || width == 0u || height == 0u) {
        return 0u;
    }
    @autoreleasepool {
        MetalShimDevice *dev = (MetalShimDevice*) (uintptr_t) devHandle;
        MTLTextureDescriptor *desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MetalShim_toMtlFormat(pixelFormat)
                                                                                        width:(NSUInteger) width
                                                                                       height:(NSUInteger) height
                                                                                    mipmapped:NO];
        if (desc == nil) {
            return 0u;
        }
        [desc setStorageMode:MTLStorageModeShared];
        [desc setUsage:(MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite | MTLTextureUsageRenderTarget)];
        id<MTLTexture> tex = [(*dev).device newTextureWithDescriptor:desc];
        if (tex == nil) {
            return 0u;
        }
        MetalShimTexture *st = (MetalShimTexture*) calloc(1u, sizeof(MetalShimTexture));
        if (st == NULL) {
            [tex release];
            return 0u;
        }
        (*st).texture = tex;
        (*st).width = width;
        (*st).height = height;
        (*st).pixelFormat = pixelFormat;
        return (u64) (uintptr_t) st;
    }
}

fn metal_texture_free(u64 texHandle)
{
    if (texHandle == 0u) {
        return;
    }
    @autoreleasepool {
        MetalShimTexture *st = (MetalShimTexture*) (uintptr_t) texHandle;
        if ((*st).texture != nil) {
            [(*st).texture release];
            (*st).texture = nil;
        }
        free(st);
    }
}

bool metal_texture_upload(u64 texHandle, VexSlice_u8 pixels, bytes rowStrideBytes)
{
    if (texHandle == 0u || pixels.ptr == NULL || rowStrideBytes == 0u) {
        return false;
    }
    MetalShimTexture *st = (MetalShimTexture*) (uintptr_t) texHandle;
    bytes needed = rowStrideBytes * (bytes) (*st).height;
    if (pixels.len < needed) {
        return false;
    }
    MTLRegion region = MTLRegionMake2D(0u, 0u, (NSUInteger) (*st).width, (NSUInteger) (*st).height);
    [(*st).texture replaceRegion:region
                     mipmapLevel:0u
                       withBytes:pixels.ptr
                     bytesPerRow:(NSUInteger) rowStrideBytes];
    return true;
}

bool metal_texture_readback(u64 texHandle, VexSlice_u8 outPixels, bytes rowStrideBytes)
{
    if (texHandle == 0u || outPixels.ptr == NULL || rowStrideBytes == 0u) {
        return false;
    }
    MetalShimTexture *st = (MetalShimTexture*) (uintptr_t) texHandle;
    bytes needed = rowStrideBytes * (bytes) (*st).height;
    if (outPixels.len < needed) {
        return false;
    }
    MTLRegion region = MTLRegionMake2D(0u, 0u, (NSUInteger) (*st).width, (NSUInteger) (*st).height);
    [(*st).texture getBytes:outPixels.ptr
                bytesPerRow:(NSUInteger) rowStrideBytes
                 fromRegion:region
                mipmapLevel:0u];
    return true;
}

bool metal_texture_clear(u64 devHandle, u64 texHandle, u32 rgba)
{
    if (devHandle == 0u || texHandle == 0u) {
        return false;
    }
    @autoreleasepool {
        MetalShimDevice *dev = (MetalShimDevice*) (uintptr_t) devHandle;
        MetalShimTexture *tex = (MetalShimTexture*) (uintptr_t) texHandle;
        id<MTLCommandBuffer> cb = [(*dev).queue commandBuffer];
        if (cb == nil) {
            return false;
        }
        MTLRenderPassDescriptor *rpd = [MTLRenderPassDescriptor renderPassDescriptor];
        MTLRenderPassColorAttachmentDescriptor *att = [[rpd colorAttachments] objectAtIndexedSubscript:0u];
        double r = (double) ((rgba >> 24) & 0xFFu) / 255.0;
        double g = (double) ((rgba >> 16) & 0xFFu) / 255.0;
        double b = (double) ((rgba >> 8) & 0xFFu) / 255.0;
        double a = (double) (rgba & 0xFFu) / 255.0;
        [att setTexture:(*tex).texture];
        [att setLoadAction:MTLLoadActionClear];
        [att setStoreAction:MTLStoreActionStore];
        [att setClearColor:MTLClearColorMake(r, g, b, a)];
        id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rpd];
        if (enc == nil) {
            return false;
        }
        [enc endEncoding];
        [cb commit];
        [cb waitUntilCompleted];
        return [cb status] == MTLCommandBufferStatusCompleted;
    }
}

u64 metal_compute_pipeline_create(u64 devHandle, string mslSource, string entryName)
{
    if (devHandle == 0u || mslSource.ptr == NULL || entryName.ptr == NULL) {
        return 0u;
    }
    @autoreleasepool {
        MetalShimDevice *dev = (MetalShimDevice*) (uintptr_t) devHandle;
        NSString *src = [[NSString alloc] initWithBytes:mslSource.ptr length:mslSource.len encoding:NSUTF8StringEncoding];
        NSString *entry = [[NSString alloc] initWithBytes:entryName.ptr length:entryName.len encoding:NSUTF8StringEncoding];
        if (src == nil || entry == nil) {
            return 0u;
        }
        NSError *err = nil;
        id<MTLLibrary> lib = [(*dev).device newLibraryWithSource:src options:nil error:&err];
        if (lib == nil) {
            return 0u;
        }
        id<MTLFunction> fnObj = [lib newFunctionWithName:entry];
        [lib release];
        if (fnObj == nil) {
            return 0u;
        }
        id<MTLComputePipelineState> pso = [(*dev).device newComputePipelineStateWithFunction:fnObj error:&err];
        [fnObj release];
        if (pso == nil) {
            return 0u;
        }
        MetalShimCompute *st = (MetalShimCompute*) calloc(1u, sizeof(MetalShimCompute));
        if (st == NULL) {
            [pso release];
            return 0u;
        }
        (*st).pipeline = pso;
        return (u64) (uintptr_t) st;
    }
}

fn metal_compute_pipeline_destroy(u64 pipeHandle)
{
    if (pipeHandle == 0u) {
        return;
    }
    @autoreleasepool {
        MetalShimCompute *st = (MetalShimCompute*) (uintptr_t) pipeHandle;
        if ((*st).pipeline != nil) {
            [(*st).pipeline release];
            (*st).pipeline = nil;
        }
        free(st);
    }
}

bool metal_compute_dispatch_1d(u64 devHandle, u64 pipeHandle, u64 buf0, u64 buf1, u64 buf2, u32 threads)
{
    if (devHandle == 0u || pipeHandle == 0u || threads == 0u) {
        return false;
    }
    @autoreleasepool {
        MetalShimDevice *dev = (MetalShimDevice*) (uintptr_t) devHandle;
        MetalShimCompute *comp = (MetalShimCompute*) (uintptr_t) pipeHandle;
        id<MTLCommandBuffer> cb = [(*dev).queue commandBuffer];
        if (cb == nil) {
            return false;
        }
        id<MTLComputeCommandEncoder> enc = [cb computeCommandEncoder];
        if (enc == nil) {
            return false;
        }
        [enc setComputePipelineState:(*comp).pipeline];
        u64 bufSizes[3] = { 0u, 0u, 0u };
        if (buf0 != 0u) {
            MetalShimBuffer *b0 = (MetalShimBuffer*) (uintptr_t) buf0;
            [enc setBuffer:(*b0).buffer offset:0u atIndex:0u];
            bufSizes[0] = (u64) (*b0).sizeBytes;
        }
        if (buf1 != 0u) {
            MetalShimBuffer *b1 = (MetalShimBuffer*) (uintptr_t) buf1;
            [enc setBuffer:(*b1).buffer offset:0u atIndex:1u];
            bufSizes[1] = (u64) (*b1).sizeBytes;
        }
        if (buf2 != 0u) {
            MetalShimBuffer *b2 = (MetalShimBuffer*) (uintptr_t) buf2;
            [enc setBuffer:(*b2).buffer offset:0u atIndex:2u];
            bufSizes[2] = (u64) (*b2).sizeBytes;
        }
        [enc setBytes:bufSizes length:sizeof(bufSizes) atIndex:30u];
        NSUInteger maxTg = [(*comp).pipeline maxTotalThreadsPerThreadgroup];
        if (maxTg == 0u) {
            maxTg = 1u;
        }
        NSUInteger tgWidth = (NSUInteger) threads < maxTg ? (NSUInteger) threads : maxTg;
        MTLSize grid = MTLSizeMake((NSUInteger) threads, 1u, 1u);
        MTLSize tg = MTLSizeMake(tgWidth, 1u, 1u);
        [enc dispatchThreads:grid threadsPerThreadgroup:tg];
        [enc endEncoding];
        [cb commit];
        [cb waitUntilCompleted];
        return [cb status] == MTLCommandBufferStatusCompleted;
    }
}

#else

bool metal_is_available(void) { return false; }
u64 metal_device_create(void) { return 0u; }
fn metal_device_destroy(u64 devHandle) { (void) devHandle; }
string metal_device_name(u64 devHandle) { (void) devHandle; return VEX_STR_LIT("none"); }
u64 metal_device_max_buffer_bytes(u64 devHandle) { (void) devHandle; return 0u; }
bool metal_device_has_unified_memory(u64 devHandle) { (void) devHandle; return false; }
bool metal_device_wait_idle(u64 devHandle) { (void) devHandle; return false; }
u64 metal_buffer_alloc(u64 devHandle, bytes sizeBytes) { (void) devHandle; (void) sizeBytes; return 0u; }
fn metal_buffer_free(u64 bufHandle) { (void) bufHandle; }
bytes metal_buffer_size(u64 bufHandle) { (void) bufHandle; return 0u; }
bool metal_buffer_write(u64 bufHandle, bytes dstOffset, VexSlice_u8 src, bytes srcOffset, bytes len) { (void) bufHandle; (void) dstOffset; (void) src; (void) srcOffset; (void) len; return false; }
bool metal_buffer_read(u64 bufHandle, bytes srcOffset, VexSlice_u8 dst, bytes dstOffset, bytes len) { (void) bufHandle; (void) srcOffset; (void) dst; (void) dstOffset; (void) len; return false; }
u64 metal_texture_alloc(u64 devHandle, u32 width, u32 height, u32 pixelFormat) { (void) devHandle; (void) width; (void) height; (void) pixelFormat; return 0u; }
fn metal_texture_free(u64 texHandle) { (void) texHandle; }
bool metal_texture_upload(u64 texHandle, VexSlice_u8 pixels, bytes rowStrideBytes) { (void) texHandle; (void) pixels; (void) rowStrideBytes; return false; }
bool metal_texture_readback(u64 texHandle, VexSlice_u8 outPixels, bytes rowStrideBytes) { (void) texHandle; (void) outPixels; (void) rowStrideBytes; return false; }
bool metal_texture_clear(u64 devHandle, u64 texHandle, u32 rgba) { (void) devHandle; (void) texHandle; (void) rgba; return false; }
u64 metal_compute_pipeline_create(u64 devHandle, string mslSource, string entryName) { (void) devHandle; (void) mslSource; (void) entryName; return 0u; }
fn metal_compute_pipeline_destroy(u64 pipeHandle) { (void) pipeHandle; }
bool metal_compute_dispatch_1d(u64 devHandle, u64 pipeHandle, u64 buf0, u64 buf1, u64 buf2, u32 threads) { (void) devHandle; (void) pipeHandle; (void) buf0; (void) buf1; (void) buf2; (void) threads; return false; }

#endif

static u64 g_vex_virtual_metal_dev = 0u;

static u64 vex_virtual_default_device(void)
{
    if (g_vex_virtual_metal_dev != 0u) {
        return g_vex_virtual_metal_dev;
    }
    if (metal_is_available()) {
        g_vex_virtual_metal_dev = metal_device_create();
    }
    return g_vex_virtual_metal_dev;
}

u64 vex_virtual_alloc(u64 *outDevice, const void *initData, bytes byteLen)
{
    if (outDevice) {
        *outDevice = 0u;
    }
    if (byteLen == 0u) {
        return 0u;
    }
    u64 dev = vex_virtual_default_device();
    if (dev != 0u) {
        u64 buf = metal_buffer_alloc(dev, byteLen);
        if (buf != 0u) {
            if (outDevice) {
                *outDevice = dev;
            }
            if (initData) {
                VexSlice_u8 slice = { (u8*) (uintptr_t) initData, byteLen };
                (void) metal_buffer_write(buf, 0u, slice, 0u, byteLen);
            }
            return buf;
        }
    }
    void *mem = malloc(byteLen);
    if (!mem) {
        return 0u;
    }
    if (initData) {
        memcpy(mem, initData, byteLen);
    } else {
        memset(mem, 0, byteLen);
    }
    return (u64) (uintptr_t) mem;
}

bool vex_virtual_upload(u64 device, u64 gpuBuf, bytes byteOffset, const void *srcData, bytes byteLen)
{
    if (gpuBuf == 0u || !srcData || byteLen == 0u) {
        return false;
    }
    if (device != 0u) {
        VexSlice_u8 slice = { (u8*) (uintptr_t) srcData, byteLen };
        return metal_buffer_write(gpuBuf, byteOffset, slice, 0u, byteLen);
    }
    u8 *dst = ((u8*) (uintptr_t) gpuBuf) + byteOffset;
    memcpy(dst, srcData, byteLen);
    return true;
}

bool vex_virtual_readback(u64 device, u64 gpuBuf, bytes byteOffset, void *dstData, bytes byteLen)
{
    if (gpuBuf == 0u || !dstData || byteLen == 0u) {
        return false;
    }
    if (device != 0u) {
        VexSlice_u8 slice = { (u8*) dstData, byteLen };
        return metal_buffer_read(gpuBuf, byteOffset, slice, 0u, byteLen);
    }
    const u8 *src = ((const u8*) (uintptr_t) gpuBuf) + byteOffset;
    memcpy(dstData, src, byteLen);
    return true;
}

fn vex_virtual_free(u64 device, u64 gpuBuf)
{
    if (gpuBuf == 0u) {
        return;
    }
    if (device != 0u) {
        metal_buffer_free(gpuBuf);
        return;
    }
    free((void*) (uintptr_t) gpuBuf);
}

/**
 * Internal OS backing handle wrapping IOSurfaceRef (macOS) or aligned CPU fallback.
 */
typedef struct MetalShimIOSurface {
#if defined(__APPLE__)
    IOSurfaceRef surface;
#endif
    u8 *cpuFallback;
    u32 width;
    u32 height;
    u32 strideBytes;
    u32 bytesPerPixel;
} MetalShimIOSurface;

static u32 MetalShim_align16(u32 n)
{
    return (n + 15u) & ~15u;
}

u64 metal_iosurface_create(u32 width, u32 height, u32 bytesPerPixel)
{
    if (width == 0u || height == 0u || bytesPerPixel == 0u) {
        return 0u;
    }
    u32 stride = MetalShim_align16(width * bytesPerPixel);
    bytes allocSize = ((bytes) stride) * ((bytes) height);
    MetalShimIOSurface *st = (MetalShimIOSurface*) calloc(1u, sizeof(MetalShimIOSurface));
    if (st == NULL) {
        return 0u;
    }
    (*st).width = width;
    (*st).height = height;
    (*st).strideBytes = stride;
    (*st).bytesPerPixel = bytesPerPixel;
#if defined(__APPLE__) && !defined(VEX_SOFTWARE_ONLY)
    @autoreleasepool {
        NSDictionary *props = @{
            (NSString*) kIOSurfaceWidth: @(width),
            (NSString*) kIOSurfaceHeight: @(height),
            (NSString*) kIOSurfaceBytesPerElement: @(bytesPerPixel),
            (NSString*) kIOSurfaceBytesPerRow: @(stride),
            (NSString*) kIOSurfaceAllocSize: @((unsigned long long) allocSize),
            (NSString*) kIOSurfacePixelFormat: @(0x52474241u)
        };
        IOSurfaceRef surf = IOSurfaceCreate((__bridge CFDictionaryRef) props);
        if (surf != NULL) {
            (*st).surface = surf;
            (*st).strideBytes = (u32) IOSurfaceGetBytesPerRow(surf);
            return (u64) (uintptr_t) st;
        }
    }
#endif
    (*st).cpuFallback = (u8*) calloc(1u, allocSize);
    if ((*st).cpuFallback == NULL) {
        free(st);
        return 0u;
    }
    return (u64) (uintptr_t) st;
}

u32 metal_iosurface_stride(u64 surfHandle)
{
    if (surfHandle == 0u) {
        return 0u;
    }
    MetalShimIOSurface *st = (MetalShimIOSurface*) (uintptr_t) surfHandle;
    return (*st).strideBytes;
}

bool metal_iosurface_upload_rgba(u64 surfHandle, VexSlice_u8 pixels, bytes rowStrideBytes)
{
    if (surfHandle == 0u || pixels.ptr == NULL || rowStrideBytes == 0u) {
        return false;
    }
    MetalShimIOSurface *st = (MetalShimIOSurface*) (uintptr_t) surfHandle;
    bytes rowBytes = ((bytes) (*st).width) * ((bytes) (*st).bytesPerPixel);
    if (rowStrideBytes < rowBytes || pixels.len < rowStrideBytes * ((bytes) (*st).height)) {
        return false;
    }
#if defined(__APPLE__)
    if ((*st).surface != NULL) {
        if (IOSurfaceLock((*st).surface, 0u, NULL) != kIOReturnSuccess) {
            return false;
        }
        u8 *dst = (u8*) IOSurfaceGetBaseAddress((*st).surface);
        if (dst == NULL) {
            IOSurfaceUnlock((*st).surface, 0u, NULL);
            return false;
        }
        for (u32 y = 0u; y < (*st).height; y++) {
            memcpy(dst + (((bytes) y) * ((bytes) (*st).strideBytes)),
                   pixels.ptr + (((bytes) y) * rowStrideBytes),
                   rowBytes);
        }
        IOSurfaceUnlock((*st).surface, 0u, NULL);
        return true;
    }
#endif
    if ((*st).cpuFallback == NULL) {
        return false;
    }
    for (u32 y = 0u; y < (*st).height; y++) {
        memcpy((*st).cpuFallback + (((bytes) y) * ((bytes) (*st).strideBytes)),
               pixels.ptr + (((bytes) y) * rowStrideBytes),
               rowBytes);
    }
    return true;
}

bool metal_iosurface_read_rgba(u64 surfHandle, VexSlice_u8 outPixels, bytes rowStrideBytes)
{
    if (surfHandle == 0u || outPixels.ptr == NULL || rowStrideBytes == 0u) {
        return false;
    }
    MetalShimIOSurface *st = (MetalShimIOSurface*) (uintptr_t) surfHandle;
    bytes rowBytes = ((bytes) (*st).width) * ((bytes) (*st).bytesPerPixel);
    if (rowStrideBytes < rowBytes || outPixels.len < rowStrideBytes * ((bytes) (*st).height)) {
        return false;
    }
#if defined(__APPLE__)
    if ((*st).surface != NULL) {
        if (IOSurfaceLock((*st).surface, kIOSurfaceLockReadOnly, NULL) != kIOReturnSuccess) {
            return false;
        }
        const u8 *src = (const u8*) IOSurfaceGetBaseAddress((*st).surface);
        if (src == NULL) {
            IOSurfaceUnlock((*st).surface, kIOSurfaceLockReadOnly, NULL);
            return false;
        }
        for (u32 y = 0u; y < (*st).height; y++) {
            memcpy(outPixels.ptr + (((bytes) y) * rowStrideBytes),
                   src + (((bytes) y) * ((bytes) (*st).strideBytes)),
                   rowBytes);
        }
        IOSurfaceUnlock((*st).surface, kIOSurfaceLockReadOnly, NULL);
        return true;
    }
#endif
    if ((*st).cpuFallback == NULL) {
        return false;
    }
    for (u32 y = 0u; y < (*st).height; y++) {
        memcpy(outPixels.ptr + (((bytes) y) * rowStrideBytes),
               (*st).cpuFallback + (((bytes) y) * ((bytes) (*st).strideBytes)),
               rowBytes);
    }
    return true;
}

fn metal_iosurface_free(u64 surfHandle)
{
    if (surfHandle == 0u) {
        return;
    }
    MetalShimIOSurface *st = (MetalShimIOSurface*) (uintptr_t) surfHandle;
#if defined(__APPLE__)
    if ((*st).surface != NULL) {
        CFRelease((*st).surface);
        (*st).surface = NULL;
    }
#endif
    if ((*st).cpuFallback != NULL) {
        free((*st).cpuFallback);
        (*st).cpuFallback = NULL;
    }
    free(st);
}

#define VEX_BINDLESS_MAX_SLOTS 4096u
#define VEX_BINDLESS_RETIRE_FRAMES 3u
#define VEX_BINDLESS_RETIRE_CAP 256u

/**
 * Runtime-owned bindless texture table with dummy white slot 0, free-list,
 * and 3-frame deferred GPU retirement ring.
 */
typedef struct MetalBindlessTable {
    bool initialized;
    u64 device;
    u64 tableBufHandle;
    u64 resourceIds[VEX_BINDLESS_MAX_SLOTS];
    bool occupied[VEX_BINDLESS_MAX_SLOTS];
    u32 freeStack[VEX_BINDLESS_MAX_SLOTS];
    u32 freeTop;
    u32 nextFresh;
    u32 activeCount;
    u64 genCounter;
    u64 frameIndex;
#if defined(__APPLE__)
    id<MTLTexture> textures[VEX_BINDLESS_MAX_SLOTS];
    id<MTLTexture> dummyTex;
    id<MTLTexture> retireRing[VEX_BINDLESS_RETIRE_FRAMES][VEX_BINDLESS_RETIRE_CAP];
    u32 retireCounts[VEX_BINDLESS_RETIRE_FRAMES];
#endif
} MetalBindlessTable;

static MetalBindlessTable g_vex_bindless;
static atomic_flag g_vex_bindless_lock = ATOMIC_FLAG_INIT;

static fn MetalBindless_lock(void)
{
    while (atomic_flag_test_and_set_explicit(&g_vex_bindless_lock, memory_order_acquire)) {
    }
}

static fn MetalBindless_unlock(void)
{
    atomic_flag_clear_explicit(&g_vex_bindless_lock, memory_order_release);
}

static fn MetalBindless_writeSlotId(u32 slot, u64 resId)
{
    g_vex_bindless.resourceIds[slot] = resId;
#if defined(__APPLE__) && !defined(VEX_SOFTWARE_ONLY)
    if (g_vex_bindless.tableBufHandle != 0u) {
        MetalShimBuffer *tb = (MetalShimBuffer*) (uintptr_t) g_vex_bindless.tableBufHandle;
        u64 *gpuIds = (u64*) [(*tb).buffer contents];
        if (gpuIds != NULL) {
            gpuIds[slot] = resId;
        }
    }
#endif
}

static fn MetalBindless_ensureInit(void)
{
    if (g_vex_bindless.initialized) {
        return;
    }
    memset(&g_vex_bindless, 0, sizeof(g_vex_bindless));
    g_vex_bindless.initialized = true;
    g_vex_bindless.nextFresh = 1u;
    g_vex_bindless.genCounter = 1u;
    g_vex_bindless.occupied[0] = true;
    u64 dummyId = 0x5645580000000001ULL;
#if defined(__APPLE__) && !defined(VEX_SOFTWARE_ONLY)
    u64 dev = vex_virtual_default_device();
    g_vex_bindless.device = dev;
    if (dev != 0u) {
        g_vex_bindless.tableBufHandle = metal_buffer_alloc(dev, (bytes) VEX_BINDLESS_MAX_SLOTS * sizeof(u64));
        @autoreleasepool {
            MetalShimDevice *d = (MetalShimDevice*) (uintptr_t) dev;
            MTLTextureDescriptor *desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                            width:1u
                                                                                           height:1u
                                                                                        mipmapped:NO];
            [desc setStorageMode:MTLStorageModeShared];
            [desc setUsage:MTLTextureUsageShaderRead];
            id<MTLTexture> whiteTex = [(*d).device newTextureWithDescriptor:desc];
            if (whiteTex != nil) {
                u8 whitePx[4] = { 255u, 255u, 255u, 255u };
                MTLRegion r = MTLRegionMake2D(0u, 0u, 1u, 1u);
                [whiteTex replaceRegion:r mipmapLevel:0u withBytes:whitePx bytesPerRow:4u];
                g_vex_bindless.dummyTex = whiteTex;
                g_vex_bindless.textures[0] = whiteTex;
                dummyId = [whiteTex gpuResourceID]._impl;
            }
        }
    }
#endif
    for (u32 i = 0u; i < VEX_BINDLESS_MAX_SLOTS; i++) {
        MetalBindless_writeSlotId(i, dummyId);
    }
}

static u32 MetalBindless_allocSlot(void)
{
    if (g_vex_bindless.freeTop > 0u) {
        g_vex_bindless.freeTop = g_vex_bindless.freeTop - 1u;
        u32 slot = g_vex_bindless.freeStack[g_vex_bindless.freeTop];
        g_vex_bindless.occupied[slot] = true;
        g_vex_bindless.activeCount = g_vex_bindless.activeCount + 1u;
        return slot;
    }
    if (g_vex_bindless.nextFresh >= VEX_BINDLESS_MAX_SLOTS) {
        return 0u;
    }
    u32 slot = g_vex_bindless.nextFresh;
    g_vex_bindless.nextFresh = g_vex_bindless.nextFresh + 1u;
    g_vex_bindless.occupied[slot] = true;
    g_vex_bindless.activeCount = g_vex_bindless.activeCount + 1u;
    return slot;
}

#if defined(__APPLE__) && !defined(VEX_SOFTWARE_ONLY)
static fn MetalBindless_retireTexture(id<MTLTexture> tex)
{
    if (tex == nil || tex == g_vex_bindless.dummyTex) {
        return;
    }
    u32 bucket = (u32) (g_vex_bindless.frameIndex % VEX_BINDLESS_RETIRE_FRAMES);
    u32 cnt = g_vex_bindless.retireCounts[bucket];
    if (cnt < VEX_BINDLESS_RETIRE_CAP) {
        g_vex_bindless.retireRing[bucket][cnt] = tex;
        g_vex_bindless.retireCounts[bucket] = cnt + 1u;
    } else {
        [tex release];
    }
}

static id<MTLTexture> MetalBindless_createRgbaTexture(VexSlice_u8 pixels, u32 width, u32 height,
                                                      bytes rowStrideBytes, u32 pixelFormat)
{
    if (g_vex_bindless.device == 0u || pixels.ptr == NULL || width == 0u || height == 0u || rowStrideBytes == 0u) {
        return nil;
    }
    if (pixels.len < rowStrideBytes * ((bytes) height)) {
        return nil;
    }
    @autoreleasepool {
        MetalShimDevice *d = (MetalShimDevice*) (uintptr_t) g_vex_bindless.device;
        MTLTextureDescriptor *desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MetalShim_toMtlFormat(pixelFormat)
                                                                                        width:(NSUInteger) width
                                                                                       height:(NSUInteger) height
                                                                                    mipmapped:NO];
        if (desc == nil) {
            return nil;
        }
        [desc setStorageMode:MTLStorageModeShared];
        [desc setUsage:MTLTextureUsageShaderRead];
        id<MTLTexture> tex = [(*d).device newTextureWithDescriptor:desc];
        if (tex == nil) {
            return nil;
        }
        MTLRegion region = MTLRegionMake2D(0u, 0u, (NSUInteger) width, (NSUInteger) height);
        [tex replaceRegion:region mipmapLevel:0u withBytes:pixels.ptr bytesPerRow:(NSUInteger) rowStrideBytes];
        return tex;
    }
}

static id<MTLTexture> MetalBindless_createIOSurfaceTexture(u64 surfHandle, u32 width, u32 height, u32 pixelFormat)
{
    if (g_vex_bindless.device == 0u || surfHandle == 0u || width == 0u || height == 0u) {
        return nil;
    }
    MetalShimIOSurface *st = (MetalShimIOSurface*) (uintptr_t) surfHandle;
    if ((*st).surface == NULL) {
        return nil;
    }
    @autoreleasepool {
        MetalShimDevice *d = (MetalShimDevice*) (uintptr_t) g_vex_bindless.device;
        MTLTextureDescriptor *desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MetalShim_toMtlFormat(pixelFormat)
                                                                                        width:(NSUInteger) width
                                                                                       height:(NSUInteger) height
                                                                                    mipmapped:NO];
        if (desc == nil) {
            return nil;
        }
        [desc setStorageMode:MTLStorageModeShared];
        [desc setUsage:MTLTextureUsageShaderRead];
        return [(*d).device newTextureWithDescriptor:desc iosurface:(*st).surface plane:0u];
    }
}
#endif

u32 metal_bindless_register_rgba(VexSlice_u8 pixels, u32 width, u32 height,
                                 bytes rowStrideBytes, u32 pixelFormat)
{
    if (pixels.ptr == NULL || width == 0u || height == 0u || rowStrideBytes == 0u) {
        return 0u;
    }
    if (pixels.len < rowStrideBytes * ((bytes) height)) {
        return 0u;
    }
    MetalBindless_lock();
    MetalBindless_ensureInit();
    u32 slot = MetalBindless_allocSlot();
    if (slot == 0u) {
        MetalBindless_unlock();
        return 0u;
    }
    g_vex_bindless.genCounter = g_vex_bindless.genCounter + 1u;
    u64 resId = 0x5645580000000000ULL | ((g_vex_bindless.genCounter & 0xFFFFULL) << 32) | (u64) slot;
#if defined(__APPLE__) && !defined(VEX_SOFTWARE_ONLY)
    if (g_vex_bindless.device != 0u) {
        id<MTLTexture> tex = MetalBindless_createRgbaTexture(pixels, width, height, rowStrideBytes, pixelFormat);
        if (tex == nil) {
            g_vex_bindless.occupied[slot] = false;
            g_vex_bindless.activeCount = g_vex_bindless.activeCount - 1u;
            g_vex_bindless.freeStack[g_vex_bindless.freeTop] = slot;
            g_vex_bindless.freeTop = g_vex_bindless.freeTop + 1u;
            MetalBindless_unlock();
            return 0u;
        }
        g_vex_bindless.textures[slot] = tex;
        resId = [tex gpuResourceID]._impl;
    }
#else
    (void) pixelFormat;
#endif
    MetalBindless_writeSlotId(slot, resId);
    MetalBindless_unlock();
    return slot;
}

u32 metal_bindless_register_iosurface(u64 surfHandle, u32 width, u32 height, u32 pixelFormat)
{
    if (surfHandle == 0u || width == 0u || height == 0u) {
        return 0u;
    }
    MetalBindless_lock();
    MetalBindless_ensureInit();
    u32 slot = MetalBindless_allocSlot();
    if (slot == 0u) {
        MetalBindless_unlock();
        return 0u;
    }
    g_vex_bindless.genCounter = g_vex_bindless.genCounter + 1u;
    u64 resId = 0x5645580000000000ULL | ((g_vex_bindless.genCounter & 0xFFFFULL) << 32) | (u64) slot;
#if defined(__APPLE__) && !defined(VEX_SOFTWARE_ONLY)
    if (g_vex_bindless.device != 0u) {
        id<MTLTexture> tex = MetalBindless_createIOSurfaceTexture(surfHandle, width, height, pixelFormat);
        if (tex != nil) {
            g_vex_bindless.textures[slot] = tex;
            resId = [tex gpuResourceID]._impl;
        }
    }
#else
    (void) pixelFormat;
#endif
    MetalBindless_writeSlotId(slot, resId);
    MetalBindless_unlock();
    return slot;
}

bool metal_bindless_replace_rgba(u32 slot, VexSlice_u8 pixels, u32 width, u32 height,
                                 bytes rowStrideBytes, u32 pixelFormat)
{
    if (slot == 0u || slot >= VEX_BINDLESS_MAX_SLOTS || pixels.ptr == NULL || width == 0u || height == 0u || rowStrideBytes == 0u) {
        return false;
    }
    if (pixels.len < rowStrideBytes * ((bytes) height)) {
        return false;
    }
    MetalBindless_lock();
    MetalBindless_ensureInit();
    if (!g_vex_bindless.occupied[slot]) {
        MetalBindless_unlock();
        return false;
    }
    g_vex_bindless.genCounter = g_vex_bindless.genCounter + 1u;
    u64 resId = 0x5645580000000000ULL | ((g_vex_bindless.genCounter & 0xFFFFULL) << 32) | (u64) slot;
#if defined(__APPLE__) && !defined(VEX_SOFTWARE_ONLY)
    if (g_vex_bindless.device != 0u) {
        id<MTLTexture> newTex = MetalBindless_createRgbaTexture(pixels, width, height, rowStrideBytes, pixelFormat);
        if (newTex == nil) {
            MetalBindless_unlock();
            return false;
        }
        id<MTLTexture> oldTex = g_vex_bindless.textures[slot];
        g_vex_bindless.textures[slot] = newTex;
        resId = [newTex gpuResourceID]._impl;
        MetalBindless_writeSlotId(slot, resId);
        MetalBindless_retireTexture(oldTex);
        MetalBindless_unlock();
        return true;
    }
#else
    (void) pixelFormat;
#endif
    MetalBindless_writeSlotId(slot, resId);
    MetalBindless_unlock();
    return true;
}

bool metal_bindless_replace_iosurface(u32 slot, u64 surfHandle, u32 width, u32 height,
                                      u32 pixelFormat)
{
    if (slot == 0u || slot >= VEX_BINDLESS_MAX_SLOTS || surfHandle == 0u || width == 0u || height == 0u) {
        return false;
    }
    MetalBindless_lock();
    MetalBindless_ensureInit();
    if (!g_vex_bindless.occupied[slot]) {
        MetalBindless_unlock();
        return false;
    }
    g_vex_bindless.genCounter = g_vex_bindless.genCounter + 1u;
    u64 resId = 0x5645580000000000ULL | ((g_vex_bindless.genCounter & 0xFFFFULL) << 32) | (u64) slot;
#if defined(__APPLE__) && !defined(VEX_SOFTWARE_ONLY)
    if (g_vex_bindless.device != 0u) {
        id<MTLTexture> newTex = MetalBindless_createIOSurfaceTexture(surfHandle, width, height, pixelFormat);
        if (newTex != nil) {
            id<MTLTexture> oldTex = g_vex_bindless.textures[slot];
            g_vex_bindless.textures[slot] = newTex;
            resId = [newTex gpuResourceID]._impl;
            MetalBindless_writeSlotId(slot, resId);
            MetalBindless_retireTexture(oldTex);
            MetalBindless_unlock();
            return true;
        }
    }
#else
    (void) pixelFormat;
#endif
    MetalBindless_writeSlotId(slot, resId);
    MetalBindless_unlock();
    return true;
}

fn metal_bindless_unregister(u32 slot)
{
    if (slot == 0u || slot >= VEX_BINDLESS_MAX_SLOTS) {
        return;
    }
    MetalBindless_lock();
    MetalBindless_ensureInit();
    if (!g_vex_bindless.occupied[slot]) {
        MetalBindless_unlock();
        return;
    }
    MetalBindless_writeSlotId(slot, g_vex_bindless.resourceIds[0]);
#if defined(__APPLE__) && !defined(VEX_SOFTWARE_ONLY)
    id<MTLTexture> oldTex = g_vex_bindless.textures[slot];
    g_vex_bindless.textures[slot] = nil;
    MetalBindless_retireTexture(oldTex);
#endif
    g_vex_bindless.occupied[slot] = false;
    if (g_vex_bindless.activeCount > 0u) {
        g_vex_bindless.activeCount = g_vex_bindless.activeCount - 1u;
    }
    g_vex_bindless.freeStack[g_vex_bindless.freeTop] = slot;
    g_vex_bindless.freeTop = g_vex_bindless.freeTop + 1u;
    MetalBindless_unlock();
}

fn metal_bindless_advance_frame(void)
{
    MetalBindless_lock();
    MetalBindless_ensureInit();
    g_vex_bindless.frameIndex = g_vex_bindless.frameIndex + 1u;
#if defined(__APPLE__) && !defined(VEX_SOFTWARE_ONLY)
    u32 bucket = (u32) (g_vex_bindless.frameIndex % VEX_BINDLESS_RETIRE_FRAMES);
    u32 cnt = g_vex_bindless.retireCounts[bucket];
    if (cnt > 0u) {
        @autoreleasepool {
            for (u32 i = 0u; i < cnt; i++) {
                if (g_vex_bindless.retireRing[bucket][i] != nil) {
                    [g_vex_bindless.retireRing[bucket][i] release];
                    g_vex_bindless.retireRing[bucket][i] = nil;
                }
            }
        }
        g_vex_bindless.retireCounts[bucket] = 0u;
    }
#endif
    MetalBindless_unlock();
}

u64 metal_bindless_slot_resource_id(u32 slot)
{
    MetalBindless_lock();
    MetalBindless_ensureInit();
    u64 id = (slot < VEX_BINDLESS_MAX_SLOTS) ? g_vex_bindless.resourceIds[slot] : g_vex_bindless.resourceIds[0];
    MetalBindless_unlock();
    return id;
}

u64 metal_bindless_table_buffer(void)
{
    MetalBindless_lock();
    MetalBindless_ensureInit();
    u64 buf = g_vex_bindless.tableBufHandle;
    MetalBindless_unlock();
    return buf;
}

u32 metal_bindless_slot_count(void)
{
    MetalBindless_lock();
    MetalBindless_ensureInit();
    u32 cnt = g_vex_bindless.activeCount;
    MetalBindless_unlock();
    return cnt;
}
