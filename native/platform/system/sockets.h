// The player's TCP connections: what the files beside this one, and the background threads, share.
//
// A page cannot open a TCP connection, so the host (src/player/host/network/sockets.ts, o.socketProxy) names
// a WebSocket server that passes the bytes on to host:port (websockify or scripts/socket-proxy.ts). Without
// one, connections are refused, as on a machine whose network does not let them through.
//
// Connecting takes time, which the player gives a thread: background_threads.c opens the connection, runs
// that thread once it is known how it went, and connect() then takes it over. After that nothing blocks.
#pragma once
#include <stdint.h>

#define IMPORT(name) __attribute__((import_module("env"), import_name(name)))

enum { SOCK_CONNECTING, SOCK_OPEN, SOCK_REFUSED, SOCK_CLOSED };

IMPORT("host_sock_open") int host_sock_open(const char *host, int port, int tls);  // 0: no way there
IMPORT("host_sock_state") int host_sock_state(int id);
// bytes waiting; -1: none, and the other side has closed
IMPORT("host_sock_avail") int host_sock_avail(int id);
IMPORT("host_sock_send") int host_sock_send(int id, const void *data, int size);  // bytes taken; -1: closed
IMPORT("host_sock_recv") int host_sock_recv(int id, void *data, int size);
IMPORT("host_sock_close") void host_sock_close(int id);

// sockets.c. An id of 0 is no connection
int reflashed_sock_open(const char *host, int port, int tls);
_Bool reflashed_sock_pending(int id);
// Whether what is waited for (the connection, or data) is still to come
_Bool reflashed_sock_waiting(int id, _Bool until_open);
void reflashed_sock_drop(int id);

// The connection that the next connect() takes over
void reflashed_sock_take(int id);
int reflashed_sock_left(void);

// Darwin's sockaddr_in
typedef struct {
  uint8_t len, family, port[2], ip[4], zero[8];
} Address;
