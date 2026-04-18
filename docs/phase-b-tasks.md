# Phase B — backend implementation tasks (draft)

Created pre-emptively while `backend-scout` drafts `docs/backend-design.md`. These become real TaskCreate entries once Phase A lands. Exact surface may shift based on the design doc.

## B1 — TableGen: target + register file
**Candidate owner:** `backend-tablegen` (new specialist)
- `Z80.td` top-level target description.
- `Z80RegisterInfo.td`: A, F, B, C, D, E, H, L as GPR8; BC, DE, HL, IX, IY as GPR16 with subreg relationships; SP, PC, alternate bank AF'/BC'/DE'/HL' modeled but reserved initially.
- `Z80CallingConv.td`: encode the v1 ABI from `docs/abi.md`.
- Deliverable: TableGen compiles clean; register classes register with LLVM TargetRegistry.

## B2 — TableGen: instruction set
**Candidate owner:** `backend-tablegen` (continues B1)
- `Z80InstrFormats.td` + `Z80InstrInfo.td` covering the subset needed for M1–M3: LD (reg/imm/mem), ADD/SUB/AND/OR/XOR, INC/DEC, CP, JP/JR/CALL/RET, PUSH/POP, EX DE,HL. Skip ED-prefix and IX/IY-heavy ops until M4.
- Predicates for conditional codes (NZ/Z/NC/C/PO/PE/P/M).

## B3 — Instruction selection (SDAG)
**Candidate owner:** `backend-isel` (new specialist)
- `Z80ISelLowering.{h,cpp}`: `setOperationAction` for i8/i16/i32 loads, stores, add/sub, calls, returns, frame index, brcond.
- `Z80ISelDAGToDAG.{h,cpp}`: custom selectors for patterns that TableGen can't express directly (16-bit math via register pairs, flag-producing sub/cp, IX/IY frame access).
- Unit tests with hand-written `.ll` under `tests/backend-unit/isel/`.

## B4 — Calling conventions + frame lowering
**Candidate owner:** `backend-frame` (new specialist)
- `Z80FrameLowering.{h,cpp}`: prologue/epilogue using IX as frame pointer (canonical z80 pattern), `SP` math via `LD HL,imm; ADD HL,SP; LD SP,HL` or equivalent.
- `Z80RegisterInfo.cpp`: `eliminateFrameIndex` handling IX-relative and SP-relative addressing.
- Argument lowering: split 32-bit args across DE:HL, stack spill for overflow.

## B5 — Register allocation tuning
**Candidate owner:** `backend-regalloc` (new specialist, may not exist until needed)
- Keep LLVM's default allocator initially. Tune via register classes, allocation priorities, and copy-coalescing hints.
- If measurements show severe regressions vs KCC, consider a custom `RegAllocPass` — flag as research item, not initial scope.

## B6 — MC layer: AsmPrinter only
**Candidate owner:** `backend-mc` (new specialist)
- `Z80AsmPrinter.cpp`: emit z80 text asm compatible with KnightOS's assembler (check KCC's emit conventions — likely `spasm-ng` syntax).
- `Z80MCTargetDesc.cpp`, `Z80MCAsmInfo.{h,cpp}`: minimum viable MC layer.
- No ELF object emission, no asm parser (v1).

## B7 — Driver integration
**Candidate owner:** reuse `backend-scout` or hand to `driver` task #2 owner
- Register target with Clang (`-target z80-unknown-knightos`).
- Default data layout string.
- Wire into `kos-cc` driver once `driver/` exists.

## B8 — Per-milestone verification gates
**Candidate owner:** `test-harness` (extends existing work)
- M1: compile `int16_t add(int16_t a, int16_t b) { return a + b; }`, emit asm, execute under emulator, compare result vs KCC.
- M2: same with function call + return value.
- M3: same with a global variable.
- M4: small struct read/write.
- M5: full corpus green vs KCC (behavior; codesize within target budget).

Each milestone = explicit go/no-go decision before proceeding.
