# AGENTS.md

Context and conventions for AI agents (and humans) contributing to kos-c.

## Project shape

kos-c is a C→Z80 toolchain for KnightOS built on Clang + a from-scratch out-of-tree LLVM backend + an extracted-from-KCC peephole optimizer. See `README.md` and `docs/architecture.md`.

## Read-only references

- `/Users/max/Documents/knightos/kcc/` — KCC (KnightOS's SDCC fork). GPL-2.0. **Never modify** — we read it for reference, extract `peep.c` + `peeph-z80.def` into our own tree, and measure against its output.
- `/Users/max/Documents/knightos/` — other KnightOS repos (kernel, libraries, kernel-headers if present). Read-only reference for stdlib porting.

## Design sources of truth

- `docs/architecture.md` — pipeline and component overview.
- `docs/backend-design.md` — LLVM z80 backend design (drafted by `backend-scout`).
- `docs/abi.md` — calling conventions (drafted by `backend-scout`, consumed by `stdlib-porter`).
- `docs/phase-b-tasks.md` — draft backend-implementation task decomposition.

## Rules

1. **Out-of-tree LLVM target.** Do not fork `llvm-project`. Our backend lives in `llvm-z80/` and grafts onto a pinned `third_party/llvm-project` submodule (LLVM 21.x).
2. **GPL-2.0 bubble around `kos-peep`.** Anything linking or including extracted KCC code stays GPL-2.0. The rest of the repo is intentionally kept separable.
3. **Asm-only MC layer for v1.** We emit text asm. Object/ELF emission is a future concern.
4. **Differential testing is load-bearing.** Every backend milestone must pass a behavioral diff vs KCC under the emulator before the milestone is considered done.
5. **No hand-tuned register allocator work up front.** Use LLVM's default allocator until measurements demand otherwise.

## Team coordination

- Team: `kos-c` (`~/.claude/teams/kos-c/config.json`).
- Roles: `team-lead`, `backend-scout`, `peep-extractor`, `stdlib-porter`, `test-harness`. Backend specialists (`backend-tablegen`, `backend-isel`, `backend-frame`, `backend-mc`) spawn in Phase B.
- Task list at `~/.claude/tasks/kos-c/`.
- Coordinate via SendMessage, not by polling files.
