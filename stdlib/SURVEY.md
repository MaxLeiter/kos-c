# KOS stdlib header survey

## Upstream header sources

The KnightOS userspace C headers are not hosted as a single repository.
They are assembled from two upstreams plus build-time generation:

| Source                                                        | What it produces |
|---------------------------------------------------------------|------------------|
| `github.com/KnightOS/kernel` — `headers/kernel.h.start` / `.end` | PCALL macro + wrapper for the generated `kernel.h` |
| Same repo — `src/NN/jumptable.config`                          | Syscall names, fed through `patchrom` → `NN.h` symbol tables |
| `github.com/KnightOS/corelib` — `corelib.h` / `bindings.c`     | User-facing corelib wrappers; uses `__naked` + `__asm`/`__endasm` around `rst 0x10 / .db _CORELIB_ID / call OFFSET` |
| `sdk/templates/c/`                                             | Demonstrates the expected public surface: `<knightos/display.h>`, `<knightos/system.h>` |

The `knightos/*.h` public headers themselves are shipped as a built
package (`kernel-headers.pkg` per `headers/package.config`, public domain
licence) installed into `/include/knightos/`. I could not locate a raw
source tree for those specific files in any KnightOS org repo that I
could fetch without auth, so the headers under
`stdlib/include/knightos/` are **reconstructed** from:

1. The corelib.h API that references them (`SCREEN`, `draw_string`, …).
2. The kernel jumptable.config (authoritative list of syscall names).
3. The kcc sample program (`sdk/templates/c/main.c`) which shows exact
   function signatures used by userspace.
4. The kernel README and `doc/` directory describing the ABI.

Any drift from the real upstream is tracked in `GAPS.md`.

## SDCC-specific constructs observed

| Construct                    | Where it appears                              | Purpose |
|------------------------------|-----------------------------------------------|---------|
| `__naked`                    | `corelib/bindings.c` — `app_get_key`, `app_wait_key`, `get_character_input` | Suppress SDCC's prologue/epilogue so the hand-written asm can manage the stack directly |
| `__asm` / `__endasm`         | all of `bindings.c`; crt0.asm isn't C but calls syscalls via this style | Embed raw z80 asm in C source |
| `__z88dk_fastcall`           | not observed in corelib/kernel headers but is the SDCC idiom for 1-arg-in-HL; likely used in third-party headers | Calling convention |
| `__z88dk_callee`             | same as above                                 | Callee pops stack args |
| `__banked`                   | not in the headers we inspected; produced by SDCC when linking across pages | Bank-switching trampoline |
| `__critical`                 | not observed in userspace headers; used by kernel | Disable interrupts for the function body |
| `__interrupt`                | not observed; kernel-only                     | Mark function as an ISR |
| `__sfr __at(port)`           | not in corelib/kernel headers — KOS does I/O via kernel syscalls, not direct port access | Fixed-port I/O decl |
| `__bit`                      | not observed                                  | 1-bit storage class |
| `pcall(name)` assembly macro | crt0.asm (`pcall(exitThread)`); banked call through jumptable | Expands to `rst 0x20 / .dw target` or direct `call` depending on low byte of target |
| `kld(reg, imm)` asm macro    | crt0.asm relocation loop                      | Relocatable load, resolved by the scas linker |
| `rst 0x10 / .db LIB_ID / call OFFSET` inline asm | every corelib binding        | Library call convention (bypasses the kernel jumptable; routed through the library loader) |

The only constructs that show up in the *public C-visible* surface are
`__naked` and the `__asm`/`__endasm` pair — and those appear only in the
corelib *implementation* file, not in the headers. The headers
themselves (`corelib.h`, `knightos/*.h`) are pure C declarations once
the typedefs (`SCREEN`, `SPRITE`, stream handles) are defined.

This makes the shim job small: the headers parse as standard C under
Clang with trivial adjustments. The compatibility layer is mostly
forward-looking — to cover the calling-convention and inline-asm shims
that user code *will* need once it moves from SDCC to Clang.

## Shim layout

```
stdlib/include/
├── kos.h                   umbrella header
├── kos/compat.h            SDCC → Clang macro translations
├── errno.h                 kernel error codes
├── stdarg.h  stdbool.h  stddef.h  stdint.h
├── stdio.h   stdlib.h    string.h       (C stdlib surface)
└── knightos/
    ├── concurrency.h       mutex/cond/signal
    ├── corelib.h           corelib bindings (verbatim from upstream)
    ├── display.h           SCREEN + drawing primitives
    ├── filestreams.h       open/read/write/seek + FS ops
    └── system.h            memory, threads, power, input
```

## Validation

```
clang -target arm64-apple-darwin           \   # host clang
      -fsyntax-only -Wall -Wextra -Wpedantic \
      -nostdinc -ffreestanding              \
      -I stdlib/include                     \
      stdlib/examples/hello.c
```

passes with zero diagnostics for all three examples in
`stdlib/examples/`. Host clang is used because the task only requires
syntax-only parseability; z80 codegen is backend-scout's responsibility.

Once the llvm-z80 fork lands, replace the host target with
`-target z80-unknown-knightos` — no header changes should be required,
only the compat.h branches already guarded on `__clang__`.
