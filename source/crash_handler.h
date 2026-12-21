/*
 * crash_handler.h - The report written when the game dies
 *                   (Java: the uncaught exception handler that Minicraft Plus
 *                   sets at the top of Game.main()).
 *
 * Java prints a stack trace when something goes wrong; C prints nothing and the
 * process just disappears with "Segmentation fault". This module is the stack
 * trace. It is installed once, by main(), and from then on it needs nothing from
 * anyone: when the process gets a fatal signal (SIGSEGV, SIGBUS, SIGFPE, SIGILL,
 * SIGABRT, which is also what a failed abort() or assert() ends in) it writes a
 * report to stderr and to `minicraft-crash.txt` in the current directory with:
 *
 *   - the version and the build,
 *   - which signal, with its reason and the address that was touched,
 *   - the call stack (with `addr2line` instructions to turn it into lines),
 *   - what the game was doing: the level, the player, the menu, the hour of the day,
 *   - the last messages of the log (debug_handler.h),
 *
 * and then lets the process die the way it would have, so the exit status and any
 * core dump are unchanged.
 *
 * It does nothing at all when:
 *   - the environment variable MINICRAFT_NO_CRASH_HANDLER is set,
 *   - the build has a sanitizer, which has reports of its own,
 *   - it is built with -DNO_CRASH_HANDLER.
 *
 * Where the system allows it (POSIX) the report runs on its own stack and only
 * uses calls that are safe inside a signal handler, so it also works for a stack
 * overflow. On any other system it falls back to the standard signal() and a plain
 * report.
 */
#ifndef CRASH_HANDLER_H_
#define CRASH_HANDLER_H_ 1

#include "utils/javalang.h"

/* Starts watching for fatal signals. Calling it twice does no harm. */
PUBLIC void crash_handler_install(void);

#endif /* CRASH_HANDLER_H_ */
