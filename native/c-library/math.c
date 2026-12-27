// <math.h>: the browser's Math, and what wasm has no instruction for.
#include "c_library.h"

IMPORT("m_sin") double m_sin(double);
IMPORT("m_cos") double m_cos(double);
IMPORT("m_tan") double m_tan(double);
IMPORT("m_asin") double m_asin(double);
IMPORT("m_acos") double m_acos(double);
IMPORT("m_atan") double m_atan(double);
IMPORT("m_log") double m_log(double);
IMPORT("m_fmod") double m_fmod(double, double);

double sin(double x) {
  return m_sin(x);
}

double cos(double x) {
  return m_cos(x);
}

double tan(double x) {
  return m_tan(x);
}

double asin(double x) {
  return m_asin(x);
}

double acos(double x) {
  return m_acos(x);
}

double atan(double x) {
  return m_atan(x);
}

double atan2(double y, double x) {
  return m_atan2(y, x);
}

double exp(double x) {
  return m_exp(x);
}

double log(double x) {
  return m_log(x);
}

double pow(double x, double y) {
  return m_pow(x, y);
}

double fmod(double x, double y) {
  // of whole numbers, which is most of what is asked for, without a call to the browser; -0 is not one
  if (x >= 1 && y >= 1 && x < 0x1p53 && y < 0x1p53) {
    uint64_t a = (uint64_t)x, b = (uint64_t)y;
    if ((double)a == x && (double)b == y) {
      return (double)(a % b);
    }
  }
  return m_fmod(x, y);
}

double frexp(double x, int *e) {
  union {
    double d;
    uint64_t u;
  } v = {x};

  int ex = (int)((v.u >> 52) & 0x7ff);
  if (ex == 0) {
    if (x == 0) {
      *e = 0;
      return x;
    }
    x *= 0x1p54;
    v.d = x;
    ex = (int)((v.u >> 52) & 0x7ff) - 54;
  } else if (ex == 0x7ff) {
    *e = 0;
    return x;
  }
  *e = ex - 1022;
  v.u = (v.u & ~(0x7ffull << 52)) | (1022ull << 52);
  return v.d;
}

double modf(double x, double *ip) {
  double t = __builtin_trunc(x);
  *ip = t;
  return (x == t) ? __builtin_copysign(0.0, x) : x - t;
}

// (wasm has no instruction for these, so clang turns __builtin_ldexp / __builtin_round into calls to the libc
// function itself: they are written out here)
double scalbn(double x, int e) {  // x * 2^e in steps that stay normal, as musl does

  union {
    double d;
    unsigned long long u;
  } p;

  if (e > 1023) {
    x *= 0x1p1023;
    e -= 1023;
    if (e > 1023) {
      x *= 0x1p1023;
      e -= 1023;
      if (e > 1023) {
        e = 1023;
      }
    }
  } else if (e < -1022) {
    x *= 0x1p-1022 * 0x1p53;
    e += 1022 - 53;
    if (e < -1022) {
      x *= 0x1p-1022 * 0x1p53;
      e += 1022 - 53;
      if (e < -1022) {
        e = -1022;
      }
    }
  }
  p.u = (unsigned long long)(0x3ff + e) << 52;
  return x * p.d;
}

double ldexp(double x, int e) {
  return scalbn(x, e);
}

long lrint(double x) {
  return (long)__builtin_rint(x);
}

long lrintf(float x) {
  return (long)__builtin_rintf(x);
}

// halves away from 0
float roundf(float x) {
  float t = __builtin_truncf(x);
  if (__builtin_fabsf(x - t) >= 0.5f) {
    t += __builtin_copysignf(1.0f, x);
  }
  return t;
}

double round(double x) {
  double t = __builtin_trunc(x);
  if (__builtin_fabs(x - t) >= 0.5) {
    t += __builtin_copysign(1.0, x);
  }
  return t;
}

double exp2(double x) {
  return m_pow(2, x);
}

float exp2f(float x) {
  return (float)m_pow(2, x);
}

float expf(float x) {
  return (float)m_exp(x);
}

float powf(float a, float b) {
  return (float)m_pow(a, b);
}

float atan2f(float y, float x) {
  return (float)m_atan2(y, x);
}

double __exp10(double x) {
  return m_pow(10, x);
}
