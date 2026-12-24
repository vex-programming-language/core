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
#define VEX_KQ_HASH_EMPTY 0u

/**
 * Compact metadata entry for a single tracked path in the kqueue fallback snapshot.
 *
 * u32 pathOff  - byte offset into VexKqSnap.strBuf
 * u32 pathLen  - byte length of the relative path (excluding NUL)
 * u64 pathHash - 64-bit FNV-1a hash of the relative path
 * u64 inode    - OS inode identifier
 * i64 mtimeNs  - last modification timestamp in nanoseconds
 * i64 size     - file byte size
 * u8  isDir    - non-zero when entry is a directory
 * u8  seen     - sweep mark set during the active directory walk
 * u8  dead     - non-zero when entry has been deleted and awaits compaction
 * u8  pad      - alignment padding
 */
typedef struct VexKqEntry {
    u32 pathOff;
    u32 pathLen;
    u64 pathHash;
    u64 inode;
    i64 mtimeNs;
    i64 size;
    u8 isDir;
    u8 seen;
    u8 dead;
    u8 pad;
} VexKqEntry;

/**
 * Single-buffer hash-indexed snapshot for the macOS kqueue fallback watcher.
 *
 * VexKqEntry *items - dense array of tracked entries
 * u32 count         - active plus tombstoned entry count
 * u32 cap           - allocated entry capacity
 * u32 deadCount     - tombstoned entry count awaiting compaction
 * char *strBuf      - flat pool of NUL-terminated relative paths
 * u32 strLen        - used bytes in strBuf
 * u32 strCap        - allocated bytes in strBuf
 * u32 *buckets      - open-addressing hash table storing (index + 1)
 * u32 bucketCap     - power-of-two bucket count
 */
typedef struct VexKqSnap {
    VexKqEntry *items;
    u32 count;
    u32 cap;
    u32 deadCount;
    char *strBuf;
    u32 strLen;
    u32 strCap;
    u32 *buckets;
    u32 bucketCap;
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
/**
 * Computes a 64-bit FNV-1a hash for a relative path slice.
 * @param ptr path byte pointer
 * @param len path byte length
 * @return 64-bit hash value
 */
static u64 vex_kq_hash_bytes(const char *ptr, u32 len)
{
    u64 h = 14695981039346656037ULL;
    for (u32 i = 0u; i < len; i++) {
        h ^= (u64) (unsigned char) ptr[i];
        h *= 1099511628211ULL;
    }
    return h;
}

/**
 * Releases all heap buffers owned by a kqueue snapshot.
 * @param s snapshot to release
 */
static void vex_kq_snap_free(VexKqSnap *s)
{
    if ((*s).items) {
        free((*s).items);
        (*s).items = nullptr;
    }
    if ((*s).strBuf) {
        free((*s).strBuf);
        (*s).strBuf = nullptr;
    }
    if ((*s).buckets) {
        free((*s).buckets);
        (*s).buckets = nullptr;
    }
    (*s).count = 0u;
    (*s).cap = 0u;
    (*s).deadCount = 0u;
    (*s).strLen = 0u;
    (*s).strCap = 0u;
    (*s).bucketCap = 0u;
}

/**
 * Rebuilds the open-addressing hash index for all live snapshot entries.
 * @param s      snapshot to reindex
 * @param minCap minimum bucket count (rounded up to a power of two)
 * @return true on success, false on allocation failure
 */
static bool vex_kq_snap_rehash(VexKqSnap *s, u32 minCap)
{
    u32 cap = 128u;
    while (cap < minCap) {
        cap = cap * 2u;
    }
    u32 *next = (u32 *) calloc((size_t) cap, sizeof(u32));
    if (!next) {
        return false;
    }
    u32 mask = cap - 1u;
    for (u32 i = 0u; i < (*s).count; i++) {
        if ((*s).items[i].dead) {
            continue;
        }
        u32 slot = (u32) ((*s).items[i].pathHash & (u64) mask);
        while (next[slot] != VEX_KQ_HASH_EMPTY) {
            slot = (slot + 1u) & mask;
        }
        next[slot] = i + 1u;
    }
    free((*s).buckets);
    (*s).buckets = next;
    (*s).bucketCap = cap;
    return true;
}

/**
 * Finds a live entry by relative path in O(1) average time.
 * @param s       snapshot to search
 * @param relPath relative path bytes
 * @param relLen  relative path byte length
 * @param hash    precomputed FNV-1a hash of relPath
 * @return entry index, or -1 if absent
 */
static i32 vex_kq_find_path(const VexKqSnap *s, const char *relPath, u32 relLen, u64 hash)
{
    if ((*s).bucketCap == 0u || !(*s).buckets) {
        return -1;
    }
    u32 mask = (*s).bucketCap - 1u;
    u32 slot = (u32) (hash & (u64) mask);
    while (true) {
        u32 val = (*s).buckets[slot];
        if (val == VEX_KQ_HASH_EMPTY) {
            return -1;
        }
        u32 idx = val - 1u;
        const VexKqEntry *e = &(*s).items[idx];
        if (!(*e).dead && (*e).pathHash == hash && (*e).pathLen == relLen) {
            if (memcmp((*s).strBuf + (*e).pathOff, relPath, (size_t) relLen) == 0) {
                return (i32) idx;
            }
        }
        slot = (slot + 1u) & mask;
    }
}

/**
 * Checks whether any live entry in the snapshot owns the given inode.
 * @param s     snapshot to search
 * @param inode OS inode number
 * @return true when a live entry matches inode
 */
static bool vex_kq_has_inode(const VexKqSnap *s, u64 inode)
{
    if (inode == 0u) {
        return false;
    }
    for (u32 i = 0u; i < (*s).count; i++) {
        if (!(*s).items[i].dead && (*s).items[i].inode == inode) {
            return true;
        }
    }
    return false;
}

/**
 * Appends a new live entry into the snapshot and inserts it into the hash table.
 * @param s       snapshot to update
 * @param relPath relative path bytes
 * @param relLen  relative path byte length
 * @param hash    precomputed FNV-1a hash of relPath
 * @param inode   OS inode number
 * @param mtimeNs modification timestamp in nanoseconds
 * @param size    file byte size
 * @param isDir   true when entry is a directory
 * @param seen    initial seen mark
 */
static void vex_kq_snap_insert(VexKqSnap *s, const char *relPath, u32 relLen, u64 hash,
                               u64 inode, i64 mtimeNs, i64 size, bool isDir, u8 seen)
{
    if ((*s).count >= (*s).cap) {
        u32 nextCap = ((*s).cap == 0u) ? 64u : ((*s).cap * 2u);
        VexKqEntry *next = (VexKqEntry *) realloc((*s).items, (size_t) nextCap * sizeof(VexKqEntry));
        if (!next) {
            return;
        }
        (*s).items = next;
        (*s).cap = nextCap;
    }
    u32 needStr = (*s).strLen + relLen + 1u;
    if (needStr > (*s).strCap) {
        u32 nextStrCap = ((*s).strCap == 0u) ? 4096u : (*s).strCap;
        while (nextStrCap < needStr) {
            nextStrCap = nextStrCap * 2u;
        }
        char *nextStr = (char *) realloc((*s).strBuf, (size_t) nextStrCap);
        if (!nextStr) {
            return;
        }
        (*s).strBuf = nextStr;
        (*s).strCap = nextStrCap;
    }
    if ((*s).bucketCap == 0u || ((*s).count + 1u) * 2u >= (*s).bucketCap) {
        if (!vex_kq_snap_rehash(s, ((*s).count + 1u) * 2u)) {
            return;
        }
    }

    u32 off = (*s).strLen;
    memcpy((*s).strBuf + off, relPath, (size_t) relLen);
    (*s).strBuf[off + relLen] = '\0';
    (*s).strLen = off + relLen + 1u;

    u32 idx = (*s).count;
    VexKqEntry *e = &(*s).items[idx];
    (*e).pathOff = off;
    (*e).pathLen = relLen;
    (*e).pathHash = hash;
    (*e).inode = inode;
    (*e).mtimeNs = mtimeNs;
    (*e).size = size;
    (*e).isDir = isDir ? 1u : 0u;
    (*e).seen = seen;
    (*e).dead = 0u;
    (*e).pad = 0u;
    (*s).count = idx + 1u;

    u32 mask = (*s).bucketCap - 1u;
    u32 slot = (u32) (hash & (u64) mask);
    while ((*s).buckets[slot] != VEX_KQ_HASH_EMPTY) {
        slot = (slot + 1u) & mask;
    }
    (*s).buckets[slot] = idx + 1u;
}

/**
 * Compacts tombstoned entries and reclaims dead string-pool space in place.
 * @param s snapshot to compact
 */
static void vex_kq_snap_compact(VexKqSnap *s)
{
    if ((*s).deadCount == 0u) {
        return;
    }
    u32 liveCount = (*s).count - (*s).deadCount;
    if (liveCount == 0u) {
        (*s).count = 0u;
        (*s).deadCount = 0u;
        (*s).strLen = 0u;
        if ((*s).buckets && (*s).bucketCap > 0u) {
            memset((*s).buckets, 0, (size_t) (*s).bucketCap * sizeof(u32));
        }
        return;
    }
    u32 newStrCap = (*s).strLen > 4096u ? (*s).strLen : 4096u;
    char *newStr = (char *) malloc((size_t) newStrCap);
    if (!newStr) {
        return;
    }
    u32 writeIdx = 0u;
    u32 writeStr = 0u;
    for (u32 i = 0u; i < (*s).count; i++) {
        VexKqEntry e = (*s).items[i];
        if (e.dead) {
            continue;
        }
        memcpy(newStr + writeStr, (*s).strBuf + e.pathOff, (size_t) e.pathLen + 1u);
        e.pathOff = writeStr;
        writeStr = writeStr + e.pathLen + 1u;
        (*s).items[writeIdx] = e;
        writeIdx = writeIdx + 1u;
    }
    free((*s).strBuf);
    (*s).strBuf = newStr;
    (*s).strLen = writeStr;
    (*s).strCap = newStrCap;
    (*s).count = writeIdx;
    (*s).deadCount = 0u;
    vex_kq_snap_rehash(s, writeIdx * 2u);
}

/**
 * Recursively walks dirPath and updates w->snap in place without allocating a second snapshot.
 * @param w          watcher state
 * @param dirPath    absolute directory path to traverse
 * @param rootLen    byte length of w->rootPath
 * @param emitEvents true to push create/modify/rename events into the ring
 * @param nowMs      event timestamp in milliseconds
 * @param depth      current recursion depth
 */
static void vex_kq_walk_in_place(VexWatchImpl *w, const char *dirPath, u32 rootLen,
                                 bool emitEvents, i64 nowMs, u32 depth)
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
        if (strcmp((*ent).d_name, ".") == 0 || strcmp((*ent).d_name, "..") == 0) {
            continue;
        }
        char full[VEX_WATCH_PATH_MAX];
        int written = snprintf(full, sizeof(full), "%s/%s", dirPath, (*ent).d_name);
        if (written <= 0 || (size_t) written >= sizeof(full)) {
            continue;
        }
        struct stat st;
        if (lstat(full, &st) != 0) {
            continue;
        }
        bool isDir = S_ISDIR(st.st_mode);
        i64 mtimeNs = (i64) st.st_mtimespec.tv_sec * 1000000000LL + (i64) st.st_mtimespec.tv_nsec;
        u64 inode = (u64) st.st_ino;
        i64 fsize = (i64) st.st_size;

        const char *relPath = full;
        u32 relLen = (u32) written;
        if ((u32) written > rootLen && full[rootLen] == '/') {
            relPath = full + rootLen + 1u;
            relLen = (u32) written - rootLen - 1u;
        }
        u64 hash = vex_kq_hash_bytes(relPath, relLen);
        i32 oldIdx = vex_kq_find_path(&(*w).snap, relPath, relLen, hash);

        if (oldIdx < 0) {
            if (emitEvents) {
                i32 kind = vex_kq_has_inode(&(*w).snap, inode)
                    ? VEX_WATCH_KIND_RENAMED
                    : VEX_WATCH_KIND_CREATED;
                pthread_mutex_lock(&(*w).lock);
                vex_watch_push_locked(w, kind, isDir, nowMs, inode, full);
                pthread_mutex_unlock(&(*w).lock);
            }
            vex_kq_snap_insert(&(*w).snap, relPath, relLen, hash, inode, mtimeNs, fsize, isDir, 1u);
        } else {
            VexKqEntry *old = &(*w).snap.items[oldIdx];
            (*old).seen = 1u;
            if (emitEvents && !isDir &&
                ((*old).mtimeNs != mtimeNs || (*old).size != fsize || (*old).inode != inode)) {
                (*old).mtimeNs = mtimeNs;
                (*old).size = fsize;
                (*old).inode = inode;
                pthread_mutex_lock(&(*w).lock);
                vex_watch_push_locked(w, VEX_WATCH_KIND_MODIFIED, false, nowMs, inode, full);
                pthread_mutex_unlock(&(*w).lock);
            }
        }

        if (isDir && (*w).recursive) {
            vex_kq_walk_in_place(w, full, rootLen, emitEvents, nowMs, depth + 1u);
        }
    }
    closedir(d);
}

/**
 * Diffs the filesystem against w->snap in place and emits any create/modify/delete events.
 * @param w watcher state
 */
static void vex_kq_diff_and_swap(VexWatchImpl *w)
{
    for (u32 i = 0u; i < (*w).snap.count; i++) {
        (*w).snap.items[i].seen = 0u;
    }

    i64 nowMs = vex_watch_now_ms();
    u32 rootLen = (u32) strlen((*w).rootPath);
    vex_kq_walk_in_place(w, (*w).rootPath, rootLen, true, nowMs, 0u);

    for (u32 i = 0u; i < (*w).snap.count; i++) {
        VexKqEntry *old = &(*w).snap.items[i];
        if (!(*old).dead && !(*old).seen) {
            char full[VEX_WATCH_PATH_MAX];
            snprintf(full, sizeof(full), "%s/%s", (*w).rootPath, (*w).snap.strBuf + (*old).pathOff);
            pthread_mutex_lock(&(*w).lock);
            vex_watch_push_locked(w, VEX_WATCH_KIND_DELETED, (*old).isDir != 0u, nowMs, (*old).inode, full);
            pthread_mutex_unlock(&(*w).lock);
            (*old).dead = 1u;
            (*w).snap.deadCount = (*w).snap.deadCount + 1u;
        }
    }

    if ((*w).snap.deadCount > 64u && (*w).snap.deadCount * 4u >= (*w).snap.count) {
        vex_kq_snap_compact(&(*w).snap);
    }
}

static void *vex_kq_thread_main(void *arg)
{
    VexWatchImpl *w = (VexWatchImpl *) arg;
    struct kevent ev;
    struct timespec ts;
    u32 waitMs = ((*w).latencyMs < 15u) ? 15u : (((*w).latencyMs > 100u) ? 100u : (*w).latencyMs);
    ts.tv_sec = (time_t) (waitMs / 1000u);
    ts.tv_nsec = (long) ((waitMs % 1000u) * 1000000u);

    while (!(*w).stopRequested) {
        int n = kevent((*w).kqFd, nullptr, 0, &ev, 1, &ts);
        if ((*w).stopRequested) {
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
        snprintf((*w).lastError, sizeof((*w).lastError), "kqueue() failed");
        return false;
    }
    int dfd = open((*w).rootPath, O_EVTONLY);
    if (dfd < 0) {
        close(kq);
        snprintf((*w).lastError, sizeof((*w).lastError), "open(O_EVTONLY) failed");
        return false;
    }
    struct kevent chg;
    EV_SET(&chg, (uintptr_t) dfd, EVFILT_VNODE, EV_ADD | EV_CLEAR,
           NOTE_WRITE | NOTE_EXTEND | NOTE_ATTRIB | NOTE_RENAME | NOTE_DELETE, 0, nullptr);
    if (kevent(kq, &chg, 1, nullptr, 0, nullptr) < 0) {
        close(dfd);
        close(kq);
        snprintf((*w).lastError, sizeof((*w).lastError), "kevent(EV_ADD) failed");
        return false;
    }

    vex_kq_snap_free(&(*w).snap);
    u32 rootLen = (u32) strlen((*w).rootPath);
    vex_kq_walk_in_place(w, (*w).rootPath, rootLen, false, 0, 0u);
    (*w).kqFd = kq;
    (*w).dirFd = dfd;
    (*w).stopRequested = false;
    (*w).useKqueue = true;

    if (pthread_create(&(*w).kqThread, nullptr, vex_kq_thread_main, w) != 0) {
        vex_kq_snap_free(&(*w).snap);
        close(dfd);
        close(kq);
        (*w).kqFd = -1;
        (*w).dirFd = -1;
        (*w).useKqueue = false;
        snprintf((*w).lastError, sizeof((*w).lastError), "pthread_create failed");
        return false;
    }

    (*w).running = true;
    (*w).lastError[0] = '\0';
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
