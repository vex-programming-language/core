#include "tls_apple.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#pragma push_macro("readonly")
#pragma push_macro("atomic")
#pragma push_macro("fn")
#pragma push_macro("final")
#pragma push_macro("discard")
#undef readonly
#undef atomic
#undef fn
#undef final
#undef discard
#import <Foundation/Foundation.h>
#import <Network/Network.h>
#pragma pop_macro("discard")
#pragma pop_macro("final")
#pragma pop_macro("fn")
#pragma pop_macro("atomic")
#pragma pop_macro("readonly")

#define VEX_TLS_BACKEND_NONE 0
#define VEX_TLS_BACKEND_APPLE 1
#define VEX_TLS_CONNECT_TIMEOUT_MS 5000u
#define VEX_TLS_IO_TIMEOUT_MS 10000u
#define VEX_TLS_READ_BYTES 4096u

static i32 s_lastBackend = VEX_TLS_BACKEND_NONE;

typedef struct TlsAppleConn {
    i32 backend;
    void *opaque;
} TlsAppleConn;

@interface VexCoreTlsSession : NSObject
@property (nonatomic, strong) nw_connection_t connection;
@property (nonatomic, strong) dispatch_queue_t queue;
@property (nonatomic) u32 budgetMs;
@property (nonatomic) bool readArmed;
@property (nonatomic) bool readReady;
@property (nonatomic) bool readFailed;
@property (nonatomic, strong) dispatch_semaphore_t readSettled;
@property (nonatomic) u8 *readBytes;
@property (nonatomic) bytes readOffset;
@property (nonatomic) bytes readLength;
@end

@implementation VexCoreTlsSession
- (void)dealloc {
    if (_readBytes != nullptr) {
        free(_readBytes);
        _readBytes = nullptr;
    }
    [super dealloc];
}
@end

static dispatch_time_t vexTlsDeadline(u32 milliseconds) {
    return dispatch_time(DISPATCH_TIME_NOW, (int64_t) milliseconds * NSEC_PER_MSEC);
}

static bool vexTlsWaitForReady(nw_connection_t connection, dispatch_queue_t queue,
                               u32 timeoutMs) {
    dispatch_semaphore_t settled = dispatch_semaphore_create(0);
    __block bool ready = false;
    nw_connection_set_queue(connection, queue);
    nw_connection_set_state_changed_handler(connection, ^(nw_connection_state_t state,
                                                          nw_error_t error) {
        (void) error;
        if (state == nw_connection_state_ready) {
            ready = true;
            dispatch_semaphore_signal(settled);
        } else if (state == nw_connection_state_failed ||
                   state == nw_connection_state_cancelled) {
            dispatch_semaphore_signal(settled);
        }
    });
    nw_connection_start(connection);
    if (dispatch_semaphore_wait(settled, vexTlsDeadline(timeoutMs)) != 0) {
        nw_connection_cancel(connection);
        return false;
    }
    return ready;
}

static bool vexTlsSendBounded(nw_connection_t connection, const void *data,
                              bytes length, u32 timeoutMs) {
    dispatch_data_t payload = dispatch_data_create(data, length, nullptr,
                                                   DISPATCH_DATA_DESTRUCTOR_DEFAULT);
    dispatch_semaphore_t settled = dispatch_semaphore_create(0);
    __block bool sent = false;
    nw_connection_send(connection, payload, NW_CONNECTION_DEFAULT_MESSAGE_CONTEXT,
                       false,
                       ^(nw_error_t error) {
        sent = (error == nullptr);
        dispatch_semaphore_signal(settled);
    });
    if (dispatch_semaphore_wait(settled, vexTlsDeadline(timeoutMs)) != 0) {
        nw_connection_cancel(connection);
        return false;
    }
    return sent;
}

static void vexTlsArmRead(VexCoreTlsSession *session) {
    if (session.readArmed || session.readFailed) {
        return;
    }
    session.readArmed = true;
    session.readReady = false;
    session.readOffset = 0u;
    session.readLength = 0u;
    session.readSettled = dispatch_semaphore_create(0);
    nw_connection_receive(session.connection, 1u, VEX_TLS_READ_BYTES,
        ^(dispatch_data_t content, nw_content_context_t context, bool is_complete,
          nw_error_t error) {
            (void) context;
            session.readArmed = false;
            if (error == nullptr && content != nullptr) {
                __block bytes got = 0u;
                dispatch_data_apply(content, ^bool(dispatch_data_t region, size_t offset,
                                                   const void *buffer, size_t size) {
                    (void) region;
                    if (offset + size > VEX_TLS_READ_BYTES) {
                        return false;
                    }
                    memcpy(session.readBytes + offset, buffer, size);
                    got = offset + size;
                    return true;
                });
                session.readLength = got;
                session.readReady = got > 0u;
                if (got == 0u && is_complete) {
                    session.readFailed = true;
                }
            } else {
                session.readFailed = true;
            }
            dispatch_semaphore_signal(session.readSettled);
        });
}

static bool vexTlsAwaitRead(VexCoreTlsSession *session, u32 budgetMs) {
    if (session.readOffset < session.readLength) {
        return true;
    }
    if (session.readFailed) {
        return false;
    }
    vexTlsArmRead(session);
    dispatch_semaphore_t settled = session.readSettled;
    if (settled == nil) {
        return false;
    }
    if (dispatch_semaphore_wait(settled, vexTlsDeadline(budgetMs)) != 0) {
        return false;
    }
    return session.readOffset < session.readLength;
}

static VexCoreTlsSession *vexTlsSession(u64 connHandle) {
    if (connHandle == 0u) {
        return nullptr;
    }
    TlsAppleConn *conn = (TlsAppleConn *) (uintptr_t) connHandle;
    if ((*conn).opaque == nullptr || (*conn).backend != VEX_TLS_BACKEND_APPLE) {
        return nullptr;
    }
    return (__bridge VexCoreTlsSession *) (*conn).opaque;
}

u64 tls_apple_connect(string host, i32 port) {
    if (host.ptr == nullptr || host.len == 0u || port <= 0 || port > 65535) {
        return 0u;
    }
    const char *hostC = vex_str_cstr(vex_ctx_temp(), host);
    u64 handle = 0u;
    @autoreleasepool {
        utf8 service[16];
        snprintf(service, sizeof(service), "%d", port);
        nw_endpoint_t endpoint = nw_endpoint_create_host(hostC, service);
        if (endpoint == nullptr) {
            return 0u;
        }
        nw_parameters_t parameters = nw_parameters_create_secure_tcp(
            NW_PARAMETERS_DEFAULT_CONFIGURATION, NW_PARAMETERS_DEFAULT_CONFIGURATION);
        if (parameters == nullptr) {
            return 0u;
        }
        nw_connection_t connection = nw_connection_create(endpoint, parameters);
        if (connection == nullptr) {
            return 0u;
        }
        VexCoreTlsSession *session = [[VexCoreTlsSession alloc] init];
        session.connection = connection;
        session.queue = dispatch_queue_create("vex.core.tls.apple", DISPATCH_QUEUE_SERIAL);
        session.budgetMs = VEX_TLS_IO_TIMEOUT_MS;
        session.readArmed = false;
        session.readReady = false;
        session.readFailed = false;
        session.readBytes = (u8 *) calloc(1u, VEX_TLS_READ_BYTES);
        if (session.readBytes == nullptr) {
            nw_connection_cancel(connection);
            return 0u;
        }
        if (!vexTlsWaitForReady(connection, session.queue, VEX_TLS_CONNECT_TIMEOUT_MS)) {
            nw_connection_cancel(connection);
            return 0u;
        }
        TlsAppleConn *conn = (TlsAppleConn *) calloc(1u, sizeof(TlsAppleConn));
        if (conn == nullptr) {
            nw_connection_cancel(connection);
            return 0u;
        }
        (*conn).backend = VEX_TLS_BACKEND_APPLE;
        (*conn).opaque = (void *) session;
        s_lastBackend = VEX_TLS_BACKEND_APPLE;
        handle = (u64) (uintptr_t) conn;
    }
    return handle;
}

bool tls_apple_send(u64 connHandle, VexSlice_u8 buf, bytes offset, bytes len) {
    VexCoreTlsSession *session = vexTlsSession(connHandle);
    if (session == nullptr) {
        return false;
    }
    if (len == 0u) {
        return true;
    }
    if (buf.ptr == nullptr || offset + len > buf.len) {
        return false;
    }
    @autoreleasepool {
        return vexTlsSendBounded(session.connection, buf.ptr + offset, len, session.budgetMs);
    }
}

i64 tls_apple_recv(u64 connHandle, VexSlice_u8 buf, bytes offset, bytes cap) {
    VexCoreTlsSession *session = vexTlsSession(connHandle);
    if (session == nullptr || buf.ptr == nullptr || cap == 0u || offset + cap > buf.len) {
        return -1;
    }
    @autoreleasepool {
        if (!vexTlsAwaitRead(session, session.budgetMs)) {
            return -1;
        }
        bytes available = session.readLength - session.readOffset;
        bytes copy = available < cap ? available : cap;
        memcpy(buf.ptr + offset, session.readBytes + session.readOffset, copy);
        session.readOffset += copy;
        if (session.readOffset == session.readLength) {
            session.readReady = false;
            session.readOffset = 0u;
            session.readLength = 0u;
        }
        return (i64) copy;
    }
}

fn tls_apple_close(u64 connHandle) {
    if (connHandle == 0u) {
        return;
    }
    TlsAppleConn *conn = (TlsAppleConn *) (uintptr_t) connHandle;
    @autoreleasepool {
        if ((*conn).opaque != nullptr) {
            VexCoreTlsSession *session = (VexCoreTlsSession *) (*conn).opaque;
            if (session.connection != nullptr) {
                nw_connection_cancel(session.connection);
            }
            [session release];
            (*conn).opaque = nullptr;
        }
    }
    (*conn).opaque = nullptr;
    (*conn).backend = VEX_TLS_BACKEND_NONE;
    free(conn);
}

bool tls_apple_readable(u64 connHandle, u32 budgetMs) {
    VexCoreTlsSession *session = vexTlsSession(connHandle);
    if (session == nullptr) {
        return false;
    }
    u32 budget = budgetMs == 0u ? session.budgetMs : budgetMs;
    @autoreleasepool {
        return vexTlsAwaitRead(session, budget);
    }
}

fn tls_apple_set_budget(u64 connHandle, u32 timeoutMs) {
    VexCoreTlsSession *session = vexTlsSession(connHandle);
    if (session == nullptr) {
        return;
    }
    session.budgetMs = timeoutMs == 0u ? VEX_TLS_IO_TIMEOUT_MS : timeoutMs;
}

u32 tls_apple_get_budget(u64 connHandle) {
    VexCoreTlsSession *session = vexTlsSession(connHandle);
    return session == nullptr ? 0u : session.budgetMs;
}

i32 tls_apple_backend(void) {
    return s_lastBackend;
}
