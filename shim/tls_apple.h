#ifndef CORE_SHIM_TLS_APPLE_H
#define CORE_SHIM_TLS_APPLE_H

#include "vex_runtime.h"

/**
 * Opens a TLS connection to host:port using Apple Network.framework.
 * Returns an opaque non-zero handle on success, or 0 on failure.
 */
u64 tls_apple_connect(string host, i32 port);

/**
 * Sends len bytes from buf[offset..offset+len) over an established TLS handle.
 */
bool tls_apple_send(u64 connHandle, VexSlice_u8 buf, bytes offset, bytes len);

/**
 * Receives up to cap bytes into buf[offset..offset+cap) over TLS.
 * Returns bytes received (> 0), or -1 on failure/EOF.
 */
i64 tls_apple_recv(u64 connHandle, VexSlice_u8 buf, bytes offset, bytes cap);

/**
 * Closes and releases an opaque TLS handle. Idempotent for connHandle == 0.
 */
fn tls_apple_close(u64 connHandle);

/**
 * Returns true if at least one byte can be read within budgetMs without consuming it.
 */
bool tls_apple_readable(u64 connHandle, u32 budgetMs);

/**
 * Sets the per-operation IO timeout budget in milliseconds (0 restores default).
 */
fn tls_apple_set_budget(u64 connHandle, u32 timeoutMs);

/**
 * Returns the active per-operation IO timeout budget in milliseconds.
 */
u32 tls_apple_get_budget(u64 connHandle);

/**
 * Returns the active TLS backend kind (0 = none, 1 = Apple).
 */
i32 tls_apple_backend(void);

#endif
