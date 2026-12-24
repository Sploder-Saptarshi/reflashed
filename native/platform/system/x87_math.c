// The maths of Adobe's 32-bit Flash Player, digit for digit. Its avmplus (platform/win32/MathUtilsWin.cpp)
// computes exp, pow, log, atan2, asin and acos with x87 instructions (53-bit precision control), whose
// results differ in the last digits from a C library's: Math.pow(2, 0.5) is 1.414213562373095 there,
// not 1.4142135623730951. Here each x87 instruction is a sum of two doubles, rounded to 64 bits and then to
// 53 as the chip does it.
#include <stdint.h>

#define fabs __builtin_fabs
#define rint __builtin_rint
#define INFINITE __builtin_inf()
#define NOT_A_NUMBER __builtin_nan("")

double scalbn(double, int);
double log(double);

// ---- Sums of two doubles. The order of the operations matters: each recovers what the one before it rounded
// off

typedef struct {
  double high, low;
} DoubleDouble;

#include "x87_tables.h"

static inline DoubleDouble from_double(double value) {
  return (DoubleDouble){value, 0};
}

static inline DoubleDouble negate(DoubleDouble a) {
  return (DoubleDouble){-a.high, -a.low};
}

static inline DoubleDouble sum(double a, double b) {
  double rounded = a + b, b_part = rounded - a;
  return (DoubleDouble){rounded, (a - (rounded - b_part)) + (b - b_part)};
}

// Where |a| >= |b|
static inline DoubleDouble sum_ordered(double a, double b) {
  double rounded = a + b;
  return (DoubleDouble){rounded, b - (rounded - a)};
}

// The upper half of the digits (Dekker)
static inline double upper_half(double a) {
  double shifted = 134217729.0 * a;  // 2^27 + 1
  return shifted - (shifted - a);
}

static inline DoubleDouble product(double a, double b) {
  double rounded = a * b;
  double a1 = upper_half(a), a2 = a - a1;
  double b1 = upper_half(b), b2 = b - b1;
  return (DoubleDouble){rounded, ((a1 * b1 - rounded) + a1 * b2 + a2 * b1) + a2 * b2};
}

static inline DoubleDouble add(DoubleDouble a, DoubleDouble b) {
  DoubleDouble high = sum(a.high, b.high), low = sum(a.low, b.low);
  high = sum_ordered(high.high, high.low + low.high);
  return sum_ordered(high.high, high.low + low.low);
}

static inline DoubleDouble multiply(DoubleDouble a, DoubleDouble b) {
  DoubleDouble high = product(a.high, b.high);
  return sum_ordered(high.high, high.low + a.high * b.low + a.low * b.high);
}

static inline DoubleDouble divide(DoubleDouble a, DoubleDouble b) {
  double quotient = a.high / b.high;
  DoubleDouble back = product(quotient, b.high);
  double rest = ((a.high - back.high) - back.low + a.low - quotient * b.low) / b.high;
  return sum_ordered(quotient, rest);
}

typedef union {
  double value;
  uint64_t bits;
} DoubleBits;

enum { EXPONENT_SHIFT = 52, EXPONENT_BIAS = 1023 };

#define EXPONENT_MASK 0x7ff0000000000000ull
#define FRACTION_MASK 0x000fffffffffffffull

// An 80-bit register's 64 bits, then the 53 of the double it is stored to
static double store(DoubleDouble value) {
  double size = fabs(value.high);
  if (!(size >= 1e-280 && size < 1e290)) {
    return value.high + value.low;
  }
  DoubleBits power = {value.high};
  power.bits &= EXPONENT_MASK;
  double last_bit = power.value * 0x1p-63;
  return value.high + rint(value.low / last_bit) * last_bit;
}

// ---- Powers of 2

// e^x - 1 for an x near 0
static DoubleDouble exp_minus_1(DoubleDouble value) {
  double x = value.high;
  DoubleDouble square = product(x, x);
  square.high *= 0.5;
  square.low = square.low * 0.5 + x * value.low;
  double rest = x * x * x * (1 / 6. + x * (1 / 24. + x * (1 / 120. + x * (1 / 720. + x / 5040.))));
  return add(add(value, square), from_double(rest));
}

// 2^(k/64) * (1 + a) - 1
static DoubleDouble scale_by_64th_power(int k, DoubleDouble a) {
  if (!k) {
    return a;
  }
  DoubleDouble power = EXP2[k + 32];
  return add(add(power, from_double(-1)), multiply(power, a));
}

// 2^x - 1, for |x| <= 1/2
static double f2xm1(double x) {
  int k = (int)rint(x * 64);
  DoubleDouble rest = exp_minus_1(multiply(LN2, from_double(x - k / 64.)));
  return store(scale_by_64th_power(k, rest));
}

// value * 2^exponent
static double fscale(double value, double exponent) {
  return exponent > 2000 ? INFINITE * value : exponent < -2200 ? 0 * value : scalbn(value, (int)exponent);
}

// As expInternal and powInternal end
static double power_of_2(double x) {
  if (x != x) {
    return x;
  }
  if (fabs(x) > 1e9) {
    return x > 0 ? INFINITE : 0;
  }
  double whole = rint(x);
  return fscale(f2xm1(x - whole) + 1, whole);
}

// ---- Logarithms

typedef struct {
  DoubleDouble mantissa;  // its natural logarithm
  int exponent;
} Logarithm;

// Of a positive number: a double's worth from the library, then one correction by mantissa * e^-estimate - 1
static Logarithm natural_logarithm(double x) {
  DoubleBits number = {x};
  int exponent = 0;
  if (x < 0x1p-1022) {
    number.value *= 0x1p54;
    exponent = -54;
  }
  exponent += (int)(number.bits >> EXPONENT_SHIFT) - EXPONENT_BIAS;
  number.bits = (number.bits & FRACTION_MASK) | (uint64_t)EXPONENT_BIAS << EXPONENT_SHIFT;
  if (number.value > 1.4142135623730951) {
    number.value *= 0.5;
    exponent++;
  }
  double mantissa = number.value;
  if (mantissa == 1) {
    return (Logarithm){from_double(0), exponent};
  }

  double estimate = log(mantissa);
  int k = (int)rint(-estimate * INVLN2.high * 64);
  DoubleDouble rest = add(from_double(-estimate), multiply(LN2, from_double(-k / 64.)));
  DoubleDouble inverse = scale_by_64th_power(k, exp_minus_1(rest));  // e^-estimate - 1
  DoubleDouble error = add(from_double(mantissa - 1), multiply(from_double(mantissa), inverse));
  DoubleDouble correction = {error.high - error.high * error.high * 0.5, error.low};
  return (Logarithm){add(from_double(estimate), correction), exponent};
}

// ---- What avmplus calls

double reflashed_x87_log(double x) {
  if (x == 0) {
    return -INFINITE;
  }
  if (!(x > 0)) {
    return NOT_A_NUMBER;
  }
  if (x == INFINITE) {
    return x;
  }
  Logarithm logarithm = natural_logarithm(x);
  if (!logarithm.exponent) {
    return store(logarithm.mantissa);
  }
  return store(add(multiply(LN2, from_double(logarithm.exponent)), logarithm.mantissa));
}

double reflashed_x87_exp(double x) {
  if (x != x) {
    return x;
  }
  if (fabs(x) > 1e4) {
    return x > 0 ? INFINITE : 0;
  }
  DoubleDouble log2_e = {INVLN2.high, rint(INVLN2.low * 0x1p63) * 0x1p-63};  // fldl2e's 64 bits
  DoubleDouble power = multiply(log2_e, from_double(x));
  return power_of_2(power.high + power.low);
}

static double fyl2x(double x) {
  if (x == 0) {
    return -INFINITE;
  }
  if (x == INFINITE) {
    return INFINITE;
  }
  Logarithm logarithm = natural_logarithm(x);
  return store(add(from_double(logarithm.exponent), multiply(INVLN2, logarithm.mantissa)));
}

double reflashed_x87_pow(double x, double y) {
  if (x != x || y != y || x < 0) {
    return NOT_A_NUMBER;
  }
  return power_of_2(fyl2x(x) * y);
}

// Of numerator / denominator, from 0 to 1
static DoubleDouble arc_tangent(double numerator, double denominator) {
  if (denominator > 0x1p900) {
    numerator *= 0x1p-60;
    denominator *= 0x1p-60;
  } else if (denominator < 0x1p-900) {
    numerator *= 0x1p100;
    denominator *= 0x1p100;
  }
  // atan(n / d) = atan(c) + atan((n - c d) / (d + c n)), c being the nearest 64th
  int k = (int)rint(numerator / denominator * 64);
  DoubleDouble n = from_double(numerator), d = from_double(denominator);
  if (k) {
    double c = k / 64.;
    n = add(n, negate(product(c, denominator)));
    d = add(d, product(c, numerator));
  }
  DoubleDouble tangent = divide(n, d);
  double square = tangent.high * tangent.high;
  double rest = tangent.high * square * (-1 / 3. + square * (1 / 5. + square * (-1 / 7. + square / 9.)));
  DoubleDouble angle = add(tangent, from_double(rest));
  return k ? add(ATAN[k], angle) : angle;
}

double reflashed_x87_atan2(double y, double x) {
  if (x != x || y != y) {
    return x + y;
  }
  double width = fabs(x), height = fabs(y);
  _Bool is_steep = height > width;
  DoubleDouble angle;
  if (height == 0) {
    angle = from_double(0);
  } else if (width == INFINITE || height == INFINITE) {
    angle = width == height ? ATAN[64] : from_double(0);
  } else {
    angle = is_steep ? arc_tangent(width, height) : arc_tangent(height, width);
  }
  if (is_steep) {
    angle = add(PI_2, negate(angle));
  }
  if (__builtin_signbit(x)) {
    angle = add(PI, negate(angle));
  }
  return __builtin_copysign(store(angle), y);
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
