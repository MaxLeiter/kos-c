# Emulator choice: libz80e, linked into our own `kos_runner`

The differential harness does not use any of z80e's stock frontends
directly. Instead it links **libz80e** (z80e's emulator core) into a
small runner at `tests/harness/runner/kos_runner.c`. The runner
implements a **halt-with-result** protocol:

1. Load a flat binary at `0x0100`.
2. Configure all four TI-memory-map banks as RAM so the full 64K is
   writable (mirroring what `zex` does).
3. Set PC = `0x0100` and execute in cycle chunks until
   `cpu->halted` becomes true, the cycle budget is exhausted, or
   `--max-cycles` fires.
4. Read the int32 result cell and status byte back from RAM and
   print a single machine-parseable line:

   ```
   status=<u> result=<i32> cycles=<n> halted=<0|1>
   ```

5. Exit 0 iff the program halted cleanly and reported `status=1`
   (`KOS_TEST_STATUS_OK`).

The shell harness in `scripts/run-diff-tests.sh` compares the
`result=<i32>` field produced by the kcc-built binary against the one
produced by the kos-cc-built binary. **No stdio formatting is
involved** — the comparison is over the raw 32-bit bytes at `0xFD00`.

The contract the corpus programs opt into lives in
`tests/corpus/kos_test.h`:

| Address | Purpose |
|---------|---------|
| `0x0100`         | code load base |
| `0xFCFE`         | stack top (grows down) |
| `0xFD00..0xFD03` | `int32_t` result (little-endian) |
| `0xFD04`         | status byte (`0 pending / 1 ok / 2 fail`) |
| `0xFD05..0xFD0F` | reserved for secondary cells |

Programs compute their answer, call `KOS_REPORT_I32(acc)` to commit
it, and then `KOS_TEST_DONE()` to halt the CPU. On the SDCC/KCC path
that expands to inline `halt`; on the kos-cc path it calls a linked
assembly stub that emits `halt; ret`, avoiding any inline-asm
requirement in the LLVM backend. When possible they fold multiple
subtests into a single accumulator by
`acc = (acc << 1) ^ subtest_value;` so that reordering or
miscomputing any subtest perturbs the final checksum.

## Why this protocol and not zex's CP/M BDOS pipe?

Original design used z80e's stock `zex` frontend (CP/M-style: BDOS
trap at `0x0005`, exit trap at `0x0000`) and printed integer results
as ASCII through a `kos_io.s` runtime that implemented its own
`itoa + putchar`. That coupled the differential diff to whether KCC
and kos-cc both produce *bit-identical printf-like output* — any
divergence in how the two compilers handle 16-bit negation,
zero-extension, or unsigned/signed promotion in the formatter
routine would register as a "compile miscompare" even when the
programs compute the same answer. The halt-with-result protocol
removes the runtime from the equation: the compiler writes bytes
directly to a fixed address and the runner reads them back.

## Why `kos_runner` and not a z80e frontend?

z80e ships four frontends. None of them match what we need:

| Frontend | Verdict |
|----------|---------|
| `tui` (`frontends/tui/z80e-tui`) | Emulates a full TI-8x calculator; expects a signed 256 KiB ROM image. Overkill for unit-size tests. |
| `sdl` | Same TI-ROM assumption as tui. |
| `test` (`frontends/test`) | **Not a program runner** despite the name. It's z80e's own in-tree unit-test suite for the emulator core — a fixed list of ALU/load/control instruction tests hard-coded against `asic_t` state (see `frontends/test/test.c`, `tests[]` table). Useful only for validating z80e itself. |
| `zex` (`frontends/zex/zex.c`) | Minimal ~80-line CP/M-style loader. Closest match, but has no halt-detect and no post-run memory-dump hook — it loops `while (!stop) cpu_execute(...)` and exits only on an `OUT (0), A` trap. Adding halt+dump means either modifying it (fork) or wrapping it (fragile). |

Linking libz80e directly is the cleanest option:
`kos_runner` is ~130 lines, `#include`s `<z80e/core/cpu.h>` and
`<z80e/ti/asic.h>`, and stays loosely coupled to z80e (no fork, no
patches). If z80e moves, we re-point at its object tree.

## Alternatives considered

| Option | Outcome |
|--------|---------|
| **Fork `zex.c`** | Would work, but drags KnightOS-tree maintenance into our repo. Rejected. |
| **z88dk `ticks`** | Not available via Homebrew; z88dk has no macOS bottle. Would need a source build of the whole SDK. |
| **Rust `z80` crate + custom harness** | More control over memory snapshots, but requires rustup and hand-writing the memory/banking layer libz80e already provides. |
| **ucsim** (ships with SDCC) | The Homebrew bottle of `sdcc` does **not** include `ucsim_z80`; building it from source would add a heavy build-time dep. |
| **OpenMSX / coleco** | Heavy; emulates specific systems; overkill. |

## Build steps

1. **libz80e (one-time).** z80e is already checked out at
   `/Users/max/Documents/knightos/z80e`. Configure + build once:

   ```
   cd /Users/max/Documents/knightos/z80e
   cmake -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
       -DSCAS_INCLUDES=/Users/max/Documents/kos-c/tests/harness/local/include \
       -DSCAS_LIBRARIES=/Users/max/Documents/kos-c/tests/harness/local/lib/libscas.a \
       -Denable-zex=YES .
   make
   ```

   This populates
   `libz80e/CMakeFiles/z80e_objects.dir/**/*.o` with the objects
   `kos_runner` links against. (`zex` also builds but we don't use it
   any more; the flag is kept because CMake won't configure without
   at least one frontend enabled.)

2. **kos_runner.** From the kos-c repo root:

   ```
   scripts/build-kos-runner.sh
   ```

   Outputs `tests/harness/runner/kos_runner` (Mach-O arm64 on this host,
   ~100 KB).

3. **Differential harness.** Runs assuming KCC + SDCC are on PATH:

   ```
   scripts/run-diff-tests.sh
   ```

   Each test compiles with KCC (and, once built, kos-cc), links
   against `tests/harness/runtime/crt0.s` at `_CODE=0x0110`, converts
   the IHX to a flat binary with `makebin`, runs under `kos_runner`,
   and compares `result=<i32>` between the two builds.

## Version pinning

- `z80e` commit (verified 2026-04-17):
  `a832362be5ce070b10401503b74eb8bdb0f93eb9`.
  Re-verify with
  `git -C /Users/max/Documents/knightos/z80e rev-parse HEAD`.
- `libscas` is staged under `tests/harness/local/` to avoid
  system-wide install.
- `kos_runner` stays source-level in this repo; rebuild on
  `libz80e` upgrades via `scripts/build-kos-runner.sh`.

## Current smoke status (2026-04-17)

- `scripts/build-kos-runner.sh` builds clean on macOS arm64.
- Hand-assembled 21-byte "report 42, halt" binary produces
  `status=1 result=42 halted=1`.
- `scripts/run-diff-tests.sh` exercises the full pipeline against
  KCC for every corpus program. 10/11 pass the KCC baseline
  (`status=1`, deterministic int32 result). The lone failure
  (`05_funcptr`) is a pre-existing KCC SIGSEGV on
  function-pointer-as-parameter, not a harness issue — it was
  already failing before the pivot.
