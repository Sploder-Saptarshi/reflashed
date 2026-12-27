// Sockets that are AIR's own classes: the TLS of a SecureSocket, and NetConnection's (RTMP). Over the
// connections of sockets.h.
#include "sockets.h"
#include "../../air_names.h"

// SecureSocket: the proxy speaks TLS to the server (host_sock_open's tls), so what goes through here is plain
// data already. State 1 of PlatformSecureSocket (offset 960; 2 and 3 are its own TLS session's) sends and
// receives as PlatformSocket does
int PlatformSecureSocket_InitiateSSL(void *socket, const char *host) {
  (void)host;
  *(int *)((char *)socket + 960) = 1;
  return 0;
}

// CTSSLSocket: NetConnection's socket (RTMP; its connect and receive wait on a thread, ThreadCoro.cpp).
// Field 1 holds the connection. Connect and receive are called when what they wait for is there, or when the
// thread is to stop
#define ID(socket) (((int *)(socket))[1])
void reflashed_coro_wait_sock(int id, _Bool until_open);  // background_threads.c

_Bool reflashed_sock_wait_connect(void *socket, const char *host, int port, _Bool tls) {
  reflashed_sock_drop(ID(socket));
  ID(socket) = reflashed_sock_open(host, port, tls);
  if (!reflashed_sock_pending(ID(socket))) {
    return 0;
  }
  reflashed_coro_wait_sock(ID(socket), 1);
  return 1;
}

_Bool reflashed_sock_wait_recv(void *socket) {
  if (!ID(socket) || host_sock_avail(ID(socket))) {
    return 0;
  }
  reflashed_coro_wait_sock(ID(socket), 0);
  return 1;
}

_Bool CTSSLSocket_Connect(void *socket, const char *host, int port, _Bool unused) {
  (void)host;
  (void)port;
  (void)unused;
  int state = ID(socket) ? host_sock_state(ID(socket)) : SOCK_REFUSED;
  if (state == SOCK_OPEN || state == SOCK_CLOSED) {
    return 1;
  }
  reflashed_sock_drop(ID(socket));
  ID(socket) = 0;
  return 0;
}

// SSLConnectionResult
int CTSSLSocket_ConnectSSL(void *socket, const char *host, int port, _Bool unused) {
  return CTSSLSocket_Connect(socket, host, port, unused) ? 10 : 0;
}

int CTSSLSocket_Receive(void *socket, void *data, int size) {
  if (!ID(socket)) {
    return -1;
  }
  int available = host_sock_avail(ID(socket));
  return available > 0 ? host_sock_recv(ID(socket), data, size) : available < 0 ? -1 : 0;
}

int CTSSLSocket_Send(void *socket, const void *data, int size) {
  return ID(socket) ? host_sock_send(ID(socket), data, size) : -1;
}

_Bool CTSSLSocket_Close(void *socket) {
  reflashed_sock_drop(ID(socket));
  ID(socket) = 0;
  return 1;
}

// for a NetConnection to localhost AIR first asks the local network for a proxy by UDP broadcast; there is
// none to hear
void FPADClient_broadcast(void *c, unsigned short a, const char *b, unsigned short d, int e) {
  (void)c;
  (void)a;
  (void)b;
  (void)d;
  (void)e;
}

void *FPADClient_getProxyInfo(void *c) {
  (void)c;
  return 0;
}

// AIR: only for SWF version 51 and up; Flash Player: always
_Bool PlatformSecureSocket_Supported(void) {
  return 1;
}
