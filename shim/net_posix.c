#if !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif

#include "net_posix.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ;

u64 net_posix_now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (u64) ts.tv_sec * 1000000000ULL + (u64) ts.tv_nsec;
}

u64 net_posix_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (u64) ts.tv_sec * 1000ULL + (u64) (ts.tv_nsec / 1000000L);
}

fn net_posix_sleep_us(u32 us) {
    struct timespec slice;
    slice.tv_sec = (time_t) (us / 1000000u);
    slice.tv_nsec = (long) ((us % 1000000u) * 1000u);
    nanosleep(&slice, nullptr);
}

fn net_posix_set_timeout(i32 fd, u32 timeoutMs) {
    if (fd < 0) {
        return;
    }
    struct timeval tv;
    tv.tv_sec = (time_t) (timeoutMs / 1000u);
    tv.tv_usec = (suseconds_t) ((timeoutMs % 1000u) * 1000u);
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
}

i32 net_posix_tcp_connect(string host, i32 port, u32 timeoutMs) {
    if (!host.ptr || host.len == 0u || port <= 0 || port > 65535) {
        return -1;
    }
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    utf8 service[16];
    snprintf(service, sizeof(service), "%d", port);

    struct addrinfo *resolved = nullptr;
    if (getaddrinfo(vex_str_cstr(vex_ctx_temp(), host), service, &hints, &resolved) != 0 || !resolved) {
        return -1;
    }

    i32 fd = -1;
    for (struct addrinfo *it = resolved; it != nullptr;) {
        struct addrinfo info = *it;
        it = info.ai_next;
        fd = socket(info.ai_family, info.ai_socktype, info.ai_protocol);
        if (fd < 0) {
            continue;
        }
        i32 flags = fcntl(fd, F_GETFL, 0);
        if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) {
            close(fd);
            fd = -1;
            continue;
        }
        i32 state = connect(fd, info.ai_addr, info.ai_addrlen);
        if (state != 0 && errno == EINPROGRESS) {
            struct pollfd waiting;
            waiting.fd = fd;
            waiting.events = POLLOUT;
            waiting.revents = 0;
            if (poll(&waiting, 1, (int) timeoutMs) > 0) {
                i32 socketError = 0;
                socklen_t errorLength = (socklen_t) sizeof(socketError);
                if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &socketError, &errorLength) == 0 &&
                    socketError == 0) {
                    state = 0;
                }
            }
        }
        if (state == 0) {
            fcntl(fd, F_SETFL, flags);
            break;
        }
        close(fd);
        fd = -1;
    }
    freeaddrinfo(resolved);
    if (fd >= 0) {
        net_posix_set_timeout(fd, timeoutMs);
    }
    return fd;
}

bool net_posix_send_all(i32 fd, VexSlice_u8 data, bytes offset, bytes len) {
    if (fd < 0) {
        return false;
    }
    if (len == 0) {
        return true;
    }
    if (!data.ptr || offset + len > data.len) {
        return false;
    }
    bytes sent = 0;
    while (sent < len) {
        ssize_t n = send(fd, data.ptr + offset + sent, len - sent, 0);
        if (n <= 0) {
            return false;
        }
        sent += (bytes) n;
    }
    return true;
}

bool net_posix_send_str_all(i32 fd, string data, bytes len) {
    if (fd < 0) {
        return false;
    }
    if (len == 0) {
        return true;
    }
    if (!data.ptr) {
        return false;
    }
    if (len > data.len) {
        len = data.len;
    }
    bytes sent = 0;
    while (sent < len) {
        ssize_t n = send(fd, data.ptr + sent, len - sent, 0);
        if (n <= 0) {
            return false;
        }
        sent += (bytes) n;
    }
    return true;
}

i64 net_posix_recv(i32 fd, VexSlice_u8 dst, bytes offset, bytes cap) {
    if (fd < 0 || !dst.ptr || offset + cap > dst.len || cap == 0) {
        return -1;
    }
    ssize_t r = recv(fd, dst.ptr + offset, cap, 0);
    if (r <= 0) {
        return -1;
    }
    return (i64) r;
}

i32 net_posix_poll_in(i32 fd, i32 timeoutMs) {
    if (fd < 0) {
        return -1;
    }
    struct pollfd pfd;
    pfd.fd = fd;
    pfd.events = POLLIN;
    pfd.revents = 0;
    int r = poll(&pfd, 1, timeoutMs);
    if (r < 0) {
        return -1;
    }
    return r > 0 ? 1 : 0;
}

fn net_posix_close(i32 fd) {
    if (fd >= 0) {
        close(fd);
    }
}

i32 net_posix_tcp_listen(i32 port, VexSlice_i32 portOut) {
    i32 fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        return -1;
    }
    i32 reuse = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons((u16) (port > 0 ? port : 0));

    if (bind(fd, (struct sockaddr *) &addr, sizeof(addr)) != 0 || listen(fd, 4) != 0) {
        close(fd);
        return -1;
    }

    socklen_t len = sizeof(addr);
    if (getsockname(fd, (struct sockaddr *) &addr, &len) == 0) {
        if (portOut.ptr && portOut.len > 0) {
            portOut.ptr[0] = (i32) ntohs(addr.sin_port);
        }
    }
    return fd;
}

i32 net_posix_tcp_accept(i32 listenFd, u32 timeoutMs) {
    if (listenFd < 0) {
        return -1;
    }
    struct pollfd pfd;
    pfd.fd = listenFd;
    pfd.events = POLLIN;
    pfd.revents = 0;
    if (poll(&pfd, 1, (int) timeoutMs) <= 0) {
        return -1;
    }
    i32 clientFd = accept(listenFd, nullptr, nullptr);
    if (clientFd >= 0) {
        net_posix_set_timeout(clientFd, 5000u);
    }
    return clientFd;
}

fn net_posix_random_bytes(VexSlice_u8 dst, bytes len) {
    if (!dst.ptr || len == 0 || len > dst.len) {
        return;
    }
#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
    arc4random_buf(dst.ptr, len);
#else
    FILE *f = fopen("/dev/urandom", "rb");
    if (f) {
        bytes got = fread(dst.ptr, 1, len, f);
        (void) got;
        fclose(f);
    }
#endif
}

i32 net_posix_spawn_curl(string url, string outputFile, u32 timeoutSec,
                         bool followRedirects, bool silent, string userAgent) {
    if (!url.ptr || !outputFile.ptr) {
        return -1;
    }
    utf8 timeoutStr[16];
    snprintf(timeoutStr, sizeof(timeoutStr), "%u", timeoutSec);

    const char *argv[16];
    i32 argc = 0;
    argv[argc++] = "curl";
    argv[argc++] = "-f";
    if (silent) {
        argv[argc++] = "-s";
    }
    if (followRedirects) {
        argv[argc++] = "-L";
    }
    argv[argc++] = "--max-time";
    argv[argc++] = timeoutStr;
    if (userAgent.ptr && userAgent.len > 0u) {
        argv[argc++] = "-A";
        argv[argc++] = vex_str_cstr(vex_ctx_temp(), userAgent);
    }
    argv[argc++] = "-o";
    argv[argc++] = vex_str_cstr(vex_ctx_temp(), outputFile);
    argv[argc++] = vex_str_cstr(vex_ctx_temp(), url);
    argv[argc] = nullptr;

    pid_t pid = 0;
    i32 status = posix_spawnp(&pid, "curl", nullptr, nullptr, (char *const *) argv, environ);
    if (status != 0) {
        return -1;
    }
    i32 waitStatus = 0;
    if (waitpid(pid, &waitStatus, 0) < 0) {
        return -1;
    }
    if (WIFEXITED(waitStatus)) {
        return WEXITSTATUS(waitStatus);
    }
    return -1;
}

i64 net_posix_mkstemp(VexSlice_utf8 outBuf) {
    static const char tmpl[] = "/tmp/vex_dl_XXXXXX";
    if (!outBuf.ptr || outBuf.len < sizeof(tmpl)) {
        return -1;
    }
    memcpy(outBuf.ptr, tmpl, sizeof(tmpl));
    i32 fd = mkstemp(outBuf.ptr);
    if (fd < 0) {
        return -1;
    }
    close(fd);
    return (i64) (sizeof(tmpl) - 1u);
}

bool net_posix_parse_f64(string src, bytes startOffset,
                         VexSlice_f64 valOut, VexSlice_bytes endOut) {
    if (!src.ptr || startOffset > src.len || !valOut.ptr || valOut.len == 0 || !endOut.ptr || endOut.len == 0) {
        return false;
    }
    const char *cs = vex_str_cstr(vex_ctx_temp(), src);
    char *end = nullptr;
    f64 val = strtod(cs + startOffset, &end);
    if (!end || end == cs + startOffset) {
        return false;
    }
    valOut.ptr[0] = val;
    endOut.ptr[0] = (bytes) (end - cs);
    return true;
}

i64 net_posix_format_f64(f64 v, VexSlice_utf8 outBuf) {
    if (!outBuf.ptr || outBuf.len == 0) {
        return -1;
    }
    i64 asInt = (i64) v;
    int n = 0;
    if ((f64) asInt == v) {
        n = snprintf(outBuf.ptr, outBuf.len, "%lld", (long long) asInt);
    } else {
        n = snprintf(outBuf.ptr, outBuf.len, "%.17g", v);
    }
    if (n < 0 || (bytes) n >= outBuf.len) {
        return -1;
    }
    return (i64) n;
}
