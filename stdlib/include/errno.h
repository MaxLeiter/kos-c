#ifndef _ERRNO_H
#define _ERRNO_H

/*
 * KnightOS kernel error codes. Values taken from the kernel source
 * (src/00/errors.asm). Userspace code receives these as 8-bit values in
 * register A; we expose them as int for C-level ergonomics.
 *
 * This list tracks kernel 0.6.x. If the kernel adds new errors, extend
 * this file and leave existing numbering untouched — the constants are
 * ABI.
 */

extern int errno;

#define errUnknown           0x01
#define errInsufficientPermission 0x02
#define errFileNotFound      0x03
#define errDirectoryNotFound 0x04
#define errUnsupported       0x05
#define errOutOfMemory       0x06
#define errInvalidLibrary    0x07
#define errNoLibraryContext  0x08
#define errInvalidHeader     0x09
#define errReadOnly          0x0A
#define errStreamFull        0x0B
#define errEndOfStream       0x0C
#define errFileExists        0x0D
#define errTooManyStreams    0x0E
#define errNoSuchFileSystem  0x0F
#define errNoSuchDevice      0x10
#define errInvalidValue      0x11
#define errNotImplemented    0x12

#endif /* _ERRNO_H */
