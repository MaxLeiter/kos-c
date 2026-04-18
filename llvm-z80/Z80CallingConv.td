//===-- Z80CallingConv.td - Z80 Calling Conventions --------*- tablegen -*-===//
//
// Part of kos-c. Encodes kos-fastcall v1 (see docs/abi.md).
//
// Summary (team-lead signed off):
//   * First two i16 / pointer args  ->  BC, DE (in order).
//   * i8 args consume the low byte of the same pair (C, E).
//   * i32 first arg splits across BC:DE (low=BC, high=DE).
//   * Anything past the second register slot spills to the stack.
//   * Return: i8 -> A, i16 -> HL, i32 -> DE:HL (high:low), void -> nil.
//   * Callee-saved: IX, IY.
//   * Caller-saved: everything else (A, F, B, C, D, E, H, L).
//   * Varargs: unsupported in v1. Any vararg call lowers via stack-only
//     fallback (CC_Z80_Vararg).
//
// The full C++ implementation (handling i32-split semantics and sret)
// lives in Z80ISelLowering.cpp (task B3/B4). This .td handles the
// simple register-assignment cases.
//
//===----------------------------------------------------------------------===//

//===----------------------------------------------------------------------===//
// Argument calling convention — kos-fastcall.
//===----------------------------------------------------------------------===//

def CC_Z80 : CallingConv<[
  // Byval aggregates passed by pointer — caller materialized the copy.
  CCIfByVal<CCPassByVal<1, 1>>,

  // i1 promotes to i8.
  CCIfType<[i1], CCPromoteToType<i8>>,

  // i8 args: consume the low half of the next 16-bit arg slot.
  // First -> C (low of BC), second -> E (low of DE), else stack.
  // The high halves (B, D) are undefined on entry, per docs/abi.md.
  CCIfType<[i8], CCAssignToReg<[C, E]>>,
  CCIfType<[i8], CCAssignToStack<1, 1>>,

  // i16 / pointer args: BC then DE, else stack (right-to-left push;
  // slot size 2, natural alignment 1 per data layout).
  CCIfType<[i16], CCAssignToReg<[BC, DE]>>,
  CCIfType<[i16], CCAssignToStack<2, 1>>,

  // i32 / f32: LLVM splits i32 into two i16 halves before this runs.
  // If the first arg is i32 it consumes both BC and DE via the i16
  // rules above. If an i32 is the second arg (BC already used), the
  // ABI sends it entirely to stack — this is handled in C++ custom
  // lowering (can't express "don't split across BC+stack" here).
  // f32 handled identically by C++ once legalization runs.
  CCIfType<[f32], CCBitConvertToType<i32>>,

  // i64 / f64 / oversize: by-value to stack (right-to-left push).
  CCIfType<[i64, f64], CCAssignToStack<8, 1>>,

  // Anything else: 2-byte stack slot (conservative fallback).
  CCAssignToStack<2, 1>
]>;

//===----------------------------------------------------------------------===//
// Variadic calling convention (v1: stack-only fallback; varargs OFF).
//
// Kept as a named CC so future re-enablement doesn't need an ABI rev.
//===----------------------------------------------------------------------===//

def CC_Z80_Vararg : CallingConv<[
  CCIfType<[i1, i8], CCAssignToStack<1, 1>>,
  CCIfType<[i16], CCAssignToStack<2, 1>>,
  CCIfType<[i32, f32], CCAssignToStack<4, 1>>,
  CCIfType<[i64, f64], CCAssignToStack<8, 1>>,
  CCAssignToStack<2, 1>
]>;

//===----------------------------------------------------------------------===//
// Return value calling convention.
//   i8           -> A
//   i16 / ptr    -> HL
//   i32 / f32    -> DE (high) : HL (low)    [LLVM splits, emit order high-first]
//   i64 / f64    -> sret (handled in C++, not here)
//
// The order of CCAssignToReg<[HL, DE]> below is load-bearing: LLVM
// assigns split halves of an i32 in the listed order. Per docs/abi.md
// §Return values, the low 16 bits go in HL and high 16 bits in DE, so
// the first-assigned half (= LLVM's low part after its `splitI32`)
// must be HL.
//===----------------------------------------------------------------------===//

def RetCC_Z80 : CallingConv<[
  CCIfType<[i1], CCPromoteToType<i8>>,

  CCIfType<[i8], CCAssignToReg<[A]>>,

  // i16 -> HL. For split i32 returns LLVM calls this twice; first half
  // (low) gets HL, second half (high) gets DE.
  CCIfType<[i16], CCAssignToReg<[HL, DE]>>,

  CCIfType<[f32], CCBitConvertToType<i32>>
]>;

//===----------------------------------------------------------------------===//
// Callee-saved register lists.
//
// Referenced from Z80FrameLowering (task B4) via
// Z80RegisterInfo::getCalleeSavedRegs.
//
// CSR_Z80: standard kos-fastcall.
//   * IX saved (frame pointer).
//   * IY saved — KOS syscalls preserve IY across calls; marking it
//     callee-saved matches KnightOS convention. If IY were caller-
//     saved instead, every call site touching IY would emit a
//     save/restore pair, regressing codesize on syscall-heavy code
//     vs KCC.
//===----------------------------------------------------------------------===//

def CSR_Z80 : CalleeSavedRegs<(add IX, IY)>;

// Empty CSR list for interrupt handlers / no-callee-save thunks
// (future — not exercised in v1).
def CSR_Z80_None : CalleeSavedRegs<(add)>;
