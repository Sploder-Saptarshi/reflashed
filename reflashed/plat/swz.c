/* Signed Flex libraries (.swz). A URLRequest with a digest asks Flash Player for a library signed by Adobe: a
 * PKCS #7 message with the SWF inside. The player checks the SWF's SHA-256 against the digest and gives the
 * movie the SWF, or no bytes at all when they differ. AIR kept the request and the reading, but not the
 * unwrapping, so the movie always got no bytes and Flex applications with "runtime shared libraries" stopped
 * with error #2100. tools/air/irpatch.txt renames AIR's StreamClose. The signer's certificate is not looked
 * at: the movie itself names the digest it wants. */
#include <stdint.h>
#include <stddef.h>
extern void *malloc(size_t);
extern void free(void *);
extern int memcmp(const void *, const void *, size_t);
typedef struct Buffer Buffer;

struct Buffer {
  struct {
    uint32_t (*available)(Buffer *);
    void (*read)(Buffer *, void *, uint32_t);
  } *vt;
};

extern void air_orig_DataURLStream_StreamClose(char *);
extern void _ZN7avmplus15URLStreamBuffer5WriteEPKhj(Buffer *, const uint8_t *, uint32_t);
extern void _Z16CalcSHA256DigestPKvjPh(const void *, uint32_t, uint8_t *);

enum {
  CLOSING = 44,
  DIGEST = 56,
  CACHED = 60,
  STREAM = 84,
  BUFFER = 40
}; /* DataURLStream; URLStreamObject's buffer */

#define P(o, n) (*(char **)((o) + (n)))

/* one DER element at *p: its tag, *p moved to its content, *n the content's length; 0: malformed */
static int der(const uint8_t **p, const uint8_t *end, uint32_t *n) {
  if (end - *p < 2) {
    return 0;
  }
  int tag = *(*p)++;
  uint32_t len = *(*p)++;
  if (len & 0x80) {
    int k = len & 0x7f;
    len = 0;
    if (k > 4 || end - *p < k) {
      return 0;
    }
    while (k--) {
      len = len << 8 | *(*p)++;
    }
  }
  if (len > (uint32_t)(end - *p)) {
    return 0;
  }
  *n = len;
  return tag;
}

/* ContentInfo { signedData, [0] SignedData { version, algorithms, ContentInfo { data, [0] OCTET STRING } ...
 * } } */
static const uint8_t *content(const uint8_t *p, uint32_t size, uint32_t *n) {
  const uint8_t *end = p + size;
  static const uint8_t path[] = {0x30, 0x06, 0xa0, 0x30, 0x02,
                                 0x31, 0x30, 0x06, 0xa0, 0x04}; /* a primitive or 0x31 is stepped over */
  for (unsigned i = 0; i < sizeof path; i++) {
    if (der(&p, end, n) != path[i]) {
      return NULL;
    }
    if (path[i] == 0x06 || path[i] == 0x02 || path[i] == 0x31) {
      p += *n;
    }
  }
  return p;
}

void _ZN7avmplus13DataURLStream11StreamCloseEv(char *s) {
  char *digest = P(s, DIGEST), *stream = P(s, STREAM);
  Buffer *b = stream ? (Buffer *)P(stream, BUFFER) : NULL;
  if (digest && !P(s, CACHED) && !s[CLOSING] && b) {
    uint32_t size = b->vt->available(b), n = 0;
    uint8_t *d = size ? malloc(size) : NULL, sum[32];
    if (d) {
      b->vt->read(b, d, size);
      const uint8_t *c = content(d, size, &n);
      if (c) {
        _Z16CalcSHA256DigestPKvjPh(c, n, sum);
        if (!memcmp(sum, digest, 32)) {
          P(s, DIGEST) = NULL;
          _ZN7avmplus15URLStreamBuffer5WriteEPKhj(b, c, n);
        }
      }
      free(d);
    }
  }
  air_orig_DataURLStream_StreamClose(s);
}
