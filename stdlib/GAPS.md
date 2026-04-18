# KOS stdlib shim — known gaps

Things the shim doesn't fully resolve and need follow-up before the
Clang path can actually build (rather than just syntax-check) userspace
code.

## 1. Backend ABI is in flight — attribute shims are placeholders

Scope change from team-lead (2026-04-17): we are building our own LLVM
z80 backend rather than adopting jacobly0's fork. The ABI is being
drafted in `docs/abi.md` (not yet present).

Implications already applied to the shim:
- `KOS_FASTCALL` / `KOS_CALLEE` on the Clang branch are **no-ops**, not
  attribute forms. The backend default ABI (expected: 16-bit args in
  HL/DE/BC, i8→A, i16→HL, i32→DEHL) will cover the common case, and
  places that need a specific ABI use inline-asm trampolines instead.
- `KOS_CRITICAL` still expands to `__attribute__((z80_critical))`; the
  spelling is provisional. If the backend doesn't expose it, callers
  should wrap the body in `di` / `ei` via `KOS_ASM(...)` and we'll
  retire the macro.
- `KOS_INTERRUPT` uses Clang's standard `__attribute__((interrupt))`,
  which most Clang-target backends accept; confirm with backend-scout.

Revisit these once `docs/abi.md` lands.

## 2. KOS-dictated calling conventions (constrains the backend)

Per team-lead: enumerate stdlib entry points whose ABI is dictated by
KOS itself — those constrain backend choices, not the other way around.

Two such ABIs appear in the shim surface:

### 2a. Kernel syscall ABI (jumptable + `pcall`)

Driven by `kernel.inc` macros in the KnightOS kernel. The call sequence
for a banked syscall is:
```
pcall(symbolName)   ; assembler macro, expands per jumptable entry:
; either  rst 0x20 / .dw symbolName    (trampoline in page 0)
;    or   call 0x4000 - ((hi+1)*3)     (direct call to fixed slot)
```
Register inputs/outputs are **per-syscall**, documented in the kernel's
per-routine header comments (e.g. `malloc`: size in BC → ptr in HL + Z
flag; `strlen`: string in HL → length in BC; etc.). There is no single
uniform convention; each syscall is a hand-written asm routine.

Implication for our backend: the backend does not need to speak a KOS
syscall convention natively. All syscalls are reached through
hand-written trampolines (equivalent of SDCC's `__naked` + inline asm)
that do their own arg marshalling. The backend only needs:
- a stable way to call a trampoline (standard call ABI is fine)
- a way to preserve the caller's registers across a `rst 0x20` (IX/IY
  are callee-saved per KOS convention; the trampoline handles AF/BC/
  DE/HL).

### 2b. Library call ABI (corelib / user-loaded libraries)

Driven by the library loader in the kernel. The call sequence is:
```
rst 0x10
.db   _LIBRARY_ID         ; 8-bit library id (corelib = 0x02)
call  _ENTRY_OFFSET       ; entry number within the library
```
As with syscalls, register inputs/outputs are per-entry; see
`corelib/bindings.c` for the 18 corelib entries (each uses a distinct
arg-marshalling pattern via `pop/push` sequences). Again, these are
reached through hand-written trampolines — the backend only needs the
standard call ABI.

### 2c. Userspace entry point (main)

Defined by `crt0.asm` in `sdk/templates/c/`. `_main` is called as a
standard `void main(void)` — no args, no return value used (the
program exits via `pcall(exitThread)` from crt0). No ABI constraint
beyond "call `_main` with the default calling convention".

### 2d. What does NOT constrain the backend

- No `__sfr`-style I/O in the userspace surface — KOS routes all I/O
  through syscalls.
- No interrupt handlers in userspace — ISRs live in the kernel.
- No variadic syscalls — `printf` is a userspace library, not a
  syscall; its ABI is up to us.

**Summary for backend-scout:** pick whatever default ABI is easiest to
lower; KOS does not impose a uniform convention. Trampolines handle the
real ABIs via inline asm.

## 3. `__sfr` port I/O

KnightOS userspace does not access I/O ports directly — everything goes
through kernel syscalls — so `KOS_SFR` is untested. If/when port I/O
support is needed (kernel-side only?), revisit.

## 4. `__bit` → `_Bool`

SDCC's `__bit` is a true 1-bit storage class; on Clang we fall back to
`_Bool`. Code that assumed packed bit storage (e.g. 8 flags in one
byte) will get 8 bytes instead. No observed usage in KOS headers, but
flagged here for third-party ports.

## 5. `pcall` / `kld` macros are assembler-side only

The SDCC-originated `pcall(name)` / `kld(reg, imm)` macros only work
because `scas` defines them in `kernel.inc`. When `kos-cc` lowers a
function call that targets a banked syscall, it must emit the
equivalent of `pcall` itself — either by open-coding the
`rst 0x20 / .dw target` sequence or by calling into a linker-resolved
trampoline. This is a codegen concern, not a header concern, but worth
capturing so the next person linking things up remembers.

## 6. Reconstructed `knightos/*.h` vs upstream

`display.h`, `system.h`, `filestreams.h`, `concurrency.h` are
reconstructed from indirect evidence (the kernel jumptable names, the
corelib header's use of `SCREEN`, and the sample program in
`sdk/templates/c/main.c`). They are *plausible* but not verified
against the real installed `/include/knightos/*.h` headers shipped with
a built KnightOS image.

To reconcile, mount or unpack a built `kernel-headers.pkg` (produced by
`make kernel-headers-VERSION.pkg` in the kernel repo) and diff its
`include/knightos/` against this shim. Any signature mismatches should
be fixed in this shim, not the other way around.

## 7. Missing stdlib pieces

Intentionally not shimmed in this pass:
- `<math.h>`  — KOS has no FP support in the kernel; SDCC's float lib
  is userspace only and has no Clang counterpart yet.
- `<time.h>`  — KOS kernel exposes no wall-clock API.
- `<setjmp.h>` — z80 calling conv makes this hairy; add when a caller
  actually needs it.
- `<signal.h>` — KOS "signals" are the kernel's wakeup primitive, not
  POSIX signals; exposed through `<knightos/concurrency.h>` instead.

## 8. `stdarg.h` on SDCC

The SDCC branch uses `#include_next <stdarg.h>` on the assumption that
SDCC's bundled stdarg is reachable. If kos-c is ever invoked in a pure
`-nostdinc` SDCC mode, this will break; add an SDCC-specific va_list
definition if that becomes a real use case.
