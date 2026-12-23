// CSoundDecomp's resampling filter. AIR's iOS runtime compiles it out (an empty createFilter and a filter
// that returns the nearest sample), so sound that isn't at 44.1 kHz aliased; Flash Player on the desktop
// interpolates with a 32-tap Kaiser-windowed sinc, which this is (CSoundFilterBank::createFilter and
// CSoundDecomp::filter in FP35).
typedef __SIZE_TYPE__ size_t;
void *_ZN4MMgc9SystemNewEmNS_15FixedMallocOptsE(size_t n, int opts);
void _ZN4MMgc12SystemDeleteEPv(void *p);
void *memcpy(void *, const void *, size_t);
void *malloc(size_t);
double sin(double);
// armv7 iOS layout (doubles are 4-aligned): {vtable, position 4, index 12, 32 stereo samples 16, data 272,
// CSound* 276, bank 280, CorePlayer* 284}
typedef double double4 __attribute__((aligned(4)));

typedef struct {
  void *vt;
  double4 pos;
  int idx;
  float hist[64];
  void *data, *snd;
  float *bank;
  void *player;
} Decomp;

_Static_assert(sizeof(void *) != 4 || __builtin_offsetof(Decomp, player) == 284, "CSoundDecomp");

enum { TAPS = 32 };

static double sinc(double x) {
  return __builtin_fabs(x) < 1.8e-08 ? 1 : sin(x) / x;
}

static double kaiser(double x, double beta) {
  double h = beta * __builtin_sqrt(1 - x * x) / 2, sum = 1, u = 1, n = 1, sq;
  do {
    u = u * h / n;
    sq = u * u;
    sum += sq;
    n += 1;
  } while (sq > sum * 1e-21);
  return sum;
}

// kept for good, as Flash does
typedef struct Bank {
  double out, in;
  int phases;
  struct Bank *next;
  float k[];
} Bank;

static Bank *banks;

void _ZN12CSoundDecomp12createFilterEddi(Decomp *t, double out, double in, int phases) {
  Bank *b = banks;
  size_t n = (size_t)(phases + 1) * TAPS;
  while (b && (b->out != out || b->in != in || b->phases != phases)) {
    b = b->next;
  }
  if (!b) {
    b = malloc(sizeof *b + n * 4);
    b->out = out;
    b->in = in;
    b->phases = phases;
    b->next = banks;
    banks = b;
    double cut = out / in;
    if (cut > 1) {
      cut = 1;
    }
    float *k = b->k;
    for (double at = 0; at < 1; at += 1.0 / phases) {
      double sum = 0;
      for (int i = 0; i < TAPS; i++) {
        double x = i - 15 - at, v = sinc(x * cut * 3.14159265358979323846) * kaiser(x * 0.0625, 16);
        sum += v;
        k[i] = (float)v;
      }
      float g = (float)(1 / sum);
      for (int i = 0; i < TAPS; i++) {
        *k++ *= g;
      }
      if (k == b->k + n) {
        return;  // 1/phases isn't exact, so the last step can come round once more
      }
    }
    for (int i = 0; i < TAPS; i++) {
      *k++ = b->k[i];
    }
  }
  if (t->bank) {
    _ZN4MMgc12SystemDeleteEPv(t->bank);
  }
  t->bank = _ZN4MMgc9SystemNewEmNS_15FixedMallocOptsE(n * 4, 0);
  memcpy(t->bank, b->k, n * 4);
}

void _ZN12CSoundDecomp6filterEPKfRfS2_(Decomp *t, const float *k, float *l, float *r) {
  int i = t->idx & 31;
  if (!t->bank) {
    *l = t->hist[i * 2];
    *r = t->hist[i * 2 + 1];
    return;
  }
  float a = 0, b = 0;
  for (int n = 0; n < TAPS; n++, i = (i + 1) & 31) {
    a += t->hist[i * 2] * k[n];
    b += t->hist[i * 2 + 1] * k[n];
  }
  *l = a;
  *r = b;
}
