/*
 * utils.c - Miscellaneous helpers shared by the whole codebase.
 */
#include "utils.h"

#if defined(__DJGPP__) && defined(USE_SDL3)
#include <SDL3/SDL_timer.h>
#else
#include <sys/time.h>

/* Scratch buffer for the clock reads below; both getters share it. */
STATIC struct timeval tv;
#endif


/* In-place ASCII upper-casing of the first `size` bytes of `str`. */
PUBLIC void str_to_upper(char* str, int size) {
    for (int i = 0; i < size; ++i) {
        char c = str[i];

        if (c >= 'a' && c <= 'z') {
            str[i] = c - ('a' - 'A');
        }
    }
}


/* Microsecond timer used to pace ticks and to measure fps. */
PUBLIC unsigned long long int get_time_us() {
#if defined(__DJGPP__) && defined(USE_SDL3)
    /* SDL's DOS backend uses DJGPP's PIT-backed high-resolution clock. */
    return SDL_GetTicksNS() / 1000ULL;
#else
    gettimeofday(&tv, 0);

    /* Widen before multiplying on targets where time_t is 32-bit. */
    return (unsigned long long)tv.tv_sec * 1000000ULL + (unsigned long long)tv.tv_usec;
#endif
}


/* The same timer in milliseconds. */
PUBLIC unsigned long long int get_time_ms() {
    return get_time_us() / 1000;
}


/* Absolute value of a double, for code that would rather avoid math.h. */
PUBLIC double dabs(double d) {
    return d < 0 ? -d : d;
}
