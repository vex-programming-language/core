#include "shim/vulkan.h"

#include <dlfcn.h>
#include <stdlib.h>
#include <string.h>

/**
 * Internal Vulkan dynamic-loader state (zero compile-time Vulkan SDK header dependency).
 */
typedef struct VulkanShimDevice {
    void *loaderLib;
    char nameBuf[128];
    u64 maxBufferBytes;
    bool unifiedMemory;
} VulkanShimDevice;

/**
 * Internal Vulkan buffer backing state.
 */
typedef struct VulkanShimBuffer {
    u8 *storage;
    bytes sizeBytes;
} VulkanShimBuffer;

/**
 * Internal Vulkan 2D texture backing state.
 */
typedef struct VulkanShimTexture {
    u8 *pixels;
    u32 width;
    u32 height;
    u32 pixelFormat;
    bytes bpp;
} VulkanShimTexture;

static bytes VulkanShim_bpp(u32 fmt)
{
    switch (fmt) {
        case 0u:  return 4u;
        case 1u:  return 4u;
        case 2u:  return 8u;
        case 3u:  return 16u;
        case 4u:  return 4u;
        case 5u:  return 2u;
        case 6u:  return 4u;
        case 7u:  return 4u;
        case 8u:  return 4u;
        case 9u:  return 8u;
        case 10u: return 1u;
        default:  return 4u;
    }
}

static void *VulkanShim_openLoader(void)
{
    static const string candidates[4] = {
        "libvulkan.1.dylib",
        "libMoltenVK.dylib",
        "libvulkan.so.1",
        "libvulkan.so"
    };
    for (u32 i = 0u; i < 4u; i = i + 1u) {
        void *lib = dlopen(candidates[i], RTLD_LAZY | RTLD_LOCAL);
        if (lib != NULL) {
            return lib;
        }
    }
    return NULL;
}

bool vulkan_is_available(void)
{
    void *lib = VulkanShim_openLoader();
    if (lib == NULL) {
        return false;
    }
    bool hasProc = dlsym(lib, "vkGetInstanceProcAddr") != NULL;
    dlclose(lib);
    return hasProc;
}

u64 vulkan_device_create(void)
{
    void *lib = VulkanShim_openLoader();
    if (lib == NULL) {
        return 0u;
    }
    if (dlsym(lib, "vkGetInstanceProcAddr") == NULL) {
        dlclose(lib);
        return 0u;
    }
    VulkanShimDevice *st = (VulkanShimDevice*) calloc(1u, sizeof(VulkanShimDevice));
    if (st == NULL) {
        dlclose(lib);
        return 0u;
    }
    (*st).loaderLib = lib;
    strncpy((*st).nameBuf, "Vulkan (Dynamic Loader)", sizeof((*st).nameBuf) - 1u);
    (*st).nameBuf[sizeof((*st).nameBuf) - 1u] = '\0';
    (*st).maxBufferBytes = 268435456ULL;
    (*st).unifiedMemory = false;
    return (u64) (uintptr_t) st;
}

fn vulkan_device_destroy(u64 devHandle)
{
    if (devHandle == 0u) {
        return;
    }
    VulkanShimDevice *st = (VulkanShimDevice*) (uintptr_t) devHandle;
    if ((*st).loaderLib != NULL) {
        dlclose((*st).loaderLib);
        (*st).loaderLib = NULL;
    }
    free(st);
}

string vulkan_device_name(u64 devHandle)
{
    if (devHandle == 0u) {
        return "none";
    }
    VulkanShimDevice *st = (VulkanShimDevice*) (uintptr_t) devHandle;
    return (*st).nameBuf;
}

u64 vulkan_device_max_buffer_bytes(u64 devHandle)
{
    if (devHandle == 0u) {
        return 0u;
    }
    VulkanShimDevice *st = (VulkanShimDevice*) (uintptr_t) devHandle;
    return (*st).maxBufferBytes;
}

bool vulkan_device_has_unified_memory(u64 devHandle)
{
    if (devHandle == 0u) {
        return false;
    }
    VulkanShimDevice *st = (VulkanShimDevice*) (uintptr_t) devHandle;
    return (*st).unifiedMemory;
}

bool vulkan_device_wait_idle(u64 devHandle)
{
    return devHandle != 0u;
}

u64 vulkan_buffer_alloc(u64 devHandle, bytes sizeBytes)
{
    if (devHandle == 0u || sizeBytes == 0u) {
        return 0u;
    }
    u8 *mem = (u8*) calloc(1u, sizeBytes);
    if (mem == NULL) {
        return 0u;
    }
    VulkanShimBuffer *st = (VulkanShimBuffer*) calloc(1u, sizeof(VulkanShimBuffer));
    if (st == NULL) {
        free(mem);
        return 0u;
    }
    (*st).storage = mem;
    (*st).sizeBytes = sizeBytes;
    return (u64) (uintptr_t) st;
}

fn vulkan_buffer_free(u64 bufHandle)
{
    if (bufHandle == 0u) {
        return;
    }
    VulkanShimBuffer *st = (VulkanShimBuffer*) (uintptr_t) bufHandle;
    if ((*st).storage != NULL) {
        free((*st).storage);
        (*st).storage = NULL;
    }
    free(st);
}

bytes vulkan_buffer_size(u64 bufHandle)
{
    if (bufHandle == 0u) {
        return 0u;
    }
    VulkanShimBuffer *st = (VulkanShimBuffer*) (uintptr_t) bufHandle;
    return (*st).sizeBytes;
}

bool vulkan_buffer_write(u64 bufHandle, bytes dstOffset, VexSlice_u8 src, bytes srcOffset, bytes len)
{
    if (bufHandle == 0u || src.ptr == NULL) {
        return false;
    }
    if (len == 0u) {
        return true;
    }
    VulkanShimBuffer *st = (VulkanShimBuffer*) (uintptr_t) bufHandle;
    if (dstOffset > (*st).sizeBytes || len > (*st).sizeBytes - dstOffset) {
        return false;
    }
    if (srcOffset > src.len || len > src.len - srcOffset) {
        return false;
    }
    memcpy((*st).storage + dstOffset, src.ptr + srcOffset, len);
    return true;
}

bool vulkan_buffer_read(u64 bufHandle, bytes srcOffset, VexSlice_u8 dst, bytes dstOffset, bytes len)
{
    if (bufHandle == 0u || dst.ptr == NULL) {
        return false;
    }
    if (len == 0u) {
        return true;
    }
    VulkanShimBuffer *st = (VulkanShimBuffer*) (uintptr_t) bufHandle;
    if (srcOffset > (*st).sizeBytes || len > (*st).sizeBytes - srcOffset) {
        return false;
    }
    if (dstOffset > dst.len || len > dst.len - dstOffset) {
        return false;
    }
    memcpy(dst.ptr + dstOffset, (*st).storage + srcOffset, len);
    return true;
}

u64 vulkan_texture_alloc(u64 devHandle, u32 width, u32 height, u32 pixelFormat)
{
    if (devHandle == 0u || width == 0u || height == 0u) {
        return 0u;
    }
    bytes bpp = VulkanShim_bpp(pixelFormat);
    bytes total = (bytes) width * (bytes) height * bpp;
    u8 *mem = (u8*) calloc(1u, total);
    if (mem == NULL) {
        return 0u;
    }
    VulkanShimTexture *st = (VulkanShimTexture*) calloc(1u, sizeof(VulkanShimTexture));
    if (st == NULL) {
        free(mem);
        return 0u;
    }
    (*st).pixels = mem;
    (*st).width = width;
    (*st).height = height;
    (*st).pixelFormat = pixelFormat;
    (*st).bpp = bpp;
    return (u64) (uintptr_t) st;
}

fn vulkan_texture_free(u64 texHandle)
{
    if (texHandle == 0u) {
        return;
    }
    VulkanShimTexture *st = (VulkanShimTexture*) (uintptr_t) texHandle;
    if ((*st).pixels != NULL) {
        free((*st).pixels);
        (*st).pixels = NULL;
    }
    free(st);
}

bool vulkan_texture_upload(u64 texHandle, VexSlice_u8 pixels, bytes rowStrideBytes)
{
    if (texHandle == 0u || pixels.ptr == NULL || rowStrideBytes == 0u) {
        return false;
    }
    VulkanShimTexture *st = (VulkanShimTexture*) (uintptr_t) texHandle;
    bytes tightRow = (bytes) (*st).width * (*st).bpp;
    if (rowStrideBytes < tightRow || pixels.len < rowStrideBytes * (bytes) (*st).height) {
        return false;
    }
    for (u32 y = 0u; y < (*st).height; y = y + 1u) {
        memcpy((*st).pixels + (bytes) y * tightRow, pixels.ptr + (bytes) y * rowStrideBytes, tightRow);
    }
    return true;
}

bool vulkan_texture_readback(u64 texHandle, VexSlice_u8 outPixels, bytes rowStrideBytes)
{
    if (texHandle == 0u || outPixels.ptr == NULL || rowStrideBytes == 0u) {
        return false;
    }
    VulkanShimTexture *st = (VulkanShimTexture*) (uintptr_t) texHandle;
    bytes tightRow = (bytes) (*st).width * (*st).bpp;
    if (rowStrideBytes < tightRow || outPixels.len < rowStrideBytes * (bytes) (*st).height) {
        return false;
    }
    for (u32 y = 0u; y < (*st).height; y = y + 1u) {
        memcpy(outPixels.ptr + (bytes) y * rowStrideBytes, (*st).pixels + (bytes) y * tightRow, tightRow);
    }
    return true;
}

bool vulkan_texture_clear(u64 devHandle, u64 texHandle, u32 rgba)
{
    if (devHandle == 0u || texHandle == 0u) {
        return false;
    }
    VulkanShimTexture *st = (VulkanShimTexture*) (uintptr_t) texHandle;
    if ((*st).bpp != 4u) {
        return false;
    }
    u8 r = (u8) ((rgba >> 24) & 0xFFu);
    u8 g = (u8) ((rgba >> 16) & 0xFFu);
    u8 b = (u8) ((rgba >> 8) & 0xFFu);
    u8 a = (u8) (rgba & 0xFFu);
    bytes count = (bytes) (*st).width * (bytes) (*st).height;
    for (bytes i = 0u; i < count; i = i + 1u) {
        bytes o = i * 4u;
        (*st).pixels[o] = r;
        (*st).pixels[o + 1u] = g;
        (*st).pixels[o + 2u] = b;
        (*st).pixels[o + 3u] = a;
    }
    return true;
}

u64 vulkan_compute_pipeline_create(u64 devHandle, string spvPath, string entryName)
{
    (void) devHandle;
    (void) spvPath;
    (void) entryName;
    return 0u;
}

fn vulkan_compute_pipeline_destroy(u64 pipeHandle)
{
    (void) pipeHandle;
}

bool vulkan_compute_dispatch_1d(u64 devHandle, u64 pipeHandle, u64 buf0, u64 buf1, u64 buf2, u32 threads)
{
    (void) devHandle;
    (void) pipeHandle;
    (void) buf0;
    (void) buf1;
    (void) buf2;
    (void) threads;
    return false;
}
