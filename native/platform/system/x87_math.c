/* The maths of Adobe's 32-bit Flash Player, digit for digit. Its avmplus (platform/win32/MathUtilsWin.cpp)
 * computes exp, pow, log, atan2, asin and acos with x87 instructions (53-bit precision control), whose
 * results differ in the last digits from a C library's: Math.pow(2, 0.5) is 1.414213562373095 there,
 * not 1.4142135623730951. Here each x87 instruction is a sum of two doubles, rounded to 64 bits and then to
 * 53 as the chip does it. */
#define fabs __builtin_fabs
#define rint __builtin_rint
#define copysign __builtin_copysign
#define INF __builtin_inf()

typedef struct {
  double h, l;
} dd;

#include "x87_tables.h"
double scalbn(double, int);
double log(double);

static inline dd two_sum(double a, double b) {
  double s = a + b, t = s - a;
  return (dd){s, (a - (s - t)) + (b - t)};
}

static inline dd quick(double a, double b) {
  double s = a + b;
  return (dd){s, b - (s - a)};
}

static inline dd two_mul(double a, double b) {
  double p = a * b, t = 134217729.0 * a, ah = t - (t - a), al = a - ah;
  t = 134217729.0 * b;
  double bh = t - (t - b), bl = b - bh;
  return (dd){p, ((ah * bh - p) + ah * bl + al * bh) + al * bl};
}

static inline dd add(dd a, dd b) {
  dd s = two_sum(a.h, b.h), t = two_sum(a.l, b.l);
  s = quick(s.h, s.l + t.h);
  return quick(s.h, s.l + t.l);
}

static inline dd mul(dd a, dd b) {
  dd p = two_mul(a.h, b.h);
  return quick(p.h, p.l + a.h * b.l + a.l * b.h);
}

static inline dd divd(dd a, dd b) {
  double q = a.h / b.h;
  dd r = two_mul(q, b.h);
  double e = ((a.h - r.h) - r.l + a.l - q * b.l) / b.h;
  return quick(q, e);
}

/* An 80-bit register's 64 bits, then the 53 of the double it is stored to */
static double store(dd v) {
  if (!v.h || !(fabs(v.h) < 1e290) || fabs(v.h) < 1e-280) {
    return v.h + v.l;
  }

  union {
    double d;
    unsigned long long u;
  } x = {v.h};

  x.u &= 0x7ff0000000000000ull;
  double q = x.d * 0x1p-63;
  return v.h + rint(v.l / q) * q;
}

/* 2^(k/64) * (1 + e) - 1 for f = k/64 + small, given small * ln 2 as g */
static dd expm1_core(dd g) {
  double x = g.h;
  dd s = two_mul(x, x);
  s.h *= 0.5;
  s.l = s.l * 0.5 + x * g.l;
  double t = x * x * x * (1 / 6. + x * (1 / 24. + x * (1 / 120. + x * (1 / 720. + x / 5040.))));
  return add(add(g, s), quick(t, 0));
}

static double f2xm1(double f) {
  int k = (int)rint(f * 64);
  dd e = expm1_core(mul(LN2, (dd){f - k / 64., 0}));
  if (k) {
    dd t = EXP2[k + 32];
    e = add(add(t, (dd){-1, 0}), mul(t, e));
  }
  return store(e);
}

/* ln m as a sum: a double's worth from the library, then one correction by m * e^-y - 1 */
static dd ln_dd(double x, int *exp) {
  union {
    double d;
    unsigned long long u;
  } v = {x};

  int e = 0;
  if (x < 0x1p-1022) {
    v.d *= 0x1p54;
    e = -54;
  }
  e += (int)(v.u >> 52) - 1023;
  v.u = (v.u & 0xfffffffffffffull) | 0x3ff0000000000000ull;
  if (v.d > 1.4142135623730951) {
    v.d *= 0.5;
    e++;
  }
  *exp = e;
  if (v.d == 1) {
    return (dd){0, 0};
  }
  double y = log(v.d);
  int k = (int)rint(-y * INVLN2.h * 64);
  dd a = expm1_core(
      add((dd){-y, 0}, mul((dd){LN2.h, LN2.l}, (dd){-k / 64., 0}))); /* e^-y = 2^(k/64) (1 + a) */
  if (k) {
    dd t = EXP2[k + 32];
    a = add(add(t, (dd){-1, 0}), mul(t, a));
  }
  dd d = add((dd){v.d - 1, 0}, mul((dd){v.d, 0}, a)); /* m e^-y - 1 */
  return add((dd){y, 0}, (dd){d.h - d.h * d.h * 0.5, d.l});
}

static double fscale(double v, double e) {
  return e > 2000 ? INF * v : e < -2200 ? 0 * v : scalbn(v, (int)e);
}

static double pow2(double t) { /* 2^t as expInternal and powInternal end */
  if (t != t) {
    return t;
  }
  double n = rint(t);
  if (fabs(t) > 1e9) {
    return t > 0 ? INF : 0;
  }
  return fscale(f2xm1(t - n) + 1, n);
}

double reflashed_x87_log(double x) {
  if (!(x > 0) || x == INF) {
    return x == 0 ? -INF : x == INF ? x : __builtin_nan("");
  }
  int e;
  dd l = ln_dd(x, &e);
  return store(e ? add(mul(LN2, (dd){e, 0}), l) : l);
}

double reflashed_x87_exp(double x) {
  if (x != x) {
    return x;
  }
  if (fabs(x) == INF) {
    return x > 0 ? x : 0;
  }
  if (fabs(x) > 1e4) {
    return x > 0 ? INF : 0;
  }
  dd t = mul((dd){INVLN2.h, rint(INVLN2.l * 0x1p63) * 0x1p-63}, (dd){x, 0}); /* fldl2e's 64 bits */
  return pow2(t.h + t.l);
}

double reflashed_x87_pow(double x, double y) { /* powInternal */
  if (x != x || y != y || x < 0) {
    return __builtin_nan("");
  }
  double l;
  if (x == 0) {
    l = -INF;
  } else if (x == INF) {
    l = INF;
  } else {
    int e;
    dd n = ln_dd(x, &e);
    l = store(add((dd){e, 0}, mul(INVLN2, n)));
  }
  return pow2(l * y);
}

double reflashed_x87_atan2(double y, double x) {
  double ax = fabs(x), ay = fabs(y);
  if (x != x || y != y) {
    return x + y;
  }
  _Bool neg = __builtin_signbit(x), swap = ay > ax;
  dd r;
  if (ay == 0) {
    r = (dd){0, 0};
  } else if (ax == INF || ay == INF) {
    r = ax == ay ? ATAN[64] : (dd){0, 0};
  } else {
    double n = swap ? ax : ay, d = swap ? ay : ax;
    if (d > 0x1p900) {
      n *= 0x1p-60;
      d *= 0x1p-60;
    } else if (d < 0x1p-900) {
      n *= 0x1p100;
      d *= 0x1p100;
    }
    double q = n / d;
    int k = (int)rint(q * 64);
    double c = k / 64.;
    /* atan(n/d) = atan(c) + atan((n - c d) / (d + c n)) */
    dd cn = two_mul(c, n), cd = two_mul(c, d);
    dd u = divd(k ? add((dd){n, 0}, (dd){-cd.h, -cd.l}) : (dd){n, 0}, k ? add((dd){d, 0}, cn) : (dd){d, 0});
    double z = u.h * u.h, t = u.h * z * (-1 / 3. + z * (1 / 5. + z * (-1 / 7. + z / 9.)));
    r = add(u, quick(t, 0));
    if (k) {
      r = add(ATAN[k], r);
    }
  }
  if (swap) {
    r = add(PI_2, (dd){-r.h, -r.l});
  }
  if (neg) {
    r = add(PI, (dd){-r.h, -r.l});
  }
  return copysign(store(r), y);
}

double reflashed_x87_atan(double x) {
  return reflashed_x87_atan2(x, 1);
}

double reflashed_x87_asin(double x) {
  return reflashed_x87_atan2(x, __builtin_sqrt(1 - x * x));
}

double reflashed_x87_acos(double x) {
  return reflashed_x87_atan2(__builtin_sqrt(1 - x * x), x);
}
