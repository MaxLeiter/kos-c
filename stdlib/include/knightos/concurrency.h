#ifndef _KNIGHTOS_CONCURRENCY_H
#define _KNIGHTOS_CONCURRENCY_H

#include <kos/compat.h>

/*
 * Kernel concurrency primitives. Each object is an opaque byte block
 * sized to hold the kernel's internal state; the kernel initializes the
 * contents via the *_init syscalls — callers only provide storage.
 */

typedef unsigned char mutex_t[4];
typedef unsigned char cond_t [4];

void mutex_init  (mutex_t *m);
void mutex_lock  (mutex_t *m);
void mutex_unlock(mutex_t *m);

void cond_init       (cond_t *c);
void cond_wait       (cond_t *c, mutex_t *m);
void cond_notify_one (cond_t *c);
void cond_notify_all (cond_t *c);

/* Signal API (kernel-internal wakeups). */
typedef unsigned char signal_t;
signal_t create_signal(void);
void     read_signal  (signal_t s);

#endif /* _KNIGHTOS_CONCURRENCY_H */
