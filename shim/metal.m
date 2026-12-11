#if defined(__APPLE__)
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#endif

#include "shim/metal.h"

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
#if defined(VEX_SOFTWARE_ONLY)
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
#if defined(VEX_SOFTWARE_ONLY)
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
        return "none";
    }
    MetalShimDevice *st = (MetalShimDevice*) (uintptr_t) devHandle;
    return (*st).nameBuf;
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
    if (devHandle == 0u || mslSource == NULL || entryName == NULL) {
        return 0u;
    }
    @autoreleasepool {
        MetalShimDevice *dev = (MetalShimDevice*) (uintptr_t) devHandle;
        NSString *src = [NSString stringWithUTF8String:mslSource];
        NSString *entry = [NSString stringWithUTF8String:entryName];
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
        if (buf0 != 0u) {
            MetalShimBuffer *b0 = (MetalShimBuffer*) (uintptr_t) buf0;
            [enc setBuffer:(*b0).buffer offset:0u atIndex:0u];
        }
        if (buf1 != 0u) {
            MetalShimBuffer *b1 = (MetalShimBuffer*) (uintptr_t) buf1;
            [enc setBuffer:(*b1).buffer offset:0u atIndex:1u];
        }
        if (buf2 != 0u) {
            MetalShimBuffer *b2 = (MetalShimBuffer*) (uintptr_t) buf2;
            [enc setBuffer:(*b2).buffer offset:0u atIndex:2u];
        }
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
string metal_device_name(u64 devHandle) { (void) devHandle; return "none"; }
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
