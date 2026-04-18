#ifndef _KNIGHTOS_FILESTREAMS_H
#define _KNIGHTOS_FILESTREAMS_H

#include <kos/compat.h>
#include <stddef.h>
#include <stdbool.h>

/*
 * Kernel filestream API. Handles are 8-bit indices into a kernel-
 * managed stream table. Errors are reported via errno (see <errno.h>).
 *
 * Tracks jumptable entries in the "Filestreams" / "Filesystem" sections
 * of kernel src/00/jumptable.config.
 */

typedef unsigned char stream_t;

#define STREAM_INVALID 0xFF

stream_t open_file_read (const char *path);
stream_t open_file_write(const char *path);
void     close_stream(stream_t s);
void     flush_stream(stream_t s);

/* Single-byte / word reads. Return 0 on error — use errno to distinguish. */
unsigned char  stream_read_byte(stream_t s);
unsigned short stream_read_word(stream_t s);

/* Buffer I/O. `length` is a 16-bit count; returns number of bytes
 * transferred. */
size_t stream_read_buffer (stream_t s, void *dest, size_t length);
size_t stream_write_buffer(stream_t s, const void *src, size_t length);

void   stream_write_byte(stream_t s, unsigned char b);
void   stream_write_word(stream_t s, unsigned short w);

/* Current byte offset within the stream. */
unsigned long stream_get_pos(stream_t s);
void          stream_seek  (stream_t s, unsigned long pos);

/* ------------------------------------------------------------------ */
/* Filesystem queries                                                 */
/* ------------------------------------------------------------------ */

bool file_exists     (const char *path);
bool directory_exists(const char *path);
void delete_file     (const char *path);
void create_directory(const char *path);
void rename_file     (const char *src, const char *dst);
void create_symlink  (const char *target, const char *linkpath);

#endif /* _KNIGHTOS_FILESTREAMS_H */
