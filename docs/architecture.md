# Architecture

## Pipeline

```
   .c  ──▶  clang -target z80-unknown-knightos -emit-llvm ──▶  .ll
   .ll ──▶  llc (llvm-z80 backend) ──▶  .s (z80 asm)
   .s  ──▶  kos-peep (KCC peeph-z80.def rules) ──▶  .s'
   .s' ──▶  z80 assembler + KOS linker ──▶  .rom / .kos executable
```

## Components

### `kos-peep` (GPL-2.0)
Standalone binary extracted from `/Users/max/Documents/knightos/kcc/src/backend/peep.c` + `peeph-z80.def`. Reads z80 asm on stdin, emits optimized asm on stdout. No dependency on SDCC's iCode IR — the peephole engine is text-in / text-out.

### `llvm-z80` (our code, out-of-tree LLVM target)
A **fresh** LLVM z80 backend written from scratch under `/llvm-z80/`, grafted onto a pinned upstream LLVM 21.x submodule (`llvmorg-21.1.8`) under `third_party/llvm-project` via a symlink into `llvm/lib/Target/Z80` at configure time. We deliberately do **not** vendor any existing z80 LLVM fork — staleness, eZ80-centric assumptions, and non-upstream debt outweigh the head start. Templated on LLVM's AVR backend (closest precedent: 8-bit, small reg file). See `docs/backend-design.md` (design), `docs/build-llvm.md` (how to build), and `docs/abi.md` (calling convention).

### `kos-cc` driver
Thin wrapper that composes the pipeline, adds default include paths for `stdlib/`, and chooses the right linker incantation for KOS. Written in whatever is easiest — likely a short shell or Rust binary.

### stdlib
Header shims that expose KOS syscalls/runtime to Clang-compiled code. Where KCC uses SDCC-specific attributes (`__naked`, `__z88dk_fastcall`, etc.), we provide Clang-compatible equivalents (`__attribute__((naked))`, explicit calling conventions, or inline asm trampolines).

### Test harness
- **Behavioral**: compile corpus with both KCC and kos-cc, run both binaries under a z80 emulator (z80e or spasm-ng sim), compare memory/registers at halt.
- **Codesize**: compare `.rom` sizes across the corpus. Per-function size regressions flagged.
- **Golden asm**: for a curated set, snapshot the emitted asm so peephole/codegen changes are reviewable.

## Non-goals (for now)

- Beating KCC on codesize across the board. Acceptable first milestone: within 2× on a 20-program corpus.
- Upstreaming to llvm-project. Our distribution is GPL-2.0 anyway due to kos-peep.
- Supporting targets other than z80-knightos.
