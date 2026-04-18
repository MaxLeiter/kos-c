# kos-c

A Clang+LLVM-based C→Z80 toolchain for KnightOS. Intended to complement (and eventually replace) [KCC](https://github.com/KnightOS/kcc) with a modern frontend (Clang), a from-scratch LLVM z80 backend, and KCC's battle-tested peephole optimizer reused as a post-processor.

> **AI-generated prototype.** This repository was produced by Claude Code as an experiment. It has not been audited line-by-line and is not production-ready — treat every file as a starting point for human review.

## Status

Early prototype. See `docs/architecture.md` and `docs/phase-b-tasks.md`.

## Cloning

This repo uses a submodule for LLVM. Clone with `--recurse-submodules`:

```
git clone --recurse-submodules https://github.com/MaxLeiter/kos-c.git
```

The submodule points at [`MaxLeiter/llvm-project`](https://github.com/MaxLeiter/llvm-project) on the `kos-z80-backend` branch — a fork of upstream LLVM 21.x (`llvmorg-21.1.8`) with a Z80 target triple and Clang `TargetInfo` registered.

## Layout

- `llvm-z80/` — our from-scratch LLVM z80 backend (out-of-tree target against pinned upstream LLVM 21.x)
- `kos-peep/` — standalone z80 peephole optimizer extracted from KCC (GPL-2.0)
- `driver/` — `kos-cc` driver wrapping `clang -target z80 | llc | kos-peep | as`
- `stdlib/` — KOS stdlib headers + shims adapted for Clang
- `tests/corpus/` — C source snippets used for differential testing against KCC
- `tests/harness/` — runners: emulator-based behavioral tests + codesize diffs vs KCC
- `third_party/llvm-project/` — pinned upstream LLVM 21.x submodule (`llvmorg-21.1.8`)
- `scripts/` — build, bench, bootstrap helpers

## Known limitations (v1)

- **No varargs.** `printf` / `scanf` and any other variadic C functions are not supported by `kos-cc` v1. Corpus programs route formatted output through KOS syscall trampolines in `kos_io.s` instead. See `docs/abi.md` §Varargs. We expect to revisit after the M5 corpus gate goes green.
- **Single target triple.** Only `z80-unknown-knightos-eabi`. No eZ80, no GB-Z80, no R2K/R3K.
- **Text asm only.** `kos-cc` emits `.s` for a downstream z80 assembler; no direct object / ROM emission.

## License

The toolchain distribution is GPL-2.0 because it bundles KCC-derived code (`kos-peep`). The driver, stdlib shims, and test harness are independently licensable; see per-directory LICENSE notes as they land.
