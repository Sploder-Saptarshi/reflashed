#!/usr/bin/env python3
"""Writes native/platform/system/x87_tables.h: 2^(k/64) and atan(k/64) as sums of two doubles, for platform/system/x87_math.c."""

from decimal import Decimal as D
from decimal import getcontext

getcontext().prec = 60


def dd(v):
    h = float(v)
    return '{%s,%s}' % (h.hex(), float(v - D(h)).hex())


def atan(x):
    if x > D('0.1'):
        return 2 * atan(x / (1 + (1 + x * x).sqrt()))
    s, t, n = D(0), x, 1
    while abs(t) > D(10) ** -58:
        s += t / n
        t *= -x * x
        n += 2
    return s


pi = 4 * atan(D(1))
ln2 = D(2).ln()
print('/* Written by native/platform/system/x87_tables.py */')
print(
    'static const dd EXP2[65] = { /* 2^((k-32)/64) */\n'
    + ',\n'.join(dd((ln2 * (k - 32) / 64).exp()) for k in range(65))
    + ' };'
)
print(
    'static const dd ATAN[65] = { /* atan(k/64) */\n'
    + ',\n'.join(dd(atan(D(k) / 64)) for k in range(65))
    + ' };'
)
for n, v in (('LN2', ln2), ('INVLN2', 1 / ln2), ('PI', pi), ('PI_2', pi / 2)):
    print('static const dd %s = %s;' % (n, dd(v)))
