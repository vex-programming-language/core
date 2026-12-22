#include "shim/watch_os.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#if defined(__APPLE__)
#include <CoreServices/CoreServices.h>
#include <dispatch/dispatch.h>
#include <pthread.h>
#include <sys/event.h>
#elif defined(__linux__)
#include <poll.h>
#include <pthread.h>
#include <sys/inotify.h>
#elif defined(_WIN32)
#include <windows.h>
#endif

#define VEX_WATCH_KIND_CREATED  1
#define VEX_WATCH_KIND_MODIFIED 2
#define VEX_WATCH_KIND_DELETED  3
#define VEX_WATCH_KIND_RENAMED  4
#define VEX_WATCH_KIND_METADATA 5
#define VEX_WATCH_KIND_OVERFLOW 6

#define VEX_WATCH_RING_INIT_CAP 16u
#define VEX_WATCH_RING_CAP 4096u
#define VEX_WATCH_PATH_MAX 1024u

typedef struct VexWatchSlot {
    i32 kind;
    bool isDir;
    i64 timestampMs;
    u64 inode;
    char path[VEX_WATCH_PATH_MAX];
} VexWatchSlot;

#if defined(__APPLE__)
typedef struct VexKqEntry {
    char path[VEX_WATCH_PATH_MAX];
    u64 inode;
    i64 mtimeNs;
    i64 size;
    bool isDir;
    bool seen;
} VexKqEntry;

typedef struct VexKqSnap {
    VexKqEntry *items;
    u32 count;
    u32 cap;
} VexKqSnap;
#endif

typedef struct VexWatchImpl {
    char rootPath[VEX_WATCH_PATH_MAX];
    char lastError[256];
    u32 latencyMs;
    bool recursive;
    bool running;
    u64 droppedCount;

    VexWatchSlot *ring;
    u32 ringCap;
    u32 head;
    u32 tail;
    u32 count;
    VexWatchSlot current;
    bool hasCurrent;

#if defined(__APPLE__)
    pthread_mutex_t lock;
    FSEventStreamRef stream;
    dispatch_queue_t queue;
    bool useKqueue;
    bool stopRequested;
    int kqFd;
    int dirFd;
    pthread_t kqThread;
    VexKqSnap snap;
#elif defined(__linux__)
    int inotifyFd;
    int watchDesc;
#endif
} VexWatchImpl;

static i64 vex_watch_now_ms(void)
{
    struct timeval tv;
    gettimeofday(&tv, nullptr);
    return (i64) tv.tv_sec * 1000LL + (i64) (tv.tv_usec / 1000);
}

static u64 vex_watch_stat_inode(const char *path, bool *outIsDir)
{
    struct stat st;
    if (path && lstat(path, &st) == 0) {
        if (outIsDir) {
            *outIsDir = S_ISDIR(st.st_mode);
        }
        return (u64) st.st_ino;
    }
    return 0u;
}

static string vex_watch_dup_arena(const char *src)
{
    if (!src || src[0] == '\0') {
        return VEX_STR_EMPTY;
    }
    return vex_string_copy_cstr(vex_ctx_arena(), src, (bytes) strlen(src));
}

static bool vex_watch_ring_ensure_locked(VexWatchImpl *w)
{
    if (w->ring && w->count < w->ringCap) {
        return true;
    }
    if (w->ringCap >= VEX_WATCH_RING_CAP) {
        return false;
    }
    u32 nextCap = w->ringCap == 0u ? VEX_WATCH_RING_INIT_CAP : w->ringCap * 2u;
    if (nextCap > VEX_WATCH_RING_CAP) {
        nextCap = VEX_WATCH_RING_CAP;
    }
    VexWatchSlot *nextRing = (VexWatchSlot *) calloc((size_t) nextCap, sizeof(VexWatchSlot));
    if (!nextRing) {
        return false;
    }
    for (u32 i = 0u; i < w->count; i++) {
        nextRing[i] = w->ring[(w->head + i) % w->ringCap];
    }
    free(w->ring);
    w->ring = nextRing;
    w->ringCap = nextCap;
    w->head = 0u;
    w->tail = w->count % nextCap;
    return true;
}

static void vex_watch_push_locked(VexWatchImpl *w, i32 kind, bool isDir,
                                  i64 tsMs, u64 inode, const char *path)
{
    if (!vex_watch_ring_ensure_locked(w)) {
        w->droppedCount = w->droppedCount + 1u;
        return;
    }
    VexWatchSlot *slot = &w->ring[w->tail];
    slot->kind = kind;
    slot->isDir = isDir;
    slot->timestampMs = tsMs;
    slot->inode = inode;
    if (path) {
        bytes n = (bytes) strlen(path);
        if (n >= VEX_WATCH_PATH_MAX) {
            n = VEX_WATCH_PATH_MAX - 1u;
        }
        memcpy(slot->path, path, n);
        slot->path[n] = '\0';
    } else {
        slot->path[0] = '\0';
    }
    w->tail = (w->tail + 1u) % w->ringCap;
    w->count = w->count + 1u;
}

#if defined(__APPLE__)
static void vex_kq_snap_free(VexKqSnap *s)
{
    if (s->items) {
        free(s->items);
        s->items = nullptr;
    }
    s->count = 0u;
    s->cap = 0u;
}

static void vex_kq_snap_push(VexKqSnap *s, const char *path, u64 inode,
                             i64 mtimeNs, i64 size, bool isDir)
{
    if (s->count >= s->cap) {
        u32 nextCap = (s->cap == 0u) ? 64u : (s->cap * 2u);
        VexKqEntry *next = (VexKqEntry *) realloc(s->items, (size_t) nextCap * sizeof(VexKqEntry));
        if (!next) {
            return;
        }
        s->items = next;
        s->cap = nextCap;
    }
    VexKqEntry *e = &s->items[s->count];
    bytes n = (bytes) strlen(path);
    if (n >= VEX_WATCH_PATH_MAX) {
        n = VEX_WATCH_PATH_MAX - 1u;
    }
    memcpy(e->path, path, n);
    e->path[n] = '\0';
    e->inode = inode;
    e->mtimeNs = mtimeNs;
    e->size = size;
    e->isDir = isDir;
    e->seen = false;
    s->count = s->count + 1u;
}

static void vex_kq_walk(const char *dirPath, bool recursive, VexKqSnap *out, u32 depth)
{
    if (depth > 32u) {
        return;
    }
    DIR *d = opendir(dirPath);
    if (!d) {
        return;
    }
    struct dirent *ent = nullptr;
    while ((ent = readdir(d)) != nullptr) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        char full[VEX_WATCH_PATH_MAX];
        int written = snprintf(full, sizeof(full), "%s/%s", dirPath, ent->d_name);
        if (written <= 0 || (size_t) written >= sizeof(full)) {
            continue;
        }
        struct stat st;
        if (lstat(full, &st) != 0) {
            continue;
        }
        bool isDir = S_ISDIR(st.st_mode);
        i64 mtimeNs = (i64) st.st_mtimespec.tv_sec * 1000000000LL + (i64) st.st_mtimespec.tv_nsec;
        vex_kq_snap_push(out, full, (u64) st.st_ino, mtimeNs, (i64) st.st_size, isDir);
        if (isDir && recursive) {
            vex_kq_walk(full, recursive, out, depth + 1u);
        }
    }
    closedir(d);
}

static i32 vex_kq_find_path(const VexKqSnap *s, const char *path)
{
    for (u32 i = 0u; i < s->count; i++) {
        if (strcmp(s->items[i].path, path) == 0) {
            return (i32) i;
        }
    }
    return -1;
}

static bool vex_kq_has_inode(const VexKqSnap *s, u64 inode)
{
    if (inode == 0u) {
        return false;
    }
    for (u32 i = 0u; i < s->count; i++) {
        if (s->items[i].inode == inode) {
            return true;
        }
    }
    return false;
}

static void vex_kq_diff_and_swap(VexWatchImpl *w)
{
    VexKqSnap next;
    memset(&next, 0, sizeof(next));
    vex_kq_walk(w->rootPath, w->recursive, &next, 0u);

    for (u32 i = 0u; i < w->snap.count; i++) {
        w->snap.items[i].seen = false;
    }

    i64 nowMs = vex_watch_now_ms();
    pthread_mutex_lock(&w->lock);
    for (u32 i = 0u; i < next.count; i++) {
        VexKqEntry *cur = &next.items[i];
        i32 oldIdx = vex_kq_find_path(&w->snap, cur->path);
        if (oldIdx < 0) {
            i32 kind = vex_kq_has_inode(&w->snap, cur->inode)
                ? VEX_WATCH_KIND_RENAMED
                : VEX_WATCH_KIND_CREATED;
            vex_watch_push_locked(w, kind, cur->isDir, nowMs, cur->inode, cur->path);
        } else {
            VexKqEntry *old = &w->snap.items[oldIdx];
            old->seen = true;
            if (!cur->isDir && (old->mtimeNs != cur->mtimeNs || old->size != cur->size || old->inode != cur->inode)) {
                vex_watch_push_locked(w, VEX_WATCH_KIND_MODIFIED, false, nowMs, cur->inode, cur->path);
            }
        }
    }
    for (u32 i = 0u; i < w->snap.count; i++) {
        VexKqEntry *old = &w->snap.items[i];
        if (!old->seen) {
            vex_watch_push_locked(w, VEX_WATCH_KIND_DELETED, old->isDir, nowMs, old->inode, old->path);
        }
    }
    pthread_mutex_unlock(&w->lock);

    vex_kq_snap_free(&w->snap);
    w->snap = next;
}

static void *vex_kq_thread_main(void *arg)
{
    VexWatchImpl *w = (VexWatchImpl *) arg;
    struct kevent ev;
    struct timespec ts;
    u32 waitMs = (w->latencyMs < 15u) ? 15u : ((w->latencyMs > 100u) ? 100u : w->latencyMs);
    ts.tv_sec = (time_t) (waitMs / 1000u);
    ts.tv_nsec = (long) ((waitMs % 1000u) * 1000000u);

    while (!w->stopRequested) {
        int n = kevent(w->kqFd, nullptr, 0, &ev, 1, &ts);
        if (w->stopRequested) {
            break;
        }
        if (n >= 0) {
            vex_kq_diff_and_swap(w);
        }
    }
    return nullptr;
}

static bool vex_watch_start_kqueue(VexWatchImpl *w)
{
    int kq = kqueue();
    if (kq < 0) {
        snprintf(w->lastError, sizeof(w->lastError), "kqueue() failed");
        return false;
    }
    int dfd = open(w->rootPath, O_EVTONLY);
    if (dfd < 0) {
        close(kq);
        snprintf(w->lastError, sizeof(w->lastError), "open(O_EVTONLY) failed");
        return false;
    }
    struct kevent chg;
    EV_SET(&chg, (uintptr_t) dfd, EVFILT_VNODE, EV_ADD | EV_CLEAR,
           NOTE_WRITE | NOTE_EXTEND | NOTE_ATTRIB | NOTE_RENAME | NOTE_DELETE, 0, nullptr);
    if (kevent(kq, &chg, 1, nullptr, 0, nullptr) < 0) {
        close(dfd);
        close(kq);
        snprintf(w->lastError, sizeof(w->lastError), "kevent(EV_ADD) failed");
        return false;
    }

    vex_kq_snap_free(&w->snap);
    vex_kq_walk(w->rootPath, w->recursive, &w->snap, 0u);
    w->kqFd = kq;
    w->dirFd = dfd;
    w->stopRequested = false;
    w->useKqueue = true;

    if (pthread_create(&w->kqThread, nullptr, vex_kq_thread_main, w) != 0) {
        vex_kq_snap_free(&w->snap);
        close(dfd);
        close(kq);
        w->kqFd = -1;
        w->dirFd = -1;
        w->useKqueue = false;
        snprintf(w->lastError, sizeof(w->lastError), "pthread_create failed");
        return false;
    }

    w->running = true;
    w->lastError[0] = '\0';
    return true;
}

static void vex_watch_fsevents_cb(ConstFSEventStreamRef streamRef,
                                  void *clientCallBackInfo,
                                  size_t numEvents,
                                  void *eventPaths,
                                  const FSEventStreamEventFlags eventFlags[],
                                  const FSEventStreamEventId eventIds[])
{
    (void) streamRef;
    (void) eventIds;
    VexWatchImpl *w = (VexWatchImpl *) clientCallBackInfo;
    if (!w) {
        return;
    }
    char **paths = (char **) eventPaths;
    i64 nowMs = vex_watch_now_ms();

    pthread_mutex_lock(&w->lock);
    for (size_t i = 0u; i < numEvents; i++) {
        const char *p = paths[i];
        FSEventStreamEventFlags f = eventFlags[i];

        if (!w->recursive && p) {
            bytes rlen = (bytes) strlen(w->rootPath);
            if (strncmp(p, w->rootPath, rlen) == 0 && p[rlen] == '/') {
                const char *rest = p + rlen + 1u;
                if (strchr(rest, '/') != nullptr) {
                    continue;
                }
            }
        }

        bool isDir = (f & kFSEventStreamEventFlagItemIsDir) != 0;
        u64 ino = vex_watch_stat_inode(p, &isDir);
        bool exists = (p != nullptr) && (access(p, F_OK) == 0);

        i32 kind = VEX_WATCH_KIND_MODIFIED;
        if ((f & (kFSEventStreamEventFlagMustScanSubDirs |
                  kFSEventStreamEventFlagUserDropped |
                  kFSEventStreamEventFlagKernelDropped)) != 0) {
            kind = VEX_WATCH_KIND_OVERFLOW;
        } else if ((f & kFSEventStreamEventFlagItemRenamed) != 0) {
            kind = exists ? VEX_WATCH_KIND_RENAMED : VEX_WATCH_KIND_DELETED;
        } else if ((f & kFSEventStreamEventFlagItemRemoved) != 0 && !exists) {
            kind = VEX_WATCH_KIND_DELETED;
        } else if ((f & kFSEventStreamEventFlagItemCreated) != 0 &&
                   (f & kFSEventStreamEventFlagItemModified) == 0) {
            kind = VEX_WATCH_KIND_CREATED;
        } else if ((f & kFSEventStreamEventFlagItemModified) != 0) {
            kind = VEX_WATCH_KIND_MODIFIED;
        } else if ((f & kFSEventStreamEventFlagItemCreated) != 0) {
            kind = VEX_WATCH_KIND_CREATED;
        } else if ((f & (kFSEventStreamEventFlagItemInodeMetaMod |
                         kFSEventStreamEventFlagItemChangeOwner |
                         kFSEventStreamEventFlagItemXattrMod)) != 0) {
            kind = VEX_WATCH_KIND_METADATA;
        }

        vex_watch_push_locked(w, kind, isDir, nowMs, ino, p);
    }
    pthread_mutex_unlock(&w->lock);
}
#endif

u64 vex_watch_create(string rootPath, u32 latencyMs, bool recursive)
{
    if (!rootPath.ptr || rootPath.len == 0u) {
        return 0u;
    }
    const char *rootC = vex_str_cstr(vex_ctx_temp(), rootPath);
    struct stat st;
    if (stat(rootC, &st) != 0 || !S_ISDIR(st.st_mode)) {
        return 0u;
    }
    VexWatchImpl *w = (VexWatchImpl *) calloc(1u, sizeof(VexWatchImpl));
    if (!w) {
        return 0u;
    }

    char resolved[PATH_MAX];
    const char *usePath = rootC;
    if (realpath(rootC, resolved) != nullptr) {
        usePath = resolved;
    }
    bytes n = (bytes) strlen(usePath);
    if (n >= VEX_WATCH_PATH_MAX) {
        n = VEX_WATCH_PATH_MAX - 1u;
    }
    memcpy(w->rootPath, usePath, n);
    w->rootPath[n] = '\0';
    while (n > 1u && w->rootPath[n - 1u] == '/') {
        w->rootPath[n - 1u] = '\0';
        n = n - 1u;
    }

    w->latencyMs = latencyMs > 0u ? latencyMs : 80u;
    w->recursive = recursive;
    w->running = false;
    w->droppedCount = 0u;

#if defined(__APPLE__)
    pthread_mutex_init(&w->lock, nullptr);
    w->stream = nullptr;
    w->queue = nullptr;
    w->useKqueue = false;
    w->stopRequested = false;
    w->kqFd = -1;
    w->dirFd = -1;
#elif defined(__linux__)
    w->inotifyFd = -1;
    w->watchDesc = -1;
#endif
    return (u64) (uintptr_t) w;
}

bool vex_watch_start(u64 handle)
{
    VexWatchImpl *w = (VexWatchImpl *) (uintptr_t) handle;
    if (!w) {
        return false;
    }
    if (w->running) {
        return true;
    }

#if defined(__APPLE__)
    CFStringRef cfPath = CFStringCreateWithCString(
        kCFAllocatorDefault, w->rootPath, kCFStringEncodingUTF8);
    if (cfPath) {
        CFArrayRef pathsToWatch = CFArrayCreate(
            kCFAllocatorDefault, (const void **) &cfPath, 1, &kCFTypeArrayCallBacks);
        CFRelease(cfPath);
        if (pathsToWatch) {
            FSEventStreamContext ctx;
            memset(&ctx, 0, sizeof(ctx));
            ctx.info = w;

            CFTimeInterval latencySec = (CFTimeInterval) w->latencyMs / 1000.0;
            FSEventStreamCreateFlags flags =
                kFSEventStreamCreateFlagFileEvents | kFSEventStreamCreateFlagNoDefer;

            FSEventStreamRef stream = FSEventStreamCreate(
                kCFAllocatorDefault,
                vex_watch_fsevents_cb,
                &ctx,
                pathsToWatch,
                kFSEventStreamEventIdSinceNow,
                latencySec,
                flags);
            CFRelease(pathsToWatch);
            if (stream) {
                dispatch_queue_t q = dispatch_queue_create("vex.core.io.filewatcher", DISPATCH_QUEUE_SERIAL);
                if (q) {
                    FSEventStreamSetDispatchQueue(stream, q);
                    if (FSEventStreamStart(stream)) {
                        w->stream = stream;
                        w->queue = q;
                        w->useKqueue = false;
                        w->running = true;
                        w->lastError[0] = '\0';
                        return true;
                    }
                    FSEventStreamInvalidate(stream);
                    FSEventStreamRelease(stream);
                    dispatch_release(q);
                } else {
                    FSEventStreamInvalidate(stream);
                    FSEventStreamRelease(stream);
                }
            }
        }
    }
    return vex_watch_start_kqueue(w);
#elif defined(__linux__)
    int fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (fd < 0) {
        snprintf(w->lastError, sizeof(w->lastError), "inotify_init1 failed");
        return false;
    }
    int wd = inotify_add_watch(fd, w->rootPath,
                               IN_CREATE | IN_MODIFY | IN_CLOSE_WRITE |
                               IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_ATTRIB);
    if (wd < 0) {
        close(fd);
        snprintf(w->lastError, sizeof(w->lastError), "inotify_add_watch failed");
        return false;
    }
    w->inotifyFd = fd;
    w->watchDesc = wd;
    w->running = true;
    w->lastError[0] = '\0';
    return true;
#else
    snprintf(w->lastError, sizeof(w->lastError), "file watching unsupported on this platform");
    return false;
#endif
}

fn vex_watch_stop(u64 handle)
{
    VexWatchImpl *w = (VexWatchImpl *) (uintptr_t) handle;
    if (!w || !w->running) {
        return;
    }
#if defined(__APPLE__)
    if (w->useKqueue) {
        w->stopRequested = true;
        pthread_join(w->kqThread, nullptr);
        if (w->dirFd >= 0) {
            close(w->dirFd);
            w->dirFd = -1;
        }
        if (w->kqFd >= 0) {
            close(w->kqFd);
            w->kqFd = -1;
        }
        vex_kq_snap_free(&w->snap);
        w->useKqueue = false;
    } else {
        if (w->stream) {
            FSEventStreamStop(w->stream);
            FSEventStreamInvalidate(w->stream);
            FSEventStreamRelease(w->stream);
            w->stream = nullptr;
        }
        if (w->queue) {
            dispatch_sync(w->queue, ^{});
            dispatch_release(w->queue);
            w->queue = nullptr;
        }
    }
#elif defined(__linux__)
    if (w->inotifyFd >= 0) {
        close(w->inotifyFd);
        w->inotifyFd = -1;
        w->watchDesc = -1;
    }
#endif
    w->running = false;
}

fn vex_watch_destroy(u64 handle)
{
    VexWatchImpl *w = (VexWatchImpl *) (uintptr_t) handle;
    if (!w) {
        return;
    }
    vex_watch_stop(handle);
#if defined(__APPLE__)
    vex_kq_snap_free(&w->snap);
    pthread_mutex_destroy(&w->lock);
#endif
    free(w->ring);
    free(w);
}

bool vex_watch_is_running(u64 handle)
{
    VexWatchImpl *w = (VexWatchImpl *) (uintptr_t) handle;
    return w ? w->running : false;
}

u64 vex_watch_pending_count(u64 handle)
{
    VexWatchImpl *w = (VexWatchImpl *) (uintptr_t) handle;
    if (!w) {
        return 0u;
    }
#if defined(__APPLE__)
    pthread_mutex_lock(&w->lock);
    u64 c = (u64) w->count;
    pthread_mutex_unlock(&w->lock);
    return c;
#else
    return (u64) w->count;
#endif
}

u64 vex_watch_dropped_count(u64 handle)
{
    VexWatchImpl *w = (VexWatchImpl *) (uintptr_t) handle;
    if (!w) {
        return 0u;
    }
#if defined(__APPLE__)
    pthread_mutex_lock(&w->lock);
    u64 d = w->droppedCount;
    pthread_mutex_unlock(&w->lock);
    return d;
#else
    return w->droppedCount;
#endif
}

bool vex_watch_poll(u64 handle)
{
    VexWatchImpl *w = (VexWatchImpl *) (uintptr_t) handle;
    if (!w) {
        return false;
    }
#if defined(__APPLE__)
    pthread_mutex_lock(&w->lock);
    if (w->count == 0u) {
        w->hasCurrent = false;
        pthread_mutex_unlock(&w->lock);
        return false;
    }
    w->current = w->ring[w->head];
    w->head = (w->head + 1u) % w->ringCap;
    w->count = w->count - 1u;
    w->hasCurrent = true;
    pthread_mutex_unlock(&w->lock);
    return true;
#else
    return false;
#endif
}

i32 vex_watch_event_kind(u64 handle)
{
    VexWatchImpl *w = (VexWatchImpl *) (uintptr_t) handle;
    return (w && w->hasCurrent) ? w->current.kind : 0;
}

string vex_watch_event_path(u64 handle)
{
    VexWatchImpl *w = (VexWatchImpl *) (uintptr_t) handle;
    if (!w || !w->hasCurrent) {
        return VEX_STR_EMPTY;
    }
    return vex_watch_dup_arena(w->current.path);
}

bool vex_watch_event_is_dir(u64 handle)
{
    VexWatchImpl *w = (VexWatchImpl *) (uintptr_t) handle;
    return (w && w->hasCurrent) ? w->current.isDir : false;
}

i64 vex_watch_event_timestamp_ms(u64 handle)
{
    VexWatchImpl *w = (VexWatchImpl *) (uintptr_t) handle;
    return (w && w->hasCurrent) ? w->current.timestampMs : 0;
}

u64 vex_watch_event_inode(u64 handle)
{
    VexWatchImpl *w = (VexWatchImpl *) (uintptr_t) handle;
    return (w && w->hasCurrent) ? w->current.inode : 0u;
}

string vex_watch_last_error(u64 handle)
{
    VexWatchImpl *w = (VexWatchImpl *) (uintptr_t) handle;
    if (!w || w->lastError[0] == '\0') {
        return VEX_STR_EMPTY;
    }
    return vex_watch_dup_arena(w->lastError);
}
