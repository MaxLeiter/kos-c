#ifndef _KNIGHTOS_SYSTEM_H
#define _KNIGHTOS_SYSTEM_H

#include <kos/compat.h>
#include <stddef.h>
#include <stdbool.h>

/*
 * Kernel system syscalls. Names track src/00/jumptable.config in the
 * KnightOS kernel; the underlying mechanism is `rst 0x20 / .dw target`
 * or a banked call patched by `patchrom` at kernel build time.
 *
 * Callers should not care about the call mechanism — the linker resolves
 * the symbols to trampolines at link time.
 */

/* ------------------------------------------------------------------ */
/* Memory                                                             */
/* ------------------------------------------------------------------ */

/* Memory syscalls are also re-exported via <stdlib.h> and <string.h>
 * with their ISO C spellings. Including both this header and those is
 * supported — the declarations are redeclared-compatible. */
void  *malloc (size_t size);
void   free   (void *ptr);
void  *calloc (size_t nmemb, size_t size);
void  *realloc(void *ptr, size_t size);
void  *memset (void *dest, int c, size_t n);
size_t memory_available(void);

/* ------------------------------------------------------------------ */
/* Threading                                                          */
/* ------------------------------------------------------------------ */

typedef unsigned char thread_id_t;

thread_id_t start_thread(void (*entry)(void), unsigned char stack_size);
thread_id_t launch_program(const char *path);
thread_id_t get_current_thread_id(void);
void        exit_thread(void) __attribute__((noreturn));
void        kill_thread(thread_id_t tid);
void        kill_current_thread(void) __attribute__((noreturn));
void        suspend_current_thread(void);
void        resume_thread(thread_id_t tid);
void        context_switch(void);
bool        check_thread(thread_id_t tid);

/* ------------------------------------------------------------------ */
/* Power / boot                                                       */
/* ------------------------------------------------------------------ */

void boot(void)           __attribute__((noreturn));
void reboot(void)         __attribute__((noreturn));
void suspend_device(void);

/* ------------------------------------------------------------------ */
/* Input                                                              */
/* ------------------------------------------------------------------ */

/* Blocks until a key is pressed. Returns the raw keycode. */
unsigned char wait_key(void);

/* Returns the current key (0 if none), without blocking. */
unsigned char get_key(void);

/* Discards any pending keypresses. */
void          flush_keys(void);

unsigned char get_scan_code(void);

/* ------------------------------------------------------------------ */
/* Misc                                                               */
/* ------------------------------------------------------------------ */

unsigned short get_random(void);
void           sleep(unsigned short ticks);
unsigned char  get_battery_level(void);

#endif /* _KNIGHTOS_SYSTEM_H */
