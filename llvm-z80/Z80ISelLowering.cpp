//===-- Z80ISelLowering.cpp - Z80 DAG Lowering ----------------------------===//
//
// Part of kos-c. See docs/backend-design.md, docs/abi.md.
//
// B4 scope: calling-convention lowering. No per-operation custom
// legalization (that's B3) — we register the allocatable classes with
// MVT::i8 and MVT::i16 and let the generic legalizer do the rest for
// now. B3 will add the setOperationAction() wall of text.
//
//===----------------------------------------------------------------------===//

#include "Z80ISelLowering.h"

#include "Z80.h"
#include "Z80MachineFunctionInfo.h"
#include "Z80RegisterInfo.h"
#include "Z80Subtarget.h"
#include "Z80TargetMachine.h"

#include "llvm/CodeGen/CallingConvLower.h"
#include "llvm/CodeGen/MachineFrameInfo.h"
#include "llvm/CodeGen/MachineFunction.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/CodeGen/MachineRegisterInfo.h"
#include "llvm/CodeGen/SelectionDAG.h"
#include "llvm/CodeGen/TargetOpcodes.h"
#include "llvm/IR/Function.h"
#include "llvm/Support/ErrorHandling.h"

#include <algorithm>

using namespace llvm;

namespace llvm {
#include "Z80GenCallingConv.inc"
} // namespace llvm

Z80TargetLowering::Z80TargetLowering(const Z80TargetMachine &TM,
                                     const Z80Subtarget &STI)
    : TargetLowering(TM), Subtarget(STI) {
  // Register the allocatable register classes so the generic legalizer
  // has something to assign MVT::i8 / MVT::i16 vregs to.
  addRegisterClass(MVT::i8, &Z80::GPR8RegClass);
  addRegisterClass(MVT::i16, &Z80::GPR16RegClass);

  computeRegisterProperties(Subtarget.getRegisterInfo());

  setBooleanContents(ZeroOrOneBooleanContent);
  setStackPointerRegisterToSaveRestore(Z80::SP);
  setSchedulingPreference(Sched::RegPressure);
  setMinFunctionAlignment(Align(1));

  // Pointers to / address constants are always wrapped so later patterns
  // see Z80ISD::WRAPPER rather than a bare globaladdr node.
  setOperationAction(ISD::GlobalAddress, MVT::i16, Custom);
  setOperationAction(ISD::ExternalSymbol, MVT::i16, Custom);
  setOperationAction(ISD::BlockAddress, MVT::i16, Custom);

  // Z80 has no native multi-way branch / jump table support yet. Force
  // SelectionDAG to lower switches as binary decision trees instead of
  // emitting BR_JT (which would otherwise expand into BRIND(load(JT)) —
  // and BRIND has no selection pattern on z80). UINT_MAX disables the
  // jump-table heuristic entirely.
  setOperationAction(ISD::BR_JT, MVT::Other, Expand);
  setOperationAction(ISD::JumpTable, MVT::i16, Custom);
  setMinimumJumpTableEntries(UINT_MAX);

  // BRCOND / BR_CC: we custom-lower BR_CC (which is what the DAG builder
  // produces for `br (icmp ...)`) into a Z80cmp + Z80brcond pair that
  // our td patterns can select.
  setOperationAction(ISD::BRCOND, MVT::Other, Expand);
  setOperationAction(ISD::BR_CC, MVT::i8, Custom);
  setOperationAction(ISD::BR_CC, MVT::i16, Custom);
  setOperationAction(ISD::BR_CC, MVT::i32, Expand);

  // SETCC / SELECT_CC / SELECT.
  // SETCC (which materializes 0/1) expands into SELECT_CC(1,0,...).
  // LegalizeDAG requires that if SELECT_CC is Expand, SELECT must be
  // legal (and vice-versa). We take SELECT_CC Custom so we can lower it
  // to a Z80cmp + Z80ISD::SELECT_CC pseudo whose EmitInstrWithCustomInserter
  // emits the diamond control-flow expansion.
  setOperationAction(ISD::SETCC, MVT::i8, Expand);
  setOperationAction(ISD::SETCC, MVT::i16, Expand);
  setOperationAction(ISD::SELECT_CC, MVT::i8, Custom);
  setOperationAction(ISD::SELECT_CC, MVT::i16, Custom);
  setOperationAction(ISD::SELECT, MVT::i8, Expand);
  setOperationAction(ISD::SELECT, MVT::i16, Expand);

  // Frame-index materialization: the default legalizer folds FI into
  // ADD-chains we can match in DAGToDAG; we don't need a custom node,
  // but we do want LLVM to keep FI at pointer type.
  setOperationAction(ISD::FrameIndex, MVT::i16, Custom);

  // i16 LOAD / STORE: leave Legal; Z80ISelDAGToDAG::Select splits
  // them into two 8-bit memory ops (same reasoning as above — the
  // generic Expand path tries shift-based deconstruction which
  // requires legal i16 shifts we don't have).

  // Extending loads (sext/zext/anyext from i8 to i16) — expand into a
  // plain i8 load followed by an explicit extend node. We have no direct
  // memory-form sign-extend instruction, and the td has no sextload
  // patterns, so the DAG must separate the two halves.
  for (MVT VT : MVT::integer_valuetypes()) {
    setLoadExtAction(ISD::SEXTLOAD, VT, MVT::i1, Expand);
    setLoadExtAction(ISD::ZEXTLOAD, VT, MVT::i1, Expand);
    setLoadExtAction(ISD::EXTLOAD,  VT, MVT::i1, Expand);
    setLoadExtAction(ISD::SEXTLOAD, VT, MVT::i8, Expand);
    setLoadExtAction(ISD::ZEXTLOAD, VT, MVT::i8, Expand);
    setLoadExtAction(ISD::EXTLOAD,  VT, MVT::i8, Expand);
  }

  // No DYNAMIC_STACKALLOC on z80 in v1 (FrameLowering reports fatal for
  // var-sized objects).
  setOperationAction(ISD::DYNAMIC_STACKALLOC, MVT::i16, Expand);
  setOperationAction(ISD::STACKSAVE, MVT::Other, Expand);
  setOperationAction(ISD::STACKRESTORE, MVT::Other, Expand);

  // 16-bit ADD has a native pattern (ADD HL,rr) selected from td.
  // For 16-bit SUB/AND/OR/XOR the z80 has NO direct instruction — we
  // leave them marked Legal here (so the legalizer doesn't try to
  // expand via shift-and-or chains, which would fail since shifts are
  // Expand) and handle them in Z80ISelDAGToDAG::Select by emitting a
  // REG_SEQUENCE of two 8-bit ops on the sub_hi/sub_lo halves.
  for (MVT VT : {MVT::i16}) {
    // No hardware i16 shift and no 8-bit-sequence lowering in v1 —
    // libcall into compiler-rt-style helpers. M2+ will custom-lower
    // constant-count shifts inline (SLA A + RL D / RL E shape).
    //
    // NOTE: LegalizeDAG's ConvertNodeToLibcall has no case for SHL/SRL/SRA,
    // so `LibCall` is a silent no-op for shifts — the node falls through
    // to isel and crashes there. We therefore use Custom and emit the
    // libcall ourselves from LowerOperation / LowerShiftLibCall.
    setOperationAction(ISD::SHL,  VT, Custom);
    setOperationAction(ISD::SRA,  VT, Custom);
    setOperationAction(ISD::SRL,  VT, Custom);
    setOperationAction(ISD::ROTL, VT, Expand);
    setOperationAction(ISD::ROTR, VT, Expand);
    setOperationAction(ISD::MUL,  VT, LibCall);
    setOperationAction(ISD::SDIV, VT, LibCall);
    setOperationAction(ISD::UDIV, VT, LibCall);
    setOperationAction(ISD::SREM, VT, LibCall);
    setOperationAction(ISD::UREM, VT, LibCall);
    setOperationAction(ISD::SDIVREM, VT, Expand);
    setOperationAction(ISD::UDIVREM, VT, Expand);
    setOperationAction(ISD::MULHS, VT, Expand);
    setOperationAction(ISD::MULHU, VT, Expand);
    setOperationAction(ISD::SMUL_LOHI, VT, Expand);
    setOperationAction(ISD::UMUL_LOHI, VT, Expand);
    setOperationAction(ISD::BSWAP, VT, Expand);
    setOperationAction(ISD::CTLZ, VT, Expand);
    setOperationAction(ISD::CTTZ, VT, Expand);
    setOperationAction(ISD::CTPOP, VT, Expand);
  }

  // i32: not a legal type. Custom-lowered via ReplaceNodeResults so we
  // can emit a libcall before the type legalizer's ExpandShiftByConstant
  // splits it into i16 sub-shifts that isel has no patterns for.
  setOperationAction(ISD::SHL, MVT::i32, Custom);
  setOperationAction(ISD::SRA, MVT::i32, Custom);
  setOperationAction(ISD::SRL, MVT::i32, Custom);

  // i32 ADD/SUB custom-lowered into an i16 ADD+ADC / (OR A; SBC)+SBC
  // chain via MVT::Glue. The default type-legalizer expansion produces
  // setult-based carry propagation that blows up register pressure
  // through SELECT_CC at -O0; the explicit 16-bit chain keeps the carry
  // in F and uses native z80 ADC HL,rr / SBC HL,rr for the hi half.
  setOperationAction(ISD::ADD, MVT::i32, Custom);
  setOperationAction(ISD::SUB, MVT::i32, Custom);

  // i8 shifts / mul / div — no hardware, expand or libcall.
  setOperationAction(ISD::SHL,  MVT::i8, Expand);
  setOperationAction(ISD::SRA,  MVT::i8, Expand);
  setOperationAction(ISD::SRL,  MVT::i8, Expand);
  setOperationAction(ISD::ROTL, MVT::i8, Expand);
  setOperationAction(ISD::ROTR, MVT::i8, Expand);
  setOperationAction(ISD::MUL,  MVT::i8, LibCall);
  setOperationAction(ISD::SDIV, MVT::i8, LibCall);
  setOperationAction(ISD::UDIV, MVT::i8, LibCall);
  setOperationAction(ISD::SREM, MVT::i8, LibCall);
  setOperationAction(ISD::UREM, MVT::i8, LibCall);
  setOperationAction(ISD::MULHS, MVT::i8, Expand);
  setOperationAction(ISD::MULHU, MVT::i8, Expand);
  setOperationAction(ISD::CTLZ, MVT::i8, Expand);
  setOperationAction(ISD::CTTZ, MVT::i8, Expand);
  setOperationAction(ISD::CTPOP, MVT::i8, Expand);
  setOperationAction(ISD::BSWAP, MVT::i8, Expand);

  // i1 gets promoted to i8 at the value level.
  setOperationAction(ISD::SIGN_EXTEND_INREG, MVT::i1, Expand);

  // No hardware f32 / f64 — float ops go via libcall (post-M3).
  for (MVT VT : MVT::fp_valuetypes()) {
    setOperationAction(ISD::FADD, VT, Expand);
    setOperationAction(ISD::FSUB, VT, Expand);
    setOperationAction(ISD::FMUL, VT, Expand);
    setOperationAction(ISD::FDIV, VT, Expand);
  }

  // No variable arguments, no atomics, no exceptions.
  setOperationAction(ISD::VASTART, MVT::Other, Expand);
  setOperationAction(ISD::VAARG,   MVT::Other, Expand);
  setOperationAction(ISD::VAEND,   MVT::Other, Expand);
  setOperationAction(ISD::VACOPY,  MVT::Other, Expand);

  // Libcall names: we use LLVM's compiler-rt defaults (`__mulhi3`,
  // `__divhi3`, `__ashlhi3`, etc.). The Mach-O-style data layout
  // mangling (`m:o`) prepends a leading underscore on every symbol, so
  // these emerge in asm as `___mulhi3`, `___ashlhi3`, etc. — three
  // underscores total. Our hand-written z80 runtime helpers in
  // tests/harness/runtime/ are defined at those same three-underscore
  // names, so the symbols line up at link time without any rename hook
  // here. LLVM 21's `setLibcallImpl` only accepts pre-enumerated names
  // anyway, so overriding to SDCC spellings like `__mulint` is not an
  // option without landing new RuntimeLibcallImpl entries.
}

//===----------------------------------------------------------------------===//
// LowerOperation dispatch + helpers.
//===----------------------------------------------------------------------===//

// Map LLVM ISD::CondCode -> z80 hardware condition encoding. z80 has no
// signed compare flags (no N flag in the sense x86/arm use), so signed
// comparisons that the backend can't express via Z/C alone fall through
// to report_fatal_error. The CP instruction sets Z (equal) and C
// (unsigned less-than) — everything else either maps trivially or
// requires a helper sequence that v1 can punt on.
static Z80CC::CondCode mapCC(ISD::CondCode CC) {
  switch (CC) {
  case ISD::SETEQ:  return Z80CC::COND_Z;
  case ISD::SETNE:  return Z80CC::COND_NZ;
  case ISD::SETULT: return Z80CC::COND_C;
  case ISD::SETUGE: return Z80CC::COND_NC;
  case ISD::SETULE: // a<=b  ==  !(b<a)  — needs operand swap at caller.
  case ISD::SETUGT: // a>b   ==  b<a
  case ISD::SETLT:  // signed variants punt to v2 — z80 "M" flag is
  case ISD::SETGE:  // sign-of-result, not of-comparison, so they need
  case ISD::SETLE:  // helper sequences. v1 rejects at lowering time.
  case ISD::SETGT:
  default:
    return Z80CC::COND_INVALID;
  }
}

static SDValue LowerGlobalAddress(SDValue Op, SelectionDAG &DAG) {
  SDLoc DL(Op);
  auto *GA = cast<GlobalAddressSDNode>(Op);
  EVT PtrVT = Op.getValueType();
  SDValue Target = DAG.getTargetGlobalAddress(GA->getGlobal(), DL, PtrVT,
                                              GA->getOffset());
  return DAG.getNode(Z80ISD::WRAPPER, DL, PtrVT, Target);
}

static SDValue LowerExternalSymbol(SDValue Op, SelectionDAG &DAG) {
  SDLoc DL(Op);
  auto *ES = cast<ExternalSymbolSDNode>(Op);
  EVT PtrVT = Op.getValueType();
  SDValue Target = DAG.getTargetExternalSymbol(ES->getSymbol(), PtrVT);
  return DAG.getNode(Z80ISD::WRAPPER, DL, PtrVT, Target);
}

static SDValue LowerBlockAddress(SDValue Op, SelectionDAG &DAG) {
  SDLoc DL(Op);
  auto *BA = cast<BlockAddressSDNode>(Op);
  EVT PtrVT = Op.getValueType();
  SDValue Target = DAG.getTargetBlockAddress(BA->getBlockAddress(), PtrVT,
                                             BA->getOffset());
  return DAG.getNode(Z80ISD::WRAPPER, DL, PtrVT, Target);
}

static SDValue LowerJumpTable(SDValue Op, SelectionDAG &DAG) {
  SDLoc DL(Op);
  auto *JT = cast<JumpTableSDNode>(Op);
  EVT PtrVT = Op.getValueType();
  SDValue Target = DAG.getTargetJumpTable(JT->getIndex(), PtrVT);
  return DAG.getNode(Z80ISD::WRAPPER, DL, PtrVT, Target);
}

static SDValue LowerFrameIndex(SDValue Op, SelectionDAG &DAG) {
  // FrameIndex stays as-is — SelectionDAGISel picks it up via the
  // addr_idx ComplexPattern when folded into a memory op, or via a
  // direct move-from-FI sequence otherwise. The Custom hook here
  // exists only so the generic legalizer leaves the node alone.
  return Op;
}

// Extract one i8 half from an i16 without going through the generic shift
// legalizer. This keeps common high-byte tests from turning into shift
// libcalls before isel has a chance to see the pair subregisters.
static SDValue ExtractI8Half(SelectionDAG &DAG, SDLoc DL, SDValue V, bool Hi) {
  return DAG.getTargetExtractSubreg(Hi ? Z80::sub_hi : Z80::sub_lo, DL,
                                    MVT::i8, V);
}

// Lower `BR_CC cc, lhs, rhs, target` into a Z80cmp+Z80brcond pair.
// For i16 operands we subtract via SBC HL,rr with a prior AND A,A to
// zero the carry — too intricate for v1; we take the simpler path of
// splitting i16 compare-equality into (hi==hi) && (lo==lo), which only
// needs 8-bit CPs and Z-flag branches. Non-eq signed i16 comparisons
// are reported as unsupported so we fail loudly rather than miscompile.
static SDValue LowerBR_CC(SDValue Op, SelectionDAG &DAG) {
  SDValue Chain  = Op.getOperand(0);
  ISD::CondCode CC = cast<CondCodeSDNode>(Op.getOperand(1))->get();
  SDValue LHS    = Op.getOperand(2);
  SDValue RHS    = Op.getOperand(3);
  SDValue Target = Op.getOperand(4);
  SDLoc DL(Op);

  EVT VT = LHS.getValueType();

  if (VT == MVT::i8) {
    // Normalize operand order for the unsigned-GT/LE forms.
    if (CC == ISD::SETUGT) {
      std::swap(LHS, RHS);
      CC = ISD::SETULT;
    } else if (CC == ISD::SETULE) {
      std::swap(LHS, RHS);
      CC = ISD::SETUGE;
    }
    Z80CC::CondCode Z80cc = mapCC(CC);
    if (Z80cc == Z80CC::COND_INVALID)
      report_fatal_error("Z80: unsupported i8 BR_CC condition");
    SDValue Cmp = DAG.getNode(Z80ISD::CMP, DL, MVT::Glue, LHS, RHS);
    return DAG.getNode(Z80ISD::BRCOND, DL, MVT::Other, Chain, Target,
                       DAG.getConstant(Z80cc, DL, MVT::i8), Cmp);
  }

  if (VT == MVT::i16) {
    // Magnitude comparisons (signed + unsigned) use the CMP16_ULT node:
    // `or a ; sbc hl, rr` leaves F.C = (lhs < rhs) unsigned. Signed
    // comparison reduces to the unsigned form after flipping both
    // operands' sign bit (xor 0x8000), because that remaps
    // [INT16_MIN..INT16_MAX] onto [0..UINT16_MAX] monotonically.
    if (CC != ISD::SETEQ && CC != ISD::SETNE) {
      bool IsSigned = false;
      // Normalize GT/LE to LT/GE via operand swap.
      switch (CC) {
      case ISD::SETUGT: std::swap(LHS, RHS); CC = ISD::SETULT; break;
      case ISD::SETULE: std::swap(LHS, RHS); CC = ISD::SETUGE; break;
      case ISD::SETGT:  std::swap(LHS, RHS); CC = ISD::SETLT;  break;
      case ISD::SETLE:  std::swap(LHS, RHS); CC = ISD::SETGE;  break;
      default: break;
      }
      switch (CC) {
      case ISD::SETLT: IsSigned = true; CC = ISD::SETULT; break;
      case ISD::SETGE: IsSigned = true; CC = ISD::SETUGE; break;
      default: break;
      }
      if (IsSigned) {
        SDValue Mask = DAG.getConstant(0x8000, DL, MVT::i16);
        LHS = DAG.getNode(ISD::XOR, DL, MVT::i16, LHS, Mask);
        RHS = DAG.getNode(ISD::XOR, DL, MVT::i16, RHS, Mask);
      }
      SDValue Cmp = DAG.getNode(Z80ISD::CMP16_ULT, DL, MVT::Glue, LHS, RHS);
      Z80CC::CondCode Z80cc =
          (CC == ISD::SETULT) ? Z80CC::COND_C : Z80CC::COND_NC;
      return DAG.getNode(Z80ISD::BRCOND, DL, MVT::Other, Chain, Target,
                         DAG.getConstant(Z80cc, DL, MVT::i8), Cmp);
    }

    // i16 EQ/NE: reuse the CMP16_ULT pseudo (`or a; sbc hl, rr`) and test
    // the Z flag. sbc sets Z iff the subtract result is zero, i.e. iff
    // LHS == RHS. Using this form avoids the `diff = (hi^hi')|(lo^lo')`
    // chain — that pattern emits two tied-ACC8 XOR8rr results feeding an
    // OR8rr, which regallocfast cannot satisfy (single-register ACC8
    // class, both operands pinned to A).
    SDValue Cmp = DAG.getNode(Z80ISD::CMP16_ULT, DL, MVT::Glue, LHS, RHS);
    Z80CC::CondCode Z80cc =
        (CC == ISD::SETEQ) ? Z80CC::COND_Z : Z80CC::COND_NZ;
    return DAG.getNode(Z80ISD::BRCOND, DL, MVT::Other, Chain, Target,
                       DAG.getConstant(Z80cc, DL, MVT::i8), Cmp);
  }

  report_fatal_error("Z80: BR_CC for unsupported value type");
}

// Emit a libcall for a legal-result-type shift (i.e. i16). The node is
// replaced by the libcall result. Non-legal result types go through
// ReplaceNodeResults, not here.
//
// Fast path: for SHL by a small positive constant, rewrite to repeated
// self-addition (`x << n` -> `x + x + ...`). Each doubling lowers to
// `add hl,hl` / the existing i32 add-expansion path, which avoids
// dragging in __ashlhi3 / __ashlsi3 for the common fixed-count shifts
// that show up in address arithmetic and accumulator updates. Non-
// constant amounts and right-shifts still go through the libcall.
static SDValue LowerShiftToLibCall(SDValue Op, SelectionDAG &DAG) {
  EVT VT = Op.getValueType();
  SDLoc DL(Op);

  if (auto *C = dyn_cast<ConstantSDNode>(Op.getOperand(1))) {
    uint64_t N = C->getZExtValue();

    if (VT == MVT::i16) {
      N &= 0x0f;
      if (N == 0)
        return Op.getOperand(0);

      // i16 fixed-count shifts are frequent in the corpus. Keep them
      // inline as chains of one-bit HL pseudos rather than paying a
      // helper call plus the surrounding spill/reload traffic.
      if (Op.getOpcode() == ISD::SRA && N == 15)
        return DAG.getNode(Z80ISD::SEXT16, DL, VT, Op.getOperand(0));

      unsigned ShiftOpc = 0;
      switch (Op.getOpcode()) {
      case ISD::SHL: ShiftOpc = Z80ISD::SHL16_1; break;
      case ISD::SRL: ShiftOpc = Z80ISD::SRL16_1; break;
      case ISD::SRA: ShiftOpc = Z80ISD::SRA16_1; break;
      default: break;
      }

      if (ShiftOpc) {
        SDValue V = Op.getOperand(0);
        for (uint64_t I = 0; I < N; ++I)
          V = DAG.getNode(ShiftOpc, DL, VT, V);
        return V;
      }
    }
  }

  if (Op.getOpcode() == ISD::SHL) {
    if (auto *C = dyn_cast<ConstantSDNode>(Op.getOperand(1))) {
      uint64_t N = C->getZExtValue();
      if (N == 0)
        return Op.getOperand(0);
      if (N <= 8 && N < VT.getFixedSizeInBits()) {
        SDValue V = Op.getOperand(0);
        for (uint64_t i = 0; i < N; ++i)
          V = DAG.getNode(ISD::ADD, DL, VT, V, V);
        return V;
      }
    }
  }

  // i32 SRL/SRA by a constant >= 16: extract the high half rather than
  // bouncing through __lshrsi3 / __ashrsi3. The type legalizer emits
  // this shape after every i32 libcall (mul/div/etc): to pick the high
  // i16 out of the i32 return, it uses `srl x, 16`. If we let that fall
  // into the SHL_I32 libcall path we'd call __lshrsi3 just to move 16
  // bits — and on a Z80 with no 32-bit registers that helper is a ton
  // of `rr`/`rl` shuffling for no reason. EXTRACT_ELEMENT cooperates
  // with the expansion machinery: the legalizer resolves it against the
  // already-split pair without recursing back into shift lowering.
  if ((Op.getOpcode() == ISD::SRL || Op.getOpcode() == ISD::SRA) &&
      VT == MVT::i32) {
    if (auto *C = dyn_cast<ConstantSDNode>(Op.getOperand(1))) {
      uint64_t N = C->getZExtValue();
      if (N >= 16 && N < 32) {
        SDValue Hi = DAG.getNode(ISD::EXTRACT_ELEMENT, DL, MVT::i16,
                                 Op.getOperand(0),
                                 DAG.getIntPtrConstant(1, DL));
        SDValue Lo;
        if (N == 16) {
          Lo = Hi;
        } else {
          // 16 < N < 32: shift the extracted hi i16 by (N-16).
          SDValue Amt = DAG.getConstant(N - 16, DL, MVT::i16);
          Lo = DAG.getNode(Op.getOpcode(), DL, MVT::i16, Hi, Amt);
        }
        SDValue NewHi;
        if (Op.getOpcode() == ISD::SRL) {
          NewHi = DAG.getConstant(0, DL, MVT::i16);
        } else {
          NewHi = DAG.getNode(Z80ISD::SEXT16, DL, MVT::i16, Hi);
        }
        return DAG.getNode(ISD::BUILD_PAIR, DL, MVT::i32, Lo, NewHi);
      }
    }
  }

  RTLIB::Libcall LC = RTLIB::UNKNOWN_LIBCALL;
  if (VT == MVT::i16) {
    switch (Op.getOpcode()) {
    case ISD::SHL: LC = RTLIB::SHL_I16; break;
    case ISD::SRL: LC = RTLIB::SRL_I16; break;
    case ISD::SRA: LC = RTLIB::SRA_I16; break;
    default: break;
    }
  } else if (VT == MVT::i32) {
    switch (Op.getOpcode()) {
    case ISD::SHL: LC = RTLIB::SHL_I32; break;
    case ISD::SRL: LC = RTLIB::SRL_I32; break;
    case ISD::SRA: LC = RTLIB::SRA_I32; break;
    default: break;
    }
  }
  assert(LC != RTLIB::UNKNOWN_LIBCALL && "Z80: unexpected shift type for libcall");

  // Widen the shift count to the shift's value type — that's the ABI
  // compiler-rt's __ashlhi3 / __ashlsi3 expect (count is int-sized and
  // same-signedness doesn't matter since we mask mod bitwidth).
  SDValue Amt = Op.getOperand(1);
  if (Amt.getValueType() != VT)
    Amt = DAG.getZExtOrTrunc(Amt, SDLoc(Op), VT);

  SDValue Ops[2] = { Op.getOperand(0), Amt };
  TargetLowering::MakeLibCallOptions CallOptions;
  // Shift-by-unsigned-count — mark to avoid libcall sign-extension.
  CallOptions.setIsSigned(false);
  SDValue Result = DAG.getTargetLoweringInfo()
                       .makeLibCall(DAG, LC, VT, Ops, CallOptions, SDLoc(Op))
                       .first;
  return Result;
}

// Lower an i32 ADD / SUB into a pair of chained 16-bit ops using
// Z80ISD::{ADD16_FLAG, ADC16, SUB16_FLAG, SBC16}. The two i16 halves
// are produced as normal SDValues; they are packaged into an i32 via
// BUILD_PAIR so the type legalizer can re-split and continue.
//
// This bypasses the generic setult-based carry propagation the type
// legalizer would otherwise emit, which at -O0 explodes into a diamond
// SELECT_CC with four live i16 values per stage — enough to exhaust
// regallocfast on a function that only has three allocatable i16 pairs
// (BC/DE/HL) to work with.
static SDValue LowerI32AddSub(SDValue Op, SelectionDAG &DAG) {
  SDLoc DL(Op);
  bool IsAdd = Op.getOpcode() == ISD::ADD;
  SDValue LHS = Op.getOperand(0);
  SDValue RHS = Op.getOperand(1);

  // Split each i32 operand into lo/hi i16 halves. EXTRACT_ELEMENT is the
  // legalizer-internal opcode for "grab the Nth part of an expanded
  // integer" — operand 0 is the value, operand 1 is the part index
  // (0 = low, 1 = high on a little-endian target). Unlike TRUNCATE or
  // SRL-based extraction, it does NOT recurse into shift-lowering: the
  // type legalizer resolves it directly against the about-to-be-expanded
  // pair. Using SRL here instead would re-enter LowerShiftToLibCall with
  // an i32 SRL by 16 and emit a `__lshrsi3` call.
  SDValue IdxLo = DAG.getIntPtrConstant(0, DL);
  SDValue IdxHi = DAG.getIntPtrConstant(1, DL);
  SDValue LLo = DAG.getNode(ISD::EXTRACT_ELEMENT, DL, MVT::i16, LHS, IdxLo);
  SDValue RLo = DAG.getNode(ISD::EXTRACT_ELEMENT, DL, MVT::i16, RHS, IdxLo);
  SDValue LHi = DAG.getNode(ISD::EXTRACT_ELEMENT, DL, MVT::i16, LHS, IdxHi);
  SDValue RHi = DAG.getNode(ISD::EXTRACT_ELEMENT, DL, MVT::i16, RHS, IdxHi);

  SDVTList VTs = DAG.getVTList(MVT::i16, MVT::Glue);
  SDValue Lo, Hi;
  if (IsAdd) {
    Lo = DAG.getNode(Z80ISD::ADD16_FLAG, DL, VTs, LLo, RLo);
    Hi = DAG.getNode(Z80ISD::ADC16, DL, VTs, LHi, RHi, Lo.getValue(1));
  } else {
    Lo = DAG.getNode(Z80ISD::SUB16_FLAG, DL, VTs, LLo, RLo);
    Hi = DAG.getNode(Z80ISD::SBC16, DL, VTs, LHi, RHi, Lo.getValue(1));
  }

  return DAG.getNode(ISD::BUILD_PAIR, DL, MVT::i32, Lo, Hi);
}

// Lower ISD::SELECT_CC to a Z80cmp that produces flag glue plus a
// Z80ISD::SELECT_CC pseudo node that picks between two values based on
// that flag. The pseudo is later selected to PseudoSELECT{8,16} whose
// custom inserter emits the diamond-shaped control-flow / PHI pattern.
//
// Supported: i8 and i16 value types, with either i8 or i16 compare
// operands. i16 comparisons that would need a helper sequence beyond
// pure equality (e.g. signed LT) are routed back through BR_CC's
// existing report_fatal_error path by reusing mapCC below.
static SDValue LowerSELECT_CC(SDValue Op, SelectionDAG &DAG) {
  SDValue LHS    = Op.getOperand(0);
  SDValue RHS    = Op.getOperand(1);
  SDValue TrueV  = Op.getOperand(2);
  SDValue FalseV = Op.getOperand(3);
  ISD::CondCode CC = cast<CondCodeSDNode>(Op.getOperand(4))->get();
  SDLoc DL(Op);

  if (CC == ISD::SETUGT) {
    std::swap(LHS, RHS);
    CC = ISD::SETULT;
  } else if (CC == ISD::SETULE) {
    std::swap(LHS, RHS);
    CC = ISD::SETUGE;
  }

  EVT CmpVT = LHS.getValueType();
  SDVTList VTs = DAG.getVTList(Op.getValueType(), MVT::Glue);

  if (CmpVT == MVT::i8) {
    Z80CC::CondCode Z80cc = mapCC(CC);
    if (Z80cc == Z80CC::COND_INVALID)
      report_fatal_error("Z80: unsupported condition code in SELECT_CC");
    SDValue Cmp = DAG.getNode(Z80ISD::CMP, DL, MVT::Glue, LHS, RHS);
    SDValue Ops[] = {TrueV, FalseV, DAG.getConstant(Z80cc, DL, MVT::i8), Cmp};
    return DAG.getNode(Z80ISD::SELECT_CC, DL, VTs, Ops);
  }

  if (CmpVT == MVT::i16) {
    // Signed-compare-against-zero fast path: tests the top bit of the
    // high byte via an 8-bit compare, no 16-bit subtract needed.
    if (auto *C = dyn_cast<ConstantSDNode>(RHS)) {
      if (C->isZero() && (CC == ISD::SETLT || CC == ISD::SETGE)) {
        SDValue Hi = ExtractI8Half(DAG, DL, LHS, /*Hi=*/true);
        SDValue Zero = DAG.getConstant(0, DL, MVT::i8);
        SDValue Cmp = DAG.getNode(Z80ISD::CMP, DL, MVT::Glue, Hi, Zero);
        Z80CC::CondCode Z = (CC == ISD::SETLT) ? Z80CC::COND_M : Z80CC::COND_P;
        SDValue Ops[] = { TrueV, FalseV, DAG.getConstant(Z, DL, MVT::i8), Cmp };
        return DAG.getNode(Z80ISD::SELECT_CC, DL, VTs, Ops);
      }
    }

    // Unsigned-LT / UGE: emit the z80 idiom `or a ; sbc hl, rr` which
    // sets F.C iff LHS < RHS (unsigned). The CMP16_ULT pseudo packages
    // that sequence; we then branch on C / NC for ULT / UGE respectively.
    // This is the path type-legalizer takes when expanding i32 ADD/SUB
    // into low+carry+high: it asks for setult(lo_result, lo_lhs).
    if (CC == ISD::SETULT || CC == ISD::SETUGE) {
      SDValue Cmp = DAG.getNode(Z80ISD::CMP16_ULT, DL, MVT::Glue, LHS, RHS);
      Z80CC::CondCode Z =
          (CC == ISD::SETULT) ? Z80CC::COND_C : Z80CC::COND_NC;
      SDValue Ops[] = { TrueV, FalseV, DAG.getConstant(Z, DL, MVT::i8), Cmp };
      return DAG.getNode(Z80ISD::SELECT_CC, DL, VTs, Ops);
    }

    // EQ / NE: reuse the same `or a; sbc hl, rr` sequence CMP16_ULT emits
    // and branch on Z / NZ. Needed for common idioms like `p == NULL` and
    // `*a == *b` (strcmp-style loops).
    if (CC == ISD::SETEQ || CC == ISD::SETNE) {
      SDValue Cmp = DAG.getNode(Z80ISD::CMP16_ULT, DL, MVT::Glue, LHS, RHS);
      Z80CC::CondCode Z =
          (CC == ISD::SETEQ) ? Z80CC::COND_Z : Z80CC::COND_NZ;
      SDValue Ops[] = { TrueV, FalseV, DAG.getConstant(Z, DL, MVT::i8), Cmp };
      return DAG.getNode(Z80ISD::SELECT_CC, DL, VTs, Ops);
    }

    report_fatal_error(
        "Z80: i16 SELECT_CC only supports signed-vs-0, ult/uge, eq/ne in v1");
  }

  report_fatal_error("Z80: SELECT_CC for unsupported compare value type");
}

SDValue Z80TargetLowering::LowerOperation(SDValue Op, SelectionDAG &DAG) const {
  switch (Op.getOpcode()) {
  case ISD::GlobalAddress:    return LowerGlobalAddress(Op, DAG);
  case ISD::ExternalSymbol:   return LowerExternalSymbol(Op, DAG);
  case ISD::BlockAddress:     return LowerBlockAddress(Op, DAG);
  case ISD::JumpTable:        return LowerJumpTable(Op, DAG);
  case ISD::FrameIndex:       return LowerFrameIndex(Op, DAG);
  case ISD::BR_CC:            return LowerBR_CC(Op, DAG);
  case ISD::SELECT_CC:        return LowerSELECT_CC(Op, DAG);
  case ISD::SHL:
  case ISD::SRL:
  case ISD::SRA:              return LowerShiftToLibCall(Op, DAG);
  default:
    report_fatal_error("Z80: unexpected node in LowerOperation");
  }
}

void Z80TargetLowering::ReplaceNodeResults(SDNode *N,
                                           SmallVectorImpl<SDValue> &Results,
                                           SelectionDAG &DAG) const {
  switch (N->getOpcode()) {
  case ISD::SHL:
  case ISD::SRL:
  case ISD::SRA: {
    // i32 shift: emit a libcall whose result is an i32. The type
    // legalizer will then re-expand that libcall's i32 return into
    // two i16 CopyFromReg pairs, which is selectable.
    assert(N->getValueType(0) == MVT::i32 &&
           "Z80 ReplaceNodeResults: only i32 shift is custom-expanded here");
    Results.push_back(LowerShiftToLibCall(SDValue(N, 0), DAG));
    break;
  }
  case ISD::ADD:
  case ISD::SUB: {
    assert(N->getValueType(0) == MVT::i32 &&
           "Z80 ReplaceNodeResults: only i32 add/sub is custom-expanded");
    Results.push_back(LowerI32AddSub(SDValue(N, 0), DAG));
    break;
  }
  default:
    report_fatal_error("Z80: unexpected node in ReplaceNodeResults");
  }
}

bool Z80TargetLowering::isLegalAddressingMode(const DataLayout & /*DL*/,
                                              const AddrMode &AM, Type * /*Ty*/,
                                              unsigned /*AS*/,
                                              Instruction * /*I*/) const {
  // Z80 addressing modes we support:
  //   1. Plain register (HL):                 Base=reg, no scale, no disp.
  //   2. Index + 8-bit signed disp (IX+d):    Base=reg, disp in [-128,127].
  //   3. Absolute (nn):                       no base, disp is the address.
  // No scaled-index, no double-base forms exist on vanilla z80.
  if (AM.Scale != 0 && AM.Scale != 1)
    return false;
  if (AM.HasBaseReg && AM.BaseGV)
    return false;
  if (AM.HasBaseReg) {
    // Base-register mode: disp must fit signed 8-bit.
    return AM.BaseOffs >= -128 && AM.BaseOffs <= 127;
  }
  if (AM.BaseGV) {
    // Global + constant offset: the AsmPrinter handles the add.
    return true;
  }
  // Pure constant address.
  return AM.BaseOffs >= 0 && AM.BaseOffs <= 0xFFFF;
}

//===----------------------------------------------------------------------===//
// Formal arguments.
//===----------------------------------------------------------------------===//

SDValue Z80TargetLowering::LowerFormalArguments(
    SDValue Chain, CallingConv::ID CallConv, bool IsVarArg,
    const SmallVectorImpl<ISD::InputArg> &Ins, const SDLoc &DL,
    SelectionDAG &DAG, SmallVectorImpl<SDValue> &InVals) const {
  MachineFunction &MF = DAG.getMachineFunction();
  MachineFrameInfo &MFI = MF.getFrameInfo();

  if (IsVarArg)
    report_fatal_error("Z80: varargs not supported in v1 (see docs/abi.md)");

  SmallVector<CCValAssign, 16> ArgLocs;
  CCState CCInfo(CallConv, IsVarArg, MF, ArgLocs, *DAG.getContext());
  CCInfo.AnalyzeFormalArguments(Ins, CC_Z80);

  for (CCValAssign &VA : ArgLocs) {
    if (VA.isRegLoc()) {
      const TargetRegisterClass *RC = nullptr;
      EVT RegVT = VA.getLocVT();
      if (RegVT == MVT::i8)
        RC = &Z80::GPR8RegClass;
      else if (RegVT == MVT::i16)
        RC = &Z80::GPR16RegClass;
      else
        report_fatal_error("Z80: unsupported arg value type");

      Register VReg = MF.addLiveIn(VA.getLocReg(), RC);
      // Hint regallocfast to keep this vreg in the same physreg the arg
      // arrived in (BC/DE per kos-fastcall). Without the hint the fast
      // allocator picks the first free reg for the COPY-from-physreg
      // result, which often forces an immediate spill+reload to get the
      // value back into the slot the first user wants. The hint is a
      // preference, not a constraint, so this stays correct under
      // pressure but recovers the trivial case where the arg-in reg
      // happens to be free at first use.
      MF.getRegInfo().setRegAllocationHint(VReg, /*Type=*/0, VA.getLocReg());
      SDValue Val = DAG.getCopyFromReg(Chain, DL, VReg, RegVT);

      switch (VA.getLocInfo()) {
      case CCValAssign::Full:
        break;
      case CCValAssign::SExt:
        Val = DAG.getNode(ISD::AssertSext, DL, RegVT, Val,
                          DAG.getValueType(VA.getValVT()));
        Val = DAG.getNode(ISD::TRUNCATE, DL, VA.getValVT(), Val);
        break;
      case CCValAssign::ZExt:
        Val = DAG.getNode(ISD::AssertZext, DL, RegVT, Val,
                          DAG.getValueType(VA.getValVT()));
        Val = DAG.getNode(ISD::TRUNCATE, DL, VA.getValVT(), Val);
        break;
      case CCValAssign::AExt:
        Val = DAG.getNode(ISD::TRUNCATE, DL, VA.getValVT(), Val);
        break;
      case CCValAssign::BCvt:
        Val = DAG.getNode(ISD::BITCAST, DL, VA.getValVT(), Val);
        break;
      default:
        report_fatal_error("Z80: unhandled CCValAssign::LocInfo");
      }

      InVals.push_back(Val);
    } else {
      assert(VA.isMemLoc());
      EVT LocVT = VA.getLocVT();
      int FI = MFI.CreateFixedObject(LocVT.getStoreSize(),
                                     VA.getLocMemOffset(),
                                     /*IsImmutable=*/true);
      SDValue FIN = DAG.getFrameIndex(FI, getPointerTy(DAG.getDataLayout()));
      SDValue Val = DAG.getLoad(
          LocVT, DL, Chain, FIN,
          MachinePointerInfo::getFixedStack(MF, FI));
      InVals.push_back(Val);

      Z80MachineFunctionInfo *MFInfo = MF.getInfo<Z80MachineFunctionInfo>();
      MFInfo->setHasStackArgs(true);
    }
  }

  return Chain;
}

//===----------------------------------------------------------------------===//
// Call.
//===----------------------------------------------------------------------===//

SDValue
Z80TargetLowering::LowerCall(TargetLowering::CallLoweringInfo &CLI,
                             SmallVectorImpl<SDValue> &InVals) const {
  SelectionDAG &DAG = CLI.DAG;
  SDLoc &DL = CLI.DL;
  SmallVectorImpl<ISD::OutputArg> &Outs = CLI.Outs;
  SmallVectorImpl<SDValue> &OutVals = CLI.OutVals;
  SmallVectorImpl<ISD::InputArg> &Ins = CLI.Ins;
  SDValue Chain = CLI.Chain;
  SDValue Callee = CLI.Callee;
  CallingConv::ID CallConv = CLI.CallConv;
  bool IsVarArg = CLI.IsVarArg;

  // Tail-call optimization is OFF in v1 (scope fence from team-lead).
  CLI.IsTailCall = false;

  if (IsVarArg)
    report_fatal_error("Z80: varargs not supported in v1");

  MachineFunction &MF = DAG.getMachineFunction();

  SmallVector<CCValAssign, 16> ArgLocs;
  CCState CCInfo(CallConv, IsVarArg, MF, ArgLocs, *DAG.getContext());
  CCInfo.AnalyzeCallOperands(Outs, CC_Z80);

  // Turn direct callees into TargetGlobalAddress / TargetExternalSymbol
  // so isel sees them as immediate call targets.
  if (auto *G = dyn_cast<GlobalAddressSDNode>(Callee)) {
    Callee =
        DAG.getTargetGlobalAddress(G->getGlobal(), DL,
                                   getPointerTy(DAG.getDataLayout()));
  } else if (auto *E = dyn_cast<ExternalSymbolSDNode>(Callee)) {
    Callee = DAG.getTargetExternalSymbol(E->getSymbol(),
                                         getPointerTy(DAG.getDataLayout()));
  }
  bool IsIndirectCall = Callee.getOpcode() != ISD::TargetGlobalAddress &&
                        Callee.getOpcode() != ISD::TargetExternalSymbol;

  unsigned StackBytes = CCInfo.getStackSize();
  SmallVector<unsigned, 8> PushArgIndices;
  unsigned PushBytes = 0;
  if (StackBytes != 0) {
    SmallVector<unsigned, 8> MemArgIndices;
    for (unsigned I = 0, E = ArgLocs.size(); I != E; ++I) {
      if (ArgLocs[I].isMemLoc())
        MemArgIndices.push_back(I);
    }

    std::sort(MemArgIndices.begin(), MemArgIndices.end(),
              [&ArgLocs](unsigned L, unsigned R) {
                return ArgLocs[L].getLocMemOffset() >
                       ArgLocs[R].getLocMemOffset();
              });

    unsigned NextTop = StackBytes;
    for (unsigned I : MemArgIndices) {
      const CCValAssign &VA = ArgLocs[I];
      unsigned Size = VA.getLocVT().getStoreSize();
      unsigned End = VA.getLocMemOffset() + Size;
      if (End != NextTop || VA.getLocVT() != MVT::i16)
        break;
      PushArgIndices.push_back(I);
      PushBytes += Size;
      NextTop = VA.getLocMemOffset();
    }
  }

  SmallVector<std::pair<unsigned, SDValue>, 4> RegsToPass;
  SmallVector<std::pair<int64_t, SDValue>, 8> StackArgPushes;
  SmallVector<SDValue, 8> MemOpChains;

  SDValue InGlue;

  for (unsigned I = 0, E = ArgLocs.size(); I != E; ++I) {
    CCValAssign &VA = ArgLocs[I];
    SDValue Arg = OutVals[I];

    switch (VA.getLocInfo()) {
    case CCValAssign::Full:
      break;
    case CCValAssign::SExt:
      Arg = DAG.getNode(ISD::SIGN_EXTEND, DL, VA.getLocVT(), Arg);
      break;
    case CCValAssign::ZExt:
      Arg = DAG.getNode(ISD::ZERO_EXTEND, DL, VA.getLocVT(), Arg);
      break;
    case CCValAssign::AExt:
      Arg = DAG.getNode(ISD::ANY_EXTEND, DL, VA.getLocVT(), Arg);
      break;
    case CCValAssign::BCvt:
      Arg = DAG.getNode(ISD::BITCAST, DL, VA.getLocVT(), Arg);
      break;
    default:
      report_fatal_error("Z80: unhandled arg LocInfo");
    }

    if (VA.isRegLoc()) {
      RegsToPass.emplace_back(VA.getLocReg(), Arg);
    } else {
      assert(VA.isMemLoc());
      if (std::find(PushArgIndices.begin(), PushArgIndices.end(), I) !=
          PushArgIndices.end())
        StackArgPushes.emplace_back(VA.getLocMemOffset(), Arg);
    }
  }

  // Push a contiguous top-of-stack suffix before reserving the remaining
  // low-offset prefix, so mixed-width outgoing frames can still use native
  // PUSHes for their upper i16 slots.
  std::sort(StackArgPushes.begin(), StackArgPushes.end(),
            [](const auto &L, const auto &R) { return L.first > R.first; });
  for (const auto &[Offset, Arg] : StackArgPushes) {
    (void)Offset;
    SmallVector<SDValue, 3> PushOps;
    PushOps.push_back(Arg);
    PushOps.push_back(Chain);
    if (InGlue.getNode())
      PushOps.push_back(InGlue);
    Chain = DAG.getNode(Z80ISD::PUSH, DL, DAG.getVTList(MVT::Other, MVT::Glue),
                        PushOps);
    InGlue = Chain.getValue(1);
  }

  unsigned ReservedStackBytes = StackBytes - PushBytes;
  Chain = DAG.getCALLSEQ_START(Chain, ReservedStackBytes, 0, DL);
  InGlue = SDValue();

  if (ReservedStackBytes != 0) {
    // Store the non-pushed prefix after reserving it at the bottom of the
    // outgoing frame.
    SDValue StackPtr =
        DAG.getCopyFromReg(Chain, DL, Z80::SP, getPointerTy(DAG.getDataLayout()));
    MemOpChains.clear();

    for (unsigned I = 0, E = ArgLocs.size(); I != E; ++I) {
      CCValAssign &VA = ArgLocs[I];
      if (!VA.isMemLoc() ||
          std::find(PushArgIndices.begin(), PushArgIndices.end(), I) !=
              PushArgIndices.end())
        continue;

      SDValue Arg = OutVals[I];
      switch (VA.getLocInfo()) {
      case CCValAssign::Full:
        break;
      case CCValAssign::SExt:
        Arg = DAG.getNode(ISD::SIGN_EXTEND, DL, VA.getLocVT(), Arg);
        break;
      case CCValAssign::ZExt:
        Arg = DAG.getNode(ISD::ZERO_EXTEND, DL, VA.getLocVT(), Arg);
        break;
      case CCValAssign::AExt:
        Arg = DAG.getNode(ISD::ANY_EXTEND, DL, VA.getLocVT(), Arg);
        break;
      case CCValAssign::BCvt:
        Arg = DAG.getNode(ISD::BITCAST, DL, VA.getLocVT(), Arg);
        break;
      default:
        report_fatal_error("Z80: unhandled arg LocInfo");
      }

      SDValue PtrOff = DAG.getNode(
          ISD::ADD, DL, getPointerTy(DAG.getDataLayout()), StackPtr,
          DAG.getIntPtrConstant(VA.getLocMemOffset(), DL));
      MemOpChains.push_back(DAG.getStore(
          Chain, DL, Arg, PtrOff,
          MachinePointerInfo::getStack(MF, VA.getLocMemOffset())));
    }
    if (!MemOpChains.empty())
      Chain = DAG.getNode(ISD::TokenFactor, DL, MVT::Other, MemOpChains);
  }

  if (IsIndirectCall) {
    // Vanilla z80 has no `call (hl)` encoding. Match the SDCC/KCC
    // convention: load the callee address into HL, then call a tiny
    // helper that swaps HL with the pushed return address and `ret`s
    // into the target.
    RegsToPass.push_back({Z80::HL, Callee});
    Callee = DAG.getTargetExternalSymbol("__sdcc_call_hl",
                                         getPointerTy(DAG.getDataLayout()));
  }

  // Chain outgoing physreg copies with glue.
  for (auto &Reg : RegsToPass) {
    Chain = DAG.getCopyToReg(Chain, DL, Reg.first, Reg.second, InGlue);
    InGlue = Chain.getValue(1);
  }

  // Build the Z80ISD::CALL node. The TableGen pattern in B2's instr
  // set is responsible for selecting this into a real `CALL nn`.
  SDVTList NodeTys = DAG.getVTList(MVT::Other, MVT::Glue);
  SmallVector<SDValue, 8> Ops;
  Ops.push_back(Chain);
  Ops.push_back(Callee);

  for (auto &Reg : RegsToPass)
    Ops.push_back(DAG.getRegister(Reg.first, Reg.second.getValueType()));

  const TargetRegisterInfo *TRI = Subtarget.getRegisterInfo();
  const uint32_t *Mask = TRI->getCallPreservedMask(MF, CallConv);
  assert(Mask && "Missing call-preserved mask");
  Ops.push_back(DAG.getRegisterMask(Mask));

  if (InGlue.getNode())
    Ops.push_back(InGlue);

  Chain = DAG.getNode(Z80ISD::CALL, DL, NodeTys, Ops);
  InGlue = Chain.getValue(1);

  // kos-fastcall is caller-pops: CALLSEQ_END carries NumBytes so the
  // pass that expands call-frame pseudos knows how much SP adjustment
  // to emit at the return. (With hasReservedCallFrame=true, these end
  // up elided entirely — Z80FrameLowering::eliminateCallFramePseudoInstr.)
  Chain = DAG.getCALLSEQ_END(Chain, StackBytes, 0, InGlue, DL);
  InGlue = Chain.getValue(1);

  return LowerCallResult(Chain, InGlue, CallConv, IsVarArg, Ins, DL, DAG,
                         InVals);
}

SDValue Z80TargetLowering::LowerCallResult(
    SDValue Chain, SDValue InGlue, CallingConv::ID CallConv, bool IsVarArg,
    const SmallVectorImpl<ISD::InputArg> &Ins, const SDLoc &DL,
    SelectionDAG &DAG, SmallVectorImpl<SDValue> &InVals) const {
  SmallVector<CCValAssign, 16> RVLocs;
  CCState CCInfo(CallConv, IsVarArg, DAG.getMachineFunction(), RVLocs,
                 *DAG.getContext());
  CCInfo.AnalyzeCallResult(Ins, RetCC_Z80);

  for (CCValAssign &VA : RVLocs) {
    Chain = DAG.getCopyFromReg(Chain, DL, VA.getLocReg(), VA.getLocVT(), InGlue)
                .getValue(1);
    InGlue = Chain.getValue(2);
    InVals.push_back(Chain.getValue(0));
  }

  return Chain;
}

//===----------------------------------------------------------------------===//
// Return.
//===----------------------------------------------------------------------===//

bool Z80TargetLowering::CanLowerReturn(
    CallingConv::ID CallConv, MachineFunction &MF, bool IsVarArg,
    const SmallVectorImpl<ISD::OutputArg> &Outs, LLVMContext &Context,
    const Type * /*RetTy*/) const {
  SmallVector<CCValAssign, 16> RVLocs;
  CCState CCInfo(CallConv, IsVarArg, MF, RVLocs, Context);
  return CCInfo.CheckReturn(Outs, RetCC_Z80);
}

SDValue Z80TargetLowering::LowerReturn(
    SDValue Chain, CallingConv::ID CallConv, bool IsVarArg,
    const SmallVectorImpl<ISD::OutputArg> &Outs,
    const SmallVectorImpl<SDValue> &OutVals, const SDLoc &DL,
    SelectionDAG &DAG) const {
  SmallVector<CCValAssign, 16> RVLocs;
  CCState CCInfo(CallConv, IsVarArg, DAG.getMachineFunction(), RVLocs,
                 *DAG.getContext());
  CCInfo.AnalyzeReturn(Outs, RetCC_Z80);

  SDValue Glue;
  SmallVector<SDValue, 4> RetOps(1, Chain);

  for (unsigned I = 0, E = RVLocs.size(); I != E; ++I) {
    CCValAssign &VA = RVLocs[I];
    assert(VA.isRegLoc() && "Unexpected non-register return value");
    Chain = DAG.getCopyToReg(Chain, DL, VA.getLocReg(), OutVals[I], Glue);
    Glue = Chain.getValue(1);
    RetOps.push_back(DAG.getRegister(VA.getLocReg(), VA.getLocVT()));
  }

  RetOps[0] = Chain;
  if (Glue.getNode())
    RetOps.push_back(Glue);

  return DAG.getNode(Z80ISD::RET_GLUE, DL, MVT::Other, RetOps);
}

//===----------------------------------------------------------------------===//
// Custom inserter for PseudoSELECT{8,16}.
//===----------------------------------------------------------------------===//

// Expand a PseudoSELECT pseudo into a diamond control-flow pattern:
//
//   entryBB:
//     ... preceding CP already set F ...
//     jp cc, copy1BB
//     (fall through to copy0BB)
//   copy0BB:
//     (no instructions — falls through to tailBB; placeholder for the
//      false-value copy)
//   copy1BB:
//     (placeholder for the true-value path; ends by falling through)
//   tailBB:
//     %dst = PHI [%trueV, copy1BB], [%falseV, copy0BB]
//     ... original successors ...
//
// Operand layout of the pseudo:
//   $dst = PseudoSELECT $trueV, $falseV, $cc
// The Z80cmp that produced F is glued into the pseudo at DAG time; by
// the time we run here, that glue is gone and the CP/CPI instruction
// sits immediately before the pseudo in the same MBB, which is fine
// because nothing between them has clobbered F.
MachineBasicBlock *
Z80TargetLowering::EmitInstrWithCustomInserter(MachineInstr &MI,
                                               MachineBasicBlock *BB) const {
  const TargetInstrInfo &TII = *BB->getParent()->getSubtarget().getInstrInfo();
  DebugLoc DL = MI.getDebugLoc();

  // Both PseudoSELECT8 and PseudoSELECT16 are handled identically here;
  // the only thing that differs is the register class of the PHI dst,
  // which we read off the pseudo itself.
  const BasicBlock *LLVM_BB = BB->getBasicBlock();
  MachineFunction::iterator It = ++BB->getIterator();

  MachineBasicBlock *entryBB = BB;
  MachineFunction *MF = BB->getParent();
  MachineBasicBlock *copy0BB = MF->CreateMachineBasicBlock(LLVM_BB);
  MachineBasicBlock *tailBB = MF->CreateMachineBasicBlock(LLVM_BB);
  MF->insert(It, copy0BB);
  MF->insert(It, tailBB);

  tailBB->splice(tailBB->begin(), BB,
                 std::next(MachineBasicBlock::iterator(MI)), BB->end());
  tailBB->transferSuccessorsAndUpdatePHIs(BB);

  entryBB->addSuccessor(copy0BB);
  entryBB->addSuccessor(tailBB);

  // Conditional branch to tailBB when the condition is TRUE — the PHI
  // picks trueV in that case. Otherwise fall through to copy0BB and
  // then to tailBB which picks falseV.
  unsigned CondCode = MI.getOperand(3).getImm();
  BuildMI(entryBB, DL, TII.get(Z80::JPcc))
      .addImm(CondCode)
      .addMBB(tailBB);

  copy0BB->addSuccessor(tailBB);

  Register DstReg = MI.getOperand(0).getReg();
  Register TrueReg = MI.getOperand(1).getReg();
  Register FalseReg = MI.getOperand(2).getReg();
  BuildMI(*tailBB, tailBB->begin(), DL, TII.get(Z80::PHI), DstReg)
      .addReg(TrueReg).addMBB(entryBB)
      .addReg(FalseReg).addMBB(copy0BB);

  MI.eraseFromParent();
  return tailBB;
}
