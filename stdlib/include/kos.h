#ifndef _KOS_H
#define _KOS_H

/*
 * <kos.h> — umbrella header. Including this pulls in the full KnightOS
 * userspace surface. Prefer the individual sub-headers for faster
 * parses; this exists for convenience and for the syntax-only check in
 * stdlib/README.md.
 */

#include <kos/compat.h>

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdarg.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include <knightos/system.h>
#include <knightos/display.h>
#include <knightos/filestreams.h>
#include <knightos/concurrency.h>
#include <knightos/corelib.h>

#endif /* _KOS_H */
