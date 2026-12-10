#ifndef CORE_SHIM_METAL_H
#define CORE_SHIM_METAL_H

#include "vex_runtime.h"

/**
 * Returns true when an Apple Metal GPU device is available on this host.
 *
 * @return true if Metal is supported and a default device exists
 */
bool metal_is_available(void);

/**
 * Creates a Metal GPU device and command queue handle.
 *
 * @return opaque non-zero device handle, or 0 on failure
 */
u64 metal_device_create(void);

/**
 * Destroys a Metal device handle and releases its command queue. Idempotent for 0.
 *
 * @param devHandle handle returned by metal_device_create
 */
fn metal_device_destroy(u64 devHandle);

/**
 * Returns the hardware name of a Metal device as a static/owned C string.
 *
 * @param devHandle handle returned by metal_device_create
 * @return device name string, or "none" if invalid
 */
string metal_device_name(u64 devHandle);

/**
 * Returns the maximum single buffer allocation size in bytes supported by the device.
 *
 * @param devHandle handle returned by metal_device_create
 * @return max buffer size in bytes, or 0 if invalid
 */
u64 metal_device_max_buffer_bytes(u64 devHandle);

/**
 * Returns true if the Metal device uses unified CPU/GPU memory (Apple Silicon UMA).
 *
 * @param devHandle handle returned by metal_device_create
 * @return true when unified memory is active
 */
bool metal_device_has_unified_memory(u64 devHandle);

/**
 * Waits for all submitted Metal command buffers on the device queue to complete.
 *
 * @param devHandle handle returned by metal_device_create
 * @return true on success
 */
bool metal_device_wait_idle(u64 devHandle);

/**
 * Allocates a shared-memory Metal GPU buffer of sizeBytes bytes.
 *
 * @param devHandle device handle
 * @param sizeBytes byte capacity (> 0)
 * @return opaque non-zero buffer handle, or 0 on failure
 */
u64 metal_buffer_alloc(u64 devHandle, bytes sizeBytes);

/**
 * Releases a Metal GPU buffer handle. Idempotent for 0.
 *
 * @param bufHandle buffer handle returned by metal_buffer_alloc
 */
fn metal_buffer_free(u64 bufHandle);

/**
 * Returns the byte size of a Metal GPU buffer handle.
 *
 * @param bufHandle buffer handle
 * @return byte size, or 0 if invalid
 */
bytes metal_buffer_size(u64 bufHandle);

/**
 * Copies len bytes from src[srcOffset..srcOffset+len) into bufHandle at dstOffset.
 *
 * @param bufHandle destination GPU buffer handle
 * @param dstOffset byte offset inside GPU buffer
 * @param src       source CPU byte slice
 * @param srcOffset starting offset in src
 * @param len       number of bytes to copy
 * @return true on success
 */
bool metal_buffer_write(u64 bufHandle, bytes dstOffset, VexSlice_u8 src, bytes srcOffset, bytes len);

/**
 * Copies len bytes from bufHandle at srcOffset into dst[dstOffset..dstOffset+len).
 *
 * @param bufHandle source GPU buffer handle
 * @param srcOffset byte offset inside GPU buffer
 * @param dst       destination CPU byte slice
 * @param dstOffset starting offset in dst
 * @param len       number of bytes to copy
 * @return true on success
 */
bool metal_buffer_read(u64 bufHandle, bytes srcOffset, VexSlice_u8 dst, bytes dstOffset, bytes len);

/**
 * Allocates a 2D Metal texture backing with the requested dimensions and pixel format ordinal.
 *
 * @param devHandle   device handle
 * @param width       texture width in pixels (> 0)
 * @param height      texture height in pixels (> 0)
 * @param pixelFormat PixelFormat ordinal (0 = RGBA8_UNORM, 1 = RGBA8_SRGB, etc.)
 * @return opaque non-zero texture handle, or 0 on failure
 */
u64 metal_texture_alloc(u64 devHandle, u32 width, u32 height, u32 pixelFormat);

/**
 * Releases a Metal texture handle. Idempotent for 0.
 *
 * @param texHandle texture handle
 */
fn metal_texture_free(u64 texHandle);

/**
 * Uploads tightly or strided CPU pixel bytes into a 2D Metal texture.
 *
 * @param texHandle      destination texture handle
 * @param pixels         source CPU pixel slice
 * @param rowStrideBytes bytes per row in pixels
 * @return true on success
 */
bool metal_texture_upload(u64 texHandle, VexSlice_u8 pixels, bytes rowStrideBytes);

/**
 * Reads back CPU pixel bytes from a 2D Metal texture.
 *
 * @param texHandle      source texture handle
 * @param outPixels      destination CPU pixel slice
 * @param rowStrideBytes bytes per row in outPixels
 * @return true on success
 */
bool metal_texture_readback(u64 texHandle, VexSlice_u8 outPixels, bytes rowStrideBytes);

/**
 * Clears a 2D Metal texture on the GPU to a packed 0xRRGGBBAA color.
 *
 * @param devHandle device handle
 * @param texHandle target texture handle
 * @param rgba      packed 0xRRGGBBAA color
 * @return true on success
 */
bool metal_texture_clear(u64 devHandle, u64 texHandle, u32 rgba);

/**
 * Compiles a Metal Shading Language (MSL) compute kernel from source text.
 *
 * @param devHandle device handle
 * @param mslSource NUL-terminated MSL source code
 * @param entryName kernel function entry name
 * @return opaque non-zero pipeline handle, or 0 on compile failure
 */
u64 metal_compute_pipeline_create(u64 devHandle, string mslSource, string entryName);

/**
 * Releases a Metal compute pipeline handle. Idempotent for 0.
 *
 * @param pipeHandle pipeline handle
 */
fn metal_compute_pipeline_destroy(u64 pipeHandle);

/**
 * Dispatches a 1D compute kernel binding up to 3 optional Metal buffers and waits for completion.
 *
 * @param devHandle  device handle
 * @param pipeHandle compute pipeline handle
 * @param buf0       buffer bound at index 0 (0 to skip)
 * @param buf1       buffer bound at index 1 (0 to skip)
 * @param buf2       buffer bound at index 2 (0 to skip)
 * @param threads    number of 1D threads to dispatch (> 0)
 * @return true on success
 */
bool metal_compute_dispatch_1d(u64 devHandle, u64 pipeHandle, u64 buf0, u64 buf1, u64 buf2, u32 threads);

/**
 * Allocates a GPU-resident buffer (or CPU fallback if Metal is unavailable) and uploads initData.
 *
 * @param outDevice receives the owning GPU device handle (0 if CPU fallback)
 * @param initData  optional source bytes to upload immediately
 * @param byteLen   number of bytes to allocate
 * @return opaque non-zero buffer handle, or 0 on failure/zero-length
 */
u64 vex_virtual_alloc(u64 *outDevice, const void *initData, bytes byteLen);

/**
 * Uploads byteLen bytes from CPU srcData into a virtual<T> GPU buffer at byteOffset.
 *
 * @param device     owning GPU device handle (0 if CPU fallback)
 * @param gpuBuf     buffer handle returned by vex_virtual_alloc
 * @param byteOffset destination byte offset inside gpuBuf
 * @param srcData    source CPU memory pointer
 * @param byteLen    number of bytes to upload
 * @return true on success
 */
bool vex_virtual_upload(u64 device, u64 gpuBuf, bytes byteOffset, const void *srcData, bytes byteLen);

/**
 * Reads back byteLen bytes from a virtual<T> GPU buffer at byteOffset into CPU dstData.
 *
 * @param device     owning GPU device handle (0 if CPU fallback)
 * @param gpuBuf     buffer handle returned by vex_virtual_alloc
 * @param byteOffset source byte offset inside gpuBuf
 * @param dstData    destination CPU memory pointer
 * @param byteLen    number of bytes to read back
 * @return true on success
 */
bool vex_virtual_readback(u64 device, u64 gpuBuf, bytes byteOffset, void *dstData, bytes byteLen);

/**
 * Releases a virtual<T> GPU buffer (or CPU fallback buffer). Idempotent for 0.
 *
 * @param device owning GPU device handle (0 if CPU fallback)
 * @param gpuBuf buffer handle returned by vex_virtual_alloc
 */
fn vex_virtual_free(u64 device, u64 gpuBuf);

#endif
