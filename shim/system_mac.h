#ifndef VEX_CORE_SHIM_SYSTEM_MAC_H
#define VEX_CORE_SHIM_SYSTEM_MAC_H

#include "vex_runtime.h"

bool vex_sys_proc_is_running(string procName);
bool vex_sys_driver_loaded(string dirPath, string prefix);
bool vex_sys_browser_open(string url);
bool vex_sys_path_executable(string path);
bool vex_sys_path_exists(string path);
string vex_sys_getenv(string name);
bytes vex_sys_env_count(void);
string vex_sys_env_at(bytes index);

fn vex_sys_disc_bootstrap(void);
fn vex_sys_disc_refresh(void);
bool vex_sys_disc_is_bootstrapped(void);

string vex_sys_disc_hw_os(void);
string vex_sys_disc_hw_arch(void);
string vex_sys_disc_hw_model(void);
string vex_sys_disc_hw_cpu_brand(void);
i32 vex_sys_disc_hw_cpu_cores(void);
i32 vex_sys_disc_hw_cpu_threads(void);
u64 vex_sys_disc_hw_ram_total(void);
u64 vex_sys_disc_hw_ram_available(void);
u64 vex_sys_disc_hw_storage_total(void);
u64 vex_sys_disc_hw_storage_available(void);
bool vex_sys_disc_hw_has_battery(void);
f32 vex_sys_disc_hw_battery_level(void);
string vex_sys_disc_hw_battery_status(void);

string vex_sys_disc_gpu_name(void);
i32 vex_sys_disc_gpu_vendor_id(void);
i32 vex_sys_disc_gpu_device_id(void);
string vex_sys_disc_gpu_api(void);
bool vex_sys_disc_gpu_unified_memory(void);
bool vex_sys_disc_gpu_compute_shaders(void);
bool vex_sys_disc_gpu_mesh_shaders(void);
bool vex_sys_disc_gpu_ray_tracing(void);
i32 vex_sys_disc_gpu_max_texture_size(void);
u64 vex_sys_disc_gpu_vram_total(void);
u64 vex_sys_disc_gpu_vram_available(void);

i32 vex_sys_disc_display_count(void);
i32 vex_sys_disc_display_primary_index(void);
u32 vex_sys_disc_display_id(i32 index);
string vex_sys_disc_display_name(i32 index);
i32 vex_sys_disc_display_current_width(i32 index);
i32 vex_sys_disc_display_current_height(i32 index);
i32 vex_sys_disc_display_point_width(i32 index);
i32 vex_sys_disc_display_point_height(i32 index);
i32 vex_sys_disc_display_native_width(i32 index);
i32 vex_sys_disc_display_native_height(i32 index);
i32 vex_sys_disc_display_refresh_rate(i32 index);
bool vex_sys_disc_display_hdr(i32 index);
f32 vex_sys_disc_display_dpi(i32 index);

u64 vex_sys_image_open(VexSlice_utf8 fileData);
u64 vex_sys_image_open_raw(u64 fileDataAddr, bytes fileSize);
u64 vex_sys_image_pixels(u64 handle);
bytes vex_sys_image_width(u64 handle);
bytes vex_sys_image_height(u64 handle);
fn vex_sys_image_close(u64 handle);

#endif
