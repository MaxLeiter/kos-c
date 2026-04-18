#ifndef _STDLIB_H
#define _STDLIB_H

#include <stddef.h>

/*
 * KnightOS exposes allocation via kernel syscalls (malloc/free/calloc/
 * realloc/memoryAvailable). The wrappers live in knightos/system.h; this
 * header re-exports the C-standard spellings.
 *
 * Only the header surface is declared here — actual syscall stubs are
 * generated out of the kernel jumptable.
 */

void *malloc(size_t size);
void *calloc(size_t nmemb, size_t size);
void *realloc(void *ptr, size_t size);
void  free(void *ptr);

void  abort(void) __attribute__((noreturn));
void  exit(int status) __attribute__((noreturn));

int   atoi(const char *nptr);
long  atol(const char *nptr);

#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1

#define RAND_MAX 32767
int  rand(void);
void srand(unsigned int seed);

#endif /* _STDLIB_H */
