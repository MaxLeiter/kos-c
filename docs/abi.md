# llvm-z80 v1 ABI — "kos-fastcall"

Status: **approved by team-lead 2026-04-17.** Locked for B1 / `Z80CallingConv.td` encoding.

Decision summary:
- **BC-then-DE for arg passing** (over team-lead's initial HL/DE/BC suggestion) — approved on the grounds that kos-peep's rules are tuned to KCC's BC/DE idioms, and matching those shapes is the whole reason we bundle kos-peep.
- **i32 return** = DE (high) : HL (low). Symmetric with i32 arg passing (BC-low, DE-high) and matches SDCC's runtime convention so we can drop in KCC muldiv routines without thunks.
- **Varargs** = not supported in v1. README documents this as a limitation, not a gap. Corpus routes output through `kos_io.s` trampolines. Revisit post-M5.

Changing this after `Z80CallingConv.td` is written is expensive because it ripples into `stdlib/` attribute shims and every asm thunk linking against KCC objects — treat §Argument passing / §Return values tables below as frozen.

## Triple and data layout

Clang target triple: `z80-unknown-knightos-eabi`.

Proposed data layout string (input for `Z80TargetMachine::getDataLayout`):

```
e-m:o-p:16:8-i8:8-i16:8-i32:8-i64:8-f32:8-f64:8-a:8-n8:16-S8
```

Breakdown:
- `e` — little-endian. Z80 is little-endian for 16-bit words (`LD HL,nnnn` takes the low byte first).
- `m:o` — Mach-O-style mangling. We are not emitting Mach-O objects; the mangling flag only controls how LLVM decorates symbol names in asm. Mach-O gives us a leading `_` on public symbols (`_main`) and an `L`-prefixed private-label prefix, matching the SDCC/KCC/sdasz80/sdldz80 convention that the rest of the toolchain (crt0, stdlib runtime, harness filter) already speaks.
- `p:16:8` — pointers are 16 bits, 8-bit aligned. Flat 64 KiB address space.
- `i8:8 i16:8 i32:8 i64:8` — integer types are byte-aligned. No hardware alignment requirements on z80.
- `f32:8 f64:8` — floats aligned the same.
- `a:8` — aggregate alignment is 1.
- `n8:16` — native integer widths are 8 and 16. Legalizer promotes i1/i8 into 8 and uses i16 as the preferred wide type; i32+ is illegal and custom-lowered.
- `S8` — stack alignment of 1. Z80 PUSH always 16-bit; we still declare 8 because odd-aligned stack objects are legal.

## C type sizes

| C type | Size | Alignment |
|---|---|---|
| `_Bool` | 1 | 1 |
| `char`, `signed char`, `unsigned char` | 1 | 1 |
| `short`, `unsigned short` | 2 | 1 |
| `int`, `unsigned int` | 2 | 1 |
| `long`, `unsigned long` | 4 | 1 |
| `long long`, `unsigned long long` | 8 | 1 |
| pointer | 2 | 1 |
| `float` | 4 | 1 |
| `double` | 4 | 1 (matches SDCC `--fsingle-float`) |
| `long double` | 8 | 1 |
| `size_t`, `ptrdiff_t` | 2 | 1 |

`int` is 16-bit. This matches KCC/SDCC convention.

## Argument passing

Arguments are assigned in order. Available 16-bit arg registers, in priority order:

1. **BC**
2. **DE**

No third register. Any args past the second go on the stack. HL is reserved for return value and backend scratch; using HL for arg passing makes peephole rules that pattern-match KCC's HL-as-scratch paths miss.

### Rules

1. **`i1`, `i8`, `i16`, pointers**: consume one 16-bit arg slot. Passed zero/sign-extended into low/high of the slot. An `i8` argument occupies the *low half* (C for BC, E for DE); the high half is undefined on entry.
2. **`i32`**: consumes *both* register slots when it's the first argument (low in BC, high in DE). Any further args spill to stack. An i32 as the second argument skips to stack entirely (we don't split across BC-stack).
3. **`i64`, `double`-as-8B**: always stack.
4. **`float` (32-bit)**: same as `i32`.
5. **Structs ≤ 2 bytes, trivially copyable**: passed as `i16`.
6. **Structs ≤ 4 bytes**: passed as `i32` if they're the *first* argument; otherwise by pointer.
7. **Structs > 4 bytes**: passed by pointer. Caller materializes on its own stack, passes address.
8. **Stack args**: pushed right-to-left by the caller. Leftmost stack arg at the lowest address after call. No padding beyond natural alignment (which is 1).
9. **Caller pops stack args** after the call. (KCC does caller-pops for C functions; matches. `__z88dk_callee` in SDCC parlance is a future extension, not v1.)

### Examples

```c
int16_t f(int16_t a, int16_t b);
// a → BC, b → DE

int16_t g(int16_t a, int16_t b, int16_t c);
// a → BC, b → DE, c → stack (caller pushed it last → first = highest addr)

int32_t h(int32_t a, int16_t b);
// a_lo → BC, a_hi → DE, b → stack

int16_t i(int32_t a);
// a_lo → BC, a_hi → DE
```

## Return values

| Return type | Location |
|---|---|
| `void` | — |
| `i1`, `i8` | A |
| `i16`, pointer | HL |
| `i32`, `float` | DE (high) : HL (low) |
| `i64`, `double`-as-8B | sret: caller passes buffer in HL, callee writes there, returns HL = buffer |
| Struct ≤ 2 bytes | HL |
| Struct ≤ 4 bytes | DE:HL |
| Struct > 4 bytes | sret, as i64 above |

The choice of HL for the 16-bit return is non-negotiable (it aligns with KCC and with every other z80 convention in existence). DE:HL for i32 matches KCC's `__muluint` / `__divsint` output register convention — means we can drop in KCC runtime routines without thunks.

## Callee-saved / caller-saved

- **Callee-saved**: IX, IY. IX is the frame pointer — prologue pushes IX, epilogue pops it. IY is callee-saved because KOS syscalls preserve it across `rst 0x20`; that contract would be broken if our compiled functions scribbled over IY between entry and the next syscall. In v1, IY is not allocated by regalloc (it is reserved for ABI trampolines and interrupt handlers), so the callee-saved obligation is automatically satisfied without emit-time push/pop — but the TargetRegisterInfo CSR list must still declare IY so that any future code path that *does* clobber it (e.g. an inline-asm trampoline) triggers the correct save/restore.
- **Reserved**: SP. Managed by frame lowering only.
- **Reserved, not modelled in v1**: AF'/BC'/DE'/HL' (shadow bank). Available later for interrupt handlers.
- **Caller-saved**: everything else — A, F, B, C, D, E, H, L (and pairs BC, DE, HL), R/I.

The caller assumes any caller-saved register is clobbered across a call. The callee is free to clobber everything except IX and IY.

## Stack frame

v1 mandates an IX frame pointer, matching KCC's prologue shape so peephole rules that key off `(ix + N)` addressing fire.

Prologue (KCC shape, from `kcc/src/backend/gen.c:3934` via `mappings.i:67 "enter"`):
```
PUSH IX
LD IX, 0
ADD IX, SP           ; IX = SP-at-entry (after PUSH IX)
; adjust SP for locals:
LD HL, -framesize
ADD HL, SP
LD SP, HL
```

For small frames (≤ ~3 slots), emit inc/dec sequences instead — this is what KCC's `adjustStack()` does, and some peephole rules assume it.

Epilogue (KCC shape, gen.c:3973-3980):
```
LD SP, IX
POP IX
RET
```

**Leaf-function frameless optimization**: KCC omits the frame when `!stackParm && !sym->stack`. Rule 1a ("remove dead `add ix,sp`") keys off this path. v1 can defer this optimization; post-M5 we should add it to keep rule 1a relevant.

Local variables addressed as `(IX + disp)` with signed 8-bit displacement `-128..+127`.

## Callee-save spills

KCC pushes BC and DE at function entry only if the register allocator marks them used (gen.c:3897-3909), *not* blanket. Our backend should do the same — otherwise peephole rules that test "was BC ever live after this point" become noisy.

In LLVM terms: BC and DE are NOT in the callee-saves list. They are arg-passing registers (caller-saved). But if a function needs a long-lived 16-bit value, the allocator can choose to preserve BC/DE across calls by push/pop pairs — LLVM's `MachineFrameInfo` handles this naturally, just like AVR does with `R2–R17`.

## Varargs

v1 **does not support varargs.** `printf`, `scanf`, etc. are provided as fixed-signature builtins via macro in `stdlib/`. If the corpus has real variadic C, `stdlib-porter` should flag it.

## Function segmentation markers

**Critical**: KCC emits per-function bracket directives (`.function name, _name_start, _name_end`) between functions. `kos-peep` (see `kos-peep/src/main.c:163-166`) uses these to chop the input into per-function segments before running rules. Without them, kos-peep treats the whole translation unit as one segment and cross-function label collisions cause rule 149 to mis-fire.

**Our AsmPrinter MUST emit the same markers** (B6 MC-layer task). This is as important as getting the ABI right — it's how the peephole pipeline stays correct.

## Interop with KCC

KCC uses SDCC-style conventions:
- SDCC default: all args on stack, return in DEHL (32) or HL (16).
- SDCC `__z88dk_fastcall`: single-arg-only, in HL (16) or DEHL (32).
- SDCC `__z88dk_callee`: callee pops args.

Our ABI is a **superset** of KCC's register-passing convention (we add BC as arg register slot 1), which lets us drop KCC runtime helpers in without thunks as long as we call them with the right register contents. For functions that take zero or one 16-bit arg, our ABI matches SDCC's stack ABI if we disable register passing for that function — we'll provide an attribute `__attribute__((kcc_abi))` for this (B7/stdlib-porter).

## Rationale

### Why BC first, not HL

Team-lead suggested HL/DE/BC. Two reasons to invert that:

1. **KCC emits asm with HL as the workhorse**. `fetchPair(HL, left); add hl,<right_pair>` — HL is where operands come to die. If HL is also the first arg register, the prologue has to immediately move the incoming value out of HL into a non-HL working register before any 16-bit op, then move it back for return. That's a KCC shape that KCC *doesn't* emit (KCC passes in BC/DE precisely so the arg arrives pre-staged for `ld h,b / ld l,c` or direct use). Any peephole rule that expects "HL is scratch" will miss.
2. **Return-value piggyback**. With HL as first arg *and* return register, `return arg` becomes free. True. But return-through-HL is still free when the arg came in BC — it's one `LD H,B / LD L,C` pair (4 bytes), which the peephole's HL-synthesis rules already collapse when the return value is the argument unchanged. We don't save anything net, and we lose KCC shape compat.

### Why two register args, not three

KCC uses two (`_z80_sendOrder = {PAIR_BC, PAIR_DE}`). Adding HL as a third register means most C functions with three 16-bit args will have HL tied up during the call — killing HL-scratch patterns.

The code cost of "third arg on stack" is at most `PUSH rr` at the caller (1 byte + 11 cycles) + `LD HL,(ix+N) / LD r,(hl)` style fetches at the callee (2–5 bytes, 20 cycles) vs. 0 bytes if it were in a register. For the KnightOS corpus (small functions, mostly 0–2 args — this is a real observation of KCC-compiled apps, not an assumption), the aggregate register-passing win is small and the peephole-compat win is large.

If we find a hot function with a 3-arg shape that benefits, we can special-case it with `__attribute__((sysv_abi))` (or similar) and a new calling-convention variant later.

### Why not match KCC 1:1 (all args on stack)

KCC without `__z88dk_fastcall` pushes everything. We could match that and trivially share thunks. But:
- LLVM's SDAG does a much better job of keeping values in registers if the ABI lets it — forcing stack for every arg erases the win.
- All-stack means every function has a frame pointer and every arg is a stack load. Code size explodes.
- BC/DE register-passing is what KCC *actually* emits for `__z88dk_fastcall` functions (and KCC's default internally-generated routines). The shapes the peephole rules see *most* are exactly register-passed, not stack-passed.

### Why DE:HL for i32 return

Two reasons: (a) KCC's muldiv runtime returns i32 in DE:HL, so we can drop-in KCC's `__muluint` etc. without a thunk. (b) HL is the primary low-half by convention on z80 (`LD HL,(addr)` is shorter than `LD DE,(addr)` — the former is 3 bytes, the latter is 4 with an ED prefix). Keeping the low half in HL optimizes the common case of "use only the low 16 bits of this i32".

### What we give up

- **Three-arg register passing**. A future ABI v2 could add HL as slot 3 behind a function attribute. Not v1.
- **Argument-in-HL tail calls**. See above; mostly a wash.

## Open items — resolved

1. **BC/DE register-passing direction** — approved 2026-04-17. BC slot 1, DE slot 2. No third register slot.
2. **i32 return DE:HL (high:low)** — approved 2026-04-17. Mirrors the i32 arg split (BC-low, DE-high) and matches SDCC/KCC runtime for drop-in muldiv helpers. Still worth double-checking against KCC at B4 encoding time by grepping `gen.c` for the `__muluint` / `__divsint` return-register convention — flag any discrepancy to team-lead.
3. **Varargs** — approved deferred 2026-04-17. Not in v1. Will be documented as a limitation in the top-level `README.md` (not in `stdlib/GAPS.md`, since this is a toolchain scope decision not a shim gap). Corpus routes through `kos_io.s` trampolines.
