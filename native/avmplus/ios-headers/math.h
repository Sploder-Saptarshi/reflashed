#pragma once
#include "_d.h"
_D_BEGIN
double sin(double);
double cos(double);
double tan(double);
double asin(double);
double acos(double);
double atan(double);
double atan2(double, double);
double exp(double);
double log(double);
double log10(double);
double pow(double, double);
double sqrt(double);
double ceil(double);
double floor(double);
double fabs(double);
double fmod(double, double);
double frexp(double, int *);
double ldexp(double, int);
double modf(double, double *);
double round(double);
double trunc(double);
double rint(double);
long lrint(double);
float sqrtf(float);
float fabsf(float);
float floorf(float);
float ceilf(float);
double hypot(double, double);
float sinf(float);
float cosf(float);
float atan2f(float, float);
float powf(float, float);
float fmodf(float, float);
float roundf(float);
double log2(double);
double exp2(double);
_D_END
#define HUGE_VAL __builtin_huge_val()
#define INFINITY __builtin_inff()
#define NAN __builtin_nanf("")
#define isnan(x) __builtin_isnan(x)
#define isinf(x) __builtin_isinf(x)
#define isfinite(x) __builtin_isfinite(x)
#define signbit(x) __builtin_signbit(x)
#define M_PI 3.14159265358979323846
_D_BEGIN
float acosf(float);
float asinf(float);
float atanf(float);
float expf(float);
float logf(float);
float tanf(float);
float tanhf(float);
float log10f(float);
_D_END
