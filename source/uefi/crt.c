/*
 * crt.c - The C runtime the UEFI build links against.
 *
 * The game is a large pile of ordinary C with no unusual dependencies, so
 * this file is the boring core: allocation over the UEFI memory pool, the
 * string functions, a small printf that drives the UEFI console, the clock,
 * and qsort. It is deliberately dependency-free - no compiler-rt, no libc
 * piece beyond what these functions are.
 *
 * The UEFI hooks (AllocatePool, GetTime, OutputString) are reached through
 * the pointers installed by uefi_main.c; the host build test
 * (config/bare/Makefile) installs its own.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>

#include "uefi.h"

#include "shim/stdio.h"
#include "shim/sys/time.h"

/* --- UEFI hooks ------------------------------------------------------------- */

typedef void *(*mem_alloc_fn)(size_t size);
typedef void  (*mem_free_fn)(void *ptr);
typedef void  (*mem_init_fn)(mem_alloc_fn, mem_free_fn);
typedef int   (*con_out_fn)(const char *text);
typedef void  (*clock_fn)(unsigned long long *sec, unsigned int *usec);

void *memcpy(void *dest, const void *src, size_t n);
void *memset(void *s, int c, size_t n);

static mem_alloc_fn s_alloc;
static mem_free_fn  s_free;
static con_out_fn   s_con_out;
static clock_fn     s_clock;

void uefi_crt_init(mem_alloc_fn alloc, mem_free_fn free_fn,
                   con_out_fn out, clock_fn clock) {
    s_alloc   = alloc;
    s_free    = free_fn;
    s_con_out = out;
    s_clock   = clock;
}

/* --- memory ------------------------------------------------------------------- */

void *malloc(size_t size) {
    if (size == 0) {
        size = 1;   /* the pool allocates at least one byte. */
    }
    return s_alloc(size);
}

void *calloc(size_t nmemb, size_t size) {
    unsigned long long total = (unsigned long long) nmemb * (unsigned long long) size;

    if (nmemb != 0 && total / nmemb != size) {
        return 0;   /* overflow. */
    }

    void *mem = s_alloc((size_t) total);

    if (mem) {
        memset(mem, 0, (size_t) total);
    }
    return mem;
}

void *realloc(void *ptr, size_t size) {
    if (ptr == 0) {
        return malloc(size);
    }
    if (size == 0) {
        s_free(ptr);
        return 0;
    }

    /* The pool cannot grow a block in place; copy is the honest way. */
    void *new_mem = s_alloc(size);

    if (new_mem) {
        /* No old size is kept (the pool does not track it); copy what fits. */
        memcpy(new_mem, ptr, size);
        s_free(ptr);
    }
    return new_mem;
}

void free(void *ptr) {
    if (ptr != 0) {
        s_free(ptr);
    }
}

/* --- memory / string primitives ------------------------------------------------ */

void *memcpy(void *dest, const void *src, size_t n) {
    unsigned char *d = (unsigned char *) dest;
    const unsigned char *s = (const unsigned char *) src;

    while (n--) {
        *d++ = *s++;
    }
    return dest;
}

void *memmove(void *dest, const void *src, size_t n) {
    unsigned char *d = (unsigned char *) dest;
    const unsigned char *s = (const unsigned char *) src;

    if (d < s) {
        while (n--) {
            *d++ = *s++;
        }
    } else if (d > s) {
        d += n;
        s += n;
        while (n--) {
            *--d = *--s;
        }
    }
    return dest;
}

void *memset(void *s, int c, size_t n) {
    unsigned char *p = (unsigned char *) s;

    while (n--) {
        *p++ = (unsigned char) c;
    }
    return s;
}

int memcmp(const void *s1, const void *s2, size_t n) {
    const unsigned char *a = (const unsigned char *) s1;
    const unsigned char *b = (const unsigned char *) s2;

    while (n--) {
        if (*a != *b) {
            return *a - *b;
        }
        a++;
        b++;
    }
    return 0;
}

size_t strlen(const char *s) {
    size_t n = 0;

    while (s[n] != 0) {
        n++;
    }
    return n;
}

char *strcpy(char *dest, const char *src) {
    char *d = dest;

    while ((*d++ = *src++) != 0) {
    }
    return dest;
}

char *strncpy(char *dest, const char *src, size_t n) {
    size_t i;

    for (i = 0; i < n && src[i] != 0; i++) {
        dest[i] = src[i];
    }
    for (; i < n; i++) {
        dest[i] = 0;
    }
    return dest;
}

int strcmp(const char *s1, const char *s2) {
    while (*s1 != 0 && *s1 == *s2) {
        s1++;
        s2++;
    }
    return (unsigned char) *s1 - (unsigned char) *s2;
}

int strncmp(const char *s1, const char *s2, size_t n) {
    while (n != 0 && *s1 != 0 && *s1 == *s2) {
        s1++;
        s2++;
        n--;
    }
    if (n == 0) {
        return 0;
    }
    return (unsigned char) *s1 - (unsigned char) *s2;
}

char *strchr(const char *s, int c) {
    while (*s != 0) {
        if (*s == (char) c) {
            return (char *) s;
        }
        s++;
    }
    return *s == (char) c ? (char *) s : 0;
}

/* --- arithmetic ------------------------------------------------------------------ */

int abs(int j) {
    return j < 0 ? -j : j;
}

long labs(long j) {
    return j < 0 ? -j : j;
}

/* qsort: introspective-enough - insertion sort for small ranges, plain
 * quicksort with a median-of-three pivot for the rest. Depth is bounded by
 * the data size, and the game's sorts (a few hundred items) are small. */
static void swap_bytes(void *a, void *b, size_t size) {
    unsigned char *pa = (unsigned char *) a;
    unsigned char *pb = (unsigned char *) b;
    unsigned char tmp;
    size_t i;

    for (i = 0; i < size; i++) {
        tmp = pa[i];
        pa[i] = pb[i];
        pb[i] = tmp;
    }
}

static void sort_range(unsigned char *base, size_t nmemb, size_t size,
                       int (*compar)(const void *, const void *)) {
    while (nmemb > 16) {
        unsigned char *a = base;
        unsigned char *b = base + size * (nmemb / 2);
        unsigned char *c = base + size * (nmemb - 1);
        unsigned char *pivot;
        size_t lo, hi, i;

        if (compar(a, b) > 0) {
            swap_bytes(a, b, size);
        }
        if (compar(a, c) > 0) {
            swap_bytes(a, c, size);
        }
        if (compar(b, c) > 0) {
            swap_bytes(b, c, size);
        }
        pivot = b;   /* the median is now in the middle. */

        swap_bytes(pivot, base + size * (nmemb - 1), size);
        lo = 0;
        hi = nmemb - 1;
        for (i = 0; i < hi; i++) {
            if (compar(base + size * i, base + size * hi) <= 0) {
                swap_bytes(base + size * i, base + size * lo, size);
                lo++;
            }
        }
        swap_bytes(base + size * lo, base + size * hi, size);

        sort_range(base, lo, size, compar);
        base += size * (lo + 1);
        nmemb -= lo + 1;
    }

    /* insertion sort on the tail. */
    for (size_t i = 1; i < nmemb; i++) {
        unsigned char *key = base + size * i;
        size_t j = i;

        while (j > 0 &&
               compar(base + size * (j - 1), key) > 0) {
            memmove(base + size * j, base + size * (j - 1), size);
            j--;
        }
        if (key != base + size * j) {
            memcpy(base + size * j, key, size);
        }
    }
}

void qsort(void *base, size_t nmemb, size_t size,
           int (*compar)(const void *, const void *)) {
    if (base == 0 || nmemb <= 1 || size == 0) {
        return;
    }
    sort_range((unsigned char *) base, nmemb, size, compar);
}

/* --- clock ------------------------------------------------------------------------ */

int gettimeofday(struct timeval *tv, void *tz) {
    unsigned long long sec;
    unsigned int usec;

    (void) tz;
    if (tv == 0) {
        return -1;
    }

    s_clock(&sec, &usec);
    tv->tv_sec = (time_t) sec;
    tv->tv_usec = (suseconds_t) usec;
    return 0;
}

/* --- environment (there is none) ----------------------------------------------------- */

char *getenv(const char *name) {
    (void) name;
    return 0;
}

int putenv(const char *string) {
    (void) string;
    return 0;
}

void exit(int status) {
    (void) status;
    /* The app is single-task: "exit" falls off efi_main's return, which is
     * how a UEFI application terminates. Nothing to unwind. */
    for (;;) {
    }
}

/* --- console output ----------------------------------------------------------- */
/*
 * The logging macro (log.h) writes "[file:line] " and the message with two
 * fprintf calls plus a fputc('\n'), so the shim accumulates characters in a
 * line buffer and hands whole lines to the console hook (which converts to
 * UTF-16 and calls OutputString). snprintf fills a caller buffer instead.
 */

#define SHIM_LINE_MAX 384

static char s_line[SHIM_LINE_MAX];
static size_t s_line_len = 0;

static FILE s_stderr_obj = { 1 };
FILE *const stderr = &s_stderr_obj;

static void line_flush(void) {
    if (s_line_len == 0) {
        return;
    }
    s_con_out(s_line);
    s_line_len = 0;
}

static void line_put_char(char c) {
    if (s_line_len + 1 >= sizeof s_line) {
        line_flush();
    }
    s_line[s_line_len++] = c;
}

int fputc(int c, FILE *stream) {
    if (stream == 0) {
        return EOF;
    }
    if (c == '\n') {
        line_flush();
    } else {
        line_put_char((char) c);
    }
    return c;
}

/* --- a tiny formatter ----------------------------------------------------------- */

typedef struct {
    char *out;
    size_t cap;
    size_t len;
    size_t width;
    int have_width;
    int zero_pad;
} fmt_state;

static void fmt_put(fmt_state *st, char c) {
    if (st->len + 1 < st->cap) {
        st->out[st->len++] = c;
    }
}

static void fmt_uint(fmt_state *st, unsigned long long value, int base,
                     int upper) {
    static const char digs_l[] = "0123456789abcdef";
    static const char digs_u[] = "0123456789ABCDEF";
    char tmp[24];
    int n = 0;

    if (value == 0) {
        fmt_put(st, '0');
        return;
    }
    while (value != 0) {
        tmp[n++] = (base == 10)
            ? (char) ('0' + (int) (value % 10))
            : (base == 16)
                ? (char) (upper ? digs_u[value % 16] : digs_l[value % 16])
                : (char) ('0' + (int) (value % 8));
        value /= (unsigned long long) base;
    }
    while (n--) {
        fmt_put(st, tmp[n]);
    }
}

static void fmt_int(fmt_state *st, long long value, int base) {
    if (value < 0) {
        fmt_put(st, '-');
        fmt_uint(st, (unsigned long long) -value, base, 0);
    } else {
        fmt_uint(st, (unsigned long long) value, base, 0);
    }
}

static void fmt_string(fmt_state *st, const char *s) {
    if (s == 0) {
        s = "(null)";
    }
    while (*s != 0) {
        fmt_put(st, *s++);
    }
}

/* Minimal fixed-point rendering; the game never formats a double, this is a
 * safety net for a future LOG("%f", ...). */
static void fmt_double(fmt_state *st, double d) {
    if (d != d) {
        fmt_string(st, "nan");
        return;
    }
    if (d < 0) {
        fmt_put(st, '-');
        d = -d;
    }
    unsigned long long ip = (unsigned long long) d;
    double frac = d - (double) ip;

    fmt_uint(st, ip, 10, 0);
    fmt_put(st, '.');
    for (int i = 0; i < 6; i++) {
        frac *= 10.0;
        int digit = (int) frac;
        if (digit > 9) {
            digit = 9;
        }
        fmt_put(st, (char) ('0' + digit));
        frac -= (double) digit;
    }
}

/*
 * format_into: render `format`/`ap` into st->out starting at st->len.
 * Returns the number of characters written.
 */
static size_t format_into(fmt_state *st, const char *format, va_list ap) {
    size_t start = st->len;

    while (*format != 0) {
        char c = *format++;

        if (c != '%') {
            fmt_put(st, c);
            continue;
        }

        size_t width = 0;
        int have_width = 0;
        int zero_pad = 0;
        while (*format == '-' || *format == '0' || *format == ' ' ||
               *format == '+') {
            if (*format == '0' && !zero_pad) {
                zero_pad = 1;
            }
            format++;
        }
        while (*format >= '0' && *format <= '9') {
            width = width * 10 + (size_t) (*format - '0');
            have_width = 1;
            format++;
        }
        if (*format == '.') {
            format++;
            while (*format >= '0' && *format <= '9') {
                format++;
            }
        }
        while (*format == 'l' || *format == 'h') {
            format++;   /* the game only ever uses plain sizes. */
        }

        char conv = *format++;
        size_t before = st->len;

        switch (conv) {
            case 'd':
            case 'i':
                fmt_int(st, (long long) va_arg(ap, int), 10);
                break;
            case 'u':
                fmt_uint(st, (unsigned long long) va_arg(ap, unsigned int), 10, 0);
                break;
            case 'x':
                fmt_uint(st, (unsigned long long) va_arg(ap, unsigned int), 16, 0);
                break;
            case 'X':
                fmt_uint(st, (unsigned long long) va_arg(ap, unsigned int), 16, 1);
                break;
            case 'o':
                fmt_uint(st, (unsigned long long) va_arg(ap, unsigned int), 8, 0);
                break;
            case 'c':
                fmt_put(st, (char) va_arg(ap, int));
                break;
            case 's':
                fmt_string(st, va_arg(ap, const char *));
                break;
            case 'p': {
                void *p = va_arg(ap, void *);
                fmt_put(st, '0');
                fmt_put(st, 'x');
                fmt_uint(st, (unsigned long long) (uintptr_t) p, 16, 0);
                break;
            }
            case 'f':
            case 'F':
                fmt_double(st, va_arg(ap, double));
                break;
            case '%':
                fmt_put(st, '%');
                break;
            default:
                fmt_put(st, '%');
                fmt_put(st, conv);
                break;
        }

        /* width: numeric conversions pad on the left (zero if requested). */
        if (have_width) {
            size_t body = st->len - before;
            if (body < width) {
                size_t pad = width - body;
                char pad_char = (zero_pad && conv != 's' && conv != 'p')
                                     ? '0' : ' ';
                if (before + width < st->cap) {
                    memmove(st->out + before + pad, st->out + before, body);
                    memset(st->out + before, pad_char, pad);
                    st->len = before + width;
                }
            }
        }
    }

    return st->len - start;
}

/* --- the stdio surface ---------------------------------------------------------------- */

int vfprintf(void *stream, const char *format, va_list ap) {
    fmt_state st;

    if (stream == 0) {
        return -1;
    }

    st.out = s_line;
    st.cap = sizeof s_line;
    st.len = s_line_len;
    {
        size_t n = format_into(&st, format, ap);
        s_line_len = st.len;
        return (int) n;
    }
}

int fprintf(FILE *stream, const char *format, ...) {
    va_list ap;
    int n;

    va_start(ap, format);
    n = vfprintf(stream, format, ap);
    va_end(ap);
    return n;
}

int snprintf(char *str, size_t size, const char *format, ...) {
    fmt_state st;
    va_list ap;
    size_t n;

    st.out = str;
    st.cap = size;
    st.len = 0;

    va_start(ap, format);
    n = format_into(&st, format, ap);
    va_end(ap);

    if (size != 0) {
        if (n >= size) {
            n = size - 1;
        }
        str[n] = 0;
    }
    return (int) n;
}

int sprintf(char *str, const char *format, ...) {
    fmt_state st;
    va_list ap;
    size_t n;

    st.out = str;
    st.cap = (size_t) 0x7FFFFFFF;  /* unbounded, like the real sprintf */
    st.len = 0;

    va_start(ap, format);
    n = format_into(&st, format, ap);
    va_end(ap);

    str[n] = 0;
    return (int) n;
}

int printf(const char *format, ...) {
    va_list ap;
    int n;

    va_start(ap, format);
    n = vfprintf(stderr, format, ap);
    va_end(ap);
    return n;
}

void shim_stdio_init(void) {
    s_line_len = 0;
}
