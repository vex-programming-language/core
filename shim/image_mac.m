#include "system_mac.h"

#include <stdint.h>
#include <stdlib.h>

#pragma push_macro("readonly")
#pragma push_macro("atomic")
#undef readonly
#undef atomic
#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>
#import <ImageIO/ImageIO.h>
#pragma pop_macro("atomic")
#pragma pop_macro("readonly")

typedef struct VexImageMacHandle {
    void *pixels;
    bytes width;
    bytes height;
} VexImageMacHandle;

u64 vex_sys_image_open_raw(u64 fileDataAddr, bytes fileSize)
{
    const void *fileData = (const void *) (uintptr_t) fileDataAddr;
    if (fileData == NULL || fileSize == 0u) {
        return 0u;
    }

    CGDataProviderRef provider = CGDataProviderCreateWithData(NULL, fileData, fileSize, NULL);
    if (provider == NULL) {
        return 0u;
    }

    CGImageSourceRef source = CGImageSourceCreateWithDataProvider(provider, NULL);
    CGDataProviderRelease(provider);
    if (source == NULL) {
        return 0u;
    }

    CGImageRef image = CGImageSourceCreateImageAtIndex(source, 0, NULL);
    CFRelease(source);
    if (image == NULL) {
        return 0u;
    }

    bytes width = (bytes) CGImageGetWidth(image);
    bytes height = (bytes) CGImageGetHeight(image);
    bytes bytesPerPixel = 4u;
    bytes bytesPerRow = bytesPerPixel * width;
    if (width == 0u || height == 0u || bytesPerRow > SIZE_MAX / height) {
        CGImageRelease(image);
        return 0u;
    }

    void *rgbaData = malloc(height * bytesPerRow);
    if (rgbaData != NULL) {
        CGColorSpaceRef colorSpace = CGColorSpaceCreateDeviceRGB();
        CGContextRef context = CGBitmapContextCreate(
            rgbaData,
            width,
            height,
            8u,
            bytesPerRow,
            colorSpace,
            (uint32_t) kCGImageAlphaPremultipliedLast | (uint32_t) kCGBitmapByteOrder32Big
        );
        if (context != NULL) {
            CGContextDrawImage(context, CGRectMake(0.0, 0.0, (CGFloat) width, (CGFloat) height), image);
            CGContextRelease(context);
        } else {
            free(rgbaData);
            rgbaData = NULL;
        }
        CGColorSpaceRelease(colorSpace);
    }

    CGImageRelease(image);
    if (rgbaData == NULL) {
        return 0u;
    }

    VexImageMacHandle *handle = (VexImageMacHandle *) malloc(sizeof(VexImageMacHandle));
    if (handle == NULL) {
        free(rgbaData);
        return 0u;
    }
    (*handle).pixels = rgbaData;
    (*handle).width = width;
    (*handle).height = height;
    return (u64) (uintptr_t) handle;
}

u64 vex_sys_image_open(VexSlice_utf8 fileData)
{
    return vex_sys_image_open_raw((u64) (uintptr_t) fileData.ptr, fileData.len);
}

u64 vex_sys_image_pixels(u64 handle)
{
    if (handle == 0u) {
        return 0u;
    }
    VexImageMacHandle *h = (VexImageMacHandle *) (uintptr_t) handle;
    return (u64) (uintptr_t) (*h).pixels;
}

bytes vex_sys_image_width(u64 handle)
{
    if (handle == 0u) {
        return 0u;
    }
    VexImageMacHandle *h = (VexImageMacHandle *) (uintptr_t) handle;
    return (*h).width;
}

bytes vex_sys_image_height(u64 handle)
{
    if (handle == 0u) {
        return 0u;
    }
    VexImageMacHandle *h = (VexImageMacHandle *) (uintptr_t) handle;
    return (*h).height;
}

fn vex_sys_image_close(u64 handle)
{
    if (handle == 0u) {
        return;
    }
    VexImageMacHandle *h = (VexImageMacHandle *) (uintptr_t) handle;
    free((*h).pixels);
    (*h).pixels = NULL;
    (*h).width = 0u;
    (*h).height = 0u;
    free(h);
}
