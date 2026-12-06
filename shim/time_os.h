#ifndef CORE_SHIM_TIME_OS_H
#define CORE_SHIM_TIME_OS_H

#include "vex_runtime.h"

/**
 * Returns raw monotonic nanoseconds from CLOCK_MONOTONIC_RAW.
 *
 * @return monotonic clock reading in nanoseconds
 */
u64 vex_time_mono_nanos(void);

/**
 * Returns current Unix wall-clock milliseconds from CLOCK_REALTIME.
 *
 * @return Unix epoch milliseconds
 */
u64 vex_time_wall_millis(void);

/**
 * Captures the process-wide monotonic engine epoch atomically. Idempotent.
 */
fn vex_time_epoch_init(void);

/**
 * Returns the captured monotonic engine start epoch in nanoseconds.
 *
 * @return start epoch in nanoseconds, or 0 before vex_time_epoch_init
 */
u64 vex_time_epoch_start_nanos(void);

/**
 * Returns monotonic nanoseconds elapsed since vex_time_epoch_init.
 *
 * @return elapsed nanoseconds, or 0 before vex_time_epoch_init
 */
u64 vex_time_epoch_elapsed_nanos(void);

/**
 * Yields the calling thread to the OS scheduler.
 */
fn vex_time_yield(void);

/**
 * Allocates and initializes an OS synchronization and worker handle.
 *
 * @return opaque non-zero handle, or 0 on allocation or init failure
 */
u64 vex_time_signal_create(void);

/**
 * Destroys an OS synchronization handle and frees its resources.
 *
 * @param handle handle returned by vex_time_signal_create (0 is a no-op)
 */
fn vex_time_signal_destroy(u64 handle);

/**
 * Locks the handle's internal mutex.
 *
 * @param handle OS signal handle
 */
fn vex_time_signal_lock(u64 handle);

/**
 * Unlocks the handle's internal mutex.
 *
 * @param handle OS signal handle
 */
fn vex_time_signal_unlock(u64 handle);

/**
 * Parks the calling thread on the handle's condition variable (mutex must be held).
 *
 * @param handle OS signal handle
 */
fn vex_time_signal_wait(u64 handle);

/**
 * Waits on the handle's condition variable up to deltaNs nanoseconds (mutex must be held).
 *
 * @param handle  OS signal handle
 * @param deltaNs relative timeout in nanoseconds
 */
fn vex_time_signal_timedwait_ns(u64 handle, u64 deltaNs);

/**
 * Signals one waiting thread on the handle's condition variable.
 *
 * @param handle OS signal handle
 */
fn vex_time_signal_wake(u64 handle);

/**
 * Broadcasts to all waiting threads on the handle's condition variable.
 *
 * @param handle OS signal handle
 */
fn vex_time_signal_broadcast(u64 handle);

/**
 * Spawns a background worker thread invoking entry(arg).
 *
 * @param handle OS signal handle
 * @param entry  worker entry function receiving arg
 * @param arg    opaque argument forwarded to entry
 * @return true if the worker thread was started
 */
bool vex_time_worker_start(u64 handle, fn (*entry)(any), any arg);

/**
 * Waits up to timeoutNs nanoseconds for the worker thread to exit, then joins or detaches it.
 *
 * @param handle    OS signal handle
 * @param timeoutNs bounded wait duration in nanoseconds
 */
fn vex_time_worker_stop(u64 handle, u64 timeoutNs);

#endif
