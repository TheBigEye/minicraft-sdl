/*
 * crash_handler.c - The report written when the game dies (see crash_handler.h).
 */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "crash_handler.h"

#include "debug_handler.h"
#include "game.h"
#include "updater.h"
#include "version.h"

/* A sanitizer installs handlers of its own, and ours would hide its report. */
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
    #define CRASH_HANDLER_DISABLED 1
#elif defined(__has_feature)
    #if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) || __has_feature(memory_sanitizer)
        #define CRASH_HANDLER_DISABLED 1
    #endif
#endif

#ifdef NO_CRASH_HANDLER
    #define CRASH_HANDLER_DISABLED 1
#endif

#ifndef CRASH_HANDLER_DISABLED
/* DJGPP (DOS) defines __unix__ too, but has no sigaction(): it takes the plain signal() report. */
#if (defined(__unix__) || defined(__unix) || defined(__APPLE__)) && !defined(__DJGPP__)
    #include <fcntl.h>
    #include <unistd.h>
    #define CRASH_HANDLER_POSIX 1

    #if defined(__has_include)
        #if __has_include(<execinfo.h>)
            #include <execinfo.h>
            #define CRASH_HANDLER_BACKTRACE 1
        #endif
    #endif
#endif
#endif


#ifdef CRASH_HANDLER_DISABLED

PUBLIC void crash_handler_install(void) {
}

#else


/* The file the report is also written to, in the current directory. */
#define CRASH_HANDLER_FILE "minicraft-crash.txt"

/* The report is built here, and sent to every place at once. */
PRIVATE char crash_handler_report[8192];
PRIVATE size_t crash_handler_length = 0;

/* Set when the first fatal signal arrives, so that a second one (the report itself failing) gives up. */
PRIVATE volatile sig_atomic_t crash_handler_crashing = 0;
PRIVATE boolean crash_handler_installed = false;


/*
 * The formatting below is done by hand because printf() is not safe inside a signal
 * handler (it may take locks or allocate, and the heap may be what is broken).
 */
PRIVATE void crash_handler_puts(const char* text) {
    while (*text && crash_handler_length < sizeof(crash_handler_report) - 1) {
        crash_handler_report[crash_handler_length++] = *text++;
    }
}


PRIVATE void crash_handler_dec(long value) {
    char digits[24];
    int count = 0;
    unsigned long magnitude;

    if (value < 0) {
        crash_handler_puts("-");
        magnitude = 0UL - (unsigned long) value;
    } else {
        magnitude = (unsigned long) value;
    }

    do {
        digits[count++] = (char) ('0' + magnitude % 10);
        magnitude /= 10;
    } while (magnitude != 0 && count < (int) sizeof(digits));

    while (count > 0) {
        char one[2] = { digits[--count], 0 };
        crash_handler_puts(one);
    }
}


/* Only the POSIX report prints an address. */
#ifdef CRASH_HANDLER_POSIX
    PRIVATE void crash_handler_hex(unsigned long value) {
        char digits[2 * sizeof(unsigned long) + 3];
        int at = (int) sizeof(digits) - 1;

        digits[at] = 0;

        do {
            digits[--at] = "0123456789abcdef"[value & 15];
            value >>= 4;
        } while (value != 0);

        digits[--at] = 'x';
        digits[--at] = '0';
        crash_handler_puts(digits + at);
    }
#endif


PRIVATE const char* crash_handler_signal_name(int sig) {
    switch (sig) {
        case SIGSEGV: return "SIGSEGV (segmentation fault: memory that is not the program's was touched)";
        case SIGABRT: return "SIGABRT (abort: an assertion failed, or abort() was called)";
        case SIGFPE:  return "SIGFPE (arithmetic error, such as a division by zero)";
        case SIGILL:  return "SIGILL (illegal instruction)";

        #ifdef SIGBUS
            case SIGBUS:  return "SIGBUS (bus error: memory that cannot be reached)";
        #endif

        default:      return "an unexpected signal";
    }
}


/*
 * The reason the system gives for the signal, when it gives one (POSIX): for a
 * SIGSEGV it separates a null pointer or a freed block from a write to read-only
 * memory.
 */
#ifdef CRASH_HANDLER_POSIX
    PRIVATE const char* crash_handler_code_name(int sig, int code) {
        if (sig == SIGSEGV) {
            if (code == SEGV_MAPERR) return "address not mapped (null or stale pointer, or an index far out of range)";
            if (code == SEGV_ACCERR) return "no permission for that access (write to read-only memory, or stack overflow)";
        }

        if (sig == SIGFPE) {
            if (code == FPE_INTDIV) return "integer division by zero";
            if (code == FPE_FLTDIV) return "floating-point division by zero";
        }

        if (sig == SIGILL && code == ILL_ILLOPC) return "illegal opcode";

        return null;
    }
#endif


/* What the game was doing, read straight from the globals the game keeps. It comes last, in case reading it fails. */
PRIVATE void crash_handler_game_state(void) {
    crash_handler_puts("\nGame state:\n  mode: ");
    crash_handler_puts(game_isInGame ? "playing\n" : "title screen\n");

    crash_handler_puts("  menu: ");
    crash_handler_puts(game_menu ? "open\n" : "none\n");

    crash_handler_puts("  level index: ");
    crash_handler_dec(game_currentLevel);

    if (game_level) {
        crash_handler_puts(", depth ");
        crash_handler_dec(game_level->depth);
    }

    crash_handler_puts("\n");

    if (game_player) {
        crash_handler_puts("  player at tile (");
        crash_handler_dec(game_player->mob.entity.x >> 4);
        crash_handler_puts(", ");
        crash_handler_dec(game_player->mob.entity.y >> 4);
        crash_handler_puts(")\n");
    }

    crash_handler_puts("  day phase: ");
    crash_handler_dec(updater_dayTime);
    crash_handler_puts(" (tick ");
    crash_handler_dec((long) updater_dayTicks);
    crash_handler_puts("), play time: ");
    crash_handler_dec(updater_gameTime);
    crash_handler_puts(" ticks\n");
}


/* The last log messages, oldest first. */
PRIVATE void crash_handler_recent_log(void) {
    int count = debug_handler_recent_count();

    if (count == 0) return;

    crash_handler_puts("\nLast log messages:\n");

    for (int i = 0; i < count; ++i) {
        crash_handler_puts("  ");
        crash_handler_puts(debug_handler_recent_get(i));
        crash_handler_puts("\n");
    }
}


#ifdef CRASH_HANDLER_POSIX

/* Sends what has been built to a file descriptor, whole. */
PRIVATE void crash_handler_flush(int fd) {
    size_t done = 0;

    while (done < crash_handler_length) {
        ssize_t n = write(fd, crash_handler_report + done, crash_handler_length - done);

        if (n <= 0) break;
        done += (size_t) n;
    }

    crash_handler_length = 0;
}


/* The report, from the signal to the log, to one descriptor. */
PRIVATE void crash_handler_emit(int fd, int sig, siginfo_t* info) {
    crash_handler_length = 0;

    crash_handler_puts("\n==================== Minicraft crashed ====================\n");
    crash_handler_puts("Version: " VERSION "   Built: " __DATE__ " " __TIME__ "\n");

    crash_handler_puts("Signal: ");
    crash_handler_dec(sig);
    crash_handler_puts(", ");
    crash_handler_puts(crash_handler_signal_name(sig));
    crash_handler_puts("\n");

    if (info) {
        const char* why = crash_handler_code_name(sig, info->si_code);

        if (why) {
            crash_handler_puts("Reason: ");
            crash_handler_puts(why);
            crash_handler_puts("\n");
        }

        if (sig == SIGSEGV || sig == SIGBUS || sig == SIGFPE || sig == SIGILL) {
            crash_handler_puts("Address: ");
            crash_handler_hex((unsigned long) info->si_addr);
            crash_handler_puts(sig == SIGSEGV && (unsigned long) info->si_addr < 4096 ? "  (almost null: a field of a null pointer)\n" : "\n");
        }
    }

    #ifdef CRASH_HANDLER_BACKTRACE
        void* frames[48];
        int count = backtrace(frames, 48);

        crash_handler_puts("\nCall stack, innermost first (");
        crash_handler_dec(count);
        crash_handler_puts(" frames):\n");
        crash_handler_flush(fd);

        /* Writes straight to the descriptor and does not allocate, which is what makes it usable here. */
        backtrace_symbols_fd(frames, count, fd);

        crash_handler_puts("The first two frames belong to the handler itself. To turn the others into function, file and line\n");
        crash_handler_puts("(the executable has to be built with -g), give addr2line the number after the '+':\n");
        crash_handler_puts("  addr2line -f -C -p -e <the executable> 0x<number>\n");
    #else
        crash_handler_puts("\n(This system has no backtrace(); run it under a debugger to see the call stack.)\n");
    #endif

    crash_handler_game_state();
    crash_handler_recent_log();

    crash_handler_puts("===========================================================\n");
    crash_handler_flush(fd);
}


PRIVATE void crash_handler_on_signal(int sig, siginfo_t* info, void* context) {
    (void) context;

    /* The report itself crashed: the default action is already back (SA_RESETHAND), so die. */
    if (crash_handler_crashing) {
        _exit(128 + sig);
    }

    crash_handler_crashing = 1;

    crash_handler_emit(2, sig, info);

    int file = open(CRASH_HANDLER_FILE, O_WRONLY | O_CREAT | O_TRUNC, 0644);

    if (file >= 0) {
        crash_handler_emit(file, sig, info);
        close(file);

        crash_handler_puts("The report was also saved in " CRASH_HANDLER_FILE "\n");
        crash_handler_flush(2);
    }

    /* Die as the process would have: the default action is back, so this ends it with the same signal (and a core dump, if enabled). */
    raise(sig);
}


PUBLIC void crash_handler_install(void) {
    if (crash_handler_installed || getenv("MINICRAFT_NO_CRASH_HANDLER")) return;

    crash_handler_installed = true;

    #ifdef CRASH_HANDLER_BACKTRACE
        /* The first call loads the unwinder, which allocates: better now than inside a crash. */
        void* warmup[2];
        backtrace(warmup, 2);
    #endif

    /* A stack of its own, so that a stack overflow can still be reported. */
    PRIVATE char stack[64 * 1024];
    stack_t alt;

    alt.ss_sp = stack;
    alt.ss_size = sizeof(stack);
    alt.ss_flags = 0;
    sigaltstack(&alt, null);

    struct sigaction action;

    memset(&action, 0, sizeof(action));
    action.sa_sigaction = crash_handler_on_signal;
    sigemptyset(&action.sa_mask);
    action.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESETHAND;

    const int signals[] = {
        SIGSEGV, SIGABRT, SIGFPE, SIGILL,
        #ifdef SIGBUS
        SIGBUS,
        #endif
    };

    for (size_t i = 0; i < sizeof(signals) / sizeof(signals[0]); ++i) {
        sigaction(signals[i], &action, null);
    }
}

#else /* not POSIX: the standard library's signal() and a plain report */

PRIVATE void crash_handler_on_signal(int sig) {
    if (crash_handler_crashing) {
        signal(sig, SIG_DFL);
        raise(sig);
        return;
    }

    crash_handler_crashing = 1;

    crash_handler_length = 0;
    crash_handler_puts("\n==================== Minicraft crashed ====================\n");
    crash_handler_puts("Version: " VERSION "   Built: " __DATE__ " " __TIME__ "\n");
    crash_handler_puts("Signal: ");
    crash_handler_dec(sig);
    crash_handler_puts(", ");
    crash_handler_puts(crash_handler_signal_name(sig));
    crash_handler_puts("\n");
    crash_handler_game_state();
    crash_handler_recent_log();
    crash_handler_puts("===========================================================\n");

    fwrite(crash_handler_report, 1, crash_handler_length, stderr);
    fflush(stderr);

    FILE* file = fopen(CRASH_HANDLER_FILE, "w");

    if (file) {
        fwrite(crash_handler_report, 1, crash_handler_length, file);
        fclose(file);
    }

    signal(sig, SIG_DFL);
    raise(sig);
}


PUBLIC void crash_handler_install(void) {
    if (crash_handler_installed || getenv("MINICRAFT_NO_CRASH_HANDLER")) return;

    crash_handler_installed = true;

    signal(SIGSEGV, crash_handler_on_signal);
    signal(SIGABRT, crash_handler_on_signal);
    signal(SIGFPE, crash_handler_on_signal);
    signal(SIGILL, crash_handler_on_signal);
}

#endif /* CRASH_HANDLER_POSIX */

#endif /* CRASH_HANDLER_DISABLED */
