#include "shim/thread_os.h"

#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <time.h>

typedef struct VexOsThread {
    pthread_mutex_t lock;
    pthread_cond_t cond;
    pthread_t thread;
    fn (*entry)(any);
    any arg;
    atomic_bool exited;
    atomic_bool joining;
    bool syncReady;
} VexOsThread;

static VexOsThread *thread_os_from_handle(u64 handle)
{
    if (handle == 0ULL) {
        return nullptr;
    }
    return (VexOsThread *) (uintptr_t) handle;
}

static fn thread_os_make_deadline(struct timespec *outTs, u64 deltaNs)
{
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    u64 totalNs = (u64) ts.tv_nsec + deltaNs;
    ts.tv_sec += (time_t) (totalNs / 1000000000ULL);
    ts.tv_nsec = (long) (totalNs % 1000000000ULL);
    *outTs = ts;
}

static void *thread_os_trampoline(void *raw)
{
    VexOsThread *t = (VexOsThread *) raw;
    if (t == nullptr) {
        return nullptr;
    }

    fn (*entry)(any) = (*t).entry;
    any arg = (*t).arg;
    if (entry != nullptr) {
        entry(arg);
    }

    pthread_mutex_lock(&(*t).lock);
    atomic_store_explicit(&(*t).exited, true, memory_order_release);
    pthread_cond_broadcast(&(*t).cond);
    pthread_mutex_unlock(&(*t).lock);
    return nullptr;
}

u64 thread_os_spawn(fn (*entry)(any), any arg)
{
    if (entry == nullptr) {
        return 0ULL;
    }

    VexOsThread *t = (VexOsThread *) calloc(1, sizeof(VexOsThread));
    if (t == nullptr) {
        return 0ULL;
    }

    if (pthread_mutex_init(&(*t).lock, nullptr) != 0) {
        free(t);
        return 0ULL;
    }
    if (pthread_cond_init(&(*t).cond, nullptr) != 0) {
        pthread_mutex_destroy(&(*t).lock);
        free(t);
        return 0ULL;
    }

    (*t).syncReady = true;
    (*t).entry = entry;
    (*t).arg = arg;
    atomic_init(&(*t).exited, false);
    atomic_init(&(*t).joining, false);

    if (pthread_create(&(*t).thread, nullptr, thread_os_trampoline, t) != 0) {
        pthread_cond_destroy(&(*t).cond);
        pthread_mutex_destroy(&(*t).lock);
        free(t);
        return 0ULL;
    }

    return (u64) (uintptr_t) t;
}

bool thread_os_join(u64 handle, u64 timeoutNs)
{
    VexOsThread *t = thread_os_from_handle(handle);
    if (t == nullptr) {
        return false;
    }

    bool expected = false;
    if (!atomic_compare_exchange_strong_explicit(
            &(*t).joining, &expected, true, memory_order_acq_rel, memory_order_acquire)) {
        return false;
    }

    u64 waitNs = (timeoutNs == 0ULL) ? 500000000ULL : timeoutNs;
    pthread_mutex_lock(&(*t).lock);
    struct timespec deadline;
    thread_os_make_deadline(&deadline, waitNs);
    while (!atomic_load_explicit(&(*t).exited, memory_order_acquire)) {
        if (pthread_cond_timedwait(&(*t).cond, &(*t).lock, &deadline) != 0) {
            break;
        }
    }
    bool exited = atomic_load_explicit(&(*t).exited, memory_order_acquire);
    pthread_mutex_unlock(&(*t).lock);

    if (exited) {
        pthread_join((*t).thread, nullptr);
        if ((*t).syncReady) {
            pthread_cond_destroy(&(*t).cond);
            pthread_mutex_destroy(&(*t).lock);
            (*t).syncReady = false;
        }
        free(t);
    } else {
        pthread_detach((*t).thread);
    }

    return exited;
}

fn thread_os_wake(u64 handle)
{
    VexOsThread *t = thread_os_from_handle(handle);
    if (t == nullptr || !(*t).syncReady) {
        return;
    }
    pthread_mutex_lock(&(*t).lock);
    pthread_cond_broadcast(&(*t).cond);
    pthread_mutex_unlock(&(*t).lock);
}

fn thread_os_sleep_ms(u32 ms)
{
    if (ms == 0U) {
        sched_yield();
        return;
    }
    struct timespec req;
    req.tv_sec = (time_t) (ms / 1000U);
    req.tv_nsec = (long) (ms % 1000U) * 1000000L;
    nanosleep(&req, nullptr);
}

u64 thread_os_current_id(void)
{
    return (u64) (uintptr_t) pthread_self();
}

u64 thread_os_ptr_key(any obj)
{
    return (u64) (uintptr_t) obj.ptr;
}
