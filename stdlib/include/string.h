#ifndef _STRING_H
#define _STRING_H

#include <stddef.h>

/*
 * Kernel provides strlen/strcpy/strcmp/strchr/toLower/toUpper/memset as
 * syscalls (see kernel src/00/jumptable.config). Everything else is
 * expected to be provided by a userspace string library or inlined by
 * the caller.
 */

size_t strlen(const char *s);
char  *strcpy(char *dest, const char *src);
char  *strncpy(char *dest, const char *src, size_t n);
int    strcmp(const char *s1, const char *s2);
int    strncmp(const char *s1, const char *s2, size_t n);
char  *strchr(const char *s, int c);
char  *strrchr(const char *s, int c);
char  *strcat(char *dest, const char *src);
char  *strncat(char *dest, const char *src, size_t n);

void  *memset(void *s, int c, size_t n);
void  *memcpy(void *dest, const void *src, size_t n);
void  *memmove(void *dest, const void *src, size_t n);
int    memcmp(const void *s1, const void *s2, size_t n);

#endif /* _STRING_H */
