/*
 * stdio.h - freestanding subset for the UEFI build.
 *
 * The game's only use of stdio is its logging (log.h): fprintf to stderr
 * plus a newline fputc, both with format strings. This shim redirects that
 * to the UEFI console (StandardError, falling back to ConOut).
 */
#ifndef SHIM_STDIO_H_
#define SHIM_STDIO_H_ 1

#include <stddef.h>
#include <stdarg.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct _SHIM_FILE {
    int dummy;
} FILE;

extern FILE *const stderr;

#define EOF (-1)

int  fprintf(FILE *stream, const char *format, ...);
int  vfprintf(void *stream, const char *format, va_list ap);
int  snprintf(char *str, size_t size, const char *format, ...);
int  sprintf(char *str, const char *format, ...);
int  printf(const char *format, ...);
int  fputc(int c, FILE *stream);
void shim_stdio_init(void);

#ifdef __cplusplus
}
#endif

#endif /* SHIM_STDIO_H_ */
