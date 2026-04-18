#ifndef _STDINT_H
#define _STDINT_H

/*
 * Freestanding <stdint.h> for z80. Matches SDCC's sizes:
 *   char  = 1 byte, short = 2, int = 2, long = 4, long long = 8.
 * The kos-cc driver is responsible for setting int=2 on the Clang side;
 * these typedefs assume that.
 */

typedef signed char          int8_t;
typedef unsigned char        uint8_t;
typedef short                int16_t;
typedef unsigned short       uint16_t;
typedef long                 int32_t;
typedef unsigned long        uint32_t;
typedef long long            int64_t;
typedef unsigned long long   uint64_t;

typedef int8_t               int_least8_t;
typedef uint8_t              uint_least8_t;
typedef int16_t              int_least16_t;
typedef uint16_t             uint_least16_t;
typedef int32_t              int_least32_t;
typedef uint32_t             uint_least32_t;
typedef int64_t              int_least64_t;
typedef uint64_t             uint_least64_t;

typedef int8_t               int_fast8_t;
typedef uint8_t              uint_fast8_t;
typedef int16_t              int_fast16_t;
typedef uint16_t             uint_fast16_t;
typedef int32_t              int_fast32_t;
typedef uint32_t             uint_fast32_t;
typedef int64_t              int_fast64_t;
typedef uint64_t             uint_fast64_t;

typedef int16_t              intptr_t;
typedef uint16_t             uintptr_t;
typedef int32_t              intmax_t;
typedef uint32_t             uintmax_t;

#define INT8_MIN             (-128)
#define INT8_MAX             127
#define UINT8_MAX            255
#define INT16_MIN            (-32767-1)
#define INT16_MAX            32767
#define UINT16_MAX           65535U
#define INT32_MIN            (-2147483647L-1)
#define INT32_MAX            2147483647L
#define UINT32_MAX           4294967295UL

#define INTPTR_MIN           INT16_MIN
#define INTPTR_MAX           INT16_MAX
#define UINTPTR_MAX          UINT16_MAX

#define SIZE_MAX             UINT16_MAX

#endif /* _STDINT_H */
