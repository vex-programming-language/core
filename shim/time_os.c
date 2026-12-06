#include "shim/time_os.h"

#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <time.h>

static atomic u64 g_vex_time_start_nanos = 0ULL;
static atomic u32 g_vex_time_started = 0U;

typedef struct VexTimeSignal {
    pthread_mutex_t lock;
    pthread_cond_t cond;
    pthread_t worker;
    fn (*entry)(any);
    any arg;
    atomic_bool exited;
    bool syncReady;
    bool workerLive;
} VexTimeSignal;

static VexTimeSignal *vex_time_signal_from_handle(u64 handle)
{
    if (handle == 0ULL) {
        return nullptr;
    }
    return (VexTimeSignal *) (uintptr_t) handle;
}

static fn vex_time_make_deadline(struct timespec *outTs, u64 deltaNs)
{
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    u64 totalNs = (u64) ts.tv_nsec + deltaNs;
    ts.tv_sec += (time_t) (totalNs / 1000000000ULL);
    ts.tv_nsec = (long) (totalNs % 1000000000ULL);
    *outTs = ts;
}

static void *vex_time_worker_trampoline(void *raw)
{
    VexTimeSignal *sig = (VexTimeSignal *) raw;
    if (sig == nullptr) {
        return nullptr;
    }

    fn (*entry)(any) = (*sig).entry;
    any arg = (*sig).arg;
    if (entry != nullptr) {
        entry(arg);
    }

    pthread_mutex_lock(&(*sig).lock);
    atomic_store_explicit(&(*sig).exited, true, memory_order_release);
    pthread_cond_broadcast(&(*sig).cond);
    pthread_mutex_unlock(&(*sig).lock);
    return nullptr;
}

u64 vex_time_mono_nanos(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC_RAW, &ts);
    return (u64) ts.tv_sec * 1000000000ULL + (u64) ts.tv_nsec;
}

u64 vex_time_wall_millis(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (u64) ts.tv_sec * 1000ULL + (u64) ts.tv_nsec / 1000000ULL;
}

fn vex_time_epoch_init(void)
{
    u32 state = atomic_load_explicit(&g_vex_time_started, memory_order_acquire);
    if (state == 2U) {
        return;
    }

    u32 expected = 0U;
    if (atomic_compare_exchange_strong_explicit(
            &g_vex_time_started, &expected, 1U, memory_order_acq_rel, memory_order_acquire)) {
        atomic_store_explicit(&g_vex_time_start_nanos, vex_time_mono_nanos(), memory_order_release);
        atomic_store_explicit(&g_vex_time_started, 2U, memory_order_release);
        return;
    }

    while (atomic_load_explicit(&g_vex_time_started, memory_order_acquire) != 2U) {
    }
}

u64 vex_time_epoch_start_nanos(void)
{
    if (atomic_load_explicit(&g_vex_time_started, memory_order_acquire) != 2U) {
        return 0ULL;
    }
    return atomic_load_explicit(&g_vex_time_start_nanos, memory_order_acquire);
}

u64 vex_time_epoch_elapsed_nanos(void)
{
    if (atomic_load_explicit(&g_vex_time_started, memory_order_acquire) != 2U) {
        return 0ULL;
    }
    u64 now = vex_time_mono_nanos();
    u64 start = atomic_load_explicit(&g_vex_time_start_nanos, memory_order_acquire);
    if (now <= start) {
        return 0ULL;
    }
    return now - start;
}

fn vex_time_yield(void)
{
    sched_yield();
}

u64 vex_time_signal_create(void)
{
    VexTimeSignal *sig = (VexTimeSignal *) calloc(1, sizeof(VexTimeSignal));
    if (sig == nullptr) {
        return 0ULL;
    }

    if (pthread_mutex_init(&(*sig).lock, nullptr) != 0) {
        free(sig);
        return 0ULL;
    }
    if (pthread_cond_init(&(*sig).cond, nullptr) != 0) {
        pthread_mutex_destroy(&(*sig).lock);
        free(sig);
        return 0ULL;
    }

    atomic_init(&(*sig).exited, false);
    (*sig).syncReady = true;
    (*sig).workerLive = false;
    return (u64) (uintptr_t) sig;
}

fn vex_time_signal_destroy(u64 handle)
{
    VexTimeSignal *sig = vex_time_signal_from_handle(handle);
    if (sig == nullptr) {
        return;
    }

    if ((*sig).syncReady) {
        pthread_cond_destroy(&(*sig).cond);
        pthread_mutex_destroy(&(*sig).lock);
        (*sig).syncReady = false;
    }
    free(sig);
}

fn vex_time_signal_lock(u64 handle)
{
    VexTimeSignal *sig = vex_time_signal_from_handle(handle);
    if (sig == nullptr || !(*sig).syncReady) {
        return;
    }
    pthread_mutex_lock(&(*sig).lock);
}

fn vex_time_signal_unlock(u64 handle)
{
    VexTimeSignal *sig = vex_time_signal_from_handle(handle);
    if (sig == nullptr || !(*sig).syncReady) {
        return;
    }
    pthread_mutex_unlock(&(*sig).lock);
}

fn vex_time_signal_wait(u64 handle)
{
    VexTimeSignal *sig = vex_time_signal_from_handle(handle);
    if (sig == nullptr || !(*sig).syncReady) {
        return;
    }
    pthread_cond_wait(&(*sig).cond, &(*sig).lock);
}

fn vex_time_signal_timedwait_ns(u64 handle, u64 deltaNs)
{
    VexTimeSignal *sig = vex_time_signal_from_handle(handle);
    if (sig == nullptr || !(*sig).syncReady) {
        return;
    }
    struct timespec ts;
    vex_time_make_deadline(&ts, deltaNs);
    pthread_cond_timedwait(&(*sig).cond, &(*sig).lock, &ts);
}

fn vex_time_signal_wake(u64 handle)
{
    VexTimeSignal *sig = vex_time_signal_from_handle(handle);
    if (sig == nullptr || !(*sig).syncReady) {
        return;
    }
    pthread_cond_signal(&(*sig).cond);
}

fn vex_time_signal_broadcast(u64 handle)
{
    VexTimeSignal *sig = vex_time_signal_from_handle(handle);
    if (sig == nullptr || !(*sig).syncReady) {
        return;
    }
    pthread_cond_broadcast(&(*sig).cond);
}

bool vex_time_worker_start(u64 handle, fn (*entry)(any), any arg)
{
    VexTimeSignal *sig = vex_time_signal_from_handle(handle);
    if (sig == nullptr || !(*sig).syncReady || entry == nullptr) {
        return false;
    }

    (*sig).entry = entry;
    (*sig).arg = arg;
    atomic_store_explicit(&(*sig).exited, false, memory_order_release);

    if (pthread_create(&(*sig).worker, nullptr, vex_time_worker_trampoline, sig) != 0) {
        (*sig).workerLive = false;
        return false;
    }

    (*sig).workerLive = true;
    return true;
}

fn vex_time_worker_stop(u64 handle, u64 timeoutNs)
{
    VexTimeSignal *sig = vex_time_signal_from_handle(handle);
    if (sig == nullptr || !(*sig).syncReady || !(*sig).workerLive) {
        return;
    }

    pthread_mutex_lock(&(*sig).lock);
    pthread_cond_broadcast(&(*sig).cond);

    struct timespec deadline;
    vex_time_make_deadline(&deadline, timeoutNs);
    while (!atomic_load_explicit(&(*sig).exited, memory_order_acquire)) {
        if (pthread_cond_timedwait(&(*sig).cond, &(*sig).lock, &deadline) != 0) {
            break;
        }
    }
    bool exited = atomic_load_explicit(&(*sig).exited, memory_order_acquire);
    pthread_mutex_unlock(&(*sig).lock);

    if (exited) {
        pthread_join((*sig).worker, nullptr);
    } else {
        pthread_detach((*sig).worker);
    }
    (*sig).workerLive = false;
}
