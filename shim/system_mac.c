#ifndef _DARWIN_C_SOURCE
#define _DARWIN_C_SOURCE
#endif

#include "system_mac.h"

#include <dirent.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#if defined(_WIN32)
#include <windows.h>
#include <shellapi.h>
#else
#include <spawn.h>
#include <sys/wait.h>
extern char **environ;
#endif

#if defined(__APPLE__)
#include <libproc.h>
#endif

#if defined(__APPLE__)
enum { kVexPidScanCap = 4096 };

static bool vex_sys_process_matches(pid_t pid, const char *wanted)
{
    utf8 path[PROC_PIDPATHINFO_MAXSIZE];
    i32 len = (i32) proc_pidpath(pid, path, (u32) sizeof(path));
    if (len <= 0) {
        return false;
    }
    const char *slash = strrchr(path, '/');
    const char *base = slash != NULL ? slash + 1 : path;
    return strcasecmp(base, wanted) == 0;
}
#endif

bool vex_sys_proc_is_running(string procName)
{
    if (procName.ptr == NULL || procName.len == 0u) {
        return false;
    }
    const char *procC = vex_str_cstr(vex_ctx_temp(), procName);
#if defined(__APPLE__)
    i32 maxBytes = (i32) proc_listpids(PROC_ALL_PIDS, 0, NULL, 0);
    if (maxBytes <= 0) {
        return false;
    }
    i32 maxPids = maxBytes / (int) sizeof(pid_t);
    if (maxPids > kVexPidScanCap) {
        maxPids = kVexPidScanCap;
    }
    pid_t pids[kVexPidScanCap];
    memset(pids, 0, sizeof(pids));
    i32 gotBytes = (i32) proc_listpids(PROC_ALL_PIDS, 0, pids, (i32) sizeof(pids));
    if (gotBytes <= 0) {
        return false;
    }
    i32 got = gotBytes / (int) sizeof(pid_t);
    for (i32 i = 0; i < got && i < maxPids; i++) {
        if (pids[i] > 0 && vex_sys_process_matches(pids[i], procC)) {
            return true;
        }
    }
    return false;
#else
    (void) procName;
    return false;
#endif
}

bool vex_sys_driver_loaded(string dirPath, string prefix)
{
    if (dirPath.ptr == NULL || prefix.ptr == NULL || prefix.len == 0u) {
        return false;
    }
    DIR *dir = opendir(vex_str_cstr(vex_ctx_temp(), dirPath));
    if (dir == NULL) {
        return false;
    }
    bytes prefixLen = prefix.len;
    struct dirent *entry = NULL;
    bool found = false;
    while ((entry = readdir(dir)) != NULL) {
        struct dirent entryVal = *entry;
        if (strncasecmp(entryVal.d_name, prefix.ptr, prefixLen) == 0) {
            found = true;
            break;
        }
    }
    closedir(dir);
    return found;
}

bool vex_sys_browser_open(string url)
{
    if (url.ptr == NULL || url.len == 0u) {
        return false;
    }
    const char *urlC = vex_str_cstr(vex_ctx_temp(), url);
#if defined(_WIN32)
    HINSTANCE instance = ShellExecuteA(NULL, "open", urlC, NULL, NULL, SW_SHOWNORMAL);
    return (bytes) instance > 32u;
#else
#if defined(__APPLE__)
    const char *program = "open";
#else
    const char *program = "xdg-open";
#endif
    utf8 *arguments[] = {
        (utf8 *) (uintptr_t) program,
        (utf8 *) (uintptr_t) urlC,
        NULL
    };
    pid_t childPid = 0;
    i32 spawnStatus = (i32) posix_spawnp(&childPid, program, NULL, NULL, arguments, environ);
    if (spawnStatus != 0) {
        return false;
    }
    i32 waitStatus = 0;
    if (waitpid(childPid, &waitStatus, 0) < 0) {
        return false;
    }
    return WIFEXITED(waitStatus) && WEXITSTATUS(waitStatus) == 0;
#endif
}

bool vex_sys_path_executable(string path)
{
    if (path.ptr == NULL || path.len == 0u) {
        return false;
    }
    return access(vex_str_cstr(vex_ctx_temp(), path), X_OK) == 0;
}

bool vex_sys_path_exists(string path)
{
    if (path.ptr == NULL || path.len == 0u) {
        return false;
    }
    return access(vex_str_cstr(vex_ctx_temp(), path), F_OK) == 0;
}

string vex_sys_getenv(string name)
{
    if (name.ptr == NULL || name.len == 0u) {
        return VEX_STR_NULL;
    }
    return vex_str_from_cstr(getenv(vex_str_cstr(vex_ctx_temp(), name)));
}

bytes vex_sys_env_count(void)
{
#if defined(_WIN32)
    return 0;
#else
    bytes count = 0;
    while (environ != NULL && environ[count] != NULL) {
        count++;
    }
    return count;
#endif
}

string vex_sys_env_at(bytes index)
{
#if defined(_WIN32)
    (void) index;
    return VEX_STR_NULL;
#else
    bytes count = vex_sys_env_count();
    if (index >= count) {
        return VEX_STR_NULL;
    }
    return vex_str_from_cstr(environ[index]);
#endif
}
