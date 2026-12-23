// getaddrinfo for the player's sockets. The proxy resolves the names, so each gets an address of its own here
// from 198.18.0.0/15 (kept for tests by RFC 2544), and a dotted address stays as it is.
#include "sockets.h"

void *malloc(unsigned long);
void free(void *);
void *memset(void *, int, unsigned long);
void *memcpy(void *, const void *, unsigned long);
int strcmp(const char *, const char *);
unsigned long strlen(const char *);

enum { AF_INET = 2, EAI_NONAME = 8, MAX_NAMES = 4096 };

typedef struct Info {
  int flags, family, type, proto;
  unsigned len;
  char *canon;
  Address *addr;
  struct Info *next;
} Info;

static char *names[MAX_NAMES];
static int name_count;

static _Bool parse_dotted(const char *text, uint8_t ip[4]) {
  for (int i = 0; i < 4; i++) {
    int value = 0, digits = 0;
    while (*text >= '0' && *text <= '9' && digits < 4) {
      value = value * 10 + *text++ - '0';
      digits++;
    }
    if (!digits || value > 255 || *text++ != (i < 3 ? '.' : 0)) {
      return 0;
    }
    ip[i] = value;
  }
  return 1;
}

static _Bool resolve(const char *host, uint8_t ip[4]) {
  if (parse_dotted(host, ip)) {
    return 1;
  }
  if (!strcmp(host, "localhost")) {
    ip[0] = 127;
    ip[1] = ip[2] = 0;
    ip[3] = 1;
    return 1;
  }
  int i = 0;
  while (i < name_count && strcmp(names[i], host)) {
    i++;
  }
  if (i == name_count) {
    if (i == MAX_NAMES) {
      return 0;
    }
    unsigned long size = strlen(host) + 1;
    memcpy(names[name_count++] = malloc(size), host, size);
  }
  i++;
  ip[0] = 198;
  ip[1] = 18;
  ip[2] = i >> 8;
  ip[3] = i;
  return 1;
}

int getaddrinfo(const char *host, const char *service, const Info *hints, Info **result) {
  *result = 0;
  uint8_t ip[4] = {0};
  if ((hints && hints->family && hints->family != AF_INET) || (host && (!*host || !resolve(host, ip)))) {
    return EAI_NONAME;
  }

  struct {
    Info info;
    Address address;
  } *found = malloc(sizeof *found);

  memset(found, 0, sizeof *found);
  int port = 0;
  for (; service && *service >= '0' && *service <= '9'; service++) {
    port = port * 10 + *service - '0';
  }
  found->address = (Address){.len = 16, .family = AF_INET, .port = {port >> 8, port}};
  memcpy(found->address.ip, ip, 4);
  found->info = (Info){.family = AF_INET,
                       .type = hints ? hints->type : 1,
                       .proto = hints ? hints->proto : 6,
                       .len = 16,
                       .addr = &found->address};
  *result = &found->info;
  return 0;
}

void freeaddrinfo(Info *info) {
  while (info) {
    Info *next = info->next;
    free(info);
    info = next;
  }
}
