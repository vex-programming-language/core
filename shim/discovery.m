#include "system_mac.h"

#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#if defined(__APPLE__)
#include <sys/sysctl.h>
#pragma push_macro("readonly")
#pragma push_macro("atomic")
#undef readonly
#undef atomic
#import <CoreGraphics/CoreGraphics.h>
#import <Metal/Metal.h>
#import <AppKit/AppKit.h>
#import <IOKit/ps/IOPowerSources.h>
#import <IOKit/ps/IOPSKeys.h>
#import <objc/message.h>
#pragma pop_macro("atomic")
#pragma pop_macro("readonly")
#endif

enum { kVexMaxDiscDisplays = 16 };

typedef struct VexDiscDisplay {
    u32 id;
    utf8 name[128];
    i32 currentWidth;
    i32 currentHeight;
    i32 pointWidth;
    i32 pointHeight;
    i32 nativeWidth;
    i32 nativeHeight;
    i32 refreshRate;
    bool hdrSupported;
    f32 dpi;
} VexDiscDisplay;

static atomic_bool s_discBootstrapped = false;

static utf8 s_hwOs[64] = "unknown";
static utf8 s_hwArch[64] = "unknown";
static utf8 s_hwModel[128] = "";
static utf8 s_hwCpuBrand[128] = "";
static i32 s_hwCpuCores = 0;
static i32 s_hwCpuThreads = 0;
static u64 s_hwRamTotal = 0;
static u64 s_hwRamAvailable = 0;
static u64 s_hwStorageTotal = 0;
static u64 s_hwStorageAvailable = 0;
static bool s_hwHasBattery = false;
static f32 s_hwBatteryLevel = -1.0f;
static utf8 s_hwBatteryStatus[32] = "None";

static utf8 s_gpuName[128] = "none";
static i32 s_gpuVendorId = 0;
static i32 s_gpuDeviceId = 0;
static utf8 s_gpuApi[32] = "none";
static bool s_gpuUnifiedMemory = false;
static bool s_gpuComputeShaders = false;
static bool s_gpuMeshShaders = false;
static bool s_gpuRayTracing = false;
static i32 s_gpuMaxTextureSize = 0;
static u64 s_gpuVramTotal = 0;
static u64 s_gpuVramAvailable = 0;

static VexDiscDisplay s_displays[kVexMaxDiscDisplays];
static i32 s_displayCount = 0;
static i32 s_displayPrimaryIndex = 0;

static fn vex_sys_copy_str(utf8 *dst, bytes cap, const char *src)
{
    if (dst == NULL || cap == 0u) {
        return;
    }
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    strncpy(dst, src, cap - 1u);
    dst[cap - 1u] = '\0';
}

bool vex_sys_disc_is_bootstrapped(void)
{
    return atomic_load_explicit(&s_discBootstrapped, memory_order_acquire);
}

fn vex_sys_disc_refresh(void)
{
    atomic_store_explicit(&s_discBootstrapped, false, memory_order_release);
    vex_sys_disc_bootstrap();
}

fn vex_sys_disc_bootstrap(void)
{
    bool expected = false;
    if (!atomic_compare_exchange_strong(&s_discBootstrapped, &expected, true)) {
        return;
    }

#if defined(__APPLE__)
    vex_sys_copy_str(s_hwOs, sizeof(s_hwOs), "macOS");
#if defined(__x86_64__)
    vex_sys_copy_str(s_hwArch, sizeof(s_hwArch), "x86_64");
#else
    vex_sys_copy_str(s_hwArch, sizeof(s_hwArch), "arm64");
#endif
    @autoreleasepool {
        u64 memsize = 0;
        bytes len = sizeof(memsize);
        if (sysctlbyname("hw.memsize", &memsize, &len, NULL, 0) == 0) {
            s_hwRamTotal = memsize;
            s_hwRamAvailable = memsize;
        }

        i32 cpuThreads = 0;
        len = sizeof(cpuThreads);
        if (sysctlbyname("hw.logicalcpu", &cpuThreads, &len, NULL, 0) == 0) {
            s_hwCpuThreads = cpuThreads;
        }

        i32 cpuCores = 0;
        len = sizeof(cpuCores);
        if (sysctlbyname("hw.physicalcpu", &cpuCores, &len, NULL, 0) == 0) {
            s_hwCpuCores = cpuCores;
        }

        utf8 model[128] = {0};
        len = sizeof(model) - 1u;
        if (sysctlbyname("hw.model", model, &len, NULL, 0) == 0) {
            vex_sys_copy_str(s_hwModel, sizeof(s_hwModel), model);
        }

        utf8 brand[128] = {0};
        len = sizeof(brand) - 1u;
        if (sysctlbyname("machdep.cpu.brand_string", brand, &len, NULL, 0) == 0) {
            vex_sys_copy_str(s_hwCpuBrand, sizeof(s_hwCpuBrand), brand);
        } else if (model[0] != '\0') {
            vex_sys_copy_str(s_hwCpuBrand, sizeof(s_hwCpuBrand), model);
        }

        CFTypeRef psInfo = IOPSCopyPowerSourcesInfo();
        if (psInfo != NULL) {
            CFArrayRef psList = IOPSCopyPowerSourcesList(psInfo);
            if (psList != NULL && CFArrayGetCount(psList) > 0) {
                s_hwHasBattery = true;
                CFDictionaryRef desc = IOPSGetPowerSourceDescription(psInfo, CFArrayGetValueAtIndex(psList, 0));
                if (desc != NULL) {
                    NSNumber *curCap = (__bridge NSNumber *) CFDictionaryGetValue(desc, CFSTR(kIOPSCurrentCapacityKey));
                    NSNumber *maxCap = (__bridge NSNumber *) CFDictionaryGetValue(desc, CFSTR(kIOPSMaxCapacityKey));
                    NSString *state = (__bridge NSString *) CFDictionaryGetValue(desc, CFSTR(kIOPSPowerSourceStateKey));
                    NSNumber *charging = (__bridge NSNumber *) CFDictionaryGetValue(desc, CFSTR(kIOPSIsChargingKey));

                    if (curCap != nil && maxCap != nil && [maxCap floatValue] > 0.0f) {
                        s_hwBatteryLevel = [curCap floatValue] / [maxCap floatValue];
                    }
                    if ([charging boolValue]) {
                        vex_sys_copy_str(s_hwBatteryStatus, sizeof(s_hwBatteryStatus), "Charging");
                    } else if ([state isEqualToString:@kIOPSACPowerValue]) {
                        vex_sys_copy_str(s_hwBatteryStatus, sizeof(s_hwBatteryStatus), "AC Connected");
                    } else {
                        vex_sys_copy_str(s_hwBatteryStatus, sizeof(s_hwBatteryStatus), "Discharging");
                    }
                }
                CFRelease(psList);
            } else {
                s_hwHasBattery = false;
                s_hwBatteryLevel = -1.0f;
                vex_sys_copy_str(s_hwBatteryStatus, sizeof(s_hwBatteryStatus), "None (Desktop / AC)");
                if (psList != NULL) {
                    CFRelease(psList);
                }
            }
            CFRelease(psInfo);
        } else {
            s_hwHasBattery = false;
            s_hwBatteryLevel = -1.0f;
            vex_sys_copy_str(s_hwBatteryStatus, sizeof(s_hwBatteryStatus), "None (Desktop / AC)");
        }

        id<MTLDevice> defaultDevice = MTLCreateSystemDefaultDevice();
        if (defaultDevice != nil) {
            vex_sys_copy_str(s_gpuName, sizeof(s_gpuName), [[defaultDevice name] UTF8String]);
            s_gpuVendorId = 0x106B;
            s_gpuUnifiedMemory = [defaultDevice hasUnifiedMemory];
            s_gpuComputeShaders = true;
            s_gpuMaxTextureSize = 16384;
            s_gpuVramTotal = (u64) [defaultDevice recommendedMaxWorkingSetSize];
            vex_sys_copy_str(s_gpuApi, sizeof(s_gpuApi), "Metal 3 / Vulkan 1.3");
            s_gpuRayTracing = false;
            if ([defaultDevice respondsToSelector:@selector(supportsRaytracing)]) {
                s_gpuRayTracing = ((BOOL (*)(id, SEL)) objc_msgSend)(defaultDevice, @selector(supportsRaytracing)) ? true : false;
            }
            s_gpuMeshShaders = false;
            if ([defaultDevice respondsToSelector:@selector(supportsFamily:)]) {
#if defined(MTLGPUFamilyMetal3)
                if ([defaultDevice supportsFamily:MTLGPUFamilyMetal3]) {
                    s_gpuMeshShaders = true;
                }
#endif
#if defined(MTLGPUFamilyApple7)
                if ([defaultDevice supportsFamily:MTLGPUFamilyApple7]) {
                    s_gpuMeshShaders = true;
                }
#endif
            }
            [defaultDevice release];
        }

        CGDirectDisplayID displayList[kVexMaxDiscDisplays];
        u32 displayCount = 0;
        if (CGGetActiveDisplayList(kVexMaxDiscDisplays, displayList, &displayCount) == kCGErrorSuccess && displayCount > 0u) {
            CGDirectDisplayID mainDisplayId = CGMainDisplayID();
            s_displayCount = (i32) displayCount;
            s_displayPrimaryIndex = 0;

            for (u32 i = 0u; i < displayCount; i++) {
                CGDirectDisplayID dId = displayList[i];
                VexDiscDisplay *d = &s_displays[i];
                memset(d, 0, sizeof(VexDiscDisplay));
                (*d).id = (u32) dId;

                CGDisplayModeRef mode = CGDisplayCopyDisplayMode(dId);
                i32 curPixelW = 0;
                i32 curPixelH = 0;
                i32 curPointW = 0;
                i32 curPointH = 0;
                i32 refreshHz = 60;

                if (mode != NULL) {
                    curPixelW = (i32) CGDisplayModeGetPixelWidth(mode);
                    curPixelH = (i32) CGDisplayModeGetPixelHeight(mode);
                    curPointW = (i32) CGDisplayModeGetWidth(mode);
                    curPointH = (i32) CGDisplayModeGetHeight(mode);
                    f64 hz = CGDisplayModeGetRefreshRate(mode);
                    if (hz > 0.0) {
                        refreshHz = (i32) hz;
                    }
                    CGDisplayModeRelease(mode);
                }

                (*d).currentWidth = curPixelW;
                (*d).currentHeight = curPixelH;
                (*d).pointWidth = curPointW;
                (*d).pointHeight = curPointH;
                (*d).refreshRate = refreshHz;
                (*d).dpi = (curPointW > 0 && curPixelW > 0) ? ((f32) curPixelW / (f32) curPointW) : 1.0f;

                CFArrayRef allModes = CGDisplayCopyAllDisplayModes(dId, NULL);
                i32 nativeW = curPixelW;
                i32 nativeH = curPixelH;
                bool foundNative = false;

                if (allModes != NULL) {
                    CFIndex modeCount = CFArrayGetCount(allModes);
                    for (CFIndex mIdx = 0; mIdx < modeCount; mIdx++) {
                        CGDisplayModeRef mRef = (CGDisplayModeRef) CFArrayGetValueAtIndex(allModes, mIdx);
                        u32 flags = (u32) CGDisplayModeGetIOFlags(mRef);
                        i32 mw = (i32) CGDisplayModeGetPixelWidth(mRef);
                        i32 mh = (i32) CGDisplayModeGetPixelHeight(mRef);
                        if ((flags & 0x02000000u) != 0u) {
                            nativeW = mw;
                            nativeH = mh;
                            foundNative = true;
                            break;
                        }
                    }

                    if (!foundNative) {
                        for (CFIndex mIdx = 0; mIdx < modeCount; mIdx++) {
                            CGDisplayModeRef mRef = (CGDisplayModeRef) CFArrayGetValueAtIndex(allModes, mIdx);
                            u32 flags = (u32) CGDisplayModeGetIOFlags(mRef);
                            i32 mw = (i32) CGDisplayModeGetPixelWidth(mRef);
                            i32 mh = (i32) CGDisplayModeGetPixelHeight(mRef);
                            if ((flags & 0x00000001u) != 0u || (mw * mh > nativeW * nativeH)) {
                                nativeW = mw;
                                nativeH = mh;
                            }
                        }
                    }
                    CFRelease(allModes);
                }

                (*d).nativeWidth = nativeW;
                (*d).nativeHeight = nativeH;

                if (CGDisplayIsBuiltin(dId)) {
                    snprintf((*d).name, sizeof((*d).name), "Built-in Retina Display");
                } else {
                    snprintf((*d).name, sizeof((*d).name), "External Display %u", (u32) dId);
                }

                bool hdr = false;
                for (NSScreen *screen in [NSScreen screens]) {
                    NSDictionary *deviceDesc = [screen deviceDescription];
                    NSNumber *screenNumber = [deviceDesc objectForKey:@"NSScreenNumber"];
                    if (screenNumber != nil && [screenNumber unsignedIntValue] == dId) {
                        if ([screen maximumExtendedDynamicRangeColorComponentValue] > 1.0) {
                            hdr = true;
                        }
                        break;
                    }
                }
                (*d).hdrSupported = hdr;

                if (dId == mainDisplayId) {
                    s_displayPrimaryIndex = (i32) i;
                }
            }
        }
    }
#else
    s_hwCpuCores = 4;
    s_hwCpuThreads = 8;
    s_hwRamTotal = 8ULL * 1024ULL * 1024ULL * 1024ULL;
    s_displayCount = 1;
    s_displayPrimaryIndex = 0;
    memset(&s_displays[0], 0, sizeof(VexDiscDisplay));
    s_displays[0].currentWidth = 1920;
    s_displays[0].currentHeight = 1080;
    s_displays[0].pointWidth = 1920;
    s_displays[0].pointHeight = 1080;
    s_displays[0].nativeWidth = 1920;
    s_displays[0].nativeHeight = 1080;
    s_displays[0].refreshRate = 60;
    s_displays[0].dpi = 1.0f;
    vex_sys_copy_str(s_displays[0].name, sizeof(s_displays[0].name), "Default Display");
#endif
}

string vex_sys_disc_hw_os(void) { return vex_str_from_cstr(s_hwOs); }
string vex_sys_disc_hw_arch(void) { return vex_str_from_cstr(s_hwArch); }
string vex_sys_disc_hw_model(void) { return vex_str_from_cstr(s_hwModel); }
string vex_sys_disc_hw_cpu_brand(void) { return vex_str_from_cstr(s_hwCpuBrand); }
i32 vex_sys_disc_hw_cpu_cores(void) { return s_hwCpuCores; }
i32 vex_sys_disc_hw_cpu_threads(void) { return s_hwCpuThreads; }
u64 vex_sys_disc_hw_ram_total(void) { return s_hwRamTotal; }
u64 vex_sys_disc_hw_ram_available(void) { return s_hwRamAvailable; }
u64 vex_sys_disc_hw_storage_total(void) { return s_hwStorageTotal; }
u64 vex_sys_disc_hw_storage_available(void) { return s_hwStorageAvailable; }
bool vex_sys_disc_hw_has_battery(void) { return s_hwHasBattery; }
f32 vex_sys_disc_hw_battery_level(void) { return s_hwBatteryLevel; }
string vex_sys_disc_hw_battery_status(void) { return vex_str_from_cstr(s_hwBatteryStatus); }

string vex_sys_disc_gpu_name(void) { return vex_str_from_cstr(s_gpuName); }
i32 vex_sys_disc_gpu_vendor_id(void) { return s_gpuVendorId; }
i32 vex_sys_disc_gpu_device_id(void) { return s_gpuDeviceId; }
string vex_sys_disc_gpu_api(void) { return vex_str_from_cstr(s_gpuApi); }
bool vex_sys_disc_gpu_unified_memory(void) { return s_gpuUnifiedMemory; }
bool vex_sys_disc_gpu_compute_shaders(void) { return s_gpuComputeShaders; }
bool vex_sys_disc_gpu_mesh_shaders(void) { return s_gpuMeshShaders; }
bool vex_sys_disc_gpu_ray_tracing(void) { return s_gpuRayTracing; }
i32 vex_sys_disc_gpu_max_texture_size(void) { return s_gpuMaxTextureSize; }
u64 vex_sys_disc_gpu_vram_total(void) { return s_gpuVramTotal; }
u64 vex_sys_disc_gpu_vram_available(void) { return s_gpuVramAvailable; }

i32 vex_sys_disc_display_count(void) { return s_displayCount; }
i32 vex_sys_disc_display_primary_index(void) { return s_displayPrimaryIndex; }

u32 vex_sys_disc_display_id(i32 index)
{
    return (index >= 0 && index < s_displayCount) ? s_displays[index].id : 0u;
}

string vex_sys_disc_display_name(i32 index)
{
    return (index >= 0 && index < s_displayCount) ? vex_str_from_cstr(s_displays[index].name) : VEX_STR_EMPTY;
}

i32 vex_sys_disc_display_current_width(i32 index)
{
    return (index >= 0 && index < s_displayCount) ? s_displays[index].currentWidth : 0;
}

i32 vex_sys_disc_display_current_height(i32 index)
{
    return (index >= 0 && index < s_displayCount) ? s_displays[index].currentHeight : 0;
}

i32 vex_sys_disc_display_point_width(i32 index)
{
    return (index >= 0 && index < s_displayCount) ? s_displays[index].pointWidth : 0;
}

i32 vex_sys_disc_display_point_height(i32 index)
{
    return (index >= 0 && index < s_displayCount) ? s_displays[index].pointHeight : 0;
}

i32 vex_sys_disc_display_native_width(i32 index)
{
    return (index >= 0 && index < s_displayCount) ? s_displays[index].nativeWidth : 0;
}

i32 vex_sys_disc_display_native_height(i32 index)
{
    return (index >= 0 && index < s_displayCount) ? s_displays[index].nativeHeight : 0;
}

i32 vex_sys_disc_display_refresh_rate(i32 index)
{
    return (index >= 0 && index < s_displayCount) ? s_displays[index].refreshRate : 0;
}

bool vex_sys_disc_display_hdr(i32 index)
{
    return (index >= 0 && index < s_displayCount) ? s_displays[index].hdrSupported : false;
}

f32 vex_sys_disc_display_dpi(i32 index)
{
    return (index >= 0 && index < s_displayCount) ? s_displays[index].dpi : 1.0f;
}
