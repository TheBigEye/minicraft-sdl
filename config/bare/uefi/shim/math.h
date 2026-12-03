/*
 * math.h - freestanding subset for the UEFI build.
 *
 * The whole codebase needs four transcendentals: the Box-Muller generator
 * (sqrt, log) and the air-wizard spark velocity (sin, cos). The
 * implementations live in config/bare/uefi/math.c and target a few parts in 10
 * to the 8, which is far beyond anything a particle effect can see.
 */
#ifndef SHIM_MATH_H_
#define SHIM_MATH_H_ 1

#ifdef __cplusplus
extern "C" {
#endif

double sqrt(double x);
double sin(double x);
double cos(double x);
double log(double x);

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#ifdef __cplusplus
}
#endif

#endif /* SHIM_MATH_H_ */
