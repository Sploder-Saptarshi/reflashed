// The player's TCP sockets (Socket, XMLSocket, SecureSocket, NetConnection's RTMP, the socket policy files)
// over WebSockets. A page cannot open a TCP connection, so the host (src/player/host/network/sockets.ts,
// o.socketProxy) names a WebSocket server that passes the bytes on to host:port (websockify or
// scripts/socket-proxy.ts). Without one, connections are refused, as on a machine whose network does not let
// them through. These are the BSD calls AIR's PlatformPrimitiveSocketTCP makes, with Darwin's values.
// Connecting takes time, which the player gives a thread: background_threads.c opens the connection
// (reflashed_sock_open), runs that thread once it is known how it went, and connect() then takes it over.
// Everything after that is non-blocking.
#include <stddef.h>
#include <stdint.h>
#include "../../air-names.h"
#define IMPORT(n) __attribute__((import_module("env"), import_name(n)))
IMPORT("host_sock_open") int host_sock_open(const char *host, int port, int tls);  // 0: no way there
// 0 connecting, 1 open, 2 refused, 3 closed again
IMPORT("host_sock_state") int host_sock_state(int id);
// bytes waiting; -1: none, and the other side has closed
IMPORT("host_sock_avail") int host_sock_avail(int id);
IMPORT("host_sock_send") int host_sock_send(int id, const void *p, int n);  // bytes taken; -1: closed
IMPORT("host_sock_recv") int host_sock_recv(int id, void *p, int n);
IMPORT("host_sock_close") void host_sock_close(int id);
int *__error(void);
void *malloc(unsigned long);
void free(void *);
void *memset(void *, int, unsigned long);
void *memcpy(void *, const void *, unsigned long);
int strcmp(const char *, const char *);
unsigned long strlen(const char *);

enum {
  EAGAIN = 35,
  ENOTSOCK = 38,
  EPROTONOSUPPORT = 43,
  ECONNREFUSED = 61,
  ENOTCONN = 57,
  EPIPE = 32,
  EAI_NONAME = 8
};

// the descriptors: past the files' (file_descriptors.c)
enum { BASE = 1024, MAX = 1024 };

typedef uint8_t u8;

typedef struct {
  u8 len, family, port[2], ip[4], zero[8];
} Addr;

typedef struct Info {
  int flags, family, type, proto;
  unsigned len;
  char *canon;
  Addr *addr;
  struct Info *next;
} Info;

static struct {
  _Bool used, bound;
  int id;
  Addr peer;
} socks[MAX];

static int opened;  // the connection the next connect() takes over

static int fail(int e) {
  *__error() = e;
  return -1;
}

static int slot(int fd) {
  fd -= BASE;
  return fd >= 0 && fd < MAX && socks[fd].used ? fd : -1;
}

int reflashed_sock_open(const char *host, int port, int tls) {
  return host ? host_sock_open(host, port, tls) : 0;
}

_Bool reflashed_sock_waiting(int id, _Bool open) {
  return open ? host_sock_state(id) == 0 : host_sock_avail(id) == 0;
}

_Bool reflashed_sock_pending(int id) {
  return id && host_sock_state(id) == 0;
}

void reflashed_sock_take(int id) {
  opened = id;
}

void reflashed_sock_drop(int id) {
  if (id) {
    host_sock_close(id);
  }
}

int reflashed_sock_left(void) {
  int id = opened;
  opened = 0;
  return id;
}

// ---- names: each gets an address of its own from 198.18.0.0/15 (kept for tests by RFC 2544), a dotted one
// its own
static char *names[4096];
static int nameCount;

static _Bool dotted(const char *s, u8 ip[4]) {
  for (int i = 0; i < 4; i++) {
    int v = 0, n = 0;
    while (*s >= '0' && *s <= '9' && n < 4) {
      v = v * 10 + *s++ - '0';
      n++;
    }
    if (!n || v > 255 || *s++ != (i < 3 ? '.' : 0)) {
      return 0;
    }
    ip[i] = v;
  }
  return 1;
}

static _Bool resolve(const char *host, u8 ip[4]) {
  if (dotted(host, ip)) {
    return 1;
  }
  if (!strcmp(host, "localhost")) {
    ip[0] = 127;
    ip[1] = ip[2] = 0;
    ip[3] = 1;
    return 1;
  }
  int i = 0;
  while (i < nameCount && strcmp(names[i], host)) {
    i++;
  }
  if (i == nameCount) {
    if (i == 4096) {
      return 0;
    }
    unsigned long n = strlen(host) + 1;
    memcpy(names[nameCount++] = malloc(n), host, n);
  }
  i++;
  ip[0] = 198;
  ip[1] = 18;
  ip[2] = i >> 8;
  ip[3] = i;
  return 1;
}

int getaddrinfo(const char *host, const char *serv, const Info *hints, Info **res) {
  *res = 0;
  u8 ip[4] = {0};
  if ((hints && hints->family && hints->family != 2) || (host && (!*host || !resolve(host, ip)))) {
    return EAI_NONAME;
  }

  struct {
    Info i;
    Addr a;
  } *r = malloc(sizeof *r);

  memset(r, 0, sizeof *r);
  int port = 0;
  for (; serv && *serv >= '0' && *serv <= '9'; serv++) {
    port = port * 10 + *serv - '0';
  }
  r->a = (Addr){.len = 16, .family = 2, .port = {port >> 8, port}};
  memcpy(r->a.ip, ip, 4);
  r->i = (Info){.family = 2,
                .type = hints ? hints->type : 1,
                .proto = hints ? hints->proto : 6,
                .len = 16,
                .addr = &r->a};
  *res = &r->i;
  return 0;
}

void freeaddrinfo(Info *a) {
  while (a) {
    Info *n = a->next;
    free(a);
    a = n;
  }
}

// ---- the calls
int socket(int d, int t, int p) {
  // no UDP, no IPv6
  (void)p;
  if (d != 2 || t != 1) {
    return fail(EPROTONOSUPPORT);
  }
  for (int i = 0; i < MAX; i++) {
    if (!socks[i].used) {
      memset(&socks[i], 0, sizeof socks[i]);
      socks[i].used = 1;
      return BASE + i;
    }
  }
  return fail(24);
}

int connect_(int fd, const Addr *a, unsigned n) __asm__("_connect");

int connect_(int fd, const Addr *a, unsigned n) {
  int s = slot(fd), id = reflashed_sock_left();
  (void)n;
  if (s < 0) {
    reflashed_sock_drop(id);
    return fail(ENOTSOCK);
  }
  if (!id || host_sock_state(id) == 2) {
    reflashed_sock_drop(id);
    return fail(ECONNREFUSED);
  }
  socks[s].id = id;
  socks[s].peer = *a;
  return 0;
}

long send_(int fd, const void *b, unsigned long n, int f) __asm__("_send");

long send_(int fd, const void *b, unsigned long n, int f) {
  int s = slot(fd);
  (void)f;
  if (s < 0 || !socks[s].id) {
    return fail(s < 0 ? ENOTSOCK : ENOTCONN);
  }
  int k = host_sock_send(socks[s].id, b, (int)n);
  return k < 0 ? fail(EPIPE) : !k && n ? fail(EAGAIN) : k;
}

long recv_(int fd, void *b, unsigned long n, int f) __asm__("_recv");

long recv_(int fd, void *b, unsigned long n, int f) {
  int s = slot(fd);
  (void)f;
  if (s < 0 || !socks[s].id) {
    return fail(s < 0 ? ENOTSOCK : ENOTCONN);
  }
  int k = host_sock_avail(socks[s].id);
  return k < 0 ? 0 : !k ? fail(EAGAIN) : host_sock_recv(socks[s].id, b, (int)n);
}

int select_(int n, unsigned *r, unsigned *w, unsigned *e, void *t) __asm__("_select");

int select_(int n, unsigned *r, unsigned *w, unsigned *e, void *t) {
  int any = 0;
  (void)t;
  for (int fd = 0; fd < n; fd++) {
    unsigned bit = 1u << (fd & 31);
    int k = fd >> 5, s = slot(fd), id = s < 0 ? 0 : socks[s].id;
    if (r && r[k] & bit) {
      if (id && host_sock_avail(id)) {
        any++;
      } else {
        r[k] &= ~bit;
      }
    }
    if (w && w[k] & bit) {
      if (id && host_sock_state(id) == 1) {
        any++;
      } else {
        w[k] &= ~bit;
      }
    }
    if (e) {
      e[k] &= ~bit;
    }
  }
  return any;
}

static int name(int fd, void *a, unsigned *n, _Bool peer) {
  int s = slot(fd);
  if (s < 0) {
    return fail(ENOTSOCK);
  }
  if (!socks[s].id) {
    return fail(ENOTCONN);
  }
  Addr mine = {.len = 16, .family = 2, .port = {(49152 + s) >> 8, s}, .ip = {127, 0, 0, 1}};
  memcpy(a, peer ? &socks[s].peer : &mine, *n < 16 ? *n : 16);
  *n = 16;
  return 0;
}

int getsockname_(int fd, void *a, unsigned *n) __asm__("_getsockname");

int getsockname_(int fd, void *a, unsigned *n) {
  return name(fd, a, n, 0);
}

int getpeername_(int fd, void *a, unsigned *n) __asm__("_getpeername");

int getpeername_(int fd, void *a, unsigned *n) {
  return name(fd, a, n, 1);
}

int setsockopt(int fd, int l, int o, const void *v, unsigned n) {
  (void)l;
  (void)o;
  (void)v;
  (void)n;
  return slot(fd) < 0 ? fail(ENOTSOCK) : 0;
}

int getsockopt(int fd, int l, int o, void *v, unsigned *n) {
  (void)l;
  (void)o;
  if (slot(fd) < 0) {
    return fail(ENOTSOCK);
  }
  memset(v, 0, *n);
  return 0;
}

// FIONBIO: they never block
int ioctl(int fd, unsigned long req, ...) {
  (void)req;
  return slot(fd) < 0 ? fail(ENOTSOCK) : 0;
}

int shutdown(int fd, int how) {
  int s = slot(fd);
  (void)how;
  if (s < 0) {
    return fail(ENOTSOCK);
  }
  if (socks[s].id) {
    host_sock_close(socks[s].id);
  }
  socks[s].id = 0;
  return 0;
}

// file_descriptors.c close()
_Bool reflashed_sock_close(int fd) {
  int s = slot(fd);
  if (s < 0) {
    return 0;
  }
  shutdown(fd, 2);
  socks[s].used = 0;
  return 1;
}

long sendto_(int s, const void *b, unsigned long n, int f, const void *a, unsigned l) __asm__("_sendto");

long sendto_(int s, const void *b, unsigned long n, int f, const void *a, unsigned l) {
  (void)a;
  (void)l;
  return send_(s, b, n, f);
}

long recvfrom_(int s, void *b, unsigned long n, int f, void *a, unsigned *l) __asm__("_recvfrom");

long recvfrom_(int s, void *b, unsigned long n, int f, void *a, unsigned *l) {
  if (a && l) {
    name(s, a, l, 1);
  }
  return recv_(s, b, n, f);
}

// SecureSocket: the proxy speaks TLS to the server (host_sock_open's tls), so what goes through here is plain
// data already. State 1 of PlatformSecureSocket (offset 960; 2 and 3 are its own TLS session's) sends and
// receives as PlatformSocket does
int PlatformSecureSocket_InitiateSSL(void *s, const char *host) {
  (void)host;
  *(int *)((char *)s + 960) = 1;
  return 0;
}

// ---- CTSSLSocket: NetConnection's socket (RTMP; its connect and receive wait on a thread, ThreadCoro.cpp).
// Field 1 holds the connection. Connect and receive are called when what they wait for is there, or when the
// thread is to stop
#define ID(s) (((int *)(s))[1])
void reflashed_coro_wait_sock(int id, _Bool open);  // background_threads.c

_Bool reflashed_sock_wait_connect(void *s, const char *host, int port, _Bool tls) {
  reflashed_sock_drop(ID(s));
  ID(s) = reflashed_sock_open(host, port, tls);
  if (!reflashed_sock_pending(ID(s))) {
    return 0;
  }
  reflashed_coro_wait_sock(ID(s), 1);
  return 1;
}

_Bool reflashed_sock_wait_recv(void *s) {
  if (!ID(s) || host_sock_avail(ID(s))) {
    return 0;
  }
  reflashed_coro_wait_sock(ID(s), 0);
  return 1;
}

_Bool CTSSLSocket_Connect(void *s, const char *host, int port, _Bool b) {
  (void)host;
  (void)port;
  (void)b;
  int st = ID(s) ? host_sock_state(ID(s)) : 2;
  if (st == 1 || st == 3) {
    return 1;
  }
  reflashed_sock_drop(ID(s));
  ID(s) = 0;
  return 0;
}

// SSLConnectionResult
int CTSSLSocket_ConnectSSL(void *s, const char *host, int port, _Bool b) {
  return CTSSLSocket_Connect(s, host, port, b) ? 10 : 0;
}

int CTSSLSocket_Receive(void *s, void *p, int n) {
  if (!ID(s)) {
    return -1;
  }
  int k = host_sock_avail(ID(s));
  return k < 0 ? -1 : k ? host_sock_recv(ID(s), p, n) : 0;
}

int CTSSLSocket_Send(void *s, const void *p, int n) {
  return ID(s) ? host_sock_send(ID(s), p, n) : -1;
}

_Bool CTSSLSocket_Close(void *s) {
  reflashed_sock_drop(ID(s));
  ID(s) = 0;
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
