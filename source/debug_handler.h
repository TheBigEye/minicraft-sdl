/*
 * debug_handler.h - The game's logging levels (it was log.h) and the memory of
 *                   what was logged last.
 *
 * Besides printing, every message that is enabled is also kept in a small ring of
 * the most recent ones. Nothing reads it while the game runs; the crash handler
 * (crash_handler.h) prints it in the report if the game dies, so the last warnings
 * before a crash are not lost.
 *
 * It replaced the printf() debug calls that used to be scattered over the code:
 * every message has a level now and is compiled out when it does not apply, so a
 * release build does not clutter the console.
 *
 *   LOG_ERROR(...)  things that stop the game (cannot open the window...)
 *   LOG_WARN(...)   unexpected but recoverable (a menu that does not exist, an
 *                   entity that should not have died...)
 *   LOG_INFO(...)   startup and configuration (the available video drivers, the
 *                   audio format...)
 *   LOG_TRACE(...)  development tracing (positions, counters, "WAT")
 *
 * LOG_LEVEL values:
 *   0 total silence | 1 errors | 2 errors and warnings | 3 plus info | 4 plus trace
 *
 * Default: release = 2, DEBUG=1 = 4. Overridable with `make LOG=n`.
 *
 * Arguments are still checked when the level is off: the fprintf lives inside an
 * `if (0)` the optimizer removes, so -Wformat keeps validating the format strings in
 * release and no variable is left "unused" because it only appears inside a LOG.
 */
#ifndef DEBUG_HANDLER_H_
#define DEBUG_HANDLER_H_ 1

#include <stdio.h>

#ifndef LOG_LEVEL
    #ifdef DEBUG_BUILD
        #define LOG_LEVEL 4
    #else
        #define LOG_LEVEL 2
    #endif /* DEBUG_BUILD */
#endif /* LOG_LEVEL */

/* How many of the last messages are remembered, and the longest one that is kept whole. */
#define DEBUG_HANDLER_RECENT 16
#define DEBUG_HANDLER_LINE   192

/*
 * Prints "[file:line] tag message" to stderr and remembers it. The macros below
 * are the way in; the format is checked at compile time as for printf.
 */
#if defined(__GNUC__) || defined(__clang__)
__attribute__((format(printf, 4, 5)))
#endif
void debug_handler_log(const char* file, int line, const char* tag, const char* format, ...);

/*
 * The messages kept, oldest first: index 0 is the oldest of
 * debug_handler_recent_count(), which is at most DEBUG_HANDLER_RECENT. Meant for
 * the crash handler, which runs inside a signal handler, so it only reads.
 */
int debug_handler_recent_count(void);
const char* debug_handler_recent_get(int index);

/*
 * Base macro: when the level is enabled it prints to stderr with its tag;
 * otherwise the code disappears but the arguments stay part of the program
 * as far as -Wformat and -Wunused are concerned.
 */
#define LOG_AT(level_, tag_, ...)                                            \
    do {                                                                     \
        if (LOG_LEVEL >= (level_)) {                                         \
            debug_handler_log(__FILE__, __LINE__, tag_, __VA_ARGS__);        \
        } else if (0) {                                                      \
            fprintf(stderr, __VA_ARGS__);                                    \
        }                                                                    \
    } while (0)

#define LOG_ERROR(...) LOG_AT(1, "error: ", __VA_ARGS__)
#define LOG_WARN(...)  LOG_AT(2, "warn:  ", __VA_ARGS__)
#define LOG_INFO(...)  LOG_AT(3, "info:  ", __VA_ARGS__)
#define LOG_TRACE(...) LOG_AT(4, "trace: ", __VA_ARGS__)

#endif /* DEBUG_HANDLER_H_ */
