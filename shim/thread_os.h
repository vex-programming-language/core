#ifndef CORE_SHIM_THREAD_OS_H
#define CORE_SHIM_THREAD_OS_H

#include "vex_runtime.h"

/**
 * Spawns a background POSIX thread invoking entry(arg).
 *
 * @param entry worker entry function receiving arg
 * @param arg   opaque argument forwarded to entry
 * @return opaque non-zero thread handle, or 0 on failure
 */
u64 thread_os_spawn(fn (*entry)(any), any arg);

/**
 * Waits up to timeoutNs nanoseconds for the worker thread to exit, then joins or detaches it and frees the handle.
 *
 * @param handle    thread handle returned by thread_os_spawn (0 is a no-op)
 * @param timeoutNs bounded wait duration in nanoseconds (0 uses 500ms default)
 * @return true if the thread exited cleanly and was joined, false if invalid or timed out
 */
bool thread_os_join(u64 handle, u64 timeoutNs);

/**
 * Signals the thread handle's condition variable to wake any bounded wait.
 *
 * @param handle thread handle returned by thread_os_spawn
 */
fn thread_os_wake(u64 handle);

/**
 * Sleeps the calling thread for ms milliseconds (0 yields the CPU).
 *
 * @param ms duration in milliseconds
 */
fn thread_os_sleep_ms(u32 ms);

/**
 * Returns an opaque identifier for the calling OS thread.
 *
 * @return current thread identifier
 */
u64 thread_os_current_id(void);

/**
 * Extracts the underlying pointer address of a VexAny value as a 64-bit key.
 *
 * @param obj tagged VexAny value
 * @return pointer address as u64, or 0 if null
 */
u64 thread_os_ptr_key(any obj);

#endif
