/*
 * math.c - the four transcendentals the UEFI build needs.
 *
 * sqrt: Newton iteration from a bit-shifted start, correctly rounded to a
 * few ulps for the inputs the game uses (0..~1e6).
 * sin/cos: argument reduction to [-pi, pi], then a 12-term Taylor series -
 * plenty for the spark velocities that are their only consumer.
 * log: range reduction by powers of two (28 iterations, double mantissa
 * range) plus the classic log1p series on the reduced mantissa.
 */
#include <stdint.h>

#include "shim/math.h"

#define M_PI 3.14159265358979323846
#define M_2PI 6.28318530717958647692

double sqrt(double x) {
    if (x < 0) {
        return 0;   /* the game never feeds a negative value. */
    }
    if (x == 0) {
        return 0;
    }

    /* Start from the leading-bit estimate: sqrt(x) ~ 2^(e/2). */
    union {
        double d;
        uint64_t u;
    } bits;

    double g;

    bits.d = x;
    bits.u = (bits.u >> 1) + ((uint64_t) 0x1FF << 52);  /* half the exponent */
    g = bits.d;

    /* Six Newton steps converge to machine precision for this start. */
    for (int i = 0; i < 6; i++) {
        g = 0.5 * (g + x / g);
    }
    return g;
}

static double reduce(double x) {
    /* Bring x into [-pi, pi] by subtracting multiples of 2*pi. The game's
     * angles are small; a plain loop is exact enough. */
    while (x > M_PI) {
        x -= M_2PI;
    }
    while (x < -M_PI) {
        x += M_2PI;
    }
    return x;
}

double sin(double x) {
    x = reduce(x);
    double x2 = x * x;
    double term = x;
    double sum = x;

    for (int n = 1; n < 12; n++) {
        term *= -x2 / ((2 * n) * (2 * n + 1));
        sum += term;
    }
    return sum;
}

double cos(double x) {
    x = reduce(x);
    double x2 = x * x;
    double term = 1.0;
    double sum = 1.0;

    for (int n = 1; n < 12; n++) {
        term *= -x2 / ((2 * n - 1) * (2 * n));
        sum += term;
    }
    return sum;
}

double log(double x) {
    if (x <= 0) {
        return 0;   /* the game feeds x in (0, 1). */
    }

    /* Reduce x into [1, 2) counting the powers of two. */
    int k = 0;

    if (x >= 2.0) {
        while (x >= 2.0) {
            x *= 0.5;
            k++;
        }
    } else {
        while (x < 1.0) {
            x *= 2.0;
            k--;
        }
    }

    /* log(x) = k*ln2 + log1p(y) with y = x-1 in [0, 1); the alternating
     * series converges in a few dozen terms for |y| <= 1. */
    double y = x - 1.0;
    double yn = y;
    double sum = 0.0;

    for (int n = 1; n < 80; n++) {
        double term = yn / n;
        sum += (n & 1) ? term : -term;
        yn *= y;
    }

    return (double) k * 0.69314718055994530942 + sum;
}
