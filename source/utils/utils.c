/*
 * utils.c - Miscellaneous helpers shared by the whole codebase.
 */
#include "utils.h"

#include <sys/time.h>

#include "../sdl_compat.h"

#if defined(USE_SDL1) && defined(_WIN32)
#include <windows.h>
#elif defined(USE_SDL1)
#include <time.h>
#endif

/*
 * Clock state. The raw monotonic clock starts at an arbitrary point (boot,
 * on most systems), so on the first call it is anchored once to the wall
 * clock: every later read advances monotonically, while the millisecond
 * values used to seed the RNGs keep their wall-clock spread. Without that
 * anchor, the bootable ISO launches game_init() at nearly the same uptime
 * on every boot and would keep generating the same few worlds.
 */
STATIC boolean clock_initialized = false;
STATIC unsigned long long start_wall_us = 0;
STATIC unsigned long long start_mono_us = 0;
STATIC unsigned long long last_time_us = 0;

#if defined(USE_SDL2) || defined(USE_SDL3)
STATIC Uint64 perf_frequency = 0;
#elif defined(_WIN32)
STATIC LARGE_INTEGER perf_frequency;
#endif


/* Wall-clock microseconds; only read once, when anchoring the clock. */
PRIVATE unsigned long long wall_time_us(void) {
    struct timeval tv;

    gettimeofday(&tv, 0);

    /* Widen before multiplying on targets where time_t is 32-bit. */
    return (unsigned long long) tv.tv_sec * 1000000ULL + (unsigned long long) tv.tv_usec;
}


/*
 * Raw monotonic microseconds from the platform's high-resolution clock:
 *
 *   SDL2 / SDL3 : SDL_GetPerformanceCounter(), which self-initialises before
 *                 SDL_Init() and already picks the right clock per target
 *                 (CLOCK_MONOTONIC_RAW / CLOCK_MONOTONIC on Unix and RISC OS,
 *                 mach_absolute_time() on macOS, QueryPerformanceCounter() on
 *                 Windows, system_time() on Haiku, PIT-backed timer on DOS).
 *   SDL 1.2     : no performance-counter API existed yet, so query the OS
 *                 directly (QPC on Windows, CLOCK_MONOTONIC on POSIX).
 */
PRIVATE unsigned long long monotonic_time_us(void) {
#if defined(USE_SDL2) || defined(USE_SDL3)
    if (perf_frequency == 0) {
        perf_frequency = SDL_GetPerformanceFrequency();
        if (perf_frequency == 0) perf_frequency = 1000000;
    }

    Uint64 ticks = SDL_GetPerformanceCounter();
    Uint64 freq  = perf_frequency;

    /* Split quotient and remainder so ticks * 1000000 can never overflow. */
    return (unsigned long long) (ticks / freq) * 1000000ULL
         + (unsigned long long) (ticks % freq) * 1000000ULL / freq;
#elif defined(_WIN32)
    if (perf_frequency.QuadPart == 0) {
        QueryPerformanceFrequency(&perf_frequency);
        if (perf_frequency.QuadPart <= 0) perf_frequency.QuadPart = 1000000;
    }

    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);

    unsigned long long ticks = (unsigned long long) now.QuadPart;
    unsigned long long freq  = (unsigned long long) perf_frequency.QuadPart;

    return (ticks / freq) * 1000000ULL + (ticks % freq) * 1000000ULL / freq;
/* glibc < 2.17 kept clock_gettime() in librt; use the fallback there rather
 * than adding -lrt to every SDL1 link. */
#elif defined(CLOCK_MONOTONIC) && \
      !(defined(__GLIBC__) && defined(__GLIBC_MINOR__) && \
        (__GLIBC__ < 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ < 17)))
    struct timespec ts;

    if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0) {
        return (unsigned long long) ts.tv_sec * 1000000ULL
             + (unsigned long long) ts.tv_nsec / 1000ULL;
    }

    return wall_time_us();
#else
    return wall_time_us();
#endif
}


/* In-place ASCII upper-casing of the first `size` bytes of `str`. */
PUBLIC void utils_str_to_upper(char* str, int size) {
    for (int i = 0; i < size; ++i) {
        char c = str[i];

        if (c >= 'a' && c <= 'z') {
            str[i] = c - ('a' - 'A');
        }
    }
}


/*
 * Monotonic microsecond timer used to pace ticks and to measure fps.
 * Never steps backwards: a wall-clock correction (NTP, manual date change)
 * can no longer underflow `now - lastTime` in the main loop, and the clamp
 * also absorbs small cross-CPU timer jitters on older firmware.
 */
PUBLIC unsigned long long int utils_get_time_us(void) {
    unsigned long long mono = monotonic_time_us();

    if (!clock_initialized) {
        start_wall_us = wall_time_us();
        start_mono_us = mono;
        clock_initialized = true;
    }

    /* Unsigned saturating elapsed time: no signed overflow even if the raw
     * counter wraps past INT64_MAX or resets across a firmware glitch. */
    unsigned long long now = start_wall_us;

    if (mono >= start_mono_us) {
        now += mono - start_mono_us;
    }

    if (now < last_time_us) {
        now = last_time_us;
    }

    last_time_us = now;

    return now;
}


/*
 * Determinism hook, for tests only.
 *
 * Seeding a level from the wall clock is right for a game and useless for a
 * test: two runs of the same binary generate different worlds, so no frame
 * can be compared with any other. When MINICRAFT_SEED is set in the
 * environment, this returns that constant instead, which makes every level,
 * entity and tool seed in the process identical from run to run.
 *
 * It reads the variable once. Unset - the normal case, and the only case a
 * player ever sees - the wall clock is used exactly as before.
 */
PUBLIC unsigned long long int utils_get_time_ms(void) {
    STATIC boolean checked = false;
    STATIC boolean fixed = false;
    STATIC unsigned long long int fixedValue = 0;

    if (!checked) {
        const char* env = getenv("MINICRAFT_SEED");

        checked = true;

        if (env && *env) {
            fixed = true;
            fixedValue = strtoull(env, null, 10);
        }
    }

    if (fixed) return fixedValue;

    return utils_get_time_us() / 1000;
}


/* Absolute value of a double, for code that would rather avoid math.h. */
PUBLIC double utils_dabs(double d) {
    return d < 0 ? -d : d;
}
