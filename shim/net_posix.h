#ifndef CORE_SHIM_NET_POSIX_H
#define CORE_SHIM_NET_POSIX_H

#include "vex_runtime.h"

/**
 * Returns monotonic clock time in nanoseconds.
 */
u64 net_posix_now_ns(void);

/**
 * Returns monotonic clock time in milliseconds.
 */
u64 net_posix_now_ms(void);

/**
 * Sleeps for the specified number of microseconds.
 */
fn net_posix_sleep_us(u32 us);

/**
 * Connects a TCP socket to host:port with a bounded timeout in milliseconds.
 * Returns a non-negative file descriptor on success, or -1 on failure.
 */
i32 net_posix_tcp_connect(string host, i32 port, u32 timeoutMs);

/**
 * Sets SO_RCVTIMEO and SO_SNDTIMEO on a socket in milliseconds.
 */
fn net_posix_set_timeout(i32 fd, u32 timeoutMs);

/**
 * Sends all len bytes from data[offset..offset+len) over fd.
 */
bool net_posix_send_all(i32 fd, VexSlice_u8 data, bytes offset, bytes len);

/**
 * Sends len bytes from a string over fd.
 */
bool net_posix_send_str_all(i32 fd, string data, bytes len);

/**
 * Receives up to cap bytes into dst[offset..offset+cap).
 * Returns bytes received (> 0), or -1 on error/EOF.
 */
i64 net_posix_recv(i32 fd, VexSlice_u8 dst, bytes offset, bytes cap);

/**
 * Polls fd for POLLIN up to timeoutMs milliseconds.
 * Returns 1 if readable, 0 on timeout, -1 on error.
 */
i32 net_posix_poll_in(i32 fd, i32 timeoutMs);

/**
 * Closes a file descriptor if fd >= 0.
 */
fn net_posix_close(i32 fd);

/**
 * Binds and listens on loopback IPv4 at port (0 for ephemeral).
 * Writes bound port to portOut[0] if portOut.len > 0.
 * Returns listen fd >= 0 on success, or -1 on failure.
 */
i32 net_posix_tcp_listen(i32 port, VexSlice_i32 portOut);

/**
 * Polls listenFd for timeoutMs and accepts one client connection.
 * Returns client fd >= 0 on success, or -1 on timeout/error.
 */
i32 net_posix_tcp_accept(i32 listenFd, u32 timeoutMs);

/**
 * Fills dst[0..len) with cryptographically secure random bytes via arc4random_buf.
 */
fn net_posix_random_bytes(VexSlice_u8 dst, bytes len);

/**
 * Spawns system curl to download url to outputFile.
 * Returns 0 on success, or non-zero exit code / -1 on failure.
 */
i32 net_posix_spawn_curl(string url, string outputFile, u32 timeoutSec,
                         bool followRedirects, bool silent, string userAgent);

/**
 * Creates a unique temporary file path in outBuf and closes the initial fd.
 * Returns the length of the path on success, or -1 on failure.
 */
i64 net_posix_mkstemp(VexSlice_utf8 outBuf);

/**
 * Parses a JSON number from src starting at startOffset using strtod.
 * Writes parsed value to valOut[0] and end offset to endOut[0].
 * Returns true if at least one character was consumed.
 */
bool net_posix_parse_f64(string src, bytes startOffset,
                         VexSlice_f64 valOut, VexSlice_bytes endOut);

/**
 * Formats an f64 as JSON number text into outBuf[0..outBuf.len).
 * Returns bytes written, or -1 on failure.
 */
i64 net_posix_format_f64(f64 v, VexSlice_utf8 outBuf);

#endif
