# KnightOS stdlib shim for Clang

A Clang-parseable drop-in for the KnightOS userspace C headers. The
original headers are written against SDCC; this layer translates the
SDCC-specific constructs into forms Clang (and, by extension, the
llvm-z80 backend we're standing up in `kos-cc`) can handle.

> **AI-generated prototype.** Part of the [kos-c](https://github.com/MaxLeiter/kos-c) experiment produced by Claude Code; the headers have not been audited against real kernel/corelib entry points.

## Layout

```
stdlib/
├── README.md           this file
├── SURVEY.md           upstream sources + what SDCC-isms each uses
├── GAPS.md             known unresolved items
├── include/            header surface (add to -I)
│   ├── kos.h               umbrella header
│   ├── kos/compat.h        single source of SDCC/Clang translation macros
│   ├── errno.h
│   ├── stdarg.h  stdbool.h  stddef.h  stdint.h
│   ├── stdio.h   stdlib.h    string.h
│   └── knightos/
│       ├── concurrency.h   mutex / cond / signal
│       ├── corelib.h       corelib bindings (verbatim from upstream)
│       ├── display.h       SCREEN + drawing primitives
│       ├── filestreams.h   stream-handle I/O
│       └── system.h        memory / threads / power / input
└── examples/           syntax-only smoke tests
    ├── corelib_use.c
    ├── hello.c
    └── umbrella.c
```

## Translation strategy

Two compilers are supported through the same headers:

```
          ┌───────────────┐
          │   <kos.h>     │ ← user code includes this (or a sub-header)
          └──────┬────────┘
                 │
      ┌──────────▼──────────┐
      │   kos/compat.h      │ ← macros: KOS_NAKED, KOS_FASTCALL, …
      └────┬──────────┬─────┘
           │          │
   __SDCC ─┘          └─ __clang__
           │          │
     native keyword   __attribute__((…))
     (__naked, etc.)  (naked, z88dk_fastcall, …)
```

Every SDCC-specific keyword that appears in the KnightOS headers (or
that KOS application code is likely to use) is expressed as a `KOS_*`
macro in `kos/compat.h`. Downstream headers never mention the SDCC
keyword directly; the macro expands to the compiler-appropriate form.

For calling conventions specifically, v1 deliberately does **not** try
to mirror `__z88dk_fastcall` / `__z88dk_callee` on the Clang side — the
kos-c backend is being built from scratch with its own default ABI (see
`docs/abi.md`, in flight). Places where a specific register assignment
is load-bearing — KOS kernel syscalls and library calls — are expressed
as **inline-asm trampolines** that marshal args themselves. That is
ABI-stable regardless of the backend's chosen default. `KOS_FASTCALL` /
`KOS_CALLEE` exist on the Clang branch as no-ops, only so ported SDCC
code still parses.

For inline assembly (which is where SDCC and Clang diverge most
sharply), the shim provides `KOS_ASM(string)` for the Clang path.
Existing SDCC code that uses `__asm` … `__endasm;` continues to work
unchanged on SDCC; when migrated to Clang, those blocks are rewritten
into `KOS_ASM("…")` — one line at a time, as-needed. No automatic
translation is attempted.

## Validating the headers

The `examples/` directory contains the kcc sample program plus two
smoke tests. To verify the surface parses cleanly with host clang:

```sh
clang -fsyntax-only -Wall -Wextra -Wpedantic \
      -nostdinc -ffreestanding              \
      -I stdlib/include                     \
      stdlib/examples/hello.c
```

All three examples produce zero diagnostics. Once backend-scout's
llvm-z80 target lands, swap `-target host-default` for
`-target z80-unknown-knightos` — no header edits should be needed.

## Scope, explicitly

This task covers the **header surface only**. No syscall stubs, no crt0,
no libc implementation. Linking will fail (resolved externals), but
`-fsyntax-only` and `-c` will succeed, which is the bar we need for the
compiler-vs-compiler differential harness in task #1 and for wiring up
the `kos-cc` driver in task #2.

See `GAPS.md` for the list of things deferred to a later pass.
