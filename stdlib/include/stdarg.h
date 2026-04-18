#ifndef _STDARG_H
#define _STDARG_H

#if defined(__clang__) || defined(__GNUC__)
typedef __builtin_va_list va_list;
#  define va_start(ap, last) __builtin_va_start(ap, last)
#  define va_arg(ap, type)   __builtin_va_arg(ap, type)
#  define va_end(ap)         __builtin_va_end(ap)
#  define va_copy(dst, src)  __builtin_va_copy(dst, src)
#elif defined(__SDCC)
   /* SDCC defines va_list itself; include the bundled header. */
#  include_next <stdarg.h>
#else
typedef char *va_list;
#  define va_start(ap, last) ((ap) = (va_list)&(last) + sizeof(last))
#  define va_arg(ap, type)   (*(type *)((ap) += sizeof(type), (ap) - sizeof(type)))
#  define va_end(ap)         ((ap) = (va_list)0)
#endif

#endif /* _STDARG_H */
