# llvm-z80 backend — design and bootstrap plan (Phase A)

Owner: `backend-scout` · Status: draft for team-lead review · Target: land before any Phase B task kicks off.

This document defines the *shape* of the fresh LLVM z80 backend. It deliberately does not contain TableGen, C++, or calling-convention C++ — those belong to Phase B specialists. The deliverables of Phase A are:

1. This document.
2. [`docs/abi.md`](./abi.md) — the v1 calling convention and data layout (input for `stdlib-porter`).
3. A working out-of-tree target skeleton under `/Users/max/Documents/kos-c/llvm-z80/` that builds against a pinned upstream LLVM submodule and registers `Z80` with LLVM's `TargetRegistry` — even if it can't lower a single instruction yet.
4. [`docs/build-llvm.md`](./build-llvm.md) — operational guide for fetching the pinned upstream LLVM submodule (`llvmorg-21.1.8`), grafting `llvm-z80/` in, and building `llc`.
5. A skeleton smoke test under [`tests/smoke/backend-skeleton/`](../tests/smoke/backend-skeleton/) that confirms `libLLVMZ80CodeGen.a` is produced.

## 1. LLVM base version

**Pinned: `llvmorg-21.1.8`.** Latest stable 21.x patch release as of 2026-04-17 (verified via `api.github.com/repos/llvm/llvm-project/git/matching-refs/tags/llvmorg-21`; commit `2078da43e2`, tagged 2025-12-12). 21.x is LLVM's most recent stable major series.

Rationale:
- Clang 21 is packaged by Homebrew. System clang is not strictly required for Phase A/M0 (we only build `llc`); for B7 (frontend wiring), a `brew install llvm@21` is sufficient, and we can build clang from the submodule if needed.
- The out-of-tree target API surface has been stable across 19→20→21 at the level we care about (`TargetRegistry`, `TargetMachine` registration, `LLVMInitialize*` entry points, core CMake macros). Visible AVR-template changes in 21.x are additive, not breaking — see §2 "19→21 changes".
- Bumping later to 22.x is expected to be cheap from 21.x; the deltas for small 8-bit backends are consistently small across majors.

### Integration model — out-of-tree, not a fork

We do **not** fork `llvm-project`. Instead:

- `third_party/llvm-project/` is a git submodule pinned to `llvmorg-21.1.8`, shallow-cloned. Upstream, unmodified.
- `llvm-z80/` is our code, grafted into the LLVM build via `LLVM_EXTERNAL_PROJECTS`. Our CMakeLists.txt installs `Z80` into LLVM's target enumeration through the standard out-of-tree target pattern (see LLVM's "Writing an LLVM Backend" tutorial, `ExampleBackend`, and the out-of-tree projects `llvm-propeller`, `llvm-bolt-prebuild`).

Benefits:
- Clean separation. `git diff third_party/llvm-project` stays empty forever; all our code is auditable in one tree.
- Upstream bumps are a submodule pin change. No rebase pain.
- Contributors understand the layout immediately; no "is this file ours or upstream's?" confusion.

Downsides we accept:
- LLVM's `LLVM_EXTERNAL_PROJECTS` path is less-trodden than an in-tree target — expect a couple of CMake flags we'll have to debug during B1.
- The target has to be built *with* LLVM (same CMake invocation), not linked against a prebuilt LLVM. That's fine — we already build LLVM once per dev machine.

## 2. Template choice — AVR, with explicit divergences

AVR is the closest precedent in-tree. It is 8-bit, register-starved, has a flag register, and uses register pairing for 16-bit ops. We mirror its file layout file-for-file and then diverge where the z80 ISA demands it.

### Files we mirror (AVR → Z80 rename)

From `third_party/llvm-project/llvm/lib/Target/AVR/` at `llvmorg-21.1.8`:

| AVR file | Z80 counterpart | Notes |
|---|---|---|
| `AVR.td` | `Z80.td` | Top-level target description. Subtargets: `generic`, plus placeholder for `z80n` / CPU-specific later. |
| `AVRRegisterInfo.td` | `Z80RegisterInfo.td` | **Major divergence** — see §3. |
| `AVRInstrFormats.td` | `Z80InstrFormats.td` | Z80 has a more complex encoding (ED/CB/DD/FD prefix bytes). Formats must carry a prefix field. |
| `AVRInstrInfo.td` | `Z80InstrInfo.td` | Fresh. AVR patterns don't transfer. |
| `AVRCallingConv.td` | `Z80CallingConv.td` | Encodes the ABI in `abi.md`. |
| `AVRDevices.td` | *(skip v1)* | Z80 variants live as subtarget features (`z80n`, `ez80`) later. Single subtarget for M1–M5. |
| `AVR.h`, `AVRSubtarget.{h,cpp}` | mirror | Boilerplate. |
| `AVRTargetMachine.{h,cpp}` | mirror | Registers target, sets up pass pipeline. |
| `AVRISelLowering.{h,cpp}` | mirror | **Most codegen logic lives here.** §5. |
| `AVRISelDAGToDAG.cpp` | mirror | Per-pattern custom selectors. §5. |
| `AVRFrameLowering.{h,cpp}` | mirror | **Major divergence** — IX/IY-based frame, §4. |
| `AVRRegisterInfo.{h,cpp}` | mirror | Spills/reloads, `eliminateFrameIndex`. |
| `AVRInstrInfo.{h,cpp}` | mirror | Instruction helpers, `copyPhysReg`. |
| `AVRAsmPrinter.cpp` | mirror | §6. |
| `AVRMCInstLower.{h,cpp}` | mirror | |
| `AVRMachineFunctionInfo.h` | mirror | |
| `AVRTargetObjectFile.{h,cpp}` | mirror | v1 is text-only; stub. |
| `AVRSelectionDAGInfo.{h,cpp}` | mirror | **New in 21.x** — was header-only in 19.x. Ships a real `.cpp` now. Z80 v1 can have an empty body; B3 wires it up. |
| `AVRExpandPseudoInsts.cpp` | mirror | Z80 will use pseudos for 16-bit ops that can't be matched in TableGen directly. |
| `AVRShiftExpand.cpp` | mirror | Z80 shifts are 1-bit-at-a-time; likely need a similar pass. |
| `MCTargetDesc/` | mirror | Boilerplate per-module. |
| `TargetInfo/` | mirror | Boilerplate per-module. |

No AVR file is copied verbatim. We mirror the *shape*.

### AVR ↔ Z80 divergences (the important part)

| Area | AVR | Z80 | Consequence |
|---|---|---|---|
| Registers | 32 × 8-bit GPRs (R0–R31), pair-addressable (R25:R24 = X low/high, etc.). Pairs are regular and symmetric. | 7 × 8-bit GPRs (A, B, C, D, E, H, L) + F (flags). Pairs are *asymmetric*: only BC, DE, HL behave as 16-bit regs for most ops; A is the only accumulator; HL is the only general memory-pointer pair for most loads. | Register class lattice is non-orthogonal. We need multiple 8-bit classes (e.g. `GPR8NoA`, `GPR8`, `AccOnly`) and the allocator has to know which ops demand which class. |
| 16-bit ops | Done via pair ops that work on any X/Y/Z-style pair. | `ADD HL,rr` / `ADC HL,rr` / `SBC HL,rr` only target HL. 16-bit `INC rr` / `DEC rr` work on any pair. No pair-to-pair move; must go via `LD r,r` on halves or `PUSH/POP`. | ISelLowering must plan copies carefully — free copies between BC/DE/HL are not free. |
| Index registers | X/Y/Z are full-featured, uniform. | IX/IY are prefix-heavy (every access costs a DD/FD byte). They're the only way to do `(reg + disp)` addressing. | Use IX for the frame pointer. Restrict IY to special needs (interrupt handlers, KOS ABI thunks). Do **not** let the register allocator spill freely into IX/IY. |
| Flags | SREG is a memory-mapped register; flag-producing ops named explicitly. | F is implicit. Nearly every ALU op clobbers flags. `CP` compares without destroying A. | Model F as an implicit def on almost all ALU ops, like most backends do. AVR's SREG model is close enough; the glue-ification is near-identical. |
| SP | R29:R28 (Y) is the soft frame pointer; real SP is separate. | SP is a 16-bit register, but `SP + disp` addressing doesn't exist directly — to compute SP-relative you do `LD HL,imm; ADD HL,SP`. | `eliminateFrameIndex` has to emit HL-arithmetic sequences when IX isn't used. For v1, **mandate IX frame pointer** — don't bother with a frameless mode. |
| Addressing modes | `(X)`, `(X+)`, `-(X)`, `(Y+disp)`, `(Z+disp)`, plus absolute. | `(HL)` only for plain indirect. `(IX+d)`, `(IY+d)` for displacement. No auto-inc/dec. `LD A,(nn)` / `LD (nn),A` absolute; some other forms for BC/DE. | Fewer addressing modes in TableGen, but each costs different bytes/cycles. |
| Conditional branches | Per-flag skip-and-branch pair (`BRxx`). | `JR cc,d` (8-bit relative) and `JP cc,nn` (16-bit absolute). Relative is shorter — selector must prefer it when in range. | `Z80BranchSelector.cpp` pass analogous to AArch64/PPC branch relaxation. |
| Encoding | Fixed 16-bit words. | 1–4 byte variable; prefix bytes (CB, ED, DD, FD, DDCB, FDCB) change decoding. | Encoder complexity pushed later — v1 AsmPrinter emits text only, §6. |
| Calls | `RCALL`/`CALL` + implicit return address on stack. | `CALL nn` + 2-byte return address on stack. No link register. | Simpler than AVR actually — no need to model LR. |

### AVR backend changes between LLVM 19 and 21 — what shifts the mirror plan

Comparing `llvm/lib/Target/AVR/` at `llvmorg-19.1.0` vs `llvmorg-21.1.8`. Three additive changes worth noting; none are breaking.

**1. `AVRSelectionDAGInfo.cpp` is now a real translation unit.**
In 19.x, `AVRSelectionDAGInfo.h` was a stub header with no matching `.cpp`. In 21.x there is a real `AVRSelectionDAGInfo.cpp`, and it is listed in `add_llvm_target(... AVRSelectionDAGInfo.cpp ...)`. This reflects upstream's work to give each backend a per-target `SelectionDAGInfo` subclass for things like `EmitTargetCodeForMemcpy` overrides and the new SDNode metadata machinery. Plan for a `Z80SelectionDAGInfo.cpp` file from B3 onwards, even if the class body is empty at first.

**2. New TableGen backend `-gen-sd-node-info`.**
AVR 21.x runs `tablegen(LLVM AVRGenSDNodeInfo.inc -gen-sd-node-info)`. This emits ISD node metadata shared between the DAG legalizer and selector. 19.x's AVR didn't have it. B1/B2 should include `-gen-sd-node-info` in the tablegen invocation list once we declare `SDNode`-flavoured nodes in `Z80.td` (e.g. `Z80ISD::CALL`, `Z80ISD::RET_FLAG`). For M0 we skip it — no SDNode definitions yet.

**3. `LINK_COMPONENTS` requires `CodeGenTypes`.**
19.x's AVR linked 10 components; 21.x lists 11 (adds `CodeGenTypes`). Several CodeGen headers (e.g. `llvm/CodeGen/ValueTypes.h`, `LowLevelType.h`) were hoisted into a new `CodeGenTypes` component in 20.x. Without this link, a 21.x backend that uses any real CodeGen class gets unresolved-symbol errors at link time. Our M0 skeleton gets away without it because `Z80TargetMachine.cpp` only touches `TargetRegistry.h`. Add it to `llvm-z80/CMakeLists.txt` at B3 when we pull in `TargetLowering`.

**Stable surfaces** (no change relevant to Phase A/B1–B3):
- `TargetRegistry::RegisterTarget` signature.
- `LLVMInitializeXxxTargetInfo` / `LLVMInitializeXxxTarget` / `LLVMInitializeXxxTargetMC` entry-point names.
- `TargetLowering::LowerFormalArguments` / `LowerCall` / `LowerReturn` signatures.
- `TargetRegisterInfo::eliminateFrameIndex` signature.
- `TargetInstrInfo::copyPhysReg`, `storeRegToStackSlot`, `loadRegFromStackSlot` signatures.
- `add_llvm_component_group` / `add_llvm_target` / `add_llvm_component_library` CMake API.

**GlobalISel maturity** (team-lead asked). In 21.x GlobalISel is materially more complete than in 19.x: `LegalizerHelper`/`CombinerHelper` are stabilized, and several targets (AArch64, M68k) ship it as default. AVR 21.x adds optional GISel scaffolding (`GISel/AVRCallLowering.cpp`, `GISel/AVRLegalizerInfo.cpp`, `GISel/AVRRegisterBankInfo.cpp`, `AVRGenRegisterBank.td`), still off by default. For Z80 we **still recommend SDAG-only for v1** (§5) — register-bank modelling on our non-uniform 8-bit file is more work than we need, the corpus is small, and SDAG is proven on 8/16-bit targets (MSP430, AVR). Migration path if we ever adopt it: mirror AVR 21.x's `GISel/` subdirectory, route the pipeline through `-global-isel` flag opt-in, keep SDAG as default. Treat as post-M5 research.

Conclusion: pinning 21.1.8 costs us one extra `.cpp` (`Z80SelectionDAGInfo.cpp`), one extra TableGen backend (`-gen-sd-node-info`), one extra CMake link component (`CodeGenTypes`) — all orthogonal to M0, all to be picked up during B3. Phase B task descriptions should reference AVR 21.x files, not 19.x.

## 3. Register file (specification for B1)

Full TableGen is Phase B. Here is the intent.

### GPR8 — 8-bit registers

```
A  (accumulator, only target for many arith forms)
F  (flags, reserved — not directly allocatable)
B  C  D  E  H  L   (general 8-bit)
```

Register classes:
- `GPR8`: `{A, B, C, D, E, H, L}`. The regalloc default.
- `GPR8noA`: `{B, C, D, E, H, L}`. For operands where A is disallowed (rare — mostly internal).
- `ACC8`: `{A}`. Used to constrain operands that must be A.

We do **not** include F in any allocatable class. It is modelled as implicit-def on ALU ops, implicit-use on conditional branches, exactly as most backends handle flag registers.

### GPR16 — 16-bit register pairs

```
BC = {B:hi, C:lo}
DE = {D:hi, E:lo}
HL = {H:hi, L:lo}
IX  (indexed addressing; primary frame pointer)
IY  (indexed addressing; reserved for ABI trampolines)
SP  (stack pointer; reserved, not allocatable)
PC  (not allocatable)
```

`SubRegIndex` entries: `sub_hi` (bits 8–15), `sub_lo` (bits 0–7). BC/DE/HL declare their constituent 8-bit subregs so the allocator knows `B` and `C` are the halves of `BC`.

Register classes:
- `GPR16`: `{BC, DE, HL}`. Regalloc default for 16-bit.
- `PtrHL`: `{HL}`. For operands that must be HL (most memory ops).
- `IndexReg`: `{IX, IY}`. Reserved at allocation time; IX claimed by frame lowering.

### Shadow/alternate registers

Z80 has `AF'/BC'/DE'/HL'` (the "prime" bank) swapped in/out with `EX AF,AF'` / `EXX`. We **model them but do not allocate them** in v1 — they'll become relevant for interrupt handlers and hand-tuned KOS ABI paths, both of which are outside M1–M5.

### Special registers

- `I`, `R` — interrupt vector / refresh. Not allocatable. Not modelled in v1.
- Alternate pairs mentioned above.

## 4. Calling convention (summary — full spec in `docs/abi.md`)

v1 **"kos-fastcall"** (approved by team-lead 2026-04-17, see `docs/abi.md` preamble for the decision record):

- First two i16 / pointer args → BC, DE.
- i32 first arg → BC (low) : DE (high); further args spill.
- Remaining args → stack, pushed right-to-left, caller pops.
- Return: i8 → A; i16 → HL; i32 → DE:HL (DE = high, HL = low); oversized returns → sret (caller buffer addr passed in HL).
- Callee-saved: IX (frame pointer). IY reserved.
- Caller-saved: AF, BC, DE, HL, R/I.

This matches KCC's `_z80_sendOrder = {PAIR_BC, PAIR_DE}` and KCC's runtime return-register choices, which is required for `kos-peep`'s rules to fire on our asm. See `docs/abi.md` §Rationale for the full argument.

## 5. Instruction selection — SDAG, not GlobalISel

Use SelectionDAG exclusively for v1. Reasons:

- Every other in-tree 8/16-bit backend (AVR, MSP430, M68k) uses SDAG as their primary. GlobalISel is overkill on a register-starved target, and the matcher needs patterns we haven't written yet.
- GlobalISel in 21.x is materially more complete than in 19.x, but still adds register-bank modelling complexity we don't need on a non-uniform 8-bit file. See §2 "19→21 changes" for the migration path.
- Phase B's `backend-isel` specialist will have enough on their plate with SDAG legalization for i8/i16/i32 without also wrestling with LegalizerHelper.

Path forward to GlobalISel (documented, not scheduled): after M5 (corpus green), if codesize vs KCC is bad, investigate whether GlobalISel's register-bank abstraction gives us cleaner matching for HL-only ops. Treat as research, not roadmap.

Type legalization plan:
- i1, i8 — legal.
- i16 — legal.
- i24 — promote to i32 (we are *not* eZ80; do not try to be clever with 24-bit).
- i32 — custom lowering via register pairs of pairs.
- i64 — libcall only. The KOS corpus barely uses `long long`.
- f32, f64 — libcall. Float runtime decision deferred (see `docs/abi.md`).

## 6. MC layer — text asm only for v1

No ELF, no COFF, no object emission. `Z80AsmPrinter.cpp` walks `MachineInstr` → text, writing assembly compatible with KnightOS's existing assembler. The exact syntax (spasm-ng vs zasm vs scas) is an unresolved question — we copy KCC's emission conventions so the output is a drop-in replacement for KCC's asm and `kos-peep` can read it without adaptation.

Deferred:
- `Z80MCCodeEmitter` (byte-level encoder). Needed only if we ever emit ELF.
- `Z80AsmParser`. Needed for `.ll` inline-asm round-tripping. Not on the M1–M5 path.
- `Z80Disassembler`. Debug only.

`Z80MCAsmInfo` still exists in v1 — it's needed for directives, comment strings, pointer size — just without an object writer behind it.

## 7. Build system integration

### Top-level layout

```
kos-c/
├── third_party/
│   └── llvm-project/          (submodule, pinned llvmorg-21.1.8, gitignored contents)
├── llvm-z80/                  (our backend sources)
│   ├── CMakeLists.txt
│   ├── Z80.td                 (placeholder)
│   ├── Z80RegisterInfo.td     (placeholder)
│   ├── Z80InstrFormats.td     (placeholder)
│   ├── Z80InstrInfo.td        (placeholder)
│   ├── Z80CallingConv.td      (placeholder)
│   ├── Z80.h
│   ├── Z80TargetMachine.cpp   (minimum: registers target with TargetRegistry)
│   ├── MCTargetDesc/
│   │   ├── CMakeLists.txt
│   │   ├── Z80MCTargetDesc.cpp
│   │   └── Z80MCTargetDesc.h
│   └── TargetInfo/
│       ├── CMakeLists.txt
│       └── Z80TargetInfo.cpp
├── scripts/
│                              (submodule init + shallow fetch documented
│                              in docs/build-llvm.md; no wrapper script)
└── tests/smoke/backend-skeleton/
    └── run.sh                 (builds, asserts libLLVMZ80.a exists, loads target in llc)
```

### Driving the build

LLVM's build-system recognizes targets by their presence under `llvm/lib/Target/<Name>/`, and `LLVM_EXPERIMENTAL_TARGETS_TO_BUILD=Z80` explicitly expects `llvm/lib/Target/Z80/` to exist. The `LLVM_EXTERNAL_PROJECTS` mechanism handles siblings of `clang/` (whole projects, not backend targets) and does not plug into the target-discovery path.

We therefore keep `llvm-z80/` at the top level (auditable, owned by us, never inside the submodule) and **symlink** it into the submodule working tree at build-configure time:

```bash
# One-time at configure:
ln -s "$(pwd)/llvm-z80" third_party/llvm-project/llvm/lib/Target/Z80
# Actual configure:
cd third_party/llvm-project
cmake -S llvm -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DLLVM_TARGETS_TO_BUILD="" \
  -DLLVM_EXPERIMENTAL_TARGETS_TO_BUILD="Z80" \
  -DLLVM_ENABLE_ASSERTIONS=ON \
  -DLLVM_ENABLE_PROJECTS="" \
  -DLLVM_ENABLE_LIBXML2=OFF \
  -DLLVM_ENABLE_ZSTD=OFF \
  -DLLVM_INCLUDE_TESTS=OFF \
  -DLLVM_INCLUDE_BENCHMARKS=OFF
ninja -C build llc
```

Why the symlink is acceptable:
- The submodule working tree is not tracked by the parent repo's index — a symlink inside it doesn't pollute `git status` in kos-c, and the submodule gitlink still points to the clean upstream commit.
- It's the same pattern the LLVM docs recommend for out-of-tree backends ("Creating an LLVM Backend for the Cpu0 Architecture", chapter 2).
- It avoids the fork-a-whole-repo pattern, which is the root cause of the "can't rebase" problem any stale z80 LLVM fork suffers from — see §10.

The symlink is created idempotently by `tests/smoke/backend-skeleton/run.sh` when invoked with `SMOKE_BUILD=1`, and by hand per `docs/build-llvm.md` §3 for manual configures.

### Rebuild loop for backend work

After the first full LLVM build (~15 min on M-series, see §9), changes under `llvm-z80/` trigger a re-TableGen + rebuild of only `libLLVMZ80*.a` + relink of `llc`. Expected incremental time: under 30 seconds for a typical `.td` edit, under 10 seconds for a `.cpp` edit.

Key enabler: keep LLVM's default build separate from any attempt to build `clang`. Phase A does not need clang at all — just `llc` and `llvm-mc`.

## 8. Milestone ladder

Relative complexity only — no hour estimates.

| Milestone | Deliverable | Complexity |
|---|---|---|
| **M0 — skeleton** | `llc` starts; `llc --version` lists `z80`; `llc -march=z80 empty.ll` fails gracefully with "cannot lower X" rather than crashing. | S |
| **M1 — add two i16s** | `define i16 @f(i16 %a, i16 %b) { %s = add i16 %a, %b; ret i16 %s }` → asm that ADDs HL and DE and returns. | M |
| **M2 — function calls** | `call` lowering, arg reg assignment, epilogue restores caller state. One function calling another, passing and returning i16. | M |
| **M3 — global variables** | Loads from and stores to a module-level `@g = global i16 0`. AsmPrinter emits `.global`/`.dw` directives the KOS assembler accepts. | M |
| **M4 — structs** | Struct arg, struct load, struct store. Tests use-by-value aggregates. Likely exercises `memcpy` lowering. | L |
| **M5 — corpus passes** | `tests/corpus/` programs compile *and execute* under an emulator with outputs matching KCC-built binaries. Codesize target: within 2× of KCC. | XL |

Each milestone has a go/no-go at the end. If M2 reveals a calling-convention problem, we stop and fix `docs/abi.md` before continuing — better than carrying forward a bad ABI into M3.

## 9. Build-time budget on this machine

`darwin 26.1`, Apple Silicon. Expected once Phase A is bootstrapped:

| Operation | Time |
|---|---|
| Submodule shallow fetch of `llvmorg-21.1.8` | 3–5 min |
| First full LLVM+Z80 backend build (`ninja llc`, Release+assertions, only our target) | 10–15 min |
| Incremental `.td` edit → `llc` rebuilt | ~30 s |
| Incremental `.cpp` edit → `llc` rebuilt | ~10 s |
| Skeleton smoke test | <1 s |

## 10. Prior art (brief)

We are not adopting any existing z80 LLVM fork. This section records what the prior art told us, so future contributors don't have to re-scout it.

The most credible candidate was the `jacobly0/llvm-project` `z80` branch: a full (e)Z80 target on an LLVM 15 base, frozen at late 2023, maintained by a single now-inactive author for the TI-84 CE calculator community. It was the *reason* we considered adopting a fork at all. What it showed that shaped our own design: register-class decomposition into `ACC` (A-only) / `RR8` (8-bit non-A) / `R16` (pair) works in practice — we adopt the same split in §3; and modelling ez80 vs z80 as subtarget features rather than separate backends is the right default. What it showed that we avoid: eZ80-centric ABI defaults (24-bit pointers-are-cheap assumptions), fork-based integration (patches to upstream files, hence rebase-locked on LLVM 15 forever), and single-maintainer bus factor.

Other forks (`grapereader/llvm-z80`, `earl1k/llvm-z80`) are older, stale, divergent branches of earlier jacobly work and contribute no additional ideas. z88dk has no LLVM backend and is not a candidate. Upstream LLVM Discourse threads from 2020–2022 explored a z80 target; none produced an upstreamable result.

Net effect on our plan: a fresh, out-of-tree target on pinned upstream 21.x (§1), AVR-shaped template (§2), kos-tuned ABI (§4, `docs/abi.md`). Prior art validated some of the register-class calls in §3; it did not change the build-fresh decision.

## 11. Open questions (for team-lead)

1. **Assembler dialect.** What syntax does KnightOS's assembler expect? spasm-ng? zasm? scas? KCC emits something specific; before M3 we need to know what to emit or decide to carry a small `kos-peep`-style reformatter. Not blocking Phase A but blocking M3.
2. **Float strategy.** Softfloat libcalls work, but the runtime has to come from somewhere. Options: (a) port KCC's, (b) link z88dk's, (c) drop float from v1 and defer. I recommend (c) for M1–M5, revisit post-corpus.
3. **i64 presence in the corpus.** If the KOS corpus has zero `long long`, we can drop i64 legalization entirely and save complexity. Confirm with `tests/corpus/` once that work lands.
4. **ABI lock-in.** Once `stdlib-porter` writes attribute shims against `docs/abi.md`, the ABI becomes expensive to change. Team-lead should sign off on `abi.md` before B1 starts writing `Z80CallingConv.td`.

## 12. What's explicitly NOT in Phase A

- Any `.td` content beyond a compiles-empty stub.
- Any C++ beyond what's needed to call `TargetRegistry::RegisterTarget`.
- Any instruction selection.
- Any frame lowering.
- Any AsmPrinter output.
- Any test that exercises the backend's output — only "it builds and registers" is in scope.

Those are Phase B (see `docs/phase-b-tasks.md`).
