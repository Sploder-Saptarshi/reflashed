// The BSD socket calls that AIR's PlatformPrimitiveSocketTCP makes (Socket, XMLSocket, SecureSocket, the
// socket policy files), with Darwin's values, over the connections of sockets.h.
#include "sockets.h"

int *__error(void);
void *memset(void *, int, unsigned long);
void *memcpy(void *, const void *, unsigned long);

enum { AF_INET = 2, SOCK_STREAM = 1, SHUT_RDWR = 2 };

// errno
enum {
  EMFILE = 24,
  EPIPE = 32,
  EAGAIN = 35,
  ENOTSOCK = 38,
  EPROTONOSUPPORT = 43,
  ENOTCONN = 57,
  ECONNREFUSED = 61,
};

// the descriptors: past the files' (file_descriptors.c)
enum { BASE = 1024, MAX = 1024 };

static struct {
  _Bool used;
  int id;
  Address peer;
} socks[MAX];

static int opened;  // the connection the next connect() takes over

static int fail(int error) {
  *__error() = error;
  return -1;
}

static int slot(int fd) {
  fd -= BASE;
  return fd >= 0 && fd < MAX && socks[fd].used ? fd : -1;
}

int reflashed_sock_open(const char *host, int port, int tls) {
  return host ? host_sock_open(host, port, tls) : 0;
}

_Bool reflashed_sock_waiting(int id, _Bool until_open) {
  return until_open ? host_sock_state(id) == SOCK_CONNECTING : host_sock_avail(id) == 0;
}

_Bool reflashed_sock_pending(int id) {
  return id && host_sock_state(id) == SOCK_CONNECTING;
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

// no UDP, no IPv6
int socket(int family, int type, int protocol) {
  (void)protocol;
  if (family != AF_INET || type != SOCK_STREAM) {
    return fail(EPROTONOSUPPORT);
  }
  for (int i = 0; i < MAX; i++) {
    if (!socks[i].used) {
      memset(&socks[i], 0, sizeof socks[i]);
      socks[i].used = 1;
      return BASE + i;
    }
  }
  return fail(EMFILE);
}

int connect_(int fd, const Address *address, unsigned size) __asm__("_connect");

int connect_(int fd, const Address *address, unsigned size) {
  int s = slot(fd), id = reflashed_sock_left();
  (void)size;
  if (s < 0) {
    reflashed_sock_drop(id);
    return fail(ENOTSOCK);
  }
  if (!id || host_sock_state(id) == SOCK_REFUSED) {
    reflashed_sock_drop(id);
    return fail(ECONNREFUSED);
  }
  socks[s].id = id;
  socks[s].peer = *address;
  return 0;
}

long send_(int fd, const void *data, unsigned long size, int flags) __asm__("_send");

long send_(int fd, const void *data, unsigned long size, int flags) {
  int s = slot(fd);
  (void)flags;
  if (s < 0 || !socks[s].id) {
    return fail(s < 0 ? ENOTSOCK : ENOTCONN);
  }
  int sent = host_sock_send(socks[s].id, data, (int)size);
  if (sent < 0) {
    return fail(EPIPE);
  }
  return !sent && size ? fail(EAGAIN) : sent;
}

long recv_(int fd, void *data, unsigned long size, int flags) __asm__("_recv");

long recv_(int fd, void *data, unsigned long size, int flags) {
  int s = slot(fd);
  (void)flags;
  if (s < 0 || !socks[s].id) {
    return fail(s < 0 ? ENOTSOCK : ENOTCONN);
  }
  int available = host_sock_avail(socks[s].id);
  if (available < 0) {
    return 0;
  }
  return available ? host_sock_recv(socks[s].id, data, (int)size) : fail(EAGAIN);
}

int select_(int count, unsigned *read, unsigned *write, unsigned *failed, void *timeout) __asm__("_select");

int select_(int count, unsigned *read, unsigned *write, unsigned *failed, void *timeout) {
  int ready = 0;
  (void)timeout;
  for (int fd = 0; fd < count; fd++) {
    unsigned bit = 1u << (fd & 31);
    int word = fd >> 5, s = slot(fd), id = s < 0 ? 0 : socks[s].id;
    if (read && read[word] & bit) {
      if (id && host_sock_avail(id)) {
        ready++;
      } else {
        read[word] &= ~bit;
      }
    }
    if (write && write[word] & bit) {
      if (id && host_sock_state(id) == SOCK_OPEN) {
        ready++;
      } else {
        write[word] &= ~bit;
      }
    }
    if (failed) {
      failed[word] &= ~bit;
    }
  }
  return ready;
}

static int get_name(int fd, void *address, unsigned *size, _Bool peer) {
  int s = slot(fd);
  if (s < 0) {
    return fail(ENOTSOCK);
  }
  if (!socks[s].id) {
    return fail(ENOTCONN);
  }
  Address mine = {.len = 16, .family = AF_INET, .port = {(49152 + s) >> 8, s}, .ip = {127, 0, 0, 1}};
  memcpy(address, peer ? &socks[s].peer : &mine, *size < sizeof mine ? *size : sizeof mine);
  *size = sizeof mine;
  return 0;
}

int getsockname_(int fd, void *address, unsigned *size) __asm__("_getsockname");

int getsockname_(int fd, void *address, unsigned *size) {
  return get_name(fd, address, size, 0);
}

int getpeername_(int fd, void *address, unsigned *size) __asm__("_getpeername");

int getpeername_(int fd, void *address, unsigned *size) {
  return get_name(fd, address, size, 1);
}

int setsockopt(int fd, int level, int option, const void *value, unsigned size) {
  (void)level;
  (void)option;
  (void)value;
  (void)size;
  return slot(fd) < 0 ? fail(ENOTSOCK) : 0;
}

int getsockopt(int fd, int level, int option, void *value, unsigned *size) {
  (void)level;
  (void)option;
  if (slot(fd) < 0) {
    return fail(ENOTSOCK);
  }
  memset(value, 0, *size);
  return 0;
}

// FIONBIO: they never block
int ioctl(int fd, unsigned long request, ...) {
  (void)request;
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
  shutdown(fd, SHUT_RDWR);
  socks[s].used = 0;
  return 1;
}

long sendto_(int fd, const void *data, unsigned long size, int flags, const void *address,
             unsigned address_size) __asm__("_sendto");

long sendto_(int fd, const void *data, unsigned long size, int flags, const void *address,
             unsigned address_size) {
  (void)address;
  (void)address_size;
  return send_(fd, data, size, flags);
}

long recvfrom_(int fd, void *data, unsigned long size, int flags, void *address,
               unsigned *address_size) __asm__("_recvfrom");

long recvfrom_(int fd, void *data, unsigned long size, int flags, void *address, unsigned *address_size) {
  if (address && address_size) {
    get_name(fd, address, address_size, 1);
  }
  return recv_(fd, data, size, flags);
}
