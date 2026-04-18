#ifndef _KOS_COMPAT_H
#define _KOS_COMPAT_H

/*
 * kos/compat.h — SDCC → Clang compatibility shims for KnightOS headers.
 *
 * Every SDCC-specific keyword, attribute, or inline-asm construct used in the
 * KnightOS userspace headers is macro-ized here. Downstream headers use the
 * macros; this header resolves them to whichever the current compiler
 * understands.
 *
 * Two targets are supported:
 *   - __SDCC      : original SDCC toolchain used by kcc. Macros expand to the
 *                   native SDCC keyword.
 *   - __clang__   : kos-cc's Clang driver targeting our out-of-tree llvm-z80
 *                   backend. Macros expand to __attribute__ forms or to empty,
 *                   and inline __asm blocks are rewritten into GCC-style asm()
 *                   trampolines.
 *
 * Anything ambiguous between the two is documented in stdlib/GAPS.md.
 */

/* ------------------------------------------------------------------ */
/* Calling conventions                                                */
/* ------------------------------------------------------------------ */

/*
 * We don't try to mirror SDCC's z88dk calling conventions on the Clang
 * side. The kos-c backend (see docs/abi.md, in flight) defines its own
 * default ABI — likely first 16-bit args in HL/DE/BC, i8 return in A,
 * i16 in HL, i32 in DEHL. That ABI is the *default* for all functions
 * compiled by kos-cc; there is no `KOS_FASTCALL` attribute because the
 * default already covers the common case.
 *
 * The only places where a specific register assignment is load-bearing
 * are:
 *   - KOS kernel syscall thunks  (ABI dictated by kernel.inc's PCALL)
 *   - KOS library call thunks    (ABI dictated by `rst 0x10 / .db LIB_ID
 *                                 / call OFFSET` — see corelib.h)
 *   - Hand-written asm bindings  (e.g. corelib/bindings.c)
 *
 * For those, v1 of the shim uses **inline-asm trampolines**, not
 * attribute annotations. The asm directly pops args off the caller-set
 * stack and marshals them into the registers the kernel/library
 * expects. That approach is stable regardless of which default ABI the
 * backend settles on.
 *
 * KOS_FASTCALL / KOS_CALLEE are kept as no-ops on Clang so that ported
 * third-party SDCC code still parses; any such port will need to be
 * re-examined by hand when the backend ABI lands.
 */
#if defined(__SDCC)
#  define KOS_FASTCALL   __z88dk_fastcall
#  define KOS_CALLEE     __z88dk_callee
#  define KOS_STDCALL    /* SDCC default z80 cconv */
#elif defined(__clang__)
#  define KOS_FASTCALL   /* see comment above; no-op until ABI lands */
#  define KOS_CALLEE     /* see comment above; no-op until ABI lands */
#  define KOS_STDCALL    /* backend default — always applies */
#else
#  define KOS_FASTCALL
#  define KOS_CALLEE
#  define KOS_STDCALL
#endif

/* ------------------------------------------------------------------ */
/* Function-body attributes (naked / critical / interrupt / banked)   */
/* ------------------------------------------------------------------ */

#if defined(__SDCC)
#  define KOS_NAKED      __naked
#  define KOS_CRITICAL   __critical
#  define KOS_INTERRUPT  __interrupt
#  define KOS_BANKED     __banked
#elif defined(__clang__)
   /*
    * Attribute names here are Clang-standard (`naked`, `interrupt`);
    * `z80_critical` is a placeholder — the kos-c backend may spell it
    * differently or not expose it at all (in which case callers should
    * wrap the body in `di` / `ei` via inline asm). Tracked in GAPS.md.
    *
    * Banked calls on SDCC (`__banked`) emit a trampoline that swaps the
    * MMU page register. KnightOS does banking via `rst 0x20` / `rst 0x10`
    * syscalls rather than compiler-emitted trampolines, so on Clang this
    * is a no-op — the syscall trampolines handle the bank switch
    * themselves.
    */
#  define KOS_NAKED      __attribute__((naked))
#  define KOS_CRITICAL   __attribute__((z80_critical))
#  define KOS_INTERRUPT  __attribute__((interrupt))
#  define KOS_BANKED
#else
#  define KOS_NAKED
#  define KOS_CRITICAL
#  define KOS_INTERRUPT
#  define KOS_BANKED
#endif

/* ------------------------------------------------------------------ */
/* I/O port declarations (__sfr)                                      */
/* ------------------------------------------------------------------ */

#if defined(__SDCC)
   /*
    * SDCC:  __sfr __at(0x04) keypad_port;
    *        __sfr __banked __at(0x10) lcd_command;
    */
#  define KOS_SFR(port)          __sfr __at(port)
#  define KOS_SFR_BANKED(port)   __sfr __banked __at(port)
#elif defined(__clang__)
   /*
    * llvm-z80 uses address-space qualifiers for I/O. Fall back to a plain
    * volatile unsigned char at a fixed address for now; the kos-cc driver
    * rewrites accesses to IN/OUT instructions at codegen time. See GAPS.md.
    */
#  define KOS_SFR(port) \
       __attribute__((address_space(1), address(port))) volatile unsigned char
#  define KOS_SFR_BANKED(port)   KOS_SFR(port)
#else
#  define KOS_SFR(port)          volatile unsigned char
#  define KOS_SFR_BANKED(port)   volatile unsigned char
#endif

/* ------------------------------------------------------------------ */
/* Bit types                                                          */
/* ------------------------------------------------------------------ */

#if defined(__SDCC)
   /* SDCC provides the real __bit single-bit type. */
#  define KOS_BIT       __bit
#else
   /*
    * Clang has no single-bit storage class on z80. Use _Bool; the ABI
    * difference is invisible to C-level callers but wastes 7 bits per
    * variable. Code that relies on packed bit storage should use
    * bitfields instead.
    */
#  define KOS_BIT       _Bool
#endif

/* ------------------------------------------------------------------ */
/* Inline assembly                                                    */
/* ------------------------------------------------------------------ */

/*
 * SDCC's inline asm is:
 *     __asm
 *       ld a, 1
 *       ret
 *     __endasm;
 *
 * GCC/Clang use the asm() statement. KOS_ASM wraps the body so banked
 * syscall wrappers in corelib and friends can share one spelling.
 *
 * Callers should write:
 *     KOS_ASM(
 *       "pop de\n"
 *       "rst 0x10\n"
 *       ".db _CORELIB_ID\n"
 *       "call _CORELIB_APPGETKEY\n"
 *       "push de\n"
 *     );
 *
 * On SDCC the macro expands to the __asm/__endasm block; on Clang to a
 * bare asm volatile().
 */
#if defined(__SDCC)
   /* SDCC's __asm ... __endasm accepts raw assembly tokens, not C strings.
    * We can't literally produce that from a single macro argument without
    * the caller writing the unquoted form, so the SDCC branch simply
    * re-exports the native spelling: the shim-free SDCC build keeps using
    * __asm/__endasm directly (as corelib's bindings.c does today), and
    * KOS_ASM is reserved for Clang trampolines.
    */
#  define KOS_ASM(body)  /* use raw __asm ... __endasm on SDCC */
#elif defined(__clang__)
#  define KOS_ASM(body)  __asm__ __volatile__ (body)
#else
#  define KOS_ASM(body)  ((void)0)
#endif

/* ------------------------------------------------------------------ */
/* pcall / kld macros                                                 */
/* ------------------------------------------------------------------ */

/*
 * KnightOS assembly uses `pcall(target)` / `kld(reg, imm)` macros defined
 * in kernel.inc (assembly-side). When C wrappers embed them via inline
 * asm, the assembler resolves them — no C-level support is needed. These
 * macros are documented here only so readers know they're intentional.
 *
 *   pcall(target)  — paged call through the kernel jumptable:
 *                      rst 0x20 / .dw target   (when target & 0xFF != 0)
 *                      call 0x4000 - (hi+1)*3  (otherwise)
 *   kld(reg, imm)  — relocatable load handled by scas's linker
 *   rst 0x10 / .db <lib_id> / call <offset>  — library call (corelib etc.)
 */

#endif /* _KOS_COMPAT_H */
