#ifndef CORE_SHIM_VULKAN_H
#define CORE_SHIM_VULKAN_H

#include "vex_runtime.h"

/**
 * Returns true when a Vulkan loader (libvulkan / MoltenVK) is dynamically loadable on this host.
 *
 * @return true if Vulkan runtime is available
 */
bool vulkan_is_available(void);

/**
 * Creates a Vulkan device handle via dynamic loader probing.
 *
 * @return opaque non-zero device handle, or 0 if Vulkan is unavailable
 */
u64 vulkan_device_create(void);

/**
 * Destroys a Vulkan device handle. Idempotent for 0.
 *
 * @param devHandle device handle returned by vulkan_device_create
 */
fn vulkan_device_destroy(u64 devHandle);

/**
 * Returns the Vulkan physical device name, or "none" if invalid.
 *
 * @param devHandle device handle
 * @return device name string
 */
string vulkan_device_name(u64 devHandle);

/**
 * Returns the maximum single buffer allocation size in bytes for the Vulkan device.
 *
 * @param devHandle device handle
 * @return max buffer bytes, or 0 if invalid
 */
u64 vulkan_device_max_buffer_bytes(u64 devHandle);

/**
 * Returns true when the Vulkan physical device exposes host-coherent unified memory.
 *
 * @param devHandle device handle
 * @return true when unified memory is active
 */
bool vulkan_device_has_unified_memory(u64 devHandle);

/**
 * Waits for all submitted Vulkan device work to complete.
 *
 * @param devHandle device handle
 * @return true on success
 */
bool vulkan_device_wait_idle(u64 devHandle);

/**
 * Allocates a Vulkan buffer handle of sizeBytes bytes.
 *
 * @param devHandle device handle
 * @param sizeBytes byte capacity (> 0)
 * @return opaque non-zero buffer handle, or 0 on failure
 */
u64 vulkan_buffer_alloc(u64 devHandle, bytes sizeBytes);

/**
 * Releases a Vulkan buffer handle. Idempotent for 0.
 *
 * @param bufHandle buffer handle
 */
fn vulkan_buffer_free(u64 bufHandle);

/**
 * Returns the byte capacity of a Vulkan buffer handle.
 *
 * @param bufHandle buffer handle
 * @return byte size, or 0 if invalid
 */
bytes vulkan_buffer_size(u64 bufHandle);

/**
 * Copies len bytes from src[srcOffset..srcOffset+len) into bufHandle at dstOffset.
 *
 * @param bufHandle destination buffer handle
 * @param dstOffset byte offset inside buffer
 * @param src       source CPU byte slice
 * @param srcOffset starting offset in src
 * @param len       number of bytes to copy
 * @return true on success
 */
bool vulkan_buffer_write(u64 bufHandle, bytes dstOffset, VexSlice_u8 src, bytes srcOffset, bytes len);

/**
 * Copies len bytes from bufHandle at srcOffset into dst[dstOffset..dstOffset+len).
 *
 * @param bufHandle source buffer handle
 * @param srcOffset byte offset inside buffer
 * @param dst       destination CPU byte slice
 * @param dstOffset starting offset in dst
 * @param len       number of bytes to copy
 * @return true on success
 */
bool vulkan_buffer_read(u64 bufHandle, bytes srcOffset, VexSlice_u8 dst, bytes dstOffset, bytes len);

/**
 * Allocates a 2D Vulkan image backing handle.
 *
 * @param devHandle   device handle
 * @param width       image width in pixels (> 0)
 * @param height      image height in pixels (> 0)
 * @param pixelFormat PixelFormat ordinal
 * @return opaque non-zero texture handle, or 0 on failure
 */
u64 vulkan_texture_alloc(u64 devHandle, u32 width, u32 height, u32 pixelFormat);

/**
 * Releases a Vulkan texture handle. Idempotent for 0.
 *
 * @param texHandle texture handle
 */
fn vulkan_texture_free(u64 texHandle);

/**
 * Uploads CPU pixel bytes into a Vulkan texture handle.
 *
 * @param texHandle      destination texture handle
 * @param pixels         source pixel slice
 * @param rowStrideBytes bytes per row
 * @return true on success
 */
bool vulkan_texture_upload(u64 texHandle, VexSlice_u8 pixels, bytes rowStrideBytes);

/**
 * Reads back CPU pixel bytes from a Vulkan texture handle.
 *
 * @param texHandle      source texture handle
 * @param outPixels      destination pixel slice
 * @param rowStrideBytes bytes per row
 * @return true on success
 */
bool vulkan_texture_readback(u64 texHandle, VexSlice_u8 outPixels, bytes rowStrideBytes);

/**
 * Clears a Vulkan texture handle to a packed 0xRRGGBBAA color.
 *
 * @param devHandle device handle
 * @param texHandle target texture handle
 * @param rgba      packed 0xRRGGBBAA color
 * @return true on success
 */
bool vulkan_texture_clear(u64 devHandle, u64 texHandle, u32 rgba);

/**
 * Creates a Vulkan compute pipeline from a SPIR-V shader path and entry name.
 *
 * @param devHandle device handle
 * @param spvPath   path to SPIR-V binary
 * @param entryName compute entry point name
 * @return opaque non-zero pipeline handle, or 0 on failure
 */
u64 vulkan_compute_pipeline_create(u64 devHandle, string spvPath, string entryName);

/**
 * Releases a Vulkan compute pipeline handle. Idempotent for 0.
 *
 * @param pipeHandle pipeline handle
 */
fn vulkan_compute_pipeline_destroy(u64 pipeHandle);

/**
 * Dispatches a 1D Vulkan compute shader binding up to 3 optional buffers.
 *
 * @param devHandle  device handle
 * @param pipeHandle pipeline handle
 * @param buf0       buffer at binding 0 (0 to skip)
 * @param buf1       buffer at binding 1 (0 to skip)
 * @param buf2       buffer at binding 2 (0 to skip)
 * @param threads    1D thread count (> 0)
 * @return true on success
 */
bool vulkan_compute_dispatch_1d(u64 devHandle, u64 pipeHandle, u64 buf0, u64 buf1, u64 buf2, u32 threads);

#endif
