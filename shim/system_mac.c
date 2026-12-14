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

static bool vex_sys_process_matches(pid_t pid, string wanted)
{
    utf8 path[PROC_PIDPATHINFO_MAXSIZE];
    i32 len = (i32) proc_pidpath(pid, path, (u32) sizeof(path));
    if (len <= 0) {
        return false;
    }
    string slash = strrchr(path, '/');
    string base = slash != NULL ? slash + 1 : path;
    return strcasecmp(base, wanted) == 0;
}
#endif

bool vex_sys_proc_is_running(string procName)
{
    if (procName == NULL || (*procName) == '\0') {
        return false;
    }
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
        if (pids[i] > 0 && vex_sys_process_matches(pids[i], procName)) {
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
    if (dirPath == NULL || prefix == NULL || (*prefix) == '\0') {
        return false;
    }
    DIR *dir = opendir(dirPath);
    if (dir == NULL) {
        return false;
    }
    bytes prefixLen = strlen(prefix);
    struct dirent *entry = NULL;
    bool found = false;
    while ((entry = readdir(dir)) != NULL) {
        struct dirent entryVal = *entry;
        if (strncasecmp(entryVal.d_name, prefix, prefixLen) == 0) {
            found = true;
            break;
        }
    }
    closedir(dir);
    return found;
}

bool vex_sys_browser_open(string url)
{
    if (url == NULL || (*url) == '\0') {
        return false;
    }
#if defined(_WIN32)
    HINSTANCE instance = ShellExecuteA(NULL, "open", url, NULL, NULL, SW_SHOWNORMAL);
    return (bytes) instance > 32u;
#else
#if defined(__APPLE__)
    string program = "open";
#else
    string program = "xdg-open";
#endif
    utf8 *arguments[] = {
        (utf8 *) (void *) program,
        (utf8 *) (void *) url,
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
    if (path == NULL || (*path) == '\0') {
        return false;
    }
    return access(path, X_OK) == 0;
}

bool vex_sys_path_exists(string path)
{
    if (path == NULL || (*path) == '\0') {
        return false;
    }
    return access(path, F_OK) == 0;
}

string vex_sys_getenv(string name)
{
    if (name == NULL || (*name) == '\0') {
        return NULL;
    }
    return getenv(name);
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
    return NULL;
#else
    bytes count = vex_sys_env_count();
    if (index >= count) {
        return NULL;
    }
    return environ[index];
#endif
}
