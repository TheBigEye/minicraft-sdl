/*
 * java_random.h - A deterministic generator identical to java.util.Random.
 *
 * Level generation has to reproduce the same world the original produces
 * for a given seed, so this replicates Java's 48-bit LCG exactly, right
 * down to the cached second gaussian sample.
 *
 * It is a class with methods, just like Java's Random: `r->next_int(r, n)`
 * is the counterpart of `r.nextInt(n)`.
 */
#ifndef UTILS_JAVA_RANDOM_H_
#define UTILS_JAVA_RANDOM_H_ 1

#include "javalang.h"

typedef struct Random Random;

/* The methods of Random, declared once: the slots of the struct below take their
 * types from these prototypes (see method() in javalang.h). */
PUBLIC void    random_set_seed(Random* this, int seed);
PUBLIC int     random_next(Random* this, int bits);
PUBLIC int     random_next_int(Random* this, int bound);
PUBLIC float   random_next_float(Random* this);
PUBLIC double  random_next_double(Random* this);
PUBLIC float   random_next_gaussian(Random* this);
PUBLIC boolean random_next_boolean(Random* this);

struct Random {
    /* --- methods, installed by random_create() --- */

    /* Same as java.util.Random.setSeed(). */
    method(random_set_seed) set_seed;
    /* One step of the LCG, returning the highest `bits` bits. */
    method(random_next) next;
    /* Uniform int in [0, bound), with the same rejection as Java. */
    method(random_next_int) next_int;
    /* Uniform float in [0, 1). */
    method(random_next_float) next_float;
    /* Uniform double in [0, 1). */
    method(random_next_double) next_double;
    /* Normal, mean 0 and deviation 1: Java's nextGaussian(). */
    method(random_next_gaussian) next_gaussian;
    /* One random bit, that is, nextBoolean(). */
    method(random_next_boolean) next_boolean;

    /* --- data --- */

    /*
     * State of the 48-bit LCG.
     *
     * Unsigned on purpose: the step multiplies by 0x5DEECE66D and wraps
     * modulo 2^64 before masking to 48 bits, and a signed wrap is undefined
     * behaviour. See the constants at the top of java_random.c.
     */
    unsigned long long int seed;
    /* The second sample of the Box-Muller pair. */
    float nextNextGaussian;
    /* Whether the cached sample is valid. */
    boolean haveNextNextGaussian;
};

/*
 * Constructor: installs the methods. It has to run before the generator is
 * used; the Random objects embedded in other classes do it from their own
 * constructor, exactly where Java would write `new Random()`.
 */
PUBLIC void random_create(Random* this);


#endif /* UTILS_JAVA_RANDOM_H_ */
