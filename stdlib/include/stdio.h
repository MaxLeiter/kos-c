#ifndef _STDIO_H
#define _STDIO_H

#include <stddef.h>
#include <stdarg.h>

/*
 * KnightOS has no POSIX FILE streams. Userspace uses the kernel's
 * filestream syscalls via <knightos/filestreams.h> (open/read/write by
 * handle). This header exists only so third-party C that does
 * `#include <stdio.h>` can still parse; printf-family functions map to
 * the display / serial log wrappers when available.
 */

typedef unsigned char FILE;   /* opaque filestream handle */

#define EOF (-1)

int  printf(const char *fmt, ...);
int  sprintf(char *buf, const char *fmt, ...);
int  snprintf(char *buf, size_t n, const char *fmt, ...);
int  vsprintf(char *buf, const char *fmt, va_list ap);
int  vsnprintf(char *buf, size_t n, const char *fmt, va_list ap);

int  puts(const char *s);
int  putchar(int c);

#endif /* _STDIO_H */
