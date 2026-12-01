/*
 * stdlib.h - freestanding subset for the UEFI build.
 *
 * Allocation goes through the UEFI boot-services memory pool
 * (AllocatePool / FreePool); everything else the game touches is the small
 * arithmetic and string-conversion core. There is no environment in UEFI,
 * so getenv() always returns null and putenv() is a no-op that accepts its
 * argument (it is only called on the SDL1 code path, which the firmware
 * build does not compile).
 */
#ifndef SHIM_STDLIB_H_
#define SHIM_STDLIB_H_ 1

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1

void *malloc(size_t size);
void *calloc(size_t nmemb, size_t size);
void *realloc(void *ptr, size_t size);
void  free(void *ptr);

int    abs(int j);
long   labs(long j);

void   qsort(void *base, size_t nmemb, size_t size,
             int (*compar)(const void *, const void *));

char  *getenv(const char *name);
int    putenv(const char *string);

void   exit(int status);

#ifdef __cplusplus
}
#endif

#endif /* SHIM_STDLIB_H_ */
