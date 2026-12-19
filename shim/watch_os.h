#ifndef VEX_WATCH_OS_H
#define VEX_WATCH_OS_H

#include "vex_runtime.h"

u64 vex_watch_create(string rootPath, u32 latencyMs, bool recursive);
bool vex_watch_start(u64 handle);
fn vex_watch_stop(u64 handle);
fn vex_watch_destroy(u64 handle);
bool vex_watch_is_running(u64 handle);
u64 vex_watch_pending_count(u64 handle);
u64 vex_watch_dropped_count(u64 handle);
bool vex_watch_poll(u64 handle);
i32 vex_watch_event_kind(u64 handle);
string vex_watch_event_path(u64 handle);
bool vex_watch_event_is_dir(u64 handle);
i64 vex_watch_event_timestamp_ms(u64 handle);
u64 vex_watch_event_inode(u64 handle);
string vex_watch_last_error(u64 handle);

#endif
